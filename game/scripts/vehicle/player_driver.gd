# SPDX-License-Identifier: GPL-3.0-or-later
# Feeds local player input into the parent DHVehicle every physics tick.
extends Node

signal reset_requested

## How fast the throttle can open, per second. Keyboard input is all-or-nothing,
## so this stops it from instantly lighting up the tires; analog triggers are
## rarely faster than this anyway. Closing is instant. On slippery ground it
## opens slower in proportion, like a foot that knows better.
@export var throttle_rise_rate := 3.0
const RISE_RATE_GRIP := 0.72  # packed clay
## Ease the pedals and catch slides like the bots do (see DrivingAids).
@export var aids_enabled := true

var _throttle := 0.0
var _aids := DrivingAids.new()
## Last input applied (read by RoundNet to send to the host).
var last_throttle := 0.0
var last_brake := 0.0
var last_steer := 0.0
var last_handbrake := false

var _autopilot := "--autopilot" in OS.get_cmdline_user_args()
var _time := 0.0

@onready var _car: DHVehicle = get_parent()


func _physics_process(delta: float) -> void:
	if not _car.is_alive():
		_car.set_driver_input(0.0, 0.0, 0.0, false)  # wrecked: coast to a stop
		return
	_time += delta
	if _autopilot:
		# Test driver for headless network runs: gentle throttle, slow weave.
		last_throttle = 0.45
		last_brake = 0.0
		last_steer = sin(_time * 0.7) * 0.15
		last_handbrake = false
		_car.set_driver_input(last_throttle, last_brake, last_steer, false)
		return
	var target := Input.get_action_strength("throttle")
	var grip := DrivingAids.rear_grip(_car).x if aids_enabled else RISE_RATE_GRIP
	_throttle = minf(target, _throttle + throttle_rise_rate * clampf(grip / RISE_RATE_GRIP, 0.4, 1.0) * delta)
	last_throttle = _throttle
	last_brake = Input.get_action_strength("brake")
	last_steer = Input.get_axis("steer_left", "steer_right")
	last_handbrake = Input.is_action_pressed("handbrake")
	if aids_enabled:
		_aids.update(_car, last_throttle, last_brake, last_steer, last_handbrake, delta)
		last_throttle = _aids.throttle
		last_brake = _aids.brake
		last_steer = _aids.steer
	_car.set_driver_input(last_throttle, last_brake, last_steer, last_handbrake)


func _unhandled_input(event: InputEvent) -> void:
	if event.is_action_pressed("reset_car") and _car.is_alive():
		reset_requested.emit()
