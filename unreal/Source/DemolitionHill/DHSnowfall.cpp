// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHSnowfall.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"

#include "DemolitionHill.h"

namespace
{
	struct FLayer
	{
		float Box;  // m each way; they all fit into the biggest a whole number of times
		int32 Count;
	};
	// Many close by, and the odd one further off.
	constexpr FLayer LightLayers[] = {{16.0f, 14000}, {64.0f, 36000}};
	constexpr FLayer HeavyLayers[] = {{16.0f, 26000}, {64.0f, 70000}};
	constexpr FLayer RainLayers[] = {{16.0f, 9000}, {32.0f, 18000}};
	constexpr double Biggest = 64.0;
	/** As FLAKE has it. */
	struct FFall
	{
		float Size;     // m from the middle to the edge of a big one
		float Fall;     // m/s, of the slowest
		float Sway;     // 0..1
		float Shutter;  // s that each is drawn out over
		float Dense;    // how much of what's behind it covers
	};
	constexpr FFall Snow{0.0075f, 1.0f, 1.0f, 0.004f, 0.6f};  // clumps, to be seen at speed
	constexpr FFall Snowstorm{0.0085f, 1.7f, 1.0f, 0.004f, 0.7f};
	constexpr FFall Rain{0.0011f, 7.5f, 0.0f, 0.016f, 0.6f};
	// The light that comes through and round them, which the lamps' own doesn't cover.
	constexpr float NightGlow = 0.09f;
	constexpr float DayGlow = 0.4f;
	constexpr float Grain = 1024.0f;        // places are told apart exactly by the card's short numbers
	constexpr double FastestEye = 90.0;     // m/s; anything more is a cut to another camera
	constexpr float GoingSmooth = 12.0f;    // 1/s
	constexpr float ClockStartsOver = 3600.0f;  // s, before the numbers get coarse
}

ADHSnowfall::ADHSnowfall()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	Flakes = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Flakes"));
	RootComponent = Flakes;
	Flakes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Flakes->SetCastShadow(false);
	Flakes->SetVisibleInRayTracing(false);
	Flakes->SetAffectDynamicIndirectLighting(false);
	Flakes->SetAffectDistanceFieldLighting(false);
}

void ADHSnowfall::BeginPlay()
{
	Super::BeginPlay();
	UMaterialInterface* Look = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_Snowfall.M_Snowfall"));
	if (!Look)
	{
		UE_LOG(LogDemolitionHill, Warning, TEXT("No falling snow: run Scripts/import_art.py"));
		return;
	}
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> Places, More, Boxes, Corners;
	TArray<int32> Triangles;
	FRandomStream Dice(24);
	const auto Roll = [&Dice] { return FMath::FloorToFloat(Dice.FRand() * Grain) / Grain; };
	for (const FLayer& Layer : bRain ? MakeArrayView(RainLayers) : bHeavy ? MakeArrayView(HeavyLayers) : MakeArrayView(LightLayers))
	{
		for (int32 i = 0; i < Layer.Count; ++i)
		{
			const FVector At(Roll(), Roll(), Roll());
			const float Seed = Roll();
			const int32 First = Vertices.Num();
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				Vertices.Add((At - 0.5) * Layer.Box * 100.0);
				Normals.Add(FVector::UpVector);
				Places.Add(FVector2D(At.X, At.Y));
				More.Add(FVector2D(At.Z, Seed));
				Boxes.Add(FVector2D(Layer.Box, 0.0));
				Corners.Add(FVector2D(Corner % 2 ? 1.0 : -1.0, Corner / 2 ? 1.0 : -1.0));
			}
			Triangles.Append({First, First + 1, First + 2, First + 1, First + 3, First + 2});
		}
	}
	Flakes->CreateMeshSection(0, Vertices, Triangles, Normals, Places, More, Boxes, Corners, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	Material = UMaterialInstanceDynamic::Create(Look, this);
	const FFall& Way = bRain ? Rain : bHeavy ? Snowstorm : Snow;
	Material->SetScalarParameterValue(TEXT("Size"), Way.Size);
	Material->SetScalarParameterValue(TEXT("Fall"), Way.Fall);
	Material->SetScalarParameterValue(TEXT("Sway"), Way.Sway);
	Material->SetScalarParameterValue(TEXT("Shutter"), Way.Shutter);
	Material->SetScalarParameterValue(TEXT("Dense"), Way.Dense);
	Material->SetScalarParameterValue(TEXT("Glow"), FMath::Lerp(NightGlow, DayGlow, Daylight));
	Flakes->SetMaterial(0, Material);
}

void ADHSnowfall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Material || !Player || !Player->PlayerCameraManager)
	{
		return;
	}
	// A frame behind is as good: this only says which box of the world to fill.
	const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
	const FVector Speed = (Eye - LastEye) / FMath::Max(DeltaSeconds, 0.001f) * 0.01;
	const bool bCut = Speed.Size() > FastestEye;
	Going = bCut ? FVector::ZeroVector : FMath::Lerp(Going, Speed, FMath::Min(DeltaSeconds * GoingSmooth, 1.0f));
	LastEye = Eye;
	Clock = FMath::Fmod(Clock + DeltaSeconds, ClockStartsOver);
	SetActorLocation(Eye);
	const FVector Metres = Eye * 0.01;
	const auto Within = [](double Value) { return float(Value - FMath::FloorToDouble(Value / Biggest) * Biggest); };
	Material->SetVectorParameterValue(TEXT("Eye"), FLinearColor(Within(Metres.X), Within(Metres.Y), Within(Metres.Z)));
	Material->SetVectorParameterValue(TEXT("Going"), FLinearColor(float(Going.X), float(Going.Y), float(Going.Z)));
	Material->SetScalarParameterValue(TEXT("Clock"), Clock);
}
