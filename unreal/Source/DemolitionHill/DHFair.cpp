// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHFair.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/land.hpp"
#include "dh/port/road.hpp"

#include "DHBody.h"
#include "DHConvert.h"
#include "DHSettings.h"
#include "DHSound.h"
#include "DHTrack.h"
#include "DemolitionHill.h"

using dh::port::Pose;
using dh::port::Vec3;

// Metres and the simulation's axes throughout (x right, y up, -z ahead); only
// Place() and the lights turn them into Unreal's.
namespace
{
	constexpr int32 LookFloats = 6;
	constexpr int32 TowerCount = 8;
	constexpr int32 LongTowerCount = 14;  // on the long way round
	constexpr double ArenaTowers[] = {0.12, 0.5, 0.88};  // of the way round each of its turns: the stands fill its sides
	constexpr double TowerHeight = 18.2;
	constexpr int32 DeckShadows = 2;  // towers that cast them on a Steam Deck
	constexpr double ShadowsAhead = 2000.0;  // cm in front of the camera, where one looks
	constexpr float TowerCandelas = 3500.0f;  // each; any more and nobody needs headlights
	constexpr double FenceHeight = 2.8;
	constexpr double FencePostSpacing = 3.0;
	constexpr double GantryHeight = 6.4;
	constexpr int32 Tiers = 6;
	constexpr double TierDepth = 1.2;
	constexpr double WheelRadius = 16.0;
	constexpr double WheelSpin = 0.08;  // rad/s
	constexpr float SnowLight = 0.45f;  // snow throws back several times the light clay does

	const Vec3 Up{0.0, 1.0, 0.0};
	const Vec3 Right{1.0, 0.0, 0.0};
	const Vec3 Back{0.0, 0.0, 1.0};
	const FLinearColor Steel(0.55f, 0.56f, 0.57f);
	// How the imported car meshes lie (see DHCar.cpp).
	const FQuat MeshTurn(FVector::UpVector, UE_DOUBLE_HALF_PI);

	/** A unit shape (one metre each way) at a pose, stretched to `Size`. */
	FTransform Place(const Pose& At, const Vec3& Size)
	{
		FTransform Result = DHConvert::Transform(At);
		Result.SetScale3D(FVector(Size.z, Size.x, Size.y));
		return Result;
	}

	/** `Local` in the space of `Parent`, turned about one of its own axes. */
	Pose In(const Pose& Parent, const Vec3& Local, const Vec3& Axis = {0.0, 1.0, 0.0}, double Angle = 0.0)
	{
		return {Parent.to_world(Local), Parent.turn(Right.rotated(Axis, Angle)), Parent.turn(Up.rotated(Axis, Angle)), Parent.turn(Back.rotated(Axis, Angle))};
	}

	/** Upright, facing `Ahead`. */
	Pose Facing(const Vec3& Origin, const Vec3& Ahead)
	{
		const Vec3 Flat = Vec3{Ahead.x, 0.0, Ahead.z}.normalized();
		return {Origin, Flat.cross(Up), Up, -Flat};
	}

	/** Long axis (up) from one point to the other. */
	Pose Between(const Vec3& From, const Vec3& To)
	{
		const Vec3 Along = (To - From).normalized();
		const Vec3 Side = Along.cross(FMath::Abs(Along.y) > 0.95 ? Right : Up).normalized();
		return {(From + To) * 0.5, Side, Along, Side.cross(Along)};
	}

	constexpr int32 MostLitBooths = 6;  // of those put there by hand; the rest have their bulbs

	double SeatHeight(int32 Tier) { return 0.8 + Tier * 0.6; }

	UMaterialInterface* Art(const TCHAR* Name)
	{
		return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Art/Materials/%s.%s"), Name, Name));
	}
}

void ADHFair::FBatch::Add(const FTransform& Where, const FLinearColor& Color, float Rough, float Metal, float Glow)
{
	Places.Add(Where);
	Looks.Append({Color.R, Color.G, Color.B, Rough, Metal, Glow});
}

ADHFair::ADHFair()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
	BigWheel = CreateDefaultSubobject<USceneComponent>(TEXT("BigWheel"));
	BigWheel->SetupAttachment(RootComponent);
}

void ADHFair::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// About its axle, which points along the straights (ahead).
	BigWheel->AddLocalRotation(FQuat(FVector::ForwardVector, WheelSpin * DeltaSeconds));
	Cheer(DeltaSeconds);
	Refine();
	PickIn -= DeltaSeconds;
	if (UDHUserSettings::OnDeck() && PickIn <= 0.0)
	{
		PickIn = 0.25;
		PickShadows();
	}
}

void ADHFair::Refine()
{
	// At night and in the rain the card has less time: only for Cinematic then.
	const int32 From = bLit || Oval.raining ? 4 : 1;
	const float Wanted = !UDHUserSettings::OnDeck() && UDHUserSettings::Get()->Levels().ShadingQuality >= From ? 1.0f : 0.0f;
	if (Wanted != Fine)
	{
		Fine = Wanted;
		UKismetMaterialLibrary::SetScalarParameterValue(this, LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Art/Materials/Weather.Weather")), TEXT("Fine"), Fine);
	}
}

void ADHFair::PickShadows()
{
	const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!Camera)
	{
		return;
	}
	const FVector From = Camera->GetCameraLocation() + Camera->GetCameraRotation().Vector() * ShadowsAhead;
	// Whoever has them keeps them a little longer, or two would take turns.
	const auto Far = [&From](const USpotLightComponent& Light) { return FVector::Dist2D(Light.GetComponentLocation(), From) - (Light.CastShadows ? 500.0 : 0.0); };
	TArray<USpotLightComponent*> Order(ObjectPtrDecay(Towers));
	Order.Sort([&Far](const USpotLightComponent& A, const USpotLightComponent& B) { return Far(A) < Far(B); });
	for (int32 i = 0; i < Order.Num(); ++i)
	{
		Order[i]->SetCastShadows(i < DeckShadows);  // does nothing if it's so already
	}
}

void ADHFair::Build(const ADHTrack* Track, float Lamps)
{
	Oval = Track->Shape();
	bLit = Lamps > 0.0f;
	bSnowy = Oval.paving == dh::vehicle::Paving::Snow;
	LampShare = Lamps * (bSnowy ? SnowLight : 1.0f);
	BuildTowers();
	BuildFence();
	BuildStringLights();
	BuildGrandstand();
	BuildBooths();
	const dh::port::Scenery Around = dh::port::Land::scenery_of(Oval);
	if (Around == dh::port::Scenery::Farmland || Around == dh::port::Scenery::Harbour)
	{
		BuildFerrisWheel();
	}
	BuildParking();
	if (!Oval.arena)
	{
		BuildTyresAndBales();
		BuildGantry();
	}
	Commit(Boxes, TEXT("Cube"), TEXT("M_Props"), RootComponent);
	Commit(Pipes, TEXT("Cylinder"), TEXT("M_Props"), RootComponent);
	Commit(Balls, TEXT("Sphere"), TEXT("M_Props"), RootComponent, true, true);
	Commit(Bulbs, TEXT("Sphere"), TEXT("M_Props"), RootComponent, false, true);
	Commit(Concrete, TEXT("Cube"), TEXT("M_Stand"), RootComponent);
	Commit(Planks, TEXT("Cube"), TEXT("M_Planks"), RootComponent);
	Commit(Roofs, TEXT("Cube"), TEXT("M_Roof"), RootComponent);
}

void ADHFair::Commit(FBatch& Batch, const TCHAR* Shape, const TCHAR* Material, USceneComponent* Parent, bool bShadow, bool bSmall)
{
	if (Batch.Places.IsEmpty())
	{
		return;
	}
	UInstancedStaticMeshComponent* Copies = NewObject<UInstancedStaticMeshComponent>(this);
	Copies->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Shape, Shape)));
	Copies->SetMaterial(0, Art(Material));
	Copies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Copies->SetCastShadow(bShadow);
	Copies->SetNumCustomDataFloats(LookFloats);
	// What stays put is drawn into the shadows once.
	Copies->SetMobility(Parent == BigWheel ? EComponentMobility::Movable : EComponentMobility::Static);
	Copies->SetupAttachment(Parent);
	Copies->RegisterComponent();
	if (bSmall)
	{
		// Hundreds of specks of light only add noise to the bounced light.
		Copies->SetAffectDynamicIndirectLighting(false);
	}
	Copies->AddInstances(Batch.Places, false);
	for (int32 i = 0; i < Batch.Places.Num(); ++i)
	{
		Copies->SetCustomData(i, MakeArrayView(Batch.Looks).Slice(i * LookFloats, LookFloats), i == Batch.Places.Num() - 1);
	}
	Batch = FBatch();
}

USpotLightComponent* ADHFair::AddSpot(const Vec3& From, const Vec3& To, const FLinearColor& Color, float Candelas, float Reach, float Angle, bool bShadow)
{
	if (!bLit)
	{
		return nullptr;
	}
	USpotLightComponent* Light = NewObject<USpotLightComponent>(this);
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(RootComponent);
	Light->SetRelativeLocationAndRotation(DHConvert::Position(From), DHConvert::Direction(To - From).Rotation());
	Light->RegisterComponent();
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(Candelas * LampShare);
	Light->SetLightColor(Color);
	Light->SetAttenuationRadius(Reach * 100.0f);
	Light->SetOuterConeAngle(Angle);
	Light->SetInnerConeAngle(Angle * 0.6f);
	Light->SetCastShadows(bShadow);
	return Light;
}

// --- Light towers ---------------------------------------------------------------

void ADHFair::BuildTowers()
{
	const double Outside = Oval.track_width * 0.5 + 7.0;
	const std::vector<dh::port::OvalTrack::Loop> Loops = Oval.loops(Oval.track_width * 0.5);
	const int32 Count = Oval.arena ? 2 * UE_ARRAY_COUNT(ArenaTowers) : Oval.made ? FMath::Clamp(FMath::RoundToInt32(Oval.lap_length() / 110.0), 8, 22) : Oval.circuit == dh::port::Road::kCounty ? LongTowerCount : TowerCount;
	const int32 Each = Count / int32(Loops.size());
	for (int32 i = 0; i < Count; ++i)
	{
		const dh::port::OvalTrack::Loop& Loop = Loops[i / Each];
		double Along = !Oval.arena ? Loop.from + (Loop.to - Loop.from) * (i % Each + 0.5) / Each
			: (i / 3) * Oval.lap_length() * 0.5 + Oval.straight_length + Oval.turn_length() * ArenaTowers[i % 3];
		for (const double Aside : {0.0, 6.0, -6.0, 12.0, -12.0, 18.0, -18.0})
		{
			if (Free(Oval.point_at(Along + Aside, Outside * Loop.side), 0.8))
			{
				Along += Aside;
				break;
			}
		}
		const Vec3 Base = Oval.point_at(Along, Outside * Loop.side);
		const Pose Tower = Facing(Base, Oval.point_at(Along) - Base);
		const FLinearColor Mast(0.3f, 0.3f, 0.32f);
		// Tubes that get thinner, on a foot of concrete, and a grating below the lamps to work from.
		const double Tubes[][2] = {{0.46, 0.0}, {0.36, 0.38}, {0.27, 0.72}, {0.0, 1.0}};
		for (int32 Part = 0; Part < 3; ++Part)
		{
			const double From = Tubes[Part][1] * TowerHeight - (Part ? 0.3 : 0.5), To = Tubes[Part + 1][1] * TowerHeight;
			Pipes.Add(Place(In(Tower, {0.0, (From + To) * 0.5, 0.0}), {Tubes[Part][0], To - From, Tubes[Part][0]}), Mast, 0.5f, 0.7f);
		}
		Concrete.Add(Place(In(Tower, {0.0, 0.1, 0.0}), {1.1, 0.5, 1.1}), FLinearColor::White);
		Boxes.Add(Place(In(Tower, {0.0, TowerHeight - 1.25, 0.0}), {2.6, 0.05, 0.9}), Mast, 0.6f, 0.6f);
		const Pose Head = In(Tower, {0.0, TowerHeight, 0.0}, Right, FMath::DegreesToRadians(-30.0));
		Boxes.Add(Place(Head, {3.4, 1.5, 0.25}), FLinearColor(0.12f, 0.12f, 0.12f), 0.6f, 0.4f);
		for (int32 Lamp = 0; Lamp < 8; ++Lamp)
		{
			// Round lamps in two rows, facing the track.
			const Pose At = In(Head, {-1.2 + 0.8 * (Lamp % 4), Lamp < 4 ? 0.36 : -0.36, -0.16}, Right, UE_DOUBLE_HALF_PI);
			Pipes.Add(Place(At, {0.6, 0.12, 0.6}), FLinearColor(1.0f, 0.94f, 0.82f), 0.3f, 0.0f, bLit ? 30.0f * FMath::Min(LampShare * 1.5f, 1.0f) : 0.0f);
		}
		if (USpotLightComponent* Light = AddSpot(Tower.origin + Up * (TowerHeight - 0.4) - Tower.back * 0.6, Oval.point_at(Along, -2.0 * Loop.side),
				FLinearColor(1.0f, 0.93f, 0.8f), TowerCandelas, 95.0f, 62.0f, true))
		{
			Light->SetSourceRadius(60.0f);
			Light->SetVolumetricScatteringIntensity(1.6f);
			Towers.Add(Light);
		}
	}
}

// --- Catch fence and string lights ----------------------------------------------

void ADHFair::BuildFence()
{
	const dh::port::Outline Wall = dh::port::outlines(Oval, (Oval.track_width + Oval.wall_thickness) * 0.5)[0];
	const double Bottom = Oval.wall_height;
	const int32 Steps = FMath::RoundToInt(Wall.length() / 2.0);
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<int32> Triangles;
	for (int32 i = 0; i <= Steps; ++i)
	{
		const double Along = Wall.length() * i / Steps;
		const Pose At = Wall.at(Along);
		for (const double Height : {0.0, FenceHeight})
		{
			Vertices.Add(DHConvert::Position(At.origin + At.up * (Bottom + Height)));
			Normals.Add(DHConvert::Direction(-At.right));
			UVs.Add(FVector2D(Along, Height));
		}
		if (i > 0)
		{
			const int32 Last = Vertices.Num() - 1;
			Triangles.Append({Last - 3, Last - 2, Last - 1, Last - 1, Last - 2, Last});
		}
	}
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this);
	Mesh->SetupAttachment(RootComponent);
	Mesh->RegisterComponent();
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetVisibleInRayTracing(false);
	Mesh->SetAffectDynamicIndirectLighting(false);
	Mesh->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	Mesh->SetMaterial(0, Art(TEXT("M_Fence")));

	const int32 Posts = FMath::FloorToInt(Wall.length() / FencePostSpacing);
	for (int32 i = 0; i < Posts; ++i)
	{
		const Pose At = Wall.at(Wall.length() * i / Posts);
		const Pose Next = Wall.at(Wall.length() * (i + 1) / Posts);
		const Vec3 Top = At.origin + At.up * (Bottom + FenceHeight);
		const Vec3 NextTop = Next.origin + Next.up * (Bottom + FenceHeight);
		Pipes.Add(Place(In(At, {0.0, Bottom + FenceHeight * 0.5, 0.0}), {0.07, FenceHeight + 0.1, 0.07}), Steel, 0.4f, 0.8f);
		Pipes.Add(Place(Between(Top, NextTop), {0.05, (NextTop - Top).length(), 0.05}), Steel, 0.4f, 0.8f);
	}
}

void ADHFair::BuildStringLights()
{
	const FLinearColor Fair[] = {{1.0f, 0.12f, 0.06f}, {1.0f, 0.6f, 0.14f}, {0.12f, 0.8f, 0.16f}, {0.12f, 0.28f, 1.0f}, {1.0f, 0.24f, 0.7f}};
	const FLinearColor Christmas[] = {{1.0f, 0.05f, 0.03f}, {0.06f, 0.8f, 0.08f}, {1.0f, 0.65f, 0.2f}, {1.0f, 0.05f, 0.03f}, {0.1f, 0.25f, 1.0f}};
	const dh::port::Outline Wall = dh::port::outlines(Oval, (Oval.track_width + Oval.wall_thickness) * 0.5)[0];
	const double Top = Oval.wall_height + FenceHeight - 0.05;
	const int32 Count = FMath::FloorToInt(Wall.length());
	Vec3 Last;
	for (int32 i = 0; i <= Count; ++i)
	{
		const double Along = Wall.length() * i / Count;
		const Pose At = Wall.at(Along);
		const double Sag = 0.32 * FMath::Sin(UE_DOUBLE_PI * FMath::Fmod(Along, FencePostSpacing) / FencePostSpacing);
		const Vec3 Here = At.origin + At.up * (Top - Sag);
		if (i > 0)
		{
			Pose Bulb;
			Bulb.origin = Here - Up * 0.07;
			Bulbs.Add(Place(Bulb, {0.09, 0.11, 0.09}), (bSnowy ? Christmas : Fair)[i % 5], 0.3f, 0.0f, bLit ? 12.0f * LampShare : 0.3f);
			Pipes.Add(Place(Between(Last, Here), {0.014, (Here - Last).length(), 0.014}), FLinearColor(0.02f, 0.02f, 0.02f), 0.6f);
		}
		Last = Here;
	}
}

// --- Grandstand and crowd -------------------------------------------------------

void ADHFair::BuildGrandstand()
{
	int32 Seed = 99;
	for (const dh::port::OvalTrack::Stand& Stand : Oval.stands())
	{
		BuildGrandstand(Stand.at, Stand.length, Seed--);
	}
}

void ADHFair::BuildGrandstand(const Pose& Stand, double Length, int32 Seed)
{
	const double First = Oval.track_width * 0.5 + 3.0;
	for (int32 Tier = 0; Tier < Tiers; ++Tier)
	{
		const double Seat = SeatHeight(Tier);
		const double Out = First + Tier * TierDepth;
		Concrete.Add(Place(In(Stand, {Out, Seat * 0.5, 0.0}), {TierDepth, Seat, Length}), FLinearColor::White);
		Boxes.Add(Place(In(Stand, {Out + 0.3, Seat + 0.42, 0.0}), {0.35, 0.05, Length}), FLinearColor(0.66f, 0.67f, 0.68f), 0.35f, 0.85f);
	}
	const double RoofHeight = SeatHeight(Tiers) + 3.5;
	const Pose Roof = In(Stand, {First + Tiers * 0.6, RoofHeight, 0.0});
	const double Deep = Tiers * TierDepth + 2.0;
	const FVector Slope = DHConvert::Direction(Stand.right);
	Roofs.Add(Place(Roof, {Deep, 0.05, Length + 2.0}), FLinearColor(float(Slope.X), float(Slope.Y), 1.0f), 0.5f);  // M_Roof wants to know which way the sheets lie
	// What carries the sheets: purlins along it, and a board that hides their ends from the track.
	const FLinearColor Frame(0.3f, 0.3f, 0.32f);
	for (int32 i = 0; i < 5; ++i)
	{
		Boxes.Add(Place(In(Roof, {(i / 4.0 - 0.5) * (Deep - 0.7), -0.09, 0.0}), {0.07, 0.13, Length + 1.8}), Frame, 0.6f, 0.5f);
	}
	for (const double Edge : {-0.5, 0.5})
	{
		Boxes.Add(Place(In(Roof, {Edge * Deep, -0.1, 0.0}), {0.04, 0.34, Length + 2.04}), FLinearColor(0.62f, 0.58f, 0.5f), 0.6f, 0.1f);
	}
	if (bSnowy)
	{
		Boxes.Add(Place(In(Roof, {0.0, 0.16, 0.0}), {Tiers * TierDepth + 2.0, 0.22, Length + 2.0}), FLinearColor(0.85f, 0.87f, 0.9f), 0.8f);
	}
	const int32 Columns = FMath::FloorToInt(Length / 8.0) + 1;
	for (int32 i = 0; i < Columns; ++i)
	{
		const double At = -Length * 0.5 + i * Length / (Columns - 1);
		Boxes.Add(Place(In(Stand, {First + Tiers * TierDepth + 0.3, RoofHeight * 0.5, At}), {0.18, RoofHeight, 0.18}), Frame, 0.6f, 0.5f);
		// A beam out to the front edge, and a strut under it.
		Boxes.Add(Place(In(Roof, {0.0, -0.27, At}), {Deep - 0.1, 0.22, 0.12}), Frame, 0.6f, 0.5f);
		const Vec3 Foot = Stand.to_world({First + Tiers * TierDepth + 0.3, RoofHeight - 2.0, At}), Top = Stand.to_world({First + Tiers * TierDepth - 1.9, RoofHeight - 0.36, At});
		Boxes.Add(Place(Between(Foot, Top), {0.1, (Top - Foot).length(), 0.1}), Frame, 0.6f, 0.5f);
	}
	// Work lights under the roof's front edge, turned on the seats.
	const int32 Lights = Oval.arena ? 3 : 5;
	for (int32 i = 0; i < Lights; ++i)
	{
		const double At = ((i + 0.5) / Lights - 0.5) * Length;
		const Pose Tube = In(Stand, {First - 0.4, RoofHeight - 0.12, At});
		Boxes.Add(Place(Tube, {0.14, 0.08, 2.4}), FLinearColor(1.0f, 0.86f, 0.68f), 0.3f, 0.0f, bLit ? 10.0f : 0.0f);
		AddSpot(Tube.origin - Up * 0.15, Stand.to_world({First + 4.5, 1.2, At}), FLinearColor(1.0f, 0.82f, 0.6f), 130.0f, 18.0f, 72.0f, false);
	}
	SeatCrowd(Stand, First, Length, Seed);
}

void ADHFair::SeatCrowd(const Pose& Stand, double First, double Length, int32 Seed)
{
	// What's on their tops: white, greys, black, navy, denim, reds, orange, yellow, greens, teal, pink.
	const FLinearColor Tops[] = {{1.0f, 1.0f, 1.0f}, {0.95f, 0.93f, 0.88f}, {0.4f, 0.4f, 0.42f}, {0.06f, 0.06f, 0.065f}, {0.09f, 0.09f, 0.1f}, {0.06f, 0.09f, 0.22f}, {0.16f, 0.27f, 0.5f},
		{0.62f, 0.07f, 0.05f}, {0.38f, 0.05f, 0.06f}, {0.95f, 0.38f, 0.08f}, {0.95f, 0.72f, 0.18f}, {0.13f, 0.25f, 0.1f}, {0.27f, 0.3f, 0.15f}, {0.08f, 0.35f, 0.36f}, {0.85f, 0.4f, 0.5f}};
	const int32 Everybody[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
	const int32 LongSleeved[] = {1, 4, 6, 8, 10, 11};
	const TArrayView<const int32> Coming = bSnowy ? MakeArrayView(LongSleeved) : MakeArrayView(Everybody);
	constexpr int32 FanFloats = 10;
	constexpr float StandsAnyway = 9.0f;  // the last of fit_fans.py's clips
	TMap<int32, FBatch> Copies;
	FRandomStream Dice(Seed);
	const int32 PerRow = FMath::FloorToInt(Length / 0.62);
	int32 Beside = INDEX_NONE;
	for (int32 Tier = 0; Tier < Tiers; ++Tier)
	{
		for (int32 Seat = 0; Seat < PerRow; ++Seat)
		{
			if (Dice.FRand() > 0.82f)
			{
				continue;
			}
			// No twins next to each other.
			int32 Who = Dice.RandRange(0, Coming.Num() - 1);
			Who = Who == Beside ? (Who + 1) % Coming.Num() : Who;
			Beside = Who;
			const double Along = -Length * 0.5 + (Seat + Dice.FRandRange(0.42f, 0.58f)) * Length / PerRow;
			// On the bench, facing the track (local -x), turned up or down it a little.
			const Pose Person = In(Stand, {First + Tier * TierDepth + 0.3, SeatHeight(Tier), Along}, Up, UE_DOUBLE_HALF_PI + Dice.FRandRange(-0.16f, 0.16f));
			const FTransform At = DHConvert::Transform(Person);
			FBatch& Batch = Copies.FindOrAdd(Coming[Who]);
			const FQuat Turn = At.GetRotation() * MeshTurn;
			Batch.Places.Add(FTransform(Turn, At.GetLocation(), FVector(Dice.FRandRange(0.96f, 1.04f))));
			const FLinearColor Top = Tops[Dice.RandRange(0, UE_ARRAY_COUNT(Tops) - 1)] * Dice.FRandRange(0.85f, 1.1f);
			const float Meanwhile = Dice.FRand() < 0.1f ? StandsAnyway : float(Dice.RandRange(0, 2));
			Batch.Looks.Append({Dice.FRand(), Dice.FRand(), Meanwhile, float(Dice.FRandRange(0.8f, 1.12f)), Top.R, Top.G, Top.B,
				float(At.GetLocation().X), float(At.GetLocation().Y), float(FMath::DegreesToRadians(Turn.Rotator().Yaw))});
			++Fans;
		}
	}
	for (TPair<int32, FBatch>& Each : Copies)
	{
		const FString Name = FString::Printf(TEXT("Fan%02d"), Each.Key);
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Art/Fans/%s.%s"), *Name, *Name));
		if (!Mesh)
		{
			continue;  // LoadObject has said so
		}
		UInstancedStaticMeshComponent* Alike = NewObject<UInstancedStaticMeshComponent>(this);
		Alike->SetStaticMesh(Mesh);
		Alike->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Alike->SetNumCustomDataFloats(FanFloats);
		Alike->SetMobility(EComponentMobility::Movable);
		// What's in their shadow is the stand under its roof. Drawn again whenever
		// somebody moves, it would cost more than the crowd itself.
		Alike->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;
		// The bounced light and the reflections don't know how they move.
		Alike->SetAffectDynamicIndirectLighting(false);
		Alike->SetVisibleInRayTracing(false);
		if (UDHUserSettings::OnDeck())
		{
			Alike->bOverrideMinLOD = true;
			Alike->MinLOD = 1;
		}
		Alike->SetupAttachment(RootComponent);
		Alike->RegisterComponent();
		Alike->AddInstances(Each.Value.Places, false);
		for (int32 i = 0; i < Each.Value.Places.Num(); ++i)
		{
			Alike->SetCustomData(i, MakeArrayView(Each.Value.Looks).Slice(i * FanFloats, FanFloats), i == Each.Value.Places.Num() - 1);
		}
		for (int32 Slot = 0; Slot < Alike->GetNumMaterials(); ++Slot)
		{
			Dressed.Add(Alike->CreateDynamicMaterialInstance(Slot));
		}
	}
}

void ADHFair::Cheer(float DeltaSeconds)
{
	constexpr float Quiet = 0.14f;  // there's always somebody
	constexpr float Rise = 3.0f, Fall = 0.35f;  // 1/s
	const float Wanted = Forced >= 0.0f ? Forced : FMath::Max(Quiet, Sound ? Sound->Excitement() : 0.0f);
	Mood = FMath::FInterpConstantTo(Mood, Wanted, DeltaSeconds, Wanted > Mood ? Rise : Fall);
	// They look at whoever the camera's with.
	const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const AActor* Star = Camera ? Camera->GetViewTarget() : nullptr;
	const FVector At = Star ? Star->GetActorLocation() : FVector::ZeroVector;
	for (UMaterialInstanceDynamic* Each : Dressed)
	{
		Each->SetScalarParameterValue(TEXT("Mood"), Mood);
		Each->SetVectorParameterValue(TEXT("Focus"), FLinearColor(At));
	}
}

FVector ADHFair::BeforeStand(double Along, double Away, double High) const
{
	const std::vector<dh::port::OvalTrack::Stand> Stands = Oval.stands();
	return DHConvert::Position((Stands.empty() ? Oval.pose_at(0.0) : Stands[0].at).to_world({Oval.track_width * 0.5 + 3.0 - Away, High, Along}));
}

// --- Food booths ----------------------------------------------------------------

bool ADHFair::Free(const Vec3& At, double Radius) const
{
	return !Oval.made || Oval.made->clear(At.x, At.z, Radius);
}

TArray<Pose> ADHFair::ByHand(dh::port::PropIs What, bool bLean) const
{
	TArray<Pose> All;
	if (!Oval.made)
	{
		return All;
	}
	for (const dh::port::Road::Placed& Each : Oval.made->placed())
	{
		if (Each.what != int(What))
		{
			continue;
		}
		const auto Foot = [&](double X, double Z) { return dh::port::Land::foot(Oval, Each.at.x + X, Each.at.z + Z); };
		Pose At = In({{Each.at.x, Foot(0.0, 0.0), Each.at.z}}, {}, Up, Each.yaw);
		if (bLean)
		{
			const Vec3 Upward = Vec3{(Foot(-1.0, 0.0) - Foot(1.0, 0.0)) * 0.5, 1.0, (Foot(0.0, -1.0) - Foot(0.0, 1.0)) * 0.5}.normalized();
			const Vec3 Side = Upward.cross(At.back).normalized();
			At = {At.origin, Side, Upward, Side.cross(Upward)};
		}
		All.Add(At);
	}
	return All;
}

void ADHFair::BuildBooths()
{
	int32 Mine = 0;
	for (const Pose& Booth : ByHand(dh::port::PropIs::Booth))
	{
		BuildBooth(Booth, FLinearColor::MakeFromHSV8(uint8(Mine * 79 % 256), 205, 225), Mine < MostLitBooths);
		++Mine;
	}
	// Around the outside of the last turn.
	constexpr int32 Count = 5;
	const FLinearColor Signs[Count] = {{1.0f, 0.1f, 0.05f}, {1.0f, 0.65f, 0.05f}, {0.1f, 0.55f, 1.0f}, {0.8f, 0.12f, 1.0f}, {0.15f, 1.0f, 0.15f}};
	// To the left, so that it's the outside of the lap too: past a bend to the right there may be more of the road.
	const std::vector<dh::port::OvalTrack::Turn> Turns = Oval.turns();
	const auto Left = Oval.made ? std::find_if(Turns.rbegin(), Turns.rend(), [](const dh::port::OvalTrack::Turn& Each) { return Each.side > 0.0; }) : Turns.rbegin();
	const dh::port::OvalTrack::Turn Last = Left != Turns.rend() ? *Left : Turns.back();
	const double Around = FMath::Min(Last.length, UE_DOUBLE_PI * Last.radius);  // its middle half circle, if it's more
	const double TurnStart = Last.from + (Last.length - Around) * 0.5;
	for (int32 i = 0; i < Count; ++i)
	{
		const double Along = TurnStart + Around * (i + 0.5) / Count;
		const Vec3 At = Oval.point_at(Along, Oval.track_width * 0.5 + (Oval.arena ? 14.0 : 9.0));  // behind the arena's light towers
		if (Free(At, 2.8))
		{
			BuildBooth(Facing(At, Oval.point_at(Along) - At), Signs[i], true);
		}
	}
}

void ADHFair::BuildBooth(const Pose& Booth, const FLinearColor& Sign, bool bLight)
{
	constexpr int32 Stripes = 9;
	{
		// On the slope behind the wall it stands on blocks.
		if (Booth.origin.y > 0.05)
		{
			Boxes.Add(Place(In(Booth, {0.0, -0.75, 0.0}), {3.9, 1.5, 2.9}), FLinearColor(0.12f, 0.09f, 0.06f), 0.9f);
		}
		Planks.Add(Place(In(Booth, {0.0, 1.3, 0.0}), {4.0, 2.6, 3.0}), FLinearColor::White);
		Boxes.Add(Place(In(Booth, {0.0, 1.65, -1.5}), {3.2, 1.0, 0.04}), FLinearColor(1.0f, 0.62f, 0.3f), 0.5f, 0.0f, bLit ? 1.6f : 0.05f);
		Boxes.Add(Place(In(Booth, {0.0, 1.1, -1.7}), {3.5, 0.07, 0.5}), FLinearColor(0.2f, 0.12f, 0.06f), 0.6f);
		constexpr double Width = 4.4 / Stripes;
		for (int32 Stripe = 0; Stripe < Stripes; ++Stripe)
		{
			const Pose Cloth = In(Booth, {(Stripe + 0.5) * Width - 2.2, 2.5, -2.0}, Right, FMath::DegreesToRadians(-15.0));
			Boxes.Add(Place(Cloth, {Width, 0.05, 1.6}), Stripe % 2 == 0 ? Sign * 0.6f : FLinearColor(0.7f, 0.67f, 0.6f), 0.9f);
		}
		if (bSnowy)
		{
			Boxes.Add(Place(In(Booth, {0.0, 2.7, 0.0}), {4.0, 0.22, 3.0}), FLinearColor(0.85f, 0.87f, 0.9f), 0.8f);
		}
		// A row of bulbs round a painted board, rather than one glowing slab.
		Boxes.Add(Place(In(Booth, {0.0, 3.2, -1.4}), {3.0, 0.6, 0.1}), Sign * 0.5f, 0.5f, 0.0f, bLit ? 0.5f : 0.0f);
		for (int32 Bulb = 0; Bulb < 14; ++Bulb)
		{
			for (const double Row : {2.86, 3.54})
			{
				Bulbs.Add(Place(In(Booth, {-1.56 + Bulb * 0.24, Row, -1.47}), {0.08, 0.08, 0.08}), FLinearColor(1.0f, 0.75f, 0.4f), 0.3f, 0.0f, bLit ? 14.0f : 0.3f);
			}
		}
		if (bLight)
		{
			AddSpot(Booth.to_world({0.0, 2.35, -1.6}), Booth.to_world({0.0, 0.0, -3.0}), FMath::Lerp(Sign, FLinearColor(1.0f, 0.8f, 0.6f), 0.6f), 25.0f, 10.0f, 78.0f, false);
		}
	}
}

// --- Ferris wheel ---------------------------------------------------------------

void ADHFair::BuildFerrisWheel()
{
	const Pose Stand = Facing(dh::port::Land::wheel(Oval), -Back);
	const Vec3 Hub{0.0, WheelRadius + 2.0, 0.0};
	const FLinearColor Frame(0.4f, 0.4f, 0.45f);
	for (const double Side : {-1.0, 1.0})
	{
		for (const double Lean : {-1.0, 1.0})
		{
			const Vec3 Foot = Stand.to_world({Lean * 6.5, -0.2, Side * 2.6});
			const Vec3 Top = Stand.to_world(Hub + Vec3{0.0, 0.0, Side * 1.7});
			Boxes.Add(Place(Between(Foot, Top), {0.45, (Top - Foot).length(), 0.45}), Frame, 0.5f, 0.5f);
		}
	}
	BigWheel->SetRelativeLocation(DHConvert::Position(Stand.to_world(Hub)));

	// The rest turns with the wheel, so it's laid out round the hub.
	FBatch Bars;
	FBatch Lamps;
	FBatch Cabins;
	constexpr int32 Spokes = 16;
	constexpr int32 Rim = 96;
	const auto OnRim = [](double Angle, double Radius, double Side) { return Vec3{FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, Side}; };
	for (const double Side : {-1.1, 1.1})
	{
		for (int32 i = 0; i < Spokes; ++i)
		{
			const double Angle = UE_DOUBLE_TWO_PI * i / Spokes;
			Bars.Add(Place(Between({0.0, 0.0, Side}, OnRim(Angle, WheelRadius, Side)), {0.1, WheelRadius, 0.1}), Frame, 0.45f, 0.6f);
			for (int32 k = 1; k < 9; ++k)
			{
				Pose At;
				At.origin = OnRim(Angle, WheelRadius * k / 9.0, Side * 1.08);
				Lamps.Add(Place(At, {0.16, 0.16, 0.16}), FLinearColor(1.0f, 0.62f, 0.25f), 0.3f, 0.0f, bLit ? 10.0f : 0.3f);
			}
		}
		for (int32 i = 0; i < Rim; ++i)
		{
			const Vec3 A = OnRim(UE_DOUBLE_TWO_PI * i / Rim, WheelRadius, Side);
			const Vec3 B = OnRim(UE_DOUBLE_TWO_PI * (i + 1) / Rim, WheelRadius, Side);
			Bars.Add(Place(Between(A, B), {0.14, (B - A).length(), 0.14}), Frame, 0.45f, 0.6f);
			Pose At;
			At.origin = OnRim(UE_DOUBLE_TWO_PI * i / Rim, WheelRadius, Side * 1.1);
			Lamps.Add(Place(At, {0.26, 0.26, 0.26}), FLinearColor::MakeFromHSV8(uint8(i * 255 / Rim), 220, 255), 0.3f, 0.0f, bLit ? 12.0f : 0.3f);
		}
	}
	for (int32 i = 0; i < Spokes; ++i)
	{
		const double Angle = UE_DOUBLE_TWO_PI * (i + 0.5) / Spokes;
		Pose At;
		At.origin = OnRim(Angle, WheelRadius, 0.0);
		Cabins.Add(Place(At, {1.5, 1.5, 1.7}), FLinearColor::MakeFromHSV8(uint8(i * 255 / Spokes), 200, 130), 0.4f, 0.2f, bLit ? 0.15f : 0.0f);
	}
	Commit(Bars, TEXT("Cylinder"), TEXT("M_Props"), BigWheel, false);
	Commit(Lamps, TEXT("Sphere"), TEXT("M_Props"), BigWheel, false, true);
	Commit(Cabins, TEXT("Sphere"), TEXT("M_Props"), BigWheel, false);
	if (bLit)
	{
		UPointLightComponent* Glow = NewObject<UPointLightComponent>(this);
		Glow->SetMobility(EComponentMobility::Movable);
		Glow->SetupAttachment(RootComponent);
		Glow->SetRelativeLocation(DHConvert::Position(Stand.to_world(Hub + Vec3{0.0, 0.0, 8.0})));
		Glow->RegisterComponent();
		Glow->SetIntensityUnits(ELightUnits::Candelas);
		Glow->SetIntensity(250.0f * LampShare);
		Glow->SetLightColor(FLinearColor(1.0f, 0.55f, 0.35f));
		Glow->SetAttenuationRadius(4500.0f);
		Glow->SetSourceRadius(400.0f);
		Glow->SetCastShadows(false);
	}
}

// --- Parked cars ----------------------------------------------------------------

void ADHFair::BuildParking()
{
	// Everyday colours: silvers, black, white, dark reds and blues, beige.
	const FLinearColor Paints[] = {{0.5f, 0.5f, 0.51f}, {0.03f, 0.03f, 0.035f}, {0.75f, 0.75f, 0.73f}, {0.3f, 0.05f, 0.04f},
		{0.06f, 0.1f, 0.24f}, {0.25f, 0.27f, 0.2f}, {0.55f, 0.47f, 0.34f}, {0.14f, 0.15f, 0.16f}};
	const dh::port::BodyStyle Styles[] = {dh::port::BodyStyle::Sedan, dh::port::BodyStyle::Wagon, dh::port::BodyStyle::Hatch};
	constexpr int32 PaintCount = UE_ARRAY_COUNT(Paints);
	constexpr double BodyHeight = 0.62;
	constexpr double TyreRadius = 0.36;
	TArray<FTransform> Bodies[UE_ARRAY_COUNT(Styles)][PaintCount];
	TArray<FTransform> Wheels;
	FRandomStream Dice(2024);
	const double Out = dh::port::Land::parking(Oval);
	const auto Park = [&](const Pose& Car) {
		const int32 Style = Dice.RandRange(0, UE_ARRAY_COUNT(Styles) - 1);
		const FTransform At = DHConvert::Transform(Car);
		Bodies[Style][Dice.RandRange(0, PaintCount - 1)].Add(FTransform(At.GetRotation() * MeshTurn, At.GetLocation()));
		const dh::port::Chassis Chassis(dh::port::car_setup(Styles[Style]).params);
		for (int32 k = 0; k < dh::vehicle::kWheelCount; ++k)
		{
			Vec3 Hub = Chassis.mount(k);
			Hub.y = TyreRadius - BodyHeight;
			Wheels.Add(FTransform(At.GetRotation() * MeshTurn, DHConvert::Position(Car.to_world(Hub))));
		}
	};
	for (const Pose& Mine : ByHand(dh::port::PropIs::Car, true))
	{
		Park(In(Mine, {0.0, BodyHeight, 0.0}));
	}
	for (int32 Row = 0; Row < 4; ++Row)
	{
		for (int32 i = 0; i < 22; ++i)
		{
			if (Dice.FRand() < 0.25f)
			{
				continue;
			}
			// Rows along the front straight, outside the fence, facing in and out by turns.
			const double Yaw = (Row % 2 == 0 ? UE_DOUBLE_HALF_PI : -UE_DOUBLE_HALF_PI) + Dice.FRandRange(-0.08f, 0.08f);
			const Pose Car = In({{Out + Row * 7.0, BodyHeight, -44.0 + i * 3.2 + Dice.FRandRange(-0.3f, 0.3f)}}, {}, Up, Yaw);
			if (Free(Car.origin, 2.4))
			{
				Park(Car);
			}
		}
	}
	const auto Copies = [this](const FString& Name, const TArray<FTransform>& Places, bool bNeeded) -> UInstancedStaticMeshComponent* {
		UStaticMesh* Its = DHBody::Mesh(Name, bNeeded);
		if (!Its)
		{
			return nullptr;
		}
		UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this);
		Component->SetStaticMesh(Its);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetMobility(EComponentMobility::Static);
		Component->SetupAttachment(RootComponent);
		Component->RegisterComponent();
		Component->AddInstances(Places, false);
		return Component;
	};
	Copies(TEXT("Wheel"), Wheels, true);
	// What can come off a car is a mesh of its own, all of them in the body's space. A Deck does without most of them.
	const TCHAR* const Pieces[] = {TEXT(""), TEXT("_HoodPanel"), TEXT("_WingFL"), TEXT("_WingFR"), TEXT("_WingRL"), TEXT("_WingRR"), TEXT("_TrunkPanel"),
		TEXT("_FrontBumper"), TEXT("_RearBumper"), TEXT("_MirrorL"), TEXT("_Glass"), TEXT("_TrunkPanel_Glass"), TEXT("_Inside")};
	const int32 PieceCount = UDHUserSettings::OnDeck() ? 7 : UE_ARRAY_COUNT(Pieces);
	for (int32 Paint = 0; Paint < PaintCount; ++Paint)
	{
		UMaterialInstanceDynamic* Coat = UMaterialInstanceDynamic::Create(Art(TEXT("M_CarPaint")), this);
		Coat->SetVectorParameterValue(TEXT("Tint"), Paints[Paint]);
		for (int32 Style = 0; Style < UE_ARRAY_COUNT(Styles); ++Style)
		{
			if (Bodies[Style][Paint].IsEmpty())
			{
				continue;
			}
			for (int32 Piece = 0; Piece < PieceCount; ++Piece)
			{
				UInstancedStaticMeshComponent* Cars = Copies(UTF8_TO_TCHAR(dh::port::car_setup(Styles[Style]).name) + FString(Pieces[Piece]), Bodies[Style][Paint], Piece == 0);
				if (!Cars)
				{
					continue;
				}
				if (FString(Pieces[Piece]).EndsWith(TEXT("_Glass")))
				{
					Cars->SetCastShadow(false);
					Cars->SetVisibleInRayTracing(false);
				}
				// All one colour: these belong to people who look after them.
				const TArray<FName> Slots = Cars->GetMaterialSlotNames();
				for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
				{
					const FString Name = Slots[Slot].ToString();
					if (Name.StartsWith(TEXT("Paint")) || Name.StartsWith(TEXT("Primer")) || Name.StartsWith(TEXT("Rust")))
					{
						Cars->SetMaterial(Slot, Coat);
					}
				}
			}
		}
	}
}

// --- Trackside ------------------------------------------------------------------

void ADHFair::BuildTyresAndBales()
{
	FRandomStream Dice(77);
	// Tyres stacked by hand along the inside: a little off-centre and tilted.
	TArray<FTransform> Tyres;
	const double Inside = -Oval.track_width * 0.5 - Oval.wall_thickness - 0.6;
	TArray<Vec3> Stacks;
	for (const dh::port::Outline& Line : dh::port::outlines(Oval, Inside))
	{
		const int32 Count = FMath::FloorToInt(Line.length() / 5.0);
		for (int32 i = 0; i < Count; ++i)
		{
			const Vec3 At = Line.at(Line.length() * i / Count).origin;
			if (Free(At, 0.6))
			{
				Stacks.Add(At);
			}
		}
	}
	for (const Pose& Mine : ByHand(dh::port::PropIs::Tyres))
	{
		Stacks.Add(Mine.origin);
	}
	for (const Vec3& Base : Stacks)
	{
		for (int32 Level = 0; Level < 4; ++Level)
		{
			Pose Tyre;
			Tyre.origin = Base + Vec3{Dice.FRandRange(-0.05f, 0.05f), 0.13 + Level * 0.25, Dice.FRandRange(-0.05f, 0.05f)};
			// Lying down: the axle upright.
			const FTransform At = DHConvert::Transform(In(Tyre, {}, Back, UE_DOUBLE_HALF_PI + Dice.FRandRange(-0.05f, 0.05f)));
			Tyres.Add(FTransform(At.GetRotation() * MeshTurn, At.GetLocation()));
		}
	}
	UInstancedStaticMeshComponent* Pile = NewObject<UInstancedStaticMeshComponent>(this);
	Pile->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Art/Cars/Wheel.Wheel")));
	for (int32 Slot = 0; Slot < Pile->GetNumMaterials(); ++Slot)
	{
		Pile->SetMaterial(Slot, Art(TEXT("M_CarTyre")));
	}
	Pile->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pile->SetMobility(EComponentMobility::Static);
	Pile->SetupAttachment(RootComponent);
	Pile->RegisterComponent();
	Pile->AddInstances(Tyres, false);

	const auto Straw = [&Dice] { return FLinearColor(0.42f, 0.29f, 0.11f) * Dice.FRandRange(0.7f, 1.15f); };
	for (const Pose& Mine : ByHand(dh::port::PropIs::Hay, true))
	{
		Boxes.Add(Place(In(Mine, {0.0, 0.24, 0.0}), {1.05, 0.48, 0.5}), Straw(), 1.0f);
	}
	// Hay bales behind the wall on the inside of every turn, some stacked.
	for (const dh::port::OvalTrack::Turn& Turn : Oval.turns())
	{
		const double Start = Turn.from;
		for (double Along = 4.0; Along < Turn.length - 4.0; Along += 1.35 * Turn.radius / (Turn.radius + Inside - 0.9))
		{
			if (Dice.FRand() > 0.72f)
			{
				continue;
			}
			const Pose At = Oval.pose_at(Start + Along, (Inside - 0.9) * Turn.side);
			if (!Free(At.origin, 0.6))
			{
				continue;
			}
			Boxes.Add(Place(In(At, {0.0, 0.24, 0.0}, Up, Dice.FRandRange(-0.12f, 0.12f)), {0.5, 0.48, 1.05}), Straw(), 1.0f);
			if (Dice.FRand() < 0.3f)
			{
				Boxes.Add(Place(In(At, {0.0, 0.72, 0.0}, Up, Dice.FRandRange(-0.25f, 0.25f)), {0.5, 0.48, 1.05}), Straw(), 1.0f);
			}
		}
	}
}

void ADHFair::BuildGantry()
{
	// A truss over the start line on two lattice legs outside the walls.
	const Pose Line = Facing({Oval.point_at(0.0).x, 0.0, Oval.point_at(0.0).z}, -Oval.pose_at(0.0).back);
	const double Across = Oval.track_width * 0.5 + Oval.wall_thickness + 0.7;
	const double Height = GantryHeight + Oval.height_at(0.0, Oval.track_width * 0.5);
	constexpr double W = 0.3;
	const auto Bar = [this, &Line](const Vec3& From, const Vec3& To, double Thickness) {
		const Vec3 A = Line.to_world(From);
		const Vec3 B = Line.to_world(To);
		Boxes.Add(Place(Between(A, B), {Thickness, (B - A).length(), Thickness}), Steel, 0.45f, 0.7f);
	};
	for (const double X : {-W, W})
	{
		for (const double Z : {-W, W})
		{
			Bar({-Across - W, Height + X, Z}, {Across + W, Height + X, Z}, 0.07);
			Bar({-Across + X, 0.0, Z}, {-Across + X, Height + W, Z}, 0.07);
			Bar({Across + X, 0.0, Z}, {Across + X, Height + W, Z}, 0.07);
		}
	}
	const int32 Bays = FMath::FloorToInt(Across * 2.0 / 0.9);
	for (const double Z : {-W, W})
	{
		for (int32 i = 0; i < Bays; ++i)
		{
			const double Rise = i % 2 == 0 ? W : -W;
			Bar({-Across + Across * 2.0 * i / Bays, Height - Rise, Z}, {-Across + Across * 2.0 * (i + 1) / Bays, Height + Rise, Z}, 0.035);
		}
		for (const double Side : {-Across, Across})
		{
			for (int32 i = 0; i < 7; ++i)
			{
				const double Lean = i % 2 == 0 ? W : -W;
				Bar({Side - Lean, Height * i / 7.0, Z}, {Side + Lean, Height * (i + 1) / 7.0, Z}, 0.035);
			}
		}
	}
	// Chequered boards front and back.
	constexpr int32 Columns = 30;
	constexpr int32 Rows = 3;
	constexpr double Cell = 0.4;
	for (const double Z : {-0.4, 0.4})
	{
		for (int32 i = 0; i < Columns * Rows; ++i)
		{
			const int32 Column = i % Columns;
			const int32 Row = i / Columns;
			const bool bWhite = (Column + Row) % 2 == 0;
			Boxes.Add(Place(In(Line, {(Column + 0.5 - Columns * 0.5) * Cell, Height + (Row - 1) * Cell, Z}), {Cell, Cell, 0.03}),
				bWhite ? FLinearColor(0.75f, 0.74f, 0.7f) : FLinearColor(0.02f, 0.02f, 0.02f), 0.6f);
		}
	}
}
