// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"

#include <vector>

#include "dh/port/race.hpp"

#include "DHHud.generated.h"

class ADHCar;
class ADHGameMode;
class UTexture2D;
struct FDHCarStatus;

/** Revs, gear, speed and lap time in the corner; who holds the hill, or the place in a race. */
UCLASS()
class ADHHud : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	/** Pixels to one of a screen 1080 high. */
	float Unit() const;
	float RowsTo(float Top, int32 Count) const;
	/** Across the middle, Down of the way down the screen. */
	void Announce(const FString& Text, const FLinearColor& Color, float Down, float Scale);
	/** The rev counter, and beside it what there's to say about the gears and the engine. */
	void DrawDial(const FDHCarStatus& Now);
	/** Frames a second, if the player wants to know. */
	void DrawCount();
	void DrawHill(const ADHCar& Car, const ADHGameMode& Mode);
	void DrawOthers(const ADHCar& Car, const ADHGameMode& Mode);
	/** Who's still running, how long until you must have hit somebody, and in the end how everybody did. */
	void DrawDerby(const ADHCar& Car, const ADHGameMode& Mode);
	void DrawRace(const ADHCar& Car, const ADHGameMode& Mode);
	/** What you carry, what just happened, and the mud on your windshield. */
	void DrawItems(const ADHGameMode& Mode);
	/** Who came where, with those still on their way at the bottom. */
	void DrawResults(const std::vector<dh::port::Standing>& All, const ADHCar& Car, const ADHGameMode& Mode);

	UPROPERTY()
	TObjectPtr<UTexture2D> Face;
	UPROPERTY()
	TObjectPtr<UTexture2D> Needle;
	UPROPERTY()
	TObjectPtr<UTexture2D> Lamp;
	UPROPERTY()
	TObjectPtr<UTexture2D> ItemPictures;  // a row for each, turning to and fro
	UPROPERTY()
	TObjectPtr<UTexture2D> Splat;
	double FaceRedline = 0.0;  // rpm, what Face was painted for
	double Swung = 0.0;  // rpm the needle has got to
	double DrawnAt = 0.0;
	int32 Counted = 0;  // frames, since CountedFrom
	double CountedFrom = 0.0;
	double Rate = 0.0;
	FString Notice;
	double NoticeTill = 0.0;
	bool bBadNews = false;
	bool bWasManual = false;
	int32 RefusedBefore = 0;
	int32 IgnoredBefore = 0;
	bool bWasWeak = false;
};
