// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHSpray.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"

#include "DHCar.h"
#include "DHConvert.h"
#include "DHTrack.h"
#include "DHTrailer.h"
#include "DemolitionHill.h"

using dh::port::Muck;

namespace
{
	constexpr int32 ClodFloats = 6;  // as M_Props wants them: colour, roughness, metal, glow
	constexpr int32 PuffFloats = 6;  // colour, strength, seed, age 0..1
	constexpr double MarkEvery = 0.04;  // m
	const FTransform Nowhere(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);

	struct FLook
	{
		FLinearColor Dark, Light;
		float Rough;
	};

	FLook ClodLook(Muck Of)
	{
		switch (Of)
		{
		case Muck::Snow:
			return {FLinearColor(0.5f, 0.55f, 0.63f), FLinearColor(0.72f, 0.76f, 0.82f), 0.85f};
		case Muck::Dirt:
			return {FLinearColor(0.09f, 0.062f, 0.042f), FLinearColor(0.27f, 0.21f, 0.155f), 0.95f};
		case Muck::Spark:
			return {FLinearColor(1.0f, 0.28f, 0.05f), FLinearColor(1.0f, 0.65f, 0.28f), 0.5f};
		case Muck::Glass:
			return {FLinearColor(0.2f, 0.27f, 0.25f), FLinearColor(0.75f, 0.85f, 0.82f), 0.06f};
		case Muck::Water:
			return {FLinearColor(0.16f, 0.17f, 0.18f), FLinearColor(0.5f, 0.52f, 0.54f), 0.08f};
		case Muck::Wood:
			return {FLinearColor(0.14f, 0.075f, 0.03f), FLinearColor(0.52f, 0.33f, 0.16f), 0.8f};
		case Muck::Splinter:
			return {FLinearColor(0.012f, 0.012f, 0.013f), FLinearColor(0.5f, 0.5f, 0.52f), 0.35f};
		default:
			return {FLinearColor(0.03f, 0.018f, 0.011f), FLinearColor(0.1f, 0.058f, 0.035f), 0.45f};
		}
	}

	FLinearColor PuffColor(Muck Of)
	{
		switch (Of)
		{
		case Muck::Snow:
			return FLinearColor(0.72f, 0.77f, 0.85f);
		case Muck::Dirt:
			return FLinearColor(0.4f, 0.31f, 0.23f);
		case Muck::Smoke:
			return FLinearColor(0.72f, 0.72f, 0.74f);
		case Muck::Water:
			return FLinearColor(0.62f, 0.65f, 0.68f);
		case Muck::Steam:
			return FLinearColor(0.9f, 0.9f, 0.92f);
		case Muck::Soot:
			return FLinearColor(0.035f, 0.034f, 0.034f);
		default:
			return FLinearColor(0.16f, 0.105f, 0.07f);
		}
	}
}

ADHSpray::ADHSpray()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

UInstancedStaticMeshComponent* ADHSpray::AddCopies(const TCHAR* Mesh, const TCHAR* Material, int32 Floats)
{
	UInstancedStaticMeshComponent* Copies = NewObject<UInstancedStaticMeshComponent>(this);
	Copies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Copies->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Mesh));
	Copies->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, Material));
	Copies->SetCastShadow(false);
	Copies->SetAffectDynamicIndirectLighting(false);
	Copies->SetAffectDistanceFieldLighting(false);
	Copies->SetVisibleInRayTracing(false);
	Copies->SetNumCustomDataFloats(Floats);
	Copies->SetupAttachment(RootComponent);
	Copies->RegisterComponent();
	return Copies;
}

void ADHSpray::Follow(ADHTrack* InTrack, const TArray<TObjectPtr<ADHCar>>& InCars, ADHTrailer* InTrailer)
{
	Track = InTrack;
	Cars = InCars;
	Trailer = InTrailer;
	Seen.resize(Cars.Num() + (Trailer ? 1 : 0));
	LastMarks.SetNum(int32(Seen.size()) * dh::vehicle::kWheelCount);
	Clods = AddCopies(TEXT("/Game/Art/Cars/Clod.Clod"), TEXT("/Game/Art/Materials/M_Props.M_Props"), ClodFloats);
	Puffs = AddCopies(TEXT("/Engine/BasicShapes/Plane.Plane"), TEXT("/Game/Art/Materials/M_Puff.M_Puff"), PuffFloats);
	Clods->SetHasPerInstancePrevTransforms(true);  // they blur as they fly
	TArray<FTransform> None;
	None.Init(Nowhere, int32(dh::port::Spray::kMostClods));
	Clods->AddInstances(None, false);
	None.SetNum(int32(dh::port::Spray::kMostPuffs));
	Puffs->AddInstances(None, false);
	for (ADHCar* Car : Cars)
	{
		AddTickPrerequisiteActor(Car);
	}
	if (Trailer)
	{
		AddTickPrerequisiteActor(Trailer);
	}
}

void ADHSpray::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Track)
	{
		return;
	}
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		Seen[i] = Cars[i]->Trace();
	}
	if (Trailer)
	{
		Seen.back() = Trailer->Trace();
	}
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		Cars[i]->Wear(DeltaSeconds, Seen[i], Spray);
	}
	MarkTrack();
	Spray.step(Track->Shape(), Seen, DeltaSeconds);
	const bool bSnow = Track->Shape().paving == dh::vehicle::Paving::Snow;
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		Cars[i]->AddGrime(Spray.take_grime(i), bSnow);
	}
	if (Trailer)
	{
		Trailer->AddGrime(Spray.take_grime(Seen.size() - 1), bSnow);
	}
	DrawClods();
	DrawPuffs();
}

void ADHSpray::MarkTrack()
{
	for (int32 i = 0; i < int32(Seen.size()); ++i)
	{
		for (int32 w = 0; w < dh::vehicle::kWheelCount; ++w)
		{
			const dh::port::WheelTrace& Wheel = Seen[i].wheels[w];
			FLastMark& Last = LastMarks[i * dh::vehicle::kWheelCount + w];
			const bool bOnTrailer = Wheel.surface == int32(dh::vehicle::Surface::Steel) || Wheel.surface == int32(dh::vehicle::Surface::Wood);
			if (!Wheel.down || bOnTrailer)
			{
				Last.bDown = false;
				continue;
			}
			const dh::port::TrackCoords Here = Track->Spot(Wheel.at);
			const double Along = Here.along - Last.At.along;
			const double Moved = FMath::Square(Along) + FMath::Square(Here.lateral - Last.At.lateral);
			// More than a few metres is a reset or the start line.
			if (!Last.bDown || Moved > 25.0)
			{
				Last = {Here, true};
				continue;
			}
			if (Moved < MarkEvery * MarkEvery)
			{
				continue;
			}
			Track->AddMark(Last.At, Here, dh::port::mark_left(Wheel));
			Last.At = Here;
		}
	}
	Track->FlushMarks();
}

void ADHSpray::DrawClods()
{
	const std::vector<dh::port::Clod>& Now = Spray.clods();
	const int32 Count = FMath::Max(int32(Now.size()), ClodsShown);
	if (Count == 0)
	{
		return;
	}
	Places.Init(Nowhere, Count);
	PlacesBefore.Init(Nowhere, Count);
	Looks.SetNumZeroed(Count * ClodFloats);
	for (int32 i = 0; i < int32(Now.size()); ++i)
	{
		const dh::port::Clod& Clod = Now[i];
		// Tumbling as it flies; squashed once it lies.
		const double Spin = Clod.lying ? 0.0 : Clod.age * (8.0 + 20.0 * Clod.shade);
		FQuat Turn(FVector(Clod.shade - 0.5, 0.6, 0.4).GetSafeNormal(), Spin + Clod.shade * 40.0);
		// The mesh is 1 cm in radius. Shrinks away at the end of its time.
		const double Left = FMath::Clamp((Clod.life - Clod.age) * 2.0, 0.0, 1.0);
		FVector Scale = FVector(1.0, 0.75 + 0.4 * Clod.shade, 0.8) * (Clod.size * 100.0 * Left);
		if (Clod.muck == Muck::Spark || Clod.muck == Muck::Water)
		{
			// A streak along the way it's flying.
			Turn = FRotationMatrix::MakeFromX(DHConvert::Direction(Clod.velocity)).ToQuat();
			Scale.X *= Clod.muck == Muck::Water ? 1.0 + Clod.velocity.length() * 0.5 : 3.0 + Clod.velocity.length() * 1.5;
		}
		else if (Clod.muck == Muck::Splinter)
		{
			Scale.Z *= 0.25;
		}
		else if (Clod.muck == Muck::Wood)
		{
			Scale *= FVector(1.6, 0.35, 0.12);  // broken planks
		}
		Places[i] = FTransform(Turn, DHConvert::Position(Clod.at), Scale);
		PlacesBefore[i] = FTransform(Turn, DHConvert::Position(Clod.before), Scale);
		const FLook Look = ClodLook(Clod.muck);
		const FLinearColor Color = FMath::Lerp(Look.Dark, Look.Light, Clod.shade);
		float* To = &Looks[i * ClodFloats];
		To[0] = Color.R;
		To[1] = Color.G;
		To[2] = Color.B;
		To[3] = Look.Rough;
		To[4] = Clod.muck == Muck::Splinter && Clod.shade > 0.5f ? 0.8f : 0.0f;
		To[5] = Clod.muck == Muck::Spark ? 60.0f * float(1.0 - Clod.age / Clod.life) : 0.0f;
	}
	ClodsShown = int32(Now.size());
	Clods->SetCustomData(0, Count - 1, Looks, false);
	Clods->BatchUpdateInstancesTransforms(0, Places, PlacesBefore, true, true, false);
}

void ADHSpray::DrawPuffs()
{
	const std::vector<dh::port::Puff>& Now = Spray.puffs();
	const int32 Count = FMath::Max(int32(Now.size()), PuffsShown);
	const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (Count == 0 || !Eye)
	{
		return;
	}
	const FVector From = Eye->GetCameraLocation();
	// The farthest first: they blend over each other.
	TArray<TPair<double, int32>> Order;
	Order.Reserve(int32(Now.size()));
	for (int32 i = 0; i < int32(Now.size()); ++i)
	{
		Order.Emplace(-FVector::DistSquared(From, DHConvert::Position(Now[i].at)), i);
	}
	Order.Sort();
	Places.Init(Nowhere, Count);
	Looks.SetNumZeroed(Count * PuffFloats);
	for (int32 i = 0; i < Order.Num(); ++i)
	{
		const dh::port::Puff& Puff = Now[Order[i].Value];
		const FVector At = DHConvert::Position(Puff.at);
		const FVector ToEye = (From - At).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		// Never far from upright: the picture has the light coming from above.
		const FQuat Turn = FQuat(ToEye, (Puff.seed - 0.5) * (0.7 + Puff.age * 0.3)) * FRotationMatrix::MakeFromZ(ToEye).ToQuat();
		Places[i] = FTransform(Turn, At, FVector(Puff.size * 2.0));  // the plane is 1 m across
		const FLinearColor Color = PuffColor(Puff.muck);
		const double Age = Puff.age / Puff.life;
		float* To = &Looks[i * PuffFloats];
		To[0] = Color.R;
		To[1] = Color.G;
		To[2] = Color.B;
		To[3] = Puff.strength * float(FMath::Min(Age * 8.0, 1.0) * FMath::Square(1.0 - Age));
		To[4] = Puff.seed;
		To[5] = float(Age);
	}
	PuffsShown = int32(Now.size());
	Puffs->SetCustomData(0, Count - 1, Looks, false);
	Puffs->BatchUpdateInstancesTransforms(0, Places, true, true, true);
}
