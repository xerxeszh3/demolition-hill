// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/land.hpp"

#include "DHLand.generated.h"

class ADHTrack;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class UTexture2D;

/**
 * What's round the track, up to the horizon: farmland, desert, mountains or a
 * harbour town, whichever goes with the layout (dh::port::Land says what
 * stands where). Only to look at: nothing here collides.
 */
UCLASS()
class ADHLand : public AActor
{
	GENERATED_BODY()

public:
	ADHLand();
	virtual void Tick(float DeltaSeconds) override;

	/** Lamps: 0..1 of them, as for the fair. */
	void Build(ADHTrack* Track, float Lamps);
	/** How many things there are, for tests. */
	int32 HowMany() const { return Things; }
	/** The start line. */
	FVector Viewpoint = FVector::ZeroVector;

private:
	struct FPile;

	UMaterialInstanceDynamic* Look(const TCHAR* Name);
	void MakeMaps(const dh::port::Land& Land);
	void BuildGround(const dh::port::Land& Land);
	void Grow(const dh::port::Land& Land);
	/** Blades of grass, where one comes near enough to see them. */
	void Sow(const dh::port::Land& Land);
	/** As much of it as the settings have it, which can change at any moment. */
	void Mow();
	void Construct(const dh::port::Land& Land);
	void StackWrecks(const dh::port::Land& Land);
	/** Of the lamps, windows and yards nearest to the fair: they light what's round them. */
	void Light(const dh::port::Land& Land, float Share);
	UInstancedStaticMeshComponent* Commit(const FPile& Pile, const FString& Mesh, const TCHAR* Material, bool bShadow, double Reach);

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Ground;
	UPROPERTY()
	TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> Looks;
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Lawns;  // those that are always there, and the others by turns
	int32 Mown = -1;  // for which quality
	bool bSnowy = false;
	bool bDim = false;  // night or rain, which leave the card less time
	bool bLit = false;
	int32 Things = 0;
};
