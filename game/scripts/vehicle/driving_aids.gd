# SPDX-License-Identifier: GPL-3.0-or-later
# The parts of driving a player can't feel through a key or a trigger: how
# close the tyres are to letting go. Bots have always had this (see
# DrivingUtil); without it a floored throttle in a turn ends in a spin.
#
# It works on the inputs, never on the car: the tyres still decide what
# happens, slides still happen, and what a network client sends the host is
# the result. The handbrake turns the slide catching and traction help off,
# for a driver who wants the car to come round.
class_name DrivingAids
extends RefCounted

## Rear slip angle (rad) the car may hang out before it's caught.
const FREE_SLIDE := 0.16
## Steering put on per radian of slide past that.
const CATCH_GAIN := 3.0
## Turning faster than the tyres can hold means a slide is on its way:
## steering put on per rad/s over what GRIP_G of cornering allows.
const SPIN_GAIN := 1.5
const GRIP_G := 0.6
## Full steering input gives all the lock up to this speed (m/s), and less in
## proportion above it: more would only scrub the front tyres.
const FULL_LOCK_SPEED := 8.0
const LEAST_LOCK := 0.25
## Slip ratio the driven wheels may reach in a straight line, and the slip
## angle (rad) by which cornering leaves them only a quarter of that.
const DRIVE_SLIP := 0.2
const CORNERING_SLIP := 0.22
const LEAST_THROTTLE := 0.2
## Slides are caught above the first speed, in full from the second (m/s over
## the ground).
const CATCH_FROM := 3.0
const CATCH_FULL := 6.0
## Seconds after letting go of the handbrake before the help is all back.
const HANDBRAKE_FADE := 0.6

var throttle := 0.0
var brake := 0.0
var steer := 0.0

var _throttle_limit := 1.0
var _brake_limit := 1.0
var _help := 1.0


## Shapes one tick of driver input into `throttle`, `brake` and `steer`.
func update(car: DHVehicle, raw_throttle: float, raw_brake: float, raw_steer: float, handbrake: bool, delta: float) -> void:
	throttle = raw_throttle
	brake = raw_brake
	steer = raw_steer
	_help = 0.0 if handbrake else minf(_help + delta / HANDBRAKE_FADE, 1.0)
	# In reverse the pedals swap over and slip runs the other way. A frozen car
	# (riding the trailer as a network client) has only old tyre readings.
	if car.get_gear() < 0 or car.freeze:
		_throttle_limit = 1.0
		_brake_limit = 1.0
		return
	_throttle_limit = _ease_throttle(car, _throttle_limit, delta)
	_brake_limit = DrivingUtil.ease_brake(car, _brake_limit, delta)
	throttle = minf(raw_throttle, lerpf(1.0, _throttle_limit, _help))
	brake = minf(raw_brake, _brake_limit)
	var correction := _slide_correction(car)
	# Steering into a slide always gets all the lock there is.
	var into_slide := raw_steer * correction > 0.0
	var lock := 1.0 if into_slide else clampf(FULL_LOCK_SPEED / maxf(car.get_ground_relative_speed(), 1.0), LEAST_LOCK, 1.0)
	steer = clampf(raw_steer * lerpf(1.0, lock, _help) + correction * _help, -1.0, 1.0)


## Like DrivingUtil.ease_throttle, but the harder the car corners the less
## wheelspin it allows, so the driven tyres keep the grip to hold the tail.
static func _ease_throttle(car: DHVehicle, limit: float, delta: float) -> float:
	var speed := maxf(absf(car.get_ground_relative_speed()), 1.0)
	var ratio := maxf(car.get_wheel_slip(2).x, car.get_wheel_slip(3).x)
	var cornering := clampf(absf(_rear_slide(car)) / CORNERING_SLIP, 0.0, 1.0) if speed > CATCH_FROM else 0.0
	# Slip ratio blows up near a standstill, so there must be real wheelspin
	# (m/s) as well.
	var spinning := ratio > DRIVE_SLIP * lerpf(1.0, 0.25, cornering) and ratio * speed > lerpf(1.5, 0.5, cornering)
	return clampf(limit + (-4.0 if spinning else 1.2) * delta, LEAST_THROTTLE, 1.0)


## Steering (+ = right) that turns the nose back toward where the car is going.
static func _slide_correction(car: DHVehicle) -> float:
	var speed := car.get_ground_relative_speed()
	if speed < CATCH_FROM or not (car.is_wheel_in_contact(2) or car.is_wheel_in_contact(3)):
		return 0.0
	var slide := _rear_slide(car)
	var correction := -signf(slide) * maxf(absf(slide) - FREE_SLIDE, 0.0) * CATCH_GAIN
	var turning := car.angular_velocity.y  # + = left
	if turning * slide < 0.0:  # still coming round, not straightening up
		correction += signf(turning) * maxf(absf(turning) - GRIP_G * 9.81 / speed, 0.0) * SPIN_GAIN
	return correction * clampf((speed - CATCH_FROM) / (CATCH_FULL - CATCH_FROM), 0.0, 1.0)


## Slip angle of the rear axle, rad. Positive: the tail is going left, the
## nose has come round to the right. Measured at the tyres, so it's right on
## a moving trailer too.
static func _rear_slide(car: DHVehicle) -> float:
	return (car.get_wheel_slip(2).y + car.get_wheel_slip(3).y) * 0.5
