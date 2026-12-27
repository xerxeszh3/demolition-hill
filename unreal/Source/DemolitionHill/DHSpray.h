// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/spray.hpp"

#include "DHSpray.generated.h"

class ADHCar;
class ADHTrack;
class ADHTrailer;
class UInstancedStaticMeshComponent;

/**
 * Draws what the wheels throw up (dh::port::Spray), has them mark the track,
 * and dirties the cars with it.
 */
UCLASS()
class ADHSpray : public AActor
{
	GENERATED_BODY()

public:
	ADHSpray();

	void Follow(ADHTrack* InTrack, const TArray<TObjectPtr<ADHCar>>& InCars, ADHTrailer* InTrailer);
	virtual void Tick(float DeltaSeconds) override;
	/** For whatever else flies apart. */
	dh::port::Spray& Air() { return Spray; }

private:
	void MarkTrack();
	void DrawClods();
	void DrawPuffs();
	UInstancedStaticMeshComponent* AddCopies(const TCHAR* Mesh, const TCHAR* Material, int32 Floats);

	UPROPERTY()
	TObjectPtr<ADHTrack> Track;
	UPROPERTY()
	TArray<TObjectPtr<ADHCar>> Cars;
	/** Comes after them in Seen, if there is one. */
	UPROPERTY()
	TObjectPtr<ADHTrailer> Trailer;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Clods;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Puffs;

	struct FLastMark
	{
		dh::port::TrackCoords At;
		bool bDown = false;
	};

	dh::port::Spray Spray;
	std::vector<dh::port::SprayCar> Seen;
	TArray<FLastMark> LastMarks;
	TArray<FTransform> Places;
	TArray<FTransform> PlacesBefore;
	TArray<float> Looks;
	int32 ClodsShown = 0;
	int32 PuffsShown = 0;
};
