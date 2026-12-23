// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHHud.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"

#include "DHCar.h"

void ADHHud::DrawHUD()
{
	Super::DrawHUD();
	const ADHCar* Car = Cast<ADHCar>(GetOwningPawn());
	if (!Car || !Canvas)
	{
		return;
	}
	const FDHCarStatus Now = Car->Status();
	const FString Gear = Now.Gear < 0 ? TEXT("R") : FString::FromInt(Now.Gear);
	FString Text = FString::Printf(TEXT("%.0f km/h   %s   %.0f rpm\nLap %d   %.1f s"), FMath::Abs(Now.Speed) * 3.6, *Gear, Now.Rpm, Now.Laps + 1, Now.CurrentLap);
	if (Now.Laps > 0)
	{
		Text += FString::Printf(TEXT("   last %.2f s"), Now.LastLap);
	}
	DrawText(Text, FLinearColor::White, 40.0f, Canvas->ClipY - 110.0f, GEngine->GetLargeFont(), 1.6f);
}
