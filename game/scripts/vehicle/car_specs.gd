# SPDX-License-Identifier: GPL-3.0-or-later
# What each body style weighs and what goes with that: engine, brakes and
# springs. A light car darts and stops short but gets shoved about; a heavy
# one is slow to get going and hard to move off the trailer.
#
# Every machine builds its cars from the style in the round's car list, so
# this needs nothing extra over the network.
class_name CarSpecs
extends RefCounted

## The car everything else is measured against: sedan.tscn as it stands.
const STANDARD_MASS := 1900.0
const FRAGILITY_RANGE := Vector2(0.7, 1.4)

## `mass` in kg; `power`: engine torque against the sedan's;
## `grip`: how well its tyres suit it (wide on the muscle car, skinny for all
## that weight on the van); `nose`: share of
## the weight on the front wheels; `height`: centre of mass, metres from the
## body's origin (0.6 m up); `front_roll` and `rear_roll`: anti-roll bars for
## a sedan's weight, N/m, which set how the car balances in a turn.
const SPECS := {
	CarBodyBuilder.Style.SEDAN: {"mass": 1900.0, "power": 1.00, "grip": 1.00, "nose": 0.52, "height": -0.15, "front_roll": 15000.0, "rear_roll": 8000.0},
	CarBodyBuilder.Style.COUPE: {"mass": 1700.0, "power": 0.98, "grip": 1.01, "nose": 0.53, "height": -0.17, "front_roll": 15000.0, "rear_roll": 8000.0},
	CarBodyBuilder.Style.WAGON: {"mass": 2150.0, "power": 0.95, "grip": 0.98, "nose": 0.48, "height": -0.13, "front_roll": 15000.0, "rear_roll": 8000.0},
	CarBodyBuilder.Style.HATCH: {"mass": 1350.0, "power": 0.80, "grip": 1.03, "nose": 0.54, "height": -0.15, "front_roll": 15000.0, "rear_roll": 8000.0},
	CarBodyBuilder.Style.VAN: {"mass": 2400.0, "power": 1.02, "grip": 0.95, "nose": 0.51, "height": -0.04, "front_roll": 15000.0, "rear_roll": 8000.0},
	CarBodyBuilder.Style.MUSCLE: {"mass": 1780.0, "power": 1.35, "grip": 1.04, "nose": 0.55, "height": -0.19, "front_roll": 15000.0, "rear_roll": 8000.0},
}


static func of(style: int) -> Dictionary:
	return SPECS.get(style, SPECS[CarBodyBuilder.Style.SEDAN])


## Sets a fresh car (still as sedan.tscn describes it) up as `style`.
static func apply(car: DHVehicle, style: int) -> void:
	var spec := of(style)
	var share: float = spec.mass / STANDARD_MASS
	car.mass = spec.mass
	car.center_of_mass = Vector3(0.0, spec.height, (0.5 - spec.nose) * car.wheelbase)
	# Springs, dampers and brakes to match, so every car sits level at the same
	# height and stops in about the same distance. Tyres grip a little worse the
	# harder they're pressed, which leaves the heavy ones short on top of `grip`.
	car.spring_rate *= share
	car.bump_damping *= share
	car.rebound_damping *= share
	car.front_anti_roll = spec.front_roll * share
	car.rear_anti_roll = spec.rear_roll * share
	car.brake_torque_front *= share
	car.brake_torque_rear *= share
	car.handbrake_torque *= share
	car.engine_torque_scale *= spec.power
	car.grip_scale *= spec.grip
	# The same crash changes a light car's speed more, and bends it more.
	car.fragility = clampf(1.0 / share, FRAGILITY_RANGE.x, FRAGILITY_RANGE.y)
