// SPDX-License-Identifier: GPL-3.0-or-later
// -menutest: goes through the menus by keyboard, looks at what comes of it
// and takes pictures.
#include "DHGameMode.h"

#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#include "DHCar.h"
#include "DHMenu.h"
#include "DHSettings.h"
#include "DHSound.h"
#include "DemolitionHill.h"

namespace
{
	// wait: seconds; key: pressed for a frame; shot: a picture; is: must be so;
	// click: a row, and how far along it, by mouse;
	// mark: remembers where the truck is, for moved.
	const TCHAR* const Script[] = {
		TEXT("wait 7"), TEXT("is page DEMO HILL"), TEXT("is row 0"), TEXT("is menu 1"), TEXT("shot 01-main"),
		TEXT("click 1 0.96"), TEXT("is row 1"), TEXT("is car 1"), TEXT("click 1 0.5"), TEXT("is car 0"), TEXT("click 7 0.1"), TEXT("is page SETTINGS"),
		TEXT("click 4 0.656"), TEXT("is row 4"), TEXT("is crowd 50"), TEXT("click 4 0.05"), TEXT("is crowd 50"), TEXT("click 10 0.1"), TEXT("is page DEMO HILL"), TEXT("is row 7"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 0"),
		TEXT("key Up"), TEXT("is row 9"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 1"),
		TEXT("key Right"), TEXT("key Right"), TEXT("is car 2"), TEXT("wait 1.5"), TEXT("shot 02-wagon"),
		TEXT("key Down"), TEXT("key Left"), TEXT("is paint 10"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("is paint 2"), TEXT("wait 1"), TEXT("shot 03-paint"),
		TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is paving 1"), TEXT("is row 3"), TEXT("is car 2"), TEXT("shot 04-asphalt"),
		TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is day 1"), TEXT("is row 4"), TEXT("shot 05-day"),
		TEXT("key Up"), TEXT("key Right"), TEXT("wait 0.2"), TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is paving 2"), TEXT("is day 0"), TEXT("shot 06-snow"),
		TEXT("key Down"), TEXT("key Right"), TEXT("is race 1"), TEXT("is row 5"), TEXT("wait 0.3"),
		TEXT("key Down"), TEXT("is row 6"), TEXT("key Right"), TEXT("is laps 10"), TEXT("key Left"), TEXT("key Left"), TEXT("is laps 3"), TEXT("shot 06-laps"), TEXT("click 6 0.96"), TEXT("is laps 5"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Escape"), TEXT("is row 8"), TEXT("click 5 0.96"), TEXT("is race 0"), TEXT("is row 5"),
		TEXT("key Down"), TEXT("key Left"), TEXT("is bots 6"),
		TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Left"), TEXT("is volume 75"), TEXT("wait 0.5"), TEXT("shot 07-settings"),
		TEXT("key Up"), TEXT("is row 10"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 5"), TEXT("is quality 3"),
		TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("is quality 0"), TEXT("wait 4"), TEXT("shot 08-low"),
		TEXT("key Right"), TEXT("wait 3"), TEXT("shot 09-medium"), TEXT("key Right"), TEXT("wait 3"), TEXT("shot 10-high"), TEXT("key Right"), TEXT("is quality 3"),
		TEXT("key Down"), TEXT("key Right"), TEXT("is resolution 50"), TEXT("key Left"), TEXT("is resolution 0"),
		TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 7"),
		TEXT("key Down"), TEXT("key Enter"), TEXT("is page CREDITS"), TEXT("wait 1"), TEXT("shot 11-credits"), TEXT("key PageDown"), TEXT("key PageDown"), TEXT("wait 0.5"), TEXT("shot 12-credits"),
		TEXT("key Gamepad_FaceButton_Right"), TEXT("is page DEMO HILL"), TEXT("is row 8"),
		TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_DPad_Down"), TEXT("is row 0"), TEXT("key Gamepad_FaceButton_Bottom"),
		TEXT("wait 10"), TEXT("is menu 0"), TEXT("is paused 0"), TEXT("is page -"), TEXT("is cars 7"), TEXT("shot 13-playing"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("is paused 1"), TEXT("mark"), TEXT("wait 3"), TEXT("is moved 0"), TEXT("shot 14-paused"),
		TEXT("key Escape"), TEXT("is page -"), TEXT("is paused 0"), TEXT("wait 0.05"), TEXT("is jumped 0"), TEXT("wait 2"), TEXT("is moved 1"),
		TEXT("key Gamepad_Special_Right"), TEXT("wait 0.3"), TEXT("is paused 1"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 1"), TEXT("is paused 0"), TEXT("is held 1"),
		TEXT("wait 4"), TEXT("is held 0"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Escape"), TEXT("is page PAUSED"), TEXT("is row 2"),
		TEXT("key Down"), TEXT("key Enter"), TEXT("wait 8"), TEXT("is menu 1"), TEXT("is page DEMO HILL"), TEXT("is car 2"), TEXT("is volume 75"), TEXT("is paused 0"), TEXT("shot 15-back"),
		// a race: started, started over by two presses of Enter, and left
		TEXT("is row 0"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 5"), TEXT("key Right"), TEXT("is race 1"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 0"), TEXT("key Enter"),
		TEXT("wait 10"), TEXT("is menu 0"), TEXT("is held 0"), TEXT("is cars 7"), TEXT("is places 7"), TEXT("shot 16-race"),
		TEXT("key Enter"), TEXT("wait 0.4"), TEXT("is held 0"), TEXT("shot 17-again"), TEXT("key Enter"), TEXT("wait 0.5"), TEXT("is held 1"),
		TEXT("wait 4"), TEXT("is held 0"), TEXT("key Gamepad_Special_Left"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("shot 18-paused"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"),
		TEXT("wait 8"), TEXT("is menu 1"), TEXT("is race 1"),
	};
	FKey Held;
	double Until = 0.0;
	FVector Marked = FVector::ZeroVector;
	int32 Wrong = 0;
}

FString ADHGameMode::TestValue(const FString& Of) const
{
	const UDHUserSettings* Settings = UDHUserSettings::Get();
	const FDHChoices& It = Session->Choices;
	const double Away = Truck ? FVector::Dist(Truck->GetActorLocation(), Marked) : 0.0;
	if (Of == TEXT("page"))
	{
		return Menu ? Menu->Title() : FString(TEXT("-"));
	}
	const int32 Value = Of == TEXT("row") ? (Menu ? Menu->Row() : -1)
		: Of == TEXT("menu") ? Session->bInMenu
		: Of == TEXT("car") ? It.Car
		: Of == TEXT("paint") ? It.Paint
		: Of == TEXT("paving") ? It.Paving
		: Of == TEXT("day") ? It.bDay
		: Of == TEXT("race") ? It.bRace
		: Of == TEXT("bots") ? It.Bots
		: Of == TEXT("cars") ? Cars.Num()
		: Of == TEXT("laps") ? It.Laps
		: Of == TEXT("places") ? int32(Standings().size())
		: Of == TEXT("volume") ? FMath::RoundToInt(Settings->Volume * 100.0f)
		: Of == TEXT("crowd") ? FMath::RoundToInt(Settings->Crowd * 100.0f)
		: Of == TEXT("quality") ? Settings->Quality()
		: Of == TEXT("resolution") ? Settings->Resolution()
		: Of == TEXT("paused") ? GetWorld()->IsPaused()
		: Of == TEXT("moved") ? Away > 100.0
		: Of == TEXT("jumped") ? Away > 300.0
		: Of == TEXT("held") ? Cars[0]->Status().HeldFor > 0.0
		: -99;
	return FString::FromInt(Value);
}

void ADHGameMode::RunMenuTest()
{
	const double Now = FPlatformTime::Seconds();
	if (Held.IsValid())
	{
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Held, FModifierKeysState(), 0, false, 0, 0));
		Held = FKey();
		Until = Now + 0.12;
		return;
	}
	if (Now < Until || GFrameCounter < PictureFrame + 5)
	{
		return;
	}
	if (Session->TestStep >= UE_ARRAY_COUNT(Script))
	{
		if (Session->TestStep == UE_ARRAY_COUNT(Script))
		{
			++Session->TestStep;
			const FString Report = FString::Printf(TEXT("%s: %d steps, %d wrong\n"), Wrong ? TEXT("FAILED") : TEXT("passed"), int32(UE_ARRAY_COUNT(Script)), Wrong) + Session->TestReport;
			UE_LOG(LogDemolitionHill, Display, TEXT("menu test\n%s"), *Report);
			FFileHelper::SaveStringToFile(Report, *(TestFolder / TEXT("report.txt")));
			FPlatformMisc::RequestExit(false);
		}
		return;
	}
	const FString Line = Script[Session->TestStep++];
	FString What, Rest;
	if (!Line.Split(TEXT(" "), &What, &Rest))
	{
		What = Line;
	}
	if (What == TEXT("wait"))
	{
		Until = Now + FCString::Atod(*Rest);
	}
	else if (What == TEXT("key"))
	{
		Held = FKey(*Rest);
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Held, FModifierKeysState(), 0, false, 0, 0));
	}
	else if (What == TEXT("click") && Menu)
	{
		FString Row, Share;
		Rest.Split(TEXT(" "), &Row, &Share);
		const FVector2D At = Menu->Spot(FCString::Atoi(*Row), FCString::Atod(*Share));
		FSlateApplication& Slate = FSlateApplication::Get();
		const TSet<FKey> Down = {EKeys::LeftMouseButton};
		const FPointerEvent Press(0, 0, At, At, Down, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		const FPointerEvent Release(0, 0, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		Slate.ProcessMouseButtonDownEvent(nullptr, Press);
		Slate.ProcessMouseButtonUpEvent(Release);
		Until = Now + 0.25;
	}
	else if (What == TEXT("shot"))
	{
		PictureFrame = GFrameCounter;
		FScreenshotRequest::RequestScreenshot(TestFolder / (Rest + TEXT(".png")), true, false);
	}
	else if (What == TEXT("mark"))
	{
		Marked = Truck ? Truck->GetActorLocation() : FVector::ZeroVector;
	}
	else if (What == TEXT("is"))
	{
		FString Name, Wanted;
		Rest.Split(TEXT(" "), &Name, &Wanted);
		const FString Is = TestValue(Name);
		if (Is != Wanted)
		{
			++Wrong;
			Session->TestReport += FString::Printf(TEXT("step %d: %s is %s, not %s\n"), Session->TestStep, *Name, *Is, *Wanted);
		}
	}
}
