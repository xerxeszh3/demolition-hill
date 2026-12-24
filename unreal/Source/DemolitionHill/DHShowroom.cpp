// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHShowroom.h"

#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

#include "DHBody.h"
#include "DHBodywork.h"
#include "DHConvert.h"

namespace
{
	const FVector Spot(300.0, 60.0, 0.0);  // cm, in the infield
	constexpr double TableHigh = 18.0;
	constexpr double RideHeight = 72.0;
	constexpr float Turn = 14.0f;  // deg/s
}

ADHShowroom::ADHShowroom()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Table = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Table"));
	Table->SetupAttachment(RootComponent);
	Table->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Table->SetRelativeLocation(Spot + FVector(0.0, 0.0, TableHigh * 0.5));
	Table->SetRelativeScale3D(FVector(6.4, 6.4, TableHigh * 0.01));
	Stand = CreateDefaultSubobject<USceneComponent>(TEXT("Stand"));
	Stand->SetupAttachment(RootComponent);
	Stand->SetRelativeLocationAndRotation(Spot + FVector(0.0, 0.0, TableHigh + RideHeight), FRotator(0.0, 215.0, 0.0));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	// The car on the right, the menu on the left, the fair behind.
	const FVector From = Spot + FVector(-690.0, 0.0, 165.0);
	const FVector At = Spot + FVector(0.0, -175.0, 80.0);
	Camera->SetRelativeLocationAndRotation(From, (At - From).Rotation());
	Camera->SetFieldOfView(66.0f);
}

void ADHShowroom::Open(bool bNight)
{
	Table->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
	Table->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_Stand.M_Stand")));
	struct FLamp
	{
		FVector At;
		float Candelas;
		FLinearColor Color;
	};
	// A warm one in front, a cool one behind to draw the outline.
	const FLamp Lamps[] = {{FVector(-560.0, -420.0, 420.0), 330.0f, FLinearColor(1.0f, 0.86f, 0.68f)},
		{FVector(420.0, 460.0, 380.0), 420.0f, FLinearColor(0.62f, 0.78f, 1.0f)}};
	// By day only the first, against the car's own shadow.
	for (const FLamp& Lamp : MakeArrayView(Lamps, bNight ? 2 : 1))
	{
		USpotLightComponent* Light = NewObject<USpotLightComponent>(this);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Lamp.Candelas);
		Light->SetLightColor(Lamp.Color);
		Light->SetInnerConeAngle(18.0f);
		Light->SetOuterConeAngle(38.0f);
		Light->SetSourceRadius(25.0f);
		Light->SetAttenuationRadius(1600.0f);
		Light->SetVolumetricScatteringIntensity(0.15f);
		Light->SetupAttachment(RootComponent);
		Light->SetRelativeLocationAndRotation(Spot + Lamp.At, (FVector(0.0, 0.0, 60.0) - Lamp.At).Rotation());
		Light->RegisterComponent();
	}
}

void ADHShowroom::Show(int32 Style, const FLinearColor& Paint)
{
	if (Shown != Style)
	{
		Shown = Style;
		if (Body)
		{
			TArray<USceneComponent*> Old;
			Body->GetChildrenComponents(true, Old);
			for (USceneComponent* Child : Old)
			{
				Child->DestroyComponent();
			}
			Body->DestroyComponent();
		}
		for (UStaticMeshComponent* Wheel : Wheels)
		{
			Wheel->DestroyComponent();
		}
		Wheels.Reset();

		const dh::port::CarSetup Spec = dh::port::car_setup(static_cast<dh::port::BodyStyle>(Style));
		Body = NewObject<UDHBodywork>(this);
		Body->SetupAttachment(Stand);
		Body->RegisterComponent();
		Body->Build(Spec, Style, uint32(Style * 101 + 7));  // the same as the player's own

		// Standing on its springs, on flat ground.
		dh::port::Chassis Chassis(Spec.params);
		Chassis.mount_height = Spec.mount_height;
		Chassis.axle_offset = Spec.axle_offset;
		dh::port::BodyState Still;
		Still.pose.origin = {0.0, RideHeight * 0.01, 0.0};
		Still.center_of_mass = Still.pose.to_world(Spec.center_of_mass);
		std::array<dh::port::WheelHit, dh::vehicle::kWheelCount> Hits;
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			Hits[i] = Chassis.land(i, Still.pose, {}, {0.0, 1.0, 0.0});
		}
		Chassis.step(1.0 / 120.0, Still, Hits);
		UStaticMesh* Own = DHBody::Mesh(FString(UTF8_TO_TCHAR(Spec.name)) + TEXT("_Wheel"), false);
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			UStaticMeshComponent* Wheel = NewObject<UStaticMeshComponent>(this);
			Wheel->SetStaticMesh(Own ? Own : DHBody::Mesh(TEXT("Wheel")));
			Wheel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Wheel->SetupAttachment(Stand);
			Wheel->SetRelativeTransform(DHBody::Wheel(Chassis, i, Own != nullptr));
			Wheel->RegisterComponent();
			Wheels.Add(Wheel);
		}
	}
	Body->Paint(Paint);
}

void ADHShowroom::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Stand->AddLocalRotation(FRotator(0.0, Turn * DeltaSeconds, 0.0));
}
