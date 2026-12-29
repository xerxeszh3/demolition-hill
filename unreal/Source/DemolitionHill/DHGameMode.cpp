// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHGameMode.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "DynamicRHI.h"
#include "Misc/CommandLine.h"
#include "RenderTimer.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#include "dh/port/land.hpp"
#include "dh/port/own_track.hpp"
#include "dh/port/road.hpp"

#include "DHArcade.h"
#include "DHBodywork.h"
#include "DHMods.h"
#include "DHCar.h"
#include "DHConvert.h"
#include "DHCrashes.h"
#include "DHDriver.h"
#include "DHFair.h"
#include "DHLand.h"
#include "DHHud.h"
#include "DHMenu.h"
#include "DHNet.h"
#include "DHPicture.h"
#include "DHSettings.h"
#include "DHShowroom.h"
#include "DHSound.h"
#include "DHSpray.h"
#include "DHSnowfall.h"
#include "DHTrack.h"
#include "DHTrackMap.h"
#include "DHTracks.h"
#include "DHTrailer.h"
#include "DemolitionHill.h"

namespace
{
	constexpr double StartAlong = 20.0;    // m past the line
	constexpr double StartLateral = -2.16;  // the middle of the groove
	constexpr double RideHeight = 0.72;
	constexpr double SettleTime = 8.0;       // s before frame times count: shaders and textures load
	constexpr double TestTimeLimit = 240.0;  // s
	constexpr double CrashTestTime = 40.0;  // s
	constexpr double HillTestTime = 330.0;  // s
	constexpr float RestartConfirm = 2.5f;  // s
	constexpr float ShowPause = 8.0f;   // s between the rounds behind the menu
	constexpr float ShowMost = 300.0f;  // s one of them may take
}

ADHGameMode::ADHGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;  // the menus
	DefaultPawnClass = nullptr;
	HUDClass = ADHHud::StaticClass();
}

void ADHGameMode::StartPlay()
{
	Super::StartPlay();
	const TCHAR* Line = FCommandLine::Get();
	Session = GetGameInstance()->GetSubsystem<UDHSession>();
	FParse::Value(Line, TEXT("-test="), TestLaps);
	FString Which;
	bMenuTest = FParse::Param(Line, TEXT("menutest")) || FParse::Value(Line, TEXT("-menutest="), Which);
	if (TestLaps > 0 || bMenuTest)
	{
		// Nothing of an earlier test may pass for this one's.
		FString Name;
		FParse::Value(Line, TEXT("-name="), Name);
		TestFolder = FPaths::ProjectSavedDir() / TEXT("Test") / FPaths::MakeValidFileName(Name);
		if (!Session->bCleaned)  // the menus load the level again and again
		{
			Session->bCleaned = true;
			IFileManager::Get().DeleteDirectory(*TestFolder, false, true);
		}
	}
	const bool bOnline = Online();
	int32 Contest = INDEX_NONE;
	if (!Session->Event && FParse::Value(Line, TEXT("-career="), Contest) && UDHUserSettings::Testing())
	{
		StartTestCareer(Contest);
	}
	bEvent = !Session->bInMenu && Session->Event.IsSet();
	FDHChoices Chosen = Session->bInMenu ? Session->Choices : Session->Playing();
	if (bOnline)
	{
		const dh::port::RoundConfig& Round = *Net().Round;
		Chosen.Paving = Round.plan.paving;
		Chosen.Time = Round.plan.time;
		Chosen.Weather = Round.plan.weather;
		Chosen.Game = int32(Round.plan.arcade ? EDHGame::Arcade : Round.plan.hill ? EDHGame::Hill : Round.plan.eight ? EDHGame::Eight : Round.plan.derby ? EDHGame::Derby : Round.plan.road ? EDHGame::Road : EDHGame::Race);
		Chosen.Drawn.Reset();
		Chosen.Circuit = Round.plan.county ? 0 : Round.plan.eight ? 2 : Round.plan.road ? 3 : 1;
		Chosen.Laps = Chosen.ArcadeLaps = Round.plan.laps;
		Chosen.Bots = int32(Round.cars.size()) - 1;
	}
	const int32 Paving = Chosen.Paving;
	const bool bShow = Session->bInMenu;

	UWorld* World = GetWorld();
	const auto Time = static_cast<dh::port::Daytime>(Chosen.Time);
	const auto Weather = static_cast<dh::port::Weather>(Chosen.Weather);
	const float Lamps = float(dh::port::lamplight(Time, Weather));
	bHeadlights = dh::port::headlights_on(Time, Weather);
	LightUp(Time, Weather, Paving == 2);
	const bool bShowOff = FParse::Param(Line, TEXT("slide"));
	const bool bRunAmok = FParse::Param(Line, TEXT("crash"));
	ADHTrack* Track = World->SpawnActor<ADHTrack>();
	// The trailer goes round behind the menu, whatever's chosen.
	const bool bHill = bShow || (!bShowOff && !bRunAmok && Chosen.Hill());
	const bool bDerby = !bShow && !bShowOff && !bRunAmok && Chosen.Derby();
	const bool bArcade = !bShow && !bShowOff && !bRunAmok && Chosen.Arcade();
	const auto On = static_cast<dh::vehicle::Paving>(FMath::Clamp(Paving, 0, 2));
	dh::port::OvalTrack Shape = bDerby ? dh::port::OvalTrack::derby_arena(On) : Chosen.Eight() && !bShow ? dh::port::OvalTrack::figure_eight(On) : Chosen.Road() && !bShow ? dh::port::OvalTrack::road_course(On) : Chosen.County() && !bShow ? dh::port::OvalTrack::county_loop(On) : dh::port::OvalTrack();
	const dh::port::OwnTrack Own = bShow || bShowOff || bRunAmok ? dh::port::OwnTrack() : bOnline ? Net().Round->plan.own : Session->On();
	if (Own.any())
	{
		Shape = dh::port::OvalTrack::own(Own, On);
		bOnDrawn = Shape.made != nullptr;
	}
	Shape.paving = On;
	Shape.raining = dh::port::rains(Weather, On);
	UKismetMaterialLibrary::SetScalarParameterValue(World, LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Art/Materials/Weather.Weather")), TEXT("Wet"), Shape.raining ? 1.0f : 0.0f);
	Track->Build(Shape);
	Earth = Track->Ruts();
	Fair = World->SpawnActor<ADHFair>();
	Fair->Build(Track, Lamps);
	Land = World->SpawnActor<ADHLand>();
	Land->Build(Track, Lamps);
	if (Paving == 2 || Shape.raining)
	{
		ADHSnowfall* Snowfall = World->SpawnActorDeferred<ADHSnowfall>(ADHSnowfall::StaticClass(), FTransform::Identity);
		Snowfall->bRain = Shape.raining;
		Snowfall->bHeavy = Weather == dh::port::Weather::Rain;
		Snowfall->Daylight = Daylight(Time, Weather);
		Snowfall->FinishSpawning(FTransform::Identity);
	}

	const int32 Bots = bShow ? 7 : Chosen.Bots;
	bDeckTest = TestLaps > 0 && (FParse::Param(Line, TEXT("deck")) || FParse::Param(Line, TEXT("climb")));
	const bool bSelf = !bDeckTest && (bShow || TestLaps > 0 || FParse::Param(Line, TEXT("drive")));
	const bool bRace = !bHill && !bDerby && !bShowOff && !bRunAmok;
	const bool bRacing = Bots > 0 || bHill || bDerby || bOnline;
	SpawnCars(Track, Chosen.Style(), Bots, !bSelf ? EDHDriver::Player : bRacing ? EDHDriver::Racer : EDHDriver::TestDriver,
		bHill ? EDHGame::Hill : bDerby ? EDHGame::Derby : bArcade ? EDHGame::Arcade : EDHGame::Race, bRace ? Chosen.RaceLaps() : 0);
	Car->bShowOff = bShowOff;
	Car->bRunAmok = bRunAmok;
	Car->bScripted = bDeckTest;
	Car->bStickShift = bSelf && !bShow && UDHUserSettings::Get()->bManual;
	TArray<TObjectPtr<ADHCar>> Dirty = Cars;
	if (Truck)
	{
		Dirty.Add(Truck);
	}
	if (Field && Field->bGuest)
	{
		Contacts.Start(World, Car, TArray<const ADHCar*>(Dirty));
	}
	ADHSpray* Spray = World->SpawnActor<ADHSpray>();
	Spray->Follow(Track, Dirty, Trailer);
	Sound = World->SpawnActor<ADHSound>();
	Sound->bInBackground = bShow;
	Sound->Follow(Track, Dirty, Truck != nullptr, Field->Seed);
	Fair->Follow(Sound);
	if (Field->Arcade.on())
	{
		Items_ = World->SpawnActor<ADHArcade>();
		Items_->Follow(Track, Cars, Field.ToSharedRef(), Spray, Sound);
	}
	APlayerController* Player = World->GetFirstPlayerController();
	if (Player && bShow)
	{
		Showroom = World->SpawnActor<ADHShowroom>();
		Showroom->Open(Lamps > 0.5f);
		ShowChosen();
		Player->SetViewTarget(Showroom);
		if (Net().Online() || !Net().Trouble.IsEmpty())
		{
			const int32 Row = Session->MenuRow;
			OpenMenu(Net().Online() ? LobbyPage() : TogetherPage(), Row);
		}
		else if (Session->bAtBoard && Session->Drawing)
		{
			Session->bAtBoard = false;
			DHTracks::Look();
			OpenMenu(MainPage());
			OpenBoard(Session->Drawing.ToSharedRef());
		}
		else if (Session->bInGarage)
		{
			Session->bInGarage = false;
			ShowMine();
			OpenMenu(CareerPage());
		}
		else
		{
			DHMods::Look();  // there may be new ones, and new tracks
			Session->Choices.Clamp();
			OpenMenu(MainPage(), Session->MenuRow);
		}
	}
	else if (Player)
	{
		Player->Possess(Car);
		Player->SetInputMode(FInputModeGameOnly());
	}
}

void ADHGameMode::SpawnRig(const ADHTrack* Track)
{
	const dh::port::RigPoses At = dh::port::rig_poses(Track->Shape(), dh::port::kTruckStart, 0.0, 0.05);
	const FTransform TruckAt = DHConvert::Transform(At.truck);
	const FTransform TrailerAt = DHConvert::Transform(At.trailer);
	Truck = GetWorld()->SpawnActorDeferred<ADHCar>(ADHCar::StaticClass(), TruckAt, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Trailer = GetWorld()->SpawnActorDeferred<ADHTrailer>(ADHTrailer::StaticClass(), TrailerAt, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Field->Truck = Truck;
	Field->Trailer = Trailer;
	Truck->SetupTruck(Track);
	Truck->Join(Field.ToSharedRef(), INDEX_NONE);
	Truck->Meet(Crashes.ToSharedRef());
	Truck->bHeadlights = bHeadlights;
	Trailer->Setup(Track, Field.ToSharedRef(), Crashes.ToSharedRef());
	Truck->FinishSpawning(TruckAt);
	Trailer->FinishSpawning(TrailerAt);
	Trailer->Couple(Truck);
}

void ADHGameMode::SpawnCars(const ADHTrack* Track, int32 Style, int32 Bots, EDHDriver Driving, EDHGame Game, int32 RaceLaps)
{
	const int32 Count = Bots + 1;
	const bool bHill = Game == EDHGame::Hill;
	const bool bDerby = Game == EDHGame::Derby;
	const bool bArcade = Game == EDHGame::Arcade;
	const bool bTogether = Bots > 0 || bHill || bDerby || RaceLaps > 0;
	Field = MakeShared<FDHField>();
	Crashes = MakeShared<FDHCrashes>(Track);
	Field->Laps = RaceLaps;
	Field->bDerby = bDerby;
	Field->Frailty = bDerby ? dh::port::DerbyRound::frailty(Track->Shape()) : bArcade ? dh::port::kArcadeFrailty : 1.0;
	FParse::Value(FCommandLine::Get(), TEXT("-frail="), Field->Frailty);
	const FDHChoices Chosen = Session->bInMenu ? Session->Choices : Session->Playing();
	const bool bCareer = InCareer();
	Field->bKeeps = bCareer;
	const std::vector<dh::port::CareerCar> Rivals = bCareer ? dh::port::Career::rivals(*Session->Event) : std::vector<dh::port::CareerCar>();
	const float Skill = bCareer ? float(dh::port::league(Session->Event->league).skill) : 0.0f;
	Field->Actors.Init(nullptr, Count);
	const std::vector<dh::port::RoundCar>* Given = Online() ? &Net().Round->cars : nullptr;
	if (Given)
	{
		SetUpOnline();
		if (Field->bGuest && !bHill)
		{
			Field->Race.start(Count, RaceLaps, Track->Shape().lap_length());
			Field->Derby.start(Count);
		}
	}
	const int32 Me = Field->Me;
	if (bHill)
	{
		SpawnRig(Track);
	}
	TArray<FTransform> Places;
	for (int32 i = 0; i < Count; ++i)
	{
		dh::port::Pose Start = Track->Shape().pose_at(StartAlong, StartLateral);
		Start.origin += Start.up * RideHeight;
		if (bTogether)
		{
			Start = Field->Start(Track->Shape(), i);
		}
		Places.Add(DHConvert::Transform(Start));
		Field->Cars.push_back({Start, {}});
	}
	FRandomStream Dice(FMath::Rand());
	if (TestLaps > 0)
	{
		int32 Seed = 7;  // the same race every time
		FParse::Value(FCommandLine::Get(), TEXT("-seed="), Seed);
		Dice.Initialize(Seed);
	}
	Field->Seed = uint32(Dice.RandRange(1, 1 << 30));
	if (bArcade)
	{
		Field->Arcade = dh::port::Arcade(Track->Shape(), Count, Field->Seed);
	}
	const double FirstHue = Dice.FRandRange(0.0f, 360.0f);
	// Some of the bots have been to the body shop, and some bring a mod's car.
	// With dice of their own: the rest of them stay as they were.
	FRandomStream Fancy(int32(Field->Seed) ^ 0x5eed);
	const DHMods::FWardrobe Wardrobe(!bCareer);
	int32 FirstGear = INDEX_NONE;
	FParse::Value(FCommandLine::Get(), TEXT("-gears="), FirstGear);  // for pictures of them all
	// Behind the menu it's all bots.
	std::vector<int> Taken;
	if (Given)
	{
		for (const dh::port::RoundCar& Each : *Given)
		{
			if (Each.player >= 0)
			{
				Taken.push_back(Each.person);
			}
		}
	}
	else if (!Session->bInMenu)
	{
		Taken.push_back(Session->Choices.Person);
	}
	const int32 Trucker = bHill ? dh::port::truck_driver(Taken) : INDEX_NONE;
	const std::vector<int> Crowd = dh::port::crowd(Count, Taken, Trucker, Field->Seed);
	if (Truck)
	{
		Truck->Seat(Trucker);
	}
	const dh::port::OvalTrack& Under = Track->Shape();
	const std::vector<dh::port::Tyres> Fitted = bCareer ? dh::port::Career::rival_tyres(*Session->Event) : dh::port::crowd_tyres(Count, dh::port::kRightTyres, Under.paving, Under.raining, Field->Seed);
	for (int32 i = 0; i < Count; ++i)
	{
		ADHCar* New = GetWorld()->SpawnActorDeferred<ADHCar>(ADHCar::StaticClass(), Places[i], nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		const bool bBot = i != Me || Session->bInMenu;
		New->bArcade = bArcade;
		if (Given)
		{
			New->Bolted = dh::port::gear_in((*Given)[i].outfit);
		}
		else if (!bBot)
		{
			New->Bolted = Chosen.Bolted();
		}
		else if (!bCareer)
		{
			New->Bolted = Wardrobe.AnyGear(Fancy);
			for (int32 k = 0; TestLaps > 0 && FirstGear >= 0 && k < dh::port::kMounts; ++k)
			{
				New->Bolted[k] = Wardrobe.Bolts[k][(FirstGear + i - 1) % Wardrobe.Bolts[k].Num()].Number;
			}
		}
		if (Given)
		{
			const bool bElsewhere = !Field->bGuest && (*Given)[i].player > 0;
			New->Setup(Track, dh::port::style_in((*Given)[i].outfit, (*Given)[i].style), !bBot ? Driving : bElsewhere ? EDHDriver::Remote : EDHDriver::Racer);
		}
		else
		{
			const int32 Any = Dice.RandRange(0, int32(dh::port::BodyStyle::Count) - 1);
			const int32 Bring = Wardrobe.AnyCar(Fancy, Any);
			New->Setup(Track, !bBot ? Style : bCareer ? int32(Rivals[i - 1].style) : Bring, bBot ? EDHDriver::Racer : Driving);
		}
		Places[i].AddToTranslation(Places[i].GetUnitAxis(EAxis::Z) * New->Taller() * 100.0);
		Field->Actors[i] = New;
		New->Meet(Crashes.ToSharedRef());
		New->bHeadlights = bHeadlights;
		New->bOwnView = i == Me && !Session->bInMenu;
		if (bTogether)
		{
			New->Join(Field.ToSharedRef(), i);
		}
		// Somebody who hardly bothers with riders, somebody who's after nothing else, and all between.
		const int32 Rough = Chosen.Rough;
		const float After[][2] = {{0.05f, 0.5f}, {0.2f, 1.0f}, {0.7f, 1.0f}};
		if (bCareer)
		{
			New->Used(bBot ? Rivals[i - 1].wear : Session->Career().car()->wear);
		}
		New->SetHunter(Dice.FRandRange(After[Rough][0], After[Rough][1]), Dice.FRand() < 0.5f ? 1.0 : -1.0, Dice.FRandRange(-5.0f, 3.0f));
		New->Title = bBot ? FString::Printf(TEXT("%s %d"), *New->Title, i) : FString(TEXT("You"));
		if (Given)
		{
			New->Decorate(dh::port::job_in((*Given)[i].outfit), (*Given)[i].outfit.number);
		}
		else if (!bBot)
		{
			New->Paint(FDHChoices::Paints()[Chosen.Paint].Color);
			New->Decorate(Chosen.Job(), Chosen.Number);
		}
		else if (int32 First = 0; TestLaps > 0 && FParse::Value(FCommandLine::Get(), TEXT("-jobs="), First))
		{
			New->Decorate(Wardrobe.Jobs[(First + i - 1) % Wardrobe.Jobs.Num()].Number, i);  // for pictures of them all
		}
		else
		{
			const int32 Job = Wardrobe.AnyJob(Fancy);
			New->Decorate(Job, Fancy.RandRange(1, FDHChoices::MostNumber));  // it may have a board for it
		}
		if (bBot)
		{
			// In a career it's the league that says how quick they are.
			const float Slowest = bCareer ? FMath::Lerp(0.74f, 0.88f, Skill) : 0.82f;
			const float Fastest = bCareer ? FMath::Lerp(0.85f, 0.96f, Skill) : 0.95f;
			const float Pace = Dice.FRandRange(Slowest, Fastest);
			New->SetTemper(Pace, Dice.FRandRange(-3.2f, 0.5f));
			// All of a kind, but no two the same.
			New->SetRough(Rough == 0 ? 0.0 : Rough == 1 ? Dice.FRandRange(0.6f, 0.85f) : Dice.FRandRange(0.9f, 1.0f));
			// Hues a golden angle apart, so no two look alike.
			New->Paint(FLinearColor(FMath::Fmod(FirstHue + i * 137.5, 360.0), Dice.FRandRange(0.5f, 0.9f), Dice.FRandRange(0.08f, 0.45f)).HSVToLinearRGB());
		}
		if (Given)
		{
			const dh::port::RoundCar& It = (*Given)[i];
			New->Title = bBot ? FString(UTF8_TO_TCHAR(It.name.c_str())) : FString(TEXT("You"));
			New->Paint(FLinearColor(float(It.color[0]), float(It.color[1]), float(It.color[2])));
		}
		// The first of a career's rivals is car 1.
		New->Fit(Given ? (*Given)[i].tyres : bBot ? int32(Fitted[bCareer ? i - 1 : i]) : bCareer ? int32(Session->Career().fitted) : Session->Choices.Tyres);
		New->Seat(Given ? (*Given)[i].person : bBot ? Crowd[i] : Session->Choices.Person);
		New->FinishSpawning(Places[i]);
		Cars.Add(New);
	}
	Car = Cars[Me];
}

/** Everybody whole again and back on the grid, with somebody else driving the truck. */
void ADHGameMode::NewRound()
{
	if (Online())
	{
		Placings = false;
		if (Net().Hosting()->lineup_changed())
		{
			StartTogether();  // from the beginning, with everyone who's here now
			return;
		}
	}
	for (ADHCar* Each : Cars)
	{
		Each->Repair();
	}
	Field->Seed = uint32(FMath::Rand()) + 1u;
	Field->bNewRound = true;
	RestartFor = 0.0f;
}

bool ADHGameMode::Trying() const
{
	return !Session->bInMenu && Session->bTrying;
}

bool ADHGameMode::RoundOver() const
{
	FScopeLock Hold(&Field->Lock);
	return Trailer ? Field->Round.finished() : Field->bDerby ? Field->Derby.finished() : Field->Race.finished();
}

bool ADHGameMode::Decided() const
{
	FScopeLock Hold(&Field->Lock);
	return Trailer ? Field->Round.finished() : Field->bDerby ? Field->Derby.finished() : Field->Race.flagged() || Field->Race.finished();
}

std::vector<dh::port::Standing> ADHGameMode::Standings() const
{
	FScopeLock Hold(&Field->Lock);
	return Field->Race.standings();
}

int32 ADHGameMode::Laps() const
{
	return Trailer ? 0 : Field->Laps;
}

double ADHGameMode::LastLap() const
{
	FScopeLock Hold(&Field->Lock);
	if (Field->bDerby)
	{
		return FMath::Clamp((4 - Field->Derby.running()) * 0.5, 0.0, 1.0);
	}
	return Trailer ? 0.0 : Field->Race.last_lap();
}

bool ADHGameMode::InDerby() const
{
	return Field->bDerby;
}

dh::port::DerbyRound ADHGameMode::Derby() const
{
	FScopeLock Hold(&Field->Lock);
	return Field->Derby;
}

void ADHGameMode::RunDerby(float DeltaSeconds)
{
	std::vector<bool> Alive;
	std::vector<double> Health;
	for (const ADHCar* Each : Cars)
	{
		Alive.push_back(Each->Bodywork().State().alive());
		Health.push_back(Each->Bodywork().State().health(dh::damage::kEngine));
	}
	std::vector<int> Idle;
	{
		FScopeLock Hold(&Field->Lock);
		Idle = Field->Derby.step(Field->Held() ? 0.0 : DeltaSeconds, Alive, Health);
	}
	for (const int Who : Idle)
	{
		Cars[Who]->Stop();
	}
}

void ADHGameMode::RunArcade()
{
	std::vector<dh::port::ArcadeEvent> Events;
	std::vector<dh::port::Arcade::Order> Orders;
	{
		FScopeLock Hold(&Field->Lock);
		Events = Field->Arcade.take_events();
		Orders = Field->Arcade.take_orders();
	}
	for (const dh::port::Arcade::Order& Each : Orders)
	{
		ADHCar* Whose = Cars[Each.car];
		switch (Each.kind)
		{
		case dh::port::Arcade::Order::Hit:
			Whose->Struck(Each.at, Each.impulse);
			break;
		case dh::port::Arcade::Order::Mend:
			Whose->Repair();
			break;
		default:
			Whose->Tow();
			++Towed;
			break;
		}
	}
	Items_->Show(Events);
	if (Online() && !IsGuest())
	{
		for (const dh::port::Bytes& Each : dh::port::encode_arcade(Net().Round->number, Events))
		{
			Net().Hosting()->tell(Each);
		}
	}
}

/** -breakdown: everybody's engine dies after so many seconds, for tests. */
void ADHGameMode::BreakDown(float DeltaSeconds)
{
	float At = 0.0f;
	if (TestLaps > 0 && !Field->bGuest && FParse::Value(FCommandLine::Get(), TEXT("-breakdown="), At) && Elapsed >= At && Elapsed - DeltaSeconds < At)
	{
		for (ADHCar* Each : Cars)
		{
			Each->Stop();
		}
	}
}

void ADHGameMode::RunHill(float DeltaSeconds)
{
	BreakDown(DeltaSeconds);
	DeadFor.SetNumZeroed(Cars.Num());
	if (Field->bGuest)
	{
		// The host sees to the bots. In a test the guest wants to be back as well.
		float& Mine = DeadFor[Field->Me];
		Mine = Car->Bodywork().State().alive() ? 0.0f : Mine + DeltaSeconds;
		if (TestLaps > 0 && Mine > 3.0f)
		{
			UE_LOG(LogDemolitionHill, Display, TEXT("%.1f s: the guest asks to be put back in"), Elapsed);
			Car->PutBack();
			Mine = 0.0f;
			++Towed;
		}
		return;
	}
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		const bool bRuns = Cars[i]->Bodywork().State().alive();
		if (!bRuns && DeadFor[i] == 0.0f)
		{
			UE_LOG(LogDemolitionHill, Display, TEXT("%.1f s: %s breaks down, %.0f m along, the truck %.0f; %.0f N s"), Elapsed, *Cars[i]->Title, FMath::Fmod(Cars[i]->Status().Progress, 401.0), FMath::Fmod(Truck->Status().Progress, 401.0), Cars[i]->Bodywork().HardestHit());
		}
		DeadFor[i] = bRuns ? 0.0f : DeadFor[i] + DeltaSeconds;
		if (DeadFor[i] > dh::port::kTowedAfter && Cars[i]->IsBot() && !RoundOver())
		{
			Cars[i]->PutBack();
			UE_LOG(LogDemolitionHill, Display, TEXT("%.1f s: %s is put back in"), Elapsed, *Cars[i]->Title);
			DeadFor[i] = 0.0f;
			++Towed;
		}
	}
}

const ADHCar* ADHGameMode::Winner() const
{
	FScopeLock Hold(&Field->Lock);
	const int32 Who = Field->bDerby ? Field->Derby.winner() : Field->Round.winner();
	return Cars.IsValidIndex(Who) ? Cars[Who] : nullptr;
}

const ADHCar* ADHGameMode::Second() const
{
	FScopeLock Hold(&Field->Lock);
	const int32 Who = Field->bDerby ? Field->Derby.second() : Field->Round.second();
	return Cars.IsValidIndex(Who) ? Cars[Who] : nullptr;
}

void ADHGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RunOnline();
	RunMenu();
	if (bMenuTest)
	{
		RunMenuTest();
	}
	if (GetWorld()->IsPaused())
	{
		return;
	}
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	RestartFor = FMath::Max(RestartFor - DeltaSeconds, 0.0f);
	if (Session->bInMenu)
	{
		RunShow(DeltaSeconds);
		RunLobby();
		if (TestLaps > 0)
		{
			RunOnlineTestMenu();
		}
		return;
	}
	if (Earth && !Field->bGuest)
	{
		FScopeLock Hold(&Earth->Lock);
		Earth->Map.settle(DeltaSeconds);
	}
	if (Field->bDerby && !Field->bGuest)
	{
		RunDerby(DeltaSeconds);
	}
	if (Trailer)
	{
		RunHill(DeltaSeconds);
	}
	if (Items_)
	{
		BreakDown(DeltaSeconds);
		RunArcade();
	}
	const bool bStart = Player && Player->WasInputKeyJustPressed(EKeys::Gamepad_Special_Right);
	bool bHome = false;
	{
		FScopeLock Hold(&Field->Lock);
		bHome = Field->Race.home(Field->Me);
	}
	if (InCareer())
	{
		RunCareer();
	}
	const bool bAgain = RoundOver() || (!Online() && (bHome || Car->Status().Engine <= 0.0));
	if (TestLaps == 0 && !MenuIsUp() && Player
		&& (Player->WasInputKeyJustPressed(EKeys::Escape) || Player->WasInputKeyJustPressed(EKeys::Gamepad_Special_Left) || (bStart && !bAgain)))
	{
		Pause();
		return;
	}
	if (Trying() && FramesToLoad == 0 && Player && !MenuIsUp() && Player->WasInputKeyJustPressed(EKeys::F5))
	{
		EndTry();
		return;
	}
	if ((Trailer || Field->bDerby || Laps() > 0) && Player && !MenuIsUp() && !(Online() && IsGuest()) && FramesToLoad == 0 && (Player->WasInputKeyJustPressed(EKeys::Enter) || bStart))
	{
		if (InCareer() && (bAgain || RestartFor > 0.0f))
		{
			LeaveEvent();
		}
		else if (bAgain || RestartFor > 0.0f)
		{
			NewRound();
		}
		else
		{
			RestartFor = RestartConfirm;
		}
	}
	if (TestLaps > 0 && Car)
	{
		Elapsed += DeltaSeconds;
		// Taking a picture stops everything for a moment; players don't.
		if (Elapsed > SettleTime && GFrameCounter > PictureFrame + 5)
		{
			FrameTimes.Add(DeltaSeconds * 1000.0f);
			const uint32 Parts[] = {GGameThreadTime, GRenderThreadTime, GRHIThreadTime, RHIGetGPUFrameCycles()};
			for (int32 i = 0; i < UE_ARRAY_COUNT(Parts); ++i)
			{
				PartTimes[i].Add(FPlatformTime::ToMilliseconds(Parts[i]));
			}
			if (DeltaSeconds > 0.018f)
			{
				SlowFrames.Emplace(DeltaSeconds * 1000.0f, Elapsed);
			}
		}
		if (Online() && IsGuest())
		{
			RunGuestTest();
		}
		else if (InCareer())
		{
			RunCareerTest();
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("climb")))
		{
			RunClimbTest();
		}
		else if (bDeckTest)
		{
			RunDeckTest();
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("lineup")))
		{
			RunLineUp();
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("land")))
		{
			RunLandTest();
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("things")))
		{
			RunThingsTest();
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("crowd")))
		{
			RunCrowdTest();
		}
		else if (Trailer)
		{
			RunHillTest();
		}
		else if (Field->bDerby)
		{
			RunDerbyTest();
		}
		else if (Items_ && FParse::Param(FCommandLine::Get(), TEXT("items")))
		{
			RunItemsTest();
		}
		else
		{
			RunTest(DeltaSeconds);
		}
	}
}

void ADHGameMode::RunShow(float DeltaSeconds)
{
	ShowFor += DeltaSeconds;
	ShowOver = RoundOver() ? ShowOver + DeltaSeconds : 0.0f;
	if (ShowOver > ShowPause || ShowFor > ShowMost)
	{
		ShowOver = ShowFor = 0.0f;
		NewRound();
	}
}

void ADHGameMode::Look(const FVector& From, const FVector& At)
{
	ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(From, (At - From).Rotation());
	Camera->GetCameraComponent()->SetFieldOfView(80.0f);
	GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
}

/** Looks in at the window of every car, and of the truck, for who's at the wheel. */
void ADHGameMode::RunLineUp()
{
	constexpr double Each = 0.6;  // s, for the picture to settle
	TArray<ADHCar*> All(ObjectPtrDecay(Cars));
	if (Truck)
	{
		All.Add(Truck);
	}
	if (LookedInto >= 0 && Elapsed > AimedAt + Each - 0.15 && !bAimed)
	{
		bAimed = true;
		TakePicture(*FString::Printf(TEXT("%02d.png"), LookedInto));
	}
	double First = 1.0;
	FParse::Value(FCommandLine::Get(), TEXT("-after="), First);  // s, when there's something left of them to see
	if (Elapsed < First || (LookedInto >= 0 && Elapsed < AimedAt + Each))
	{
		return;
	}
	if (++LookedInto >= All.Num())
	{
		FString Report;
		int32 Empty = 0;
		for (const ADHCar* Every : All)
		{
			if (!Every->AtTheWheel() || !Every->AtTheWheel()->Here())
			{
				++Empty;
				Report += FString::Printf(TEXT("FAILED: nobody in %s\n"), *Every->Title);
			}
		}
		Finish(Report + FString::Printf(TEXT("somebody at the wheel of %d cars out of %d\n"), All.Num() - Empty, All.Num()));
		return;
	}
	AimedAt = Elapsed;
	bAimed = false;
	ADHCar* Now = All[LookedInto];
	Now->Honk(FParse::Param(FCommandLine::Get(), TEXT("honk")));
	const bool bOutside = FParse::Param(FCommandLine::Get(), TEXT("outside"));  // all of the car instead
	const FVector Face = bOutside || !Now->AtTheWheel() ? FVector::ZeroVector : Now->AtTheWheel()->Face();
	// From the front, on their own side, along with the car.
	const bool bBehind = FParse::Param(FCommandLine::Get(), TEXT("behind"));
	const FVector From = Face + (bOutside ? FVector(330.0, -520.0, 250.0) : bBehind ? FVector(-420.0, -110.0, 60.0) : FVector(150.0, -200.0, 45.0));
	ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>();
	Camera->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	Camera->AttachToComponent(Now->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Camera->SetActorRelativeLocation(From);
	Camera->SetActorRelativeRotation((Face - FVector(0.0, 0.0, 15.0) - From).Rotation());
	Camera->GetCameraComponent()->SetFieldOfView(50.0f);
	GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
}

/** Takes in the view: from the start line all round, from above the wheel, and from high up. */
void ADHGameMode::RunLandTest()
{
	struct FView
	{
		double High, Yaw, Pitch;  // m above the start line and degrees
	};
	const FView Outlooks[] = {{2.2, 0.0, 2.0}, {2.2, 90.0, 2.0}, {2.2, 180.0, 2.0}, {2.2, 270.0, 2.0}, {30.0, -17.0, -4.0}, {30.0, 73.0, -4.0}, {30.0, 163.0, -4.0}, {30.0, 253.0, -4.0}, {260.0, -17.0, -22.0}};
	constexpr double Each = 1.6;  // s
	if (Pictures >= UE_ARRAY_COUNT(Outlooks))
	{
		if (Elapsed > AimedAt + Each)
		{
			Finish(FString::Printf(TEXT("%d things in the landscape\n"), Land->HowMany()));
		}
		return;
	}
	const FView& Now = Outlooks[Pictures];
	if (!bAimed)
	{
		bAimed = true;
		AimedAt = Elapsed;
		const FVector From = Land->Viewpoint + FVector(0.0, 0.0, Now.High * 100.0);
		ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(From, FRotator(Now.Pitch, Now.Yaw, 0.0));
		Camera->GetCameraComponent()->SetFieldOfView(85.0f);
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
	}
	if (Elapsed > AimedAt + Each)
	{
		bAimed = false;
		TakePicture(*FString::Printf(TEXT("%d.png"), Pictures++));
	}
}

/** Everything that somebody has put beside their track, one by one. */
void ADHGameMode::RunThingsTest()
{
	constexpr double Each = 1.2;  // s
	const dh::port::OvalTrack& Oval = Fair->Shape();
	const int32 Count = Oval.made ? int32(Oval.made->placed().size()) : 0;
	if (Pictures >= Count)
	{
		if (Elapsed > AimedAt + Each)
		{
			Finish(FString::Printf(TEXT("%d things put there\n"), Count));
		}
		return;
	}
	const dh::port::Road::Placed& Now = Oval.made->placed()[Pictures];
	if (!bAimed)
	{
		bAimed = true;
		AimedAt = Elapsed;
		const double Size = dh::port::props()[size_t(Now.what)].radius(), Angle = Now.yaw + 0.6, Away = Size * 2.6 + 4.0;
		dh::port::Vec3 At = Now.at;
		At.y = dh::port::Land::foot(Oval, At.x, At.z);
		const FVector Mid = DHConvert::Position(At + dh::port::Vec3{0.0, 0.5 + Size * 0.6, 0.0});
		const FVector From = DHConvert::Position(At + dh::port::Vec3{-std::sin(Angle) * Away, 1.6 + Size * 0.8, -std::cos(Angle) * Away});
		ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(From, (Mid - From).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(70.0f);
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
	}
	if (Elapsed > AimedAt + Each)
	{
		bAimed = false;
		TakePicture(*FString::Printf(TEXT("%02d-%s.png"), Pictures, UTF8_TO_TCHAR(dh::port::props()[size_t(Now.what)].key)));
		++Pictures;
	}
}

/** Drives the player's car at a parked one, from every side, and looks on from beside it. */
void ADHGameMode::RunClimbTest()
{
	struct FRun
	{
		const TCHAR* Name;
		double Yaw, Aside, Speed;  // degrees, m, m/s
	};
	const FRun Runs[] = {{TEXT("behind"), 0.0, 0.0, 8.0}, {TEXT("behind-one-side"), 0.0, 1.0, 8.0}, {TEXT("side"), 90.0, 0.0, 8.0}, {TEXT("side-slow"), 90.0, 0.0, 3.0},
		{TEXT("head-on"), 180.0, 0.0, 8.0}, {TEXT("askew"), 35.0, 0.0, 12.0}, {TEXT("behind-fast"), 0.0, 0.0, 18.0}, {TEXT("side-fast"), 90.0, 1.0, 18.0}};
	constexpr double From = 60.0, Off = 9.0, Settles = 1.0, Lasts = 6.0;  // m, s
	constexpr int32 Looks = 8;
	if (FramesToLoad > 0 || Elapsed < 5.0 || Cars.Num() < 2)
	{
		return;  // held on the grid until then
	}
	ADHCar* Under = Cars[0] == Car ? Cars[1] : Cars[0];
	const int32 Index = Pictures / Looks;
	if (Index >= UE_ARRAY_COUNT(Runs))
	{
		if (Elapsed > AimedAt + Lasts)
		{
			Finish(ClimbReport);
		}
		return;
	}
	const FRun& Now = Runs[Index];
	const dh::port::Pose Line = Fair->Shape().pose_at(From, 0.0);
	if (!bAimed)
	{
		bAimed = true;
		AimedAt = Elapsed;
		ClimbHigh = 0.0;
		ClimbTilt = 1.0;
		for (ADHCar* Each : {Car.Get(), Under})
		{
			Each->Repair();
		}
		Under->Stand(From, 0.0, Now.Yaw, 0.0);
		Car->Stand(From - Off - Now.Speed * Settles, Now.Aside, 0.0, Now.Speed);
		ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>();
		const FVector Mid = DHConvert::Position(Line.to_world({0.0, 1.0, -1.0})), Eye = DHConvert::Position(Line.to_world({-9.0, 2.6, -5.0}));
		Camera->SetActorLocationAndRotation(Eye, (Mid - Eye).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(70.0f);
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
	}
	Under->Stop();
	dh::vehicle::DriverInput Keys;
	Keys.throttle = Now.Speed > 12.0 ? 0.3 : 0.5;
	Car->Steer(Keys);
	const double Since = Elapsed - AimedAt - 0.35;
	const dh::port::Vec3 Here = Line.to_local(DHConvert::Position(Car->GetActorLocation()));
	const double Upright = Car->GetActorUpVector().Z;
	if (Since > 0.0)
	{
		ClimbHigh = FMath::Max(ClimbHigh, Here.y);
		ClimbTilt = FMath::Min(ClimbTilt, Upright);
	}
	const int32 Look = Pictures % Looks;
	// From when it gets there.
	const double Next = Settles + 0.35 + Look * (Now.Speed > 12.0 ? 0.15 : 0.3);
	if (Since > Next && Look < Looks - 1)
	{
		TakePicture(*FString::Printf(TEXT("%d-%s-%d.png"), Index, Now.Name, Look));
		++Pictures;
	}
	else if (Since > Lasts - 1.0 && Look == Looks - 1)
	{
		ClimbReport += FString::Printf(TEXT("%s: rose to %.2f m, upright %.2f, ended %.1f m past, %s\n"), Now.Name, ClimbHigh, ClimbTilt, -Here.z, *Car->Title);
		++Pictures;
		bAimed = false;
	}
}

void ADHGameMode::RunCrowdTest()
{
	struct FMoment
	{
		double At;  // s
		float Mood;  // from the moment before
		double Along, Away, High;  // m
	};
	// From where a car goes by, from close up, and again a little later: they must have moved.
	const FMoment Moments[] = {{3.0, 0.0f, 6.0, 14.0, 1.6}, {3.6, 0.0f, 6.0, 14.0, 1.6}, {6.0, 0.0f, 2.0, 3.0, 2.2}, {9.0, 0.6f, 2.0, 3.0, 2.2}, {12.0, 1.0f, 2.0, 3.0, 2.2}, {12.6, 1.0f, 2.0, 3.0, 2.2}, {15.0, 1.0f, 6.0, 14.0, 1.6}, {17.0, 1.0f, 16.0, 45.0, 6.0}};
	if (Pictures >= UE_ARRAY_COUNT(Moments))
	{
		if (Elapsed > Moments[UE_ARRAY_COUNT(Moments) - 1].At + 0.5)
		{
			Finish(FString::Printf(TEXT("%d fans, excited %.2f\n"), Fair->HowMany(), Fair->HowExcited()));
		}
		return;
	}
	const FMoment& Now = Moments[Pictures];
	Fair->Forced = Now.Mood;
	if (!bAimed)
	{
		bAimed = true;
		const FVector From = Fair->BeforeStand(Now.Along, Now.Away, Now.High);
		ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(From, (Fair->BeforeStand(0.0, -3.0, 2.6) - From).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(75.0f);
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
	}
	if (Elapsed > Now.At)
	{
		bAimed = false;
		TakePicture(*FString::Printf(TEXT("%02d.png"), Pictures));
		++Pictures;
	}
}

/** Watches the bots until one of them wins. */
void ADHGameMode::RunHillTest()
{
	double Most = 0.0;
	const ADHCar* Rider = nullptr;
	Holds.SetNumZeroed(Cars.Num());
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		const ADHCar* Each = Cars[i];
		const FDHCarStatus Now = Each->Status();
		if ((Now.Hold > 0.0) != (Holds[i] > 0.0) && Won == 0.0)
		{
			UE_LOG(LogDemolitionHill, Display, TEXT("%.1f s: %s %s at %.0f%%"), Elapsed - RoundFrom, *Each->Title, Now.Hold > 0.0 ? TEXT("holds") : TEXT("loses it"), Holds[i] * 100.0);
			KnockedOff += Holds[i] > 0.05 ? 1 : 0;
		}
		Holds[i] = Now.Hold;
		if (Now.bAboard && Now.Hold >= Most)
		{
			Most = Now.Hold;
			Rider = Each;
		}
	}
	if (Rider && FirstAboard == 0.0)
	{
		FirstAboard = Elapsed - RoundFrom;
	}
	if (RoundOver() && Won == 0.0)
	{
		Won = Elapsed;
	}
	struct FMoment
	{
		const TCHAR* Picture;
		bool bDue;
		FVector From, At;  // m ahead, to the right and up from the middle of the deck; none for the player's own view
	};
	const FMoment Moments[] = {
		{TEXT("grid.png"), Elapsed > 2.5, FVector::ZeroVector, FVector::ZeroVector},
		{TEXT("rig.png"), Elapsed > 9.0, FVector(16.0, 9.0, 2.6), FVector(4.0, 0.0, 0.3)},
		{TEXT("tail.png"), Elapsed > 12.0, FVector(-16.0, -4.5, 2.6), FVector(0.0, 0.0, 0.0)},
		{TEXT("aboard.png"), Rider && Elapsed - RoundFrom > FirstAboard + 1.0, FVector(-2.0, 7.5, 2.4), FVector(1.0, 0.0, 0.6)},
		{TEXT("ride.png"), Most > 0.4, FVector(-13.0, 5.0, 5.0), FVector(3.0, 0.0, 0.0)},
		{TEXT("chase.png"), Most > 0.6, FVector::ZeroVector, FVector::ZeroVector},
		{TEXT("won.png"), Won > 0.0 && Elapsed > Won + 0.5, FVector::ZeroVector, FVector::ZeroVector},
	};
	if (Pictures < UE_ARRAY_COUNT(Moments))
	{
		const FMoment& Next = Moments[Pictures];
		if (!bAimed && (Next.bDue || Won > 0.0))
		{
			bAimed = true;
			AimedAt = Elapsed;
			if (Next.From.IsZero())
			{
				GetWorld()->GetFirstPlayerController()->SetViewTarget(Car);
			}
			else
			{
				// Where it will be when the picture is taken.
				const FTransform Deck(FRotator(0.0, Trailer->GetActorRotation().Yaw, 0.0), Trailer->GetActorLocation() + Trailer->GetVelocity() * 0.3);
				UE_LOG(LogDemolitionHill, Display, TEXT("camera cut at %.2f s"), Elapsed);
				Look(Deck.TransformPosition(Next.From * 100.0), Deck.TransformPosition(Next.At * 100.0));
			}
		}
		else if (bAimed && Elapsed > AimedAt + 0.3)
		{
			bAimed = false;
			TakePicture(Moments[Pictures++].Picture);
		}
	}
	const bool bDone = Won > 0.0 && Pictures == UE_ARRAY_COUNT(Moments) && GFrameCounter > PictureFrame + 5;
	if (!bDone && Elapsed - RoundFrom < HillTestTime)
	{
		return;
	}
	const ADHCar* First = Winner();
	const ADHCar* Next = Second();
	Rounds += FString::Printf(TEXT("%s won after %.0f s, %s second; first aboard after %.0f s, %d knocked off\n"),
		First ? *First->Title : TEXT("nobody"), Won - RoundFrom, Next ? *Next->Title : TEXT("nobody"), FirstAboard, KnockedOff);
	if (++RoundsDone < TestLaps)
	{
		NewRound();
		RoundFrom = Elapsed;
		Won = FirstAboard = 0.0;
		KnockedOff = 0;
		Holds.Reset();
		return;
	}
	FString Report = Rounds + FString::Printf(TEXT("rig: straightened %d times, coupling at most %.3f m apart; %d cars that broke down put back in\n"), Trailer->Resets(), Trailer->WorstGap(), Towed);
	for (const ADHCar* Each : Cars)
	{
		const FDHCarStatus Now = Each->Status();
		Report += FString::Printf(TEXT("  %s: aboard %d times, hold %.0f%%%s, put back %d times, engine %.0f%%, lost %d pieces\n"),
			*Each->Title, Now.Boardings, Now.Hold * 100.0, Now.bLapped ? TEXT(", lapped") : TEXT(""), Now.Resets, Now.Engine * 100.0, Each->Bodywork().PiecesLost());
	}
	Finish(Report);
}

/** Watches a derby from the start to the last car running, and then the next. */
void ADHGameMode::RunDerbyTest()
{
	const dh::port::DerbyRound Now = Derby();
	if (Now.running() < WereRunning)
	{
		for (int32 i = 0; i < Cars.Num(); ++i)
		{
			if (Now.cars()[i].went == Cars.Num() - Now.running())
			{
				UE_LOG(LogDemolitionHill, Display, TEXT("%.1f s: %s %s"), Now.time(), *Cars[i]->Title, Now.cars()[i].idle ? TEXT("hid for too long") : TEXT("is wrecked"));
			}
		}
	}
	WereRunning = Now.running();
	for (const ADHCar* Each : Cars)
	{
		FurthestOut = FMath::Max(FurthestOut, Each->Status().Lateral);
	}
	if (Now.finished() && Won == 0.0)
	{
		Won = Elapsed;
	}
	struct FMoment
	{
		const TCHAR* Picture;
		double At;  // s, or once somebody has won
		FVector From, To;  // cm; none for the player's own view
	};
	const FMoment Moments[] = {
		{TEXT("grid.png"), 2.0, FVector::ZeroVector, FVector::ZeroVector},
		{TEXT("wide.png"), 8.0, FVector(-5200.0, 2900.0, 1500.0), FVector(400.0, -200.0, 0.0)},
		{TEXT("stand.png"), 12.0, FVector(-300.0, -3250.0, 420.0), FVector(200.0, 0.0, 0.0)},
		{TEXT("above.png"), 20.0, FVector(-1500.0, 0.0, 5200.0), FVector(0.0, 0.0, 0.0)},
		{TEXT("floor.png"), 26.0, FVector(-2200.0, 300.0, 170.0), FVector(500.0, 0.0, 60.0)},
		{TEXT("drive.png"), 32.0, FVector::ZeroVector, FVector::ZeroVector},
		{TEXT("late.png"), 55.0, FVector(1900.0, -1900.0, 260.0), FVector(0.0, 0.0, 0.0)},
	};
	const auto Aim = [this](const FMoment& It) {
		if (It.From.IsZero())
		{
			GetWorld()->GetFirstPlayerController()->SetViewTarget(Car);
		}
		else
		{
			Look(It.From, It.To);
		}
	};
	if (Pictures < UE_ARRAY_COUNT(Moments) && RoundsDone == 0 && Won == 0.0)
	{
		if (!bAimed && Elapsed > Moments[Pictures].At - 0.6)
		{
			bAimed = true;
			Aim(Moments[Pictures]);
		}
		else if (bAimed && Elapsed > Moments[Pictures].At)
		{
			bAimed = false;
			TakePicture(Moments[Pictures].Picture);
			AimedAt = Elapsed;
			++Pictures;
		}
	}
	if (AimedAt > 0.0 && !bAimed && Elapsed > AimedAt + 0.4)
	{
		AimedAt = 0.0;
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Car);
	}
	if (Won == 0.0 && Elapsed - RoundFrom < dh::port::DerbyRound::kLimit + 60.0)
	{
		return;
	}
	if (Won > 0.0 && Restarted == 0.0)
	{
		if (Elapsed > Won + 1.5)
		{
			TakePicture(TEXT("results.png"));
			Restarted = Elapsed;
		}
		return;
	}
	if (Won > 0.0 && GFrameCounter <= PictureFrame + 5)
	{
		return;
	}
	Rounds += Won > 0.0 ? FString::Printf(TEXT("%s won after %.0f s, %s second\n"), Winner() ? *Winner()->Title : TEXT("nobody"), Now.time(), Second() ? *Second()->Title : TEXT("nobody"))
		: FString(TEXT("FAILED: the derby doesn't end\n"));
	for (const int Who : Now.order())
	{
		const dh::port::DerbyRound::Car& Its = Now.cars()[Who];
		const FDHCarStatus Is = Cars[Who]->Status();
		Rounds += FString::Printf(TEXT("  %s: %.0f s, %d hits, engine %.0f%%, lost %d pieces, tipped back or freed %d times, shaken %.0f%% at most%s\n"),
			*Cars[Who]->Title, Its.lasted, Its.hits, Is.Engine * 100.0, Cars[Who]->Bodywork().PiecesLost(), Is.Resets, Cars[Who]->WorstShake() * 100.0, Its.idle ? TEXT(", out for hiding") : TEXT(""));
	}
	if (++RoundsDone < TestLaps)
	{
		NewRound();
		RoundFrom = Elapsed;
		Won = Restarted = 0.0;
		return;
	}
	Finish(Rounds + FString::Printf(TEXT("furthest off the arena's middle line %.2f m of %.2f\n"), FurthestOut, dh::port::OvalTrack::derby_arena(dh::vehicle::Paving::Clay).track_width * 0.5));
}

/** Writes down how it went, with the frame rate, and quits. */
void ADHGameMode::Finish(FString Report)
{
	if (Earth && Earth->Map.any())
	{
		FScopeLock Hold(&Earth->Lock);
		double Deepest = 0.0, Dug = 0.0, Heaped = 0.0;
		for (int32 Row = 0; Row < Earth->Map.rows(); ++Row)
		{
			for (int32 Column = 0; Column < Earth->Map.columns(); ++Column)
			{
				const double Depth = Earth->Map.depth(Row, Column);
				Deepest = FMath::Max(Deepest, Depth);
				(Depth > 0.0 ? Dug : Heaped) += FMath::Abs(Depth);
			}
		}
		// Of all cells: the same for a guest as for its host.
		const double Cells = double(Earth->Map.rows()) * Earth->Map.columns();
		Report += FString::Printf(TEXT("ruts %.1f cm deep at most; %.3f mm dug in and %.3f heaped up on average\n"), Deepest * 100.0, Dug / Cells * 1000.0, Heaped / Cells * 1000.0);
	}
	FrameTimes.Sort();
	const auto Percentile = [this](double Share) { return FrameTimes.IsEmpty() ? 0.0 : double(FrameTimes[int32((FrameTimes.Num() - 1) * Share)]); };
	Report = FString::Printf(TEXT("frame ms median %.2f, 99th %.2f, worst %.2f over %d frames\n"), Percentile(0.5), Percentile(0.99), Percentile(1.0), FrameTimes.Num()) + Report;
	const TCHAR* const PartNames[] = {TEXT("game"), TEXT("drawing"), TEXT("driver"), TEXT("graphics")};
	const UDHUserSettings* Settings = UDHUserSettings::Get();
	Report += FString::Printf(TEXT("picture: %s, resolution %d, %lld frames by FSR %s, rays %d, less delay %d (%s)\n"), Settings->UpscalerNow() == EDHUpscaler::Fsr ? *DHPicture::Fsr() : Settings->UpscalerNow() == EDHUpscaler::Taa ? TEXT("TAA") : TEXT("TSR"), Settings->Resolution(), DHPicture::FsrFrames(), *DHPicture::FsrTrouble(), Settings->bRays, Settings->LessDelay, *UDHUserSettings::DelayCutter());
	double Gap = 0.0;
	for (const ADHTrack* Track : TActorRange<ADHTrack>(GetWorld()))
	{
		Gap = FMath::Max(Gap, Track->WorstGap());
	}
	Report += FString::Printf(TEXT("%s, at most %.2f m apart\n"), Gap < 0.2 ? TEXT("the road's solid where it's drawn") : TEXT("FAILED: the road isn't solid where it's drawn"), Gap);
	Report += TEXT("of which, median and 99th:");
	for (int32 i = 0; i < UE_ARRAY_COUNT(PartNames); ++i)
	{
		TArray<float>& Part = PartTimes[i];
		Part.Sort();
		Report += Part.IsEmpty() ? FString() : FString::Printf(TEXT(" %s %.2f %.2f"), PartNames[i], Part[(Part.Num() - 1) / 2], Part[(Part.Num() - 1) * 99 / 100]);
	}
	Report += TEXT("\n");
	SlowFrames.Sort([](const TPair<float, double>& A, const TPair<float, double>& B) { return A.Key > B.Key; });
	for (int32 i = 0; i < FMath::Min(SlowFrames.Num(), 6); ++i)
	{
		Report += FString::Printf(TEXT("  slow frame: %.1f ms at %.2f s\n"), SlowFrames[i].Key, SlowFrames[i].Value);
	}
	Report += Sound->Meters();
	Sound->WriteTape(TestFolder / TEXT("sound.wav"));
	UE_LOG(LogDemolitionHill, Display, TEXT("test done\n%s"), *Report);
	FFileHelper::SaveStringToFile(Report, *(TestFolder / TEXT("report.txt")));
	TestLaps = 0;
	FPlatformMisc::RequestExit(false);
}

void ADHGameMode::TakePicture(const TCHAR* Name) const
{
	PictureFrame = GFrameCounter;
	FScreenshotRequest::RequestScreenshot(TestFolder / Name, false, false);
}

bool ADHGameMode::RaceTested()
{
	if (Won == 0.0)
	{
		if (!RoundOver() && Elapsed < TestTimeLimit + 60.0 * TestLaps)
		{
			return false;
		}
		Won = Elapsed;
		Rounds = FString::Printf(TEXT("%s after %.1f s\n"), RoundOver() ? TEXT("race over") : TEXT("FAILED: the race doesn't end"), Elapsed);
		for (const dh::port::Standing& Each : Standings())
		{
			Rounds += FString::Printf(TEXT("  %s, %s: %d laps, %.2f s, best %.2f s%s%s, put back on the track %d times\n"), *Cars[Each.car]->Title, UTF8_TO_TCHAR(dh::port::tyre_set(static_cast<dh::port::Tyres>(Cars[Each.car]->Tyres())).name), Each.laps, Each.time, Each.best,
				Each.home ? TEXT(", home") : TEXT(""), Each.out ? TEXT(", out") : TEXT(""), Cars[Each.car]->Status().Resets);
		}
	}
	else if (Restarted == 0.0 && Elapsed > Won + 1.0)
	{
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Car);
		TakePicture(TEXT("results.png"));
		Restarted = -1.0;
	}
	else if (Restarted < 0.0 && GFrameCounter > PictureFrame + 5)
	{
		NewRound();
		Restarted = Elapsed;
	}
	else if (Restarted > 0.0 && Elapsed > Restarted + 1.0)
	{
		bool bReady = !Decided() && !RoundOver();
		for (const ADHCar* Each : Cars)
		{
			const FDHCarStatus Now = Each->Status();
			bReady &= Now.HeldFor > 0.0 && Now.Laps == 0 && Now.Engine >= 1.0 && FMath::Abs(Now.Speed) < 0.5;
		}
		Rounds += bReady ? TEXT("everybody's back on the grid\n") : TEXT("FAILED: not everybody's back on the grid\n");
		return true;
	}
	return false;
}

void ADHGameMode::RunTest(float DeltaSeconds)
{
	const FDHCarStatus Now = Car->Status();
	MostSideways = FMath::Max(MostSideways, FMath::Abs(Now.Sideways));
	FurthestOut = FMath::Max(FurthestOut, FMath::Abs(Now.Lateral));
	MostLean = FMath::Max(MostLean, FMath::Abs(Now.Lean));
	if (Now.Laps > LapsSeen)
	{
		LapsSeen = Now.Laps;
		UE_LOG(LogDemolitionHill, Display, TEXT("lap %d: %.2f s"), Now.Laps, Now.LastLap);
	}
	// On the straight, in the turn, the car itself from close by, and the whole place.
	const double Moments[] = {3.0, 11.0, 14.0, 16.0, 18.0, 20.0};
	const TCHAR* Names[] = {TEXT("straight.png"), TEXT("turn.png"), TEXT("close.png"), TEXT("close2.png"), TEXT("wide.png"), TEXT("stand.png")};
	if (!bBrakesSeen && Elapsed > 4.0 && !Car->bSideCamera && Car->Brakes())
	{
		bBrakesSeen = true;
		TakePicture(TEXT("brakes.png"));
	}
	if (!Car->bRunAmok && Won == 0.0 && Pictures < UE_ARRAY_COUNT(Moments))
	{
		Car->bSideCamera = (Pictures == 2 || Pictures == 3) && Elapsed > Moments[Pictures] - 1.0;
		if (Pictures >= 4 && Views < Pictures - 3 && Elapsed > Moments[Pictures] - 1.5)
		{
			++Views;
			if (Views == 1)
			{
				if (Session->Playing().Eight())
				{
					Look(FVector(-2000.0, -11500.0, 9500.0), FVector(0.0, 600.0, 0.0));
				}
				else if (Session->Playing().Road())
				{
					Look(FVector(-15500.0, 3000.0, 9500.0), FVector(-500.0, 400.0, 0.0));
				}
				else if (Session->Playing().County())
				{
					const dh::port::OvalTrack Loop = dh::port::OvalTrack::county_loop();
					FBox All(ForceInit);
					for (int32 i = 0; i < 100; ++i)
					{
						All += DHConvert::Position(Loop.pose_at(Loop.lap_length() * i / 100.0, 0.0).origin);
					}
					Look(All.GetCenter() + FVector(-All.GetExtent().X * 1.35, 0.0, All.GetExtent().GetMax() * 0.75), All.GetCenter());
				}
				else
				{
					Look(FVector(-9500.0, 3000.0, 1500.0), FVector(3000.0, 0.0, 0.0));
				}
			}
			else
			{
				if (Session->Playing().Eight())
				{
					Look(FVector(600.0, -4300.0, 520.0), FVector(0.0, 0.0, 0.0));  // the crossing, from the stand
				}
				else if (Session->Playing().Road())
				{
					Look(FVector(-1200.0, 3800.0, 420.0), FVector(3800.0, -200.0, 300.0));  // over the infield at the bends before the straight's end
				}
				else if (Session->Playing().County())
				{
					// The first crates, from the way they're come at.
					const dh::port::OvalTrack Loop = dh::port::OvalTrack::county_loop();
					const double There = Field->Arcade.crates()[0].on.along;
					Look(DHConvert::Position(Loop.pose_at(There - 11.0, 3.0).origin) + FVector(0.0, 0.0, 190.0), DHConvert::Position(Loop.pose_at(There, 0.0).origin) + FVector(0.0, 0.0, 90.0));
				}
				else
				{
					Look(FVector(-1500.0, -3400.0, 220.0), FVector(500.0, -5000.0, 380.0));
				}
			}
		}
		if (Elapsed > Moments[Pictures])
		{
			TakePicture(Names[Pictures++]);
			bBackToCar = Pictures == UE_ARRAY_COUNT(Moments);
		}
	}
	else
	{
		Car->bSideCamera = false;
		if (bBackToCar && Elapsed > Moments[Pictures - 1] + 0.5)
		{
			bBackToCar = false;
			GetWorld()->GetFirstPlayerController()->SetViewTarget(Car);
		}
	}
	if (Car->bShowOff && Slides == 0)
	{
		Sliding += FMath::Abs(Now.Sideways) > 20.0 ? DeltaSeconds : 0.0f;
		SlidAt = Car->GetActorLocation();
		if (Sliding > 0.6f)
		{
			TakePicture(TEXT("slide.png"));
			Slides = 1;
		}
	}
	else if (Car->bShowOff && Slides < 4 && Elapsed > Moments[UE_ARRAY_COUNT(Moments) - 1] + 1.0 + Slides)
	{
		// What it left on the track, from above, once the smoke is gone.
		if (Slides == 1)
		{
			Look(SlidAt + FVector(-500.0, 0.0, 700.0), SlidAt);
		}
		else if (Slides == 2)
		{
			TakePicture(TEXT("marks.png"));
		}
		else
		{
			GetWorld()->GetFirstPlayerController()->SetViewTarget(Car);
		}
		++Slides;
	}
	if (Car->bRunAmok)
	{
		// The first real crash as it happens; then it's hit until it's done for, and fixed.
		struct FMoment
		{
			float At;  // s after the crash
			const TCHAR* Picture;
			double Nose, Tail;  // N s
			bool bFix;
		};
		const FMoment Script[] = {{0.0f, TEXT("folds.png"), 0.0, 0.0, false}, {0.04f, TEXT("folds2.png"), 0.0, 0.0, false}, {0.12f, TEXT("crash.png"), 0.0, 0.0, false}, {1.0f, TEXT("crash2.png"), 0.0, 0.0, false},
			{1.2f, nullptr, 20000.0, 0.0, false}, {2.4f, TEXT("hanging.png"), 0.0, 0.0, false},
			{2.6f, nullptr, 40000.0, 40000.0, false}, {2.85f, TEXT("flying.png"), 0.0, 0.0, false},
			{3.2f, nullptr, 40000.0, 0.0, false}, {3.5f, nullptr, 40000.0, 0.0, false}, {3.8f, nullptr, 40000.0, 0.0, false},
			{6.5f, TEXT("dead.png"), 0.0, 0.0, false}, {6.8f, nullptr, 0.0, 0.0, true}, {8.0f, TEXT("fixed.png"), 0.0, 0.0, false}};
		if (Crashed > 0.0f || Now.Engine < 0.97)
		{
			Crashed += DeltaSeconds;
			if (ScriptStep < UE_ARRAY_COUNT(Script) && Crashed > Script[ScriptStep].At)
			{
				const FMoment& Moment = Script[ScriptStep++];
				if (Moment.Picture)
				{
					TakePicture(Moment.Picture);
				}
				if (Moment.Nose > 0.0)
				{
					Car->Knock(true, Moment.Nose);
				}
				if (Moment.Tail > 0.0)
				{
					Car->Knock(false, Moment.Tail);
				}
				if (Moment.bFix)
				{
					UE_LOG(LogDemolitionHill, Display, TEXT("before fixing: engine %.0f%%"), Now.Engine * 100.0);
					Car->PutBack();
				}
			}
		}
		Car->bSideCamera = Crashed > 0.0f;
	}
	if (Car->bRunAmok ? Crashed < 8.5f && Elapsed < CrashTestTime : Laps() > 0 ? !RaceTested() : Now.Laps < TestLaps && Elapsed < TestTimeLimit)
	{
		return;
	}
	FString Report = FString::Printf(
		TEXT("laps %d of %d, last %.2f s\nsteps %lld in %.1f s\nmost sideways %.1f deg, furthest off centre %.2f m, most lean %.1f deg\n"),
		LapsSeen, TestLaps, Now.LastLap, Now.Steps, Elapsed, MostSideways, FurthestOut, MostLean);
	for (const ADHCar* Each : Cars)
	{
		const UDHBodywork& Its = Each->Bodywork();
		Report += FString::Printf(TEXT("  knocks %d, hardest %.0f N s and %.0f g, shaken %.0f%%, engine %.0f%%, lost %d pieces and %d windows\n"), Its.Hits(), Its.HardestHit(), Each->WorstCrash(), Each->WorstShake() * 100.0, Its.State().health(dh::damage::kEngine), Its.PiecesLost(), Its.PanesLost());
	}
	if (Items_)
	{
		Report += Items_->Tally() + FString::Printf(TEXT("towed %d times\n"), Towed);
	}
	Finish(Report + Rounds);
}

/** One item after another, for pictures: found, opened, used, and what comes of it. */
void ADHGameMode::RunItemsTest()
{
	constexpr double From = 9.0, Each = 4.0;
	const TPair<double, const TCHAR*> Moments[] = {{0.0, nullptr}, {0.55, TEXT("opening")}, {1.5, TEXT("has")}, {1.7, nullptr}, {1.8, TEXT("used")}, {2.4, TEXT("after")}, {2.6, nullptr}};
	// The hook first, while there's somebody ahead.
	const int32 Order[] = {7, 1, 2, 3, 4, 5, 6, 8, 9, 10};
	const int32 Count = UE_ARRAY_COUNT(Moments);
	const int32 Turn = ItemStep / Count;
	if (Turn >= int32(UE_ARRAY_COUNT(Order)))
	{
		Finish(Items_->Tally());
		return;
	}
	const int32 Item = Order[Turn];
	Car->bScripted = true;  // it waits for us
	const auto& [At, Name] = Moments[ItemStep % Count];
	if (Elapsed < From + Turn * Each + At)
	{
		return;
	}
	if (Name)
	{
		TakePicture(*FString::Printf(TEXT("item%02d-%s.png"), Item, Name));
	}
	else if (ItemStep % Count == 6)
	{
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Car);
	}
	else
	{
		if (ItemStep % Count == 3 && FParse::Param(FCommandLine::Get(), TEXT("closeup")))
		{
			const bool bAhead = (Item >= 3 && Item <= 5) || Item == 7;
			ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>();
			Camera->GetRootComponent()->SetMobility(EComponentMobility::Movable);
			const FVector Eye = bAhead ? FVector(-250.0, 330.0, 210.0) : FVector(-720.0, 330.0, 200.0);
			const FTransform Aim((FVector(bAhead ? 900.0 : -200.0, 0.0, 30.0) - Eye).Rotation(), Eye);
			Camera->SetActorTransform(Aim * Car->GetActorTransform());
			if (Item != 2)  // a slick stays where it is
			{
				Camera->AttachToComponent(Car->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
			}
			GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
		}
		FScopeLock Hold(&Field->Lock);
		dh::port::Arcade& All = Field->Arcade;
		if (ItemStep % Count == 0)
		{
			All.give(Field->Me, static_cast<dh::port::Loot>(Item));
		}
		else if (ItemStep % Count == 3)
		{
			const bool bDone = All.use(Field->Me, Field->Race, Item == int32(dh::port::Loot::Tire));
			UE_LOG(LogDemolitionHill, Display, TEXT("%s %s"), UTF8_TO_TCHAR(dh::port::loot(static_cast<dh::port::Loot>(Item)).name), bDone ? TEXT("used") : TEXT("can't be used now"));
		}
	}
	++ItemStep;
}
