// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"

#include "DHGameMode.generated.h"

class ADHCar;
struct FPostProcessSettings;

/**
 * Sets up the oval, the light and one car in an empty level.
 *
 * Command line: -paving=0..2 (clay, asphalt, snow), -car=0..5, -day (the
 * fair is at night otherwise), -drive (it drives itself), -test=N (drives itself for N laps, writes down how it went
 * and the frame rate, takes pictures and quits).
 */
UCLASS()
class ADHGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ADHGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void LightNight(bool bSnow);
	void LightDay(bool bSnow);
	FPostProcessSettings& AddLook();
	void RunTest(float DeltaSeconds);
	void TakePicture(const TCHAR* Name) const;

	UPROPERTY()
	TObjectPtr<ADHCar> Car;

	int32 TestLaps = 0;
	int32 Pictures = 0;
	int32 Views = 0;
	bool bBackToCar = false;
	int32 LapsSeen = 0;
	double Elapsed = 0.0;
	double MostSideways = 0.0;
	double FurthestOut = 0.0;
	double MostLean = 0.0;
	TArray<float> FrameTimes;
};
