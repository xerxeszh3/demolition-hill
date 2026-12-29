// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHLand.h"

#include "Async/ParallelFor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"

#include "DHConvert.h"
#include "DHSettings.h"
#include "DHTrack.h"
#include "DemolitionHill.h"

using dh::port::Cover;
using dh::port::Item;
using dh::port::Land;
using dh::port::Pose;
using dh::port::Scenery;
using dh::port::Thing;
using dh::port::Vec3;

// Metres and the simulation's axes, as in DHFair.cpp.
namespace
{
	constexpr double NearReach = 640.0;  // what the finer of the maps shows each way
	constexpr double FarReach = 5120.0;
	constexpr double GroundDrop = 0.03;  // as DHTrack.cpp has it
	constexpr double DeckClose = 110.0;  // where a Deck gets by with simpler trees

	const Vec3 Up{0.0, 1.0, 0.0};
	const Vec3 Right{1.0, 0.0, 0.0};
	const Vec3 Back{0.0, 0.0, 1.0};
	// How the imported meshes lie (see DHCar.cpp).
	const FQuat MeshTurn(FVector::UpVector, UE_DOUBLE_HALF_PI);

	/** What M_Built (import_art.py) knows to draw. On something round it's ten more. */
	enum EStuff { Brick, Bands, Glass, Works, Ribs, Boards, Logs, Slates, Plain, Round = 10 };

	Pose In(const Pose& Parent, const Vec3& Local, const Vec3& Axis = {0.0, 1.0, 0.0}, double Angle = 0.0)
	{
		return {Parent.to_world(Local), Parent.turn(Right.rotated(Axis, Angle)), Parent.turn(Up.rotated(Axis, Angle)), Parent.turn(Back.rotated(Axis, Angle))};
	}

	/** Its maps, kept: they take a moment to work out, and there's a new level for every round. */
	struct FMaps
	{
		int32 Size = 0;
		TArray<FColor> Near, Far, Slope;
		std::shared_ptr<const dh::port::Road> Of;  // the drawn one
	};
	FMaps Kept[Land::kLands];

	UTexture2D* MakeTexture(const TArray<FColor>& Pixels, int32 Size, bool bColor)
	{
		UTexture2D* Made = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
		Made->SRGB = bColor;
		Made->AddressX = Made->AddressY = TA_Clamp;
		Made->NeverStream = true;
		FTexturePlatformData* Data = Made->GetPlatformData();
		TArray<FColor> Level = Pixels;
		for (int32 Wide = Size, Step = 0; Wide >= 1; Wide /= 2, ++Step)
		{
			if (Step > 0)
			{
				// Half as large: the average of every four.
				TArray<FColor> Next;
				Next.SetNumUninitialized(Wide * Wide);
				for (int32 i = 0; i < Next.Num(); ++i)
				{
					const int32 At = (i / Wide) * 2 * (Wide * 2) + (i % Wide) * 2;
					const FColor Four[] = {Level[At], Level[At + 1], Level[At + Wide * 2], Level[At + Wide * 2 + 1]};
					int32 Sum[4] = {2, 2, 2, 2};
					for (const FColor& One : Four)
					{
						Sum[0] += One.R;
						Sum[1] += One.G;
						Sum[2] += One.B;
						Sum[3] += One.A;
					}
					Next[i] = FColor(uint8(Sum[0] / 4), uint8(Sum[1] / 4), uint8(Sum[2] / 4), uint8(Sum[3] / 4));
				}
				Level = MoveTemp(Next);
				Data->Mips.Add(new FTexture2DMipMap(Wide, Wide, 1));
				Data->Mips[Step].BulkData.Lock(LOCK_READ_WRITE);
				Data->Mips[Step].BulkData.Realloc(int64(Level.Num()) * sizeof(FColor));
				Data->Mips[Step].BulkData.Unlock();
			}
			void* To = Data->Mips[Step].BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(To, Level.GetData(), int64(Level.Num()) * sizeof(FColor));
			Data->Mips[Step].BulkData.Unlock();
		}
		Made->UpdateResource();
		return Made;
	}
}

/** Copies of one mesh, and the numbers each brings for its material. */
struct ADHLand::FPile
{
	TArray<FTransform> Places;
	TArray<float> Numbers;
	int32 Each = 0;

	void Add(const FTransform& Where, std::initializer_list<float> Its)
	{
		Places.Add(Where);
		Numbers.Append(Its);
		Each = int32(Its.size());
	}
};

ADHLand::ADHLand()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
	Ground = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Ground"));
	Ground->SetupAttachment(RootComponent);
	Ground->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ground->SetCastShadow(false);  // what's steep is dark by itself
}

UMaterialInstanceDynamic* ADHLand::Look(const TCHAR* Name)
{
	TObjectPtr<UMaterialInstanceDynamic>& Its = Looks.FindOrAdd(Name);
	if (!Its)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Art/Materials/%s.%s"), Name, Name));
		if (!Base)
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("No material %s: run Scripts/import_art.py"), Name);
			return nullptr;
		}
		Its = UMaterialInstanceDynamic::Create(Base, this);
		Its->SetScalarParameterValue(TEXT("Snow"), bSnowy ? 1.0f : 0.0f);
	}
	return Its;
}

void ADHLand::Build(ADHTrack* Track, float Lamps)
{
	const double From = FPlatformTime::Seconds();
	const Land There(Track->Shape());
	bSnowy = Track->Shape().paving == dh::vehicle::Paving::Snow;
	bLit = Lamps > 0.0f;
	Things = int32(There.items().size());
	Viewpoint = DHConvert::Position(Track->Shape().point_at(0.0));
	MakeMaps(There);
	BuildGround(There);
	Grow(There);
	bDim = bLit || Track->Shape().raining;
	if (!bSnowy && !UDHUserSettings::OnDeck())
	{
		Sow(There);
		Mow();
	}
	Construct(There);
	StackWrecks(There);
	if (bLit && !UDHUserSettings::OnDeck())
	{
		Light(There, Lamps * (bSnowy ? 0.45f : 1.0f));
	}
	// The slope behind the wall is of the same earth, and so is the middle where there'd be no grass.
	if (UMaterialInstanceDynamic* Earth = Look(TEXT("M_Land")))
	{
		UMaterialInstanceDynamic* Bank = UMaterialInstanceDynamic::Create(Earth->Parent, this);
		Bank->CopyParameterOverrides(Earth);
		Bank->SetVectorParameterValue(TEXT("Reach"), FLinearColor(NearReach, FarReach, 1.0f, 0.0f));
		Bank->SetVectorParameterValue(TEXT("Rock"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
		Track->Surround(Bank, There.scenery() == Scenery::Desert);
	}
	UE_LOG(LogDemolitionHill, Display, TEXT("Landscape %d with %d things in %.2f s"), int32(There.scenery()), Things, FPlatformTime::Seconds() - From);
}

// --- The ground -----------------------------------------------------------------

void ADHLand::MakeMaps(const Land& There)
{
	FMaps& Maps = Kept[There.which()];
	const int32 Size = UDHUserSettings::OnDeck() ? 1024 : 2048;
	if (Maps.Size != Size || Maps.Of != There.track().made)
	{
		Maps.Size = Size;
		Maps.Of = There.track().made;
		for (TArray<FColor>* Each : {&Maps.Near, &Maps.Far, &Maps.Slope})
		{
			Each->SetNumUninitialized(Size * Size);
		}
		ParallelFor(Size, [&](int32 Row) {
			for (int32 i = 0; i < Size; ++i)
			{
				const double U = (i + 0.5) / Size * 2.0 - 1.0, V = (Row + 0.5) / Size * 2.0 - 1.0;
				const auto Paint = [&There](double X, double Z) {
					const Cover On = There.cover(X, Z);
					FColor Its = FLinearColor(float(On.r), float(On.g), float(On.b)).ToFColorSRGB();
					Its.A = uint8(FMath::RoundToInt(FMath::Clamp(On.bare, 0.0, 1.0) * 255.0));
					return Its;
				};
				const int32 At = Row * Size + i;
				Maps.Near[At] = Paint(U * NearReach, V * NearReach);
				const double X = U * FarReach, Z = V * FarReach, Step = FarReach / Size;
				Maps.Far[At] = Paint(X, Z);
				const FVector Lean = FVector(There.height(X - Step, Z) - There.height(X + Step, Z), There.height(X, Z - Step) - There.height(X, Z + Step), 2.0 * Step).GetSafeNormal();
				// 127 is level.
				Maps.Slope[At] = FColor(uint8(FMath::RoundToInt(Lean.X * 127.0) + 127), uint8(FMath::RoundToInt(Lean.Y * 127.0) + 127), 0, 255);
			}
		});
	}
	UMaterialInstanceDynamic* Earth = Look(TEXT("M_Land"));
	if (!Earth)
	{
		return;
	}
	Earth->SetTextureParameterValue(TEXT("NearC"), MakeTexture(Maps.Near, Size, true));
	Earth->SetTextureParameterValue(TEXT("FarC"), MakeTexture(Maps.Far, Size, true));
	Earth->SetTextureParameterValue(TEXT("Slope"), MakeTexture(Maps.Slope, Size, false));
	Earth->SetVectorParameterValue(TEXT("Reach"), FLinearColor(NearReach, FarReach, 0.0f, 0.0f));
	switch (There.scenery())
	{
	case Scenery::Desert:
		Earth->SetVectorParameterValue(TEXT("Rock"), FLinearColor(0.30f, 0.115f, 0.052f, 1.0f));
		Earth->SetScalarParameterValue(TEXT("Layers"), 1.0f);
		break;
	case Scenery::Mountains:
		Earth->SetVectorParameterValue(TEXT("Rock"), FLinearColor(0.135f, 0.13f, 0.128f, 1.0f));
		Earth->SetScalarParameterValue(TEXT("SnowLine"), 620.0f);
		break;
	default:
		Earth->SetVectorParameterValue(TEXT("Rock"), FLinearColor(0.12f, 0.1f, 0.08f, 0.0f));
	}
}

void ADHLand::BuildGround(const Land& There)
{
	// Rings round the middle, further apart the further out.
	const bool bDeck = UDHUserSettings::OnDeck();
	const int32 Around = bDeck ? 360 : 720;
	const double Wider = bDeck ? 0.036 : 0.018;
	TArray<double> Radii = {0.0, There.level()};
	while (Radii.Last() < Land::kReach)
	{
		Radii.Add(FMath::Min(Radii.Last() + FMath::Max(bDeck ? 5.0 : 2.5, Radii.Last() * Wider), Land::kReach));
	}
	const int32 Row = Around + 1;
	TArray<FVector> Points, Normals;
	TArray<FVector2D> UVs;
	Points.SetNumUninitialized(Radii.Num() * Row);
	Normals.SetNumUninitialized(Points.Num());
	UVs.SetNumZeroed(Points.Num());
	ParallelFor(Radii.Num(), [&](int32 Ring) {
		for (int32 i = 0; i < Row; ++i)
		{
			const double Angle = UE_DOUBLE_TWO_PI * (i % Around) / Around;
			const double X = FMath::Sin(Angle) * Radii[Ring], Z = FMath::Cos(Angle) * Radii[Ring];
			const double Step = FMath::Max(Radii[Ring] * 0.006, 1.0);
			const int32 At = Ring * Row + i;
			Points[At] = DHConvert::Position(Vec3{X, There.height(X, Z) - GroundDrop, Z});
			Normals[At] = DHConvert::Direction(Vec3{There.height(X - Step, Z) - There.height(X + Step, Z), 2.0 * Step, There.height(X, Z - Step) - There.height(X, Z + Step)}.normalized());
		}
	});
	TArray<int32> Triangles;
	Triangles.Reserve(Radii.Num() * Around * 6);
	const auto Triangle = [&](int32 A, int32 B, int32 C) {
		const bool bRight = (((Points[B] - Points[C]) ^ (Points[A] - Points[C])) | FVector::UpVector) >= 0.0;
		Triangles.Append({A, bRight ? B : C, bRight ? C : B});
	};
	for (int32 Ring = 1; Ring < Radii.Num(); ++Ring)
	{
		for (int32 i = 0; i < Around; ++i)
		{
			const int32 A = (Ring - 1) * Row + i, B = Ring * Row + i;
			Triangle(A, B, B + 1);
			if (Ring > 1)
			{
				Triangle(A, B + 1, A + 1);
			}
		}
	}
	Ground->CreateMeshSection(0, Points, Triangles, Normals, UVs, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	Ground->SetMaterial(0, Look(TEXT("M_Land")));

	if (There.scenery() == Scenery::Mountains || There.scenery() == Scenery::Harbour)
	{
		// The lake, or the sea: under everything else there's ground above it.
		FPile Sheet;
		const bool bSea = There.scenery() == Scenery::Harbour;
		const FVector Middle = bSea ? FVector::ZeroVector : DHConvert::Position(Vec3{-0.292 * 560.0, 0.0, -0.956 * 560.0});
		const double Wide = bSea ? 2.0 * Land::kReach : 1100.0;
		Sheet.Add(FTransform(FQuat::Identity, Middle + FVector(0.0, 0.0, (Land::kWater - 0.05) * 100.0), FVector(Wide, Wide, 0.1)), {0.0f});
		if (UMaterialInstanceDynamic* Water = Look(TEXT("M_Water")))
		{
			Water->SetScalarParameterValue(TEXT("Freezes"), bSea ? 0.0f : 1.0f);
		}
		Commit(Sheet, TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("M_Water"), false, 0.0);
	}
}

// --- What's on it ------------------------------------------------------------------

UInstancedStaticMeshComponent* ADHLand::Commit(const FPile& Pile, const FString& Mesh, const TCHAR* Material, bool bShadow, double Reach)
{
	if (Pile.Places.IsEmpty())
	{
		return nullptr;
	}
	UStaticMesh* Shape = LoadObject<UStaticMesh>(nullptr, *Mesh);
	if (!Shape)
	{
		UE_LOG(LogDemolitionHill, Warning, TEXT("No mesh %s: run Scripts/import_art.py"), *Mesh);
		return nullptr;
	}
	UInstancedStaticMeshComponent* Copies = NewObject<UInstancedStaticMeshComponent>(this);
	Copies->SetStaticMesh(Shape);
	for (int32 Slot = 0; Slot < Copies->GetNumMaterials(); ++Slot)
	{
		if (Material)
		{
			Copies->SetMaterial(Slot, Look(Material));
		}
		else if (const UMaterialInterface* Own = Copies->GetMaterial(Slot))
		{
			// The mesh's own, only that it knows of the snow.
			Copies->SetMaterial(Slot, Look(*Own->GetName()));
		}
	}
	Copies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Copies->SetCastShadow(bShadow);
	Copies->SetNumCustomDataFloats(Pile.Each);
	Copies->SetMobility(EComponentMobility::Static);
	Copies->SetupAttachment(RootComponent);
	if (Reach > 0.0)
	{
		Copies->SetCullDistances(int32(Reach * 100.0), int32(Reach * 100.0));
	}
	Copies->RegisterComponent();
	Copies->AddInstances(Pile.Places, false);
	for (int32 i = 0; i < Pile.Places.Num(); ++i)
	{
		Copies->SetCustomData(i, MakeArrayView(Pile.Numbers).Slice(i * Pile.Each, Pile.Each), i == Pile.Places.Num() - 1);
	}
	return Copies;
}

void ADHLand::Grow(const Land& There)
{
	struct FKind
	{
		Thing What;
		const TCHAR* Name;
		const TCHAR* Far;  // for a Deck
		double Reach, DeckReach;  // m from the camera, 0 for ever
		bool bShadow;
		FLinearColor Dry, Lush;  // times its own colours
	};
	const FKind Kinds[] = {
		{Thing::Broadleaf, TEXT("Broadleaf"), TEXT("BroadleafFar"), 0.0, 900.0, true, {1.25f, 1.02f, 0.8f}, {0.78f, 0.9f, 1.0f}},
		{Thing::Spruce, TEXT("Spruce"), TEXT("SpruceFar"), 0.0, 1100.0, true, {1.2f, 1.12f, 0.9f}, {0.78f, 0.86f, 0.95f}},
		{Thing::Shrub, TEXT("Shrub"), nullptr, 700.0, 160.0, true, {1.2f, 1.0f, 0.8f}, {0.8f, 0.9f, 1.0f}},
		{Thing::Cactus, TEXT("Cactus"), nullptr, 0.0, 400.0, true, {1.15f, 1.05f, 0.9f}, {0.85f, 0.95f, 1.0f}},
		{Thing::Corn, TEXT("Corn"), nullptr, 600.0, 200.0, true, {1.35f, 1.05f, 0.8f}, {0.85f, 0.95f, 1.0f}},
		{Thing::Boulder, TEXT("Boulder"), nullptr, 0.0, 400.0, true, {1.2f, 1.2f, 1.2f}, {0.75f, 0.75f, 0.75f}},
	};
	const bool bDeck = UDHUserSettings::OnDeck();
	// Of the ground it lies on.
	const FLinearColor Stone = There.scenery() == Scenery::Desert ? FLinearColor(1.35f, 0.62f, 0.34f) : FLinearColor(0.72f, 0.74f, 0.76f);
	for (const FKind& Kind : Kinds)
	{
		TMap<FString, FPile> Piles;
		for (const Item& One : There.items())
		{
			if (One.what != Kind.What)
			{
				continue;
			}
			const double Away = FMath::Sqrt(One.at.x * One.at.x + One.at.z * One.at.z) - There.level();
			const bool bFar = bDeck && Kind.Far && Away > DeckClose - 80.0;
			Pose At;
			At.origin = One.at;
			// A little into the ground, where that slopes.
			At.origin.y -= One.what == Thing::Boulder ? 0.12 * One.size.y : FMath::Min(0.4 * There.slope(One.at.x, One.at.z), 0.5);
			const FTransform Turned = DHConvert::Transform(In(At, {}, Up, One.yaw));
			FLinearColor Tint = FMath::Lerp(Kind.Lush, Kind.Dry, float(One.shade));
			if (One.what == Thing::Boulder)
			{
				Tint *= Stone;
			}
			// They lie turned, so across and along go by the mesh's own axes.
			Piles.FindOrAdd(bFar ? FString(Kind.Far) : FString::Printf(TEXT("%s%d"), Kind.Name, One.kind))
				.Add(FTransform(Turned.GetRotation() * MeshTurn, Turned.GetLocation(), FVector(One.size.x, One.size.z, One.size.y)), {Tint.R, Tint.G, Tint.B});
		}
		for (const TPair<FString, FPile>& Pile : Piles)
		{
			UInstancedStaticMeshComponent* Copies = Commit(Pile.Value, FString::Printf(TEXT("/Game/Art/Land/%s.%s"), *Pile.Key, *Pile.Key), nullptr, Kind.bShadow, bDeck ? Kind.DeckReach : Kind.Reach);
			if (Copies)
			{
				// Thousands of leaves each would only slow the rays down.
				Copies->SetVisibleInRayTracing(false);
			}
		}
	}
}

void ADHLand::Sow(const Land& There)
{
	constexpr int32 Shares = 2;
	// What the models are coloured like, and how that has to change for the infield's picture of grass.
	const FLinearColor Model(0.085f, 0.13f, 0.03f), Lawn(0.86f, 0.82f, 0.8f);
	FPile Piles[Shares][Land::kTurfs];
	int32 Count = 0;
	for (const dh::port::Tuft& One : There.lawn())
	{
		Pose At;
		At.origin = One.at;
		const FTransform Turned = DHConvert::Transform(In(At, {}, Up, One.yaw));
		FLinearColor Tint = Lawn;
		if (!One.infield)
		{
			const Cover On = There.cover(One.at.x, One.at.z);
			Tint = FLinearColor(float(On.r) / Model.R, float(On.g) / Model.G, float(On.b) / Model.B);
		}
		Tint *= float(0.85 + 0.3 * One.shade);
		Piles[Count++ % Shares][One.kind].Add(FTransform(Turned.GetRotation() * MeshTurn, Turned.GetLocation(), FVector(1.0, 1.0, One.high)), {Tint.R, Tint.G, Tint.B, float(One.shade)});
	}
	for (int32 Share = 0; Share < Shares; ++Share)
	{
		for (int32 Kind = 0; Kind < Land::kTurfs; ++Kind)
		{
			UInstancedStaticMeshComponent* Copies = Commit(Piles[Share][Kind], FString::Printf(TEXT("/Game/Art/Land/Turf%d.Turf%d"), Kind, Kind), nullptr, false, 40.0);
			if (Copies)
			{
				// It lies in others' shadow but throws none, and light has enough of the lawn under it to bounce off.
				Copies->SetVisibleInRayTracing(false);
				Copies->SetAffectDynamicIndirectLighting(false);
				Copies->SetAffectDistanceFieldLighting(false);
				if (Share > 0)
				{
					Copies->ComponentTags.Add(TEXT("Thick"));
				}
			}
			Lawns.Add(Copies);
		}
	}
}

void ADHLand::Mow()
{
	const int32 Level = FMath::Clamp(UDHUserSettings::Get()->Levels().FoliageQuality, 0, 4);
	if (Level == Mown || Lawns.IsEmpty())
	{
		return;
	}
	Mown = Level;
	const float Reaches[] = {0.0f, 16.0f, 26.0f, 38.0f, 70.0f};  // m from the camera
	// The lamps and the rain take the card's time already.
	const float Reach = bDim && Level < 4 ? 0.0f : Reaches[Level] * 100.0f;
	const bool bThick = Level >= 3;
	if (UMaterialInstanceDynamic* Its = Look(TEXT("M_Grass")))
	{
		Its->SetScalarParameterValue(TEXT("Reach"), Reach);
	}
	for (UInstancedStaticMeshComponent* Each : Lawns)
	{
		if (Each)
		{
			Each->SetVisibility(Reach > 0.0f && (bThick || !Each->ComponentHasTag(TEXT("Thick"))));
			Each->SetCullDistances(int32(Reach), int32(Reach));
		}
	}
}

void ADHLand::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Mow();
}

void ADHLand::StackWrecks(const Land& There)
{
	const TCHAR* const Shells[] = {TEXT("Sedan"), TEXT("Wagon"), TEXT("Hatch"), TEXT("Coupe"), TEXT("Van"), TEXT("Muscle")};
	const FLinearColor Paints[] = {{0.27f, 0.09f, 0.035f}, {0.42f, 0.38f, 0.32f}, {0.1f, 0.17f, 0.26f}, {0.42f, 0.3f, 0.09f}, {0.14f, 0.21f, 0.14f}};
	constexpr int32 PaintCount = UE_ARRAY_COUNT(Paints);
	FPile Piles[UE_ARRAY_COUNT(Shells)][PaintCount];
	const bool bDeck = UDHUserSettings::OnDeck();
	int32 Count = 0;
	for (const Item& One : There.items())
	{
		if (One.what != Thing::Wreck || (bDeck && !One.by_hand && ++Count % 3 != 0))
		{
			continue;
		}
		Pose At;
		// Without its wheels it rests on its sills.
		At.origin = One.at + Up * (0.42 * One.size.y);
		const FTransform Turned = DHConvert::Transform(In(At, {}, Up, One.yaw));
		Piles[One.kind][int32(One.shade * PaintCount) % PaintCount].Add(FTransform(Turned.GetRotation() * MeshTurn, Turned.GetLocation(), FVector(One.size.x, One.size.z, One.size.y)), {0.0f});
	}
	for (int32 Paint = 0; Paint < PaintCount; ++Paint)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_CarRust.M_CarRust"));
		UMaterialInstanceDynamic* Coat = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
		if (Coat)
		{
			Coat->SetVectorParameterValue(TEXT("Tint"), Paints[Paint]);
		}
		for (int32 Shell = 0; Shell < int32(UE_ARRAY_COUNT(Shells)); ++Shell)
		{
			const FPile& Pile = Piles[Shell][Paint];
			if (Pile.Places.IsEmpty())
			{
				continue;
			}
			UInstancedStaticMeshComponent* Copies = NewObject<UInstancedStaticMeshComponent>(this);
			Copies->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Art/Cars/%s.%s"), Shells[Shell], Shells[Shell])));
			const TArray<FName> Slots = Copies->GetMaterialSlotNames();
			for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
			{
				const FString Name = Slots[Slot].ToString();
				if (Coat && (Name.StartsWith(TEXT("Paint")) || Name.StartsWith(TEXT("Primer"))))
				{
					Copies->SetMaterial(Slot, Coat);
				}
			}
			Copies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Copies->SetMobility(EComponentMobility::Static);
			Copies->SetupAttachment(RootComponent);
			Copies->RegisterComponent();
			Copies->AddInstances(Pile.Places, false);
		}
	}
}

void ADHLand::Light(const Land& There, float Share)
{
	struct FGlow
	{
		Vec3 At;
		float Candelas, Reach;
		double Away;
	};
	TArray<FGlow> Glows;
	for (const Item& One : There.items())
	{
		Pose Base;
		Base.origin = One.at;
		const Pose At = In(Base, {}, Up, One.yaw);
		// Those somebody has put there come first.
		const double Away = FMath::Sqrt(One.at.x * One.at.x + One.at.z * One.at.z) - (One.by_hand ? 10000.0 : 0.0);
		if (One.what == Thing::StreetLamp)
		{
			Glows.Add({At.to_world({0.0, One.size.y - 0.5, 2.3}), 260.0f, 24.0f, Away});
		}
		else if (One.what == Thing::Cabin || One.what == Thing::House || One.what == Thing::Barn || One.what == Thing::Shack)
		{
			Glows.Add({At.to_world({0.0, 2.6, -One.size.z * 0.5 - 1.6}), 60.0f, 14.0f, Away});
		}
	}
	Glows.Sort([](const FGlow& A, const FGlow& B) { return A.Away < B.Away; });
	constexpr int32 Most = 28;
	for (int32 i = 0; i < FMath::Min(Glows.Num(), Most); ++i)
	{
		UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetupAttachment(RootComponent);
		Lamp->SetRelativeLocation(DHConvert::Position(Glows[i].At));
		Lamp->RegisterComponent();
		Lamp->SetIntensityUnits(ELightUnits::Candelas);
		Lamp->SetIntensity(Glows[i].Candelas * Share);
		Lamp->SetLightColor(FLinearColor(1.0f, 0.66f, 0.36f));
		Lamp->SetAttenuationRadius(Glows[i].Reach * 100.0f);
		Lamp->SetCastShadows(false);
		Lamp->SetVolumetricScatteringIntensity(0.4f);
	}
}

// --- What's been built --------------------------------------------------------------

void ADHLand::Construct(const Land& There)
{
	FPile Boxes, Tubes, Roofs, Balls;
	const FLinearColor Steel(0.32f, 0.33f, 0.34f), Zinc(0.42f, 0.43f, 0.44f), White(0.62f, 0.61f, 0.57f), Dark(0.03f, 0.03f, 0.032f);
	const FLinearColor Lamp(1.0f, 0.78f, 0.5f);
	const float Windows = bLit ? 1.0f : 0.0f;

	const auto Add = [](FPile& To, const Pose& At, const Vec3& Size, const FLinearColor& Color, int32 Stuff, double Seed, float Lit) {
		FTransform Where = DHConvert::Transform(At);
		const FVector Scale(Size.z, Size.x, Size.y);
		Where.SetScale3D(Scale);
		To.Add(Where, {Color.R, Color.G, Color.B, float(Stuff), float(Seed), Lit, float(Scale.X), float(Scale.Y), float(Scale.Z)});
	};
	const auto Box = [&](const Pose& At, const Vec3& Size, const FLinearColor& Color, int32 Stuff = Plain, double Seed = 0.5, float Lit = 0.0f) { Add(Boxes, At, Size, Color, Stuff, Seed, Lit); };
	const auto Tube = [&](const Pose& At, const Vec3& Size, const FLinearColor& Color, int32 Stuff = Plain, double Seed = 0.5) { Add(Tubes, At, Size, Color, Stuff + Round, Seed, 0.0f); };
	const auto Ball = [&](const Pose& At, const Vec3& Size, const FLinearColor& Color, int32 Stuff = Plain) { Add(Balls, At, Size, Color, Stuff + Round, 0.5, 0.0f); };
	/** A prism with its ridge along z: At is the middle of its foot. */
	const auto Gable = [&](const Pose& At, const Vec3& Size, const FLinearColor& Color, int32 Stuff, double Seed = 0.5) {
		FTransform Where = DHConvert::Transform(At);
		const FVector Scale(Size.x, Size.z, Size.y);
		Where = FTransform(Where.GetRotation() * MeshTurn, Where.GetLocation(), Scale);
		Roofs.Add(Where, {Color.R, Color.G, Color.B, float(Stuff), float(Seed), 0.0f, float(Scale.X), float(Scale.Y), float(Scale.Z)});
	};
	/** A straight piece from one point to another. */
	const auto Bar = [&](const Pose& Of, const Vec3& From, const Vec3& To, double Thick, const FLinearColor& Color) {
		const Vec3 A = Of.to_world(From), B = Of.to_world(To);
		const Vec3 Along = (B - A).normalized();
		const Vec3 Side = Along.cross(FMath::Abs(Along.y) > 0.95 ? Right : Up).normalized();
		Box({(A + B) * 0.5, Side, Along, Side.cross(Along)}, {Thick, (B - A).length(), Thick}, Color);
	};
	/** Four legs that lean in, braced. */
	const auto Legs = [&](const Pose& Of, double Foot, double Top, double High, double Thick, int32 Bays, const FLinearColor& Color) {
		const auto Corner = [&](int32 k, double Share) {
			const double Half = FMath::Lerp(Foot, Top, Share) * 0.5;
			return Vec3{k == 0 || k == 3 ? -Half : Half, High * Share, k < 2 ? -Half : Half};
		};
		for (int32 k = 0; k < 4; ++k)
		{
			Bar(Of, Corner(k, 0.0), Corner(k, 1.0), Thick, Color);
			for (int32 Bay = 0; Bay < Bays; ++Bay)
			{
				const double Low = double(Bay) / Bays, Over = double(Bay + 1) / Bays;
				Bar(Of, Corner(k, Low), Corner((k + 1) % 4, Over), Thick * 0.45, Color);
				Bar(Of, Corner(k, Over), Corner((k + 1) % 4, Over), Thick * 0.45, Color);
			}
		}
	};
	/** A roof with eaves, a light in the gable's end or none. */
	const auto House = [&](const Pose& Of, const Vec3& Size, double Wall, const FLinearColor& Walls, int32 Stuff, const FLinearColor& Roof, int32 Cover, double Eaves, double Seed) {
		Box(In(Of, {0.0, Wall * 0.5 - 0.3, 0.0}), {Size.x, Wall + 0.6, Size.z}, Walls, Stuff, Seed);
		Gable(In(Of, {0.0, Wall, 0.0}), {Size.x, Size.y - Wall, Size.z}, Walls, Stuff, Seed);
		// Two slabs over it.
		const double Rise = Size.y - Wall, Half = Size.x * 0.5;
		const double Pitch = FMath::Atan2(Rise, Half), Long = FMath::Sqrt(Rise * Rise + Half * Half) + Eaves;
		for (const double Side : {-1.0, 1.0})
		{
			const Vec3 Middle{Side * (Half - (Long * 0.5 - Eaves) * FMath::Cos(Pitch)), Wall + (Long * 0.5 - Eaves) * FMath::Sin(Pitch) + 0.09, 0.0};
			Box(In(Of, Middle, Back, -Side * Pitch), {Long, 0.16, Size.z + 2.0 * Eaves}, Roof, Cover, Seed);
		}
	};
	const auto Window = [&](const Pose& Of, const Vec3& At, const Vec3& Size) {
		// A pane that glows: a single window of the biggest sort.
		Box(In(Of, At), Size, White, Plain);
		Box(In(Of, At), {Size.x + (Size.x < Size.z ? 0.04 : -0.16), Size.y - 0.16, Size.z + (Size.x < Size.z ? -0.16 : 0.04)}, Lamp, Glass, 0.31, Windows);
	};

	const FLinearColor Freight[] = {{0.26f, 0.05f, 0.03f}, {0.04f, 0.12f, 0.24f}, {0.05f, 0.17f, 0.1f}, {0.42f, 0.17f, 0.03f}, {0.4f, 0.4f, 0.39f}, {0.13f, 0.06f, 0.05f}};
	for (const Item& One : There.items())
	{
		Pose Base;
		Base.origin = One.at;
		const Pose At = In(Base, {}, Up, One.yaw);
		const Vec3 Size = One.size;
		switch (One.what)
		{
		case Thing::Barn:
		{
			const FLinearColor Walls = One.kind == 0 ? FLinearColor(0.23f, 0.03f, 0.02f) : One.kind == 1 ? FLinearColor(0.36f, 0.34f, 0.3f) : FLinearColor(0.17f, 0.12f, 0.085f);
			House(At, Size, Size.y * 0.52, Walls, Boards, Zinc * 0.75f, Ribs, 0.6, One.shade);
			// Its doors, framed in white and crossed.
			const double Wide = Size.x * 0.34, High = Size.y * 0.42;
			for (const double End : {-1.0, 1.0})
			{
				const double Z = End * (Size.z * 0.5 + 0.05);
				Box(In(At, {0.0, High * 0.5, Z}), {Wide, High, 0.1}, Walls * 0.7f, Boards, 0.2);
				for (const double Side : {-1.0, 1.0})
				{
					Bar(At, {Side * Wide * 0.5, 0.0, Z + End * 0.06}, {Side * Wide * 0.5, High, Z + End * 0.06}, 0.22, White);
					Bar(At, {-Side * Wide * 0.5, 0.1, Z + End * 0.05}, {Side * Wide * 0.5, High, Z + End * 0.05}, 0.16, White);
				}
				Bar(At, {-Wide * 0.5, High, Z + End * 0.06}, {Wide * 0.5, High, Z + End * 0.06}, 0.22, White);
				Window(At, {0.0, Size.y * 0.66, Z}, {1.3, 1.3, 0.12});
			}
			break;
		}
		case Thing::Silo:
			Tube(In(At, {0.0, Size.y * 0.5, 0.0}), Size, Zinc, Ribs, One.shade);
			Ball(In(At, {0.0, Size.y, 0.0}), {Size.x, Size.x * 0.7, Size.z}, Zinc);
			break;
		case Thing::House:
			House(At, Size, Size.y * 0.6, One.kind == 0 ? White : FLinearColor(0.42f, 0.4f, 0.3f), Boards, FLinearColor(0.075f, 0.07f, 0.075f), Slates, 0.45, One.shade);
			Box(In(At, {Size.x * 0.2, Size.y + 0.1, Size.z * 0.25}), {0.7, 2.4, 0.7}, FLinearColor(0.2f, 0.08f, 0.055f), Brick, 0.4);
			for (const double Side : {-1.0, 1.0})
			{
				for (int32 k = 0; k < 6; ++k)
				{
					Window(At, {Side * (Size.x * 0.5 + 0.03), k < 3 ? 1.6 : 1.6, (k % 3 - 1) * Size.z * 0.3}, {0.1, 1.5, 1.0});
				}
				for (const double X : {-0.25, 0.25})
				{
					Window(At, {X * Size.x, 1.6, Side * (Size.z * 0.5 + 0.03)}, {1.0, 1.5, 0.1});
				}
				Window(At, {0.0, Size.y * 0.7, Side * (Size.z * 0.5 + 0.03)}, {0.9, 1.1, 0.1});
			}
			break;
		case Thing::Windpump:
			Legs(At, 2.4, 0.4, Size.y, 0.1, 4, Zinc);
			for (int32 k = 0; k < 16; ++k)
			{
				const Pose Blade = In(In(At, {0.0, Size.y + 0.3, -0.5}, Back, k * UE_DOUBLE_TWO_PI / 16.0), {0.0, 0.95, 0.0}, Up, 0.6);
				Box(Blade, {0.3, 1.1, 0.02}, Zinc);
			}
			Box(In(At, {0.0, Size.y + 0.3, 1.2}), {0.04, 0.9, 1.4}, Zinc);
			Bar(At, {0.0, Size.y + 0.3, -0.5}, {0.0, Size.y + 0.3, 1.2}, 0.1, Zinc);
			break;
		case Thing::WaterTower:
		{
			const double Tank = Size.x, Under = Size.y - Tank * 0.9;
			const FLinearColor Paint = There.scenery() == Scenery::Desert ? FLinearColor(0.2f, 0.12f, 0.08f) : FLinearColor(0.5f, 0.52f, 0.52f);
			Legs(At, Tank * 1.0, Tank * 0.72, Under, 0.35, 4, Paint * 0.8f);
			Tube(In(At, {0.0, Under * 0.5, 0.0}), {0.8, Under, 0.8}, Paint * 0.8f);
			Tube(In(At, {0.0, Under + Tank * 0.3, 0.0}), {Tank, Tank * 0.6, Tank}, Paint, There.scenery() == Scenery::Desert ? Boards : Plain);
			Ball(In(At, {0.0, Under + Tank * 0.6, 0.0}), {Tank * 1.02, Tank * 0.62, Tank * 1.02}, Paint);
			Ball(In(At, {0.0, Under, 0.0}), {Tank * 0.99, Tank * 0.4, Tank * 0.99}, Paint);
			break;
		}
		case Thing::Bale:
			// A roll lying on its side.
			Tube(In(At, {0.0, Size.x * 0.48, 0.0}, Back, UE_DOUBLE_HALF_PI), {Size.x, Size.z, Size.x}, FLinearColor(0.36f, 0.25f, 0.1f) * float(0.8 + 0.4 * One.shade));
			break;
		case Thing::Container:
			Box(In(At, {0.0, Size.y * 0.5, 0.0}), {Size.x, Size.y - 0.04, Size.z}, Freight[One.kind] * float(0.75 + 0.5 * One.shade), Ribs, One.shade);
			break;
		case Thing::Shack:
			House(At, Size, Size.y * 0.72, One.kind == 0 ? FLinearColor(0.2f, 0.22f, 0.2f) : FLinearColor(0.3f, 0.29f, 0.27f), One.kind == 0 ? Boards : Ribs, FLinearColor(0.22f, 0.12f, 0.08f), Ribs, 0.5, 0.15);
			Box(In(At, {0.0, Size.y * 0.25, -Size.z * 0.5 - 0.04}), {Size.x * 0.4, Size.y * 0.5, 0.1}, Dark, Ribs, 0.9);
			Window(At, {-Size.x * 0.5 - 0.03, Size.y * 0.4, 0.0}, {0.1, 1.0, 1.6});
			Window(At, {Size.x * 0.5 + 0.03, Size.y * 0.4, 0.0}, {0.1, 1.0, 1.6});
			break;
		case Thing::Cabin:
		{
			const FLinearColor Wood = One.kind == 0 ? FLinearColor(0.17f, 0.09f, 0.045f) : FLinearColor(0.12f, 0.075f, 0.048f);
			House(At, Size, Size.y * 0.5, Wood, Logs, FLinearColor(0.055f, 0.05f, 0.045f), Slates, 0.8, One.shade);
			Box(In(At, {Size.x * 0.5 + 0.2, Size.y * 0.55, 0.0}), {0.9, Size.y * 1.15, 1.3}, FLinearColor(0.2f, 0.19f, 0.18f), Brick, 0.7);
			// A porch at the end that looks to the track.
			Box(In(At, {0.0, 0.1, -Size.z * 0.5 - 1.1}), {Size.x, 0.35, 2.2}, Wood * 0.9f, Boards, 0.6);
			for (const double X : {-1.0, 1.0})
			{
				Bar(At, {X * (Size.x * 0.5 - 0.2), 0.2, -Size.z * 0.5 - 2.0}, {X * (Size.x * 0.5 - 0.2), Size.y * 0.5, -Size.z * 0.5 - 2.0}, 0.2, Wood);
				Window(At, {X * Size.x * 0.28, 1.6, -Size.z * 0.5 - 0.03}, {1.2, 1.2, 0.1});
				Window(At, {X * (Size.x * 0.5 + 0.03), 1.6, -Size.z * 0.25}, {0.1, 1.1, 1.4});
				Window(At, {X * (Size.x * 0.5 + 0.03), 1.6, Size.z * 0.25}, {0.1, 1.1, 1.4});
			}
			Box(In(At, {0.0, 1.1, -Size.z * 0.5 - 0.03}), {1.0, 2.1, 0.12}, Wood * 0.6f, Boards, 0.3);
			break;
		}
		case Thing::Block:
		{
			const FLinearColor Bricks[] = {{0.21f, 0.085f, 0.06f}, {0.3f, 0.21f, 0.14f}, {0.16f, 0.1f, 0.08f}, {0.36f, 0.33f, 0.28f}};
			const FLinearColor Plaster[] = {{0.42f, 0.4f, 0.36f}, {0.32f, 0.33f, 0.34f}, {0.45f, 0.37f, 0.28f}, {0.25f, 0.26f, 0.27f}};
			const FLinearColor Panes[] = {{0.12f, 0.15f, 0.18f}, {0.07f, 0.09f, 0.1f}, {0.2f, 0.22f, 0.24f}, {0.1f, 0.13f, 0.12f}};
			const FLinearColor Sheds[] = {{0.3f, 0.32f, 0.33f}, {0.2f, 0.09f, 0.06f}, {0.15f, 0.21f, 0.26f}, {0.33f, 0.3f, 0.24f}};
			const int32 Which = int32(One.shade * 3.999);
			const FLinearColor Color = One.kind == 0 ? Bricks[Which] : One.kind == 1 ? Plaster[Which] : One.kind == 2 ? Panes[Which] : Sheds[Which];
			const float Lit = bLit ? (One.kind == 3 ? 0.3f : One.kind == 2 ? 0.16f : 0.22f) : 0.0f;
			if (One.kind == 3)
			{
				House(At, {Size.x, Size.y * 1.25, Size.z}, Size.y, Color, Works, Zinc * 0.7f, Ribs, 0.3, One.shade);
				break;
			}
			// The tall ones step back on the way up.
			const double Share = Size.y > 60.0 ? 0.62 : 1.0;
			Box(In(At, {0.0, Size.y * Share * 0.5, 0.0}), {Size.x, Size.y * Share, Size.z}, Color, One.kind, One.shade, Lit);
			if (Share < 1.0)
			{
				Box(In(At, {0.0, Size.y * (1.0 + Share) * 0.5, 0.0}), {Size.x * 0.68, Size.y * (1.0 - Share), Size.z * 0.68}, Color, One.kind, FMath::Frac(One.shade + 0.37), Lit);
				Bar(At, {0.0, Size.y, 0.0}, {0.0, Size.y * 1.12, 0.0}, 0.4, Steel);
			}
			else
			{
				// Something always stands on a flat roof.
				Box(In(At, {Size.x * 0.2, Size.y + 1.2, Size.z * (One.shade - 0.5) * 0.5}), {4.0, 2.4, 5.0}, Color * 0.8f);
				Box(In(At, {-Size.x * 0.22, Size.y + 0.6, Size.z * 0.15}), {2.2, 1.2, 2.2}, Zinc);
			}
			break;
		}
		case Thing::Chimney:
			Tube(In(At, {0.0, Size.y * 0.3, 0.0}), {Size.x, Size.y * 0.6, Size.z}, FLinearColor(0.36f, 0.34f, 0.32f));
			Tube(In(At, {0.0, Size.y * 0.75, 0.0}), {Size.x * 0.82, Size.y * 0.3, Size.z * 0.82}, FLinearColor(0.4f, 0.38f, 0.36f));
			for (int32 k = 0; k < 2; ++k)
			{
				Tube(In(At, {0.0, Size.y * (0.915 + 0.055 * k), 0.0}), {Size.x * 0.82, Size.y * (k ? 0.055 : 0.055), Size.z * 0.82}, k ? FLinearColor(0.4f, 0.05f, 0.03f) : White);
			}
			break;
		case Thing::Tank:
			Tube(In(At, {0.0, Size.y * 0.5, 0.0}), Size, White * 0.9f);
			Tube(In(At, {0.0, Size.y + 0.1, 0.0}), {Size.x * 1.01, 0.3, Size.z * 1.01}, Zinc);
			break;
		case Thing::YardCrane:
		case Thing::QuayCrane:
		{
			const bool bQuay = One.what == Thing::QuayCrane;
			const FLinearColor Paint = !bQuay ? FLinearColor(0.42f, 0.24f, 0.02f) : One.kind == 0 ? FLinearColor(0.06f, 0.14f, 0.28f) : FLinearColor(0.4f, 0.07f, 0.04f);
			if (bQuay)
			{
				// Astride the quay, with an arm over the ship: -z is out to sea.
				const double X = Size.x * 0.5, Z = Size.z * 0.5, Deck = Size.y * 0.68;
				for (const double Side : {-1.0, 1.0})
				{
					Bar(At, {Side * X, 0.0, -Z}, {Side * X, Size.y, -Z * 0.7}, 1.5, Paint);
					Bar(At, {Side * X, 0.0, Z}, {Side * X, Deck, Z}, 1.5, Paint);
					Bar(At, {Side * X, Deck * 0.35, -Z}, {Side * X, Deck, Z}, 0.8, Paint);
					Bar(At, {Side * X, Deck * 0.35, -Z}, {Side * X, Deck * 0.35, Z}, 1.2, Paint);
					Bar(At, {Side * 3.0, Deck, Z * 2.2}, {Side * 3.0, Deck, -58.0}, 1.4, Paint);
					Bar(At, {Side * 3.0, Size.y, -Z * 0.7}, {Side * 3.0, Deck, -52.0}, 0.35, Paint);
					Bar(At, {Side * 3.0, Size.y, -Z * 0.7}, {Side * 3.0, Deck, Z * 2.0}, 0.35, Paint);
				}
				for (const double Z2 : {-Z, Z})
				{
					Bar(At, {-X, Deck, Z2}, {X, Deck, Z2}, 1.3, Paint);
				}
				Bar(At, {-X, Size.y, -Z * 0.7}, {X, Size.y, -Z * 0.7}, 1.0, Paint);
				Box(In(At, {0.0, Deck + 2.0, Z * 1.4}), {7.0, 4.0, 9.0}, White, Ribs, 0.9);
				Window(At, {0.0, Deck - 2.5, -18.0}, {2.4, 2.4, 2.4});
				break;
			}
			Legs(At, 3.4, 3.0, Size.y * 0.72, 0.3, 7, Paint);
			const Pose Top = In(At, {0.0, Size.y * 0.72, 0.0}, Up, 0.8);
			Box(In(Top, {0.0, 1.2, 0.5}), {2.6, 2.4, 3.6}, Paint);
			Window(Top, {0.0, 1.4, -1.4}, {2.0, 1.6, 0.2});
			for (const double Side : {-0.6, 0.6})
			{
				Bar(Top, {Side, 1.6, -1.0}, {Side * 0.4, Size.y * 0.4, -22.0}, 0.3, Paint);
				Bar(Top, {Side, 1.6, 1.0}, {Side, 3.0, 8.0}, 0.3, Paint);
			}
			Bar(Top, {0.0, 6.5, 1.0}, {0.0, Size.y * 0.4, -22.0}, 0.12, Dark);
			Bar(Top, {0.0, 6.5, 1.0}, {0.0, 3.0, 8.0}, 0.12, Dark);
			Bar(Top, {0.0, 1.5, 1.0}, {0.0, 6.5, 1.0}, 0.3, Paint);
			Box(In(Top, {0.0, 2.2, 7.6}), {2.0, 2.0, 1.6}, FLinearColor(0.2f, 0.19f, 0.18f));
			// The magnet, and what hangs from it.
			Bar(Top, {0.0, Size.y * 0.4, -22.0}, {0.0, -9.0, -22.0}, 0.08, Dark);
			Tube(In(Top, {0.0, -9.2, -22.0}), {2.2, 0.5, 2.2}, Dark);
			break;
		}
		case Thing::Ship:
		{
			// Long along x: it lies beside the quay.
			const FLinearColor Hull = One.kind == 0 ? FLinearColor(0.035f, 0.05f, 0.08f) : FLinearColor(0.2f, 0.035f, 0.025f);
			const double Long = Size.z, Wide = Size.x, High = Size.y;
			Box(In(At, {-Long * 0.04, High * 0.5 - 2.0, 0.0}), {Long * 0.84, High + 4.0, Wide}, Hull);
			// The bow, to a point.
			Gable(In(At, {Long * 0.38, High * 0.5 + 0.5, 0.0}, Back, -UE_DOUBLE_HALF_PI), {High + 4.6, Long * 0.13, Wide}, Hull, Plain);
			Box(In(At, {-Long * 0.36, High + 9.0, 0.0}), {11.0, 18.0, Wide * 0.86}, White, Bands, 0.4, bLit ? 0.6f : 0.0f);
			Box(In(At, {-Long * 0.36, High + 19.0, 0.0}), {8.0, 2.4, Wide}, White, Glass, 0.8, bLit ? 0.8f : 0.0f);
			Tube(In(At, {-Long * 0.41, High + 21.0, 0.0}), {4.0, 7.0, 4.0}, Hull);
			for (int32 k = 0; k < 9; ++k)
			{
				for (int32 Row = 0; Row < 6; ++Row)
				{
					const int32 Roll = (k * 7 + Row * 5 + One.kind * 3) % 11;
					for (int32 Level = 0; Level < 2 + Roll % 4; ++Level)
					{
						Box(In(At, {-Long * 0.27 + (k + 0.5) * Long * 0.066, High + 1.3 + Level * 2.6, (Row - 2.5) * Wide * 0.15}), {Long * 0.062, 2.55, Wide * 0.142}, Freight[(Roll + Level * 2) % 6], Ribs, 0.8);
					}
				}
			}
			break;
		}
		case Thing::StreetLamp:
			Bar(At, {}, {0.0, Size.y, 0.0}, 0.16, Steel);
			Bar(At, {0.0, Size.y, 0.0}, {0.0, Size.y + 0.2, 2.2}, 0.12, Steel);
			Box(In(At, {0.0, Size.y + 0.16, 2.3}), {0.35, 0.14, 0.9}, Steel);
			Window(At, {0.0, Size.y + 0.07, 2.3}, {0.3, 0.2, 0.75});
			break;
		case Thing::Pole:
			Tube(In(At, {0.0, Size.y * 0.5, 0.0}), Size, FLinearColor(0.1f, 0.07f, 0.05f));
			Box(In(At, {0.0, Size.y - 0.6, 0.0}), {0.14, 0.16, 2.4}, FLinearColor(0.1f, 0.07f, 0.05f));
			for (const double Z : {-1.0, 0.0, 1.0})
			{
				Tube(In(At, {0.0, Size.y - 0.42, Z}), {0.09, 0.2, 0.09}, FLinearColor(0.3f, 0.36f, 0.34f));
			}
			break;
		case Thing::Tent:
		{
			// Cloth on poles, open all round, its ridge along z.
			const FLinearColor Cloths[] = {{0.62f, 0.6f, 0.55f}, {0.4f, 0.05f, 0.04f}, {0.05f, 0.13f, 0.3f}, {0.05f, 0.2f, 0.11f}};
			const FLinearColor Cloth = Cloths[One.kind] * float(0.8 + 0.3 * One.shade);
			const double Eaves = Size.y * 0.58, X = Size.x * 0.5, Z = Size.z * 0.5;
			Gable(In(At, {0.0, Eaves, 0.0}), {Size.x + 0.3, Size.y - Eaves, Size.z + 0.3}, Cloth, Plain, One.shade);
			const int32 Bays = FMath::Max(FMath::RoundToInt32(Size.z / 3.6), 1);
			for (const double Side : {-1.0, 1.0})
			{
				for (int32 k = 0; k <= Bays; ++k)
				{
					Bar(At, {Side * X, 0.0, (double(k) / Bays * 2.0 - 1.0) * Z}, {Side * X, Eaves, (double(k) / Bays * 2.0 - 1.0) * Z}, 0.06, Steel);
				}
				Box(In(At, {Side * (X + 0.13), Eaves - 0.12, 0.0}), {0.03, 0.28, Size.z + 0.3}, White);
				Box(In(At, {0.0, Eaves - 0.12, Side * (Z + 0.13)}), {Size.x + 0.3, 0.28, 0.03}, White);
			}
			// A table along the middle, and what's on it.
			Box(In(At, {0.0, 0.74, 0.0}), {0.8, 0.05, Size.z * 0.7}, FLinearColor(0.3f, 0.24f, 0.16f));
			Box(In(At, {0.0, 0.37, 0.0}), {0.6, 0.7, Size.z * 0.6}, Cloth * 0.6f);
			Box(In(At, {0.1, 0.9, Size.z * 0.2}), {0.4, 0.28, 0.6}, FLinearColor(0.5f, 0.5f, 0.48f));
			break;
		}
		case Thing::Camper:
		{
			// A trailer to sleep in, its drawbar to the front (-z).
			const FLinearColor Stripes[] = {{0.3f, 0.12f, 0.04f}, {0.05f, 0.16f, 0.25f}, {0.1f, 0.2f, 0.08f}, {0.35f, 0.24f, 0.05f}};
			const double X = Size.x * 0.5, Floor = 0.5, High = Size.y - Floor;
			Box(In(At, {0.0, Floor + High * 0.5, 0.0}), {Size.x, High, Size.z}, White * float(0.8 + 0.25 * One.shade));
			Box(In(At, {0.0, Floor + High * 0.3, 0.0}), {Size.x + 0.03, 0.22, Size.z + 0.03}, Stripes[One.kind]);
			Box(In(At, {0.0, Size.y + 0.1, Size.z * 0.12}), {0.8, 0.2, 1.0}, Zinc);
			for (const double Side : {-1.0, 1.0})
			{
				Tube(In(At, {Side * (X - 0.12), 0.34, 0.3}, Back, UE_DOUBLE_HALF_PI), {0.68, 0.2, 0.68}, Dark);
				Window(At, {Side * (X + 0.02), Floor + High * 0.62, -Size.z * 0.28}, {0.06, 0.6, 1.1});
				Window(At, {Side * (X + 0.02), Floor + High * 0.62, Size.z * 0.3}, {0.06, 0.6, 1.1});
				Bar(At, {Side * X * 0.7, 0.45, -Size.z * 0.5}, {0.0, 0.45, -Size.z * 0.5 - 1.2}, 0.08, Steel);
			}
			Box(In(At, {X + 0.02, Floor + High * 0.44, 0.35}), {0.05, High * 0.84, 0.75}, White * 0.7f);
			Box(In(At, {X + 0.3, 0.25, 0.35}), {0.45, 0.06, 0.7}, Steel);
			break;
		}
		case Thing::Toilets:
		{
			const FLinearColor Plastic = One.kind == 0 ? FLinearColor(0.03f, 0.14f, 0.32f) : FLinearColor(0.04f, 0.24f, 0.16f);
			const int32 Each = FMath::Max(FMath::RoundToInt32(Size.x / 1.2), 1);
			for (int32 k = 0; k < Each; ++k)
			{
				const Pose Stall = In(At, {(k + 0.5) * Size.x / Each - Size.x * 0.5, 0.0, 0.0}, Up, 0.05 * FMath::Sin(k * 2.7));
				Box(In(Stall, {0.0, Size.y * 0.47, 0.0}), {1.1, Size.y * 0.94, 1.1}, Plastic);
				Box(In(Stall, {0.0, Size.y * 0.97, 0.0}), {1.16, 0.14, 1.16}, White);
				Box(In(Stall, {0.0, Size.y * 0.46, -0.56}), {0.8, Size.y * 0.8, 0.04}, Plastic * 1.5f);
				Box(In(Stall, {0.28, Size.y * 0.48, -0.59}), {0.08, 0.12, 0.03}, White);
			}
			break;
		}
		default:
			break;
		}
	}
	// The wires, sagging from pole to pole.
	const Item* Before = nullptr;
	for (const Item& One : There.items())
	{
		if (One.what != Thing::Pole)
		{
			continue;
		}
		if (Before)
		{
			for (const double Z : {-1.0, 0.0, 1.0})
			{
				Pose A, B;
				A.origin = Before->at;
				B.origin = One.at;
				const Vec3 From = In(A, {}, Up, Before->yaw).to_world({0.0, Before->size.y - 0.32, Z}), To = In(B, {}, Up, One.yaw).to_world({0.0, One.size.y - 0.32, Z});
				Vec3 Last = From;
				for (int32 k = 1; k <= 6; ++k)
				{
					const double Share = k / 6.0;
					const Vec3 Next = From + (To - From) * Share - Up * (3.6 * Share * (1.0 - Share));
					Bar(Pose(), Last, Next, 0.035, Dark);
					Last = Next;
				}
			}
		}
		Before = &One;
	}
	if (There.scenery() == Scenery::Harbour)
	{
		// The quay's edge, along the whole coast.
		Pose Middle;
		Middle.origin = Vec3{-0.292, 0.0, -0.956} * 418.0;
		Box(In(Middle, {0.0, -4.98, 0.0}, Up, FMath::Atan2(-0.292, -0.956)), {9000.0, 10.0, 12.0}, FLinearColor(0.2f, 0.195f, 0.185f));
	}
	if (UMaterialInstanceDynamic* Walls = Look(TEXT("M_Built")))
	{
		Walls->SetScalarParameterValue(TEXT("Shine"), 2.0f);
	}
	Commit(Boxes, TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("M_Built"), true, 0.0);
	Commit(Tubes, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), TEXT("M_Built"), true, 0.0);
	Commit(Balls, TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("M_Built"), true, 0.0);
	Commit(Roofs, TEXT("/Game/Art/Land/Gable.Gable"), TEXT("M_Built"), true, 0.0);
}
