# SPDX-License-Identifier: GPL-3.0-or-later
# Sloped turns: the shape, what cars and the rig do on it, and what stands on it.
extends "res://tests/test_base.gd"

const MID_TURN := 150.0  # metres round the lap: the middle of the far turn
const MID_STRAIGHT := 50.0


func _track() -> OvalTrack:
	var track := OvalTrack.new()
	spawn(track)
	return track


func _car(xform: Transform3D) -> DHVehicle:
	var car: DHVehicle = preload("res://scenes/vehicles/sedan.tscn").instantiate()
	car.transform = xform.translated(Vector3.UP * 0.8)
	spawn(car)
	return car


func test_turns_slope_up_to_the_outside_and_straights_are_flat() -> void:
	# Arrange
	var track := _track()
	var half := track.track_width * 0.5

	# Act / Assert
	var rise := track.point_at(MID_TURN, half).y - track.point_at(MID_TURN, -half).y
	assert_almost(rad_to_deg(atan2(rise, track.track_width)), track.bank_angle, "slope in the turn", 0.01)
	assert_almost(track.point_at(MID_TURN, -half).y, 0.0, "inside edge", 1e-6)
	for lateral in [-half, 0.0, half]:
		assert_almost(track.point_at(MID_STRAIGHT, lateral).y, 0.0, "straight", 1e-6)
		assert_almost(track.point_at(MID_STRAIGHT + track.lap_length() * 0.5, lateral).y, 0.0, "back straight", 1e-6)


func test_slope_has_no_steps_or_jumps_all_the_way_round() -> void:
	# Arrange
	var track := _track()
	var half := track.track_width * 0.5
	const FASTEST := 25.0  # m/s

	# Act / Assert: at speed the outside line never falls away faster than a car does.
	for d in int(track.lap_length()):
		var heights := [track.height_at(d - 2.0, half), track.height_at(d, half), track.height_at(d + 2.0, half)]
		var bend: float = (heights[0] + heights[2] - 2.0 * heights[1]) / 4.0
		assert_true(absf(bend) * FASTEST * FASTEST < 0.7 * 9.81, "jump at %d m (%.1f m/s^2)" % [d, bend * FASTEST * FASTEST])


func test_transform_stands_square_on_the_slope() -> void:
	# Arrange
	var track := _track()

	for d in range(0, 400, 10):
		for lateral in [-6.0, 0.0, 6.0]:
			# Act
			var xform := track.transform_at(d, lateral)
			var out := track.point_at(d, lateral + 0.5) - track.point_at(d, lateral - 0.5)
			var along := track.point_at(d + 0.2, lateral) - track.point_at(d - 0.2, lateral)

			# Assert
			assert_true(absf(xform.basis.y.dot(out.normalized())) < 0.01, "not square across at %d" % d)
			assert_true(absf(xform.basis.y.dot(along.normalized())) < 0.01, "not square along at %d" % d)
			assert_true(xform.basis.x.dot(out) > 0.9, "+X isn't outward at %d" % d)
			assert_almost(xform.basis.determinant(), 1.0, "basis at %d" % d, 1e-4)


func test_parked_car_stays_put_on_the_slope() -> void:
	# Arrange
	var track := _track()
	var car := _car(track.transform_at(MID_TURN, 3.0))
	car.set_driver_input(0.0, 0.0, 0.0, true)
	await physics_frames(90)
	var before := car.global_position

	# Act
	await physics_frames(240)

	# Assert
	assert_true(car.global_position.distance_to(before) < 0.1, "slid %.2f m" % car.global_position.distance_to(before))
	assert_almost(rad_to_deg(car.global_basis.y.angle_to(Vector3.UP)), track.bank_angle, "leaning with the track", 2.0)
	for wheel in 4:
		assert_true(car.is_wheel_in_contact(wheel), "wheel %d in the air" % wheel)


func test_wheels_find_the_same_grip_map_on_the_slope() -> void:
	# Arrange
	var track := _track()
	var car := _car(track.transform_at(MID_TURN, 7.6))

	# Act
	await physics_frames(30)

	# Assert: the loose cushion up by the outer wall.
	assert_true(car.get_wheel_surface(1) == 0, "outside wheel on surface %d" % car.get_wheel_surface(1))


func test_slope_lets_turns_be_taken_faster() -> void:
	# Arrange
	var track := _track()
	var banked := track.corner_speed_limit(MID_TURN)

	# Act
	track.bank_angle = 0.0

	# Assert
	assert_true(banked > track.corner_speed_limit(MID_TURN) * 1.1, "no faster than flat")


func test_walls_have_no_gap_under_them() -> void:
	# Arrange
	var track := _track()
	await physics_frames(2)
	var space := track.get_world_3d().direct_space_state

	# Act / Assert: a ray skimming the ground meets each wall all the way round.
	for d in range(0, 400, 5):
		for side in [-1.0, 1.0]:
			var edge: float = side * track.track_width * 0.5
			var ray := PhysicsRayQueryParameters3D.create(track.raised(d, edge - side * 1.5, 0.12), track.raised(d, edge, 0.12) + (track.point_at(d, edge) - track.point_at(d, edge - side)) * 0.4)
			var hit := space.intersect_ray(ray)
			assert_true(not hit.is_empty(), "gap under the %s wall at %d" % ["outer" if side > 0.0 else "inner", d])


func test_rig_is_laid_along_the_slope_without_touching_it() -> void:
	# Arrange
	var track := _track()

	for d in [0.0, 22.0, 85.0, 100.0, 125.0, MID_TURN, 200.0, 215.0]:
		# Act
		var rig := TruckRig.spawn(tree.root, track.transform_at(d), 0.1, track)

		# Assert: every corner of the trailer is above ground, and the hitch isn't folded.
		var trailer := rig.trailer
		for corner in [Vector3(-1.4, -0.63, 9.4), Vector3(1.4, -0.63, 9.4), Vector3(-1.5, -0.13, -6.0), Vector3(1.5, -0.13, -6.0)]:
			var at: Vector3 = trailer.transform * corner
			var under := track.track_coords(at)
			var ground := track.height_at(under.x, under.y)
			assert_true(at.y > ground + 0.05, "trailer corner %.2f m into the ground at %.0f" % [ground - at.y, d])
		assert_true(absf(rig.hitch_angle()) < 35.0, "folded %.0f degrees at %.0f" % [rig.hitch_angle(), d])
		for node in [rig.hitch, rig.trailer, rig.truck]:
			node.free()


## Regression guard: the rig is a long stiff thing in a bowl. The ramp's toe
## used to dig in and lift the trailer off its wheels, which stopped the truck.
func test_trailer_stays_on_its_wheels_through_the_turn() -> void:
	var track := OvalTrack.new()
	spawn(track)
	for d: float in [110.0, 150.0, 190.0]:
		var rig := TruckRig.spawn(tree.root, track.transform_at(d), 0.1, track)
		await physics_frames(120)
		var carried := 0.0
		for wheel in 4:
			carried += rig.trailer.get_wheel_load(wheel)
		assert_true(carried > rig.trailer.mass * 9.81 * 0.4, "at %.0f m the trailer's wheels carry %.0f N" % [d, carried])
		var shape := (rig.trailer.get_node("RampCollider") as CollisionShape3D).shape as ConvexPolygonShape3D
		for corner in shape.points:
			var at: Vector3 = (rig.trailer.get_node("RampCollider") as Node3D).global_transform * corner
			var on_track := track.track_coords(at)
			assert_true(at.y > track.height_at(on_track.x, on_track.y) - 0.01, "at %.0f m the ramp is %.2f m into the ground" % [d, track.height_at(on_track.x, on_track.y) - at.y])
		for node: Node in [rig.hitch, rig.trailer, rig.truck]:
			node.free()
