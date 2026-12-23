# SPDX-License-Identifier: GPL-3.0-or-later
# AI for the pickup towing the trailer: follows the oval's racing line using
# TruckBehavior for its inconsistent speed and line.
extends Node

@export var base_speed := 9.5  # m/s, about 21 mph
@export var steer_gain := 1.8
@export var lookahead := 9.0
## Cornering and slowing the driver plans for (g, m/s^2): well inside what the
## clay gives, with a trailer pushing from behind.
@export var corner_grip := 0.4
@export var gentle_braking := 2.0
## Recovery: if the rig jackknifes past this angle for this long, or the truck
## is stuck for `stuck_seconds`, the driver "straightens out" (rig reset).
@export var jackknife_angle := 80.0
@export var jackknife_seconds := 1.0
@export var stuck_seconds := 6.0

## Share of `base_speed` on each surface (OvalTrack.Paving). The cars lose a
## third of their pace on snow; at its usual speed the truck couldn't be caught.
const PAVING_SPEED := [1.0, 1.0, 0.75]

signal recovered

var track: OvalTrack
var behavior: TruckBehavior
var rig: TruckRig
## Cars to carry along if the rig has to be reset (set by the round).
var riders: Array = []
var recoveries := 0
var _speed_integral := 0.0
var _jackknifed_for := 0.0
var _stuck_for := 0.0
var _traction_limit := 1.0

@onready var _truck: DHVehicle = get_parent()


func setup(track_node: OvalTrack, seed_value: int, personality: TruckBehavior.Personality, rig_value: TruckRig = null) -> void:
	track = track_node
	rig = rig_value
	var max_lateral := track.track_width * 0.5 - 4.0
	behavior = TruckBehavior.new(seed_value, personality, base_speed * PAVING_SPEED[track.paving], max_lateral)


func _physics_process(delta: float) -> void:
	if track == null or behavior == null:
		return
	behavior.step(delta)
	var here := track.lap_fraction(_truck.global_position) * track.lap_length()
	if _needs_recovery(delta):
		rig.reset_to(track.transform_at(here, behavior.lateral_offset), riders, track)
		recoveries += 1
		recovered.emit()
		return
	var ahead := lookahead + absf(_truck.get_forward_speed()) * 0.5
	var target := track.point_at(here + ahead, behavior.lateral_offset)
	var steer := DrivingUtil.steer_toward(_truck, target, steer_gain)

	var speed := _truck.get_forward_speed()
	var corner := track.corner_speed_limit(here, behavior.lateral_offset, corner_grip, gentle_braking)
	var error := minf(behavior.target_speed, corner) - speed
	_speed_integral = clampf(_speed_integral + error * delta * 0.1, -0.3, 0.5)
	var throttle := 0.0
	var brake := 0.0
	if error < -1.2:
		brake = clampf(-error * 0.15, 0.0, 0.5)
		_speed_integral = 0.0
	else:
		throttle = clampf(0.2 + error * 0.3 + _speed_integral, 0.0, 1.0)
	# Ease off when the rear tyres break loose, like a driver feeling wheelspin.
	# Slip ratio explodes near a standstill (it divides by road speed), so
	# judge wheelspin by slip speed instead: tyre surface vs ground, in m/s.
	var ratio := maxf(_truck.get_wheel_slip(2).x, _truck.get_wheel_slip(3).x)
	# Clay pulls hardest at about 18% slip, and past that the back end has no
	# side grip left to hold a corner.
	var spinning := ratio > 0.15 and ratio * maxf(absf(speed), 0.5) > 1.2
	var least := 0.45 if absf(speed) < 4.0 else 0.1
	_traction_limit = clampf(_traction_limit + (-2.5 if spinning else 0.6) * get_physics_process_delta_time(), least, 1.0)
	throttle = minf(throttle, _traction_limit)
	_truck.set_driver_input(throttle, brake, steer, false)


func _needs_recovery(delta: float) -> bool:
	if rig == null:
		return false
	_jackknifed_for = _jackknifed_for + delta if absf(rig.hitch_angle()) > jackknife_angle else 0.0
	var stuck := absf(_truck.get_forward_speed()) < 1.0 and behavior.target_speed > 5.0
	_stuck_for = _stuck_for + delta if stuck else 0.0
	if _jackknifed_for >= jackknife_seconds or _stuck_for >= stuck_seconds:
		_jackknifed_for = 0.0
		_stuck_for = 0.0
		return true
	return false
