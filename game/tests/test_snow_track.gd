# SPDX-License-Identifier: GPL-3.0-or-later
# The snow track: what the tyres find there, the Christmas dressing, and that
# the truck still gets its trailer up the slopes.
extends "res://tests/test_base.gd"

const HILL_SCENE := preload("res://scenes/hill/hill_round.tscn")
const HILL_SCRIPT := preload("res://scenes/hill/hill_round.gd")
const SEDAN := preload("res://scenes/vehicles/sedan.tscn")
const TICKS_PER_SECOND := 120


func _snow_track() -> OvalTrack:
	var track := OvalTrack.new()
	track.paving = OvalTrack.Paving.SNOW
	spawn(track)
	return track


func test_paving_numbers_match_what_the_menu_and_network_use() -> void:
	assert_true(OvalTrack.PAVING_NAMES.size() == OvalTrack.Paving.size(), "a paving without a name")
	assert_true(OvalTrack.PAVING_GRIP.size() == OvalTrack.Paving.size(), "a paving without a grip figure")
	assert_true(OvalTrack.PAVING_BANK.size() == OvalTrack.Paving.size(), "a paving without a slope")
	assert_true(OvalTrack.PAVING_NAMES[OvalTrack.Paving.SNOW] == "Snow", "--track=snow finds another track")
	assert_true(preload("res://scripts/vehicle/truck_driver.gd").PAVING_SPEED.size() == OvalTrack.Paving.size(), "a paving without a truck speed")
	assert_true(HILL_SCRIPT.clean_paving(2) == OvalTrack.Paving.SNOW, "valid choice lost")
	assert_true(HILL_SCRIPT.clean_paving(3) == OvalTrack.Paving.DIRT, "accepted a paving that doesn't exist")


func test_wheels_find_snow_deep_snow_and_ice() -> void:
	var track := _snow_track()
	var seen := {}
	var cars: Array[DHVehicle] = []
	for i in 24:
		var car: DHVehicle = SEDAN.instantiate()
		car.audio_enabled = false
		car.can_sleep = false
		car.transform = track.transform_at(8.0 + i * 16.0, [-2.0, 7.2, 1.0][i % 3]).translated(Vector3.UP * 0.7)
		spawn(car)
		cars.append(car)
	await physics_frames(TICKS_PER_SECOND)
	for car in cars:
		for wheel in 4:
			if car.is_wheel_in_contact(wheel):
				seen[car.get_wheel_surface(wheel)] = true
	assert_true(seen.has(GroundSurface.SNOW), "no packed snow: %s" % seen)
	assert_true(seen.has(GroundSurface.DEEP_SNOW), "no deep snow by the walls: %s" % seen)
	assert_true(seen.has(GroundSurface.ICE), "no ice anywhere: %s" % seen)
	for surface: int in seen:
		assert_true(GroundSurface.is_snowy(surface), "found %s on the snow track" % GroundSurface.name_of(surface))


func test_snow_banks_less_than_clay() -> void:
	var clay := OvalTrack.new()
	spawn(clay)
	var snow := _snow_track()
	assert_true(snow.banking() > 3.0 and snow.banking() < clay.banking(), "snow slopes %.1f degrees, clay %.1f" % [snow.banking(), clay.banking()])


## Regression guard: on a steeper slope a car nosed into the inner wall spun
## its wheels there for the rest of the round.
func test_car_can_back_away_from_the_inner_wall_on_every_surface() -> void:
	for paving: int in OvalTrack.Paving.values():
		var track := OvalTrack.new()
		track.paving = paving as OvalTrack.Paving
		spawn(track)
		var car: DHVehicle = SEDAN.instantiate()
		car.audio_enabled = false
		car.transform = track.transform_at(150.0, -5.0).translated(Vector3.UP * 0.6).rotated_local(Vector3.UP, PI * 0.5)
		spawn(car)
		for i in 2 * TICKS_PER_SECOND:
			car.set_driver_input(0.6, 0.0, 0.0, false)
			await tree.physics_frame
		var from := track.track_coords(car.global_position).y
		for i in 3 * TICKS_PER_SECOND:
			car.set_driver_input(0.0, 1.0, 0.0, false)
			await tree.physics_frame
		var moved := track.track_coords(car.global_position).y - from
		assert_true(moved > 1.5, "%s: only backed up %.1f m in 3 s" % [OvalTrack.PAVING_NAMES[paving], moved])
		cleanup()


func test_round_on_snow_is_dressed_for_christmas() -> void:
	# Arrange / Act
	var game := tree.root.get_node("Game")
	var before: Dictionary = game.round_config
	game.round_config = {"paving": OvalTrack.Paving.SNOW}
	var round_node: Node = HILL_SCENE.instantiate()
	round_node.bot_count = 0
	spawn(round_node)
	game.round_config = before

	# Assert
	var christmas := round_node.find_child("Christmas", true, false) as Christmas
	assert_true(christmas != null, "no Christmas on the snow track")
	assert_true(round_node.find_child("Grass", true, false) == null, "grass growing through the snow")
	if christmas != null:
		for part in ["Firs", "ChristmasTree", "Snowmen", "Snowfall"]:
			assert_true(christmas.find_child(part, true, false) != null, "no %s" % part)
		var track: OvalTrack = round_node.get_node("Track")
		for fir in christmas.fir_places:
			var lateral := track.track_coords(fir.origin).y
			assert_true(absf(lateral) > track.track_width * 0.5 + 2.0, "a fir on the track at %s" % fir.origin)
	assert_true(round_node.find_children("*", "CollisionObject3D", true, false).filter(
		func(body: Node) -> bool: return christmas != null and christmas.is_ancestor_of(body)).is_empty(), "the dressing can be crashed into")


func test_other_tracks_have_no_christmas() -> void:
	var round_node: Node = HILL_SCENE.instantiate()
	round_node.bot_count = 0
	spawn(round_node)
	assert_true(round_node.find_child("Christmas", true, false) == null, "Christmas on the dirt track")


func test_tyres_throw_snow_up() -> void:
	var sliding := CarEffects.thrown_up(GroundSurface.SNOW, 12.0, Vector2(0.4, 0.3))
	assert_true(sliding.x > 0.3 and sliding.y > 0.1, "a slide threw up %s" % sliding)
	assert_true(CarEffects.thrown_up(GroundSurface.ICE, 12.0, Vector2(0.4, 0.3)).x < sliding.x * 0.5, "ice throws as much as snow")
