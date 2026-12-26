// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

/** What AMD's kits add to the picture. All of it from the game thread. */
namespace DHPicture
{
	/** "FSR 4.1.2": the version this card would get; empty if it can't be had here. */
	DHPICTURE_API FString Fsr();
	/** Has FSR fill in what isn't drawn, instead of Unreal. Sharpness 0..1. */
	DHPICTURE_API void UseFsr(bool bOn, float Sharpness);
	/** Frames it has made so far; for tests. */
	DHPICTURE_API int64 FsrFrames();
	/** What went wrong with it, if anything did. */
	DHPICTURE_API FString FsrTrouble();

	/** Whether the driver knows Anti-Lag 2. */
	DHPICTURE_API bool HasAntiLag();
	/** Holds each frame back until the card is ready for it, so it's drawn from the newest input. */
	DHPICTURE_API void UseAntiLag(bool bOn);
}
