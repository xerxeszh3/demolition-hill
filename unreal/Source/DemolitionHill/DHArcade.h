// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/arcade.hpp"

#include "DHArcade.generated.h"

class ADHCar;
class ADHSound;
class ADHSpray;
class ADHTrack;
class UInstancedStaticMeshComponent;
class UPointLightComponent;
struct FDHField;

/**
 * Shows an arcade race (dh::port::Arcade): the crates, what flies about and
 * lies on the track, what's on the cars, and every bang, crash and bit of news.
 * After Jim Smith's Demolition Hill (arcade_show.gd and arcade_hud.gd).
 */
UCLASS()
class ADHArcade : public AActor
{
	GENERATED_BODY()

public:
	ADHArcade();

	void Follow(const ADHTrack* InTrack, const TArray<TObjectPtr<ADHCar>>& InCars, const TSharedRef<FDHField>& InField, ADHSpray* InSpray, ADHSound* InSound);
	/** Once a frame: everything that has happened since the last. */
	void Show(const std::vector<dh::port::ArcadeEvent>& Events);
	virtual void Tick(float DeltaSeconds) override;

	/** The player's own, as it stands. */
	const dh::port::Arcade::Car& Mine() const { return Mine_; }
	/** What the corner shows: while the crate comes open its contents flash by. */
	dh::port::Loot Shown() const { return Shown_; }
	/** What has just happened to the player, and how clearly it's still there. */
	const FString& News() const { return Said; }
	float NewsLeft() const { return SaidFor; }
	/** How often each thing happened, for tests. */
	FString Tally() const;

private:
	/** Copies of one mesh, put in place anew every frame. */
	struct FBatch
	{
		UInstancedStaticMeshComponent* Copies = nullptr;
		TArray<FTransform> Now, Before;
		TArray<float> Looks;
		int32 Floats = 0;
		int32 Shown = 0;
		void Put(const FTransform& At) { Now.Add(At); }
		void Put(const FTransform& At, const FLinearColor& Color, float Strength, float Seed, float Tail);
		void Draw();
	};
	FBatch Batch(const TCHAR* Mesh, int32 Floats = 0);
	void Light(const FVector& At, const FLinearColor& Color, float Candelas);
	/** Half of what the car measures, all round, cm. */
	FVector HalfOf(const ADHCar& Car) const;

	UPROPERTY()
	TObjectPtr<const ADHTrack> Track;
	UPROPERTY()
	TArray<TObjectPtr<ADHCar>> Cars;
	UPROPERTY()
	TObjectPtr<ADHSpray> Spray;
	UPROPERTY()
	TObjectPtr<ADHSound> Sound;
	UPROPERTY()
	TArray<TObjectPtr<UPointLightComponent>> Lights;  // shared by whatever shines
	int32 LightsUsed = 0;
	TSharedPtr<FDHField> Field;

	FBatch Crates, Wrenches, Tires, Bombs, Slicks, Plates, Cables, Flames, Blasts;
	TArray<FVector> Halves;
	TArray<float> Grown;  // each crate, 0..1
	struct FBang
	{
		dh::port::Vec3 At;
		float Age = 0.0f;
	};
	TArray<FBang> Bangs;
	float Clock = 0.0f;
	float SparksDue = 0.0f;
	dh::port::Arcade::Car Mine_;
	dh::port::Loot Shown_ = dh::port::Loot::None;
	bool bWasOpening = false;
	FString Said;
	float SaidFor = 0.0f;
	int32 Counts[8] = {};
};
