// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHSound.h"

#include "Camera/PlayerCameraManager.h"
#include "Decoders/VorbisAudioInfo.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/IAudioFormat.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include "DHCar.h"
#include "DHConvert.h"
#include "DHGameMode.h"
#include "DHSettings.h"
#include "DHTrack.h"
#include "DemolitionHill.h"

namespace
{
	constexpr float BehindMenu = 0.4f;

	class FDHGenerator : public ISoundGenerator
	{
	public:
		explicit FDHGenerator(const TSharedPtr<FDHDesk, ESPMode::ThreadSafe>& InDesk) : Desk(InDesk) {}

		virtual int32 OnGenerateAudio(float* Out, int32 Samples) override
		{
			Desk->Mixer.render(Out, Samples / 2);
			if (Desk->bTaping)
			{
				const int32 Count = FMath::Min(Samples, Desk->TapeLeft);
				Desk->Tape.Append(Out, Count);  // there's room already
				Desk->TapeLeft -= Count;
				Desk->bTaping = Desk->TapeLeft > 0;
			}
			return Samples;
		}
		virtual int32 GetDesiredNumSamplesToRenderPerCallback() const override { return 512; }
		virtual int32 GetNumChannels() const override { return 2; }

	private:
		TSharedPtr<FDHDesk, ESPMode::ThreadSafe> Desk;
	};

	bool ReadOgg(const TArray<uint8>& File, dh::port::Clip& Clip)
	{
		LoadVorbisLibraries();
		FVorbisAudioInfo Ogg;
		FSoundQualityInfo Info;
		if (!Ogg.ReadCompressedInfo(File.GetData(), File.Num(), &Info) || Info.NumChannels == 0 || Info.SampleRate == 0)
		{
			return false;
		}
		TArray<uint8> Data;
		Data.SetNumZeroed(Info.SampleDataSize);
		Ogg.ExpandFile(Data.GetData(), &Info);
		const int16* Values = reinterpret_cast<const int16*>(Data.GetData());
		const int32 Frames = Data.Num() / 2 / Info.NumChannels;
		Clip.rate = Info.SampleRate;
		Clip.samples.resize(Frames);
		for (int32 i = 0; i < Frames; ++i)
		{
			Clip.samples[i] = Values[i * Info.NumChannels] / 32768.0f;  // they're all mono
		}
		return Frames > 0;
	}

	/** The recordings, read once and kept. import_art.py puts them in Content/Audio. */
	std::shared_ptr<const dh::port::SoundBank> Recordings()
	{
		static const std::shared_ptr<const dh::port::SoundBank> Bank = [] {
			auto New = std::make_shared<dh::port::SoundBank>();
			int32 Missing = 0;
			for (const std::string& Name : dh::port::SoundBank::names())
			{
				const FString Path = FPaths::ProjectContentDir() / TEXT("Audio") / UTF8_TO_TCHAR(Name.c_str());
				TArray<uint8> File;
				dh::port::Clip Clip;
				const bool bRead = FFileHelper::LoadFileToArray(File, *(Path + TEXT(".wav")), FILEREAD_Silent) ? dh::port::read_wav(File.GetData(), File.Num(), Clip)
					: FFileHelper::LoadFileToArray(File, *(Path + TEXT(".ogg")), FILEREAD_Silent) && ReadOgg(File, Clip);
				if (bRead)
				{
					New->add(Name, std::move(Clip));
				}
				else
				{
					++Missing;
				}
			}
			New->add(dh::port::kRain, dh::port::rain_noise());
			for (int32 i = 1; i < int32(dh::port::Horn::Count); ++i)
			{
				const dh::port::Horn Horn = static_cast<dh::port::Horn>(i);
				New->add(dh::port::horn_name(Horn), dh::port::horn_noise(Horn));
			}
			for (const std::string& Name : dh::port::item_noises())
			{
				New->add(Name, dh::port::item_noise(Name));
			}
			if (Missing > 0)
			{
				UE_LOG(LogDemolitionHill, Warning, TEXT("%d recordings are missing; run import_art.py"), Missing);
			}
			return New;
		}();
		return Bank;
	}
}

UDHMixerComponent::UDHMixerComponent(const FObjectInitializer& Initializer) : Super(Initializer)
{
	NumChannels = 2;
	bAllowSpatialization = false;
	bIsUISound = true;  // the pause fades it out itself
	PreferredBufferLength = 512;
	Desk = MakeShared<FDHDesk, ESPMode::ThreadSafe>();
}

bool UDHMixerComponent::Init(int32& SampleRate)
{
	NumChannels = 2;
	Desk->Rate = SampleRate;
	Desk->Mixer.prepare(SampleRate, Engines);
	int32 Seconds = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("-record="), Seconds) && Seconds > 0)
	{
		Desk->TapeLeft = FMath::Min(Seconds, 300) * SampleRate * 2;
		Desk->Tape.Reserve(Desk->TapeLeft);
		Desk->bTaping = true;
	}
	return true;
}

ISoundGeneratorPtr UDHMixerComponent::CreateSoundGenerator(const FSoundGeneratorInitParams& Params)
{
	return MakeShared<FDHGenerator, ESPMode::ThreadSafe>(Desk);
}

ADHSound::ADHSound()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	Output = CreateDefaultSubobject<UDHMixerComponent>(TEXT("Output"));
	RootComponent = Output;
}

void ADHSound::Follow(const ADHTrack* Track, const TArray<TObjectPtr<ADHCar>>& InCars, bool bInTruck, uint32 Seed)
{
	Cars = InCars;
	bTruck = bInTruck;
	bRaining = Track->Shape().raining;
	std::vector<double> Gearings;
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		const uint32 Own = Seed + uint32(i) * 7919u;
		const dh::port::EngineMake Make = bTruck && i == Cars.Num() - 1 ? dh::port::truck_engine(Own)
			: dh::port::engine_for(static_cast<dh::port::BodyStyle>(Cars[i]->Style()), Own);
		Output->Engines.push_back(Make);
		Gearings.push_back(Make.gearing);
	}
	Scene = std::make_unique<dh::port::SoundScene>(Recordings(), std::move(Gearings), dh::port::grandstand_seats(Track->Shape()), Seed);
	Noises.resize(Cars.Num());
	Output->Start();
}

void ADHSound::Play(const char* Kind, const dh::port::Vec3& At, double Db, int32 WithCar, bool bPlain)
{
	Items.push_back({Kind, At, Db, WithCar, bPlain});
}

void ADHSound::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Scene || !Player || !Player->PlayerCameraManager)
	{
		return;
	}
	const UDHUserSettings* Settings = UDHUserSettings::Get();
	if (GetWorld()->IsPaused())
	{
		Last.master = 0.0f;
		Output->Desk->Mixer.cue(Last);
		return;
	}
	dh::port::Ear Ear;
	Ear.at = DHConvert::Position(Player->PlayerCameraManager->GetCameraLocation());
	Ear.right = DHConvert::Direction(FRotationMatrix(Player->PlayerCameraManager->GetCameraRotation()).GetUnitAxis(EAxis::Y));
	const AActor* Riding = Player->GetViewTarget();
	const ADHCar* Own = Cast<ADHCar>(Riding);
	Ear.inside = Own && Own->Inside();

	dh::port::RoundNoise Round;
	const ADHGameMode* Mode = GetWorld()->GetAuthGameMode<ADHGameMode>();
	Round.racing = true;
	Round.items.swap(Items);
	Round.rain = bRaining ? 1.0 : 0.0;
	Round.finished = Mode && Mode->Decided();
	Round.last_lap = Mode ? Mode->LastLap() : 0.0;
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		Noises[i] = Cars[i]->TakeNoise();
		Noises[i].yours = Cars[i] == Riding;
		if (Noises[i].horn != dh::port::Horn::None)
		{
			Honked.Add(i);
		}
		if (Noises[i].yours)
		{
			Ear.velocity = Noises[i].velocity;
		}
		if (!bTruck || i < Cars.Num() - 1)
		{
			const FDHCarStatus Now = Cars[i]->Status();
			Round.racing &= Now.HeldFor <= 0.0;
			Round.holds.push_back(Now.Hold > 0.0 ? Now.Hold : -1.0);
		}
	}
	dh::port::Volumes Levels;
	Levels.master = Settings->Volume * (bInBackground ? BehindMenu : 1.0f);
	Levels.own = Settings->OwnEngine;
	Levels.pack = Settings->OtherEngines;
	Levels.effects = Settings->Effects;
	Levels.crowd = Settings->Crowd;
	Last = Scene->update(DeltaSeconds, Ear, Noises, Round, Levels);
	Output->Desk->Mixer.cue(Last);
}

FString ADHSound::Meters() const
{
	const dh::port::Mixer& Mixer = Output->Desk->Mixer;
	const FString Horns = Honked.IsEmpty() ? FString() : FString::Printf(TEXT("horns: %s\n"), *FString::JoinBy(Honked, TEXT(", "), [this](int32 i) { return Cars[i]->Title; }));
	return Horns + FString::Printf(TEXT("sound: loudest %.2f before the limiter, which took off %.1f dB at most\n"), Mixer.peak(), -20.0 * FMath::LogX(10.0, FMath::Max(Mixer.most_limited(), 1e-6)));
}

float ADHSound::Excitement() const
{
	return Scene ? float(Scene->excitement()) : 0.0f;
}

void ADHSound::WriteTape(const FString& File) const
{
	FDHDesk& Desk = *Output->Desk;
	if (Desk.Tape.GetSlack() == 0 && Desk.Tape.IsEmpty())
	{
		return;
	}
	Desk.bTaping = false;
	FPlatformProcess::Sleep(0.05f);  // whatever is still being written
	TArray<uint8> Out;
	const uint32 Bytes = Desk.Tape.Num() * 2;
	const auto Put = [&Out](uint32 Value, int32 Size) {
		for (int32 i = 0; i < Size; ++i)
		{
			Out.Add(uint8(Value >> (8 * i)));
		}
	};
	const auto Word = [&Out](const char* Text) { Out.Append(reinterpret_cast<const uint8*>(Text), 4); };
	Word("RIFF"), Put(36 + Bytes, 4), Word("WAVE"), Word("fmt "), Put(16, 4), Put(1, 2), Put(2, 2);
	Put(uint32(Desk.Rate), 4), Put(uint32(Desk.Rate) * 4, 4), Put(4, 2), Put(16, 2), Word("data"), Put(Bytes, 4);
	for (const float Sample : Desk.Tape)
	{
		Put(uint32(int32(FMath::RoundToInt(FMath::Clamp(Sample, -1.0f, 1.0f) * 32767.0f))), 2);
	}
	FFileHelper::SaveArrayToFile(Out, *File);
}
