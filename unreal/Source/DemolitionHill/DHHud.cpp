// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHHud.h"

#include <algorithm>

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"

#include "CanvasItem.h"

#include "DHArcade.h"
#include "DHCar.h"
#include "DHControls.h"
#include "DHDial.h"
#include "DHGameMode.h"
#include "DHSettings.h"

namespace
{
	const FLinearColor Amber(1.0f, 0.75f, 0.2f);
	const FLinearColor Alarm(1.0f, 0.35f, 0.15f);
	// Of the rev counter, on a screen 1080 high.
	constexpr float Dial = 210.0f, Margin = 34.0f, Beside = Margin + Dial + 26.0f;

	const FLinearColor Backwards(0.08f, 0.45f, 1.0f);  // the gear, when it's reverse
	// Of an engine's health: below the first it has less and less power (dh::port, wreck.cpp), below the second it's nearly done for.
	constexpr double Weak = 0.5, Feeble = 0.25;
	constexpr double MilesPerHour = 2.23694;  // in a m/s

	FLinearColor Lit(double Engine)
	{
		return Engine < Feeble ? FLinearColor(1.0f, 0.1f, 0.05f) : Engine < Weak ? Amber : FLinearColor::White;
	}

	FString GearName(int32 Gear)
	{
		return Gear < 0 ? FString(TEXT("R")) : Gear == 0 ? FString(TEXT("N")) : FString::FromInt(Gear);
	}

	/** 1:23.45 */
	FString Clock(double Seconds)
	{
		const int32 Hundredths = FMath::RoundToInt32(Seconds * 100.0);
		return Hundredths < 6000 ? FString::Printf(TEXT("%d.%02d"), Hundredths / 100, Hundredths % 100)
			: FString::Printf(TEXT("%d:%02d.%02d"), Hundredths / 6000, Hundredths / 100 % 60, Hundredths % 100);
	}
	/** 4:05 */
	FString Minutes(double Seconds)
	{
		const int32 Whole = FMath::FloorToInt32(Seconds);
		return FString::Printf(TEXT("%d:%02d"), Whole / 60, Whole % 60);
	}
	FString Nth(int32 Place)
	{
		const int32 Last = Place % 100 / 10 == 1 ? 0 : Place % 10;
		return FString::Printf(TEXT("%d%s"), Place, Last == 1 ? TEXT("st") : Last == 2 ? TEXT("nd") : Last == 3 ? TEXT("rd") : TEXT("th"));
	}
}

/** How high each can be, with a heading, to leave the last line of the screen free. */
float ADHHud::RowsTo(float Top, int32 Count) const
{
	return FMath::Min(38.0f * Unit(), (Canvas->ClipY * 0.91f - Top - 14.0f * Unit()) / float(Count + 1));
}

float ADHHud::Unit() const
{
	return Canvas->ClipY / 1080.0f * (UDHUserSettings::OnDeck() ? 1.2f : 1.0f);  // a small screen in the hand
}

void ADHHud::Announce(const FString& Said, const FLinearColor& Color, float Down, float Scale)
{
	FString Text = Said;
	if (DHControls::OnGamepad())
	{
		Text.ReplaceInline(TEXT("Enter for "), *(FString(DHControls::StartButton()) + TEXT(" for ")), ESearchCase::CaseSensitive);
		Text.ReplaceInline(TEXT("Esc for "), *(FString(DHControls::BreakButton()) + TEXT(" for ")), ESearchCase::CaseSensitive);
	}
	float Wide = 0.0f, High = 0.0f;
	Scale *= Unit();
	GetTextSize(Text, Wide, High, GEngine->GetLargeFont(), Scale);
	DrawText(Text, Color, (Canvas->ClipX - Wide) * 0.5f, Canvas->ClipY * Down, GEngine->GetLargeFont(), Scale);
}

void ADHHud::DrawDial(const FDHCarStatus& Now)
{
	const float One = Unit();
	const int32 Size = FMath::Max(FMath::RoundToInt32(Dial * One), 32);
	const bool bResized = !Face || Face->GetSizeX() != Size;
	if (bResized || FaceRedline != Now.Redline)
	{
		Face = DHDial::Face(Size, Now.Redline);
		FaceRedline = Now.Redline;
	}
	if (bResized)
	{
		Needle = DHDial::Needle(Size);
		Lamp = DHDial::Lamp(FMath::RoundToInt32(Size * 0.19));
	}
	const double FullScale = DHDial::FullScale(Now.Redline);
	const double Time = FPlatformTime::Seconds();
	Swung = FMath::Lerp(Swung, FMath::Clamp(Now.Rpm, 0.0, FullScale), 1.0 - FMath::Exp(-18.0 * FMath::Min(Time - DrawnAt, 0.2)));
	DrawnAt = Time;
	const FVector2D At(FMath::RoundToDouble(Margin * One), FMath::RoundToDouble(Canvas->ClipY - Margin * One - Size));
	FCanvasTileItem Plate(At, Face->GetResource(), FVector2D(Size, Size), FLinearColor::White);
	Plate.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Plate);
	FCanvasTileItem Hand(At, Needle->GetResource(), FVector2D(Size, Size), FLinearColor::White);
	Hand.BlendMode = SE_BLEND_Translucent;
	Hand.Rotation = FRotator(0.0, DHDial::Angle(Swung, Now.Redline), 0.0);
	Hand.PivotPoint = FVector2D(0.5, 0.5);
	Canvas->DrawItem(Hand);
	const FVector2D Middle = At + FVector2D(Size, Size) * 0.5;
	const auto Write = [&](const FString& Text, const FVector2D& Where, float Scale, const FLinearColor& Color) {
		float Wide = 0.0f, High = 0.0f;
		GetTextSize(Text, Wide, High, GEngine->GetLargeFont(), Scale * One);
		DrawText(Text, Color, float(Where.X) - Wide * 0.5f, float(Where.Y) - High * 0.5f, GEngine->GetLargeFont(), Scale * One);
	};
	const FLinearColor Ink(0.9f, 0.88f, 0.82f), Red(0.9f, 0.05f, 0.02f);
	for (int32 i = 0; i <= int32(FullScale / 1000.0); ++i)
	{
		const double Angle = FMath::DegreesToRadians(DHDial::Angle(i * 1000.0, Now.Redline));
		Write(FString::FromInt(i), Middle + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Size * 0.35, 1.2f, i * 1000.0 >= Now.Redline ? Red : Ink);
	}
	const int32 Gear = Now.bGearWaits ? Now.Waiting : Now.Gear;
	const bool bDrive = !Now.bManual && Gear > 0;
	FLinearColor GearColor = Gear < 0 ? Backwards : Now.bShiftUp ? Red : Ink;
	if (Now.bGearWaits)
	{
		GearColor.A = FMath::Fmod(Time, 0.4) < 0.2 ? 0.75f : 0.2f;  // not in yet
	}
	const FVector2D GearAt = Middle - FVector2D(0.0, Size * 0.03);
	Write(bDrive ? FString(TEXT("D")) : GearName(Gear), GearAt, 3.0f, GearColor);
	if (bDrive)
	{
		Write(GearName(Gear), GearAt + FVector2D(Size * 0.135, Size * 0.045), 1.5f, FLinearColor(0.6f, 0.59f, 0.55f));
	}
	Write(FString::Printf(TEXT("%.0f mph"), FMath::Abs(Now.Speed) * MilesPerHour), Middle + FVector2D(0.0, Size * 0.36), 1.25f, Ink);
	const bool bWeak = Now.Engine < Weak;
	if (bWeak)
	{
		const FVector2D Its(Lamp->GetSizeX(), Lamp->GetSizeY());
		const FVector2D LampAt = Middle + FVector2D(0.0, Size * 0.225) - Its * 0.5;
		FCanvasTileItem Light(FVector2D(FMath::RoundToDouble(LampAt.X), FMath::RoundToDouble(LampAt.Y)), Lamp->GetResource(), Its, Lit(Now.Engine));
		Light.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Light);
	}

	if (Now.bManual != bWasManual)
	{
		bWasManual = Now.bManual;
		Notice = !Now.bManual ? FString(TEXT("Automatic"))
			: FString::Printf(TEXT("Manual: %s up, %s down"), *DHControls::Hint(EDHAction::ShiftUp), *DHControls::Hint(EDHAction::ShiftDown));
		bBadNews = false;
		NoticeTill = Time + (Now.bManual ? 10.0 : 2.0);
	}
	if (Now.Refused != RefusedBefore)
	{
		RefusedBefore = Now.Refused;
		Notice = Now.RefusedGear < 0 ? FString(TEXT("Too fast for reverse")) : FString::Printf(TEXT("Too fast for %s"), *Nth(Now.RefusedGear));
		bBadNews = true;
		NoticeTill = Time + 1.2;
	}
	if (Now.ShiftsIgnored != IgnoredBefore)
	{
		IgnoredBefore = Now.ShiftsIgnored;
		Notice = FString::Printf(TEXT("Automatic: press %s for manual"), *DHControls::Hint(EDHAction::Gearbox));
		bBadNews = false;
		NoticeTill = Time + 3.0;
	}
	if (bWeak != bWasWeak)
	{
		bWasWeak = bWeak;
		if (bWeak && Now.Engine > 0.0)
		{
			Notice = TEXT("Engine damaged: it's losing power");
			bBadNews = true;
			NoticeTill = Time + 4.0;
		}
	}
	if (Time < NoticeTill)
	{
		DrawText(Notice, bBadNews ? Alarm : Amber, Beside * One, Canvas->ClipY - 112.0f * One, GEngine->GetLargeFont(), 1.6f * One);
	}
}

/** Who's on the trailer and for how long, and what to do about it. */
void ADHHud::DrawHill(const ADHCar& Car, const ADHGameMode& Mode)
{
	const FDHCarStatus Mine = Car.Status();
	struct FHolder
	{
		const ADHCar* Car;
		double Hold;
	};
	TArray<FHolder> Holders;
	for (const ADHCar* Each : Mode.Everyone())
	{
		const double Hold = Each->Status().Hold;
		if (Hold > 0.0)
		{
			Holders.Add({Each, Hold});
		}
	}
	Holders.Sort([](const FHolder& A, const FHolder& B) { return A.Hold > B.Hold; });
	const bool bOver = Mode.RoundOver();
	const float One = Unit();
	const float Wide = 420.0f * One;
	const float Left = Canvas->ClipX - Wide - 40.0f * One;
	float Top = 40.0f * One;
	for (const FHolder& Holder : Holders)
	{
		const FLinearColor Color = Holder.Car == &Car ? Amber : FLinearColor(0.85f, 0.85f, 0.85f);
		DrawText(FString::Printf(TEXT("%s  %.0f%%"), *Holder.Car->Title, Holder.Hold * 100.0), Color, Left, Top, GEngine->GetLargeFont(), 1.4f * One);
		DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.5f), Left, Top + 30.0f * One, Wide, 12.0f * One);
		DrawRect(Color, Left + 2.0f * One, Top + 32.0f * One, (Wide - 4.0f * One) * float(FMath::Min(Holder.Hold, 1.0)), 8.0f * One);
		Top += 58.0f * One;
	}
	if (bOver)
	{
		const ADHCar* First = Mode.Winner();
		const ADHCar* Next = Mode.Second();
		Announce(!First ? FString(TEXT("Nobody's left")) : First == &Car ? FString(TEXT("You win!")) : First->Title + TEXT(" wins"), Amber, 0.24f, 5.0f);
		if (Next)
		{
			Announce(Next == &Car ? FString(TEXT("You came second")) : Next->Title + TEXT(" came second"), FLinearColor::White, 0.35f, 2.0f);
		}
		Announce(Mode.IsGuest() ? TEXT("The host starts the next round") : Mode.InCareer() ? TEXT("Enter for the garage") : TEXT("Enter for another round"), FLinearColor::White, 0.41f, 2.0f);
		Announce(Mode.InCareer() ? Mode.Takings() : Mode.Score(), Amber, 0.47f, 2.0f);
		return;
	}
	if (Mine.Engine <= 0.0)
	{
		Announce(TEXT("Engine's dead: ") + DHControls::Hint(EDHAction::Reset) + (Mode.InCareer() ? TEXT(" gets it going, just ahead of the truck") : TEXT(" for a repaired car, just ahead of the truck")), Alarm, 0.3f, 2.5f);
		if (!Mode.Online())
		{
			Announce(Mode.InCareer() ? TEXT("Enter for the garage") : TEXT("Enter for another round"), FLinearColor::White, 0.37f, 1.7f);
		}
	}
	else if (Mode.RestartArmed() > 0.0f)
	{
		Announce(Mode.InCareer() ? TEXT("Enter again to leave, without a prize") : TEXT("Enter again to start over"), FLinearColor::White, 0.3f, 2.0f);
	}
	if (Mine.HeldFor > 0.0 && Mode.InCareer())
	{
		Announce(Mode.Stakes(), Amber, 0.14f, 2.0f);
	}
	if (Mine.HeldFor > 0.0)
	{
		Announce(TEXT("Catch the trailer, drive up the ramp and stay on for a lap"), FLinearColor::White, 0.2f, 2.0f);
		return;
	}
	const FString Task = Mine.bLapped ? FString(TEXT("A lap down: pass the truck"))
		: Mine.bAboard ? FString(TEXT("Hold on!"))
		: Mine.ToRamp < 0.0 ? FString::Printf(TEXT("Ramp %.0f m behind you"), -Mine.ToRamp)
		: FString::Printf(TEXT("Trailer %.0f m ahead"), Mine.ToRamp);
	DrawText(Task, Mine.bLapped ? Alarm : Mine.bAboard ? Amber : FLinearColor::White, 40.0f * One, 40.0f * One, GEngine->GetLargeFont(), 2.2f * One);
	if (Mine.bAboard && !Mine.bLapped)
	{
		DrawText(FString(TEXT("Brake to stay put. ")) + (Mine.bManual ? TEXT("Reverse gear backs you up.") : TEXT("Stopped, press it again to back up.")) + TEXT(" Foot down against somebody, wheel over: that shoves them off"), FLinearColor::White, 40.0f * One, 88.0f * One, GEngine->GetLargeFont(), 1.2f * One);
	}
}

void ADHHud::DrawResults(const std::vector<dh::port::Standing>& All, const ADHCar& Car, const ADHGameMode& Mode)
{
	const float One = Unit();
	const float Wide = 900.0f * One;
	const float Left = (Canvas->ClipX - Wide) * 0.5f;
	const float First = Canvas->ClipY * 0.25f;
	const float Row = RowsTo(First, int32(All.size()));
	UFont* Font = GEngine->GetLargeFont();
	const float Size = 1.5f / 38.0f * Row;
	const auto Right = [&](const FString& Text, const FLinearColor& Color, float Edge, float Top) {
		float W = 0.0f, H = 0.0f;
		GetTextSize(Text, W, H, Font, Size);
		DrawText(Text, Color, Left + Edge * One - W, Top, Font, Size);
	};
	DrawRect(FLinearColor(0.006f, 0.006f, 0.008f, 0.8f), Left, First - 12.0f * One, Wide, Row * float(All.size() + 1) + 24.0f * One);
	const FLinearColor Grey(0.6f, 0.6f, 0.6f);
	Right(TEXT("Time"), Grey, 650.0f, First);
	Right(TEXT("Best lap"), Grey, 870.0f, First);
	const dh::port::Standing& Lead = All.front();
	for (int32 i = 0; i < int32(All.size()); ++i)
	{
		const dh::port::Standing& Each = All[i];
		const ADHCar* Whose = Mode.Everyone()[Each.car];
		const float Top = First + Row * float(i + 1);
		const FLinearColor Color = Whose == &Car ? Amber : Each.home ? FLinearColor::White : Grey;
		const int32 Down = Lead.laps - Each.laps;
		const FString Time = Each.out ? FString(TEXT("wrecked"))
			: !Each.home ? FString(Mode.RoundOver() ? TEXT("not home") : TEXT("on the way"))
			: Down > 0 ? FString::Printf(TEXT("+%d %s"), Down, Down == 1 ? TEXT("lap") : TEXT("laps"))
			: i == 0 ? Clock(Each.time) : TEXT("+") + Clock(Each.time - Lead.time);
		Right(FString::FromInt(i + 1), Color, 70.0f, Top);
		DrawText(Whose->Title, Color, Left + 110.0f * One, Top, Font, Size);
		Right(Time, Color, 650.0f, Top);
		Right(Each.best > 0.0 ? Clock(Each.best) : FString(TEXT("-")), Color, 870.0f, Top);
	}
}

/** The place and the lap, and once you're home or it's over, how everybody did. */
void ADHHud::DrawRace(const ADHCar& Car, const ADHGameMode& Mode)
{
	const std::vector<dh::port::Standing> All = Mode.Standings();
	const FDHCarStatus Mine = Car.Status();
	int32 Place = 0;
	while (Place < int32(All.size()) && Mode.Everyone()[All[Place].car] != &Car)
	{
		++Place;
	}
	if (Place == int32(All.size()))
	{
		return;
	}
	const dh::port::Standing& Me = All[Place++];
	const bool bAlone = All.size() == 1;
	if (Me.home || Mode.RoundOver())
	{
		const FString How = Me.home && bAlone ? FString(TEXT("Finished"))
			: Me.home && Place == 1 ? FString(TEXT("You win!"))
			: Me.home ? TEXT("You came ") + Nth(Place) : FString(All.front().home ? TEXT("Race over") : TEXT("Nobody's left"));
		Announce(How, Amber, 0.1f, 5.0f);
		DrawResults(All, Car, Mode);
		Announce(Mode.InCareer() ? Mode.Takings() + TEXT("    Enter for the garage") : !Mode.Online() ? FString(TEXT("Enter for another race, Esc for the menu"))
			: !Mode.RoundOver() ? FString(TEXT("Some are still on their way"))
			: (Mode.IsGuest() ? TEXT("The host starts the next race    ") : TEXT("Enter for another race    ")) + Mode.Score(), FLinearColor::White, 0.93f, 1.8f);
		return;
	}
	if (!bAlone)
	{
		DrawText(FString::Printf(TEXT("%d / %d"), Place, int32(All.size())), FLinearColor::White, 40.0f * Unit(), 40.0f * Unit(), GEngine->GetLargeFont(), 3.0f * Unit());
	}
	if (Mine.HeldFor > 0.0 && Mode.InCareer())
	{
		Announce(Mode.Stakes(), Amber, 0.14f, 2.0f);
	}
	if (Mine.Engine <= 0.0 && Mode.InCareer())
	{
		Announce(TEXT("Engine's dead, and there's no other: Enter for the garage"), Alarm, 0.3f, 2.5f);
	}
	else if (Mine.Engine <= 0.0 && Mode.Items())
	{
		Announce(TEXT("Wrecked! The tow truck's on its way"), Alarm, 0.3f, 2.5f);
	}
	else if (Mine.Engine <= 0.0)
	{
		Announce(TEXT("Engine's dead: ") + DHControls::Hint(EDHAction::Reset) + (Mode.Online() ? TEXT(" for a repaired car") : TEXT(" for a repaired car, Enter for another race")), Alarm, 0.3f, 2.5f);
	}
	else if (Mode.RestartArmed() > 0.0f)
	{
		Announce(Mode.InCareer() ? TEXT("Enter again to leave, without a prize") : TEXT("Enter again to start over"), FLinearColor::White, 0.3f, 2.0f);
	}
	else if (Mode.Decided())
	{
		Announce(TEXT("The flag is out: home when you cross the line"), FLinearColor::White, 0.2f, 2.0f);
	}
	else if (Mode.Laps() > 1 && Mine.Laps == Mode.Laps() - 1 && Mine.CurrentLap < 3.0)
	{
		Announce(TEXT("Last lap!"), Amber, 0.24f, 4.0f);
	}
}

void ADHHud::DrawItems(const ADHGameMode& Mode)
{
	if (!Splat)
	{
		ItemPictures = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Art/Textures/T_items.T_items"));
		Splat = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Art/Textures/T_mud_splat.T_mud_splat"));
	}
	const ADHArcade& Now = *Mode.Items();
	const dh::port::Arcade::Car& Mine = Now.Mine();
	const float Muddy = float(Mine.left[size_t(dh::port::Effect::Muddy)]);
	if (Muddy > 0.0f && Splat && !Mode.RoundOver())
	{
		FCanvasTileItem Mud(FVector2D::ZeroVector, Splat->GetResource(), FVector2D(Canvas->ClipX, Canvas->ClipY), FLinearColor(0.3f, 0.25f, 0.2f, FMath::Clamp(Muddy / 1.6f, 0.0f, 1.0f)));
		Mud.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Mud);
	}
	const float One = Unit();
	const dh::port::Loot Shown = Now.Shown();
	if (Shown != dh::port::Loot::None && ItemPictures && !Mode.RoundOver())
	{
		const bool bOpening = Mine.opening > 0.0;
		const float Wide = 290.0f * One, Picture = 160.0f * One, High = 278.0f * One;
		const float Left = Canvas->ClipX - Wide - 24.0f * One, Top = 24.0f * One;
		DrawRect(FLinearColor(0.75f, 0.5f, 0.12f, 0.9f), Left - 3.0f * One, Top - 3.0f * One, Wide + 6.0f * One, High + 6.0f * One);
		DrawRect(FLinearColor(0.012f, 0.012f, 0.016f, 1.0f), Left, Top, Wide, High);
		constexpr float Looks = 24.0f, Kinds = 10.0f;
		const float Look = FMath::RoundToFloat((0.5f + 0.5f * float(FMath::Sin(GetWorld()->GetTimeSeconds() * 1.3))) * (Looks - 1.0f));
		const FVector2D From(Look / Looks, (float(Shown) - 1.0f) / Kinds);
		FCanvasTileItem It(FVector2D(Left + (Wide - Picture) * 0.5f, Top + 10.0f * One), ItemPictures->GetResource(), FVector2D(Picture, Picture), From, From + FVector2D(1.0f / Looks, 1.0f / Kinds), FLinearColor::White);
		It.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(It);
		const auto Write = [&](const FString& Text, float Down, float Scale, const FLinearColor& Color) {
			float W = 0.0f, H = 0.0f;
			GetTextSize(Text, W, H, GEngine->GetLargeFont(), Scale * One);
			const float Fits = FMath::Min(1.0f, (Wide - 12.0f * One) / FMath::Max(W, 1.0f));
			DrawText(Text, Color, Left + (Wide - W * Fits) * 0.5f, Top + Down * One, GEngine->GetLargeFont(), Scale * One * Fits);
		};
		if (!bOpening)
		{
			const dh::port::LootInfo& Its = dh::port::loot(Mine.has);
			Write(UTF8_TO_TCHAR(Its.name), 170.0f, 2.1f, FLinearColor::White);
			Write(UTF8_TO_TCHAR(Its.about), 208.0f, 1.5f, FLinearColor(0.75f, 0.75f, 0.72f));
			Write(DHControls::Hint(EDHAction::Use) + TEXT(" to use") + (Mine.uses > 1 ? FString::Printf(TEXT("  (%d left)"), Mine.uses) : FString()), 238.0f, 1.7f, Amber);
		}
	}
	if (Now.NewsLeft() > 0.0f && !Mode.RoundOver())
	{
		FLinearColor Color = FLinearColor::White;
		Color.A = FMath::Clamp(Now.NewsLeft() / 0.5f, 0.0f, 1.0f);
		Announce(Now.News(), Color, 0.72f, 2.4f);
	}
}

void ADHHud::DrawDerby(const ADHCar& Car, const ADHGameMode& Mode)
{
	const dh::port::DerbyRound Now = Mode.Derby();
	const int32 Me = Mode.Everyone().IndexOfByPredicate([&Car](const ADHCar* Each) { return Each == &Car; });
	const int32 Count = int32(Now.cars().size());
	if (Me == INDEX_NONE || Me >= Count)
	{
		return;
	}
	const float One = Unit();
	UFont* Font = GEngine->GetLargeFont();
	if (Now.finished() || Now.out(Me))
	{
		const std::vector<int> Order = Now.order();
		const int32 Place = int32(std::find(Order.begin(), Order.end(), Me) - Order.begin()) + 1;
		const bool bWon = Now.finished() && Place == 1 && Count > 1;
		Announce(bWon ? FString(TEXT("Last car running: you win!")) : Now.cars()[Me].idle ? FString(TEXT("Out: you went too long without a hit"))
			: Now.finished() ? TEXT("You came ") + Nth(Place) : FString(TEXT("Engine's dead: you're out")), bWon ? Amber : Alarm, 0.08f, 4.0f);

		const float Wide = 900.0f * One;
		const float Left = (Canvas->ClipX - Wide) * 0.5f;
		const float Top = Canvas->ClipY * 0.2f;
		const float Row = RowsTo(Top, Count);
		const float Size = 1.5f / 38.0f * Row;
		const auto Right = [&](const FString& Text, const FLinearColor& Color, float Edge, float Down) {
			float W = 0.0f, H = 0.0f;
			GetTextSize(Text, W, H, Font, Size);
			DrawText(Text, Color, Left + Edge * One - W, Down, Font, Size);
		};
		DrawRect(FLinearColor(0.006f, 0.006f, 0.008f, 0.8f), Left, Top - 12.0f * One, Wide, Row * float(Count + 1) + 24.0f * One);
		const FLinearColor Grey(0.6f, 0.6f, 0.6f);
		Right(TEXT("Hits"), Grey, 620.0f, Top);
		Right(TEXT("Lasted"), Grey, 870.0f, Top);
		for (int32 i = 0; i < Count; ++i)
		{
			const dh::port::DerbyRound::Car& Its = Now.cars()[Order[i]];
			const bool bIn = Its.went == 0;
			const FLinearColor Color = Order[i] == Me ? Amber : bIn ? FLinearColor::White : Grey;
			const float Down = Top + Row * float(i + 1);
			Right(bIn && !Now.finished() ? FString(TEXT("-")) : FString::FromInt(i + 1), Color, 70.0f, Down);
			DrawText(Mode.Everyone()[Order[i]]->Title + (Its.idle ? TEXT(" (hid)") : TEXT("")), Color, Left + 110.0f * One, Down, Font, Size);
			Right(FString::FromInt(Its.hits), Color, 620.0f, Down);
			Right(bIn && !Now.finished() ? FString(TEXT("still running")) : Minutes(Its.lasted), Color, 870.0f, Down);
		}
		const FString Next = Mode.InCareer() ? Mode.Takings() + (Now.finished() ? TEXT("    Enter for the garage") : TEXT("    Enter for the garage, or see how this one ends")) : !Now.finished() ? FString(Mode.Online() ? TEXT("You're in again when the last one's left") : TEXT("Enter for another derby, or see how this one ends"))
			: !Mode.Online() ? FString(TEXT("Enter for another derby, Esc for the menu"))
			: (Mode.IsGuest() ? TEXT("The host starts the next derby    ") : TEXT("Enter for another derby    ")) + Mode.Score();
		Announce(Next, FLinearColor::White, 0.93f, 1.8f);
		return;
	}
	const FDHCarStatus Mine = Car.Status();
	DrawText(FString::Printf(TEXT("%d of %d still running"), Now.running(), Count), FLinearColor::White, 40.0f * One, 40.0f * One, Font, 2.4f * One);
	DrawText(FString::Printf(TEXT("%s   %d %s"), *Minutes(Now.time()), Now.cars()[Me].hits, Now.cars()[Me].hits == 1 ? TEXT("hit") : TEXT("hits")), FLinearColor(0.8f, 0.8f, 0.8f), 40.0f * One, 92.0f * One, Font, 1.6f * One);
	if (Mine.HeldFor > 0.0 && Mode.InCareer())
	{
		Announce(Mode.Stakes(), Amber, 0.14f, 2.0f);
	}
	if (Mine.HeldFor > 0.0)
	{
		Announce(TEXT("Last car running wins! A minute without a hit and you're out"), FLinearColor::White, 0.2f, 2.0f);
	}
	else if (Mode.RestartArmed() > 0.0f)
	{
		Announce(Mode.InCareer() ? TEXT("Enter again to leave, without a prize") : TEXT("Enter again to start over"), FLinearColor::White, 0.3f, 2.0f);
	}
	else if (Now.warned(Me))
	{
		const double Left = Now.left(Me);
		Announce(FString::Printf(TEXT("Hit somebody! Out in %d s"), FMath::CeilToInt32(Left)), Alarm, 0.2f, 3.2f);
		const float Wide = 520.0f * One;
		const float X = (Canvas->ClipX - Wide) * 0.5f;
		const float Y = Canvas->ClipY * 0.2f + 74.0f * One;
		DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.5f), X, Y, Wide, 14.0f * One);
		DrawRect(Alarm, X + 2.0f * One, Y + 2.0f * One, (Wide - 4.0f * One) * float(Left / dh::port::DerbyRound::kWarning), 10.0f * One);
	}
}

/** Whose car is whose, and how good the line is. */
void ADHHud::DrawOthers(const ADHCar& Car, const ADHGameMode& Mode)
{
	const float One = Unit();
	UFont* Font = GEngine->GetLargeFont();
	const FVector Eye = GetOwningPlayerController()->PlayerCameraManager->GetCameraLocation();
	for (int32 i = 0; i < Mode.Everyone().Num(); ++i)
	{
		const ADHCar* Each = Mode.Everyone()[i];
		const FVector Over = Each->GetActorLocation() + FVector(0.0, 0.0, 210.0);
		const double Away = FVector::Dist(Eye, Over) * 0.01;
		if (Each == &Car || !Mode.IsPlayer(i) || Away > 120.0)
		{
			continue;
		}
		const FVector At = Project(Over);
		if (At.Z <= 0.0)
		{
			continue;  // behind us
		}
		const float Scale = float(FMath::Clamp(20.0 / Away, 0.75, 1.5)) * One;
		float Wide = 0.0f, High = 0.0f;
		GetTextSize(Each->Title, Wide, High, Font, Scale);
		DrawText(Each->Title, FLinearColor(0.0f, 0.0f, 0.0f, 0.8f), float(At.X) - Wide * 0.5f + 1.5f * One, float(At.Y) - High + 1.5f * One, Font, Scale);
		DrawText(Each->Title, Amber, float(At.X) - Wide * 0.5f, float(At.Y) - High, Font, Scale);
	}
	const FString Line = Mode.Line();
	if (!Line.IsEmpty())
	{
		float Wide = 0.0f, High = 0.0f;
		GetTextSize(Line, Wide, High, Font, 1.2f * One);
		DrawText(Line, Line.EndsWith(TEXT("ms")) ? FLinearColor(0.6f, 0.6f, 0.6f) : Alarm, Canvas->ClipX - Wide - 40.0f * One, Canvas->ClipY - 70.0f * One, Font, 1.2f * One);
	}
}

void ADHHud::DrawCount()
{
	// As it has been over the last half second or so: single frames are too many to read.
	const double Second = FPlatformTime::Seconds();
	++Counted;
	if (Second > CountedFrom + 0.5)
	{
		Rate = Second < CountedFrom + 2.0 ? Counted / (Second - CountedFrom) : Rate;
		Counted = 0;
		CountedFrom = Second;
	}
	if (UDHUserSettings::Get()->bCount && Rate > 0.0)
	{
		const FString Text = FString::Printf(TEXT("%.0f fps  %.1f ms"), Rate, 1000.0 / Rate);
		float Wide, High;
		GetTextSize(Text, Wide, High, GEngine->GetSmallFont(), 1.4f * Unit());
		DrawText(Text, FLinearColor(1.0f, 1.0f, 1.0f, 0.8f), Canvas->ClipX - Wide - 12.0f * Unit(), 8.0f * Unit(), GEngine->GetSmallFont(), 1.4f * Unit());
	}
}

void ADHHud::DrawHUD()
{
	Super::DrawHUD();
	const ADHCar* Car = Cast<ADHCar>(GetOwningPawn());
	const ADHGameMode* Mode = GetWorld()->GetAuthGameMode<ADHGameMode>();
	if (!Car || !Canvas || !Mode || Mode->MenuIsUp())
	{
		return;
	}
	const FDHCarStatus Now = Car->Status();
	if (Mode->Items())
	{
		DrawItems(*Mode);
	}
	DrawDial(Now);
	DrawCount();
	FString Text, Health;
	if (Mode->InDerby())
	{
		Health = FString::Printf(TEXT("Engine %.0f%%"), Now.Engine * 100.0);
	}
	else if (Mode->Laps() == 0)
	{
		Text += FString::Printf(TEXT("Lap %d   %.1f s"), Now.Laps + 1, Now.CurrentLap);
	}
	else if (Now.Laps < Mode->Laps())
	{
		Text += FString::Printf(TEXT("Lap %d of %d   %.1f s"), Now.Laps + 1, Mode->Laps(), Now.CurrentLap);
	}
	else
	{
		Text += TEXT("Finished");
	}
	if (Now.Laps > 0 && !Mode->InDerby())
	{
		Text += FString::Printf(TEXT("   last %.2f s"), Now.LastLap);
	}
	if (Now.Engine < 0.995 && !Mode->InDerby())
	{
		Health = FString::Printf(TEXT("   engine %.0f%%"), Now.Engine * 100.0);
	}
	// The table of results says all that, and the line below it needs the room.
	const bool bResults = !Mode->InDerby() && Mode->Laps() > 0 && (Now.Laps >= Mode->Laps() || Mode->RoundOver());
	if (!bResults)
	{
		const float Down = Canvas->ClipY - 74.0f * Unit();
		float Wide = 0.0f, High = 0.0f;
		GetTextSize(Text, Wide, High, GEngine->GetLargeFont(), 1.6f * Unit());
		DrawText(Text, FLinearColor::White, Beside * Unit(), Down, GEngine->GetLargeFont(), 1.6f * Unit());
		DrawText(Health, Lit(Now.Engine), Beside * Unit() + Wide, Down, GEngine->GetLargeFont(), 1.6f * Unit());
	}

	if (Mode->Online())
	{
		DrawOthers(*Car, *Mode);
	}
	if (Mode->OnTheHill())
	{
		DrawHill(*Car, *Mode);
	}
	else if (Mode->InDerby())
	{
		DrawDerby(*Car, *Mode);
	}
	else if (Mode->Laps() > 0)
	{
		DrawRace(*Car, *Mode);
	}
	else if (Now.Engine <= 0.0)
	{
		Announce(TEXT("Engine's dead: ") + DHControls::Hint(EDHAction::Reset) + TEXT(" for a repaired car"), Alarm, 0.3f, 2.5f);
	}
	if (Mode->Trying() && GetWorld()->GetTimeSeconds() < 14.0)
	{
		Announce(DHControls::OnGamepad() ? FString::Printf(TEXT("A test drive: %s for the way back to the drawing board"), DHControls::BreakButton()) : FString(TEXT("A test drive: F5 for the drawing board")), FLinearColor::White, 0.2f, 1.8f);
	}
	if (Now.bWaiting)
	{
		Announce(Mode->Waiting(), Amber, 0.28f, 3.0f);
	}
	else if (Now.HeldFor > 0.0)
	{
		Announce(FString::FromInt(FMath::CeilToInt(Now.HeldFor)), Amber, 0.28f, 7.0f);
	}
	else if (Now.Laps == 0 && Now.CurrentLap < 1.0)
	{
		Announce(TEXT("GO"), Amber, 0.28f, 7.0f);
	}
	else if (Now.bAstray && !Mode->OnTheHill() && !Mode->InDerby())
	{
		Announce(TEXT("Straight on at the crossing! ") + DHControls::Hint(EDHAction::Reset) + TEXT(" puts you back"), Alarm, 0.3f, 2.5f);
	}
}
