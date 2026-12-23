# SPDX-License-Identifier: GPL-3.0-or-later
# Body styles that weigh what they look like: who shoves whom, who gets
# hurt, and that none of them is a handful.
extends "res://tests/test_base.gd"

const SEDAN := preload("res://scenes/vehicles/sedan.tscn")
const TICKS_PER_SECOND := 120
const SURFACES := [GroundSurface.PACKED_DIRT, GroundSurface.ASPHALT, GroundSurface.SNOW]


func _ground(surface: int) -> void:
	var ground := StaticBody3D.new()
	ground.set_meta("dh_surface", surface)
	var shape := BoxShape3D.new()
	shape.size = Vector3(1000.0, 2.0, 1000.0)
	var collider := CollisionShape3D.new()
	collider.shape = shape
	collider.position.y = -1.0
	ground.add_child(collider)
	spawn(ground)


func _car(style: int, at := Vector3(0.0, 0.8, 0.0), yaw := 0.0) -> Car:
	var car: Car = SEDAN.instantiate()
	car.body_style = style
	car.audio_enabled = false
	car.transform = Transform3D(Basis(Vector3.UP, yaw), at)
	spawn(car)
	return car


func test_every_style_has_its_own_weight_and_sits_level() -> void:
	_ground(GroundSurface.PACKED_DIRT)
	var cars: Array[Car] = []
	var weights := {}
	for style in CarBodyBuilder.STYLE_NAMES.size():
		cars.append(_car(style, Vector3(style * 5.0, 0.8, 0.0)))
		weights[cars[style].mass] = true
	assert_true(weights.size() == CarBodyBuilder.STYLE_NAMES.size(), "two styles weigh the same")

	await physics_frames(3 * TICKS_PER_SECOND)

	for car in cars:
		var title: String = CarBodyBuilder.STYLE_NAMES[car.body_style]
		assert_almost(car.global_position.y, cars[0].global_position.y, "%s rides at another height" % title, 0.03)
		assert_true(car.global_basis.y.y > 0.9995, "%s sits crooked" % title)


func test_a_heavy_car_shoves_a_light_one_further_than_the_other_way_round() -> void:
	# Tarmac, brakes off: how far a T-bone at 12 m/s sends the car that's hit.
	_ground(GroundSurface.ASPHALT)
	var hatch := CarBodyBuilder.Style.HATCH
	var van := CarBodyBuilder.Style.VAN
	var moved: Array[float] = []
	var hurt: Array[float] = []
	var run := 0
	for pair in [[van, hatch], [hatch, van]]:
		var lane := run * 60.0
		run += 1
		var hit := _car(pair[1], Vector3(lane, 0.8, -8.0), PI * 0.5)
		var ram := _car(pair[0], Vector3(lane, 0.8, 0.0))
		await physics_frames(TICKS_PER_SECOND)
		var from := hit.global_position
		ram.linear_velocity = Vector3(0.0, 0.0, -12.0)
		await physics_frames(TICKS_PER_SECOND)
		moved.append(from.distance_to(hit.global_position))
		hurt.append(1.0 - minf(hit.get_zone_health(Car.Zone.LEFT), hit.get_zone_health(Car.Zone.RIGHT)))

	assert_true(moved[0] > moved[1] * 1.3, "van moved the hatch %.1f m, hatch moved the van %.1f m" % [moved[0], moved[1]])
	assert_true(hurt[0] > hurt[1], "the hatch took %.2f damage, the van %.2f" % [hurt[0], hurt[1]])


## Steady full-lock turning on a floored throttle: the front and rear tyres
## should slide about as much as each other in every car on every surface.
func test_no_car_understeers_or_oversteers_much() -> void:
	for surface: int in SURFACES:
		_ground(surface)
		var cars: Array[Car] = []
		var aids: Array[DrivingAids] = []
		for style in CarBodyBuilder.STYLE_NAMES.size():
			cars.append(_car(style, Vector3(style * 90.0 - 250.0, 0.8, 0.0)))
			aids.append(DrivingAids.new())
		await physics_frames(TICKS_PER_SECOND)
		for car in cars:
			car.linear_velocity = Vector3(0.0, 0.0, -12.0)
		var balance: Array[float] = []
		balance.resize(cars.size())
		var worst: Array[float] = []
		worst.resize(cars.size())
		const TICKS := 4 * TICKS_PER_SECOND
		for tick in TICKS:
			for i in cars.size():
				var car := cars[i]
				aids[i].update(car, 1.0, 0.0, 1.0 if tick > TICKS_PER_SECOND / 4 else 0.0, false, 1.0 / TICKS_PER_SECOND)
				car.set_driver_input(aids[i].throttle, aids[i].brake, aids[i].steer, false)
				var way := car.global_basis.inverse() * car.linear_velocity
				worst[i] = maxf(worst[i], absf(rad_to_deg(atan2(way.x, -way.z))) if way.length() > 2.0 else 0.0)
				if tick >= TICKS / 2:
					var front := absf(car.get_wheel_slip(0).y + car.get_wheel_slip(1).y) * 0.5
					var rear := absf(car.get_wheel_slip(2).y + car.get_wheel_slip(3).y) * 0.5
					balance[i] += rad_to_deg(front - rear) / (TICKS / 2)
			await tree.physics_frame
		for i in cars.size():
			var title := "%s on %s" % [CarBodyBuilder.STYLE_NAMES[i], GroundSurface.name_of(surface)]
			assert_true(absf(balance[i]) < 3.0, "%s: front tyres slide %+.1f degrees more than the rear" % [title, balance[i]])
			assert_true(worst[i] < 22.0, "%s: slid to %.0f degrees" % [title, worst[i]])
		cleanup()


func test_unknown_style_gets_the_sedans_specs() -> void:
	assert_true(CarSpecs.of(99) == CarSpecs.of(CarBodyBuilder.Style.SEDAN), "style 99 has specs of its own")
