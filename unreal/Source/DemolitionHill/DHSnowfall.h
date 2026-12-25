// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "DHSnowfall.generated.h"

class UMaterialInstanceDynamic;
class UProceduralMeshComponent;

/**
 * Snow or rain falling round whoever's looking. The flakes stand still in one mesh,
 * and the graphics card works out where each is (FLAKE in import_art.py):
 * they fall through a box of the world that goes along with the camera, and
 * come in on the other side as they leave it.
 */
UCLASS()
class ADHSnowfall : public AActor
{
	GENERATED_BODY()

public:
	ADHSnowfall();

	// Before BeginPlay.
	bool bRain = false;
	bool bHeavy = false;
	float Daylight = 0.0f;  // 0..1

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Flakes;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;

	FVector LastEye = FVector::ZeroVector;
	FVector Going = FVector::ZeroVector;  // m/s
	float Clock = 0.0f;
};
