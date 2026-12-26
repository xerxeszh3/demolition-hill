// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

#include "dh/port/gamepads.hpp"

/**
 * PlayStation's gamepads on a PC, by cable or Bluetooth. Unreal only knows those
 * that Windows takes for an Xbox's; these are read straight from the device, and
 * become ordinary gamepads to the rest of the game. Those that Steam or DS4Windows
 * already present as an Xbox's are left to them.
 */
namespace DHGamepad
{
	/** When the module starts: Unreal asks for them with the first gamepad it looks for. */
	void Register();
	void Unregister();
	/** What the one that was used within the last moment is, or None. */
	dh::port::PadKind InUse();
	/** What's plugged in, if any. */
	dh::port::PadKind Attached();
	/** Reports read so far, for tests. */
	int32 Heard();
}
