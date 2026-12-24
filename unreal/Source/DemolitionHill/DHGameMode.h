// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"

#include <vector>

#include "dh/port/race.hpp"

#include "DHGameMode.generated.h"

class ADHCar;
class ADHShowroom;
class ADHSound;
class ADHTrack;
class ADHTrailer;
class SDHMenu;
class UDHSession;
struct FDHField;
struct FDHMenuPage;
enum class EDHDriver : uint8;
struct FPostProcessSettings;

/**
 * Sets up the oval, the light and the cars in an empty level. The game is
 * king of the hill: catch the trailer, get on it and stay there for a lap.
 * It opens with the menu, with bots at it behind (DHMenuPages.cpp).
 *
 * Command line, over what the player chose last time: -play (skips the menu),
 * -paint=0..10, -paving=0..2 (clay, asphalt, snow), -car=0..5, -bots=0..15
 * (7 without it), -race (no trailer, just a race), -laps=1..50 (of the race), -day (the fair is at night otherwise), -drive (your car
 * drives itself), -test=N (drives itself for N laps, writes down how it went
 * and the frame rate, takes pictures and quits; alone unless -bots says so.
 * With the trailer it's N rounds among bots), -seed=N (other bots, for tests),
 * -name=X (its files go to Saved/Test/X), -record=N (with it: the first N
 * seconds of sound), -menutest (goes through the menus by itself).
 */
UCLASS()
class ADHGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ADHGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** The main menu or the pause, so nothing else belongs on the screen. */
	bool MenuIsUp() const { return Menu.IsValid(); }

	/** How the race stands, from first to last. */
	std::vector<dh::port::Standing> Standings() const;
	/** Of the race; 0 when there's none, or no end to it. */
	int32 Laps() const;
	/** 0..1 of the last lap, for whoever is in front. */
	double LastLap() const;

	/** King of the hill, not just a race. */
	bool OnTheHill() const { return Trailer != nullptr; }
	const TArray<TObjectPtr<ADHCar>>& Everyone() const { return Cars; }
	bool RoundOver() const;
	/** Somebody has won, though others may still be on their way. */
	bool Decided() const;
	/** Null when nobody won. */
	const ADHCar* Winner() const;
	const ADHCar* Second() const;
	/** Seconds left to press Enter again and start over in the middle of a round. */
	float RestartArmed() const { return RestartFor; }

private:
	void SpawnCars(const ADHTrack* Track, int32 Style, int32 Bots, EDHDriver Driving, bool bHill, int32 RaceLaps);
	void SpawnRig(const ADHTrack* Track);
	void NewRound();

	// DHMenuPages.cpp
	FDHMenuPage MainPage();
	FDHMenuPage SettingsPage(TFunction<void()> Back);
	FDHMenuPage CreditsPage();
	FDHMenuPage PausePage();
	void OpenMenu(const FDHMenuPage& Page, int32 Row = 0);
	void CloseMenu();
	void Pause();
	void Resume();
	void LoadAgain(const TCHAR* Message);
	void RunMenu();
	/** Keeps the bots busy behind the main menu. */
	void RunShow(float DeltaSeconds);
	// DHMenuTest.cpp
	void RunMenuTest();
	FString TestValue(const FString& Of) const;

	void LightNight(bool bSnow);
	void LightDay(bool bSnow);
	FPostProcessSettings& AddLook();
	void RunTest(float DeltaSeconds);
	/** True once the race and the pictures of it are done, and the next one has begun. */
	bool RaceTested();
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

	UPROPERTY()
	TObjectPtr<UDHSession> Session;
	UPROPERTY()
	TObjectPtr<ADHShowroom> Showroom;
	UPROPERTY()
	TObjectPtr<ADHSound> Sound;
	TSharedPtr<SDHMenu> Menu;
	double ReloadAt = 0.0;  // when a chosen track is put in place
	int32 FramesToLoad = 0;
	float ShowOver = 0.0f;  // s since the bots' round ended
	float ShowFor = 0.0f;   // s since it began
	bool bMenuTest = false;

	int32 TestLaps = 0;
	bool bAimed = false;
	double AimedAt = 0.0;
	double FirstAboard = 0.0;
	double Won = 0.0;
	double Restarted = 0.0;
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
