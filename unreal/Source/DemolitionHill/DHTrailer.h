// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HAL/CriticalSection.h"
#include "PhysicsEngine/BodyInstance.h"

#include "dh/port/hill.hpp"
#include "dh/port/rig.hpp"
#include "dh/port/ruts.hpp"
#include "dh/port/spray.hpp"

#include "DHTrailer.generated.h"

class ADHCar;
class ADHTrack;
struct FDHRuts;
class UBoxComponent;
class UMaterialInstanceDynamic;
class UPhysicsConstraintComponent;
class UStaticMeshComponent;
struct FDHCrashes;
struct FDHField;

/**
 * The hill: a flatbed on a ball hitch behind the truck. Wheels stand on it by
 * dh::port::land_on_trailer; its boxes only keep bodies from going through.
 * It also runs the round, being the one there is only one of.
 */
UCLASS()
class ADHTrailer : public AActor
{
	GENERATED_BODY()

public:
	ADHTrailer();

	/** Before BeginPlay. */
	void Setup(const ADHTrack* Track, const TSharedRef<FDHField>& Race, const TSharedRef<FDHCrashes>& Among);
	/** Once the truck stands in front of it. A guest's only keep out of each other's way: the host pulls. */
	void Couple(ADHCar* To);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void AsyncPhysicsTickActor(float DeltaTime, float SimTime) override;

	/** Where it and its wheels are, for the dirt they throw up. */
	dh::port::SprayCar Trace() const;
	void AddGrime(const dh::port::Grime& More, bool bSnow);
	/** m between the ball and the coupling, the most there has been. */
	double WorstGap() const { return Gap; }
	int32 Resets() const { return RigResets; }

	// Physics thread.
	bool CanRead() const { return Handle.IsValid(); }
	dh::port::TrailerState Now();
	void Push(const dh::port::Vec3& Force, const dh::port::Vec3& At);

private:
	void StartRound();
	void Straighten(const dh::port::RigState& Rig);

	UPROPERTY()
	TObjectPtr<UBoxComponent> Deck;
	UPROPERTY()
	TObjectPtr<UBoxComponent> Tongue;
	UPROPERTY()
	TObjectPtr<UBoxComponent> Headboard;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Boards;
	UPROPERTY()
	TObjectPtr<UBoxComponent> RampWedge;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Bed;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Ramp;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
	UPROPERTY()
	TObjectPtr<UPhysicsConstraintComponent> Hitch;
	UPROPERTY()
	TObjectPtr<ADHCar> Truck;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Lamps;
	float Glow = -1.0f;

	TSharedPtr<FDHField> Field;
	TSharedPtr<FDHCrashes> Crashes;
	int32 CrashIndex = 0;
	FBodyInstanceAsyncPhysicsTickHandle Handle;
	dh::port::Grime Grime;
	dh::port::Grime GrimeShown;

	// Physics thread only once play has begun.
	dh::port::OvalTrack Oval;
	dh::port::TrackGround Ground;
	TSharedPtr<FDHRuts> Earth;
	std::array<dh::port::RutFeel, dh::vehicle::kWheelCount> Feels;
	dh::port::Chassis Chassis;
	double Raise = 0.0;  // rad

	std::atomic<double> Gap{0.0};
	std::atomic<int32> RigResets{0};
	mutable FCriticalSection Lock;
	dh::port::SprayCar SharedTrace;
	double SharedRaise = 0.0;
	FTransform WheelPoses[dh::vehicle::kWheelCount];
};
