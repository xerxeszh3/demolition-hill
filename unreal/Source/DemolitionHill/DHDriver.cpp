// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHDriver.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

#include "DHBody.h"
#include "DHConvert.h"
#include "DemolitionHill.h"

namespace
{
	constexpr float PersonSeen = 45000.0f;  // cm, and 40% of that on the lowest quality: right across any track, or cars look empty
	// The smoke: a strip that turns to the camera, after Jim Smith's
	// (game/shaders/cigarette_smoke.gdshader in github.com/benzmac16v/demolition-hill).
	constexpr int32 WispRows = 16;
	constexpr double WispHigh = 34.0;  // cm; WISP in import_art.py knows this
	constexpr float WispSeen = 3500.0f;
	constexpr double WindShare = 0.018;  // of the car's speed; the windows keep most of it out
	constexpr double MostWind = 26.0;    // cm
	constexpr float WindQuick = 3.0f;    // 1/s
	constexpr float CigaretteSmoke = 0.34f, CigarSmoke = 0.5f;
}

void UDHDriver::Sit(int32 Person, const dh::port::Seat& Seat)
{
	const dh::port::Person& Who = dh::port::person(Person);
	SetRelativeLocation(DHConvert::Position(Seat.hips));
	SetRelativeScale3D(FVector(Seat.size));
	Neck = DHConvert::Position(Who.neck);
	const auto Load = [&Who](const FString& What) {
		const FString Name = FString(UTF8_TO_TCHAR(Who.name)) + What;
		const FString Path = FString::Printf(TEXT("/Game/Art/Drivers/%s.%s"), *Name, *Name);
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("No mesh %s: run Scripts/import_art.py"), *Path);
		}
		return Mesh;
	};
	const auto Part = [this](UStaticMesh* Mesh) {
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(GetOwner());
		Component->SetStaticMesh(Mesh);
		Component->SetupAttachment(this);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetRelativeRotation(DHBody::MeshTurn);
		Component->SetCullDistance(PersonSeen);
		Component->RegisterComponent();
		return Component;
	};
	Body = Part(Load(TEXT("_Body")));
	Head = Part(Load(TEXT("_Head")));
	Arms.Reset();
	for (int32 i = 0; i < dh::port::Salute::kArms; ++i)
	{
		Arms.Add(Load(FString::Printf(TEXT("_Arm%d"), i)));
	}
	LeftArm = Part(Arms[0]);
	Head->SetRelativeLocation(Neck);

	UMaterialInterface* Look = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_Wisp.M_Wisp"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Who.smokes == dh::port::Smokes::Nothing || !Look)
	{
		return;
	}
	TArray<FVector> Corners, Normals;
	TArray<FVector2D> UVs;
	TArray<int32> Triangles;
	for (int32 Row = 0; Row <= WispRows; ++Row)
	{
		const double Up = double(Row) / WispRows;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Corners.Add(FVector(0.0, 0.0, Up * WispHigh));
			Normals.Add(FVector::UpVector);
			UVs.Add(FVector2D(Side, Up));
		}
		if (Row > 0)
		{
			const int32 At = Row * 2;
			Triangles.Append({At - 2, At, At - 1, At - 1, At, At + 1});
		}
	}
	Wisp = NewObject<UProceduralMeshComponent>(GetOwner());
	Wisp->SetupAttachment(Head);
	Wisp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Wisp->SetCastShadow(false);
	Wisp->SetVisibleInRayTracing(false);
	Wisp->SetAffectDynamicIndirectLighting(false);
	Wisp->SetAffectDistanceFieldLighting(false);
	Wisp->SetCullDistance(WispSeen);
	Wisp->SetBoundsScale(3.0f);
	// Upright, however the head's held.
	Wisp->SetUsingAbsoluteRotation(true);
	Wisp->SetUsingAbsoluteScale(true);
	// Drawn over the windows it's behind, or they'd hide it.
	Wisp->SetTranslucentSortPriority(1);
	Wisp->RegisterComponent();
	Wisp->SetRelativeLocation(DHBody::MeshTurn.UnrotateVector(DHConvert::Position(Who.ember)));
	Wisp->CreateMeshSection(0, Corners, Triangles, Normals, UVs, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	Smoke = UMaterialInstanceDynamic::Create(Look, this);
	Smoke->SetScalarParameterValue(TEXT("Strength"), Who.smokes == dh::port::Smokes::Cigar ? CigarSmoke : CigaretteSmoke);
	Smoke->SetScalarParameterValue(TEXT("Seed"), float(Person) * 0.37f);
	Wisp->SetMaterial(0, Smoke);
}

FRotator UDHDriver::Nodding() const { return DHConvert::Rotation(Sway.pose()).Rotator(); }

bool UDHDriver::Here() const
{
	return Body && Head && LeftArm && Body->GetStaticMesh() && Head->GetStaticMesh() && LeftArm->GetStaticMesh() && Body->IsVisible() && Head->IsVisible();
}

FVector UDHDriver::Eyes() const
{
	return GetRelativeTransform().TransformPosition(Neck + Nodding().RotateVector(FVector(9.0, 0.0, 12.5)));
}

void UDHDriver::LookThrough(bool bOn)
{
	if (Head)
	{
		Head->bCastHiddenShadow = true;
		Head->SetHiddenInGame(bOn, true);  // the smoke as well
	}
}

void UDHDriver::Step(float DeltaSeconds, const dh::port::Vec3& Pull, double Steer, const FVector& Velocity)
{
	if (!Head)
	{
		return;
	}
	const int32 Before = Arm.arm();
	Arm.step(DeltaSeconds, bWaves);
	if (Arm.arm() != Before)
	{
		LeftArm->SetStaticMesh(Arms[Arm.arm()]);
	}
	SetRelativeRotation(FRotator(0.0, 0.0, -FMath::RadiansToDegrees(Arm.lean())));
	Sway.step(DeltaSeconds, Pull, Steer);
	Head->SetRelativeRotation(DHConvert::Rotation(Sway.pose()) * DHBody::MeshTurn);
	if (Smoke)
	{
		const FVector Now = (-Velocity * WindShare).GetClampedToMaxSize(MostWind);
		Wind = FMath::Lerp(Wind, Now, FMath::Min(DeltaSeconds * WindQuick, 1.0f));
		Smoke->SetVectorParameterValue(TEXT("Wind"), FLinearColor(float(Wind.X), float(Wind.Y), float(Wind.Z)));
	}
}
