# SPDX-License-Identifier: GPL-3.0-or-later
# Bot driving on the real oval behind the real rig: getting out of a spin,
# and passing the truck to unlap before boarding.
extends "res://tests/test_base.gd"

const SEDAN := preload("res://scenes/vehicles/sedan.tscn")
const CHASER_DRIVER := preload("res://scripts/vehicle/chaser_driver.gd")
const HILL_ROUND := preload("res://scenes/hill/hill_round.tscn")
const TICKS_PER_SECOND := 120


## A round with no bots (the idle player sits on the grid), past its countdown.
func _round() -> Node:
	var round_node: Node = HILL_ROUND.instantiate()
	round_node.bot_count = 0
	spawn(round_node)
	# The truck starts behind the grid: get the idle player out of its way.
	round_node.player.global_position = Vector3(0.0, 0.8, 0.0)
	await physics_frames(4 * TICKS_PER_SECOND)
	return round_node


## A bot dropped on the track `behind` metres behind the truck's front bumper.
func _bot(round_node: Node, behind: float, lateral: float, turned := 0.0) -> Car:
	var track: OvalTrack = round_node.get_node("Track")
	var truck_at := track.lap_fraction(round_node.rig.front_bumper()) * track.lap_length()
	var xform := track.transform_at(truck_at - behind, lateral)
	xform = xform.rotated_local(Vector3.UP, turned)  # flat on a sloping turn too
	var car: Car = SEDAN.instantiate()
	car.audio_enabled = false
	car.transform = Transform3D(xform.basis, xform.origin + Vector3.UP * 0.6)
	round_node.add_child(car)
	var chaser := Node.new()
	chaser.name = "Chaser"
	chaser.set_script(CHASER_DRIVER)
	chaser.truck = round_node.rig.truck
	chaser.trailer = round_node.rig.trailer
	chaser.track = track
	chaser.no_progress_seconds = 1000.0  # no respawning out of trouble here
	car.add_child(chaser)
	return car


func test_spun_bot_turns_round_to_face_the_race() -> void:
	# Arrange: facing backwards in the middle of a straight, well behind the rig.
	var round_node: Node = await _round()
	var bot := _bot(round_node, 177.0, 0.0, PI)
	var chaser: Node = bot.get_node("Chaser")

	# Act: the three-point turn takes 9 s or a little over, depending on how
	# the tyres catch.
	await physics_frames(12 * TICKS_PER_SECOND)

	# Assert
	var off := absf(chaser._wrong_way())
	assert_true(off < 45.0, "bot still %.0f degrees off the race direction (state %s)" % [off, chaser.state])
	assert_true(bot.get_forward_speed() > 4.0, "bot isn't driving on (%.1f m/s)" % bot.get_forward_speed())
	round_node.free()


func test_spun_bot_gets_out_of_a_banked_turn() -> void:
	# Regression guard: the U-turn ends nose down against the inner wall, and
	# backing up the slope from there takes some finding of grip.
	var round_node: Node = await _round()
	var bot := _bot(round_node, 90.0, 0.0, PI)
	var chaser: Node = bot.get_node("Chaser")

	await physics_frames(20 * TICKS_PER_SECOND)

	assert_true(absf(chaser._wrong_way()) < 45.0, "bot still %.0f degrees off the race direction" % chaser._wrong_way())
	assert_true(bot.get_forward_speed() > 3.0, "bot isn't driving on (%.1f m/s)" % bot.get_forward_speed())
	round_node.free()


func test_lapped_bot_passes_the_truck_instead_of_boarding() -> void:
	# Arrange: just behind the ramp, a lap down.
	var round_node: Node = await _round()
	var bot := _bot(round_node, 40.0, 4.0)
	var chaser: Node = bot.get_node("Chaser")
	chaser.lapped = true
	var track: OvalTrack = round_node.get_node("Track")
	var boarded := false

	# Act
	var ahead := -1.0
	for i in 35 * TICKS_PER_SECOND:
		await tree.physics_frame
		boarded = boarded or round_node.rig.trailer.carries(bot)
		var lap := track.lap_length()
		ahead = fposmod(track.lap_fraction(bot.global_position) * lap - track.lap_fraction(round_node.rig.front_bumper()) * lap + lap * 0.5, lap) - lap * 0.5
		if ahead > 3.0:
			break

	# Assert
	assert_true(not boarded, "lapped bot boarded the trailer")
	assert_true(ahead > 3.0, "lapped bot never got past the truck (%.1f m, state %s)" % [ahead, chaser.state])
	round_node.free()
