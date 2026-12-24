// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"

#include "DHGameMode.generated.h"

class ADHCar;
class ADHTrack;
class ADHTrailer;
struct FDHField;
enum class EDHDriver : uint8;
struct FPostProcessSettings;

/**
 * Sets up the oval, the light and the cars in an empty level. The game is
 * king of the hill: catch the trailer, get on it and stay there for a lap.
 *
 * Command line: -paving=0..2 (clay, asphalt, snow), -car=0..5, -bots=0..15
 * (7 without it), -race (no trailer, just a race), -day (the fair is at night otherwise), -drive (your car
 * drives itself), -test=N (drives itself for N laps, writes down how it went
 * and the frame rate, takes pictures and quits; alone unless -bots says so.
 * With the trailer it's N rounds among bots), -seed=N (other bots, for tests),
 * -name=X (its files go to Saved/Test/X).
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

	/** King of the hill, not just a race. */
	bool OnTheHill() const { return Trailer != nullptr; }
	const TArray<TObjectPtr<ADHCar>>& Everyone() const { return Cars; }
	bool RoundOver() const;
	/** Null when nobody won. */
	const ADHCar* Winner() const;
	const ADHCar* Second() const;
	/** Seconds left to press Enter again and start over in the middle of a round. */
	float RestartArmed() const { return RestartFor; }

private:
	void SpawnCars(const ADHTrack* Track, int32 Style, int32 Bots, EDHDriver Driving, bool bHill);
	void SpawnRig(const ADHTrack* Track);
	void NewRound();
	void LightNight(bool bSnow);
	void LightDay(bool bSnow);
	FPostProcessSettings& AddLook();
	void RunTest(float DeltaSeconds);
	void RunHillTest();
	void Finish(FString Report);
	void Look(const FVector& From, const FVector& At);
	void TakePicture(const TCHAR* Name) const;

	UPROPERTY()
	TObjectPtr<ADHCar> Car;
	/** All of them, the player's first. */
	UPROPERTY()
	TArray<TObjectPtr<ADHCar>> Cars;

	UPROPERTY()
	TObjectPtr<ADHCar> Truck;
	UPROPERTY()
	TObjectPtr<ADHTrailer> Trailer;
	TSharedPtr<FDHField> Field;
	float RestartFor = 0.0f;

	int32 TestLaps = 0;
	bool bAimed = false;
	double AimedAt = 0.0;
	double FirstAboard = 0.0;
	double Won = 0.0;
	double RoundFrom = 0.0;
	int32 RoundsDone = 0;
	int32 KnockedOff = 0;
	FString Rounds;  // how each went
	FString TestFolder;
	TArray<double> Holds;
	TArray<TPair<float, double>> SlowFrames;  // ms, when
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
