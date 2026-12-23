// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"

#include "DHGameMode.generated.h"

class ADHCar;
class ADHTrack;
enum class EDHDriver : uint8;
struct FPostProcessSettings;

/**
 * Sets up the oval, the light and the cars in an empty level.
 *
 * Command line: -paving=0..2 (clay, asphalt, snow), -car=0..5, -bots=0..15
 * (7 without it), -day (the fair is at night otherwise), -drive (your car
 * drives itself), -test=N (drives itself for N laps, writes down how it went
 * and the frame rate, takes pictures and quits; alone unless -bots says so).
 */
UCLASS()
class ADHGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ADHGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 1 for the car in front, and how many there are. */
	int32 PlaceOf(const ADHCar* Of) const;
	int32 CarCount() const { return Cars.Num(); }

private:
	void SpawnCars(const ADHTrack* Track, int32 Style, int32 Bots, EDHDriver Driving);
	void LightNight(bool bSnow);
	void LightDay(bool bSnow);
	FPostProcessSettings& AddLook();
	void RunTest(float DeltaSeconds);
	void TakePicture(const TCHAR* Name) const;

	UPROPERTY()
	TObjectPtr<ADHCar> Car;
	/** All of them, the player's first. */
	UPROPERTY()
	TArray<TObjectPtr<ADHCar>> Cars;

	int32 TestLaps = 0;
	int32 Pictures = 0;
	mutable uint64 PictureFrame = 0;
	int32 Crashes = 0;  // pictures of them
	float Crashed = 0.0f;  // s since
	int32 Slides = 0;  // steps through the pictures of one
	FVector SlidAt = FVector::ZeroVector;
	float Sliding = 0.0f;  // s
	int32 Views = 0;
	bool bBackToCar = false;
	int32 LapsSeen = 0;
	double Elapsed = 0.0;
	double MostSideways = 0.0;
	double FurthestOut = 0.0;
	double MostLean = 0.0;
	TArray<float> FrameTimes;
};
