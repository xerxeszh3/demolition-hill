// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "HAL/CriticalSection.h"
#include "PhysicsEngine/BodyInstance.h"

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/driving_aids.hpp"
#include "dh/port/line_driver.hpp"

#include "DHCar.generated.h"

class ADHTrack;
class UBoxComponent;
class UCameraComponent;
class UPhysicalMaterial;
class UStaticMeshComponent;

/** What the rest of the game may know about a car, copied once a physics step. */
struct FDHCarStatus
{
	double Speed = 0.0;  // m/s over the ground
	double Rpm = 0.0;
	int32 Gear = 1;
	int32 Laps = 0;
	double LastLap = 0.0;
	double CurrentLap = 0.0;
	double Lateral = 0.0;   // m off the centreline
	double Sideways = 0.0;  // degrees between heading and travel
	double Lean = 0.0;      // degrees
	int64 Steps = 0;
};

/**
 * A car: Unreal moves and collides the body, dh::port::Chassis decides what
 * the wheels do to it 120 times a second on the physics thread.
 */
UCLASS()
class ADHCar : public APawn
{
	GENERATED_BODY()

public:
	ADHCar();

	/** Before BeginPlay. Style as in dh::port::BodyStyle. */
	void Setup(const ADHTrack* Track, int32 Style, bool bDriveItself);
	FDHCarStatus Status() const;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void AsyncPhysicsTickActor(float DeltaTime, float SimTime) override;

	/** Seconds of a camera parked beside the car, for pictures. 0 = chase. */
	bool bSideCamera = false;

private:
	void SetMassProperties();
	void ReadControls();
	void PlaceWheels();
	void MoveCamera(float DeltaSeconds);

	UPROPERTY()
	TObjectPtr<UBoxComponent> Lower;
	UPROPERTY()
	TObjectPtr<UBoxComponent> Cabin;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY()
	TObjectPtr<UPhysicalMaterial> BodyMaterial;

	FBodyInstanceAsyncPhysicsTickHandle Handle;
	FVector Heading = FVector::ForwardVector;
	bool bDrivesItself = false;

	// Physics thread only once play has begun.
	dh::port::OvalTrack Oval;
	dh::vehicle::OvalGround Ground;
	dh::port::CarSetup Spec;
	dh::port::Chassis Chassis;
	dh::port::DrivingAids Aids;
	dh::port::KeyboardThrottle Foot;
	dh::port::LineDriver Driver;
	dh::port::LapClock Clock;

	// Handed between the threads.
	mutable FCriticalSection Lock;
	dh::vehicle::DriverInput Controls;
	FDHCarStatus Shared;
	FTransform WheelPoses[dh::vehicle::kWheelCount];
};
