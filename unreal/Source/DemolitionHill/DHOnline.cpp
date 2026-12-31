// SPDX-License-Identifier: GPL-3.0-or-later
// A round that others take part in from their own PCs.
#include "DHGameMode.h"

#include <algorithm>

#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "DHArcade.h"
#include "DHBodywork.h"

#include "dh/port/mods.hpp"
#include "DHCar.h"
#include "DHMenu.h"
#include "DHMods.h"
#include "DHNet.h"
#include "DHSettings.h"
#include "DHTrack.h"
#include "DHTrailer.h"
#include "DemolitionHill.h"

namespace
{
	constexpr double WaitForOthers = 40.0;  // s
	constexpr double ResetRest = 2.0;       // s
	constexpr double Quiet = 1.0;           // s
	constexpr double RutsEvery = 0.1;       // s
	constexpr int32 RutsAtOnce = 3;         // pieces of the ground, unless they come to more than...
	constexpr size_t RutBytes = 600;
}

FDHNet& ADHGameMode::Net() const
{
	return *Session->Net;
}

bool ADHGameMode::Online() const
{
	return !Session->bInMenu && Net().Round.has_value();
}

bool ADHGameMode::IsGuest() const
{
	return Net().Visiting() != nullptr;
}

dh::port::Look ADHGameMode::MyLook() const
{
	return Session->Choices.Seen();
}

dh::port::Plan ADHGameMode::MyPlan() const
{
	const FDHChoices& It = Session->Choices;
	return {It.Hill(), It.Time, It.Paving, It.RaceLaps(), It.Bots, It.Eight(), It.Derby(), It.Weather, It.Road(), It.County(), It.Arcade(), Session->On()};
}

/** Host: puts a round together from whoever is here, and tells them. */
void ADHGameMode::StartTogether()
{
	dh::port::HostSession* Host = Net().Hosting();
	dh::port::RoundConfig Round;
	Round.plan = MyPlan();
	Round.seed = uint32(FMath::Rand()) + 1u;
	const auto Coat = [](const FLinearColor& C) { return std::array<double, 3>{C.R, C.G, C.B}; };
	std::vector<int> Taken;  // people
	for (const dh::port::Player& Each : Host->players())
	{
		const int32 Paint = FMath::Clamp(Each.look.paint, 0, FDHChoices::Paints().Num() - 1);
		Round.cars.push_back({Each.id, Each.name, Each.look.style, Coat(FDHChoices::Paints()[Paint].Color), Each.look.person, Each.look.tyres, Each.look.outfit});
		Taken.push_back(Each.look.person);
	}
	const int32 People = int32(Round.cars.size());
	const double FirstHue = FMath::FRandRange(0.0, 360.0);
	const dh::vehicle::Paving Paving = static_cast<dh::vehicle::Paving>(Round.plan.paving);
	const std::vector<dh::port::Tyres> Fitted = dh::port::crowd_tyres(dh::port::kMostCars, dh::port::kRightTyres, Paving, dh::port::rains(static_cast<dh::port::Weather>(Round.plan.weather), Paving), Round.seed);
	const std::vector<int> Crowd = dh::port::crowd(FMath::Max(dh::port::kMostCars - People, 0), Taken, Round.plan.hill ? dh::port::truck_driver(Taken) : INDEX_NONE, Round.seed);
	FRandomStream Fancy(int32(Round.seed) ^ 0x5eed);
	const DHMods::FWardrobe Wardrobe(true);
	for (int32 i = People; i < FMath::Min(People + Round.plan.bots, dh::port::kMostCars); ++i)
	{
		const int32 Style = FMath::RandRange(0, int32(dh::port::BodyStyle::Count) - 1);
		const FLinearColor Color = FLinearColor(float(FMath::Fmod(FirstHue + i * 137.5, 360.0)), FMath::FRandRange(0.5f, 0.9f), FMath::FRandRange(0.08f, 0.45f)).HSVToLinearRGB();
		const dh::port::GearSet Gear = Wardrobe.AnyGear(Fancy);
		const int32 Its = Wardrobe.AnyCar(Fancy, Style);
		const int32 Job = Wardrobe.AnyJob(Fancy);
		const int32 Number = Fancy.RandRange(1, FDHChoices::MostNumber);
		// The number after it has to fit too.
		FString Stem = UTF8_TO_TCHAR(dh::port::car_setup(static_cast<dh::port::BodyStyle>(Its)).name);
		const auto Name = [&Stem, i] { return std::string(TCHAR_TO_UTF8(*FString::Printf(TEXT("%s %d"), *Stem, i))); };
		while (!Stem.IsEmpty() && dh::port::clean_name(Name()) != Name())
		{
			Stem.LeftChopInline(1);
		}
		Round.cars.push_back({-1, Name(), int(dh::port::built_on(static_cast<dh::port::BodyStyle>(Its))), Coat(Color), Crowd[i - People], int(Fitted[i]), dh::port::outfit_of(Its, Job, Gear, Number)});
	}
	Net().Round = Host->start(Round);
	Session->bInMenu = false;
	LoadAgain(TEXT("Loading..."));
}

void ADHGameMode::BackToLobby()
{
	if (dh::port::HostSession* Host = Net().Hosting())
	{
		Host->back_to_lobby();
	}
	Net().Round.reset();
	Session->bInMenu = true;
	Session->MenuRow = 0;
	LoadAgain(TEXT("Back to the lobby..."));
}

void ADHGameMode::LeaveTogether()
{
	Net().Leave();
	const bool bInMenu = Session->bInMenu;
	Session->bInMenu = true;
	Session->MenuRow = 0;
	if (bInMenu && Menu)
	{
		OpenMenu(TogetherPage());
	}
	else
	{
		LoadAgain(TEXT("Loading..."));
	}
}

/** Before the cars are there: who has the say. */
void ADHGameMode::SetUpOnline()
{
	const dh::port::RoundConfig& Round = *Net().Round;
	Field->bShared = true;
	Field->bGuest = IsGuest();
	Field->Me = Net().MyCar();
	Field->Humans = int32(std::count_if(Round.cars.begin(), Round.cars.end(), [](const dh::port::RoundCar& C) { return C.player >= 0; }));
	Field->bWaiting = true;
	Field->Go = FDHField::Never;
	Remotes.SetNum(int32(Round.cars.size()));
	Placings = false;
	WaitedFrom = FPlatformTime::Seconds();
	if (Field->bGuest)
	{
		Field->bNewRound = false;
		Centers.clear();
		for (const dh::port::RoundCar& Each : Round.cars)
		{
			dh::port::CarSetup Its = dh::port::car_setup(static_cast<dh::port::BodyStyle>(dh::port::style_in(Each.outfit, Each.style)));
			dh::port::bolt_on(Its, dh::port::gear_in(Each.outfit));
			Centers.push_back(Its.center_of_mass);
		}
		if (Round.plan.hill)
		{
			Centers.push_back(dh::port::truck_setup(static_cast<dh::vehicle::Paving>(Round.plan.paving)).center_of_mass);
			Centers.push_back(dh::port::trailer_setup().center_of_mass);
		}
		Field->View = dh::port::GuestView(Field->Me, int(Round.cars.size()), Centers);
	}
}

/** Every frame, in the menu and out of it. */
void ADHGameMode::RunOnline()
{
	Net().Tick();
	if (TestLaps > 0 && Session->bInMenu && !Net().Online() && !Net().Trouble.IsEmpty())
	{
		Finish(TEXT("FAILED: ") + Net().Trouble + TEXT("\n"));
		return;
	}
	if (dh::port::GuestSession* Guest = Net().Visiting())
	{
		if (Guest->in() && !Net().Code().IsEmpty() && !Session->Choices.Address.IsEmpty())
		{
			Session->Choices.Address.Reset();  // the next lobby has another code
			Session->Remember();
		}
		if (Guest->over())
		{
			Net().Trouble = Net().Why();
			if (TestLaps > 0)
			{
				FinishGuestTest();
				return;
			}
			if (FramesToLoad == 0)
			{
				LeaveTogether();
			}
			return;
		}
		if (std::optional<dh::port::RoundConfig> Round = Guest->take_start())
		{
			Net().Round = MoveTemp(Round);
			Session->bInMenu = false;
			LoadAgain(TEXT("Loading..."));
			return;
		}
		if (Guest->take_end() && !Session->bInMenu)
		{
			BackToLobby();
			return;
		}
	}
	if (Online() && FramesToLoad == 0)
	{
		if (IsGuest())
		{
			RunGuest();
		}
		else
		{
			RunHost();
		}
		Net().Flush();
	}
}

void ADHGameMode::RunHost()
{
	dh::port::HostSession& Host = *Net().Hosting();
	const dh::port::RoundConfig& Round = *Net().Round;
	const double Now = FPlatformTime::Seconds();

	const int32 StillLoading = Awaited.Num();
	Awaited.Reset();
	for (const int Id : Host.loading())
	{
		if (const dh::port::Player* Late = Host.player(Id))
		{
			Awaited.Add(UTF8_TO_TCHAR(Late->name.c_str()));
		}
	}
	if (Earth && Awaited.Num() < StillLoading)
	{
		// Whoever has just come in heard nothing of the ground until now.
		FScopeLock Hold(&Earth->Lock);
		Earth->Map.tell_anew();
	}
	if (Field->bWaiting && (Awaited.IsEmpty() || Now - WaitedFrom > WaitForOthers))
	{
		Field->bWaiting = false;
	}

	for (const dh::port::HostSession::Input& Each : Host.take_inputs())
	{
		dh::port::InputNews News;
		const int32 Index = Round.car_of(Each.player);
		if (!Cars.IsValidIndex(Index) || !dh::port::decode_input(Each.data, News) || News.round != Round.number)
		{
			continue;
		}
		FRemote& It = Remotes[Index];
		if (It.HeardAt > 0.0 && !dh::port::newer(News.number, It.Number))
		{
			continue;
		}
		It.Number = News.number;
		It.HeardAt = Now;
		Cars[Index]->Steer(News.input, News.horn, News.help);
		if (News.resets != It.Resets && Now - It.ResetAt > ResetRest)
		{
			It.Resets = News.resets;
			It.ResetAt = Now;
			Cars[Index]->PutBack();
		}
		if (News.uses != It.Uses)
		{
			It.Uses = News.uses;
			Cars[Index]->UseItem(News.back);
		}
	}
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		if (Round.cars[i].player > 0 && Now - Remotes[i].HeardAt > dh::port::kInputStale)
		{
			Cars[i]->Steer({});
		}
	}

	FDHField::FShot Shot;
	if (Field->TakeShot(Shot))
	{
		dh::port::Snapshot Out;
		Out.round = Round.number;
		Out.tick = uint32(Shot.Tick);
		Out.go = Shot.Go == FDHField::Never ? dh::port::kNotYet : uint32(FMath::Max(Shot.Go, int64(0)));
		Out.bodies = MoveTemp(Shot.Bodies);
		Out.cars.resize(size_t(Cars.Num()));
		++Shots;
		{
			FScopeLock Hold(&Field->Lock);
			Out.finished = Trailer ? Field->Round.finished() : Field->bDerby ? Field->Derby.finished() : Field->Race.finished();
			Out.flagged = !Trailer && Field->Race.flagged();
			Out.hill.truck_laps = Field->Round.truck_laps();
			Out.hill.winner = Field->Round.winner();
			Out.hill.second = Field->Round.second();
			for (int32 i = 0; i < Cars.Num(); ++i)
			{
				Out.cars[i].hold = Field->Round.hold(i);
				Out.cars[i].holding = Field->Round.holding(i);
				Out.cars[i].lapped = Trailer && Field->Round.lapped(i);
				Out.cars[i].aboard = Field->Cars[i].aboard;
			}
			if (!Trailer && Shots % dh::port::kWearEvery == dh::port::kWearEvery / 2)
			{
				if (Field->bDerby)
				{
					Out.derby = Field->Derby.cars();
					Out.derby_time = Field->Derby.time();
				}
				else
				{
					Out.race = Field->Race.progress();
				}
			}
		}
		for (int32 i = 0; i < Cars.Num(); ++i)
		{
			const UDHBodywork& Its = Cars[i]->Bodywork();
			Out.cars[i].alive = Its.State().alive();
			Out.cars[i].repairs = Its.Repairs();
			Out.cars[i].resets = Shot.Resets[i];
			if (Shots % dh::port::kWearEvery == 0)
			{
				Out.health.push_back(Its.State().all_health());
			}
		}
		for (int32 i = 0; i < Cars.Num(); ++i)
		{
			const int Player = Round.cars[i].player;
			if (Player > 0 && Host.watching(Player))
			{
				Out.heard = Remotes[i].Number;
				Out.heard_ago = Now - Remotes[i].HeardAt;
				Host.show(Player, dh::port::encode_snapshot(Out), Now);
			}
		}
	}

	std::vector<dh::port::KnockNews> Knocks;
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		Cars[i]->TakeNews(Knocks, i);
	}
	if (Truck)
	{
		Truck->TakeNews(Knocks, Cars.Num());
	}
	for (const dh::port::Bytes& Each : dh::port::encode_knocks(Round.number, Knocks))
	{
		Host.tell(Each);
	}

	if (Earth && Now - ToldRutsAt > RutsEvery)
	{
		ToldRutsAt = Now;
		size_t Told = 0;
		for (int32 i = 0; i < RutsAtOnce && Told < RutBytes; ++i)
		{
			dh::port::Bytes News;
			{
				FScopeLock Hold(&Earth->Lock);
				News = Earth->Map.tell(Round.number);
			}
			if (News.empty())
			{
				break;
			}
			Told += News.size();
			Host.tell(News);
		}
	}

	if (RoundOver() && !Placings)
	{
		Placings = true;
		int32 First = INDEX_NONE, Second = INDEX_NONE;
		if (Trailer || Field->bDerby)
		{
			FScopeLock Hold(&Field->Lock);
			First = Trailer ? Field->Round.winner() : Field->Derby.winner();
			Second = Trailer ? Field->Round.second() : Field->Derby.second();
		}
		else
		{
			const std::vector<dh::port::Standing> All = Standings();
			First = !All.empty() && All[0].home ? All[0].car : INDEX_NONE;
			Second = All.size() > 1 && All[1].home ? All[1].car : INDEX_NONE;
		}
		if (Cars.IsValidIndex(First) && Round.cars[First].player >= 0)
		{
			Host.add_points(Round.cars[First].player, 2);
		}
		if (Cars.IsValidIndex(Second) && Round.cars[Second].player >= 0)
		{
			Host.add_points(Round.cars[Second].player, 1);
		}
	}
}

void ADHGameMode::RunGuest()
{
	dh::port::GuestSession& Guest = *Net().Visiting();
	const dh::port::RoundConfig& Round = *Net().Round;
	const double Now = FPlatformTime::Seconds();
	if (!bSaidReady)
	{
		// The first frame is over, so everything's loaded.
		bSaidReady = true;
		HeardAt = Now;
		Guest.ready(Round.number);
	}
	for (const dh::port::Bytes& Data : Guest.take_snapshots())
	{
		dh::port::Snapshot Shot;
		if (!dh::port::decode_snapshot(Data, Centers, int(Round.cars.size()), Shot) || Shot.round != Round.number || (bHeard && Shot.tick <= LastTick))
		{
			continue;
		}
		bHeard = true;
		LastTick = Shot.tick;
		HeardAt = Now;
		++Shots;
		if (InputNumber > 0)
		{
			Trip.heard(Shot.heard, Shot.heard_ago, Now);
		}
		for (int32 i = 0; i < Cars.Num(); ++i)
		{
			UDHBodywork& Its = Cars[i]->Outside();
			if (!Shot.health.empty())
			{
				Its.Tell(Shot.cars[i].repairs, Shot.health[i]);
			}
		}
		{
			FScopeLock Hold(&Field->Lock);
			if (Trailer)
			{
				Field->Round.tell(Shot.hill);
			}
			else if (Field->bDerby)
			{
				if (!Shot.derby.empty())
				{
					Field->Derby.tell(Shot.derby_time, Shot.derby);
				}
				// That it's over comes sooner than who's out.
				Field->Derby.tell(Shot.finished && Field->Derby.running() <= 1);
			}
			else
			{
				Field->Race.tell(Shot.flagged, Shot.finished);
				if (!Shot.race.empty())
				{
					Field->Race.tell(Shot.race);
				}
			}
		}
		Field->bWaiting = Shot.go == dh::port::kNotYet;
		Field->Hear(MoveTemp(Shot), Now, Trip.seconds());
	}
	for (const dh::port::Bytes& Data : Guest.take_news())
	{
		if (dh::port::is_arcade(Data))
		{
			std::vector<dh::port::ArcadeEvent> Heard;
			if (Field->Arcade.on() && dh::port::decode_arcade(Data, Round.number, Cars.Num(), Heard))
			{
				FScopeLock Hold(&Field->Lock);
				for (const dh::port::ArcadeEvent& Each : Heard)
				{
					Field->Arcade.hear(Each);
				}
			}
			continue;
		}
		if (dh::port::is_ruts(Data))
		{
			if (Earth)
			{
				FScopeLock Hold(&Earth->Lock);
				Earth->Map.hear(Data, Round.number);
			}
			continue;
		}
		std::vector<dh::port::KnockNews> Knocks;
		dh::port::decode_knocks(Data, Round.number, Cars.Num(), Knocks);
		for (const dh::port::KnockNews& Each : Knocks)
		{
			ADHCar* Hurt = Each.car < Cars.Num() ? Cars[Each.car] : Truck;
			if (Hurt)
			{
				Hurt->Outside().Tell(Each);
			}
		}
	}
	if (Now - SteeredAt >= dh::port::kInputEvery * 0.9)
	{
		SteeredAt = Now;
		dh::port::InputNews News;
		News.round = Round.number;
		News.number = ++InputNumber;
		News.input = Car->Steering();
		News.horn = Car->Honks();
		News.help = Car->HelpWanted();
		News.resets = Car->ResetsWanted();
		News.uses = Car->ItemsWanted();
		News.back = Car->WantedBack();
		Trip.sent(News.number, Now);
		Guest.steer(dh::port::encode_input(News), Now);
	}
}

FString ADHGameMode::Waiting() const
{
	if (!Online() || !Field->bWaiting)
	{
		return FString();
	}
	return Awaited.IsEmpty() ? FString(TEXT("Waiting for everybody to get here")) : TEXT("Waiting for ") + FString::Join(Awaited, TEXT(", "));
}

FString ADHGameMode::Line() const
{
	if (!Online() || !IsGuest())
	{
		return FString();
	}
	const double Silent = FPlatformTime::Seconds() - HeardAt;
	return Silent > Quiet ? FString::Printf(TEXT("Nothing from the host for %.0f s"), Silent) : FString::Printf(TEXT("%.0f ms%s"), Trip.seconds() * 1000.0, Net().Relayed() ? TEXT(", by relay") : TEXT(""));
}

FString ADHGameMode::Score() const
{
	FString All;
	if (Online())
	{
		for (const dh::port::Player& Each : IsGuest() ? Net().Visiting()->players() : Net().Hosting()->players())
		{
			All += FString::Printf(TEXT("%s%s %d"), All.IsEmpty() ? TEXT("") : TEXT("    "), UTF8_TO_TCHAR(Each.name.c_str()), Each.points);
		}
	}
	return All;
}

bool ADHGameMode::IsPlayer(int32 Index) const
{
	return Online() && Index < int32(Net().Round->cars.size()) && Net().Round->cars[Index].player >= 0;
}

/** Two copies of the game against each other: the host starts once enough have come. */
void ADHGameMode::RunOnlineTestMenu()
{
	int32 Seats = 2;
	FParse::Value(FCommandLine::Get(), TEXT("-seats="), Seats);
	if (const dh::port::HostSession* Host = Net().Hosting(); Host && FramesToLoad == 0 && int32(Host->players().size()) >= Seats)
	{
		StartTogether();
	}
}

/** A guest's: until the host goes. */
void ADHGameMode::RunGuestTest()
{
	if (TestGo == 0 && Field->Go != FDHField::Never)
	{
		TestGo = Field->Go;
	}
	const FDHField::FAim Aim = Field->Aim();
	const bool bOver = RoundOver();
	RidingFrames += Aim.bRiding ? 1 : 0;
	if (Elapsed > AimAt + 5.0)
	{
		AimAt = Elapsed;
		const int32 Count = Aim.Own.count - LastAim.Own.count;
		const double Each = 1.0 / FMath::Max(Count, 1);
		const dh::port::Vec3 Way = (Aim.Strayed - LastAim.Strayed) * Each;
		FString Near = TEXT("nobody");
		double Nearest = 8.0;
		const auto Look = [&](const AActor* Other, const FString& Name) {
			const double Away = Other && Other != Car ? FVector::Dist(Other->GetActorLocation(), Car->GetActorLocation()) * 0.01 : Nearest;
			if (Away < Nearest)
			{
				Nearest = Away;
				Near = FString::Printf(TEXT("%s %.1f m away"), *Name, Away);
			}
		};
		for (const ADHCar* Other : Cars)
		{
			Look(Other, Other->Title);
		}
		Look(Truck, TEXT("the truck"));
		Look(Trailer, TEXT("the trailer"));
		Timeline += FString::Printf(TEXT("  %.0f s: off by %.3f m (right %.2f, up %.2f, behind %.2f), %.0f mph, near %s\n"), Elapsed, (Aim.Own.sum - LastAim.Own.sum) * Each, Way.x, Way.y, Way.z, Car->GetVelocity().Size() * 0.0223694, *Near);
		LastAim = Aim;
	}
	if (bOver && !bWasOver)
	{
		FString How = TEXT("nobody won");
		if (Trailer || Field->bDerby)
		{
			How = Winner() ? Winner()->Title + TEXT(" won") : How;
		}
		else if (const std::vector<dh::port::Standing> All = Standings(); !All.empty() && All[0].home)
		{
			How = Cars[All[0].car]->Title + TEXT(" won");
		}
		Rounds += FString::Printf(TEXT("%.1f s: %s\n"), Elapsed, *How);
	}
	bWasOver = bOver;
	if (Items_)
	{
		// Whatever it finds it uses, every other time over its shoulder.
		const dh::port::Arcade::Car& Mine = Items_->Mine();
		if (Mine.uses < HadUses)
		{
			++ItemsGone;
		}
		HadUses = Mine.uses;
		if (Mine.uses > 0 && Mine.opening <= 0.0 && Elapsed > UseAt)
		{
			UseAt = Elapsed + 1.0;
			Car->UseItem(ItemsTried++ % 2 == 1);
		}
	}
	const double Moments[] = {4.0, 25.0, 60.0, 90.0};
	if (Pictures < UE_ARRAY_COUNT(Moments) && Elapsed > Moments[Pictures])
	{
		TakePicture(*FString::Printf(TEXT("guest%d.png"), Pictures++));
	}
}

void ADHGameMode::FinishGuestTest()
{
	const FDHField::FAim Aim = Field->Aim();
	FString Report = FString::Printf(TEXT("the host left after %.1f s: %s\n"), Elapsed, *Net().Trouble) + Rounds;
	if (!Net().Code().IsEmpty())
	{
		Report += FString::Printf(TEXT("joined by the code %s, %s\n"), *Net().Code(), Net().Relayed() ? TEXT("by relay") : TEXT("straight to the host"));
	}
	if (Items_)
	{
		Report += Items_->Tally() + FString::Printf(TEXT("asked to use %d things, %d gone\n"), ItemsTried, ItemsGone);
	}
	Report += FString::Printf(TEXT("%d snapshots, %.0f ms there and back\n"), Shots, Trip.seconds() * 1000.0);
	const auto When = [this](double Tick) { return (Tick - TestGo) / FDHField::StepsPerSecond; };
	Report += FString::Printf(TEXT("own car off by %.3f m, at worst %.2f (%.1f s after the start), over %d; lifted %.2f m; jumped %d times; rode for %d frames\n"), Aim.Own.mean(), Aim.Own.worst, When(Aim.Own.worst_at), Aim.Own.count, Aim.Lifted, Aim.Jumps, RidingFrames);
	Report += FString::Printf(TEXT("others off by %.3f m, at worst %.2f (%.1f s after the start)\n"), Aim.Others.mean(), Aim.Others.worst, When(Aim.Others.worst_at));
	Report += Timeline;
	for (const ADHCar* Each : Cars)
	{
		const FDHCarStatus Now = Each->Status();
		Report += FString::Printf(TEXT("  %s: engine %.0f%%, lost %d pieces, %d knocks, aboard %d times, %d laps\n"), *Each->Title, Now.Engine * 100.0, Each->Bodywork().PiecesLost(), Each->Bodywork().Hits(), Now.Boardings, Now.Laps);
	}
	Finish(Report);
}
