// SPDX-License-Identifier: GPL-3.0-or-later
// -deck, with -test: what a player can do once they're on the trailer. The car
// is stood on the deck and driven with the same pedals a player has.
#include "DHGameMode.h"

#include "DHBodywork.h"
#include "DHCar.h"
#include "DHConvert.h"
#include "DHTrailer.h"
#include "DemolitionHill.h"

namespace
{
	constexpr double Stay = 99.0;
	constexpr double Hard = 9.0;  // aim: all the way over
	struct FMove
	{
		const TCHAR* What;
		double For;  // s
		double Throttle, Brake;
		double Board = Stay;       // m ahead of the middle of the deck to stand on first
		double Rolling = 0.0;      // m/s it does then
		double BoardOther = Stay;  // the same for the first bot
		double Aim = 0.0;          // m to the right of the middle of the deck to steer for
		const TCHAR* Picture = nullptr;
	};
	const FMove Moves[] = {
		{TEXT("roll on and brake"), 3.0, 0.0, 1.0, -2.0, 2.0},
		{TEXT("let go"), 0.5, 0.0, 0.0},
		{TEXT("forward"), 1.0, 0.5, 0.0},
		{TEXT("brake"), 1.5, 0.0, 1.0},
		{TEXT("let go"), 0.3, 0.0, 0.0},
		{TEXT("back"), 1.5, 0.0, 1.0},
		{TEXT("flat out to the front"), 4.0, 1.0, 0.0, 0.0, 0.0, Stay, 0.0, TEXT("front.png")},
		{TEXT("let go"), 0.3, 0.0, 0.0},
		{TEXT("back again"), 2.0, 0.0, 1.0},
		{TEXT("up the ramp, flat out"), 4.0, 1.0, 0.0, -15.0, 2.0},
		{TEXT("brake"), 1.0, 0.0, 1.0},
		{TEXT("let go"), 0.3, 0.0, 0.0},
		{TEXT("back"), 1.5, 0.0, 1.0},
		{TEXT("shove the one ahead"), 2.0, 1.0, 0.0, -3.2, 0.0, 2.2},
		{TEXT("wheel over"), 6.0, 1.0, 0.0, Stay, 0.0, Stay, Hard, TEXT("shove.png")},
		{TEXT("brake"), 2.0, 0.0, 1.0},
		{TEXT("up behind another"), 2.0, 1.0, 0.0, -3.2, 0.0, 2.4},
		{TEXT("wheel over"), 6.0, 1.0, 0.0, Stay, 0.0, Stay, -Hard, TEXT("shove2.png")},
		{TEXT("brake"), 2.0, 0.0, 1.0},
	};
	constexpr int32 Stopped = 0, BackedUp = 5, Front = 6, OutAgain = 8, Climbed = 9;  // of the moves
	constexpr double Start = 9.0;  // s, once the truck is rolling
}

void ADHGameMode::RunDeckTest()
{
	const FTransform Deck = Trailer->GetActorTransform();
	const auto On = [&Deck](const ADHCar* Each) { return Deck.InverseTransformPosition(Each->GetActorLocation()) * 0.01; };
	if (Elapsed < Start)
	{
		return;
	}
	const FDHCarStatus Now = Car->Status();
	const FVector At = On(Car);
	const dh::port::OvalTrack Oval;
	const double Along = Oval.coords(DHConvert::Position(Deck.GetLocation())).along;
	const bool bStraight = Oval.distance_to_turn(Along) > 45.0 && Oval.distance_to_turn(Along) < 92.0;
	const bool bShoving = DeckMove >= 0 && FMath::Abs(Moves[DeckMove].Aim) == Hard;
	const bool bShovedOff = bShoving && Cars.Num() > 1 && !Cars[1]->Status().bAboard;
	if (DeckMove < 0 || bShovedOff || Elapsed > DeckFrom + Moves[DeckMove].For)
	{
		if (DeckMove >= 0 && DeckMove != DeckTold)
		{
			DeckTold = DeckMove;
			Rounds += FString::Printf(TEXT("%-21s %4.1f s from %6.2f to %6.2f m ahead, %5.2f to the right, %4.1f m/s, gear %d%s"), Moves[DeckMove].What, Elapsed - DeckFrom, DeckAt.X, At.X, At.Y, Now.Speed, Now.Gear,
				Now.bAboard ? TEXT("") : TEXT(", off"));
			if (Cars.Num() > 1 && FMath::Abs(On(Cars[1]).X) < 14.0)
			{
				Rounds += FString::Printf(TEXT("; the other at %.2f ahead, %.2f to the right%s"), On(Cars[1]).X, On(Cars[1]).Y, Cars[1]->Status().bAboard ? TEXT("") : TEXT(", off"));
			}
			Rounds += TEXT("\n");
			const double Moved = At.X - DeckAt.X;
			const bool bGood = bShoving ? bShovedOff
				: DeckMove == Stopped ? FMath::Abs(Now.Speed) < 0.3 && Now.Gear > 0
				: DeckMove == BackedUp ? Moved < -0.5
				: DeckMove == OutAgain ? Moved < -1.0
				: DeckMove == Front || DeckMove == Climbed ? At.X > 2.5 && At.X < 4.0
				: true;
			if (!bGood || (!bShoving && !Now.bAboard))
			{
				Rounds += TEXT("  FAILED: that isn't how it should go\n");
			}
			if (Moves[DeckMove].Picture)
			{
				TakePicture(Moves[DeckMove].Picture);
			}
			UE_LOG(LogDemolitionHill, Display, TEXT("deck: %s done"), Moves[DeckMove].What);
		}
		if (DeckMove + 1 < UE_ARRAY_COUNT(Moves) && Moves[DeckMove + 1].Board != Stay && !bStraight)
		{
			return;  // on the straight only
		}
		if (++DeckMove == UE_ARRAY_COUNT(Moves))
		{
			Finish(Rounds);
			return;
		}
		const FMove& Next = Moves[DeckMove];
		DeckFrom = Elapsed;
		DeckAt = Next.Board != Stay ? FVector(Next.Board, 0.0, 0.0) : At;
		if (Next.Board != Stay)
		{
			Car->Board(Next.Board, Next.Rolling);
		}
		if (Next.BoardOther != Stay && Cars.Num() > 1)
		{
			Cars[1]->Board(Next.BoardOther);
		}
	}
	const FMove& Move = Moves[DeckMove];
	const FVector Ahead = Deck.InverseTransformVectorNoScale(Car->GetActorForwardVector());
	dh::vehicle::DriverInput Keys;
	Keys.throttle = Move.Throttle;
	Keys.brake = Move.Brake;
	// Like somebody who keeps an eye on the deck.
	const double Off = FMath::Atan2(Move.Aim - At.Y, 5.0) - FMath::Atan2(Ahead.Y, Ahead.X);
	Keys.steer = FMath::Abs(Move.Aim) == Hard ? FMath::Sign(Move.Aim) : Move.Throttle > 0.0 ? FMath::Clamp(Off * 2.0, -1.0, 1.0) : 0.0;
	Car->Steer(Keys);
}
