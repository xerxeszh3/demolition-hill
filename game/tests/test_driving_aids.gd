# SPDX-License-Identifier: GPL-3.0-or-later
# The help between the player's keys and the car: it keeps a floored car from
# spinning, but leaves handbrake turns, reverse and trailer riding alone.
extends "res://tests/test_base.gd"

const SEDAN := preload("res://scenes/vehicles/sedan.tscn")
const TICKS_PER_SECOND := 120
const PACKED_DIRT := GroundSurface.PACKED_DIRT

var _aids: DrivingAids


## A car at `speed` m/s along -Z on flat ground.
func _moving_car(speed: float, surface := PACKED_DIRT) -> DHVehicle:
	var ground := StaticBody3D.new()
	ground.set_meta("dh_surface", surface)
	var shape := BoxShape3D.new()
	shape.size = Vector3(1000.0, 2.0, 1000.0)
	var collider := CollisionShape3D.new()
	collider.shape = shape
	collider.position.y = -1.0
	ground.add_child(collider)
	spawn(ground)
	var car: DHVehicle = SEDAN.instantiate()
	car.position = Vector3(0.0, 0.8, 0.0)
	spawn(car)
	await physics_frames(TICKS_PER_SECOND)
	car.linear_velocity = Vector3(0.0, 0.0, -speed)
	_aids = DrivingAids.new()
	await _drive(car, 0.4, 0.3, 0.0, 0.0)
	return car


## Drives with the aids; returns the most the car pointed away from where it
## was going, in degrees.
func _drive(car: DHVehicle, seconds: float, throttle: float, brake: float, steer: float, handbrake := false) -> float:
	var worst := 0.0
	for i in int(seconds * TICKS_PER_SECOND):
		_aids.update(car, throttle, brake, steer, handbrake, 1.0 / TICKS_PER_SECOND)
		car.set_driver_input(_aids.throttle, _aids.brake, _aids.steer, handbrake)
		await tree.physics_frame
		var way := car.global_basis.inverse() * car.linear_velocity
		if car.linear_velocity.length() > 2.0:
			worst = maxf(worst, absf(rad_to_deg(atan2(way.x, -way.z))))
	return worst


func test_flooring_it_through_a_turn_does_not_spin_the_car() -> void:
	for speed: float in [10.0, 15.0, 20.0]:
		var car: DHVehicle = await _moving_car(speed)

		var slide: float = await _drive(car, 3.0, 1.0, 0.0, 1.0)

		var turned := absf(rad_to_deg(car.global_basis.get_euler().y))
		assert_true(slide < 30.0, "%.0f m/s: slid to %.0f degrees" % [speed, slide])
		assert_true(turned > 45.0 or car.global_basis.z.z < 0.0, "%.0f m/s: only turned %.0f degrees" % [speed, turned])
		assert_true(car.get_forward_speed() > 9.0, "%.0f m/s: scrubbed down to %.1f m/s" % [speed, car.get_forward_speed()])
		cleanup()


func test_car_still_steers_with_the_brakes_full_on() -> void:
	var car: DHVehicle = await _moving_car(18.0)

	await _drive(car, 1.2, 0.0, 1.0, 1.0)

	var turned := absf(rad_to_deg(car.global_basis.get_euler().y))
	assert_true(turned > 12.0, "locked up and went straight on (%.0f degrees)" % turned)
	assert_true(car.get_forward_speed() < 14.0, "barely slowed: %.1f m/s" % car.get_forward_speed())


func test_pedal_opens_gently_and_more_so_the_less_grip_there_is() -> void:
	for grip: float in [0.2, 0.46, 0.72, 0.85]:
		assert_almost(DrivingAids.pedal_curve(0.0, grip), 0.0, "engine pulls with the pedal up")
		assert_almost(DrivingAids.pedal_curve(1.0, grip), 1.0, "floored isn't full throttle")
	var snow := DrivingAids.pedal_curve(0.4, 0.46)
	var clay := DrivingAids.pedal_curve(0.4, 0.72)
	var tarmac := DrivingAids.pedal_curve(0.4, 0.85)
	assert_true(snow < clay and clay < tarmac and tarmac < 0.4, "at 40%% pedal: snow %.2f, clay %.2f, tarmac %.2f" % [snow, clay, tarmac])


func test_braking_in_a_turn_does_not_bring_the_tail_round() -> void:
	# Regression guard: the rear wheels used to lock before the help eased off.
	for surface: int in [PACKED_DIRT, GroundSurface.SNOW]:
		var car: DHVehicle = await _moving_car(16.0, surface)
		await _drive(car, 1.0, 0.5, 0.0, 1.0)

		var slide: float = await _drive(car, 1.5, 0.0, 1.0, 1.0)

		assert_true(slide < 25.0, "%s: slid to %.0f degrees" % [GroundSurface.name_of(surface), slide])
		cleanup()


func test_a_long_handbrake_pull_still_spins_the_car() -> void:
	var car: DHVehicle = await _moving_car(15.0)

	var slide: float = await _drive(car, 1.6, 0.0, 0.0, 1.0, true)

	assert_true(slide > 60.0, "handbrake only got %.0f degrees of slide" % slide)


func test_steering_into_a_slide_gets_full_lock() -> void:
	var car: DHVehicle = await _moving_car(18.0)
	# Tail out to the left: nose turned right of where the car is going.
	car.global_basis = Basis(Vector3.UP, deg_to_rad(-25.0))
	await physics_frames(2)

	_aids.update(car, 0.0, 0.0, -1.0, false, 1.0 / TICKS_PER_SECOND)
	assert_almost(_aids.steer, -1.0, "countersteer was held back")

	_aids.update(car, 0.0, 0.0, 0.0, false, 1.0 / TICKS_PER_SECOND)
	assert_true(_aids.steer < -0.3, "slide not caught (steer %.2f)" % _aids.steer)


func test_a_frozen_car_gets_the_drivers_inputs_untouched() -> void:
	# Regression guard: a network client's car is frozen while it rides the
	# trailer. Its last tyre readings (here: wheels locked at speed) must not
	# hold the brakes off for the whole ride.
	var car: DHVehicle = await _moving_car(15.0)
	for i in 20:
		car.set_driver_input(0.0, 1.0, 1.0, false)
		await tree.physics_frame
	car.freeze = true

	for i in TICKS_PER_SECOND:
		_aids.update(car, 0.0, 1.0, 1.0, false, 1.0 / TICKS_PER_SECOND)

	assert_almost(_aids.brake, 1.0, "brakes held off")
	assert_almost(_aids.steer, 1.0, "steering changed")
