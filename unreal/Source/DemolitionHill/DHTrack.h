// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/oval_track.hpp"
#include "dh/port/spray.hpp"

#include "DHTrack.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
class UTextureRenderTarget2D;

/** The banked oval, built from the same maths as the Godot one. */
UCLASS()
class ADHTrack : public AActor
{
	GENERATED_BODY()

public:
	ADHTrack();

	/** Paving: 0 clay, 1 asphalt, 2 snow. */
	void Build(int32 Paving, bool bEight = false);

	const dh::port::OvalTrack& Shape() const { return Oval; }

	/** A tyre went from one spot to another and left this behind. */
	void AddMark(const dh::port::TrackCoords& From, const dh::port::TrackCoords& To, const dh::port::TyreMark& Mark);
	/** Draws the marks added since last time into the map the materials read. */
	void FlushMarks();

private:
	void MakeMarksMap();
	void BuildSurface();
	void BuildGround();
	void BuildWall(int32 Section, const dh::port::Outline& Line);

	dh::port::OvalTrack Oval;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Surface;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Ground;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Walls;

	/**
	 * Every tyre's line round the whole track: across it and along the lap.
	 * Red is how deep (half is untouched, more is pressed in, less is heaped
	 * up), green how much it was sliding, blue whether anyone's been there.
	 */
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> Marks;

	struct FMarkCorner
	{
		FVector2D At;
		FLinearColor Color;
	};
	TArray<FMarkCorner> NewMarks;  // three to a triangle
	int32 FramesSinceMips = 0;
};
