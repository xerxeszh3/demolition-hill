// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHHud.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

#include "DHCar.h"
#include "DHGameMode.h"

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
	if (Now.Engine < 0.995)
	{
		Text += FString::Printf(TEXT("   engine %.0f%%"), Now.Engine * 100.0);
	}
	if (Now.Engine <= 0.0)
	{
		const FString Dead(TEXT("Engine's dead: R for a repaired car"));
		float Wide = 0.0f, High = 0.0f;
		GetTextSize(Dead, Wide, High, GEngine->GetLargeFont(), 2.5f);
		DrawText(Dead, FLinearColor(1.0f, 0.35f, 0.15f), (Canvas->ClipX - Wide) * 0.5f, Canvas->ClipY * 0.3f, GEngine->GetLargeFont(), 2.5f);
	}
	DrawText(Text, FLinearColor::White, 40.0f, Canvas->ClipY - 110.0f, GEngine->GetLargeFont(), 1.6f);

	const ADHGameMode* Race = GetWorld()->GetAuthGameMode<ADHGameMode>();
	if (!Race || Race->CarCount() < 2)
	{
		return;
	}
	DrawText(FString::Printf(TEXT("%d / %d"), Race->PlaceOf(Car), Race->CarCount()), FLinearColor::White, 40.0f, 40.0f, GEngine->GetLargeFont(), 3.0f);
	const FString Call = Now.HeldFor > 0.0 ? FString::FromInt(FMath::CeilToInt(Now.HeldFor))
		: Now.Laps == 0 && Now.CurrentLap < 1.0 ? FString(TEXT("GO")) : FString();
	if (!Call.IsEmpty())
	{
		float Wide = 0.0f, High = 0.0f;
		GetTextSize(Call, Wide, High, GEngine->GetLargeFont(), 7.0f);
		DrawText(Call, FLinearColor(1.0f, 0.75f, 0.2f), (Canvas->ClipX - Wide) * 0.5f, Canvas->ClipY * 0.28f, GEngine->GetLargeFont(), 7.0f);
	}
}
