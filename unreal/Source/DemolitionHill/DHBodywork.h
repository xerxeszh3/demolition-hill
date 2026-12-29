// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <vector>

#include "Components/SceneComponent.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Tasks/Task.h"

#include "dh/port/glass.hpp"
#include "dh/port/snapshot.hpp"
#include "dh/port/spray.hpp"
#include "dh/port/wreck.hpp"

#include "DHBodywork.generated.h"

class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;

/** What a part's mesh holds, read once and shared by every car that has it. */
struct FDHPartShape
{
	struct FSection
	{
		int32 First = 0;  // vertex
		int32 Count = 0;
		int32 Slot = 0;  // material
		bool bGlass = false;
		TArray<int32> Triangles;  // from First
	};
	std::shared_ptr<const dh::port::SheetShape> Sheet;
	TArray<FSection> Sections;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
};

/** One part of one car: the factory mesh until something hits it, then a copy that bends. */
USTRUCT()
struct FDHPart
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Whole;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Bent;
	int32 Piece = INDEX_NONE;  // of the Wreck's
	TSharedPtr<const FDHPartShape> Shape;
	TSharedPtr<dh::port::Sheet> Metal;
	TSharedPtr<dh::port::Glazing> Panes;  // if it's windows
	bool bPanesChanged = false;
	bool bGear = false;  // bolted on
	std::vector<dh::port::Dent> Waiting;
	// Dents aren't there at once: where its corners go (mesh space, cm), how far
	// they still were from there when they set out, and how long ago that was.
	TArray<FVector3f> Going, Behind;
	double Folding = 1e9;  // s
	bool bAtOnce = false;  // what's Waiting happened long ago
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Skins;
	UE::Tasks::TTask<bool> Work;
	bool bWorking = false;
};

/** A piece that came off, lying about. It never gets in a car's way. */
UCLASS()
class ADHDebris : public AActor
{
	GENERATED_BODY()

public:
	ADHDebris();
	/** Points: the part's corners as bent, in its own space (cm). */
	void Take(UPrimitiveComponent* Part, const TArray<FVector>& Points, const FVector& Velocity, const FVector& Spin);

private:
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Hull;  // only to collide with
};

/**
 * The outside of a car: takes knocks, dents, sheds pieces and gets dirty. All
 * on the game thread, except the bending itself.
 */
UCLASS()
class UDHBodywork : public USceneComponent
{
	GENERATED_BODY()

public:
	/** Number: what accessories show that have the car's on them. */
	void Build(const dh::port::CarSetup& Car, int32 Style, uint32 Seed, int32 Number = 0);
	void Paint(const FLinearColor& Color);
	/** A paint job over that (dh::port::paint_job), or none, for a car with that number. It's there a moment later. */
	void Decorate(int32 Job, int32 Number);
	/** R from its own wheels, G thrown at it, A whether that's snow. */
	void Dirty(const FLinearColor& Dirt);
	/** Where the headlamps are, left and right, in the car's space (cm). None if it has none. */
	TArray<FVector> Headlamps() { return FindLamps(false); }
	/** The same behind. */
	TArray<FVector> TailLamps() { return FindLamps(true); }
	/** Whether the piece that holds this one, 0 left and 1 right, is still on the car. */
	bool Wired(int32 Side) const;
	/** How bright the lamps are, 1 as made: R the left headlamp, G the right one, B and A those behind. */
	void Shine(const FLinearColor& Burn);
	/** Something pushes on the car: where, which way (world) and how hard (N s). */
	void Touch(uint64 Other, const FVector& At, const FVector& Push, double Impulse);
	/** Its metal folds, which takes a while: in its own space, as dh::port::Wreck::crash. */
	void Crash(uint64 Other, const dh::port::Vec3& At, const dh::port::Vec3& Push, double Impulse, double Expected) { Wreck.crash(Other, At, Push, Impulse, Expected); }
	/** Once a frame. Sparks and splinters go to Spray, if there is one. */
	void Step(float DeltaSeconds, const dh::port::SprayCar& Trace, dh::port::Spray* Spray);
	void Repair();
	/** Only what it takes to drive on; it looks no better for it. */
	void Patch() { Wreck.patch(); }
	/** Whether there's no glass in the side window nearest to here (car space, m). */
	bool Open(const dh::port::Vec3& At) const;
	/** Every window breaks. For tests. */
	void Smash();
	/** Whole but for this, which happened long ago. After Build. */
	void Wear(const dh::port::Wear& Was);

	/** In somebody else's game: the host says what hurts it. After Build. */
	void Follow() { Wreck.follow(); }
	/** How much harder than usual every knock is on it. After Build. */
	void SetFrailty(double Times) { Wreck.set_frailty(Times); }
	/** The engine dies. */
	void Stop() { Wreck.stop(); }
	void Tell(const dh::port::KnockNews& Knock);
	void Tell(uint8 Repairs, const dh::port::Health& Health);
	/** Counts up each time it's made whole. */
	uint8 Repairs() const { return RepairsDone; }

	const dh::port::Wreck& State() const { return Wreck; }
	int32 PiecesLost() const { return Lost; }
	int32 PanesLost() const;
	/** Where windows cracked or broke in the last Step, in the car's space. */
	const std::vector<dh::port::Vec3>& GlassBroken() const { return Broken; }
	int32 Hits() const { return Knocks; }
	double HardestHit() const { return Hardest; }  // N s

private:
	TArray<FVector> FindLamps(bool bBehind);
	/** What the part's called after its car: "_Glass" and so on, "" for the shell. */
	FDHPart* AddPart(const dh::port::CarSetup& Car, const FString& Name, int32 Piece, bool bBends);
	FDHPart& AddPart(UStaticMesh* From, int32 Piece, bool bBends, bool bGlass);
	/** Whatever's still being bent is done, and to be seen. */
	void Settle(FDHPart& Part);
	void AddWindows(const dh::port::CarSetup& Car, const FString& Name, int32 Piece, bool bBreaks, uint32 Seed);
	/** Panes of it that cracked or broke. */
	void Shatter(FDHPart& Part, const std::vector<int>& Which, const dh::port::SprayCar& Trace, dh::port::Spray* Spray);
	void Bend(FDHPart& Part);
	void Show(FDHPart& Part);
	/** Has every material drawn on bent metal once, out of sight: the first time one is, it's grey for a moment. */
	void WarmUp();
	/** Blackens round the engine as it burns. */
	void Blacken(float DeltaSeconds, double Burns);
	/** Takes its latest dents a bit further. */
	void Fold(FDHPart& Part, double DeltaSeconds);
	ADHDebris* BreakOff(FDHPart& Part, const dh::port::SprayCar& Trace);

	UPROPERTY()
	TArray<FDHPart> Parts;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Skins;
	UPROPERTY()
	TArray<TWeakObjectPtr<ADHDebris>> Debris;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Warming;
	UPROPERTY()
	TObjectPtr<UTexture2D> Art;  // the paint job
	int32 Wearing = 0;  // how often that changed
	FLinearColor Place = FLinearColor::Transparent;  // ART in import_art.py
	double Warmed = 0.0;  // s

	dh::port::Wreck Wreck;
	std::vector<dh::port::Vec3> Broken;
	FRandomStream Dice;
	FLinearColor Burning = FLinearColor::White;
	float Soot = 0.0f, SootShown = 0.0f;  // 0..1, from a burning engine
	int32 LampPieces[2] = {INDEX_NONE, INDEX_NONE};  // that hold the headlamps
	/** Whether this is about the car as it is now, mending it first if need be. */
	bool CatchUp(uint8 Repairs);
	uint8 RepairsDone = 0;
	int32 Lost = 0;
	int32 Knocks = 0;
	double Hardest = 0.0;
};
