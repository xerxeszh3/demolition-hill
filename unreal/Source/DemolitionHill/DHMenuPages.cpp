// SPDX-License-Identifier: GPL-3.0-or-later
// What the menus say and do.
#include "DHGameMode.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealEngine.h"

#include "DHMenu.h"
#include "DHSettings.h"
#include "DHShowroom.h"
#include "DHSound.h"

namespace
{
	constexpr double ReloadAfter = 0.7;  // s, so going past a track doesn't load it
	const TCHAR* Controls = TEXT("WASD or arrow keys to drive, Space for the handbrake, R to get back on the track, Esc for a break. On a gamepad: triggers and left stick, A for the handbrake, Y to get back, Back for a break.");

	int32 Around(int32 Value, int32 By, int32 Count)
	{
		return ((Value + By) % Count + Count) % Count;
	}

	FDHMenuRow Choice(const TCHAR* Name, const TCHAR* Note, TFunction<FString()> Value, TFunction<void(int32)> Step)
	{
		FDHMenuRow Row;
		Row.Name = Name;
		Row.Note = Note;
		Row.Value = MoveTemp(Value);
		Row.Step = MoveTemp(Step);
		return Row;
	}
	FDHMenuRow Action(const TCHAR* Name, const FString& Note, TFunction<void()> Go)
	{
		FDHMenuRow Row;
		Row.Name = Name;
		Row.Note = Note;
		Row.Go = MoveTemp(Go);
		return Row;
	}

	// The licences ask for these; ASSETS.md has every link.
	const TCHAR* const Credits[] = {
		TEXT("#Cars"),
		TEXT("Low poly models by Daniel Zhabotinsky, licensed under CC BY 4.0 (creativecommons.org/licenses/by/4.0). Changed: resized, cut into panels, wheels and driver added, textures recompressed."),
		TEXT("Chapman '73 - sketchfab.com/3d-models/f30b644b59b54e809355009dce463d47"),
		TEXT("Doutrive '78 - sketchfab.com/3d-models/30700a84311c4bea9ef722f0773ce92a"),
		TEXT("Fairheaven SW '84 - sketchfab.com/3d-models/aa0becb6e854422596cac6b21bf79787"),
		TEXT("Tiara GT '83 Tuned - sketchfab.com/3d-models/59a0eaaa2af144b2956957e7032d0221"),
		TEXT("Shvan 92 Custom - sketchfab.com/3d-models/46ebb084bed64843b8311d87fb0459d4"),
		TEXT("Phoenix 455 '71 - sketchfab.com/3d-models/955edc733c6d44fabc0ad7c246a15896"),
		TEXT("Lightbody '90 MD Pickup (the truck) - sketchfab.com/3d-models/3b3ac59245c44872b06ad85673be9643"),
		TEXT("#Trailer"),
		TEXT("\"Trailer\" by jimbogies, licensed under CC BY 4.0 - sketchfab.com/3d-models/b2dd63b6c34d4a3a934abcafa6924b98. Changed: resized, ramp cut loose, our own wheels, textures recompressed."),
		TEXT("#Engines"),
		TEXT("Close up they run on a gas simulation adapted from Firing Order, copyright 2026 Meenic, MIT License - github.com/Meenic/firing-order"),
		TEXT("#Sounds"),
		TEXT("Recordings from freesound.org, all given to the public domain (CC0) by:"),
		TEXT("221Beimesche, audible-edge, BenParamoreAudio, brunoboselli, bsumusictech, CaptainYulef, CogFireStudios, craigsmith, deleted_user_2104797, egomassive, EntoClash, Feed_, FoolBoyMedia, iwanPlays, jessepash, jonsept, kmyers1316, kyles, Logicogonist, magnuswaker, mcpable, mickyman5000, nmscher, OBXJohn, qubodup, RadioCounseling, RangoAnimations, ronnyver, squareal, Stereo Surgeon, thecommondanger, xkeril and zaneclampett"),
		TEXT("#Ground and sky"),
		TEXT("Textures from ambientCG.com and polyhaven.com, night sky by Greg Zaal at Poly Haven (all CC0)"),
		TEXT("#Lettering"),
		TEXT("Racing numbers drawn from Noto Sans by The Noto Project Authors (SIL Open Font License 1.1)"),
		TEXT("#The game"),
		TEXT("Demolition Hill and its contributors. The code is free software under the GNU General Public License, version 3 or later; our own art is CC BY-SA 4.0."),
		TEXT("#Unreal Engine"),
		TEXT("Demolition Hill uses Unreal\u00AE Engine. Unreal\u00AE is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere. Unreal\u00AE Engine, Copyright 1998 - 2026, Epic Games, Inc. All rights reserved."),
	};
}

FDHMenuPage ADHGameMode::MainPage()
{
	FDHMenuPage Page;
	Page.Title = TEXT("DEMO HILL");
	Page.Under = TEXT("King of the hill demolition derby");
	FDHChoices& It = Session->Choices;
	const auto Changed = [this] {
		Session->Remember();
		const FDHChoices& Now = Session->Choices;
		Showroom->Show(Now.Car, FDHChoices::Paints()[Now.Paint].Color);
	};
	const auto Reload = [this] {
		Session->Remember();
		ReloadAt = FPlatformTime::Seconds() + ReloadAfter;
	};
	Page.Rows.Add(Action(TEXT("Start"), Controls, [this] {
		Session->bInMenu = false;
		Session->MenuRow = 0;
		LoadAgain(TEXT("Loading..."));
	}));
	Page.Rows.Add(Choice(TEXT("Car"), TEXT("Heavy ones win the shoving, light ones get there first."), [&It] {
		const dh::port::CarSetup Spec = dh::port::car_setup(static_cast<dh::port::BodyStyle>(It.Car));
		return FString::Printf(TEXT("%s, %.0f kg"), UTF8_TO_TCHAR(Spec.name), Spec.mass);
	}, [&It, Changed](int32 By) {
		It.Car = Around(It.Car, By, int32(dh::port::BodyStyle::Count));
		Changed();
	}));
	Page.Rows.Add(Choice(TEXT("Paint"), TEXT("It won't stay on for long."), [&It] { return FString(FDHChoices::Paints()[It.Paint].Name); }, [&It, Changed](int32 By) {
		It.Paint = Around(It.Paint, By, FDHChoices::Paints().Num());
		Changed();
	}));
	Page.Rows.Add(Choice(TEXT("Track"), TEXT("Clay slides, asphalt grips, snow does neither for long."), [&It] {
		const TCHAR* Names[] = {TEXT("Clay"), TEXT("Asphalt"), TEXT("Snow")};
		return FString(Names[It.Paving]);
	}, [&It, Reload](int32 By) {
		It.Paving = Around(It.Paving, By, 3);
		Reload();
	}));
	Page.Rows.Add(Choice(TEXT("Time"), TEXT("Under the lights, or in the last of the sun."), [&It] { return FString(It.bDay ? TEXT("Late afternoon") : TEXT("Night")); }, [&It, Reload](int32) {
		It.bDay = !It.bDay;
		Reload();
	}));
	Page.Rows.Add(Choice(TEXT("Game"), TEXT("King of the hill: catch the trailer, drive up its ramp and stay there for a lap. Race: be the first to have gone round often enough."), [&It] { return FString(It.bRace ? TEXT("Race") : TEXT("King of the hill")); }, [this, &It](int32) {
		It.bRace = !It.bRace;
		Session->Remember();
		Menu->Show(MainPage(), Menu->Row());  // with the laps or without
	}));
	if (It.bRace)
	{
		Page.Rows.Add(Choice(TEXT("Laps"), TEXT("Whoever has done them first wins. The others are home when they next cross the line."), [&It] { return FString::FromInt(It.Laps); }, [this, &It](int32 By) {
			static const int32 Steps[] = {1, 3, 5, 10, 15, 25, 50};
			int32 At = 0;
			while (At < UE_ARRAY_COUNT(Steps) - 1 && Steps[At] < It.Laps)
			{
				++At;
			}
			It.Laps = Steps[Around(At, By, UE_ARRAY_COUNT(Steps))];
			Session->Remember();
		}));
	}
	Page.Rows.Add(Choice(TEXT("Others"), TEXT("How many bots to share the track with."), [&It] { return It.Bots > 0 ? FString::FromInt(It.Bots) : FString(TEXT("None")); }, [this, &It](int32 By) {
		It.Bots = Around(It.Bots, By, FDHChoices::MostBots + 1);
		Session->Remember();
	}));
	Page.Rows.Add(Action(TEXT("Settings"), TEXT("Sound and picture."), [this, Row = Page.Rows.Num()] { Menu->Show(SettingsPage([this, Row] { Menu->Show(MainPage(), Row); })); }));
	Page.Rows.Add(Action(TEXT("Credits"), TEXT("Whose cars, trailer and noises these are."), [this] { Menu->Show(CreditsPage()); }));
	Page.Rows.Add(Action(TEXT("Quit"), FString(), [] { FPlatformMisc::RequestExit(false); }));
	return Page;
}

FDHMenuPage ADHGameMode::SettingsPage(TFunction<void()> Back)
{
	FDHMenuPage Page;
	Page.Title = TEXT("SETTINGS");
	Page.Under = TEXT("They take effect at once");
	UDHUserSettings* Settings = UDHUserSettings::Get();
	const auto Slider = [&Page, Settings](const TCHAR* Name, const TCHAR* Note, float UDHUserSettings::*Which) {
		FDHMenuRow Row;
		Row.Name = Name;
		Row.Note = Note;
		Row.Level = [Settings, Which] { return double(Settings->*Which); };
		Row.SetLevel = [Settings, Which](double Value) {
			if (float(Value) != Settings->*Which)
			{
				Settings->*Which = float(Value);
				Settings->SaveSettings();
			}
		};
		Page.Rows.Add(Row);
	};
	Slider(TEXT("Volume"), TEXT("Everything together."), &UDHUserSettings::Volume);
	Slider(TEXT("Your engine"), TEXT(""), &UDHUserSettings::OwnEngine);
	Slider(TEXT("Other engines"), TEXT(""), &UDHUserSettings::OtherEngines);
	Slider(TEXT("Crashes and tyres"), TEXT(""), &UDHUserSettings::Effects);
	Slider(TEXT("Crowd"), TEXT(""), &UDHUserSettings::Crowd);
	const auto Apply = [Settings] {
		Settings->ApplyNonResolutionSettings();
		Settings->SaveSettings();
	};
	Page.Rows.Add(Choice(TEXT("Quality"), TEXT("Shadows, light, reflections, smoke and the like. Turn it down if the game stutters."), [Settings] {
		const int32 Level = Settings->Quality();
		const TCHAR* Names[] = {TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Best")};
		return FString(Level >= 0 && Level < 4 ? Names[Level] : TEXT("Mixed"));
	}, [Settings, Apply](int32 By) {
		const int32 Level = Settings->Quality();
		Settings->SetQuality(Level < 0 ? 3 : FMath::Clamp(Level + By, 0, 3));
		Apply();
	}));
	Page.Rows.Add(Choice(TEXT("Resolution"), TEXT("How much of the picture is drawn, and how much filled in. Lower is faster and softer."), [Settings] {
		return Settings->Resolution() > 0 ? FString::Printf(TEXT("%d%%"), Settings->Resolution()) : FString(TEXT("Automatic"));
	}, [Settings, Apply](int32 By) {
		static const int32 Steps[] = {0, 50, 60, 70, 80, 90, 100};
		int32 At = 0;
		while (At < UE_ARRAY_COUNT(Steps) - 1 && Steps[At] < Settings->Resolution())
		{
			++At;
		}
		Settings->SetResolution(Steps[Around(At, By, UE_ARRAY_COUNT(Steps))]);
		Apply();
	}));
	Page.Rows.Add(Choice(TEXT("Window"), TEXT(""), [Settings] {
		return FString(GSystemResolution.WindowMode == EWindowMode::Windowed ? TEXT("In a window") : TEXT("Full screen"));
	}, [Settings](int32) {
		const bool bFill = GSystemResolution.WindowMode == EWindowMode::Windowed;
		Settings->SetFullscreenMode(bFill ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
		const FIntPoint Desk = Settings->GetDesktopResolution();
		Settings->SetScreenResolution(bFill ? Desk : FIntPoint(Desk.X * 3 / 4, Desk.Y * 3 / 4));
		Settings->ApplySettings(false);  // saves them as well
		Settings->ConfirmVideoMode();
	}));
	Page.Rows.Add(Choice(TEXT("Wait for the screen"), TEXT("VSync: no torn pictures, a little more delay."), [Settings] { return FString(Settings->bUseVSync ? TEXT("Yes") : TEXT("No")); }, [Settings, Apply](int32) {
		Settings->SetVSyncEnabled(!Settings->IsVSyncEnabled());
		Apply();
	}));
	Page.Rows.Add(Choice(TEXT("Frames a second"), TEXT("A limit keeps the PC cooler and quieter."), [Settings] {
		const int32 Limit = FMath::RoundToInt(Settings->GetFrameRateLimit());
		return Limit > 0 ? FString::Printf(TEXT("At most %d"), Limit) : FString(TEXT("As many as it can"));
	}, [Settings, Apply](int32 By) {
		static const int32 Steps[] = {0, 30, 60, 90, 120, 144, 165, 240};
		int32 At = 0;
		while (At < UE_ARRAY_COUNT(Steps) - 1 && Steps[At] < FMath::RoundToInt(Settings->GetFrameRateLimit()))
		{
			++At;
		}
		Settings->SetFrameRateLimit(float(Steps[Around(At, By, UE_ARRAY_COUNT(Steps))]));
		Apply();
	}));
	Page.Rows.Add(Action(TEXT("Back"), FString(), Back));
	Page.Back = MoveTemp(Back);
	return Page;
}

FDHMenuPage ADHGameMode::CreditsPage()
{
	FDHMenuPage Page;
	Page.Title = TEXT("CREDITS");
	Page.Under = TEXT("Up and down, or the mouse wheel, to read on");
	for (const TCHAR* Line : Credits)
	{
		Page.Text.Add(Line);
	}
	Page.Back = [this, Row = Menu->Row()] { Menu->Show(MainPage(), Row); };
	Page.Rows.Add(Action(TEXT("Back"), FString(), Page.Back));
	return Page;
}

FDHMenuPage ADHGameMode::PausePage()
{
	FDHMenuPage Page;
	Page.Title = TEXT("PAUSED");
	Page.Under = OnTheHill() ? FString(TEXT("Catch the trailer, drive up the ramp, stay on for a lap")) : Laps() == 1 ? FString(TEXT("A race over one lap")) : FString::Printf(TEXT("A race over %d laps"), Laps());
	Page.Back = [this] { Resume(); };
	Page.Rows.Add(Action(TEXT("Carry on"), Controls, Page.Back));
	Page.Rows.Add(Action(TEXT("Start over"), TEXT("Everybody back on the grid, all cars repaired."), [this] {
		if (OnTheHill() || Laps() > 0)
		{
			NewRound();
			Resume();
		}
		else
		{
			LoadAgain(TEXT("Loading..."));
		}
	}));
	Page.Rows.Add(Action(TEXT("Settings"), TEXT("Sound and picture."), [this] { Menu->Show(SettingsPage([this] { Menu->Show(PausePage(), 2); })); }));
	Page.Rows.Add(Action(TEXT("Main menu"), TEXT("Another car, another track."), [this] {
		Session->bInMenu = true;
		LoadAgain(TEXT("Loading..."));
	}));
	Page.Rows.Add(Action(TEXT("Quit"), FString(), [] { FPlatformMisc::RequestExit(false); }));
	return Page;
}

void ADHGameMode::OpenMenu(const FDHMenuPage& Page, int32 Row)
{
	UGameViewportClient* View = GetWorld()->GetGameViewport();
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!View || !Player)
	{
		return;
	}
	if (!Menu)
	{
		SAssignNew(Menu, SDHMenu);
		View->AddViewportWidgetContent(Menu.ToSharedRef(), 10);
	}
	Menu->Show(Page, Row);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Menu);
	Player->SetInputMode(Mode);
	Player->SetShowMouseCursor(true);
}

void ADHGameMode::CloseMenu()
{
	if (Menu)
	{
		if (UGameViewportClient* View = GetWorld()->GetGameViewport())
		{
			View->RemoveViewportWidgetContent(Menu.ToSharedRef());
		}
		Menu.Reset();
	}
}

void ADHGameMode::Pause()
{
	UGameplayStatics::SetGamePaused(this, true);
	OpenMenu(PausePage());
}

void ADHGameMode::Resume()
{
	CloseMenu();
	UGameplayStatics::SetGamePaused(this, false);
	if (APlayerController* Player = GetWorld()->GetFirstPlayerController())
	{
		Player->SetInputMode(FInputModeGameOnly());
		Player->SetShowMouseCursor(false);
	}
}

/** In a moment, so that the message gets to be seen. */
void ADHGameMode::LoadAgain(const TCHAR* Message)
{
	Menu->Wait(Message);
	ReloadAt = 0.0;
	FramesToLoad = 3;
}

/** Real time: it works while the game is paused. */
void ADHGameMode::RunMenu()
{
	if (ReloadAt > 0.0 && FPlatformTime::Seconds() > ReloadAt)
	{
		Session->MenuRow = Menu ? Menu->Row() : 0;
		LoadAgain(TEXT("Setting up the track..."));
	}
	if (FramesToLoad > 0 && --FramesToLoad == 0)
	{
		UGameplayStatics::OpenLevel(this, FName(*GetWorld()->GetOutermost()->GetName()));
	}
}

void ADHGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	CloseMenu();
	Super::EndPlay(Reason);
}
