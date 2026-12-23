# SPDX-License-Identifier: GPL-3.0-or-later
# Ground materials as DHVehicle.get_wheel_surface() reports them (the same
# numbers as dh::vehicle::Surface).
class_name GroundSurface
extends RefCounted

const LOOSE_DIRT := 0
const PACKED_DIRT := 1
const MUD := 2
const GRASS := 3
const CONCRETE := 4
const STEEL := 5
const WOOD := 6
const ASPHALT := 7
const SNOW := 8
const DEEP_SNOW := 9
const ICE := 10

const NAMES := ["loose dirt", "packed dirt", "mud", "grass", "concrete", "steel", "wood", "asphalt", "snow", "deep snow", "ice"]


static func name_of(surface: int) -> String:
	return NAMES[surface] if surface >= 0 and surface < NAMES.size() else "?"


static func is_snowy(surface: int) -> bool:
	return surface >= SNOW and surface <= ICE


## Ground that tyres sink into and throw up, as against concrete, tarmac and
## the trailer.
static func is_soft(surface: int) -> bool:
	return surface < CONCRETE or is_snowy(surface)
