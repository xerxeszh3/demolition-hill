// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"

#include "DHHud.generated.h"

/** Speed, gear and lap time in the corner; in a race the place and the countdown too. */
UCLASS()
class ADHHud : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
