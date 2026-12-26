// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * The rev counter's face and needle, painted for exactly as many pixels as
 * they'll cover, so their edges are smooth. After the one in Jim Smith's Demolition
 * Hill (tachometer.gd).
 */
namespace DHDial
{
	constexpr double FullScale = 6000.0;
	constexpr double Redline = 5000.0;

	/** Where the needle points at so many revs: degrees clockwise from the right. */
	double Angle(double Rpm);
	UTexture2D* Face(int32 Size);
	/** Pointing to the right. */
	UTexture2D* Needle(int32 Size);
}
