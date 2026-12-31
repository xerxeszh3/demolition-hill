// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "InputCoreTypes.h"
#include "Scalability.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "dh/port/career.hpp"
#include "dh/port/own_track.hpp"
#include "dh/port/session.hpp"

#include "DHSettings.generated.h"

/** What's played. */
enum class EDHGame : int32
{
	Hill,
	Race,
	Eight,  // a race too, on the figure eight
	Derby,  // the last one running, in the arena
	Road,   // a race on the road course
	Arcade,  // a race with crates to smash, on a track of your choice
	Count
};

/** A round, as the menu puts it together. */
USTRUCT()
struct FDHChoices
{
	GENERATED_BODY()

	static constexpr int32 MostBots = 15;
	static constexpr int32 MostLaps = 50;

	UPROPERTY()
	int32 Car = 0;  // dh::port::BodyStyle
	UPROPERTY()
	FString ModCar;  // ... or a mod's car instead, by its id: see DHMods
	UPROPERTY()
	int32 Paint = 0;  // of Paints()
	UPROPERTY()
	FString PaintJob;  // over that, by its id, or none
	UPROPERTY()
	int32 Number = 7;  // that some paint jobs show
	UPROPERTY()
	TArray<FString> Gear;  // bolted on, by id, one for each dh::port::Mount; none may be empty
	UPROPERTY()
	int32 Person = 1;  // dh::port::person
	UPROPERTY()
	int32 Tyres = 0;  // dh::port::Tyres
	UPROPERTY()
	int32 Paving = 0;  // clay, asphalt, snow
	UPROPERTY()
	int32 Bots = 7;
	UPROPERTY()
	int32 Rough = 1;  // how they drive: polite, rough, mean
	UPROPERTY()
	int32 Time = 0;  // dh::port::Daytime
	UPROPERTY()
	int32 Weather = 0;  // dh::port::Weather
	UPROPERTY()
	int32 Game = 0;  // EDHGame
	UPROPERTY()
	int32 Laps = 5;  // of a race
	UPROPERTY()
	int32 Circuit = 0;  // of an arcade race: the long loop, the oval, the figure eight or the road course
	UPROPERTY()
	int32 ArcadeLaps = 3;
	UPROPERTY()
	FString Drawn;  // the track of a race or an arcade race, if it isn't one of the above: see DHTracks
	UPROPERTY()
	FString Name = TEXT("Driver");  // what others see
	UPROPERTY()
	FString Address;  // of the game last joined

	/** "+9%": their grip against the all-terrains', where that's what's under them. */
	static FString TyreGain(int32 Set, int32 Paving, int32 Weather);

	/** The car as today's number (dh/port/mods.hpp), and the paint job, or -1. */
	int32 Style() const;
	int32 Job() const;
	dh::port::GearSet Bolted() const;
	static constexpr int32 MostNumber = dh::port::kMostRacingNumber;
	/** All of that as others get it. */
	dh::port::Look Seen() const;

	bool Hill() const { return Game == int32(EDHGame::Hill); }
	static constexpr int32 Circuits = 4;
	bool Arcade() const { return Game == int32(EDHGame::Arcade); }
	/** On a track that somebody has drawn. */
	bool OnDrawn() const { return (Arcade() || Game == int32(EDHGame::Race)) && !Drawn.IsEmpty(); }
	bool County() const { return Arcade() && !OnDrawn() && Circuit == 0; }
	bool Eight() const { return Game == int32(EDHGame::Eight) || (Arcade() && !OnDrawn() && Circuit == 2); }
	bool Derby() const { return Game == int32(EDHGame::Derby); }
	bool Road() const { return Game == int32(EDHGame::Road) || (Arcade() && !OnDrawn() && Circuit == 3); }
	/** Whoever has gone round often enough wins it. */
	bool Racing() const { return Game == int32(EDHGame::Race) || Eight() || Road() || Arcade(); }
	int32 RaceLaps() const { return Arcade() ? ArcadeLaps : Laps; }
	/** As many laps as make an arcade race of the usual length on its circuit. */
	void TakeUsualLaps();
	void Clamp();

	struct FPaint
	{
		const TCHAR* Name;
		FLinearColor Color;
	};
	static TConstArrayView<FPaint> Paints();
	static const TCHAR* TimeName(int32 Time);
	/** On snow it snows. */
	static const TCHAR* WeatherName(int32 Weather, int32 Paving);
};

/** The keys for one EDHAction. */
USTRUCT()
struct FDHBinding
{
	GENERATED_BODY()

	UPROPERTY()
	FString Action;
	UPROPERTY()
	FKey Key;
	UPROPERTY()
	FKey Other;  // or none
	UPROPERTY()
	FKey Pad;
};

/** What makes a whole picture of the pixels that are drawn. */
enum class EDHUpscaler : int32
{
	Tsr,  // Unreal's best
	Fsr,  // AMD's, where the card can
	Taa,  // plain and quick
	Count
};

/** Everything the player sets, kept in GameUserSettings.ini with Unreal's own. */
UCLASS(config = GameUserSettings, configdonotcheckdefaults)
class UDHUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	static UDHUserSettings* Get();
	/** Self-tests start from the defaults, and leave the player's settings alone. */
	static bool Testing();
	/** On a Steam Deck, as Steam tells its games. -steamdeck pretends. */
	static bool OnDeck();

	/** Once, when the game starts: Unreal loads them more than once before that. */
	void Begin();

	virtual void SetToDefaults() override;
	virtual void LoadSettings(bool bForceReload = false) override;
	virtual void SaveSettings() override;
	virtual void ApplyNonResolutionSettings() override;

	/** Share of the screen's pixels that are drawn, in percent each way; 0 leaves it to Unreal. */
	int32 Resolution() const { return FMath::RoundToInt(ScalabilityQuality.ResolutionQuality); }
	/** The finest there is: Unreal's cinematic one, which would only choke a Deck. */
	static int32 TopQuality() { return OnDeck() ? 3 : 4; }
	/** 0..TopQuality(), or -1 for a mixture. */
	int32 Quality() const;
	void SetQuality(int32 Level);
	void SetResolution(int32 Percent);
	/** Each quality by itself. */
	Scalability::FQualityLevels& Levels() { return ScalabilityQuality; }
	/** The one that's at work, which isn't FSR where there's none. */
	EDHUpscaler UpscalerNow() const;
	/** Whether the card can trace rays. */
	static bool HasRays();
	/** Whose way of cutting the delay this card knows: "Anti-Lag 2", "Reflex" or nothing. */
	static FString DelayCutter();
	/** Reflex can keep the card's clocks up as well. */
	static bool HasBoost();

	// 0..1
	UPROPERTY(config)
	float Volume;
	UPROPERTY(config)
	float OwnEngine;
	UPROPERTY(config)
	float OtherEngines;
	UPROPERTY(config)
	float Effects;
	UPROPERTY(config)
	float Crowd;
	/** How strongly the gamepad shakes. */
	UPROPERTY(config)
	float Rumble;

	UPROPERTY(config)
	int32 Upscaler;  // EDHUpscaler
	UPROPERTY(config)
	float Sharpness;  // 0..1, on top of it
	UPROPERTY(config)
	int32 LessDelay;  // 0 no, 1 yes, 2 with boost
	UPROPERTY(config)
	bool bRays;  // light and reflections, by the card's own ray tracing
	UPROPERTY(config)
	bool bMotionBlur;
	/** How many frames a second, in the corner. */
	UPROPERTY(config)
	bool bCount;

	/** The player shifts, instead of the automatic. */
	UPROPERTY(config)
	bool bManual;
	/** dh::port::Help: how much of the driving is done for the player. */
	UPROPERTY(config)
	int32 DrivingHelp = 1;  // the pedals; in files from before there was a choice too
	/** Seen from the driver's seat, not from behind. */
	UPROPERTY(config)
	bool bInside;
	/** The picture has been set up for a Steam Deck; from then on it's the player's. */
	UPROPERTY(config)
	bool bDeckReady = false;
	UPROPERTY(config)
	TArray<FDHBinding> Bindings;  // one for every EDHAction, in order

	/** "release" or "beta", or nothing until the player has chosen: see DHUpdates. */
	UPROPERTY(config)
	FString UpdateChannel;

	/** Mods that are switched off, by DHMods::FMod::Key. */
	UPROPERTY(config)
	TArray<FString> ModsOff;

	UPROPERTY(config)
	FDHChoices Choices;

	/** Ours only, not what Unreal keeps of its own. */
	void ToDefaults();
};

class FDHNet;
class FDHUpdates;
struct FDHDrawing;

/** What lasts from one level to the next: whether we're in the menu, and what's to be played. */
UCLASS()
class UDHSession : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The player's, until the command line says otherwise. */
	FDHChoices Choices;
	bool bInMenu = true;
	int32 MenuRow = 0;  // to come back to
	TSharedPtr<FDHNet> Net;  // who else is playing; always there
	TSharedPtr<FDHUpdates> Updates;  // always there too
	/** Keeps what was chosen for next time. */
	void Remember() const;

	/** The player's career, read from its file the first time. Self-tests keep one of their own, with their pictures. */
	dh::port::Career& Career();
	static FString CareerFile();
	/** It's read from its file again. For tests. */
	void ForgetCareer() { Mine.Reset(); }
	/** To its file. False if that can't be done. */
	bool KeepCareer() const;
	/** The career's event that's on, if any. */
	TOptional<dh::port::CareerEvent> Event;
	bool bInGarage = false;  // the menu opens there
	/** On the drawing board, from when it's opened till it's left, test drives and all. */
	TSharedPtr<FDHDrawing> Drawing;
	bool bTrying = false;   // it's being driven
	bool bAtBoard = false;  // the menu opens there
	/** The drawn track to play on, or none. */
	dh::port::OwnTrack On() const;
	/** The round to play: the event's, or as chosen. */
	FDHChoices Playing() const;

	// How far -menutest is.
	int32 TestStep = 0;
	FString TestReport;
	bool bCleaned = false;  // the folder its files go to

private:
	TSharedPtr<dh::port::Career> Mine;
};
