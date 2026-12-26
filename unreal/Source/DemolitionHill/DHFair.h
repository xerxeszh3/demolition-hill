// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/oval_track.hpp"

#include "DHFair.generated.h"

class ADHTrack;
class UMaterialInterface;
class USpotLightComponent;
class UStaticMesh;

/**
 * The county fair round the oval, as in game/scripts/track/fair_dressing.gd
 * and track_details.gd: light towers, catch fence, string lights, grandstand
 * and crowd, booths, Ferris wheel, parked cars, tyres, bales and the gantry.
 * Only to look at: nothing here collides.
 */
UCLASS()
class ADHFair : public AActor
{
	GENERATED_BODY()

public:
	ADHFair();

	/** Lamps: 0..1 of them. They're lit at night only. */
	void Build(const ADHTrack* Track, float Lamps);
	virtual void Tick(float DeltaSeconds) override;

	/** Many copies of one mesh, each with its own colour, roughness, metal and glow. */
	struct FBatch
	{
		TArray<FTransform> Places;
		TArray<float> Looks;

		void Add(const FTransform& Where, const FLinearColor& Color, float Rough = 0.85f, float Metal = 0.0f, float Glow = 0.0f);
	};

private:
	void BuildTowers();
	void BuildFence();
	void BuildStringLights();
	void BuildGrandstand();
	/** On this, which stands beside the track: x away from it. */
	void BuildGrandstand(const dh::port::Pose& Stand, double Length, int32 Seed);
	void SeatCrowd(const dh::port::Pose& Stand, double First, double Length, int32 Seed);
	void BuildBooths();
	void BuildFerrisWheel();
	void BuildParking();
	void BuildTyresAndBales();
	void BuildGantry();

	void Commit(FBatch& Batch, const TCHAR* Shape, const TCHAR* Material, USceneComponent* Parent, bool bShadow = true, bool bSmall = false);
	USpotLightComponent* AddSpot(const dh::port::Vec3& From, const dh::port::Vec3& To, const FLinearColor& Color, float Candelas, float Reach, float Angle, bool bShadow);

	dh::port::OvalTrack Oval;
	bool bLit = false;
	bool bSnowy = false;
	float LampShare = 1.0f;

	FBatch Boxes;
	FBatch Pipes;
	FBatch Balls;
	FBatch Bulbs;
	FBatch Concrete;
	FBatch Planks;

	UPROPERTY()
	TObjectPtr<USceneComponent> BigWheel;
	UPROPERTY()
	TArray<TObjectPtr<USpotLightComponent>> Towers;
	/** Of them, where there's no time for all: those nearest to where it's seen from. */
	void PickShadows();
	double PickIn = 0.0;  // s
};
