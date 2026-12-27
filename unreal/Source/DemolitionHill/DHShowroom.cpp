// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHShowroom.h"

#include <algorithm>

#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

#include "DHBody.h"
#include "DHBodywork.h"
#include "DHConvert.h"
#include "DHDriver.h"

namespace
{
	const FVector Spot(300.0, 60.0, 0.0);  // cm, in the infield
	constexpr double TableHigh = 18.0;
	constexpr double RideHeight = dh::port::kRideHeight * 100.0;
	constexpr float Turn = 14.0f;  // deg/s
	// The car on the right, the menu on the left, the fair behind.
	const FVector From = Spot + FVector(-690.0, 0.0, 165.0);
	const FVector At = Spot + FVector(0.0, -175.0, 80.0);
	constexpr float Fov = 66.0f;
	// The same from close by, for the driver: from the face.
	const FVector CloseFrom(-175.0, 10.0, 14.0);
	const FVector CloseAt(0.0, -44.0, -8.0);
	constexpr float CloseFov = 46.0f;
	constexpr float CloseYaw = 236.0f;  // this way round the face is to the camera...
	constexpr float CloseSwing = 6.0f;  // ... give or take
	constexpr float PastMirror = 17.0f;  // the hatch has a big mirror in the way
	constexpr float CloseQuick = 3.5f;   // 1/s
	// And for a front wheel, steered this far out.
	const FVector TyreFrom(-165.0, -4.0, 22.0);
	const FVector TyreAt(0.0, -46.0, 6.0);
	constexpr float TyreFov = 44.0f;
	constexpr float TyreYaw = 238.0f;
	constexpr float TyreSteer = 30.0f;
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
	Camera->SetRelativeLocationAndRotation(From, (At - From).Rotation());
	Camera->SetFieldOfView(Fov);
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

void ADHShowroom::Show(int32 Style, const FLinearColor& Paint, int32 Person, int32 Tyres, const dh::port::Wear& Wear, int32 Job, int32 Number, const dh::port::GearSet& Gear)
{
	const auto Same = [](const dh::port::Wear& A, const dh::port::Wear& B) {
		return A.health == B.health && A.lost == B.lost && std::equal(A.marks.begin(), A.marks.end(), B.marks.begin(), B.marks.end(), [](const dh::port::Impact& P, const dh::port::Impact& Q) { return P.impulse == Q.impulse && P.point.x == Q.point.x && P.point.z == Q.point.z; });
	};
	const bool bShowsNumber = std::any_of(Gear.begin(), Gear.end(), [](int Each) { return dh::port::gear(Each) && dh::port::gear(Each)->numbered; });
	const bool bNew = Shown != Style || Bolted != Gear || (bShowsNumber && Numbered != Number);
	if (Shown != Style || Sitting != Person)
	{
		Sitting = Person;
		if (Occupant)
		{
			TArray<USceneComponent*> Old;
			Occupant->GetChildrenComponents(true, Old);
			for (USceneComponent* Child : Old)
			{
				Child->DestroyComponent();
			}
			Occupant->DestroyComponent();
			Occupant = nullptr;
		}
	}
	if (!Occupant && Person != INDEX_NONE)
	{
		Occupant = NewObject<UDHDriver>(this);
		Occupant->SetupAttachment(Stand);
		Occupant->RegisterComponent();
		Occupant->Sit(Person, dh::port::seat_of(static_cast<dh::port::BodyStyle>(Style)));
	}
	if (bNew)
	{
		Shown = Style;
		Bolted = Gear;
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
		Straight.Reset();

		dh::port::CarSetup Spec = dh::port::car_setup(static_cast<dh::port::BodyStyle>(Style));
		dh::port::bolt_on(Spec, Gear);
		Body = NewObject<UDHBodywork>(this);
		Body->SetupAttachment(Stand);
		Body->RegisterComponent();
		Body->Build(Spec, Style, uint32(Style * 101 + 7), Number);  // the same as the player's own

		// Standing on its springs, on flat ground.
		dh::port::Chassis Chassis(Spec.params);
		Chassis.mount_height = Spec.mount_height;
		Chassis.axle_offset = Spec.axle_offset;
		const double High = dh::port::ride_height(Spec);
		Stand->SetRelativeLocation(Spot + FVector(0.0, 0.0, TableHigh + High * 100.0));
		dh::port::BodyState Still;
		Still.pose.origin = {0.0, High, 0.0};
		Still.center_of_mass = Still.pose.to_world(Spec.center_of_mass);
		std::array<dh::port::WheelHit, dh::vehicle::kWheelCount> Hits;
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			Hits[i] = Chassis.land(i, Still.pose, {}, {0.0, 1.0, 0.0});
		}
		Chassis.step(1.0 / 120.0, Still, Hits);
		bool bOwn = false;
		UStaticMesh* Round = DHBody::WheelMesh(Spec, bOwn);
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			UStaticMeshComponent* Wheel = NewObject<UStaticMeshComponent>(this);
			Wheel->SetStaticMesh(Round);
			Wheel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Wheel->SetupAttachment(Stand);
			Wheel->SetRelativeTransform(DHBody::Wheel(Chassis, i, bOwn));
			Wheel->SetRelativeScale3D(DHBody::WheelSize(Spec));
			Wheel->RegisterComponent();
			Wheels.Add(Wheel);
			Straight.Add(Wheel->GetRelativeRotation().Quaternion());
		}
	}
	for (UStaticMeshComponent* Wheel : Wheels)
	{
		DHBody::Tread(Wheel, Tyres);
	}
	if (bNew || !Same(Worn, Wear))
	{
		Worn = Wear;
		Body->Wear(Worn);
	}
	Body->Paint(Paint);
	if (bNew || Decorated != Job || Numbered != Number)
	{
		Decorated = Job;
		Numbered = Number;
		Body->Decorate(Job, Number);
	}
}

void ADHShowroom::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	if (Body)
	{
		// Dents come up when they're ready, and what's loose swings.
		dh::port::SprayCar Still;
		Still.pose = DHConvert::Pose(Body->GetComponentLocation(), Body->GetComponentQuat());
		Body->Step(DeltaSeconds, Still, nullptr);
	}
	Near = FMath::FInterpTo(Near, bClose && Occupant ? 1.0f : 0.0f, DeltaSeconds, CloseQuick);
	NearTyre = FMath::FInterpTo(NearTyre, bTyres && Wheels.Num() ? 1.0f : 0.0f, DeltaSeconds, CloseQuick);
	for (int32 i = 0; i < FMath::Min(Wheels.Num(), 2); ++i)
	{
		Wheels[i]->SetRelativeRotation(FQuat(FVector::UpVector, -FMath::DegreesToRadians(TyreSteer * NearTyre)) * Straight[i]);
	}
	const double Yaw = Stand->GetRelativeRotation().Yaw;
	const double Rest = (bTyres ? TyreYaw : CloseYaw + (Shown == int32(dh::port::BodyStyle::Hatch) ? PastMirror : 0.0f)) + CloseSwing * FMath::Sin(Clock * 0.45f);
	Stand->SetRelativeRotation(FRotator(0.0, bClose || bTyres ? Yaw + FMath::FindDeltaAngleDegrees(Yaw, Rest) * FMath::Min(DeltaSeconds * CloseQuick, 1.0f) : Yaw + Turn * DeltaSeconds, 0.0));
	FVector Eye = From;
	FVector To = At;
	float Wide = Fov;
	if (Wheels.Num())
	{
		const FVector Hub = Stand->GetRelativeTransform().TransformPosition(Wheels[0]->GetRelativeLocation());
		Eye += (Hub + TyreFrom - From) * NearTyre;
		To += (Hub + TyreAt - At) * NearTyre;
		Wide += (TyreFov - Fov) * NearTyre;
	}
	if (Occupant)
	{
		const FVector Face = Stand->GetRelativeTransform().TransformPosition(Occupant->Face());
		Eye += (Face + CloseFrom - From) * Near;
		To += (Face + CloseAt - At) * Near;
		Wide += (CloseFov - Fov) * Near;
	}
	Camera->SetRelativeLocationAndRotation(Eye, (To - Eye).Rotation());
	Camera->SetFieldOfView(Wide);
	if (!Occupant)
	{
		return;
	}
	// A look round now and then, or at whoever's looking in.
	const double Glance = FMath::Sin(Clock * 0.6f) * FMath::Sin(Clock * 0.23f);
	Occupant->Step(DeltaSeconds, {}, FMath::Lerp(Glance * 0.9, -0.85 + Glance * 0.3, double(Near)), FVector::ZeroVector);
}
