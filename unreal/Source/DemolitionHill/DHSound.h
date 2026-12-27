// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>

#include "Components/SynthComponent.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/sound.hpp"

#include "DHSound.generated.h"

class ADHCar;
class ADHTrack;

/** The mixer, and what a test keeps of what it played. Shared with the sound thread. */
struct FDHDesk
{
	dh::port::Mixer Mixer;
	TArray<float> Tape;  // stereo
	int32 TapeLeft = 0;  // samples
	std::atomic<bool> bTaping{false};
	double Rate = 48000.0;
};

/** Plays dh::port::Mixer as one stereo sound, on top of nothing else. */
UCLASS()
class UDHMixerComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UDHMixerComponent(const FObjectInitializer& Initializer);
	std::vector<dh::port::EngineMake> Engines;  // before Start
	TSharedPtr<FDHDesk, ESPMode::ThreadSafe> Desk;

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& Params) override;
};

/**
 * Tells dh::port::SoundScene what the cars and the round are up to, once a
 * frame after everything has moved, from where the camera is.
 *
 * -record=N keeps the first N seconds for WriteTape.
 */
UCLASS()
class ADHSound : public AActor
{
	GENERATED_BODY()

public:
	ADHSound();

	/** The truck comes last, if there is one. */
	void Follow(const ADHTrack* Track, const TArray<TObjectPtr<ADHCar>>& InCars, bool bInTruck, uint32 Seed);
	virtual void Tick(float DeltaSeconds) override;

	/** Something of an arcade race's items; with the car, if there is one, or only in the player's ears. */
	void Play(const char* Kind, const dh::port::Vec3& At, double Db, int32 WithCar = INDEX_NONE, bool bPlain = false);

	/** 0..1, how worked up the crowd is. */
	float Excitement() const;

	/** Behind the menu it's all a bit further away. */
	bool bInBackground = false;

	void WriteTape(const FString& File) const;
	/** How loud it got and how hard the limiter worked. */
	FString Meters() const;

private:
	UPROPERTY()
	TObjectPtr<UDHMixerComponent> Output;
	UPROPERTY()
	TArray<TObjectPtr<ADHCar>> Cars;
	bool bTruck = false;
	bool bRaining = false;
	std::unique_ptr<dh::port::SoundScene> Scene;
	TSet<int32> Honked;  // who used the horn
	dh::port::MixCue Last;
	std::vector<dh::port::CarNoise> Noises;
	std::vector<dh::port::ItemNoise> Items;  // since the last frame
};
