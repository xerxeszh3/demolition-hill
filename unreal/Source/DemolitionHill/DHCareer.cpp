// SPDX-License-Identifier: GPL-3.0-or-later
// Career mode on the screen: the board of events, the garage and the cars for
// sale, and an event from its start to the prize. The rules are in
// dh/port/career.hpp.
#include "DHGameMode.h"

#include <algorithm>

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "dh/port/career.hpp"

#include "DHBodywork.h"
#include "DHCar.h"
#include "DHMenu.h"
#include "DHSettings.h"
#include "DHShowroom.h"
#include "DemolitionHill.h"

using dh::port::Career;
using dh::port::CareerCar;
using dh::port::CareerEvent;
using dh::port::Contest;
using dh::port::Job;
using dh::port::Tyres;

namespace
{
	FString Text(const std::string& Of) { return UTF8_TO_TCHAR(Of.c_str()); }
	FString Dollars(int32 Amount) { return Text(Career::dollars(Amount)); }

	FDHMenuRow Press(const FString& Name, const FString& Note, TFunction<void()> Go, const FString& Value = FString())
	{
		FDHMenuRow Row;
		Row.Name = Name;
		Row.Note = Note;
		Row.Go = MoveTemp(Go);
		if (!Value.IsEmpty())
		{
			Row.Value = [Value] { return Value; };
		}
		return Row;
	}

	const TCHAR* ContestName(Contest Which)
	{
		const TCHAR* const Names[] = {TEXT("King of the hill"), TEXT("Race"), TEXT("Figure 8"), TEXT("Demo derby"), TEXT("Road course")};
		return Names[int32(Which)];
	}

	FString CarName(const CareerCar& It)
	{
		return UTF8_TO_TCHAR(dh::port::car_setup(It.style).name);
	}

	int32 Percent(const CareerCar& It, Job What)
	{
		return FMath::RoundToInt32(Career::condition(It, What) * 100.0);
	}

	FString Shape(const CareerCar& It)
	{
		return FString::Printf(TEXT("Engine %d%%, radiator %d%%, body %d%%, wheels %d%%."), Percent(It, Job::Engine), Percent(It, Job::Radiator), Percent(It, Job::Body), Percent(It, Job::Wheels));
	}

	FString TyresName(Tyres Of) { return UTF8_TO_TCHAR(dh::port::tyre_set(Of).name); }

	/** How theirs suit an event, and what would be better. */
	FString TyreAdvice(const Career& It, const CareerEvent& For)
	{
		const Tyres Best = Career::best_for(For);
		if (Best == It.fitted)
		{
			return TEXT(" You're on the right tyres for it.");
		}
		const auto Gain = [&For](Tyres Of) { return dh::port::tyre_gain(Of, Career::paving(For), Career::raining(For)); };
		return FString::Printf(TEXT(" %s would give you %d%% more grip%s."), *TyresName(Best), FMath::RoundToInt32((Gain(Best) / Gain(It.fitted) - 1.0) * 100.0), It.has(Best) ? TEXT(", and you have a set") : TEXT(""));
	}

	/** Clay, sunset, rain */
	FString Where(const CareerEvent& It)
	{
		const TCHAR* const Pavings[] = {TEXT("Clay"), TEXT("Asphalt"), TEXT("Snow")};
		return FString::Printf(TEXT("%s, %s, %s"), Pavings[It.paving], *FString(FDHChoices::TimeName(It.time)).ToLower(), *FString(FDHChoices::WeatherName(It.weather, It.paving)).ToLower());
	}
}

void ADHGameMode::KeepCareer()
{
	bKept = Session->KeepCareer();
}

void ADHGameMode::ShowMine()
{
	const Career& It = Session->Career();
	const CareerCar* Mine = It.car();
	if (const CareerCar* Seen = Mine ? Mine : It.lot.empty() ? nullptr : &It.lot.front())
	{
		Showroom->Show(int32(Seen->style), FDHChoices::Paints()[Seen->paint].Color, Mine ? Session->Choices.Person : INDEX_NONE, Mine ? int32(It.fitted) : 0, Seen->wear);
	}
}

FDHMenuPage ADHGameMode::CareerPage()
{
	const Career& It = Session->Career();
	const dh::port::League& In = dh::port::league(It.in_league);
	FDHMenuPage Page;
	Page.Title = TEXT("CAREER");
	Page.Under = FString::Printf(TEXT("%s, %s   |   %s"), UTF8_TO_TCHAR(In.name), *(It.champion ? FString(TEXT("champion")) : FString::Printf(TEXT("%d of %d wins"), It.league_wins, In.wins)), *Dollars(It.money));
	if (!bKept)
	{
		Page.Text.Add(TEXT("#Your career can't be saved"));
		Page.Text.Add(TEXT("Is the disk full, or the game's Saved folder read-only? It goes on, but it won't be there next time."));
	}
	for (int32 i = 0; i < int32(It.news.size()); ++i)
	{
		Page.Text.Add((i == 0 ? TEXT("#") : TEXT("")) + Text(It.news[i]));
	}
	Page.Back = [this] {
		const FDHChoices& Now = Session->Choices;
		Showroom->Show(Now.Car, FDHChoices::Paints()[Now.Paint].Color, Now.Person, Now.Tyres);
		Menu->Show(MainPage(), 1);
	};
	Page.Rows.Add(Press(TEXT("Events"), TEXT("What's on this week. After every one there's a new week, with other events and other cars for sale."), [this] { Menu->Show(EventsPage()); }));
	const CareerCar* Mine = It.car();
	Page.Rows.Add(Press(TEXT("Garage"), Mine ? CarName(*Mine) + TEXT(". ") + Shape(*Mine) : FString(TEXT("It's empty.")), [this] { Menu->Show(GaragePage()); }, FString::Printf(TEXT("%d of %d"), int32(It.cars.size()), Career::kMostCars)));
	Page.Rows.Add(Press(TEXT("Cars for sale"), TEXT("Used, all of them. Have a look before you pay."), [this] { Menu->Show(LotPage()); }));
	const auto Sure = MakeShared<bool>(false);
	FDHMenuRow Over = Press(TEXT("Start over"), TEXT("Your cars and your money are gone, and it's back to the backyard."), [this, Sure] {
		if (!*Sure)
		{
			*Sure = true;
			return;
		}
		Session->Career().start_over();
		KeepCareer();
		ShowMine();
		Menu->Show(CareerPage());
	});
	Over.Value = [Sure] { return FString(*Sure ? TEXT("Sure? Press again") : TEXT("")); };
	Over.Look = [Sure] { *Sure = false; };
	Page.Rows.Add(Over);
	Page.Rows.Add(Press(TEXT("Back"), FString(), Page.Back));
	return Page;
}

FDHMenuPage ADHGameMode::EventsPage(const FString& Said)
{
	const Career& It = Session->Career();
	FDHMenuPage Page;
	Page.Title = TEXT("EVENTS");
	const CareerCar* Mine = It.car();
	Page.Under = !Said.IsEmpty() ? Said : FString::Printf(TEXT("%s   |   %s"), *Dollars(It.money), Mine ? *FString::Printf(TEXT("%s, engine %d%%"), *CarName(*Mine), Percent(*Mine, Job::Engine)) : TEXT("No car yet"));
	for (int32 i = 0; i < int32(It.events.size()); ++i)
	{
		const CareerEvent& Each = It.events[i];
		const dh::port::League& In = dh::port::league(Each.league);
		const int32 Fee = Career::fee(Each);
		FString Prizes = Dollars(Career::prize(Each, 1));
		for (int32 Place = 2; Career::prize(Each, Place) > 0; ++Place)
		{
			Prizes += TEXT(" / ") + Dollars(Career::prize(Each, Place));
		}
		const FString Laps = Each.laps > 0 ? FString::Printf(TEXT(" %d laps."), Each.laps) : FString();
		const FString Note = FString::Printf(TEXT("%s, against %d. %s.%s Prizes: %s.%s%s%s"), UTF8_TO_TCHAR(In.name), In.rivals, *Where(Each), *Laps, *Prizes,
			Each.league < It.in_league ? TEXT(" Below your league, so winning it won't get you further.") : TEXT(""),
			Mine && Mine->wear.health[dh::damage::kRadiator] == 0 ? TEXT(" Your radiator's gone: the engine will overheat.") : TEXT(""), Mine ? *TyreAdvice(It, Each) : TEXT(""));
		Page.Rows.Add(Press(ContestName(Each.contest), Note, [this, i] {
			Career& Now = Session->Career();
			const FString Hurdle = Text(Now.hurdle(Now.events[i]));
			CareerEvent Entered;
			if (!Now.enter(i, Entered))
			{
				Menu->Show(EventsPage(Hurdle), i);
				return;
			}
			KeepCareer();
			Session->Event = Entered;
			Session->bInMenu = false;
			Session->MenuRow = 0;
			LoadAgain(TEXT("Off to the event..."));
		}, FString::Printf(TEXT("%s, %s"), *Dollars(Career::prize(Each, 1)), Fee > 0 ? *(TEXT("fee ") + Dollars(Fee)) : TEXT("no fee"))));
	}
	Page.Back = [this] { Menu->Show(CareerPage(), 0); };
	Page.Rows.Add(Press(TEXT("Back"), FString(), Page.Back));
	return Page;
}

FDHMenuPage ADHGameMode::GaragePage(const FString& Said, bool bSure)
{
	const Career& It = Session->Career();
	FDHMenuPage Page;
	Page.Title = TEXT("GARAGE");
	Page.Under = Said.IsEmpty() ? Dollars(It.money) : FString::Printf(TEXT("%s   |   %s"), *Dollars(It.money), *Said);
	Page.Back = [this] { Menu->Show(CareerPage(), 1); };
	const CareerCar* Mine = It.car();
	if (!Mine)
	{
		Page.Text.Add(TEXT("#Nothing but an oil stain"));
		Page.Rows.Add(Press(TEXT("Cars for sale"), FString(), [this] { Menu->Show(LotPage()); }));
		Page.Rows.Add(Press(TEXT("Back"), FString(), Page.Back));
		return Page;
	}
	FDHMenuRow Which;
	Which.Name = TEXT("Car");
	Which.Note = FString::Printf(TEXT("The one you'll take to the next event. %.0f kg. %s"), dh::port::car_setup(Mine->style).mass, Career::runs(*Mine) ? TEXT("") : TEXT("Its engine won't get through the inspection."));
	Which.Value = [this] {
		const Career& Now = Session->Career();
		return Now.car() ? FString::Printf(TEXT("%s (%d of %d)"), *CarName(*Now.car()), Now.current + 1, int32(Now.cars.size())) : FString();
	};
	Which.Step = [this](int32 By) {
		Career& Now = Session->Career();
		const int32 Count = int32(Now.cars.size());
		Now.current = ((Now.current + By) % Count + Count) % Count;
		KeepCareer();
		ShowMine();
		Menu->Show(GaragePage(), 0);
	};
	Page.Rows.Add(Which);
	FDHMenuRow Coat;
	Coat.Name = TEXT("Paint");
	Coat.Note = TEXT("On the house. There are tins of it everywhere.");
	Coat.Value = [this] { return FString(Session->Career().car() ? FDHChoices::Paints()[Session->Career().car()->paint].Name : TEXT("")); };
	Coat.Step = [this](int32 By) {
		static_assert(Career::kPaints == 11);
		check(FDHChoices::Paints().Num() == Career::kPaints);
		Career& Now = Session->Career();
		int& Paint = Now.cars[Now.current].paint;
		Paint = (Paint + By + Career::kPaints) % Career::kPaints;
		KeepCareer();
		ShowMine();
	};
	Page.Rows.Add(Coat);
	const struct
	{
		Job What;
		const TCHAR* Name;
		const TCHAR* Note;
	} Jobs[] = {
		{Job::Engine, TEXT("Engine"), TEXT("A tired one pulls less, and a dead one ends your day. Under 15% you can't enter.")},
		{Job::Radiator, TEXT("Radiator"), TEXT("Once it's gone the engine cooks, and doesn't last.")},
		{Job::Body, TEXT("Body"), TEXT("Panels, lamps and windows. What's left of the crumple zones saves your engine.")},
		{Job::Wheels, TEXT("Wheels"), TEXT("Bent ones grip less, and pull to one side.")},
		{Job::Everything, TEXT("Everything"), TEXT("Good as new.")},
	};
	for (const auto& Each : Jobs)
	{
		const int32 Cost = Career::repair_cost(*Mine, Each.What);
		const int32 Row = Page.Rows.Num();
		FDHMenuRow Mend = Press(Each.Name, Each.Note, [this, What = Each.What, Cost, Row] {
			Career& Now = Session->Career();
			const bool bDone = Now.repair(Now.current, What);
			KeepCareer();
			ShowMine();
			Menu->Show(GaragePage(bDone ? FString::Printf(TEXT("Mended for %s"), *Dollars(Cost)) : Cost == 0 ? FString(TEXT("Nothing to mend there")) : FString(TEXT("You can't pay for that"))), Row);
		}, Cost == 0 ? FString(TEXT("Fine")) : Dollars(Cost));
		Mend.Bar = [Is = Career::condition(*Mine, Each.What)] { return Is; };
		Page.Rows.Add(Mend);
	}
	Page.Rows.Add(Press(ADHShowroom::TyresRow, TEXT("They fit every car you'll own, and they last."), [this] { Menu->Show(TyresPage(), int32(Session->Career().fitted)); }, TyresName(It.fitted)));
	const int32 Row = Page.Rows.Num();
	const int32 Worth = Career::resale(*Mine);
	Page.Rows.Add(Press(bSure ? TEXT("Sure? Press again") : TEXT("Sell it"), Mine->gift ? TEXT("It was a present. Nobody will give you anything for it, but it would make room.") : TEXT("The lot pays less than it asks."), [this, bSure, Row, Worth] {
		if (!bSure)
		{
			Menu->Show(GaragePage(FString(), true), Row);
			return;
		}
		Career& Now = Session->Career();
		Now.sell(Now.current);
		KeepCareer();
		ShowMine();
		Menu->Show(GaragePage(FString::Printf(TEXT("Sold for %s"), *Dollars(Worth))));
	}, Dollars(Worth)));
	Page.Rows.Add(Press(TEXT("Back"), FString(), Page.Back));
	return Page;
}

FDHMenuPage ADHGameMode::TyresPage(const FString& Said)
{
	const Career& It = Session->Career();
	FDHMenuPage Page;
	Page.Title = ADHShowroom::TyresTitle;
	Page.Under = Said.IsEmpty() ? Dollars(It.money) : FString::Printf(TEXT("%s   |   %s"), *Dollars(It.money), *Said);
	for (int32 i = 0; i < dh::port::kTyreSets; ++i)
	{
		const Tyres Set = static_cast<Tyres>(i);
		const dh::port::TyreSet& Each = dh::port::tyre_set(Set);
		FString Note = UTF8_TO_TCHAR(Each.about);
		if (i > 0)
		{
			Note += FString::Printf(TEXT(" Grip against the all-terrains: dry clay %s, wet clay %s, dry asphalt %s, wet asphalt %s, snow %s."), *FDHChoices::TyreGain(i, 0, 0), *FDHChoices::TyreGain(i, 0, 1), *FDHChoices::TyreGain(i, 1, 0), *FDHChoices::TyreGain(i, 1, 1), *FDHChoices::TyreGain(i, 2, 0));
		}
		FDHMenuRow Row = Press(TyresName(Set), Note, [this, Set, i] {
			Career& Now = Session->Career();
			const bool bHad = Now.has(Set);
			const bool bDone = bHad ? Now.fit(Set) : Now.buy_tyres(Set);
			KeepCareer();
			ShowMine();
			Menu->Show(TyresPage(!bDone ? TEXT("You can't pay for that") : bHad ? TEXT("They're on") : TEXT("They're yours, and on")), i);
		}, It.fitted == Set ? FString(TEXT("On the car")) : It.has(Set) ? FString(TEXT("Yours")) : Dollars(Each.price));
		Page.Rows.Add(Row);
	}
	Page.Back = [this] {
		ShowMine();
		Menu->Show(GaragePage(), 7);
	};
	Page.Rows.Add(Press(TEXT("Back"), FString(), Page.Back));
	return Page;
}

FDHMenuPage ADHGameMode::LotPage(const FString& Said)
{
	const Career& It = Session->Career();
	FDHMenuPage Page;
	Page.Title = TEXT("FOR SALE");
	Page.Under = Said.IsEmpty() ? Dollars(It.money) : FString::Printf(TEXT("%s   |   %s"), *Dollars(It.money), *Said);
	for (int32 i = 0; i < int32(It.lot.size()); ++i)
	{
		const CareerCar& Each = It.lot[i];
		const FString Note = FString::Printf(TEXT("%.0f kg. %s%s"), dh::port::car_setup(Each.style).mass, *Shape(Each), Each.gift ? TEXT(" Somebody wants it out of their yard, and you look as if you need it.") : TEXT(""));
		FDHMenuRow Row = Press(CarName(Each), Note, [this, i] {
			Career& Now = Session->Career();
			if (Now.buy(i))
			{
				KeepCareer();
				ShowMine();
				Menu->Show(GaragePage(TEXT("It's yours")));
			}
			else
			{
				Menu->Show(LotPage(int32(Now.cars.size()) >= Career::kMostCars ? TEXT("Your garage is full: sell one first") : TEXT("You can't pay for that")), i);
			}
		}, Each.gift ? FString(TEXT("Free")) : Dollars(Career::price(Each)));
		Row.Bar = [Is = Career::condition(Each, Job::Everything)] { return Is; };
		Row.Look = [this, i] {
			const Career& Now = Session->Career();
			if (i < int32(Now.lot.size()))
			{
				const CareerCar& Seen = Now.lot[i];
				Showroom->Show(int32(Seen.style), FDHChoices::Paints()[Seen.paint].Color, INDEX_NONE, 0, Seen.wear);
			}
		};
		Page.Rows.Add(Row);
	}
	Page.Back = [this] {
		ShowMine();
		Menu->Show(CareerPage(), 2);
	};
	Page.Rows.Add(Press(TEXT("Back"), FString(), Page.Back));
	return Page;
}

bool ADHGameMode::InCareer() const
{
	return bEvent && Session->Event.IsSet();
}

FString ADHGameMode::Stakes() const
{
	if (!Session->Event)
	{
		return FString();
	}
	const CareerEvent& It = *Session->Event;
	return FString::Printf(TEXT("%s, %s: %s for the winner"), UTF8_TO_TCHAR(dh::port::league(It.league).name), *FString(ContestName(It.contest)).ToLower(), *Dollars(Career::prize(It, 1)));
}

void ADHGameMode::RunCareer()
{
	if (bSettled || GetWorld()->GetTimeSeconds() < 1.0)
	{
		return;
	}
	const int32 Me = Field->Me;
	if (Trailer)
	{
		if (RoundOver())
		{
			Settle(Winner() == Car ? 1 : Second() == Car ? 2 : 0);
		}
	}
	else if (Field->bDerby)
	{
		const dh::port::DerbyRound Now = Derby();
		if (Me < int32(Now.cars().size()) && (Now.finished() || Now.out(Me)))
		{
			const std::vector<int> Order = Now.order();
			Settle(int32(std::find(Order.begin(), Order.end(), Me) - Order.begin()) + 1);
		}
	}
	else
	{
		bool bHome = false;
		int32 Place = 0;
		{
			FScopeLock Hold(&Field->Lock);
			bHome = Field->Race.home(Me);
			Place = bHome ? Field->Race.place(Me) : 0;
		}
		if (bHome || RoundOver() || Car->Status().Engine <= 0.0)
		{
			Settle(Place);
		}
	}
}

void ADHGameMode::Settle(int32 Place, bool bGaveUp)
{
	if (bSettled || !Session->Event || !Car)
	{
		return;
	}
	bSettled = true;
	Career& It = Session->Career();
	const int32 Before = It.in_league;
	It.settle(*Session->Event, Place, Car->Bodywork().State().worn(), bGaveUp);
	KeepCareer();
	Won_ = Text(It.news.front());
	if (It.in_league > Before)
	{
		Won_ += FString::Printf(TEXT(" Next: %s!"), UTF8_TO_TCHAR(dh::port::league(It.in_league).name));
	}
	UE_LOG(LogDemolitionHill, Display, TEXT("career: place %d. %s %s in hand"), Place, *Won_, *Dollars(It.money));
}

void ADHGameMode::LeaveEvent()
{
	// With a dead engine it isn't giving up.
	Settle(0, Car->Status().Engine > 0.0);
	Session->Event.Reset();
	Session->bInMenu = true;
	Session->bInGarage = true;
	Session->MenuRow = 0;
	LoadAgain(TEXT("Back to the garage..."));
}

/** -career: a league, some money, the best car on the lot and one event. */
void ADHGameMode::StartTestCareer(int32 Which)
{
	int32 In = 0;
	FParse::Value(FCommandLine::Get(), TEXT("-league="), In);
	Career& It = Session->Career();
	It.in_league = FMath::Clamp(In, 0, dh::port::kLeagues - 1);
	It.settle(CareerEvent(), 0, dh::port::Wear());  // a new week, there
	It.money = 5000;
	It.buy(int32(It.lot.size()) / 2);
	for (int32 i = 0; i < int32(It.events.size()); ++i)
	{
		CareerEvent Entered;
		if (int32(It.events[i].contest) == Which && It.enter(i, Entered))
		{
			Session->Event = Entered;
			break;
		}
	}
	UE_LOG(LogDemolitionHill, Display, TEXT("career: %s"), *Stakes());
}

void ADHGameMode::RunCareerTest()
{
	// The grid, the car from close by while it's going, and what came of it.
	const double Moments[] = {2.5, 12.0};
	const TCHAR* Names[] = {TEXT("grid.png"), TEXT("close.png")};
	Car->bSideCamera = Pictures == 1 && Elapsed > Moments[1] - 1.0;
	if (Pictures < UE_ARRAY_COUNT(Moments) && Elapsed > Moments[Pictures])
	{
		TakePicture(Names[Pictures++]);
	}
	const dh::port::Wear Now = Car->Bodywork().State().worn();
	if (Pictures == 1 && Rounds.IsEmpty())
	{
		// As it was bought.
		const bool bSame = Now.health == Session->Career().car()->wear.health || Now.marks.size() > Session->Career().car()->wear.marks.size();
		Rounds = Stakes() + TEXT("\n") + (bSame ? TEXT("") : TEXT("FAILED: it isn't the car from the garage\n"));
		for (int32 i = 0; i < Cars.Num(); ++i)
		{
			const dh::port::Wear Its = Cars[i]->Bodywork().State().worn();
			Rounds += FString::Printf(TEXT("  %s: engine %d%%, front %d%%, rear %d%%, %d marks\n"), *Cars[i]->Title, Its.health[dh::damage::kEngine], Its.health[dh::damage::kFront], Its.health[dh::damage::kRear], int32(Its.marks.size()));
		}
	}
	if (Elapsed > 14.0 && FParse::Param(FCommandLine::Get(), TEXT("leave")))
	{
		TestLaps = 0;
		FPlatformMisc::RequestExit(false);
		return;
	}
	if (Won == 0.0)
	{
		if (!bSettled && Elapsed < 420.0)
		{
			return;
		}
		Won = Elapsed;
		const Career& It = Session->Career();
		const Career Before = It;
		Career Again(1);
		const bool bSaves = Again.load(It.save()) && Again.save() == Before.save();
		const dh::port::Wear& Kept = It.car()->wear;
		Rounds += FString::Printf(TEXT("%s after %.1f s: %s %s in hand\n  engine %d%%, front %d%%, rear %d%%, %d marks, pieces lost %x\n"), bSettled ? TEXT("settled") : TEXT("FAILED: it's never settled"), Elapsed, *Won_, *Dollars(It.money),
			Kept.health[dh::damage::kEngine], Kept.health[dh::damage::kFront], Kept.health[dh::damage::kRear], int32(Kept.marks.size()), Kept.lost);
		Rounds += bSaves ? TEXT("") : TEXT("FAILED: it doesn't save\n");
	}
	else if (Restarted == 0.0 && Elapsed > Won + 1.5)
	{
		TakePicture(TEXT("results.png"));
		Restarted = Elapsed;
	}
	else if (Restarted > 0.0 && Elapsed > Restarted + 1.0)
	{
		Finish(Rounds);
	}
}
