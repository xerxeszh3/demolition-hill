// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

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
	void Open(bool bNight);
	void Show(int32 Style, const FLinearColor& Paint, int32 Person);
	/** Up close, at whoever drives it. */
	void LookIn(bool bIn) { bClose = bIn; }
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
	int32 Sitting = INDEX_NONE;
	bool bClose = false;
	float Near = 0.0f;  // 0..1, how close the camera has got
	float Clock = 0.0f;
};
