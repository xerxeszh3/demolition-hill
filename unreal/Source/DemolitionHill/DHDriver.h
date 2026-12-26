// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Components/SceneComponent.h"
#include "CoreMinimal.h"

#include "dh/port/people.hpp"

#include "DHDriver.generated.h"

class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Somebody in a car's seat (dh::port::Person): a body that stays put, a head
 * that goes along with the car, for some a cigarette or a cigar, and a left
 * arm with something to say.
 */
UCLASS()
class UDHDriver : public USceneComponent
{
	GENERATED_BODY()

public:
	/** Attached to the car, and registered. */
	void Sit(int32 Person, const dh::port::Seat& Seat);
	/** Once a frame. Pull: how the car speeds up, in its own space (m/s²); Steer: -1 left .. 1 right; Velocity: through the world (cm/s). */
	void Step(float DeltaSeconds, const dh::port::Vec3& Pull, double Steer, const FVector& Velocity);
	/** Whether to have the arm out of the window, for all to see. */
	void Wave(bool bOn) { bWaves = bOn; }
	/** How far it is: 0 is on the wheel. */
	int32 ArmOut() const { return Arm.arm(); }
	/** Where the face is, in the car's space (cm). */
	FVector Face() const { return GetRelativeTransform().TransformPosition(Neck + FVector(8.0, 0.0, 11.0)); }
	/** All of them, and drawn. */
	bool Here() const;
	/** The same between the eyes, wherever the head is now, and how it's turned. */
	FVector Eyes() const;
	FRotator Nodding() const;
	/** Somebody looks out through them: no head in the way. */
	void LookThrough(bool bOn);

private:
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Head;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> LeftArm;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Arms;  // the same one, further and further out
	dh::port::Salute Arm;
	bool bWaves = false;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Wisp;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Smoke;
	FVector Neck = FVector::ZeroVector;
	FVector Wind = FVector::ZeroVector;
	dh::port::HeadSway Sway;
};
