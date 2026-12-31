// SPDX-License-Identifier: GPL-3.0-or-later
// What the menus say and do.
#include "DHGameMode.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealEngine.h"

#include "DHControls.h"
#include "DHMenu.h"
#include "DHMods.h"
#include "DHNet.h"
#include "DHPicture.h"
#include "DHSettings.h"
#include "DHShowroom.h"
#include "DHSound.h"
#include "DHTrackMap.h"
#include "DHTracks.h"
#include "DHUpdates.h"

namespace
{
	constexpr double ReloadAfter = 0.7;  // s, so going past a track doesn't load it
	constexpr const TCHAR* DriverRow = TEXT("Driver");
	constexpr int32 CodeRow = 2;  // of the page for playing together
	constexpr const TCHAR* AboutSettings = TEXT("Sound, picture and controls.");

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
	FDHMenuRow Typing(const TCHAR* Name, const TCHAR* Note, TFunction<FString()> Value, TFunction<void(const FString&)> Type)
	{
		FDHMenuRow Row;
		Row.Name = Name;
		Row.Note = Note;
		Row.Value = MoveTemp(Value);
		Row.Type = MoveTemp(Type);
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
		TEXT("Low poly models by Daniel Zhabotinsky, licensed under CC BY 4.0 (creativecommons.org/licenses/by/4.0). Changed: resized, cut into panels, wheels added, textures recompressed."),
		TEXT("Chapman '73 - sketchfab.com/3d-models/f30b644b59b54e809355009dce463d47"),
		TEXT("Doutrive '78 - sketchfab.com/3d-models/30700a84311c4bea9ef722f0773ce92a"),
		TEXT("Fairheaven SW '84 - sketchfab.com/3d-models/aa0becb6e854422596cac6b21bf79787"),
		TEXT("Tiara GT '83 Tuned - sketchfab.com/3d-models/59a0eaaa2af144b2956957e7032d0221"),
		TEXT("Shvan 92 Custom - sketchfab.com/3d-models/46ebb084bed64843b8311d87fb0459d4"),
		TEXT("Phoenix 455 '71 - sketchfab.com/3d-models/955edc733c6d44fabc0ad7c246a15896"),
		TEXT("Lightbody '90 MD Pickup (the truck) - sketchfab.com/3d-models/3b3ac59245c44872b06ad85673be9643"),
		TEXT("#Trailer"),
		TEXT("\"Trailer\" by jimbogies, licensed under CC BY 4.0 - sketchfab.com/3d-models/b2dd63b6c34d4a3a934abcafa6924b98. Changed: resized, ramp cut loose, our own wheels, textures recompressed."),
		TEXT("#Drivers"),
		TEXT("Made with the people, clothes and hair of MakeHuman by Data Collection AB, Joel Palmius, Jonas Hauquier and its community (CC0) - makehumancommunity.org"),
		TEXT("Their company at the fair, cigarettes and all, follows Jim Smith's Demolition Hill (GPL 3.0 or later) - github.com/benzmac16v/demolition-hill"),
		TEXT("#Career"),
		TEXT("Its rules, prices and leagues follow the career mode of Jim Smith's Demolition Hill (GPL 3.0 or later) - github.com/benzmac16v/demolition-hill"),
		TEXT("#Tyres"),
		TEXT("What each set does on each kind of ground, and its tread, follow Jim Smith's Demolition Hill (GPL 3.0 or later) - github.com/benzmac16v/demolition-hill"),
		TEXT("#Arcade races"),
		TEXT("The idea, the items, their rules and the recipes for their noises follow the arcade mode of Jim Smith's Demolition Hill (GPL 3.0 or later) - github.com/benzmac16v/demolition-hill"),
		TEXT("#Track editor"),
		TEXT("The idea, the scenery to put down and the tracks' files follow the track editor of Jim Smith's Demolition Hill (GPL 3.0 or later) - github.com/benzmac16v/demolition-hill"),
		TEXT("#Mods and paint jobs"),
		TEXT("The idea, the files of a mod, how a paint job goes round a car and how accessories are put together and come loose follow the mods of Jim Smith's Demolition Hill (GPL 3.0 or later) - github.com/benzmac16v/demolition-hill"),
		TEXT("#Joining by code"),
		TEXT("Follows Jim Smith's Demolition Hill (GPL 3.0 or later) - github.com/benzmac16v/demolition-hill. It runs on iroh by n0, inc. (MIT or Apache 2.0) and its public servers - iroh.computer"),
		TEXT("#Engines"),
		TEXT("Close up they run on a gas simulation adapted from Firing Order, copyright 2026 Meenic, MIT License - github.com/Meenic/firing-order"),
		TEXT("#Sounds"),
		TEXT("Recordings from freesound.org, all given to the public domain (CC0) by:"),
		TEXT("221Beimesche, audible-edge, BenParamoreAudio, brunoboselli, bsumusictech, CaptainYulef, CogFireStudios, craigsmith, deleted_user_2104797, egomassive, EntoClash, Feed_, FoolBoyMedia, iwanPlays, jessepash, jonsept, kmyers1316, kyles, Logicogonist, magnuswaker, mcpable, mickyman5000, nmscher, OBXJohn, qubodup, RadioCounseling, RangoAnimations, ronnyver, squareal, Stereo Surgeon, thecommondanger, xkeril and zaneclampett"),
		TEXT("#Ground and sky"),
		TEXT("Textures from ambientCG.com and polyhaven.com, night sky by Greg Zaal at Poly Haven (all CC0)"),
		TEXT("#Upscaling"),
		TEXT("AMD FidelityFX Super Resolution and Anti-Lag 2, copyright Advanced Micro Devices, Inc. - gpuopen.com"),
		TEXT("#Lettering"),
		TEXT("Racing numbers drawn from Noto Sans by The Noto Project Authors (SIL Open Font License 1.1)"),
		TEXT("Paint jobs drawn with Alfa Slab One by The Alfa Slab Project Authors and Barlow Condensed by The Barlow Project Authors (both SIL Open Font License 1.1)"),
		TEXT("#The game"),
		TEXT("Demolition Hill and its contributors. The code is free software under the GNU General Public License, version 3 or later; our own art is CC BY-SA 4.0."),
		TEXT("#Unreal Engine"),
		TEXT("Demolition Hill uses Unreal\u00AE Engine. Unreal\u00AE is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere. Unreal\u00AE Engine, Copyright 1998 - 2026, Epic Games, Inc. All rights reserved."),
	};

	FDHMenuRow GearboxRow()
	{
		return Choice(TEXT("Gearbox"), TEXT("Automatic: it shifts for you, and the brake is reverse too. Manual: you do, through four gears that pull harder and run out sooner. Shift down in time for a bend, and don't try to pull away in fourth."), [] {
			return FString(UDHUserSettings::Get()->bManual ? TEXT("Manual") : TEXT("Automatic"));
		}, [](int32) {
			UDHUserSettings* Settings = UDHUserSettings::Get();
			Settings->bManual = !Settings->bManual;
			Settings->SaveSettings();
		});
	}
	FDHMenuRow HelpRow()
	{
		return Choice(TEXT("Driving help"), TEXT("Pedals: eases spinning wheels and locked brakes, and the steering is all yours. Everything: catches slides for you as well. None: it's only you and the car."), [] {
			switch (dh::port::Help(UDHUserSettings::Get()->DrivingHelp))
			{
			case dh::port::Help::Off: return FString(TEXT("None"));
			case dh::port::Help::Full: return FString(TEXT("Everything"));
			default: return FString(TEXT("Pedals"));
			}
		}, [](int32 By) {
			UDHUserSettings* Settings = UDHUserSettings::Get();
			Settings->DrivingHelp = Around(Settings->DrivingHelp, By, int32(dh::port::Help::Count));
			Settings->SaveSettings();
		});
	}
	FDHMenuRow ViewRow()
	{
		return Choice(TEXT("View"), *FString::Printf(TEXT("While you drive, %s or %s on a gamepad changes it too."), *DHControls::Keys(EDHAction::View, false), *DHControls::Keys(EDHAction::View, true)), [] {
			return FString(UDHUserSettings::Get()->bInside ? TEXT("From the driver's seat") : TEXT("From behind the car"));
		}, [](int32) {
			UDHUserSettings* Settings = UDHUserSettings::Get();
			Settings->bInside = !Settings->bInside;
			Settings->SaveSettings();
		});
	}
}

FDHMenuPage ADHGameMode::MainPage()
{
	FDHMenuPage Page;
	Page.Title = TEXT("DEMO HILL");
	const FDHUpdates& Updates = *Session->Updates;
	const bool bNews = Updates.State() != FDHUpdates::EState::Unknown && !Updates.Newer().IsEmpty() && !Updates.Back();
	Page.Under = bNews ? FString::Printf(TEXT("Version %s is out: Updates, at the bottom"), *Updates.Newer()) : FString(TEXT("King of the hill demolition derby"));
	Page.Rows.Add(Action(TEXT("Start"), DHControls::Summary(), [this] {
		Session->bInMenu = false;
		Session->MenuRow = 0;
		LoadAgain(TEXT("Loading..."));
	}));
	Page.Rows.Add(Action(TEXT("Career"), TEXT("Buy a car, win money with it and keep it running, from somebody's back field to the national final. Damage stays until you've paid for it."), [this] {
		ShowMine();
		Menu->Show(CareerPage());
	}));
	Page.Rows.Add(Action(TEXT("Play together"), TEXT("With friends, each at their own PC: on the same network, or on the same VPN."), [this] { Menu->Show(TogetherPage()); }));
	AddCarRows(Page);
	AddPlanRows(Page, [this] { return MainPage(); });
	TracksRow = Page.Rows.Num();
	Page.Rows.Add(Action(TEXT("Track editor"), TEXT("Draw tracks of your own, drive them, and race on them with your friends."), [this] {
		DHTracks::Look();
		LookingAt = Session->Choices.OnDrawn() ? Session->Choices.Drawn : LookingAt;
		Menu->Show(TracksPage());
	}));
	AddShopRows(Page, [this] { return MainPage(); });
	Page.Rows.Add(Action(TEXT("Settings"), AboutSettings, [this, Row = Page.Rows.Num()] { Menu->Show(SettingsPage([this, Row] { Menu->Show(MainPage(), Row); })); }));
	Page.Rows.Add(Action(TEXT("Credits"), TEXT("Whose cars, trailer and noises these are."), [this] { Menu->Show(CreditsPage()); }));
	if (FDHUpdates::Wanted())
	{
		FDHMenuRow Row = Action(TEXT("Updates"), FString::Printf(TEXT("You have version %s. Playing together, everybody needs the same one."), *FDHUpdates::Running()), [this] { Menu->Show(UpdatesPage()); });
		Row.Value = [this] { return Session->Updates->Says(); };
		UpdatesRow = Page.Rows.Add(Row);
	}
	Page.Rows.Add(Action(TEXT("Quit"), FString(), [] { FPlatformMisc::RequestExit(false); }));
	return Page;
}

void ADHGameMode::ShowChosen()
{
	const FDHChoices& Now = Session->Choices;
	Showroom->Show(Now.Style(), FDHChoices::Paints()[Now.Paint].Color, Now.Person, Now.Tyres, dh::port::Wear(), Now.Job(), Now.Number, Now.Bolted());
}

void ADHGameMode::AddShopRows(FDHMenuPage& Page, TFunction<FDHMenuPage()> Again)
{
	Page.Rows.Add(Action(TEXT("Body shop"), TEXT("Paint jobs, the number on your car, and things to bolt on it."), [this, Again, Row = Page.Rows.Num()] { Menu->Show(ShopPage([this, Again, Row] { Menu->Show(Again(), Row); })); }));
	Page.Rows.Add(Action(TEXT("Mods"), TEXT("Cars, paint jobs, accessories and tracks that players have made, and how to make your own."), [this, Again, Row = Page.Rows.Num()] {
		DHMods::Look();
		Menu->Show(ModsPage([this, Again, Row] { Menu->Show(Again(), Row); }));
	}));
}

FDHMenuPage ADHGameMode::ShopPage(TFunction<void()> Back)
{
	FDHMenuPage Page;
	Page.Title = TEXT("BODY SHOP");
	Page.Under = TEXT("It'll look good till the first corner");
	FDHChoices& It = Session->Choices;
	const auto Changed = [this] {
		Session->Remember();
		ShowChosen();
	};
	Page.Rows.Add(Choice(TEXT("Paint"), TEXT("What's underneath, and all there is without a paint job."), [&It] { return FString(FDHChoices::Paints()[It.Paint].Name); }, [&It, Changed](int32 By) {
		It.Paint = Around(It.Paint, By, FDHChoices::Paints().Num());
		Changed();
	}));
	const dh::port::PaintJob* Now = dh::port::paint_job(It.Job());
	Page.Rows.Add(Choice(TEXT("Paint job"), Now && !Now->about.empty() ? UTF8_TO_TCHAR(Now->about.c_str()) : TEXT("Stripes, flames and worse. Those of your mods come after the ones that everybody has."), [&It] {
		const dh::port::PaintJob* Its = dh::port::paint_job(It.Job());
		return Its ? FString(UTF8_TO_TCHAR(Its->name.c_str())) : FString(TEXT("None"));
	}, [this, &It, Changed, Back](int32 By) {
		const TArray<DHMods::FThing> All = DHMods::PaintJobs();
		const int32 At = All.IndexOfByPredicate([&](const DHMods::FThing& Each) { return Each.Id == It.PaintJob; });
		const int32 Next = Around(At + 1, By, All.Num() + 1) - 1;
		It.PaintJob = Next < 0 ? FString() : All[Next].Id;
		Changed();
		Menu->Show(ShopPage(Back), Menu->Row());  // each has something to say for itself
	}));
	Page.Rows.Add(Choice(TEXT("Number"), TEXT("Some paint jobs show it, and so does the board for the roof."), [&It] { return FString::FromInt(It.Number); }, [&It, Changed](int32 By) {
		It.Number = 1 + Around(It.Number - 1, By, FDHChoices::MostNumber);
		Changed();
	}));
	It.Gear.SetNum(dh::port::kMounts);
	const TCHAR* const Nothing[] = {TEXT("On the roof, till the car's on it."), TEXT("On the hood. It goes where the hood goes."), TEXT("On the trunk, or the back of the roof where there's no such thing."), TEXT("On the front bumper, and part of it from then on."),
		TEXT("On the back bumper, for whoever's behind you."), TEXT("One on each side, between the wheels.")};
	static_assert(UE_ARRAY_COUNT(Nothing) == dh::port::kMounts);
	for (int32 i = 0; i < dh::port::kMounts; ++i)
	{
		const auto Its = [&It, i] { return dh::port::gear(DHMods::Find(dh::port::ModKind::Gear, It.Gear[i])); };
		FString Note = Nothing[i];
		if (const dh::port::Gear* On = Its())
		{
			const FString About = UTF8_TO_TCHAR(On->about.c_str()), Does = UTF8_TO_TCHAR(dh::port::effect_of(*On).c_str());
			Note = About + (About.IsEmpty() || Does.IsEmpty() ? TEXT("") : TEXT(" ")) + (Does.IsEmpty() ? FString() : Does + TEXT("."));
			Note = Note.IsEmpty() ? FString(Nothing[i]) : Note;
		}
		Page.Rows.Add(Choice(UTF8_TO_TCHAR(dh::port::mount_name(static_cast<dh::port::Mount>(i))), *Note, [Its] {
			const dh::port::Gear* On = Its();
			return On ? FString(UTF8_TO_TCHAR(On->name.c_str())) : FString(TEXT("Nothing"));
		}, [this, &It, i, Changed, Back](int32 By) {
			const TArray<DHMods::FThing> All = DHMods::Gear(static_cast<dh::port::Mount>(i));
			const int32 At = All.IndexOfByPredicate([&](const DHMods::FThing& Each) { return Each.Id == It.Gear[i]; });
			const int32 Next = Around(At + 1, By, All.Num() + 1) - 1;
			It.Gear[i] = Next < 0 ? FString() : All[Next].Id;
			Changed();
			Menu->Show(ShopPage(Back), Menu->Row());
		}));
	}
	Page.Back = Back;
	Page.Rows.Add(Action(TEXT("Back"), FString(), Back));
	return Page;
}

FDHMenuPage ADHGameMode::ModsPage(TFunction<void()> Back, const FString& Said)
{
	constexpr int32 MostRows = 12, MostLines = 9;
	FDHMenuPage Page;
	Page.Title = TEXT("MODS");
	const TArray<DHMods::FMod>& All = DHMods::All();
	Page.Under = !Said.IsEmpty() ? Said : All.IsEmpty() ? FString(TEXT("There are none yet")) : FString::Printf(TEXT("%d in your folder"), All.Num());
	const auto Again = [this, Back](const FString& Words = FString()) {
		Session->Choices.Clamp();
		ShowChosen();
		Menu->Show(ModsPage(Back, Words), Menu->Row());
	};
	TArray<FString> Lines;
	for (const DHMods::FMod& Each : All)
	{
		for (const TArray<FString>* Some : {&Each.Troubles, &Each.Notes})
		{
			for (const FString& Line : *Some)
			{
				Lines.Add(Each.Name + TEXT(", ") + Line);
			}
		}
	}
	if (!Lines.IsEmpty())
	{
		Page.Text.Add(TEXT("#Good to know"));
		for (int32 i = 0; i < FMath::Min(Lines.Num(), MostLines); ++i)
		{
			Page.Text.Add(Lines[i]);
		}
		if (Lines.Num() > MostLines)
		{
			Page.Text.Add(FString::Printf(TEXT("And %d more"), Lines.Num() - MostLines));
		}
	}
	for (int32 i = 0; i < FMath::Min(All.Num(), MostRows); ++i)
	{
		const DHMods::FMod& Each = All[i];
		int32 Count[int32(dh::port::ModKind::Count)] = {};
		for (const DHMods::FThing& Thing : Each.Things)
		{
			++Count[int32(Thing.Kind)];
		}
		const int32 Tracks = Each.Tracks.Num();
		FString Has;
		const auto Some = [&Has](int32 Number, const TCHAR* One, const TCHAR* Many) {
			Has += Number == 0 ? FString() : FString::Printf(TEXT("%s%d %s"), Has.IsEmpty() ? TEXT("") : TEXT(", "), Number, Number == 1 ? One : Many);
		};
		Some(Count[0], TEXT("car"), TEXT("cars"));
		Some(Count[1], TEXT("paint job"), TEXT("paint jobs"));
		Some(Count[2], TEXT("accessory"), TEXT("accessories"));
		Some(Tracks, TEXT("track"), TEXT("tracks"));
		FString Note = Has.IsEmpty() ? FString(TEXT("Nothing in it can be used.")) : Has + TEXT(".");
		Note += Each.Author.IsEmpty() ? FString() : TEXT(" By ") + Each.Author + TEXT(".");
		Note += Each.About.IsEmpty() ? FString() : TEXT(" ") + Each.About;
		Page.Rows.Add(Choice(*Each.Name, *Note, [Key = Each.Key] {
			const DHMods::FMod* Its = DHMods::All().FindByPredicate([&](const DHMods::FMod& Any) { return Any.Key == Key; });
			return FString(Its && Its->bOn ? TEXT("On") : TEXT("Off"));
		}, [Again, Key = Each.Key, bOn = Each.bOn](int32) {
			DHMods::Switch(Key, !bOn);
			Again();
		}));
	}
	Page.Rows.Add(Action(TEXT("Add an example"), TEXT("Puts a small mod in your folder, a car, a paint job and an accessory, to use as it is or to take apart and make your own from."), [Again] {
		const FString Trouble = DHMods::AddExample();
		Again(Trouble.IsEmpty() ? FString(TEXT("The example is in your folder")) : Trouble);
	}));
	if (!UDHUserSettings::OnDeck())
	{
		Page.Rows.Add(Action(TEXT("Files"), TEXT("Opens the folder. Put mods there as they come, folders, zips or single files; those for Jim Smith's Demolition Hill work too, as far as this game can."), [] {
			IFileManager::Get().MakeDirectory(*DHMods::Folder(), true);
			FPlatformProcess::ExploreFolder(*FPaths::ConvertRelativePathToFull(DHMods::Folder()));
		}));
	}
	Page.Rows.Add(Action(TEXT("Look again"), TEXT("After you've put something there, or changed a file."), [Again] {
		DHMods::Look();
		Again();
	}));
	Page.Back = Back;
	Page.Rows.Add(Action(TEXT("Back"), FString(), Back));
	return Page;
}

void ADHGameMode::AddCarRows(FDHMenuPage& Page)
{
	FDHChoices& It = Session->Choices;
	const auto Changed = [this] {
		Session->Remember();
		ShowChosen();
	};
	Page.Rows.Add(Choice(TEXT("Car"), TEXT("Heavy ones win the shoving, light ones get there first."), [&It] {
		const dh::port::CarSetup Spec = dh::port::car_setup(static_cast<dh::port::BodyStyle>(It.Style()));
		return FString::Printf(TEXT("%s, %.0f kg"), UTF8_TO_TCHAR(Spec.name), Spec.mass);
	}, [&It, Changed](int32 By) {
		const TArray<DHMods::FThing> Mods = DHMods::Cars();
		constexpr int32 Ours = int32(dh::port::BodyStyle::Count);
		const int32 At = Mods.IndexOfByPredicate([&](const DHMods::FThing& Each) { return Each.Id == It.ModCar; });
		const int32 Next = Around(At < 0 ? It.Car : Ours + At, By, Ours + Mods.Num());
		It.ModCar = Next < Ours ? FString() : Mods[Next - Ours].Id;
		It.Car = Next < Ours ? Next : It.Car;
		Changed();
	}));
	Page.Rows.Add(Choice(TEXT("Paint"), TEXT("It won't stay on for long."), [&It] { return FString(FDHChoices::Paints()[It.Paint].Name); }, [&It, Changed](int32 By) {
		It.Paint = Around(It.Paint, By, FDHChoices::Paints().Num());
		Changed();
	}));
	Page.Rows.Add(Choice(DriverRow, TEXT("Regulars of the fair, every one of them. Smoking is bad for you. So is this."), [&It] { return FString(UTF8_TO_TCHAR(dh::port::person(It.Person).name)); }, [&It, Changed](int32 By) {
		It.Person = Around(It.Person, By, dh::port::kPeople);
		Changed();
	}));
	Page.Rows.Add(GearboxRow());
	Page.Rows.Add(Choice(ADHShowroom::TyresRow, TEXT("Dirt tyres for dry clay, mud tyres for wet, slicks for dry asphalt, rain tyres for wet, and snow tyres for snow. The figure is their grip on this track and in this weather, against the all-terrains. Half of the bots have thought of it."), [this, &It] {
		int32 Paving = It.Paving;
		int32 Weather = It.Weather;
		if (const dh::port::GuestSession* Guest = Net().Visiting())
		{
			Paving = Guest->plan().paving;  // it's the host who says where
			Weather = Guest->plan().weather;
		}
		const FString Name = UTF8_TO_TCHAR(dh::port::tyre_set(static_cast<dh::port::Tyres>(It.Tyres)).name);
		return It.Tyres == 0 ? Name : FString::Printf(TEXT("%s, %s"), *Name, *FDHChoices::TyreGain(It.Tyres, Paving, Weather));
	}, [&It, Changed](int32 By) {
		It.Tyres = Around(It.Tyres, By, dh::port::kTyreSets);
		Changed();
	}));
}

void ADHGameMode::AddPlanRows(FDHMenuPage& Page, TFunction<FDHMenuPage()> Again)
{
	FDHChoices& It = Session->Choices;
	const auto Reload = [this] {
		Session->Remember();
		ReloadAt = FPlatformTime::Seconds() + ReloadAfter;
	};
	Page.Rows.Add(Choice(TEXT("Track"), TEXT("Clay slides, asphalt grips, snow does neither for long."), [&It] {
		const TCHAR* Names[] = {TEXT("Clay"), TEXT("Asphalt"), TEXT("Snow")};
		return FString(Names[It.Paving]);
	}, [&It, Reload](int32 By) {
		It.Paving = Around(It.Paving, By, 3);
		Reload();
	}));
	Page.Rows.Add(Choice(TEXT("Time"), TEXT("Under the lights, in the last of the sun, or before the fair opens."), [&It] { return FString(FDHChoices::TimeName(It.Time)); }, [&It, Reload](int32 By) {
		It.Time = Around(It.Time, By, int32(dh::port::Daytime::Count));
		Reload();
	}));
	Page.Rows.Add(Choice(TEXT("Weather"), TEXT("Rain makes asphalt slippery and clay greasy, and stands in puddles that are worse. In snow it just snows harder. Fog hides who's coming."), [&It] { return FString(FDHChoices::WeatherName(It.Weather, It.Paving)); }, [&It, Reload](int32 By) {
		It.Weather = Around(It.Weather, By, int32(dh::port::Weather::Count));
		Reload();
	}));
	// Only about the one that's chosen.
	const TCHAR* About[] = {
		TEXT("Catch the trailer, drive up its ramp and stay there for a lap. If your engine dies you can come back in, just ahead of the truck."),
		TEXT("Be the first to have gone round often enough."),
		TEXT("A race on a track that crosses itself: look both ways."),
		TEXT("Run into everybody, and be the last one running. A minute without a hit and you're out."),
		TEXT("A race with seven bends, left and right. Brake before them, and take them wide, close and wide again."),
		TEXT("A race with crates across the track. Smash one for something to throw, spill, burn or hide behind. Wrecks get towed back in."),
	};
	static_assert(UE_ARRAY_COUNT(About) == int32(EDHGame::Count));
	Page.Rows.Add(Choice(TEXT("Game"), About[int32(It.Game)], [&It] {
		const TCHAR* Names[] = {TEXT("King of the hill"), TEXT("Race"), TEXT("Figure 8"), TEXT("Demo derby"), TEXT("Road course"), TEXT("Arcade race")};
		return FString(Names[It.Game]);
	}, [this, &It, Again](int32 By) {
		It.Game = Around(It.Game, By, int32(EDHGame::Count));
		Session->Remember();
		Menu->Show(Again(), Menu->Row());  // with the laps or without
	}));
	if (It.Arcade() || It.Game == int32(EDHGame::Race))
	{
		Page.Rows.Add(Choice(TEXT("Circuit"), It.Arcade() ? TEXT("Where the crates are: a long loop through the county that's made for it, one of the tracks you know, or one that was drawn in the track editor.") : TEXT("The oval, or a track that was drawn in the track editor."), [&It]() -> FString {
			if (const DHTracks::FEntry* Own = It.OnDrawn() ? DHTracks::Find(It.Drawn) : nullptr)
			{
				return DHTracks::Name(Own->Track);
			}
			if (!It.Arcade())
			{
				return TEXT("Oval");
			}

			const TCHAR* Names[] = {TEXT("County loop"), TEXT("Oval"), TEXT("Figure 8"), TEXT("Road course")};
			static_assert(UE_ARRAY_COUNT(Names) == FDHChoices::Circuits);
			return FString(Names[It.Circuit]);
		}, [this, &It](int32 By) {
			// The ones that are always there, then those that were drawn and can be raced.
			TArray<FString> Own;
			for (const DHTracks::FEntry& Each : DHTracks::All())
			{
				if (Each.Trouble.IsEmpty())
				{
					Own.Add(Each.Key);
				}
			}
			const int32 Always = It.Arcade() ? FDHChoices::Circuits : 1;
			const int32 Now = It.Drawn.IsEmpty() ? (It.Arcade() ? It.Circuit : 0) : Always + FMath::Max(Own.Find(It.Drawn), 0);
			const int32 Next = Around(Now, By, Always + Own.Num());
			It.Drawn = Next < Always ? FString() : Own[Next - Always];
			It.Circuit = It.Arcade() && Next < Always ? Next : It.Circuit;
			It.TakeUsualLaps();
			Session->Remember();
		}));
	}
	if (It.Racing())
	{
		Page.Rows.Add(Choice(TEXT("Laps"), TEXT("Whoever has done them first wins. The others are home when they next cross the line."), [&It] { return FString::FromInt(It.RaceLaps()); }, [this, &It](int32 By) {
			static const int32 Steps[] = {1, 2, 3, 5, 10, 15, 25, 50};
			int32 At = 0;
			while (At < UE_ARRAY_COUNT(Steps) - 1 && Steps[At] < It.RaceLaps())
			{
				++At;
			}
			// From one in between it's up to the next.
			const bool bBetween = By > 0 && Steps[At] > It.RaceLaps();
			(It.Arcade() ? It.ArcadeLaps : It.Laps) = Steps[bBetween ? At : Around(At, By, UE_ARRAY_COUNT(Steps))];
			Session->Remember();
		}));
	}
	Page.Rows.Add(Choice(TEXT("Others"), TEXT("How many bots to share the track with."), [&It] { return It.Bots > 0 ? FString::FromInt(It.Bots) : FString(TEXT("None")); }, [this, &It](int32 By) {
		It.Bots = Around(It.Bots, By, FDHChoices::MostBots + 1);
		Session->Remember();
	}));
	Page.Rows.Add(Choice(TEXT("They drive"), TEXT("Politely: they keep off you, and give way where the 8 crosses. Rough: they lean on you, shove now and then, and mostly just go. Mean: they come for you. In a derby they all ram each other, and this is how hard."), [&It] {
		const TCHAR* Names[] = {TEXT("Politely"), TEXT("Rough"), TEXT("Mean")};
		return FString(Names[It.Rough]);
	}, [this, &It](int32 By) {
		It.Rough = Around(It.Rough, By, 3);
		Session->Remember();
	}));
}

FDHMenuPage ADHGameMode::TogetherPage()
{
	FDHMenuPage Page;
	Page.Title = TEXT("TOGETHER");
	Page.Under = Net().Trouble.IsEmpty() ? FString(TEXT("One of you hosts, the others join")) : Net().Trouble;
	FDHChoices& It = Session->Choices;
	const auto Join = [this](const FString& Where) {
		Net().Trouble.Reset();
		Session->Choices.Clamp();
		Session->Remember();
		const dh::port::Address To = dh::port::read_address(TCHAR_TO_UTF8(*Where));
		const std::string Code = dh::port::read_code(TCHAR_TO_UTF8(*Where));
		if (!Code.empty())
		{
			const bool bLooking = Net().JoinByCode(Code.c_str(), Session->Choices.Name, MyLook());
			Menu->Show(bLooking ? LobbyPage() : TogetherPage(), bLooking ? 0 : Menu->Row());
		}
		else if (To == 0)
		{
			Net().Trouble = TEXT("Neither a code, like BCDFG-23456, nor an address, like 192.168.1.20");
			Menu->Show(TogetherPage(), Menu->Row());
		}
		else if (Net().Join(To, Session->Choices.Name, MyLook()))
		{
			Menu->Show(LobbyPage());
		}
	};
	Page.Rows.Add(Typing(TEXT("Your name"), TEXT("What the others see above your car."), [&It] { return It.Name; }, [&It](const FString& New) { It.Name = New.Left(dh::port::kMostNameLetters); }));
	Page.Rows.Add(Action(TEXT("Host a game"), TEXT("The round runs on your PC. Your friends join with the code you get, from anywhere: free public servers help them find you and see both your internet addresses, but not what's sent. Windows may ask whether others may reach the game: say yes for the kind of network you're on."), [this] {
		Net().Trouble.Reset();
		Session->Choices.Clamp();
		Session->Remember();
		if (Net().StartHosting(Session->Choices.Name, MyLook()))
		{
			Menu->Show(LobbyPage());
		}
		else
		{
			Net().Trouble = FString::Printf(TEXT("Port %d is taken. Is another game being hosted on this PC?"), int32(dh::port::kNetPort));
			Menu->Show(TogetherPage(), Menu->Row());
		}
	}));
	Page.Rows.Add(Typing(TEXT("Code or address"), TEXT("The host's lobby shows them. The code works from anywhere, an address on the same network or VPN. Ctrl+V pastes it."), [&It] { return It.Address; }, [&It](const FString& New) {
		It.Address.Reset();
		for (const TCHAR Letter : New.Left(21))
		{
			if (FChar::IsDigit(Letter) || (Letter < 128 && FChar::IsAlpha(Letter)) || Letter == TEXT('.') || Letter == TEXT(':') || Letter == TEXT('-'))
			{
				It.Address += FChar::ToUpper(Letter);
			}
		}
	}));
	Page.Rows.Last().bCode = true;
	Page.Rows.Last().Go = [this, Join] { Join(Session->Choices.Address); };
	Page.Rows.Add(Action(TEXT("Join"), TEXT("Goes to that game."), Page.Rows.Last().Go));
	for (const FDHNet::FFound& Each : Net().Found())
	{
		const dh::port::Found& Game = Each.Game;
		const FString Where = dh::port::write_address(Game.at).c_str();
		const FString Name = UTF8_TO_TCHAR(Game.name.c_str());
		const FString Note = !Game.same_version() ? FString::Printf(TEXT("They have version %s and you have %s. Update to play together."), UTF8_TO_TCHAR(Game.version.c_str()), UTF8_TO_TCHAR(dh::port::kNetVersion))
			: FString::Printf(TEXT("%s. %d %s there%s."), *Where, Game.players, Game.players == 1 ? TEXT("is") : TEXT("are"), Game.playing ? TEXT(", in the middle of a round") : TEXT(""));
		Page.Rows.Add(Action(*(TEXT("Join ") + Name), Note, [Join, Where] { Join(Where); }));
	}
	Page.Back = [this] {
		Net().Trouble.Reset();
		Session->Choices.Clamp();
		Session->Remember();
		Menu->Show(MainPage(), 2);
	};
	Page.Rows.Add(Action(TEXT("Back"), FString(), Page.Back));
	return Page;
}

FDHMenuPage ADHGameMode::LobbyPage()
{
	FDHMenuPage Page;
	Page.Title = TEXT("LOBBY");
	const dh::port::HostSession* Host = Net().Hosting();
	const dh::port::GuestSession* Guest = Net().Visiting();
	Page.Back = [this] { LeaveTogether(); };
	if (Net().Searching())
	{
		Page.Under = FString::Printf(TEXT("Looking for %s... It can take half a minute."), *Net().Code());
		Page.Rows.Add(Action(TEXT("Give up"), FString(), Page.Back));
		return Page;
	}
	if (Guest && !Guest->in())
	{
		Page.Under = FString::Printf(TEXT("Joining %s..."), Net().Code().IsEmpty() ? *FString(dh::port::write_address(Guest->host()).c_str()) : *Net().Code());
		Page.Rows.Add(Action(TEXT("Give up"), FString(), Page.Back));
		return Page;
	}
	if (!Host && !Guest)
	{
		return TogetherPage();
	}
	const std::vector<dh::port::Player>& All = Host ? Host->players() : Guest->players();
	Page.Under = Host ? TEXT("You're the host: start when everybody's here") : Guest->playing() ? TEXT("They're in the middle of a round: you're in the next one") : TEXT("The host starts the round");
	Page.Text.Add(FString::Printf(TEXT("#Here (%d)"), int32(All.size())));
	for (const dh::port::Player& Each : All)
	{
		const dh::port::CarSetup Its = dh::port::car_setup(static_cast<dh::port::BodyStyle>(dh::port::style_in(Each.look.outfit, Each.look.style)));
		Page.Text.Add(FString::Printf(TEXT("%s%s  -  %s, %d %s"), UTF8_TO_TCHAR(Each.name.c_str()), Each.id == 0 ? TEXT(" (host)") : TEXT(""), UTF8_TO_TCHAR(Its.name), Each.points, Each.points == 1 ? TEXT("point") : TEXT("points")));
	}
	if (Host)
	{
		Page.Text.Add(Net().Code().IsEmpty() ? TEXT("#Your friends join at") : TEXT("#Friends on your network or VPN also join at"));
		const TArray<FString> Addresses = Net().Addresses();
		Page.Text.Add(Addresses.IsEmpty() ? FString(TEXT("This PC isn't on a network")) : FString::Join(Addresses, TEXT("   or   ")));
		Page.Rows.Add(Action(TEXT("Start"), DHControls::Summary(), [this] { StartTogether(); }));
		if (!Net().Code().IsEmpty())
		{
			FDHMenuRow Row = Action(TEXT("Code"), TEXT("Your friends type it under Play together, wherever they are. Enter copies it. It's good for this lobby only, and whoever has it can join."), [this] {
				FPlatformApplicationMisc::ClipboardCopy(*Net().Code());
				CopiedAt = FPlatformTime::Seconds();
			});
			Row.Value = [this] {
				const FDHLink::EState State = Net().LinkState();
				return FPlatformTime::Seconds() - CopiedAt < 1.5 ? FString(TEXT("Copied")) : State == FDHLink::EState::Ready ? Net().Code() : State == FDHLink::EState::Starting ? FString(TEXT("Getting one...")) : FString(TEXT("No internet"));
			};
			Page.Rows.Add(Row);
		}
	}
	else
	{
		const dh::port::Plan& Plan = Guest->plan();
		const FString Drawn = Plan.own.any() ? DHTracks::Name(Plan.own) : FString();
		const TCHAR* Pavings[] = {TEXT("clay"), TEXT("asphalt"), TEXT("snow")};
		Page.Text.Add(TEXT("#Next round"));
		Page.Text.Add(FString::Printf(TEXT("%s on %s, %s, %s, %d bots"), Plan.hill ? TEXT("King of the hill") : Plan.derby ? TEXT("Demo derby") : *FString::Printf(TEXT("%s over %d %s"), *((Plan.arcade ? FString(TEXT("Arcade race, ")) : FString()) + (!Drawn.IsEmpty() ? *Drawn : Plan.county ? TEXT("County loop") : Plan.eight ? TEXT("Figure 8") : Plan.road ? TEXT("Road course") : Plan.arcade ? TEXT("Oval") : TEXT("Race"))), Plan.laps, Plan.laps == 1 ? TEXT("lap") : TEXT("laps")), Pavings[Plan.paving], *FString(FDHChoices::TimeName(Plan.time)).ToLower(), *FString(FDHChoices::WeatherName(Plan.weather, Plan.paving)).ToLower(), Plan.bots));
	}
	AddCarRows(Page);
	if (Guest && Guest->plan().own.any() && !DHTracks::All().ContainsByPredicate([Guest](const DHTracks::FEntry& Each) { return Each.Track.same(Guest->plan().own); }))
	{
		Page.Rows.Add(Action(TEXT("Keep the track"), TEXT("Somebody drew this one. Keeps it with yours, to race on or to change."), [this] {
			if (const dh::port::GuestSession* Still = Net().Visiting())
			{
				FString Key;
				DHTracks::Save(Still->plan().own, Key);
			}
		}));
	}
	if (Host)
	{
		AddPlanRows(Page, [this] { return LobbyPage(); });
	}
	AddShopRows(Page, [this] { return LobbyPage(); });
	Page.Rows.Add(Action(TEXT("Settings"), AboutSettings, [this, Row = Page.Rows.Num()] { Menu->Show(SettingsPage([this, Row] { Menu->Show(LobbyPage(), Row); })); }));
	Page.Rows.Add(Action(TEXT("Leave"), Host ? TEXT("Ends the game for everybody.") : TEXT(""), Page.Back));
	// Not by accident, with others about.
	Page.Back = nullptr;
	return Page;
}

void ADHGameMode::RunLobby()
{
	if (!Menu || FramesToLoad > 0)
	{
		return;
	}
	FString Now;
	const bool bLobby = Menu->Title() == TEXT("LOBBY");
	const bool bTogether = Menu->Title() == TEXT("TOGETHER");
	if (dh::port::HostSession* Host = Net().Hosting())
	{
		Host->set_look(MyLook());
		Host->set_plan(MyPlan());
	}
	if (dh::port::GuestSession* Guest = Net().Visiting())
	{
		Guest->set_look(MyLook());
	}
	if (bTogether)
	{
		Net().Seek();
	}
	if (!bLobby && !bTogether)
	{
		LobbyShown.Reset();
		RowsShown = 0;
		return;
	}
	const FDHMenuPage Page = bLobby ? LobbyPage() : TogetherPage();
	Now = Page.Title + Page.Under + FString::Join(Page.Text, TEXT("|"));
	for (const FDHMenuRow& Row : Page.Rows)
	{
		Now += Row.Name + (Row.Type ? TEXT("") : *Row.Note);
	}
	if (Now != LobbyShown)
	{
		// Games found come and go above the last row.
		const bool bOnLast = bTogether && Menu->Row() == RowsShown - 1;
		// A code that led nowhere is there to be put right.
		const int32 Row = bLobby && Page.Title == TEXT("TOGETHER") ? CodeRow : bOnLast ? Page.Rows.Num() - 1 : Menu->Row();
		LobbyShown = Now;
		RowsShown = bTogether ? Page.Rows.Num() : 0;
		Menu->Show(Page, Row);
	}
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
	Slider(TEXT("Gamepad's rumble"), TEXT("Crashes, sliding tyres and rough ground, in your hands."), &UDHUserSettings::Rumble);
	Page.Rows.Add(ViewRow());
	Page.Rows.Add(Action(TEXT("Graphics"), TEXT("Quality, upscaling with FSR, less delay, ray tracing and everything else about the picture."), [this, Back, Row = Page.Rows.Num()] {
		Menu->Show(GraphicsPage([this, Back, Row] { Menu->Show(SettingsPage(Back), Row); }));
	}));
	Page.Rows.Add(Action(TEXT("Controls"), TEXT("Which key does what."), [this, Back, Row = Page.Rows.Num()] {
		Menu->Show(ControlsPage([this, Back, Row] { Menu->Show(SettingsPage(Back), Row); }));
	}));
	Page.Rows.Add(Action(TEXT("Back"), FString(), Back));
	Page.Back = MoveTemp(Back);
	return Page;
}

FDHMenuPage ADHGameMode::GraphicsPage(TFunction<void()> Back)
{
	FDHMenuPage Page;
	Page.Title = TEXT("GRAPHICS");
	Page.Under = TEXT("They take effect at once");
	UDHUserSettings* Settings = UDHUserSettings::Get();
	const auto Apply = [Settings] {
		Settings->ApplyNonResolutionSettings();
		Settings->SaveSettings();
	};
	Page.Rows.Add(Choice(TEXT("Quality"), TEXT("Shadows, light, reflections, smoke and the like. Turn it down if the game stutters. Cinematic is for pictures, and cards with a lot to spare."), [Settings] {
		const int32 Level = Settings->Quality();
		const TCHAR* Names[] = {TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Best"), TEXT("Cinematic")};
		return FString(Level >= 0 && Level <= UDHUserSettings::TopQuality() ? Names[Level] : TEXT("Mixed"));
	}, [Settings, Apply](int32 By) {
		const int32 Level = Settings->Quality();
		Settings->SetQuality(Level < 0 ? 3 : FMath::Clamp(Level + By, 0, UDHUserSettings::TopQuality()));
		Apply();
	}));
	Page.Rows.Add(Choice(TEXT("Upscaling"), DHPicture::Fsr().IsEmpty() ? TEXT("What fills in the rest where not every pixel is drawn, and smooths the edges. Unreal's TSR looks best, TAA is quicker. AMD's FSR can't be had here.") : TEXT("What fills in the rest where not every pixel is drawn, and smooths the edges: Unreal's TSR, AMD's FSR, or TAA, which is quickest and softest."), [Settings] {
		switch (Settings->UpscalerNow())
		{
		case EDHUpscaler::Fsr: return TEXT("AMD ") + DHPicture::Fsr() + (DHPicture::FsrTrouble().IsEmpty() ? FString() : TEXT(" (") + DHPicture::FsrTrouble() + TEXT(")"));
		case EDHUpscaler::Taa: return FString(TEXT("TAA"));
		default: return FString(TEXT("Unreal TSR"));
		}
	}, [Settings, Apply](int32 By) {
		Settings->Upscaler = Around(int32(Settings->UpscalerNow()), By, int32(EDHUpscaler::Count));
		if (Settings->UpscalerNow() != EDHUpscaler(Settings->Upscaler))
		{
			Settings->Upscaler = Around(Settings->Upscaler, By, int32(EDHUpscaler::Count));
		}
		Apply();
	}));
	Page.Rows.Add(Choice(TEXT("Resolution"), TEXT("How much of the picture is drawn, each way; upscaling fills in the rest. Lower is faster and softer."), [Settings] {
		const int32 Percent = Settings->Resolution();
		const TCHAR* const Name = Percent == 100 ? TEXT("Native") : Percent == 67 ? TEXT("Quality") : Percent == 59 ? TEXT("Balanced") : Percent == 50 ? TEXT("Performance") : Percent == 33 ? TEXT("Ultra performance") : nullptr;
		return Percent <= 0 ? FString(TEXT("Automatic")) : Name ? FString::Printf(TEXT("%s, %d%%"), Name, Percent) : FString::Printf(TEXT("%d%%"), Percent);
	}, [Settings, Apply](int32 By) {
		static const int32 Steps[] = {0, 33, 50, 59, 67, 80, 100};
		int32 At = 0;
		while (At < UE_ARRAY_COUNT(Steps) - 1 && Steps[At] < Settings->Resolution())
		{
			++At;
		}
		Settings->SetResolution(Steps[Around(At, By, UE_ARRAY_COUNT(Steps))]);
		Apply();
	}));
	{
		FDHMenuRow Row;
		Row.Name = TEXT("Sharpness");
		Row.Note = TEXT("Brings out edges that upscaling leaves soft. Too much of it glitters.");
		Row.Level = [Settings] { return double(Settings->Sharpness); };
		Row.SetLevel = [Settings, Apply](double Value) {
			if (float(Value) != Settings->Sharpness)
			{
				Settings->Sharpness = float(Value);
				Apply();
			}
		};
		Page.Rows.Add(MoveTemp(Row));
	}
	const FString Cutter = UDHUserSettings::DelayCutter();
	Page.Rows.Add(Choice(TEXT("Less delay"), Cutter.IsEmpty() ? TEXT("The car answers sooner. It takes AMD's Anti-Lag 2 or NVIDIA's Reflex, and this card's driver has neither.") : TEXT("The car answers sooner: each frame waits until the card is ready for it, and then takes your latest move."), [Settings, Cutter] {
		return Cutter.IsEmpty() ? FString(TEXT("Not on this card")) : Settings->LessDelay == 0 ? FString(TEXT("Off")) : Cutter + (Settings->LessDelay == 2 && UDHUserSettings::HasBoost() ? TEXT(" with boost") : TEXT(""));
	}, [Settings, Cutter, Apply](int32 By) {
		if (!Cutter.IsEmpty())
		{
			Settings->LessDelay = Around(Settings->LessDelay, By, UDHUserSettings::HasBoost() ? 3 : 2);
			Apply();
		}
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
	Page.Rows.Add(Choice(TEXT("Count them"), TEXT("Shows in the corner how many frames a second you get."), [Settings] { return FString(Settings->bCount ? TEXT("Yes") : TEXT("No")); }, [Settings, Apply](int32) {
		Settings->bCount = !Settings->bCount;
		Apply();
	}));
	Page.Rows.Add(Action(TEXT("Advanced"), TEXT("Ray tracing, shadows, reflections, textures and the rest, each by itself."), [this, Back, Row = Page.Rows.Num()] {
		Menu->Show(AdvancedPage([this, Back, Row] { Menu->Show(GraphicsPage(Back), Row); }));
	}));
	Page.Rows.Add(Action(TEXT("Back"), FString(), Back));
	Page.Back = MoveTemp(Back);
	return Page;
}

FDHMenuPage ADHGameMode::AdvancedPage(TFunction<void()> Back)
{
	FDHMenuPage Page;
	Page.Title = TEXT("ADVANCED");
	Page.Under = TEXT("Quality on the page before sets the lower ones all at once");
	UDHUserSettings* Settings = UDHUserSettings::Get();
	const auto Apply = [Settings] {
		Settings->ApplyNonResolutionSettings();
		Settings->SaveSettings();
	};
	Page.Rows.Add(Choice(TEXT("Ray tracing"), UDHUserSettings::HasRays() ? TEXT("Light and reflections find their way with the card's own ray tracing. Without it they're rougher, and faster.") : TEXT("This card can't. Light and reflections find their way without it."), [Settings] {
		return FString(!UDHUserSettings::HasRays() ? TEXT("Not on this card") : Settings->bRays ? TEXT("On") : TEXT("Off"));
	}, [Settings, Apply](int32) {
		Settings->bRays = !Settings->bRays;
		Apply();
	}));
	Page.Rows.Add(Choice(TEXT("Motion blur"), TEXT("Whatever goes by fast is smeared, as on film."), [Settings] { return FString(Settings->bMotionBlur ? TEXT("On") : TEXT("Off")); }, [Settings, Apply](int32) {
		Settings->bMotionBlur = !Settings->bMotionBlur;
		Apply();
	}));
	using FLevels = Scalability::FQualityLevels;
	const auto Part = [&Page, Settings, Apply](const TCHAR* Name, const TCHAR* Note, int32 FLevels::* Which) {
		Page.Rows.Add(Choice(Name, Note, [Settings, Which] {
			const TCHAR* const Names[] = {TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Best"), TEXT("Cinematic")};
			return FString(Names[FMath::Clamp(Settings->Levels().*Which, 0, 4)]);
		}, [Settings, Which, Apply](int32 By) {
			Settings->Levels().*Which = FMath::Clamp(Settings->Levels().*Which + By, 0, UDHUserSettings::TopQuality());
			Apply();
		}));
	};
	Part(TEXT("Light"), TEXT("How light bounces off the ground and the cars. It costs the most."), &FLevels::GlobalIlluminationQuality);
	Part(TEXT("Reflections"), TEXT("In paint, chrome, glass and puddles."), &FLevels::ReflectionQuality);
	Part(TEXT("Shadows"), TEXT("How fine they are, and how far away there are any."), &FLevels::ShadowQuality);
	Part(TEXT("Textures"), TEXT("How sharp surfaces are close up. It takes memory rather than speed."), &FLevels::TextureQuality);
	Part(TEXT("Surfaces"), TEXT("How closely paint, dirt and glass are worked out."), &FLevels::ShadingQuality);
	Part(TEXT("Effects"), TEXT("Smoke, dust, sparks and mist."), &FLevels::EffectsQuality);
	Part(TEXT("Lens"), TEXT("Glare, blur and the like, once the picture is drawn."), &FLevels::PostProcessQuality);
	Part(TEXT("Smoothing"), TEXT("How much trouble TSR and TAA take over it. FSR has its own way."), &FLevels::AntiAliasingQuality);
	Part(TEXT("Distance"), TEXT("How far away small things are still drawn."), &FLevels::ViewDistanceQuality);
	Page.Rows.Add(Action(TEXT("Back"), FString(), Back));
	Page.Back = MoveTemp(Back);
	return Page;
}

FDHMenuPage ADHGameMode::ControlsPage(TFunction<void()> Back, const FString& Said)
{
	FDHMenuPage Page;
	Page.Title = TEXT("CONTROLS");
	Page.Under = Said.IsEmpty() ? FString(TEXT("Choose one, then press the key or button you want for it")) : Said;
	Page.Rows.Add(GearboxRow());
	Page.Rows.Add(HelpRow());
	for (int32 i = 0; i < int32(EDHAction::Count); ++i)
	{
		const EDHAction What = EDHAction(i);
		FDHMenuRow Row;
		Row.Name = DHControls::Title(What);
		Row.Note = DHControls::Note(What);
		Row.Value = [What] { return DHControls::Keys(What, false) + TEXT("   |   ") + DHControls::Keys(What, true); };
		Row.Catch = [this, What, Back](const FKey& Key) {
			UDHUserSettings* Settings = UDHUserSettings::Get();
			FString Now;
			const bool bGood = DHControls::Allowed(Key);
			if (bGood)
			{
				const EDHAction From = DHControls::Bind(Settings->Bindings, What, Key);
				Settings->SaveSettings();
				Now = FString::Printf(TEXT("%s: %s"), DHControls::Title(What), *DHControls::Name(Key));
				if (From != EDHAction::Count)
				{
					Now += FString::Printf(TEXT(". %s is now %s"), DHControls::Title(From), *DHControls::Keys(From, Key.IsGamepadKey()));
				}
			}
			else
			{
				Now = DHControls::Name(Key) + TEXT(" is taken: the menu needs it");
			}
			Menu->Show(ControlsPage(Back, Now), Menu->Row());
			return true;
		};
		Page.Rows.Add(Row);
	}
	Page.Rows.Add(Action(TEXT("As they were"), TEXT("All keys and buttons back to what they were at first."), [this, Back] {
		UDHUserSettings* Settings = UDHUserSettings::Get();
		Settings->Bindings = DHControls::Defaults();
		Settings->SaveSettings();
		Menu->Show(ControlsPage(Back, TEXT("All keys are as they were")), Menu->Row());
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

FDHMenuPage ADHGameMode::UpdatesPage()
{
	using EState = FDHUpdates::EState;
	const TSharedPtr<FDHUpdates> It = Session->Updates;
	const EState State = It->State();
	const bool bCan = FDHUpdates::CanInstall();
	FDHMenuPage Page;
	Page.Title = TEXT("UPDATES");
	Page.Under = FString::Printf(TEXT("You have version %s"), *FDHUpdates::Running());
	Page.Rows.Add(Choice(TEXT("Versions"), TEXT("Release: only what's finished. Beta: the newest there is, to try out before it's finished. Going back to Release brings you back to the last finished version."), [] {
		return FString(FDHUpdates::Betas() ? TEXT("Beta") : TEXT("Release"));
	}, [It](int32) {
		// Not under a download's feet.
		if (It->State() != EState::Loading && It->State() != EState::Handed)
		{
			It->SetBetas(!FDHUpdates::Betas());
		}
	}));
	const FString Newer = It->Newer();
	if (State == EState::Ready)
	{
		Page.Rows.Add(Action(*FString::Printf(TEXT("Install %s"), *Newer), TEXT("The game closes, puts the new version in its place and starts again. Your career, settings, tracks and mods stay."), [It] { It->Install(); }));
	}
	else if (State == EState::Loading)
	{
		FDHMenuRow Row = Action(*FString::Printf(TEXT("Downloading %s"), *Newer), TEXT("You can go on with something else meanwhile. Nothing is installed before you say so."), [] {});
		Row.Value = [It] { return It->Says(); };
		Page.Rows.Add(Row);
	}
	else if (!Newer.IsEmpty() && bCan && State != EState::Handed)
	{
		Page.Rows.Add(Action(*((It->Back() ? TEXT("Go back to ") : TEXT("Download ")) + Newer), FString::Printf(TEXT("%.0f MB, from GitHub. It's checked against what was published before anything is installed."), It->Size() * 1e-6), [It] { It->Load(); }));
	}
	FDHMenuRow Again = Action(TEXT("Look again"), FString(), [It] { It->Look(); });
	Again.Value = [It, bIdle = State == EState::Known || State == EState::Looking || State == EState::Failed] { return bIdle && (It->Newer().IsEmpty() || It->State() != EState::Known) ? It->Says() : FString(); };
	Page.Rows.Add(Again);
	Page.Rows.Add(Action(TEXT("Downloads page"), TEXT("Every version there has been, in your browser."), [] {
		FPlatformProcess::LaunchURL(UTF8_TO_TCHAR(std::string(dh::port::kReleasesPage).c_str()), nullptr, nullptr);
	}));
	if (!It->Trouble().IsEmpty())
	{
		Page.Text.Add(It->Trouble());
	}
	else if (!Newer.IsEmpty() && !bCan)
	{
		Page.Text.Add(FString::Printf(TEXT("Version %s is out. This copy can't update itself where it is, so get it from the downloads page."), *Newer));
	}
	else if (State == EState::Known && Newer.IsEmpty() && !It->Any() && !FDHUpdates::Betas())
	{
		Page.Text.Add(TEXT("Nothing finished has been published yet. For what there is so far, choose Beta."));
	}
	Page.Back = [this] { Menu->Show(MainPage(), UpdatesRow); };
	Page.Rows.Add(Action(TEXT("Back"), FString(), Page.Back));
	return Page;
}

void ADHGameMode::RunUpdates()
{
	const FDHUpdates& It = *Session->Updates;
	if (!Menu || UpdatesSeen == It.Changes)
	{
		return;
	}
	const bool bThere = Menu->Title() == TEXT("UPDATES");
	if (bThere || (Menu->Title() == TEXT("DEMO HILL") && !Menu->Spelling() && !Menu->Listening()))
	{
		UpdatesSeen = It.Changes;
		Menu->Show(bThere ? UpdatesPage() : MainPage(), Menu->Row());
	}
}

FDHMenuPage ADHGameMode::PausePage()
{
	FDHMenuPage Page;
	Page.Title = Online() ? TEXT("MENU") : TEXT("PAUSED");
	Page.Under = OnTheHill() ? FString(TEXT("Catch the trailer, drive up the ramp, stay on for a lap")) : Laps() == 1 ? FString(TEXT("A race over one lap")) : FString::Printf(TEXT("A race over %d laps"), Laps());
	Page.Back = [this] { Resume(); };
	Page.Rows.Add(Action(TEXT("Carry on"), DHControls::Summary(), Page.Back));
	if (Online())
	{
		Page.Under = TEXT("The others don't stop for this");
		if (!IsGuest() && Net().LinkState() == FDHLink::EState::Ready)
		{
			Page.Under += TEXT(". The code: ") + Net().Code();
		}
		if (!IsGuest())
		{
			Page.Rows.Add(Action(TEXT("Start over"), TEXT("Everybody back on the grid, all cars repaired, and whoever's waiting in the lobby joins in."), [this] {
				Resume();
				NewRound();
			}));
			Page.Rows.Add(Action(TEXT("Back to the lobby"), TEXT("Takes everybody along."), [this] { BackToLobby(); }));
		}
		Page.Rows.Add(Action(TEXT("Settings"), AboutSettings, [this, Row = Page.Rows.Num()] { Menu->Show(SettingsPage([this, Row] { Menu->Show(PausePage(), Row); })); }));
		Page.Rows.Add(Action(TEXT("Leave"), IsGuest() ? TEXT("The others play on without you.") : TEXT("Ends the game for everybody."), [this] { LeaveTogether(); }));
		return Page;
	}
	if (InCareer())
	{
		Page.Under = Stakes();
		Page.Rows.Add(Action(TEXT("Settings"), AboutSettings, [this] { Menu->Show(SettingsPage([this] { Menu->Show(PausePage(), 1); })); }));
		Page.Rows.Add(Action(TEXT("Leave"), bSettled ? Takings() : FString(TEXT("Back to the garage without a prize. The fee is gone, and the car stays as it is now.")), [this] { LeaveEvent(); }));
		return Page;
	}
	if (Trying())
	{
		Page.Under = TEXT("A test drive on ") + DHTracks::Name(Session->Drawing->It.track());
		Page.Rows.Add(Action(TEXT("Back to the drawing board"), TEXT("F5 does it too, while you drive."), [this] { EndTry(); }));
	}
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
	Page.Rows.Add(Action(TEXT("Settings"), AboutSettings, [this, Row = Page.Rows.Num()] { Menu->Show(SettingsPage([this, Row] { Menu->Show(PausePage(), Row); })); }));
	if (Trying())
	{
		return Page;
	}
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
	Player->FlushPressedKeys();  // nobody's foot stays on the pedal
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
	UGameplayStatics::SetGamePaused(this, !Online());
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
	if (!Menu)
	{
		FDHMenuPage Page;
		Page.Title = TEXT("DEMO HILL");
		OpenMenu(Page);
	}
	if (Menu)
	{
		Menu->Wait(Message);
	}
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
	if (Showroom && Menu)
	{
		Showroom->LookIn(Menu->RowName() == DriverRow);
		Showroom->LookAtTyres(Menu->RowName() == ADHShowroom::TyresRow || Menu->Title() == ADHShowroom::TyresTitle);
	}
	RunUpdates();
	RunBoard();
	if (FramesToLoad > 0 && --FramesToLoad == 0)
	{
		UGameplayStatics::OpenLevel(this, FName(*GetWorld()->GetOutermost()->GetName()));
	}
}

void ADHGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (InCareer() && !bSettled)
	{
		Settle(0, true);  // the window was closed
	}
	if (Reason != EEndPlayReason::LevelTransition)
	{
		KeepBoard();
	}
	CloseMenu();
	Board.Reset();
	Contacts.Stop();
	Super::EndPlay(Reason);
}
