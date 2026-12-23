# SPDX-License-Identifier: GPL-3.0-or-later
# The parts of driving a player can't feel through a key or a trigger: how
# close the tyres are to letting go. Players and bots both get it; without it
# a floored throttle in a turn ends in a spin.
#
# Everything is judged against the ground under each tyre, the way a rally
# driver changes style with the surface: tarmac grips best with next to no
# slip, clay with some, snow with a lot, so the looser it is the more the
# wheels may spin and the further the tail may hang out.
#
# It works on the inputs, never on the car: the tyres still decide what
# happens, slides still happen, and what a network client sends the host is
# the result. The handbrake turns the slide catching and traction help off,
# for a driver who wants the car to come round.
class_name DrivingAids
extends RefCounted

## Slip angles and ratios here are shares of the one where the tyre grips
## best on this ground (DHVehicle.get_wheel_grip).

## How far the rear tyres may slide before the car is caught...
const FREE_SLIDE := 0.8
## ...and the steering put on per radian of slide past that.
const CATCH_GAIN := 3.0
## Slides are judged by where they'll be this many seconds on, so the tail is
## met on its way out (and when it swings back) instead of once it's there.
const LOOK_AHEAD := 0.2
## Turning faster than the tyres can hold means a slide is on its way:
## steering put on per rad/s over what the grip allows.
const SPIN_GAIN := 1.5
## Holding the key turns the front wheels to here: more only scrubs them.
const FRONT_SLIP := 0.75
## How fast the wheel turns (full inputs a second) at a crawl and at speed: a
## key is all or nothing, and slamming the wheel over is how slides start.
const STEER_RATE := Vector2(6.0, 1.5)
const STEER_RATE_SPEED := 15.0
const SLIDE_RATE_BLEND := 0.15  # smooths the bumps out of the slide's speed
## Wheelspin allowed in a straight line, and the share of it left when the
## rear tyres are cornering as hard as they can.
const DRIVE_SLIP := 1.1
const CORNERING_SHARE := 0.25
const LEAST_THROTTLE := 0.15
## The same for braking, where wheels lock quicker than they spin up.
const BRAKE_SLIP := 1.3
const LEAST_BRAKE := 0.08
const BRAKE_SHUT := 12.0
const BRAKE_OPEN := 3.0
## How fast the limit follows the tyres, per second.
const EASE_GAIN := 4.0
const EASE_SHUT := 5.0
const EASE_OPEN := 1.5
## Pedal travel to throttle: 1 is a straight line, lower opens gently first
## and leaves the top half of the pedal for the top three quarters of the
## power. On tarmac grip, and on none at all; other ground is in between.
const PEDAL_LINEAR := Vector2(0.75, 0.1)
const TARMAC_GRIP := 0.85
## Slides are caught above the first speed, in full from the second (m/s over
## the ground).
const CATCH_FROM := 3.0
const CATCH_FULL := 6.0
## Seconds after letting go of the handbrake before the help is all back.
const HANDBRAKE_FADE := 0.6
## Wheelspin (m/s of tread over ground) that's always allowed: slip ratios
## blow up near a standstill.
const FREE_SPIN := Vector2(1.5, 0.5)

var throttle := 0.0
var brake := 0.0
var steer := 0.0

var _throttle_limit := 1.0
var _brake_limit := 1.0
var _help := 1.0
var _wheel := 0.0
var _last_slide := 0.0
var _slide_rate := 0.0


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
		_wheel = raw_steer
		return
	_throttle_limit = _ease_throttle(car, _throttle_limit, delta)
	_brake_limit = _ease_brake(car, _brake_limit, delta)
	throttle = minf(pedal_curve(raw_throttle, rear_grip(car).x), lerpf(1.0, _throttle_limit, _help))
	brake = minf(raw_brake, _brake_limit)
	var slide := _rear_slide(car)
	_slide_rate = lerpf(_slide_rate, (slide - _last_slide) / delta, SLIDE_RATE_BLEND)
	_last_slide = slide
	var correction := _slide_correction(car, slide + _slide_rate * LOOK_AHEAD)
	_wheel = _turn_wheel(car, raw_steer, correction, delta)
	steer = clampf(_limit_lock(car, _wheel, correction) + correction * _help, -1.0, 1.0)


## The driver's hands: `raw_steer` reached at a human pace. Letting go and
## steering into a slide are as fast as the car allows.
func _turn_wheel(car: DHVehicle, raw_steer: float, correction: float, delta: float) -> float:
	if raw_steer * correction > 0.0:
		return raw_steer
	var from := _wheel if _wheel * raw_steer > 0.0 else 0.0
	if absf(raw_steer) <= absf(from):
		return raw_steer
	var rate := lerpf(STEER_RATE.x, STEER_RATE.y, clampf(car.get_ground_relative_speed() / STEER_RATE_SPEED, 0.0, 1.0))
	return move_toward(from, raw_steer, rate * delta)


## Throttle for a pedal position on ground with this much grip: the less
## there is, the finer the first half of the travel.
static func pedal_curve(pedal: float, grip: float) -> float:
	var linear := lerpf(PEDAL_LINEAR.y, PEDAL_LINEAR.x, clampf(grip / TARMAC_GRIP, 0.0, 1.0))
	return pedal * (linear + (1.0 - linear) * pedal)


## What the driven tyres stand on (see DHVehicle.get_wheel_grip), going by the
## one with more grip: the other only lights up through the open differential.
static func rear_grip(car: DHVehicle) -> Vector3:
	var left := car.get_wheel_grip(2)
	var right := car.get_wheel_grip(3)
	return left if left.x > right.x else right


## Moves the throttle limit (0-1) to where the driven tyres pull hardest. The
## harder the car corners the less wheelspin it allows, so the driven tyres keep the grip to hold the tail.
static func _ease_throttle(car: DHVehicle, limit: float, delta: float) -> float:
	var speed := maxf(absf(car.get_ground_relative_speed()), 1.0)
	var grip := rear_grip(car)
	var ratio := maxf(car.get_wheel_slip(2).x, car.get_wheel_slip(3).x)
	var cornering := clampf(absf(_rear_slide(car)) / grip.z, 0.0, 1.0) if speed > CATCH_FROM else 0.0
	var allowed := maxf(grip.y * DRIVE_SLIP * lerpf(1.0, CORNERING_SHARE, cornering), lerpf(FREE_SPIN.x, FREE_SPIN.y, cornering) / speed)
	# Opens while there's grip to spare and closes in proportion once there
	# isn't, so it settles where the tyre pulls hardest instead of hunting.
	var spare := 1.0 - maxf(ratio, 0.0) / allowed
	return clampf(limit + clampf(spare * EASE_GAIN, -EASE_SHUT, EASE_OPEN) * delta, LEAST_THROTTLE, 1.0)


## Eases the brakes off as a wheel nears locking up. While cornering the rear
## wheels get less of them: a locked rear tyre has no side grip at all.
static func _ease_brake(car: DHVehicle, limit: float, delta: float) -> float:
	var speed := absf(car.get_ground_relative_speed())
	if speed < CATCH_FROM:
		return minf(limit + EASE_SHUT * delta, 1.0)
	var cornering := clampf(absf(_rear_slide(car)) / rear_grip(car).z, 0.0, 1.0)
	var spare := 1.0
	for wheel in 4:
		if car.is_wheel_in_contact(wheel):
			var allowed := car.get_wheel_grip(wheel).y * BRAKE_SLIP
			if wheel >= 2:
				allowed *= lerpf(1.0, CORNERING_SHARE, cornering)
			spare = minf(spare, 1.0 + car.get_wheel_slip(wheel).x / allowed)
	return clampf(limit + clampf(spare * EASE_GAIN, -BRAKE_SHUT, BRAKE_OPEN) * delta, LEAST_BRAKE, 1.0)


## `raw_steer`, held where the front tyres grip best. Steering into a slide
## always gets all the lock there is.
func _limit_lock(car: DHVehicle, raw_steer: float, correction: float) -> float:
	var speed := car.get_ground_relative_speed()
	if raw_steer * correction > 0.0 or speed < CATCH_FROM:
		return raw_steer
	var side := signf(raw_steer)
	var best := maxf(car.get_wheel_grip(0).z, car.get_wheel_grip(1).z) * FRONT_SLIP
	# The front tyres slip further by as much as the wheels turn further.
	var slip := (car.get_wheel_slip(0).y + car.get_wheel_slip(1).y) * 0.5 * side
	var most := (car.get_steer_angle() * side + best - slip) / car.get_steer_limit()
	most = lerpf(1.0, clampf(most, 0.0, 1.0), clampf((speed - CATCH_FROM) / (CATCH_FULL - CATCH_FROM), 0.0, 1.0) * _help)
	return side * minf(absf(raw_steer), most)


## Steering (+ = right) that turns the nose back toward where the car is going.
static func _slide_correction(car: DHVehicle, slide: float) -> float:
	var speed := car.get_ground_relative_speed()
	if speed < CATCH_FROM or not (car.is_wheel_in_contact(2) or car.is_wheel_in_contact(3)):
		return 0.0
	var grip := rear_grip(car)
	var correction := -signf(slide) * maxf(absf(slide) - FREE_SLIDE * grip.z, 0.0) * CATCH_GAIN
	var turning := car.angular_velocity.y  # + = left
	if turning * slide < 0.0:  # still coming round, not straightening up
		# A slope leaning into the turn holds the car as well.
		var lean := car.global_basis.x.y * signf(turning)
		var fastest := maxf(grip.x + lean, 0.1) * 9.81 / speed
		correction += signf(turning) * maxf(absf(turning) - fastest, 0.0) * SPIN_GAIN
	return correction * clampf((speed - CATCH_FROM) / (CATCH_FULL - CATCH_FROM), 0.0, 1.0)


## Slip angle of the rear axle, rad. Positive: the tail is going left, the
## nose has come round to the right. Measured at the tyres, so it's right on
## a moving trailer too.
static func _rear_slide(car: DHVehicle) -> float:
	return (car.get_wheel_slip(2).y + car.get_wheel_slip(3).y) * 0.5
