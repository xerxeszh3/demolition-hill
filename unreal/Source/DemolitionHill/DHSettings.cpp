// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHSettings.h"

#include "dh/port/arcade.hpp"
#include "dh/port/oval_track.hpp"

#include "Engine/Engine.h"
#include "Features/IModularFeatures.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Performance/LatencyMarkerModule.h"
#include "Performance/MaxTickRateHandlerModule.h"
#include "RHI.h"
#include "RenderUtils.h"

#include "dh/port/car_specs.hpp"
#include "dh/port/conditions.hpp"
#include "dh/port/driving_aids.hpp"
#include "dh/port/session.hpp"

#include "DHControls.h"
#include "DHMods.h"
#include "DHNet.h"
#include "DHUpdates.h"
#include "DHPicture.h"
#include "DHTrackMap.h"
#include "DHTracks.h"
#include "DemolitionHill.h"

void FDHChoices::TakeUsualLaps()
{
	const DHTracks::FEntry* Own = DHTracks::Find(Drawn);
	const dh::port::OvalTrack On = Own ? dh::port::OvalTrack::own(Own->Track) : Circuit == 0 ? dh::port::OvalTrack::county_loop() : Circuit == 2 ? dh::port::OvalTrack::figure_eight() : Circuit == 3 ? dh::port::OvalTrack::road_course() : dh::port::OvalTrack();
	ArcadeLaps = dh::port::Arcade::laps_for(On.lap_length());
}

int32 FDHChoices::Style() const
{
	const int32 Its = DHMods::Find(dh::port::ModKind::Car, ModCar);
	return Its < 0 ? Car : Its;
}

int32 FDHChoices::Job() const
{
	return DHMods::Find(dh::port::ModKind::Paint, PaintJob);
}

dh::port::GearSet FDHChoices::Bolted() const
{
	dh::port::GearSet Out = dh::port::kNoGear;
	for (int32 i = 0; i < FMath::Min(Gear.Num(), dh::port::kMounts); ++i)
	{
		Out[i] = DHMods::Find(dh::port::ModKind::Gear, Gear[i]);
	}
	return Out;
}

dh::port::Look FDHChoices::Seen() const
{
	const int32 Its = Style();
	return {int32(dh::port::built_on(static_cast<dh::port::BodyStyle>(Its))), Paint, Person, Tyres, dh::port::outfit_of(Its, Job(), Bolted(), Number)};
}

void FDHChoices::Clamp()
{
	Gear.SetNum(dh::port::kMounts);
	for (FString& Each : Gear)
	{
		Each = Each.Left(int32(dh::port::kMostModId));
	}
	// What a mod brought stays chosen while it's switched off.
	ModCar = ModCar.Left(int32(dh::port::kMostModId));
	PaintJob = PaintJob.Left(int32(dh::port::kMostModId));
	Number = FMath::Clamp(Number, 1, MostNumber);
	Car = FMath::Clamp(Car, 0, int32(dh::port::BodyStyle::Count) - 1);
	Paint = FMath::Clamp(Paint, 0, Paints().Num() - 1);
	Person = FMath::Clamp(Person, 0, dh::port::kPeople - 1);
	Tyres = FMath::Clamp(Tyres, 0, dh::port::kTyreSets - 1);
	Paving = FMath::Clamp(Paving, 0, 2);
	Time = FMath::Clamp(Time, 0, int32(dh::port::Daytime::Count) - 1);
	Weather = FMath::Clamp(Weather, 0, int32(dh::port::Weather::Count) - 1);
	Game = FMath::Clamp(Game, 0, int32(EDHGame::Count) - 1);
	Bots = FMath::Clamp(Bots, 0, MostBots);
	Rough = FMath::Clamp(Rough, 0, 2);
	Laps = FMath::Clamp(Laps, 1, MostLaps);
	Circuit = FMath::Clamp(Circuit, 0, Circuits - 1);
	ArcadeLaps = FMath::Clamp(ArcadeLaps, 1, MostLaps);
	const DHTracks::FEntry* Own = DHTracks::Find(Drawn);
	Drawn = Own && Own->Trouble.IsEmpty() ? Own->Key : FString();  // its file may be gone by now
	Name = UTF8_TO_TCHAR(dh::port::clean_name(TCHAR_TO_UTF8(*Name)).c_str());
	Address = Address.Left(24);
}

TConstArrayView<FDHChoices::FPaint> FDHChoices::Paints()
{
	static const FPaint All[] = {
		{TEXT("Barn red"), FLinearColor(0.42f, 0.045f, 0.03f)},
		{TEXT("Safety orange"), FLinearColor(0.72f, 0.16f, 0.015f)},
		{TEXT("Bus yellow"), FLinearColor(0.75f, 0.42f, 0.02f)},
		{TEXT("Tractor green"), FLinearColor(0.035f, 0.2f, 0.045f)},
		{TEXT("Diner teal"), FLinearColor(0.03f, 0.28f, 0.27f)},
		{TEXT("Sky blue"), FLinearColor(0.09f, 0.27f, 0.55f)},
		{TEXT("Navy"), FLinearColor(0.012f, 0.03f, 0.14f)},
		{TEXT("Plum"), FLinearColor(0.16f, 0.02f, 0.14f)},
		{TEXT("Bone white"), FLinearColor(0.68f, 0.64f, 0.54f)},
		{TEXT("Primer grey"), FLinearColor(0.16f, 0.165f, 0.17f)},
		{TEXT("Black"), FLinearColor(0.012f, 0.012f, 0.013f)},
	};
	return All;
}

FString FDHChoices::TyreGain(int32 Set, int32 Paving, int32 Weather)
{
	const dh::vehicle::Paving On = static_cast<dh::vehicle::Paving>(Paving);
	const double Gain = dh::port::tyre_gain(static_cast<dh::port::Tyres>(Set), On, dh::port::rains(static_cast<dh::port::Weather>(Weather), On));
	const int32 Percent = FMath::RoundToInt32((Gain - 1.0) * 100.0);
	return Percent == 0 ? FString(TEXT("the same")) : FString::Printf(TEXT("%+d%%"), Percent);
}

const TCHAR* FDHChoices::TimeName(int32 Time)
{
	const TCHAR* const Names[] = {TEXT("Night"), TEXT("Late afternoon"), TEXT("Sunset"), TEXT("Early morning")};
	return Names[Time];
}

const TCHAR* FDHChoices::WeatherName(int32 Weather, int32 Paving)
{
	const TCHAR* const Names[] = {TEXT("Clear"), TEXT("Rain"), TEXT("Fog")};
	const TCHAR* const InSnow[] = {TEXT("Light snow"), TEXT("Heavy snow"), TEXT("Fog")};
	return (Paving == 2 ? InSnow : Names)[Weather];
}

UDHUserSettings* UDHUserSettings::Get()
{
	return CastChecked<UDHUserSettings>(GEngine->GetGameUserSettings());
}

bool UDHUserSettings::Testing()
{
	int32 Laps = 0;
	FString Which;
	const TCHAR* Line = FCommandLine::Get();
	return FParse::Value(Line, TEXT("-test="), Laps) || FParse::Param(Line, TEXT("menutest")) || FParse::Value(Line, TEXT("-menutest="), Which);
}

bool UDHUserSettings::OnDeck()
{
	static const bool bDeck = FParse::Param(FCommandLine::Get(), TEXT("steamdeck")) || FPlatformMisc::GetEnvironmentVariable(TEXT("SteamDeck")) == TEXT("1");
	return bDeck;
}

void UDHUserSettings::ToDefaults()
{
	Volume = 0.8f;
	OwnEngine = OtherEngines = Effects = Crowd = Rumble = 1.0f;
	bManual = bInside = false;
	DrivingHelp = int32(dh::port::Help::Pedals);
	Upscaler = int32(OnDeck() ? EDHUpscaler::Taa : EDHUpscaler::Tsr);  // TSR is made for faster cards
	Sharpness = 0.0f;
	LessDelay = 0;
	bRays = !OnDeck();
	bMotionBlur = true;
	bCount = false;
	Bindings = DHControls::Defaults();
	ModsOff.Reset();
	UpdateChannel.Reset();
	Choices = FDHChoices();
}

void UDHUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	ToDefaults();
}

void UDHUserSettings::LoadSettings(bool bForceReload)
{
	Super::LoadSettings(bForceReload);
	if (Testing())
	{
		ToDefaults();
		int32 Level = OnDeck() ? 0 : 3;
		FParse::Value(FCommandLine::Get(), TEXT("-quality="), Level);
		SetQuality(Level);
		int32 Percent = 0;
		FParse::Value(FCommandLine::Get(), TEXT("-resolution="), Percent);
		SetResolution(Percent);
		FParse::Value(FCommandLine::Get(), TEXT("-upscaler="), Upscaler);
		FParse::Value(FCommandLine::Get(), TEXT("-sharpness="), Sharpness);
		FParse::Value(FCommandLine::Get(), TEXT("-lessdelay="), LessDelay);
		bRays &= !FParse::Param(FCommandLine::Get(), TEXT("norays"));
		bCount = FParse::Param(FCommandLine::Get(), TEXT("count"));
		bUseVSync = false;
		FrameRateLimit = 0.0f;
	}
	const auto Share = [](float& Value) { Value = FMath::IsFinite(Value) ? FMath::Clamp(Value, 0.0f, 1.0f) : 1.0f; };
	Share(Volume);
	Share(OwnEngine);
	Share(OtherEngines);
	Share(Effects);
	Share(Crowd);
	Share(Rumble);
	Share(Sharpness);
	Upscaler = FMath::Clamp(Upscaler, 0, int32(EDHUpscaler::Count) - 1);
	LessDelay = FMath::Clamp(LessDelay, 0, 2);
	DHControls::Clean(Bindings);
	Choices.Clamp();
}

void UDHUserSettings::SaveSettings()
{
	if (!Testing())
	{
		Super::SaveSettings();
	}
}

void UDHUserSettings::Begin()
{
	if (OnDeck() && !bDeckReady && !Testing())
	{
		bDeckReady = true;
		SetQuality(0);
		SetResolution(0);
		FrameRateLimit = 60.0f;  // that's what the screen shows, and the battery lasts
	}
	// Unreal has applied what's in the file, which isn't what a test or a Deck's first time wants.
	ApplyNonResolutionSettings();
	DrivingHelp = FMath::Clamp(DrivingHelp, 0, int32(dh::port::Help::Count) - 1);
	SaveSettings();
}

EDHUpscaler UDHUserSettings::UpscalerNow() const
{
	return Upscaler == int32(EDHUpscaler::Fsr) && DHPicture::Fsr().IsEmpty() ? EDHUpscaler::Tsr : EDHUpscaler(Upscaler);
}

bool UDHUserSettings::HasRays()
{
	return GRHISupportsRayTracing && IsRayTracingAllowed();
}

namespace
{
	// Unreal's plug-in for it registers as these two.
	TArray<IMaxTickRateHandlerModule*> Reflex()
	{
		TArray<IMaxTickRateHandlerModule*> All = IModularFeatures::Get().GetModularFeatureImplementations<IMaxTickRateHandlerModule>(IMaxTickRateHandlerModule::GetModularFeatureName());
		All.RemoveAll([](IMaxTickRateHandlerModule* Each) { return !Each->GetAvailable(); });
		return All;
	}
	void Set(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(Value, ECVF_SetByGameOverride);
		}
	}
}

bool UDHUserSettings::HasBoost()
{
	return !Reflex().IsEmpty();
}

FString UDHUserSettings::DelayCutter()
{
	return DHPicture::HasAntiLag() ? TEXT("Anti-Lag 2") : HasBoost() ? TEXT("Reflex") : FString();
}

void UDHUserSettings::ApplyNonResolutionSettings()
{
	Super::ApplyNonResolutionSettings();
	Scalability::SetQualityLevels(ScalabilityQuality);  // it wouldn't while the engine starts
	const EDHUpscaler Filler = UpscalerNow();
	Set(TEXT("r.AntiAliasingMethod"), Filler == EDHUpscaler::Taa ? 2.0f : 4.0f);
	DHPicture::UseFsr(Filler == EDHUpscaler::Fsr, Sharpness);
	Set(TEXT("r.Tonemapper.Sharpen"), Filler == EDHUpscaler::Fsr ? 0.0f : Sharpness);  // FSR has its own
	Set(TEXT("r.RayTracing.Enable"), bRays);
	Set(TEXT("r.Lumen.HardwareRayTracing"), bRays);
	Set(TEXT("r.MotionBlur.Amount"), bMotionBlur ? -1.0f : 0.0f);
	DHPicture::UseAntiLag(LessDelay > 0);
	for (IMaxTickRateHandlerModule* Each : Reflex())
	{
		Each->SetEnabled(LessDelay > 0);
		Each->SetFlags(LessDelay == 2 ? 3 : LessDelay);  // EReflexMode
	}
	for (ILatencyMarkerModule* Each : IModularFeatures::Get().GetModularFeatureImplementations<ILatencyMarkerModule>(ILatencyMarkerModule::GetModularFeatureName()))
	{
		Each->SetEnabled(LessDelay > 0);
	}
	if (OnDeck())
	{
		// Whatever the quality, these cost a Deck more than they show on its screen.
		const TPair<const TCHAR*, float> Costly[] = {
			{TEXT("r.Nanite"), 0.0f},
			{TEXT("r.MaxAnisotropy"), 2.0f},
			// Plain shadow maps, finer than the lowest quality has them: few lights cast them (ADHFair).
			{TEXT("r.Shadow.Virtual.Enable"), 0.0f},
			{TEXT("r.ShadowQuality"), 3.0f},
			{TEXT("r.Shadow.MaxResolution"), 1024.0f},
			{TEXT("r.Shadow.MaxCSMResolution"), 1024.0f},
			{TEXT("r.Shadow.CSM.MaxCascades"), 2.0f},
			{TEXT("r.Shadow.RadiusThreshold"), 0.03f},
			// Rather a softer picture than a slower one, unless the player has settled how sharp it is.
			{TEXT("r.DynamicRes.OperationMode"), Resolution() == 0 ? 2.0f : 0.0f},
			{TEXT("r.DynamicRes.FrameTimeBudget"), 1000.0f / FMath::Clamp(FrameRateLimit > 0.0f ? FrameRateLimit : 60.0f, 30.0f, 90.0f)},
			{TEXT("r.DynamicRes.MinScreenPercentage"), 60.0f},
			{TEXT("r.DynamicRes.MaxScreenPercentage"), 100.0f},
		};
		for (const auto& [Name, Value] : Costly)
		{
			Set(Name, Value);
		}
	}
}

int32 UDHUserSettings::Quality() const
{
	// Unreal would have the resolution go with it.
	for (int32 Level = 0; Level <= TopQuality(); ++Level)
	{
		Scalability::FQualityLevels Plain;
		Plain.SetFromSingleQualityLevel(Level);
		Plain.ResolutionQuality = ScalabilityQuality.ResolutionQuality;
		if (Plain == ScalabilityQuality)
		{
			return Level;
		}
	}
	return -1;
}

void UDHUserSettings::SetQuality(int32 Level)
{
	const int32 Before = Resolution();  // comes along with the level otherwise
	SetOverallScalabilityLevel(FMath::Clamp(Level, 0, TopQuality()));
	SetResolution(Before);
}

void UDHUserSettings::SetResolution(int32 Percent)
{
	// 33 is a third: any less is more than FSR can fill in.
	ScalabilityQuality.ResolutionQuality = Percent <= 0 ? 0.0f : FMath::Clamp(float(Percent), 33.4f, 100.0f);
}

void UDHSession::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	UDHUserSettings::Get()->Begin();
	Choices = UDHUserSettings::Get()->Choices;
	const TCHAR* Line = FCommandLine::Get();
	UDHUserSettings::Get()->bManual |= FParse::Param(Line, TEXT("manual"));
	UDHUserSettings::Get()->bInside |= FParse::Param(Line, TEXT("inside"));
	FParse::Value(Line, TEXT("-help="), UDHUserSettings::Get()->DrivingHelp);
	FParse::Value(Line, TEXT("-car="), Choices.Car);
	FParse::Value(Line, TEXT("-paint="), Choices.Paint);
	FParse::Value(Line, TEXT("-modcar="), Choices.ModCar);
	FParse::Value(Line, TEXT("-job="), Choices.PaintJob);
	FParse::Value(Line, TEXT("-number="), Choices.Number);
	if (FString Wanted; FParse::Value(Line, TEXT("-gear="), Wanted, false))
	{
		Choices.Clamp();
		TArray<FString> Ids;
		Wanted.ParseIntoArray(Ids, TEXT(","));
		for (const FString& Id : Ids)
		{
			if (const dh::port::Gear* It = dh::port::gear(DHMods::Find(dh::port::ModKind::Gear, Id)))
			{
				Choices.Gear[int32(It->mount)] = Id;
			}
		}
	}
	FParse::Value(Line, TEXT("-driver="), Choices.Person);
	FParse::Value(Line, TEXT("-tyres="), Choices.Tyres);
	FParse::Value(Line, TEXT("-paving="), Choices.Paving);
	Choices.Time = FParse::Param(Line, TEXT("day")) ? int32(dh::port::Daytime::Afternoon) : Choices.Time;
	FParse::Value(Line, TEXT("-time="), Choices.Time);
	FParse::Value(Line, TEXT("-weather="), Choices.Weather);
	Choices.Game = int32(FParse::Param(Line, TEXT("arcade")) ? EDHGame::Arcade : FParse::Param(Line, TEXT("derby")) ? EDHGame::Derby : FParse::Param(Line, TEXT("eight")) ? EDHGame::Eight : FParse::Param(Line, TEXT("road")) ? EDHGame::Road : FParse::Param(Line, TEXT("race")) ? EDHGame::Race : EDHGame(Choices.Game));
	if (FParse::Value(Line, TEXT("-circuit="), Choices.Circuit))
	{
		Choices.Clamp();
		Choices.Drawn.Reset();
		Choices.TakeUsualLaps();
	}
	if (FParse::Value(Line, TEXT("-drawn="), Choices.Drawn))
	{
		Choices.Game = int32(Choices.Arcade() ? EDHGame::Arcade : EDHGame::Race);
		if (const DHTracks::FEntry* Own = DHTracks::Find(Choices.Drawn); !Own || !Own->Trouble.IsEmpty())
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("Can't race on %s: %s"), *Choices.Drawn, Own ? *Own->Trouble : *(TEXT("it isn't in ") + DHTracks::Folder()));
		}
		Choices.Clamp();
		Choices.TakeUsualLaps();
	}
	int32 Laps = 0;
	const bool bAlone = Choices.Racing() || FParse::Param(Line, TEXT("slide")) || FParse::Param(Line, TEXT("crash"));
	if (FParse::Value(Line, TEXT("-test="), Laps) && bAlone)
	{
		Choices.Bots = 0;
		Choices.Laps = Choices.ArcadeLaps = Laps;
	}
	if (FParse::Value(Line, TEXT("-laps="), Choices.Laps))
	{
		Choices.ArcadeLaps = Choices.Laps;
	}
	FParse::Value(Line, TEXT("-bots="), Choices.Bots);
	FParse::Value(Line, TEXT("-rough="), Choices.Rough);
	FParse::Value(Line, TEXT("-player="), Choices.Name);
	Choices.Clamp();
	for (const TCHAR* Straight : {TEXT("play"), TEXT("drive"), TEXT("race"), TEXT("eight"), TEXT("road"), TEXT("derby"), TEXT("arcade"), TEXT("slide"), TEXT("crash")})
	{
		bInMenu &= !FParse::Param(Line, Straight);
	}
	bInMenu &= Laps <= 0;
	FString Track;
	bInMenu &= !FParse::Value(Line, TEXT("-drawn="), Track);
	Net = MakeShared<FDHNet>();
	Updates = MakeShared<FDHUpdates>();
	if (FDHUpdates::Wanted())
	{
		Updates->Clean();
		Updates->Look();
	}
	const dh::port::Look Look = Choices.Seen();
	FString Where;
	if (FParse::Param(Line, TEXT("host")))
	{
		bInMenu = true;
		if (!Net->StartHosting(Choices.Name, Look))
		{
			UE_LOG(LogDemolitionHill, Error, TEXT("Can't host: port %d is taken"), int32(dh::port::kNetPort));
		}
	}
	else if (FParse::Value(Line, TEXT("-join="), Where))
	{
		bInMenu = true;
		const dh::port::Address To = dh::port::read_address(TCHAR_TO_UTF8(*Where));
		const std::string Code = dh::port::read_code(TCHAR_TO_UTF8(*Where));
		if (Code.empty() ? To == 0 || !Net->Join(To, Choices.Name, Look) : !Net->JoinByCode(Code.c_str(), Choices.Name, Look))
		{
			UE_LOG(LogDemolitionHill, Error, TEXT("Can't join %s"), *Where);
		}
	}
}

void UDHSession::Deinitialize()
{
	Net.Reset();  // says goodbye
	Updates.Reset();
	Super::Deinitialize();
}

FString UDHSession::CareerFile()
{
	FString Name;
	FParse::Value(FCommandLine::Get(), TEXT("-name="), Name);
	return FPaths::ProjectSavedDir() / (UDHUserSettings::Testing() ? TEXT("Test") / FPaths::MakeValidFileName(Name) : FString(TEXT("Career"))) / TEXT("career.txt");
}

dh::port::Career& UDHSession::Career()
{
	if (!Mine)
	{
		const bool bTest = UDHUserSettings::Testing();
		Mine = MakeShared<dh::port::Career>(bTest ? 7 : uint64(FDateTime::UtcNow().GetTicks()));
		FString Text;
		if (FFileHelper::LoadFileToString(Text, *CareerFile()) && !Mine->load(TCHAR_TO_UTF8(*Text)))
		{
			// Somebody may still want it.
			const FString Aside = FPaths::GetPath(CareerFile()) / FString::Printf(TEXT("career-broken-%s.txt"), *FDateTime::Now().ToString());
			UE_LOG(LogDemolitionHill, Warning, TEXT("Can't read the career; it's kept as %s"), *Aside);
			IFileManager::Get().Move(*Aside, *CareerFile());
		}
	}
	return *Mine;
}

bool UDHSession::KeepCareer() const
{
	if (!Mine)
	{
		return true;
	}
	// Whatever happens in the middle of it, one of the two is whole.
	const FString New = CareerFile() + TEXT(".new");
	return FFileHelper::SaveStringToFile(FString(UTF8_TO_TCHAR(Mine->save().c_str())), *New, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		&& IFileManager::Get().Move(*CareerFile(), *New, true);
}

FDHChoices UDHSession::Playing() const
{
	FDHChoices It = Choices;
	if (Event && Mine && Mine->car())
	{
		static_assert(int32(dh::port::Contest::Derby) == int32(EDHGame::Derby) && int32(dh::port::Contest::Road) == int32(EDHGame::Road) && int32(dh::port::Contest::Count) == int32(EDHGame::Arcade));
		const dh::port::League& In = dh::port::league(Event->league);
		It.Car = int32(Mine->car()->style);
		It.ModCar.Reset();
		It.PaintJob.Reset();
		It.Gear.Reset();
		It.Paint = Mine->car()->paint;
		It.Paving = Event->paving;
		It.Time = Event->time;
		It.Weather = Event->weather;
		It.Game = int32(Event->contest);
		It.Laps = Event->laps;
		It.Bots = In.rivals;
		It.Rough = In.skill < 0.4 ? 1 : 2;
		It.Drawn.Reset();
		It.Clamp();
	}
	else if (bTrying)
	{
		It.Game = int32(EDHGame::Race);
		It.Laps = 0;  // for as long as you like
		It.Bots = 5;
	}
	return It;
}

dh::port::OwnTrack UDHSession::On() const
{
	if (bTrying && Drawing)
	{
		return Drawing->It.track();
	}
	const DHTracks::FEntry* Own = !Event && Choices.OnDrawn() ? DHTracks::Find(Choices.Drawn) : nullptr;
	return Own ? Own->Track : dh::port::OwnTrack();
}

void UDHSession::Remember() const
{
	UDHUserSettings* Settings = UDHUserSettings::Get();
	Settings->Choices = Choices;
	Settings->SaveSettings();
}
