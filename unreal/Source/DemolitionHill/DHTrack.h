// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HAL/CriticalSection.h"

#include "dh/port/oval_track.hpp"
#include "dh/port/ruts.hpp"
#include "dh/port/spray.hpp"

#include "DHTrack.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
class UTexture2D;
class UTextureRenderTarget2D;

/** The ground everybody shares: wheels press it in on the physics thread, the game draws it and tells it to others. */
struct FDHRuts
{
	FCriticalSection Lock;
	dh::port::Ruts Map;
};

/** The banked oval, the figure eight, the road course or the derby's arena, built from the maths the cars drive on. */
UCLASS()
class ADHTrack : public AActor
{
	GENERATED_BODY()

public:
	ADHTrack();

	void Build(const dh::port::OvalTrack& Shape);

	const dh::port::OvalTrack& Shape() const { return Oval; }
	const TSharedPtr<FDHRuts>& Ruts() const { return Soil; }
	/** There's a landscape round it, made of this: that's drawn in place of its own level ground, which stays there to drive on. */
	void Surround(UMaterialInterface* Earth, bool bInside);

	/** Where something is on the map of marks: m across it, and along the lap; the arena is mapped from above. */
	dh::port::TrackCoords Spot(const dh::port::Vec3& At) const;
	/** A tyre went from one of those to another and left this behind. */
	void AddMark(const dh::port::TrackCoords& From, const dh::port::TrackCoords& To, const dh::port::TyreMark& Mark);
	/** Draws the marks added since last time into the map the materials read. */
	void FlushMarks();
	/** For tests: how far what's solid is from the road that's drawn, m, at worst; a wall standing on the road counts. */
	double WorstGap() const;

private:
	/** How wide and long that map is, m. */
	FVector2D Extent() const;
	void MakeMarksMap();
	void MakeRutsMap();
	/** Brings what's drawn of the ruts up to date. */
	void FlushRuts();
	void BuildSurface();
	void BuildGround();
	void BuildWall(int32 Section, const dh::port::Outline& Line, bool bOuter);

	dh::port::OvalTrack Oval;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Surface;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Ground;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Walls;

	/**
	 * Every tyre's line round the whole track: across it and along the lap,
	 * or from above in the arena.
	 * Red is how deep (half is untouched, more is pressed in, less is heaped
	 * up), green how much it was sliding, blue whether anyone's been there.
	 */
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> Marks;

	/** How deep the ground is pressed in, a texel to a cell of dh::port::Ruts: 128 is as it was built, each step 1 mm. */
	UPROPERTY()
	TObjectPtr<UTexture2D> RutsDrawn;
	TSharedPtr<FDHRuts> Soil;

	struct FMarkCorner
	{
		FVector2D At;
		FLinearColor Color;
	};
	TArray<FMarkCorner> NewMarks;  // three to a triangle
	int32 FramesSinceMips = 0;
};
