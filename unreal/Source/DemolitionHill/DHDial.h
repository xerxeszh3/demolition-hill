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
	/** What the scale goes up to for an engine that takes so many revs. */
	double FullScale(double Redline);
	/** Where the needle points at so many revs: degrees clockwise from the right. */
	double Angle(double Rpm, double Redline);
	UTexture2D* Face(int32 Size, double Redline);
	/** Pointing to the right. */
	UTexture2D* Needle(int32 Size);
	/** An engine, as on a dashboard; white, to be lit in any colour. */
	UTexture2D* Lamp(int32 Size);
}
