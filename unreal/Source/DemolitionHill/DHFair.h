// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/oval_track.hpp"
#include "dh/port/own_track.hpp"

#include "DHFair.generated.h"

class ADHSound;
class ADHTrack;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USpotLightComponent;
class UStaticMesh;

/**
 * The county fair round the oval, as in game/scripts/track/fair_dressing.gd
 * and track_details.gd: light towers, catch fence, string lights, grandstand
 * and crowd, booths, Ferris wheel, parked cars, tyres, bales and the gantry.
 * Only to look at: nothing here collides.
 *
 * Whoever's on the grandstand is posed by their material (M_Fan, from
 * fit_fans.py): here they only get told how exciting it is and where the cars are.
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

	/** The crowd is as excited as it sounds. */
	void Follow(const ADHSound* InSound) { Sound = InSound; }
	/** Excited this much whatever happens, for tests; below 0 it's up to them. */
	float Forced = -1.0f;
	float HowExcited() const { return Mood; }
	const dh::port::OvalTrack& Shape() const { return Oval; }
	int32 HowMany() const { return Fans; }
	/** Metres from the middle of a stand's front row: along it, in front of it and above the ground. */
	FVector BeforeStand(double Along, double Away, double High) const;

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
	void BuildBooth(const dh::port::Pose& Booth, const FLinearColor& Sign, bool bLight);
	/** Nothing that somebody has put beside their track is that near. */
	bool Free(const dh::port::Vec3& At, double Radius) const;
	/** Those of one sort, on the ground, and leaning with it if they'd do so. */
	TArray<dh::port::Pose> ByHand(dh::port::PropIs What, bool bLean = false) const;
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
	FBatch Roofs;

	UPROPERTY()
	TObjectPtr<USceneComponent> BigWheel;
	UPROPERTY()
	TArray<TObjectPtr<USpotLightComponent>> Towers;
	/** Of them, where there's no time for all: those nearest to where it's seen from. */
	void PickShadows();
	void Cheer(float DeltaSeconds);
	/** Tells the materials whether there's time for what only shows close by, which can change in the settings at any moment. */
	void Refine();
	UPROPERTY()
	TObjectPtr<const ADHSound> Sound;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Dressed;  // what the crowd's made of
	int32 Fans = 0;
	float Mood = 0.0f;
	double PickIn = 0.0;  // s
	float Fine = -1.0f;  // 0 or 1, once they know
};
