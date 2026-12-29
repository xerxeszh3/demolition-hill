// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"

#include <vector>

#include "dh/port/conditions.hpp"
#include "dh/port/derby.hpp"
#include "dh/port/race.hpp"
#include "dh/port/session.hpp"
#include "dh/port/snapshot.hpp"

#include "DHCar.h"
#include "DHContacts.h"
#include "DHSettings.h"

#include "DHGameMode.generated.h"

class ADHArcade;
class ADHCar;
class ADHFair;
class ADHLand;
class ADHShowroom;
class ADHSound;
class ADHTrack;
struct FDHRuts;
class ADHTrailer;
class FDHNet;
class SDHTrackMap;
struct FDHDrawing;
class SDHMenu;
class UDHSession;
struct FDHCrashes;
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
 * (7 without it), -race (no trailer, just a race), -eight (on the figure
 * eight), -road (on the road course), -derby (the last one running wins),
 * -arcade (a race with crates to smash; -circuit=0..3 has it on the long loop, the oval,
 * the figure eight or the road course; -drawn=NAME has it, or a plain race, on a track that was drawn, and -items with -test goes through what's in them, with -closeup from close by), -frail=N (every knock costs so
 * much more, for quick tests), -laps=1..50 (of the race), -day (the fair is at night otherwise), -drive (your car
 * drives itself), -test=N (drives itself for N laps, writes down how it went
 * and the frame rate, takes pictures and quits; alone unless -bots says so.
 * With the trailer or in a derby it's N rounds among bots), -seed=N (other bots, for tests),
 * -name=X (its files go to Saved/Test/X), -record=N (with it: the first N
 * seconds of sound), -menutest (goes through the menus by itself),
 * -career=0..4 with -test (one event of a made-up career, in EDHGame's order;
 * -league=0..4, -leave closes the window in the middle of it).
 *
 * With others (DHOnline.cpp): -host (straight to the lobby), -join=ADDRESS,
 * -player=NAME; with -test the host starts once -seats=N have come (2 without
 * it) and a guest writes down how well it kept up. DHNet.h has the bad lines.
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
	/** 0..1 of the last lap, for whoever is in front, or of what else leads up to the end. */
	double LastLap() const;

	/** The last one running wins. */
	bool InDerby() const;
	/** How that stands. */
	dh::port::DerbyRound Derby() const;

	/** The crates and all that, or nothing. */
	const ADHArcade* Items() const { return Items_; }

	/** King of the hill, not just a race. */
	bool OnTheHill() const { return Trailer != nullptr; }
	const TArray<TObjectPtr<ADHCar>>& Everyone() const { return Cars; }
	bool RoundOver() const;
	/** Somebody has won, though others may still be on their way. */
	bool Decided() const;
	/** Null when nobody won. */
	const ADHCar* Winner() const;
	const ADHCar* Second() const;
	/** Others take part from their own PCs... */
	bool Online() const;
	/** ... and one of them has the say. */
	bool IsGuest() const;
	/** Whoever isn't here yet, before the start; empty after it. */
	FString Waiting() const;
	/** A guest's: how long it takes to the host and back, or that it's silent. */
	FString Line() const;
	/** Somebody's, not a bot's; only with others. */
	bool IsPlayer(int32 Index) const;
	/** The points so far, with others. */
	FString Score() const;

	/** A test drive on what's on the drawing board. */
	bool Trying() const;

	/** One of a career's events: no second try, and the damage stays. */
	bool InCareer() const;
	/** Whose league it is, and what there's to win. */
	FString Stakes() const;
	/** It's decided for the player, one way or the other. */
	bool Settled() const { return bSettled; }
	/** What came of it, then. */
	const FString& Takings() const { return Won_; }

	/** Seconds left to press Enter again and start over in the middle of a round. */
	float RestartArmed() const { return RestartFor; }

private:
	void SpawnCars(const ADHTrack* Track, int32 Style, int32 Bots, EDHDriver Driving, EDHGame Game, int32 RaceLaps);
	void SpawnRig(const ADHTrack* Track);
	void NewRound();
	/** The host's: who's still running, and who has hidden for too long. */
	void RunDerby(float DeltaSeconds);
	/** What the crates did to the cars, for all to see. */
	void RunArcade();
	void RunItemsTest();
	void BreakDown(float DeltaSeconds);
	/** Has the bots that broke down put back in. */
	void RunHill(float DeltaSeconds);

	// DHOnline.cpp
	FDHNet& Net() const;
	dh::port::Look MyLook() const;
	dh::port::Plan MyPlan() const;
	void StartTogether();
	void BackToLobby();
	void LeaveTogether();
	double CopiedAt = -10.0;  // s, the code
	void SetUpOnline();
	void RunOnline();
	void RunHost();
	void RunGuest();
	void RunOnlineTestMenu();
	void RunGuestTest();
	void FinishGuestTest();

	// DHCareer.cpp
	FDHMenuPage CareerPage();
	FDHMenuPage EventsPage(const FString& Said = FString());
	/** bSure: the next press sells it. */
	FDHMenuPage GaragePage(const FString& Said = FString(), bool bSure = false);
	FDHMenuPage TyresPage(const FString& Said = FString());
	FDHMenuPage LotPage(const FString& Said = FString());
	/** The car for the next event on the turntable, or the first for sale. */
	void ShowMine();
	void KeepCareer();
	/** Settles the event as soon as it's over for the player. */
	void RunCareer();
	/** Place from 1, or 0 for none. */
	void Settle(int32 Place, bool bGaveUp = false);
	/** Back to the garage, done or not. */
	void LeaveEvent();
	void StartTestCareer(int32 Contest);
	void RunCareerTest();
	bool bEvent = false;  // this level is one: the menu's, on the way there, isn't
	bool bSettled = false;
	FString Won_;
	bool bKept = true;  // the career, in its file

	// DHTrackEditor.cpp
	/** bSure: the next press deletes it. */
	FDHMenuPage TracksPage(const FString& Said = FString(), bool bSure = false);
	FDHMenuPage BoardPage();
	void TakeTrack(const FString& Key);
	void OpenBoard(const TSharedRef<FDHDrawing>& Drawing);
	void SaveTrack();
	void LeaveBoard();
	void TryTrack();
	void EndTry();
	void KeepBoard();
	void RunBoard();
	TSharedPtr<SDHTrackMap> Board;
	bool bOnDrawn = false;  // this level's track is one
	FString LookingAt;  // on the list
	dh::port::OwnTrack KeptDraft;
	double KeptAt = 0.0;
	double AskedAt = -100.0;  // whether to drop it
	int32 TracksRow = 0;  // of the main menu

	// DHMenuPages.cpp
	FDHMenuPage MainPage();
	FDHMenuPage SettingsPage(TFunction<void()> Back);
	FDHMenuPage GraphicsPage(TFunction<void()> Back);
	FDHMenuPage AdvancedPage(TFunction<void()> Back);
	/** Said: what became of the last key that was chosen. */
	FDHMenuPage ControlsPage(TFunction<void()> Back, const FString& Said = FString());
	FDHMenuPage CreditsPage();
	FDHMenuPage UpdatesPage();
	/** Shows what has become of an update. */
	void RunUpdates();
	int32 UpdatesSeen = 0;  // FDHUpdates::Changes
	int32 UpdatesRow = 0;   // of the main menu
	FDHMenuPage PausePage();
	FDHMenuPage TogetherPage();
	FDHMenuPage LobbyPage();
	/** The car and its paint, for any page that has them. */
	void AddCarRows(FDHMenuPage& Page);
	/** The body shop and the mods, on the page that Again makes. */
	void AddShopRows(FDHMenuPage& Page, TFunction<FDHMenuPage()> Again);
	/** Paint jobs and the like. */
	FDHMenuPage ShopPage(TFunction<void()> Back);
	FDHMenuPage ModsPage(TFunction<void()> Back, const FString& Said = FString());
	/** The car as it's chosen, on its stand. */
	void ShowChosen();
	/** What's to be played. */
	void AddPlanRows(FDHMenuPage& Page, TFunction<FDHMenuPage()> Again);
	/** Keeps the lobby up to date, and the list of games. */
	void RunLobby();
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

	void LightUp(dh::port::Daytime Time, dh::port::Weather Now, bool bSnow);
	/** 0..1 of the afternoon's. */
	float Daylight(dh::port::Daytime Time, dh::port::Weather Now) const;
	bool bHeadlights = false;
	void RunTest(float DeltaSeconds);
	/** True once the race and the pictures of it are done, and the next one has begun. */
	bool RaceTested();
	void RunHillTest();
	void RunDerbyTest();
	void RunLineUp();
	/** Looks at the crowd, bored and then not. */
	void RunCrowdTest();
	void RunClimbTest();
	void RunLandTest();
	void RunThingsTest();
	void RunDeckTest();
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
	TSharedPtr<FDHCrashes> Crashes;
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

	// With others.
	struct FRemote
	{
		uint16 Number = 0;
		double HeardAt = 0.0;
		uint8 Resets = 0;
		uint8 Uses = 0;
		double ResetAt = 0.0;
	};
	TArray<FRemote> Remotes;  // the host's, one for each car
	TArray<FString> Awaited;
	double WaitedFrom = 0.0;
	bool Placings = false;  // the points for this round are given
	int32 Shots = 0;
	std::vector<dh::port::Vec3> Centers;  // a guest's from here on
	dh::port::RoundTrip Trip;
	bool bSaidReady = false;
	bool bHeard = false;
	uint32 LastTick = 0;
	double ToldRutsAt = 0.0;
	TSharedPtr<FDHRuts> Earth;  // the ground everybody drives on
	double HeardAt = 0.0;
	double SteeredAt = 0.0;
	uint16 InputNumber = 0;
	bool bWasOver = false;
	int32 RidingFrames = 0;
	FDHContacts Contacts;
	FDHField::FAim LastAim;  // of a guest's test, some seconds ago
	double AimAt = 0.0;
	FString Timeline;
	int64 TestGo = 0;  // when the first round of a test began
	FString LobbyShown;  // what the page was made from
	int32 RowsShown = 0;

	int32 TestLaps = 0;
	bool bAimed = false;
	double AimedAt = 0.0;
	UPROPERTY()
	TObjectPtr<ADHFair> Fair;
	UPROPERTY()
	TObjectPtr<ADHLand> Land;
	UPROPERTY()
	TObjectPtr<ADHArcade> Items_;
	int32 ItemStep = 0;
	int32 ItemsTried = 0, ItemsGone = 0, HadUses = 0;
	double UseAt = 0.0;
	int32 LookedInto = -1;  // which car a line-up is at
	double FirstAboard = 0.0;
	bool bDeckTest = false;
	int32 DeckMove = -1;
	int32 DeckTold = -1;
	double DeckFrom = 0.0;
	FVector DeckAt = FVector::ZeroVector;
	double Won = 0.0;
	double Restarted = 0.0;
	double RoundFrom = 0.0;
	int32 RoundsDone = 0;
	int32 KnockedOff = 0;
	TArray<float> DeadFor;  // s, each car's engine
	int32 Towed = 0;
	bool bBrakesSeen = false;
	int32 WereRunning = 0;
	FString Rounds;  // how each went
	FString TestFolder;
	TArray<double> Holds;
	TArray<TPair<float, double>> SlowFrames;  // ms, when
	int32 Pictures = 0;
	double ClimbHigh = 0.0, ClimbTilt = 1.0;
	FString ClimbReport;
	mutable uint64 PictureFrame = 0;
	int32 ScriptStep = 0;  // pictures of them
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
	TArray<float> PartTimes[4];  // of each frame: game, drawing, driver and graphics card
};
