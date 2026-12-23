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
#include "DHSpray.h"
#include "DHTrack.h"
#include "DemolitionHill.h"

namespace
{
	constexpr double StartAlong = 20.0;    // m past the line
	constexpr double StartLateral = -2.16;  // the middle of the groove
	constexpr double RideHeight = 0.72;
	constexpr int32 MostBots = 15;
	constexpr double Countdown = 3.0;        // s on the grid
	constexpr double SettleTime = 8.0;       // s before frame times count: shaders and textures load
	constexpr double TestTimeLimit = 240.0;  // s
	constexpr double CrashTestTime = 40.0;  // s
}

ADHGameMode::ADHGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
	HUDClass = ADHHud::StaticClass();
}

void ADHGameMode::StartPlay()
{
	Super::StartPlay();
	const TCHAR* Line = FCommandLine::Get();
	int32 Paving = 0;
	int32 Style = 0;
	FParse::Value(Line, TEXT("-paving="), Paving);
	FParse::Value(Line, TEXT("-car="), Style);
	FParse::Value(Line, TEXT("-test="), TestLaps);
	if (TestLaps > 0)
	{
		// Nothing of an earlier test may pass for this one's.
		IFileManager::Get().DeleteDirectory(*(FPaths::ProjectSavedDir() / TEXT("Test")), false, true);
	}
	Paving = FMath::Clamp(Paving, 0, 2);
	Style = FMath::Clamp(Style, 0, int32(dh::port::BodyStyle::Count) - 1);

	UWorld* World = GetWorld();
	const bool bNight = !FParse::Param(Line, TEXT("day"));
	if (bNight)
	{
		LightNight(Paving == 2);
	}
	else
	{
		LightDay(Paving == 2);
	}
	ADHTrack* Track = World->SpawnActor<ADHTrack>();
	Track->Build(Paving);
	World->SpawnActor<ADHFair>()->Build(Track, bNight);

	int32 Bots = TestLaps > 0 ? 0 : 7;
	FParse::Value(Line, TEXT("-bots="), Bots);
	Bots = FMath::Clamp(Bots, 0, MostBots);
	const bool bSelf = TestLaps > 0 || FParse::Param(Line, TEXT("drive"));
	const bool bRacing = Bots > 0;
	SpawnCars(Track, Style, Bots, !bSelf ? EDHDriver::Player : bRacing ? EDHDriver::Racer : EDHDriver::TestDriver);
	Car->bShowOff = FParse::Param(Line, TEXT("slide"));
	Car->bRunAmok = FParse::Param(Line, TEXT("crash"));
	World->SpawnActor<ADHSpray>()->Follow(Track, Cars);
	if (APlayerController* Player = World->GetFirstPlayerController())
	{
		Player->Possess(Car);
		Player->SetInputMode(FInputModeGameOnly());
	}
}

void ADHGameMode::SpawnCars(const ADHTrack* Track, int32 Style, int32 Bots, EDHDriver Driving)
{
	const int32 Count = Bots + 1;
	const TSharedRef<FDHField> Field = MakeShared<FDHField>();
	TArray<FTransform> Places;
	for (int32 i = 0; i < Count; ++i)
	{
		// The player starts at the back, with everybody to pass.
		dh::port::TrackCoords Slot{StartAlong, StartLateral};
		if (Bots > 0)
		{
			Slot = dh::port::grid_slot(i == 0 ? Bots : i - 1, Count);
		}
		dh::port::Pose Start = Track->Shape().pose_at(Slot.along, Slot.lateral);
		Start.origin += Start.up * RideHeight;
		Places.Add(DHConvert::Transform(Start));
		Field->Cars.push_back({Start, {}});
	}
	FRandomStream Dice(FMath::Rand());
	if (TestLaps > 0)
	{
		Dice.Initialize(7);  // the same race every time
	}
	const double FirstHue = Dice.FRandRange(0.0f, 360.0f);
	for (int32 i = 0; i < Count; ++i)
	{
		ADHCar* New = GetWorld()->SpawnActorDeferred<ADHCar>(ADHCar::StaticClass(), Places[i], nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		const bool bBot = i > 0;
		New->Setup(Track, bBot ? Dice.RandRange(0, int32(dh::port::BodyStyle::Count) - 1) : Style, bBot ? EDHDriver::Racer : Driving);
		if (Bots > 0)
		{
			New->Join(Field, i, Countdown);
		}
		if (bBot)
		{
			New->SetTemper(Dice.FRandRange(0.82f, 0.95f), Dice.FRandRange(-3.2f, 0.5f));
			// Hues a golden angle apart, so no two look alike.
			New->Paint(FLinearColor(FMath::Fmod(FirstHue + i * 137.5, 360.0), Dice.FRandRange(0.5f, 0.9f), Dice.FRandRange(0.08f, 0.45f)).HSVToLinearRGB());
		}
		New->FinishSpawning(Places[i]);
		Cars.Add(New);
	}
	Car = Cars[0];
}

int32 ADHGameMode::PlaceOf(const ADHCar* Of) const
{
	const double Mine = Of->Status().Progress;
	int32 Place = 1;
	for (const ADHCar* Other : Cars)
	{
		Place += Other != Of && Other->Status().Progress > Mine ? 1 : 0;
	}
	return Place;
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
	if (TestLaps > 0 && Car)
	{
		RunTest(DeltaSeconds);
	}
}

void ADHGameMode::TakePicture(const TCHAR* Name) const
{
	PictureFrame = GFrameCounter;
	FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Test") / Name, false, false);
}

void ADHGameMode::RunTest(float DeltaSeconds)
{
	Elapsed += DeltaSeconds;
	const FDHCarStatus Now = Car->Status();
	MostSideways = FMath::Max(MostSideways, FMath::Abs(Now.Sideways));
	FurthestOut = FMath::Max(FurthestOut, FMath::Abs(Now.Lateral));
	MostLean = FMath::Max(MostLean, FMath::Abs(Now.Lean));
	if (Elapsed > SettleTime)
	{
		// Taking a picture stops everything for a moment; players don't.
		if (GFrameCounter > PictureFrame + 5)
		{
			FrameTimes.Add(DeltaSeconds * 1000.0f);
		}
	}
	if (Now.Laps > LapsSeen)
	{
		LapsSeen = Now.Laps;
		UE_LOG(LogDemolitionHill, Display, TEXT("lap %d: %.2f s"), Now.Laps, Now.LastLap);
	}
	// On the straight, in the turn, the car itself from close by, and the whole place.
	const double Moments[] = {3.0, 11.0, 14.0, 16.0, 18.0, 20.0};
	const TCHAR* Names[] = {TEXT("straight.png"), TEXT("turn.png"), TEXT("close.png"), TEXT("close2.png"), TEXT("wide.png"), TEXT("stand.png")};
	const auto Look = [this](const FVector& From, const FVector& At) {
		ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(From, (At - From).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(80.0f);
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
	};
	if (!Car->bRunAmok && Pictures < UE_ARRAY_COUNT(Moments))
	{
		Car->bSideCamera = (Pictures == 2 || Pictures == 3) && Elapsed > Moments[Pictures] - 1.0;
		if (Pictures >= 4 && Views < Pictures - 3 && Elapsed > Moments[Pictures] - 1.5)
		{
			++Views;
			if (Views == 1)
			{
				Look(FVector(-9500.0, 3000.0, 1500.0), FVector(3000.0, 0.0, 0.0));
			}
			else
			{
				Look(FVector(-1500.0, -3400.0, 220.0), FVector(500.0, -5000.0, 380.0));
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
	if (Car->bRunAmok ? Crashed < 8.5f && Elapsed < CrashTestTime : Now.Laps < TestLaps && Elapsed < TestTimeLimit)
	{
		return;
	}
	FrameTimes.Sort();
	const auto Percentile = [this](double Share) { return FrameTimes.IsEmpty() ? 0.0 : double(FrameTimes[int32((FrameTimes.Num() - 1) * Share)]); };
	FString Report = FString::Printf(
		TEXT("laps %d of %d, last %.2f s\nsteps %lld in %.1f s\nmost sideways %.1f deg, furthest off centre %.2f m, most lean %.1f deg\nframe ms median %.2f, 99th %.2f, worst %.2f over %d frames\n"),
		Now.Laps, TestLaps, Now.LastLap, Now.Steps, Elapsed, MostSideways, FurthestOut, MostLean,
		Percentile(0.5), Percentile(0.99), Percentile(1.0), FrameTimes.Num());
	for (const ADHCar* Each : Cars)
	{
		const UDHBodywork& Its = Each->Bodywork();
		Report += FString::Printf(TEXT("  knocks %d, hardest %.0f N s, engine %.0f%%, lost %d pieces\n"), Its.Hits(), Its.HardestHit(), Its.State().health(dh::damage::kEngine), Its.PiecesLost());
	}
	if (Cars.Num() > 1)
	{
		Report += FString::Printf(TEXT("finished %d of %d\n"), PlaceOf(Car), Cars.Num());
		for (const ADHCar* Other : Cars)
		{
			const FDHCarStatus Theirs = Other->Status();
			Report += FString::Printf(TEXT("  %.0f m, last lap %.2f s, put back on the track %d times\n"), Theirs.Progress, Theirs.LastLap, Theirs.Resets);
		}
	}
	UE_LOG(LogDemolitionHill, Display, TEXT("test done\n%s"), *Report);
	FFileHelper::SaveStringToFile(Report, *(FPaths::ProjectSavedDir() / TEXT("Test") / TEXT("report.txt")));
	TestLaps = 0;
	FPlatformMisc::RequestExit(false);
}
