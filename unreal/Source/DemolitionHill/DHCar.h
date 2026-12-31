// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <vector>

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "HAL/CriticalSection.h"
#include "PhysicsEngine/BodyInstance.h"

#include "dh/port/arcade.hpp"
#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/conditions.hpp"
#include "dh/port/crash.hpp"
#include "dh/port/driving_aids.hpp"
#include "dh/port/gamepads.hpp"
#include "dh/port/gear_lever.hpp"
#include "dh/port/hill.hpp"
#include "dh/port/line_driver.hpp"
#include "dh/port/race.hpp"
#include "dh/port/race_driver.hpp"
#include "dh/port/snapshot.hpp"
#include "dh/port/derby.hpp"
#include "dh/port/sound.hpp"
#include "dh/port/ruts.hpp"
#include "dh/port/spray.hpp"

#include "DHControls.h"

#include "DHCar.generated.h"

class ADHCar;
class ADHTrack;
struct FDHRuts;
struct FDHCrashes;
class ADHTrailer;
class UBoxComponent;
class UCameraComponent;
class USpotLightComponent;
class UDHBodywork;
class UDHDriver;
class UStaticMeshComponent;

/** What the rest of the game may know about a car, copied once a physics step. */
struct FDHCarStatus
{
	double Speed = 0.0;  // m/s over the ground
	double Rpm = 0.0;
	double Throttle = 0.0;
	int32 Gear = 1;  // -1 reverse, 0 neutral
	bool bManual = false;
	bool bShiftUp = false;  // time to
	int32 Refused = 0;      // shifts that were too much for the engine, so far...
	int32 RefusedGear = 0;  // ... and what the last one was to
	bool bGearWaits = false;  // the lever's in a gear that can't go in yet...
	int32 Waiting = 0;        // ... which is this one
	int32 ShiftsIgnored = 0;  // presses of the shift keys with the automatic, so far
	double Redline = 5000.0;  // rpm, this car's
	int32 Laps = 0;
	double LastLap = 0.0;
	double CurrentLap = 0.0;
	double Progress = 0.0;  // m since the line, all laps together
	double HeldFor = 0.0;   // s until the start
	bool bWaiting = false;  // for others to get here, before that
	int32 Resets = 0;       // times it had to be put back on the track
	double Engine = 1.0;  // health, 0 = dead
	double Lateral = 0.0;   // m off the centreline
	bool bAstray = false;   // on the wrong one of the eight's two roads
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
	static constexpr double StepsPerSecond = dh::port::kTicksPerSecond;
	static constexpr int64 Never = MAX_int64;

	FCriticalSection Lock;  // of Cars, Round, Race, Derby, Arcade and Rounds, which the game reads as well
	std::vector<dh::port::SeenCar> Cars;
	dh::port::HillRound Round;  // with a trailer
	dh::port::RaceRound Race;   // without
	dh::port::DerbyRound Derby;  // in the arena
	dh::port::Arcade Arcade;     // crates and what's in them, if it's that kind of race
	int32 Rounds = 0;

	// Set before play begins.
	TArray<ADHCar*> Actors;
	ADHCar* Truck = nullptr;
	ADHTrailer* Trailer = nullptr;  // null in a plain race
	int32 Laps = 0;                 // of a plain race; 0 goes on for ever
	bool bDerby = false;            // no race at all: the last one running wins
	double Frailty = 1.0;           // how much more than usual a knock costs
	bool bKeeps = false;            // in a career: nobody mends anything on the way
	int32 Humans = 1;               // the first so many cars; they line up at the back
	int32 Me = 0;                   // the player at this PC
	bool bShared = false;           // others see this round from their own PCs...
	bool bGuest = false;            // ... or this is one of those, and the host has the say
	dh::port::GuestView View;       // then; on the physics thread

	std::atomic<uint32> Seed{1};  // of the next round's truck driver
	std::atomic<bool> bNewRound{true};
	std::atomic<bool> bWaiting{false};  // somebody's still loading: nobody's let go
	std::atomic<int64> Tick{0};         // physics steps; a guest's is the host's
	std::atomic<int64> Go{0};           // the one they're let go at

	/** Physics thread, by whatever moves before it does anything else in a step. */
	void Begin(double SimTime);
	bool Held() const { return Tick < Go; }
	/** Truck and trailer come after the cars. */
	int32 TruckBody() const { return Actors.Num(); }
	/** Physics thread: for the others to see. */
	void Report(int32 Body, const dh::port::BodyState& State, const dh::vehicle::DriverInput& Input, bool bHorn, uint8 Resets);
	/** Physics thread: true if it goes where the host has it. */
	bool Follows(int32 Body, dh::port::BodyNow& At) const;

	/** Everything at the start of one step. */
	struct FShot
	{
		int64 Tick = 0;
		int64 Go = 0;
		std::vector<dh::port::BodyNow> Bodies;
		std::vector<uint8> Resets;
	};
	/** Game thread: the latest, if there's one that hasn't been taken. */
	bool TakeShot(FShot& Out);
	/** Game thread, a guest's: what came in when. */
	void Hear(dh::port::Snapshot&& Shot, double When, double RoundTrip);
	struct FAim
	{
		dh::port::GuestView::Errors Own, Others;
		int32 Jumps = 0;
		double Lifted = 0.0;
		dh::port::Vec3 Strayed;
		bool bRiding = false;
	};
	/** How well a guest's picture fits the host's. */
	FAim Aim() const;

	/** Where car Index lines up. The player is at the back, with everybody to pass. */
	dh::port::Pose Start(const dh::port::OvalTrack& Oval, int32 Index) const;
	/** Physics thread: every car on its place, held there for the countdown. */
	std::vector<dh::port::SeenCar> LineUp(const dh::port::OvalTrack& Oval);
	/** The same, for a race or a derby. */
	void StartRace(const dh::port::OvalTrack& Oval);

private:
	/** Physics thread: the crates and all that, once a step. */
	void StepArcade();
	double LastTime = -1.0;  // of the simulation
	FShot Taking;
	mutable FCriticalSection Post;  // of what follows
	FShot Shot;
	bool bShot = false;
	struct FHeard
	{
		dh::port::Snapshot Shot;
		double When;
		double RoundTrip;
	};
	TArray<FHeard> Heard;
	FAim Aimed;
};

/** Who's at the wheel. */
enum class EDHDriver : uint8
{
	Player,
	TestDriver,  // alone round the groove, for measuring
	Racer,
	Truck,  // tows the trailer
	Remote,  // somebody at another PC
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
	/** Before Setup: it's for an arcade race. */
	bool bArcade = false;
	/** Before BeginPlay: joins a race as car Index, held on the grid to begin with. */
	void Join(const TSharedRef<FDHField>& Race, int32 Index);
	/** Before BeginPlay: what it crashes with. */
	void Meet(const TSharedRef<FDHCrashes>& Everybody);
	/** How a Racer drives: share of the sensible corner speed, and its favourite line. */
	void SetTemper(double Pace, double Lane);
	/** 0..1: how a Racer treats the others, on the track and round the trailer. */
	void SetRough(double Rough);
	/** The same with a trailer about: 0..1 how early and hard it goes after riders, the side it prefers, its line. */
	void SetHunter(double Aggression, double Side, double Lane);
	/** What to call it. */
	FString Title;
	/** Whoever is at the wheel; nobody only while it's being built. */
	const UDHDriver* AtTheWheel() const { return Occupant; }
	void Paint(const FLinearColor& Color);
	/** Before BeginPlay: a paint job over that, and its number. */
	void Decorate(int32 Job_, int32 Number_) { Job = Job_; Number = Number_; }
	int32 PaintJob() const { return Job; }
	/** Before Setup: what's bolted on. */
	dh::port::GearSet Bolted = dh::port::kNoGear;
	/** How much higher off the ground it stands than ours do, in m. After Setup. */
	double Taller() const { return dh::port::ride_height(Spec) - dh::port::kRideHeight; }
	/** Before BeginPlay: what it has been through already. */
	void Used(const dh::port::Wear& Was);
	/** Where it and its wheels are, for the dirt they throw up. */
	dh::port::SprayCar Trace() const;
	void AddGrime(const dh::port::Grime& More, bool bSnow);
	FDHCarStatus Status() const;
	/** What there is to hear of it since the last time it was asked. */
	dh::port::CarNoise TakeNoise();
	int32 Style() const { return Style_; }
	/** Seen from the driver's seat. */
	bool Inside() const { return bIsInside; }

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void AsyncPhysicsTickActor(float DeltaTime, float SimTime) override;

	const UDHBodywork& Bodywork() const { return *Body; }
	/** The most a crash slowed it (g), and shook it (0..1). For tests. */
	double WorstCrash() const { return HardestPull; }
	double WorstShake() const { return MostShaken; }
	// Playing over the network.
	/** What a player elsewhere does with it. */
	void Steer(const dh::vehicle::DriverInput& Input, bool bHorn = false, dh::port::Help With = dh::port::Help::Pedals);
	/** How much of the driving is done for whoever drives. */
	dh::port::Help HelpWanted() const;
	/** Whoever drives it leans on the horn. */
	bool Honks() const { return bHorn; }
	void Honk(bool bNow) { bHorn = bNow; }
	/** What's done with it here, before any driving aids. */
	dh::vehicle::DriverInput Steering() const;
	/** A guest's: how often it wanted to be put back on the track. */
	uint8 ResetsWanted() const { return Wanted; }
	/** Throws, spills or burns what it has; over the shoulder if bBack. */
	void UseItem(bool bBack);
	/** A guest's: how often it wanted to, and whether the last time was over the shoulder. */
	uint8 ItemsWanted() const { return Uses; }
	bool WantedBack() const { return bUsedBack; }
	/** The tow truck's been: whole again, and on the track. */
	void Tow();
	/** Something hits it, at a place in the world. */
	void Struck(const dh::port::Vec3& At, double Impulse);
	/** Knocks since last asked, for the guests. */
	void TakeNews(std::vector<dh::port::KnockNews>& Into, int32 Index);
	UDHBodywork& Outside() { return *Body; }
	/** Once a frame, after Trace: knocks, dents and what flies off them. */
	void Wear(float DeltaSeconds, const dh::port::SprayCar& Now, dh::port::Spray& Spray);
	virtual void DispatchPhysicsCollisionHit(const FRigidBodyCollisionInfo& MyInfo, const FRigidBodyCollisionInfo& OtherInfo, const FCollisionImpactData& Impact) override;

	/**
	 * Back on the track; a car that's done for is fixed on the way, but not in a
	 * derby or a career's race. On the hill it's back just ahead of the truck,
	 * with all the way round to go; in a career it's only patched up there.
	 */
	void PutBack();
	void Repair();
	/** Its engine dies, and it's out of the derby. */
	void Stop();
	/** A hit out of nowhere, head on or from behind (N s). For tests. */
	void Knock(bool bNose, double Impulse);
	/** Straight on at full throttle, whatever's there. For tests. */
	bool bRunAmok = false;
	/** Stands it on the trailer, so far ahead of the middle of the deck. For tests. */
	void Board(double Ahead, double Rolling = 0.0) { BoardAt = Ahead; BoardSpeed = Rolling; bBoard = true; }
	/** Stands it there from the start line, m, turned by that many degrees and rolling. Only its driver stays out of it. For tests. */
	void Stand(double Along, double Lateral, double Yaw, double Speed);
	/** Only Steer drives it, not the keys. For tests. */
	bool bScripted = false;
	/** Whoever drives it, does so with the manual. For tests. */
	bool bStickShift = false;
	// Before BeginPlay: with its headlights on; and the player's own, which light the road properly.
	bool bHeadlights = false;
	bool bOwnView = false;
	/** Whether nobody but the game drives it. */
	bool IsBot() const { return Who == EDHDriver::Racer; }
	bool Brakes() const { return BrakesFor > 0.0f; }
	/** How brightly it shines behind, 0 for not at all. */
	float Behind() const { return FMath::Max(Glows.B, Glows.A); }
	/** What it runs on (dh::port::Tyres). After Setup, before it's spawned. */
	void Fit(int32 Tyres);
	int32 Tyres() const { return int32(Chassis.tyres); }
	/** Who sits in it (dh::port::person). Once. */
	void Seat(int32 Person);
	/** Pulls the handbrake now and then, to see it slide. For tests. */
	bool bShowOff = false;

	// Physics thread.
	bool CanRead() const { return Handle.IsValid(); }
	/** What has been done to it meanwhile, to its metal. */
	void BeforeCrashes(dh::port::CrashBody& Crash);
	/** What there is to hear, see and suffer of it. */
	void AfterCrashes(dh::port::CrashBody& Crash);
	/** Physics thread: somebody's wheel is on it. */
	void TakePush(const dh::port::BodyState& State, const dh::port::Vec3& Force, const dh::port::Vec3& Point);
	dh::port::BodyState Read();
	double GroundSpeed() const { return Chassis.ground_speed(); }
	bool WantsRigReset() const { return Tower.needs_reset(); }
	/** Stands it there. */
	void Place(const dh::port::Pose& To, bool bNewRound = false);
	/** A guest's own car, put right. */
	void Correct(const dh::port::GuestView::Fix& Fix);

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
	/** Sees to the gears: the automatic's, or the player's. */
	void Shift(dh::vehicle::DriverInput& Raw, double DeltaTime);
	void PutBackOnTrack(const dh::port::TrackCoords& At);
	/** Game thread: tells the derby of hits between cars that still run. */
	void CountHits();
	void ReadControls();
	void PlaceWheels();
	/** The driver goes along with what the car does. */
	void Sway(float DeltaSeconds);
	void MoveCamera(float DeltaSeconds);
	/** To the driver's seat and back. */
	void ClimbIn(bool bIn);
	/** What the gamepad shakes with. */
	void Buzz(float DeltaSeconds);
	void AddHeadlights();
	/** What's left of them. */
	void Shine(const dh::port::Headlamps& Ahead, const dh::port::Headlamps& Behind, bool bBrakes);

	UPROPERTY()
	TObjectPtr<UBoxComponent> Lower;
	UPROPERTY()
	TObjectPtr<UBoxComponent> Cabin;
	// What there's of it that doesn't fold; not the truck's.
	UPROPERTY()
	TObjectPtr<UBoxComponent> Core;
	UPROPERTY()
	TObjectPtr<UBoxComponent> CoreCabin;
	UPROPERTY()
	TObjectPtr<UDHBodywork> Body;
	UPROPERTY()
	TObjectPtr<UDHDriver> Occupant;
	dh::port::Vec3 WasGoing;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY()
	TArray<TObjectPtr<USpotLightComponent>> Beams;  // left and right, or none
	UPROPERTY()
	TObjectPtr<USpotLightComponent> RedLight;  // on the road behind it, when it's dark
	FLinearColor Glows = FLinearColor(-1.0f, -1.0f, -1.0f, -1.0f);  // as Bodywork's Shine
	float BrakesFor = 0.0f;  // s the brake lights stay on: a foot that trembles isn't seen
	int32 Style_ = 0;
	FLinearColor Color_ = FLinearColor::White;
	bool bPainted = false;
	dh::port::Wear Began;  // as it came to the track
	bool bUsed = false;
	bool bWheelsFaceOut = false;
	std::vector<dh::port::Impact> Knocks;  // since the last TakeNoise
	std::vector<dh::port::KnockNews> News;  // since the last TakeNews
	std::atomic<uint8> Wanted{0};
	uint8 Uses = 0;
	bool bUsedBack = false;
	uint64 Strikes = 0;
	int32 PiecesOff = 0;
	std::vector<dh::port::Vec3> GlassBroken;
	bool bDragging = false;
	dh::port::Grime Grime;
	dh::port::Grime GrimeShown;

	FBodyInstanceAsyncPhysicsTickHandle Handle;
	FVector Heading = FVector::ForwardVector;
	FVector Chase = FVector::ZeroVector;  // where the camera behind it is, if nobody looks around
	double Looking = 0.0;                 // degrees, clockwise
	bool bIsInside = false;
	double Jolt = 0.0;  // N s, the hardest knock since the last frame
	dh::port::PadRumble Shaking;
	uint64 HeavyMotor = 0, LightMotor = 0;
	bool bDown[int32(EDHAction::Count)] = {};
	EDHDriver Who = EDHDriver::Player;
	TSharedPtr<FDHField> Field;
	TSharedPtr<FDHCrashes> Crashes;
	int32 CrashIndex = 0;
	int32 FieldIndex = 0;  // none for the truck
	int32 BodyIndex = 0;

	// Physics thread only once play has begun.
	dh::port::OvalTrack Oval;
	dh::port::TrackGround Ground;
	TSharedPtr<FDHRuts> Earth;
	std::array<dh::port::RutFeel, dh::vehicle::kWheelCount> Feels;
	dh::port::CarSetup Spec;
	dh::port::Chassis Chassis;
	dh::port::DrivingAids Aids;
	dh::port::KeyboardThrottle Foot;
	dh::port::GearLever Lever;
	dh::port::RevShifter Shifter;
	bool bWasManual = false;
	dh::port::LineDriver Driver;
	dh::port::RaceDriver Racer;
	dh::port::HillDriver Hunter;
	dh::port::DerbyDriver Rammer;
	dh::port::TruckDriver Tower;
	bool bWasAboard = false;
	std::vector<dh::port::SeenCar> Others;
	dh::port::LapClock Clock;
	uint8 Placed = 0;  // counts up
	uint8 Mended = 0;  // repairs its metal knows of
	dh::vehicle::DriverInput Applied;

	// Handed between the threads.
	std::atomic<bool> bWantsReset{false};
	std::atomic<bool> bTowed{false};  // to just ahead of the truck
	std::atomic<bool> bBrakes{false};
	std::atomic<bool> bManual{false};
	std::atomic<dh::port::Help> Helped{dh::port::Help::Pedals};  // for people: see HelpWanted
	std::atomic<bool> bHorn{false};
	std::atomic<int32> Shifts{0};  // up, less down
	std::atomic<double> HardestPull{0.0};
	std::atomic<double> MostShaken{0.0};
	std::atomic<bool> bStand{false};
	std::atomic<double> StandAlong{0.0}, StandLateral{0.0}, StandYaw{0.0}, StandSpeed{0.0};
	std::atomic<bool> bBoard{false};
	std::atomic<double> BoardAt{0.0};
	std::atomic<double> BoardSpeed{0.0};  // m/s over the deck
	mutable FCriticalSection Lock;
	dh::vehicle::DriverInput Controls;
	dh::vehicle::DriverInput Asked;
	double Driven = 0.0;  // s
	FDHCarStatus Shared;
	dh::port::SprayCar SharedTrace;
	dh::vehicle::HandlingModifiers Handling;
	bool bAlive = true;
	int32 Job = INDEX_NONE;
	int32 Number = 0;
	uint8 Repairs = 0;
	dh::port::Health Health{};
	std::vector<dh::port::Press> Presses;  // since the last Wear
	FTransform WheelPoses[dh::vehicle::kWheelCount];
};
