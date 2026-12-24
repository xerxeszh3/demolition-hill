// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"

#include "DHHud.generated.h"

class ADHCar;
class ADHGameMode;

/** Speed, gear and lap time in the corner; who holds the hill, or the place in a race. */
UCLASS()
class ADHHud : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	/** Pixels to one of a screen 1080 high. */
	float Unit() const;
	/** Across the middle, Down of the way down the screen. */
	void Announce(const FString& Text, const FLinearColor& Color, float Down, float Scale);
	void DrawHill(const ADHCar& Car, const ADHGameMode& Mode);
};
