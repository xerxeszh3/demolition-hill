// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/oval_track.hpp"

#include "DHTrack.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;

/** The banked oval, built from the same maths as the Godot one. */
UCLASS()
class ADHTrack : public AActor
{
	GENERATED_BODY()

public:
	ADHTrack();

	/** Paving: 0 clay, 1 asphalt, 2 snow. */
	void Build(int32 Paving);

	const dh::port::OvalTrack& Shape() const { return Oval; }

private:
	void BuildSurface();
	void BuildGround();
	void BuildWall(int32 Section, double Lateral);

	dh::port::OvalTrack Oval;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Surface;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Ground;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Walls;
};
