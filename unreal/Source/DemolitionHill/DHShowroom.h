// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "dh/port/wreck.hpp"

#include "DHShowroom.generated.h"

class UCameraComponent;
class UDHBodywork;
class UDHDriver;
class UStaticMeshComponent;

/** The chosen car on a turntable in the infield, with a camera on it, behind the menu. */
UCLASS()
class ADHShowroom : public AActor
{
	GENERATED_BODY()

public:
	ADHShowroom();
	/** The rows and the page of the menu that have it show the tyres. */
	static constexpr const TCHAR* TyresRow = TEXT("Tyres");
	static constexpr const TCHAR* TyresTitle = TEXT("TYRES");

	void Open(bool bNight);
	/** Nobody in it if there's no such Person. */
	void Show(int32 Style, const FLinearColor& Paint, int32 Person, int32 Tyres, const dh::port::Wear& Wear = dh::port::Wear(), int32 Job = INDEX_NONE, int32 Number = 0, const dh::port::GearSet& Gear = dh::port::kNoGear);
	/** Up close, at whoever drives it. */
	void LookIn(bool bIn) { bClose = bIn; }
	/** Up close, at a front wheel steered out so that its tread shows. */
	void LookAtTyres(bool bAt) { bTyres = bAt; }
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Table;
	UPROPERTY()
	TObjectPtr<USceneComponent> Stand;  // turns
	UPROPERTY()
	TObjectPtr<UDHBodywork> Body;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY()
	TObjectPtr<UDHDriver> Occupant;
	int32 Shown = INDEX_NONE;
	dh::port::Wear Worn;
	int32 Sitting = INDEX_NONE;
	dh::port::GearSet Bolted = dh::port::kNoGear;
	int32 Decorated = INDEX_NONE;  // with that paint job...
	int32 Numbered = 0;            // ... and number
	bool bClose = false;
	bool bTyres = false;
	TArray<FQuat> Straight;  // how the wheels stand
	float NearTyre = 0.0f;  // the same for the wheel
	float Near = 0.0f;  // 0..1, how close the camera has got
	float Clock = 0.0f;
};
