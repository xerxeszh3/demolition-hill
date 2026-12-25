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
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#include "DHBodywork.h"
#include "DHCar.h"
#include "DHConvert.h"
#include "DHFair.h"
#include "DHHud.h"
#include "DHMenu.h"
#include "DHNet.h"
#include "DHSettings.h"
#include "DHShowroom.h"
#include "DHSound.h"
#include "DHSpray.h"
#include "DHSnowfall.h"
#include "DHTrack.h"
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
	const bool bOnline = Online();
	FDHChoices Chosen = Session->Choices;
	if (bOnline)
	{
		const dh::port::RoundConfig& Round = *Net().Round;
		Chosen.Paving = Round.plan.paving;
		Chosen.bDay = Round.plan.day;
		Chosen.Game = int32(Round.plan.hill ? EDHGame::Hill : Round.plan.eight ? EDHGame::Eight : Round.plan.derby ? EDHGame::Derby : EDHGame::Race);
		Chosen.Laps = Round.plan.laps;
		Chosen.Bots = int32(Round.cars.size()) - 1;
	}
	const int32 Paving = Chosen.Paving;
	const bool bShow = Session->bInMenu;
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

	UWorld* World = GetWorld();
	const bool bNight = !Chosen.bDay;
	if (bNight)
	{
		LightNight(Paving == 2);
	}
	else
	{
		LightDay(Paving == 2);
	}
	const bool bShowOff = FParse::Param(Line, TEXT("slide"));
	const bool bRunAmok = FParse::Param(Line, TEXT("crash"));
	ADHTrack* Track = World->SpawnActor<ADHTrack>();
	// The trailer goes round behind the menu, whatever's chosen.
	const bool bHill = bShow || (!bShowOff && !bRunAmok && Chosen.Hill());
	const bool bDerby = !bShow && !bShowOff && !bRunAmok && Chosen.Derby();
	const auto On = static_cast<dh::vehicle::Paving>(FMath::Clamp(Paving, 0, 2));
	dh::port::OvalTrack Shape = bDerby ? dh::port::OvalTrack::derby_arena(On) : Chosen.Eight() && !bShow ? dh::port::OvalTrack::figure_eight(On) : dh::port::OvalTrack();
	Shape.paving = On;
	Track->Build(Shape);
	World->SpawnActor<ADHFair>()->Build(Track, bNight);
	if (Paving == 2)
	{
		ADHSnowfall* Snowfall = World->SpawnActorDeferred<ADHSnowfall>(ADHSnowfall::StaticClass(), FTransform::Identity);
		Snowfall->bNight = bNight;
		Snowfall->FinishSpawning(FTransform::Identity);
	}

	const int32 Bots = bShow ? 7 : Chosen.Bots;
	bDeckTest = TestLaps > 0 && FParse::Param(Line, TEXT("deck"));
	const bool bSelf = !bDeckTest && (bShow || TestLaps > 0 || FParse::Param(Line, TEXT("drive")));
	const bool bRace = !bHill && !bDerby && !bShowOff && !bRunAmok;
	const bool bRacing = Bots > 0 || bHill || bDerby || bOnline;
	SpawnCars(Track, Chosen.Car, Bots, !bSelf ? EDHDriver::Player : bRacing ? EDHDriver::Racer : EDHDriver::TestDriver,
		bHill ? EDHGame::Hill : bDerby ? EDHGame::Derby : EDHGame::Race, bRace ? Chosen.Laps : 0);
	Car->bShowOff = bShowOff;
	Car->bRunAmok = bRunAmok;
	Car->bScripted = bDeckTest;
	TArray<TObjectPtr<ADHCar>> Dirty = Cars;
	if (Truck)
	{
		Dirty.Add(Truck);
	}
	if (Field && Field->bGuest)
	{
		Contacts.Start(World, Car, TArray<const ADHCar*>(Dirty));
	}
	World->SpawnActor<ADHSpray>()->Follow(Track, Dirty, Trailer);
	Sound = World->SpawnActor<ADHSound>();
	Sound->bInBackground = bShow;
	Sound->Follow(Track, Dirty, Truck != nullptr, Field->Seed);
	APlayerController* Player = World->GetFirstPlayerController();
	if (Player && bShow)
	{
		Showroom = World->SpawnActor<ADHShowroom>();
		Showroom->Open(bNight);
		Showroom->Show(Chosen.Car, FDHChoices::Paints()[Chosen.Paint].Color);
		Player->SetViewTarget(Showroom);
		if (Net().Online() || !Net().Trouble.IsEmpty())
		{
			const int32 Row = Session->MenuRow;
			OpenMenu(Net().Online() ? LobbyPage() : TogetherPage(), Row);
		}
		else
		{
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
	Trailer->Setup(Track, Field.ToSharedRef());
	Truck->FinishSpawning(TruckAt);
	Trailer->FinishSpawning(TrailerAt);
	Trailer->Couple(Truck);
}

void ADHGameMode::SpawnCars(const ADHTrack* Track, int32 Style, int32 Bots, EDHDriver Driving, EDHGame Game, int32 RaceLaps)
{
	const int32 Count = Bots + 1;
	const bool bHill = Game == EDHGame::Hill;
	const bool bDerby = Game == EDHGame::Derby;
	const bool bTogether = Bots > 0 || bHill || bDerby || RaceLaps > 0;
	Field = MakeShared<FDHField>();
	Field->Laps = RaceLaps;
	Field->bDerby = bDerby;
	Field->Frailty = bDerby ? dh::port::DerbyRound::frailty(Track->Shape().paving) : 1.0;
	FParse::Value(FCommandLine::Get(), TEXT("-frail="), Field->Frailty);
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
	const double FirstHue = Dice.FRandRange(0.0f, 360.0f);
	for (int32 i = 0; i < Count; ++i)
	{
		ADHCar* New = GetWorld()->SpawnActorDeferred<ADHCar>(ADHCar::StaticClass(), Places[i], nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		const bool bBot = i != Me || Session->bInMenu;
		if (Given)
		{
			const bool bElsewhere = !Field->bGuest && (*Given)[i].player > 0;
			New->Setup(Track, (*Given)[i].style, !bBot ? Driving : bElsewhere ? EDHDriver::Remote : EDHDriver::Racer);
		}
		else
		{
			New->Setup(Track, bBot ? Dice.RandRange(0, int32(dh::port::BodyStyle::Count) - 1) : Style, bBot ? EDHDriver::Racer : Driving);
		}
		Field->Actors[i] = New;
		if (bTogether)
		{
			New->Join(Field.ToSharedRef(), i);
		}
		// Somebody who hardly bothers with riders, somebody who's after nothing else, and all between.
		const int32 Rough = Session->Choices.Rough;
		const float After[][2] = {{0.05f, 0.5f}, {0.2f, 1.0f}, {0.7f, 1.0f}};
		New->SetHunter(Dice.FRandRange(After[Rough][0], After[Rough][1]), Dice.FRand() < 0.5f ? 1.0 : -1.0, Dice.FRandRange(-5.0f, 3.0f));
		New->Title = bBot ? FString::Printf(TEXT("%s %d"), *New->Title, i) : FString(TEXT("You"));
		if (!bBot)
		{
			New->Paint(FDHChoices::Paints()[Session->Choices.Paint].Color);
		}
		if (bBot)
		{
			New->SetTemper(Dice.FRandRange(0.82f, 0.95f), Dice.FRandRange(-3.2f, 0.5f));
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

FPostProcessSettings& ADHGameMode::AddLook()
{
	APostProcessVolume* Look = GetWorld()->SpawnActor<APostProcessVolume>();
	Look->bUnbound = true;
	FPostProcessSettings& Settings = Look->Settings;
	Settings.bOverride_MotionBlurAmount = true;
	Settings.MotionBlurAmount = 0.35f;
	Settings.bOverride_BloomIntensity = true;
	Settings.BloomIntensity = 0.4f;
	Settings.bOverride_VignetteIntensity = true;
	Settings.VignetteIntensity = 0.25f;
	return Settings;
}

/** The county fair after dark: the moon and stars, and whatever ADHFair lights. */
void ADHGameMode::LightNight(bool bSnow)
{
	UWorld* World = GetWorld();
	// Where the moon hangs in the sky's picture (MOON_UV in fair_dressing.gd).
	ADirectionalLight* Moon = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-17.3, 0.599 * 360.0 - 180.0, 0.0));
	Moon->SetMobility(EComponentMobility::Movable);
	Moon->GetLightComponent()->SetIntensity(0.15f);
	Moon->GetLightComponent()->SetLightColor(FLinearColor(0.62f, 0.7f, 0.92f));
	// Only the lamps should light the haze.
	Moon->GetLightComponent()->SetVolumetricScatteringIntensity(0.0f);

	// Never solid, not even for a moment: a ball this size shoves the cars away.
	AActor* Dome = World->SpawnActor<AActor>();
	UStaticMeshComponent* Shell = NewObject<UStaticMeshComponent>(Dome);
	Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shell->SetRelativeScale3D(FVector(20000.0));
	Shell->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
	Shell->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_NightSky.M_NightSky")));
	if (UMaterialInstanceDynamic* Stars = bSnow ? Shell->CreateDynamicMaterialInstance(0) : nullptr)
	{
		Stars->SetScalarParameterValue(TEXT("Cloud"), 6.0f);  // it doesn't snow out of a clear sky
	}
	Shell->SetCastShadow(false);
	Shell->SetVisibleInRayTracing(false);
	Dome->SetRootComponent(Shell);
	Shell->RegisterComponent();

	ASkyLight* Sky = World->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetRealTimeCaptureEnabled(true);
	Sky->GetLightComponent()->SetIntensity(1.4f);

	UExponentialHeightFogComponent* Fog = World->SpawnActor<AExponentialHeightFog>()->GetComponent();
	Fog->SetFogDensity(0.025f);
	Fog->SetFogHeightFalloff(0.05f);
	Fog->SetFogInscatteringColor(bSnow ? FLinearColor(0.02f, 0.026f, 0.036f) : FLinearColor(0.012f, 0.014f, 0.02f));
	Fog->SetFogCutoffDistance(500000.0f);  // the sky has its own haze
	Fog->SetVolumetricFog(true);
	Fog->SetVolumetricFogScatteringDistribution(0.55f);
	Fog->SetVolumetricFogDistance(16000.0f);

	// The lamps never change, so neither does the camera: no pumping when a
	// dark car fills the picture.
	FPostProcessSettings& Settings = AddLook();
	Settings.bOverride_AutoExposureMethod = true;
	Settings.AutoExposureMethod = AEM_Manual;
	Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Settings.AutoExposureApplyPhysicalCameraExposure = false;
	Settings.bOverride_AutoExposureBias = true;
	Settings.AutoExposureBias = 0.0f;
}

void ADHGameMode::LightDay(bool bSnow)
{
	UWorld* World = GetWorld();
	// Late afternoon: long shadows across the track.
	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(bSnow ? -16.0 : -22.0, 150.0, 0.0));
	Sun->SetMobility(EComponentMobility::Movable);
	UDirectionalLightComponent* SunLight = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
	SunLight->SetIntensity(bSnow ? 6.0f : 9.0f);
	SunLight->SetAtmosphereSunLight(true);
	SunLight->SetLightColor(FLinearColor(1.0f, 0.93f, 0.82f));
	SunLight->SetLightSourceAngle(0.6f);

	const auto Add = [World]<typename T>(T*, const TCHAR* Name) {
		AActor* Holder = World->SpawnActor<AActor>();
		T* Component = NewObject<T>(Holder, Name);
		Holder->SetRootComponent(Component);
		Component->RegisterComponent();
		return Component;
	};
	Add(static_cast<USkyAtmosphereComponent*>(nullptr), TEXT("Atmosphere"));
	UVolumetricCloudComponent* Clouds = Add(static_cast<UVolumetricCloudComponent*>(nullptr), TEXT("Clouds"));
	if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
	{
		Clouds->SetMaterial(Material);
	}

	ASkyLight* Sky = World->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetRealTimeCaptureEnabled(true);

	AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>();
	Fog->GetComponent()->SetFogDensity(bSnow ? 0.02f : 0.008f);
	Fog->GetComponent()->SetFogHeightFalloff(0.1f);
	Fog->GetComponent()->SetVolumetricFog(true);

	FPostProcessSettings& Settings = AddLook();
	// The meter reads the dark clay and would bleach the sky and paint.
	Settings.bOverride_AutoExposureBias = true;
	Settings.AutoExposureBias = bSnow ? 0.0f : -0.5f;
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
	if (Field->bDerby && !Field->bGuest)
	{
		RunDerby(DeltaSeconds);
	}
	const bool bStart = Player && Player->WasInputKeyJustPressed(EKeys::Gamepad_Special_Right);
	bool bHome = false;
	{
		FScopeLock Hold(&Field->Lock);
		bHome = Field->Race.home(Field->Me);
	}
	const bool bAgain = RoundOver() || (!Online() && (bHome || Car->Status().Engine <= 0.0));
	if (TestLaps == 0 && !MenuIsUp() && Player
		&& (Player->WasInputKeyJustPressed(EKeys::Escape) || Player->WasInputKeyJustPressed(EKeys::Gamepad_Special_Left) || (bStart && !bAgain)))
	{
		Pause();
		return;
	}
	if ((Trailer || Field->bDerby || Laps() > 0) && Player && !MenuIsUp() && !(Online() && IsGuest()) && FramesToLoad == 0 && (Player->WasInputKeyJustPressed(EKeys::Enter) || bStart))
	{
		if (bAgain || RestartFor > 0.0f)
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
			if (DeltaSeconds > 0.018f)
			{
				SlowFrames.Emplace(DeltaSeconds * 1000.0f, Elapsed);
			}
		}
		if (Online() && IsGuest())
		{
			RunGuestTest();
		}
		else if (bDeckTest)
		{
			RunDeckTest();
		}
		else if (Trailer)
		{
			RunHillTest();
		}
		else if (Field->bDerby)
		{
			RunDerbyTest();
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
	FString Report = Rounds + FString::Printf(TEXT("rig: straightened %d times, coupling at most %.3f m apart\n"), Trailer->Resets(), Trailer->WorstGap());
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
		Rounds += FString::Printf(TEXT("  %s: %.0f s, %d hits, engine %.0f%%, lost %d pieces, tipped back or freed %d times%s\n"),
			*Cars[Who]->Title, Its.lasted, Its.hits, Is.Engine * 100.0, Cars[Who]->Bodywork().PiecesLost(), Is.Resets, Its.idle ? TEXT(", out for hiding") : TEXT(""));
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
	FrameTimes.Sort();
	const auto Percentile = [this](double Share) { return FrameTimes.IsEmpty() ? 0.0 : double(FrameTimes[int32((FrameTimes.Num() - 1) * Share)]); };
	Report = FString::Printf(TEXT("frame ms median %.2f, 99th %.2f, worst %.2f over %d frames\n"), Percentile(0.5), Percentile(0.99), Percentile(1.0), FrameTimes.Num()) + Report;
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
			Rounds += FString::Printf(TEXT("  %s: %d laps, %.2f s, best %.2f s%s%s, put back on the track %d times\n"), *Cars[Each.car]->Title, Each.laps, Each.time, Each.best,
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
	if (!Car->bRunAmok && Won == 0.0 && Pictures < UE_ARRAY_COUNT(Moments))
	{
		Car->bSideCamera = (Pictures == 2 || Pictures == 3) && Elapsed > Moments[Pictures] - 1.0;
		if (Pictures >= 4 && Views < Pictures - 3 && Elapsed > Moments[Pictures] - 1.5)
		{
			++Views;
			if (Views == 1)
			{
				if (Session->Choices.Eight())
				{
					Look(FVector(-2000.0, -11500.0, 9500.0), FVector(0.0, 600.0, 0.0));
				}
				else
				{
					Look(FVector(-9500.0, 3000.0, 1500.0), FVector(3000.0, 0.0, 0.0));
				}
			}
			else
			{
				if (Session->Choices.Eight())
				{
					Look(FVector(600.0, -4300.0, 520.0), FVector(0.0, 0.0, 0.0));  // the crossing, from the stand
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
		const FMoment Script[] = {{0.12f, TEXT("crash.png"), 0.0, 0.0, false}, {1.0f, TEXT("crash2.png"), 0.0, 0.0, false},
			{1.2f, nullptr, 20000.0, 0.0, false}, {2.4f, TEXT("hanging.png"), 0.0, 0.0, false},
			{2.6f, nullptr, 40000.0, 40000.0, false}, {2.85f, TEXT("flying.png"), 0.0, 0.0, false},
			{3.2f, nullptr, 40000.0, 0.0, false}, {3.5f, nullptr, 40000.0, 0.0, false}, {3.8f, nullptr, 40000.0, 0.0, false},
			{6.5f, TEXT("dead.png"), 0.0, 0.0, false}, {6.8f, nullptr, 0.0, 0.0, true}, {8.0f, TEXT("fixed.png"), 0.0, 0.0, false}};
		if (Crashed > 0.0f || Now.Engine < 0.97)
		{
			Crashed += DeltaSeconds;
			if (Crashes < UE_ARRAY_COUNT(Script) && Crashed > Script[Crashes].At)
			{
				const FMoment& Moment = Script[Crashes++];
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
		Report += FString::Printf(TEXT("  knocks %d, hardest %.0f N s, engine %.0f%%, lost %d pieces and %d windows\n"), Its.Hits(), Its.HardestHit(), Its.State().health(dh::damage::kEngine), Its.PiecesLost(), Its.PanesLost());
	}
	Finish(Report + Rounds);
}
