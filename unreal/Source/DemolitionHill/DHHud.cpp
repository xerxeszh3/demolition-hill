// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHHud.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"

#include "DHCar.h"
#include "DHGameMode.h"

namespace
{
	const FLinearColor Amber(1.0f, 0.75f, 0.2f);
	const FLinearColor Alarm(1.0f, 0.35f, 0.15f);

	/** 1:23.45 */
	FString Clock(double Seconds)
	{
		const int32 Hundredths = FMath::RoundToInt32(Seconds * 100.0);
		return Hundredths < 6000 ? FString::Printf(TEXT("%d.%02d"), Hundredths / 100, Hundredths % 100)
			: FString::Printf(TEXT("%d:%02d.%02d"), Hundredths / 6000, Hundredths / 100 % 60, Hundredths % 100);
	}
	FString Nth(int32 Place)
	{
		const int32 Last = Place % 100 / 10 == 1 ? 0 : Place % 10;
		return FString::Printf(TEXT("%d%s"), Place, Last == 1 ? TEXT("st") : Last == 2 ? TEXT("nd") : Last == 3 ? TEXT("rd") : TEXT("th"));
	}
}

float ADHHud::Unit() const
{
	return Canvas->ClipY / 1080.0f;
}

void ADHHud::Announce(const FString& Text, const FLinearColor& Color, float Down, float Scale)
{
	float Wide = 0.0f, High = 0.0f;
	Scale *= Unit();
	GetTextSize(Text, Wide, High, GEngine->GetLargeFont(), Scale);
	DrawText(Text, Color, (Canvas->ClipX - Wide) * 0.5f, Canvas->ClipY * Down, GEngine->GetLargeFont(), Scale);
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
		Announce(Mode.IsGuest() ? TEXT("The host starts the next round") : TEXT("Enter for another round"), FLinearColor::White, 0.41f, 2.0f);
		Announce(Mode.Score(), Amber, 0.47f, 2.0f);
		return;
	}
	if (Mine.Engine <= 0.0)
	{
		Announce(Mode.Online() ? TEXT("Engine's dead: you're out until the next round") : TEXT("Engine's dead: Enter for another round"), Alarm, 0.3f, 2.5f);
	}
	else if (Mode.RestartArmed() > 0.0f)
	{
		Announce(TEXT("Enter again to start over"), FLinearColor::White, 0.3f, 2.0f);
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
		DrawText(TEXT("Brake to stay put. Stopped, press it again to back up. Foot down against somebody, wheel over: that shoves them off"), FLinearColor::White, 40.0f * One, 88.0f * One, GEngine->GetLargeFont(), 1.2f * One);
	}
}

void ADHHud::DrawResults(const std::vector<dh::port::Standing>& All, const ADHCar& Car, const ADHGameMode& Mode)
{
	const float One = Unit();
	const float Row = 38.0f * One;
	const float Wide = 900.0f * One;
	const float Left = (Canvas->ClipX - Wide) * 0.5f;
	const float First = Canvas->ClipY * 0.25f;
	UFont* Font = GEngine->GetLargeFont();
	const float Size = 1.5f * One;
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
		Announce(!Mode.Online() ? FString(TEXT("Enter for another race, Esc for the menu"))
			: !Mode.RoundOver() ? FString(TEXT("Some are still on their way"))
			: (Mode.IsGuest() ? TEXT("The host starts the next race    ") : TEXT("Enter for another race    ")) + Mode.Score(), FLinearColor::White, 0.93f, 1.8f);
		return;
	}
	if (!bAlone)
	{
		DrawText(FString::Printf(TEXT("%d / %d"), Place, int32(All.size())), FLinearColor::White, 40.0f * Unit(), 40.0f * Unit(), GEngine->GetLargeFont(), 3.0f * Unit());
	}
	if (Mine.Engine <= 0.0)
	{
		Announce(Mode.Online() ? TEXT("Engine's dead: R for a repaired car") : TEXT("Engine's dead: R for a repaired car, Enter for another race"), Alarm, 0.3f, 2.5f);
	}
	else if (Mode.RestartArmed() > 0.0f)
	{
		Announce(TEXT("Enter again to start over"), FLinearColor::White, 0.3f, 2.0f);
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
	const FString Gear = Now.Gear < 0 ? TEXT("R") : FString::FromInt(Now.Gear);
	FString Text = FString::Printf(TEXT("%.0f km/h   %s   %.0f rpm\n"), FMath::Abs(Now.Speed) * 3.6, *Gear, Now.Rpm);
	if (Mode->Laps() == 0)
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
	if (Now.Laps > 0)
	{
		Text += FString::Printf(TEXT("   last %.2f s"), Now.LastLap);
	}
	if (Now.Engine < 0.995)
	{
		Text += FString::Printf(TEXT("   engine %.0f%%"), Now.Engine * 100.0);
	}
	DrawText(Text, FLinearColor::White, 40.0f * Unit(), Canvas->ClipY - 110.0f * Unit(), GEngine->GetLargeFont(), 1.6f * Unit());

	if (Mode->Online())
	{
		DrawOthers(*Car, *Mode);
	}
	if (Mode->OnTheHill())
	{
		DrawHill(*Car, *Mode);
	}
	else if (Mode->Laps() > 0)
	{
		DrawRace(*Car, *Mode);
	}
	else if (Now.Engine <= 0.0)
	{
		Announce(TEXT("Engine's dead: R for a repaired car"), Alarm, 0.3f, 2.5f);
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
	else if (Now.bAstray && !Mode->OnTheHill())
	{
		Announce(TEXT("Straight on at the crossing! R puts you back"), Alarm, 0.3f, 2.5f);
	}
}
