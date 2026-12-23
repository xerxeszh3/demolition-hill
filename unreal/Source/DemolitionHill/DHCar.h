// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <vector>

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "HAL/CriticalSection.h"
#include "PhysicsEngine/BodyInstance.h"

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/driving_aids.hpp"
#include "dh/port/line_driver.hpp"
#include "dh/port/race_driver.hpp"
#include "dh/port/spray.hpp"

#include "DHCar.generated.h"

class ADHTrack;
class UBoxComponent;
class UCameraComponent;
class UPhysicalMaterial;
class UDHBodywork;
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
	double Progress = 0.0;  // m since the line, all laps together
	double HeldFor = 0.0;   // s until the start
	int32 Resets = 0;       // times it had to be put back on the track
	double Engine = 1.0;  // health, 0 = dead
	double Lateral = 0.0;   // m off the centreline
	double Sideways = 0.0;  // degrees between heading and travel
	double Lean = 0.0;      // degrees
	int64 Steps = 0;
};

/** Where every car is, for the drivers to look at. Written and read on the physics thread. */
struct FDHField
{
	FCriticalSection Lock;
	std::vector<dh::port::SeenCar> Cars;
};

/** Who's at the wheel. */
enum class EDHDriver : uint8
{
	Player,
	TestDriver,  // alone round the groove, for measuring
	Racer,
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
	void Setup(const ADHTrack* Track, int32 Style, EDHDriver Who);
	/** Before BeginPlay: joins a race as car Index, held on the grid for HoldSeconds. */
	void Join(const TSharedRef<FDHField>& Race, int32 Index, double HoldSeconds);
	/** How a Racer drives: share of the sensible corner speed, and its favourite line. */
	void SetTemper(double Pace, double Lane);
	void Paint(const FLinearColor& Color);
	/** Where it and its wheels are, for the dirt they throw up. */
	dh::port::SprayCar Trace() const;
	void AddGrime(const dh::port::Grime& More, bool bSnow);
	FDHCarStatus Status() const;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void AsyncPhysicsTickActor(float DeltaTime, float SimTime) override;

	const UDHBodywork& Bodywork() const { return *Body; }
	/** Once a frame, after Trace: knocks, dents and what flies off them. */
	void Wear(float DeltaSeconds, const dh::port::SprayCar& Now, dh::port::Spray& Spray);
	virtual void DispatchPhysicsCollisionHit(const FRigidBodyCollisionInfo& MyInfo, const FRigidBodyCollisionInfo& OtherInfo, const FCollisionImpactData& Impact) override;

	/** Back on the track; a car that's done for is fixed on the way. */
	void PutBack();
	/** A hit out of nowhere, head on or from behind (N s). For tests. */
	void Knock(bool bNose, double Impulse);
	/** Straight on at full throttle, whatever's there. For tests. */
	bool bRunAmok = false;
	/** Pulls the handbrake now and then, to see it slide. For tests. */
	bool bShowOff = false;

	/** Seconds of a camera parked beside the car, for pictures. 0 = chase. */
	bool bSideCamera = false;

private:
	void SetMassProperties();
	void PutBackOnTrack(const dh::port::TrackCoords& At);
	void ReadControls();
	void PlaceWheels();
	void MoveCamera(float DeltaSeconds);

	UPROPERTY()
	TObjectPtr<UBoxComponent> Lower;
	UPROPERTY()
	TObjectPtr<UBoxComponent> Cabin;
	UPROPERTY()
	TObjectPtr<UDHBodywork> Body;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY()
	TObjectPtr<UPhysicalMaterial> BodyMaterial;
	int32 Style_ = 0;
	FLinearColor Color_ = FLinearColor::White;
	bool bPainted = false;
	bool bWheelsFaceOut = false;
	dh::port::Grime Grime;
	dh::port::Grime GrimeShown;

	FBodyInstanceAsyncPhysicsTickHandle Handle;
	FVector Heading = FVector::ForwardVector;
	bool bResetKeyDown = false;
	EDHDriver Who = EDHDriver::Player;
	TSharedPtr<FDHField> Field;
	int32 FieldIndex = 0;
	int64 HoldSteps = 0;

	// Physics thread only once play has begun.
	dh::port::OvalTrack Oval;
	dh::vehicle::OvalGround Ground;
	dh::port::CarSetup Spec;
	dh::port::Chassis Chassis;
	dh::port::DrivingAids Aids;
	dh::port::KeyboardThrottle Foot;
	dh::port::LineDriver Driver;
	dh::port::RaceDriver Racer;
	std::vector<dh::port::SeenCar> Others;
	dh::port::LapClock Clock;

	// Handed between the threads.
	std::atomic<bool> bWantsReset{false};
	mutable FCriticalSection Lock;
	dh::vehicle::DriverInput Controls;
	double Driven = 0.0;  // s
	FDHCarStatus Shared;
	dh::port::SprayCar SharedTrace;
	dh::vehicle::HandlingModifiers Handling;
	bool bAlive = true;
	FTransform WheelPoses[dh::vehicle::kWheelCount];
};
