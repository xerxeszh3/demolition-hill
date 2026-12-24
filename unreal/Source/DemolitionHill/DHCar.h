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
#include "dh/port/hill.hpp"
#include "dh/port/line_driver.hpp"
#include "dh/port/race.hpp"
#include "dh/port/race_driver.hpp"
#include "dh/port/sound.hpp"
#include "dh/port/spray.hpp"

#include "DHCar.generated.h"

class ADHCar;
class ADHTrack;
class ADHTrailer;
class UBoxComponent;
class UCameraComponent;
class UDHBodywork;
class UStaticMeshComponent;

/** What the rest of the game may know about a car, copied once a physics step. */
struct FDHCarStatus
{
	double Speed = 0.0;  // m/s over the ground
	double Rpm = 0.0;
	double Throttle = 0.0;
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
	// Only with the trailer about:
	bool bAboard = false;
	int32 Boardings = 0;
	double Hold = 0.0;   // 0..1 of the lap it takes to win
	bool bLapped = false;
	double ToRamp = 0.0;  // m up the road, negative when it's just behind
};

/**
 * What the cars of a race share: where everyone is, for the drivers to look
 * at, and how the race or the round on the trailer stands. Written and read on the
 * physics thread, where the cars, the truck and the trailer take turns.
 */
struct FDHField
{
	static constexpr double Countdown = 3.0;  // s on the grid

	FCriticalSection Lock;  // of Cars, Round, Race and Rounds, which the game reads as well
	std::vector<dh::port::SeenCar> Cars;
	dh::port::HillRound Round;  // with a trailer
	dh::port::RaceRound Race;   // without
	int32 Rounds = 0;

	// Set before play begins.
	TArray<ADHCar*> Actors;
	ADHCar* Truck = nullptr;
	ADHTrailer* Trailer = nullptr;  // null in a plain race
	int32 Laps = 0;                 // of a plain race; 0 goes on for ever

	std::atomic<uint32> Seed{1};  // of the next round's truck driver
	std::atomic<bool> bNewRound{true};

	/** Where car Index lines up. The player is at the back, with everybody to pass. */
	dh::port::Pose Start(const dh::port::OvalTrack& Oval, int32 Index) const;
	/** Physics thread: every car on its place, held there for the countdown. */
	std::vector<dh::port::SeenCar> LineUp(const dh::port::OvalTrack& Oval);
	/** The same, for a race. */
	void StartRace(const dh::port::OvalTrack& Oval);
};

/** Who's at the wheel. */
enum class EDHDriver : uint8
{
	Player,
	TestDriver,  // alone round the groove, for measuring
	Racer,
	Truck,  // tows the trailer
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
	/** The same for the tow truck, which nothing can break. */
	void SetupTruck(const ADHTrack* Track);
	/** Before BeginPlay: joins a race as car Index, held on the grid for HoldSeconds. */
	void Join(const TSharedRef<FDHField>& Race, int32 Index, double HoldSeconds);
	/** How a Racer drives: share of the sensible corner speed, and its favourite line. */
	void SetTemper(double Pace, double Lane);
	/** The same with a trailer about: 0..1 how early and hard it goes after riders, the side it prefers, its line. */
	void SetHunter(double Aggression, double Side, double Lane);
	/** What to call it. */
	FString Title;
	void Paint(const FLinearColor& Color);
	/** Where it and its wheels are, for the dirt they throw up. */
	dh::port::SprayCar Trace() const;
	void AddGrime(const dh::port::Grime& More, bool bSnow);
	FDHCarStatus Status() const;
	/** What there is to hear of it since the last time it was asked. */
	dh::port::CarNoise TakeNoise();
	int32 Style() const { return Style_; }

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void AsyncPhysicsTickActor(float DeltaTime, float SimTime) override;

	const UDHBodywork& Bodywork() const { return *Body; }
	/** Once a frame, after Trace: knocks, dents and what flies off them. */
	void Wear(float DeltaSeconds, const dh::port::SprayCar& Now, dh::port::Spray& Spray);
	virtual void DispatchPhysicsCollisionHit(const FRigidBodyCollisionInfo& MyInfo, const FRigidBodyCollisionInfo& OtherInfo, const FCollisionImpactData& Impact) override;

	/** Back on the track; a car that's done for is fixed on the way, but not in a round on the hill. */
	void PutBack();
	void Repair();
	/** A hit out of nowhere, head on or from behind (N s). For tests. */
	void Knock(bool bNose, double Impulse);
	/** Straight on at full throttle, whatever's there. For tests. */
	bool bRunAmok = false;
	/** Pulls the handbrake now and then, to see it slide. For tests. */
	bool bShowOff = false;

	// Physics thread.
	bool CanRead() const { return Handle.IsValid(); }
	dh::port::BodyState Read();
	double GroundSpeed() const { return Chassis.ground_speed(); }
	bool WantsRigReset() const { return Tower.needs_reset(); }
	/** Stands it there, and holds it for a while. */
	void Place(const dh::port::Pose& To, double HoldSeconds);

	/** Seconds of a camera parked beside the car, for pictures. 0 = chase. */
	bool bSideCamera = false;

private:
	void Setup(const ADHTrack* Track, const dh::port::CarSetup& What, EDHDriver Driving);
	/** Which wheels stand on the trailer. */
	int32 FindGround(const dh::port::BodyState& State, std::array<dh::port::WheelHit, dh::vehicle::kWheelCount>& Hits);
	/** The pedals and wheel as the car gets them. */
	void Apply(const dh::vehicle::DriverInput& Input);
	/** False once the pedals are for the driving aids to sort out. */
	bool Drive(const dh::port::BodyState& State, bool bAboard, double DeltaTime, dh::vehicle::DriverInput& Raw);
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
	int32 Style_ = 0;
	FLinearColor Color_ = FLinearColor::White;
	bool bPainted = false;
	bool bWheelsFaceOut = false;
	std::vector<dh::port::Impact> Knocks;  // since the last TakeNoise
	int32 PiecesOff = 0;
	bool bDragging = false;
	dh::port::Grime Grime;
	dh::port::Grime GrimeShown;

	FBodyInstanceAsyncPhysicsTickHandle Handle;
	FVector Heading = FVector::ForwardVector;
	bool bResetKeyDown = false;
	EDHDriver Who = EDHDriver::Player;
	TSharedPtr<FDHField> Field;
	int32 FieldIndex = 0;  // none for the truck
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
	dh::port::HillDriver Hunter;
	dh::port::TruckDriver Tower;
	bool bWasAboard = false;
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
