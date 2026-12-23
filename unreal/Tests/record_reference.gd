# SPDX-License-Identifier: GPL-3.0-or-later
# Records what the Godot game does, for the Unreal port to be held against:
# the shape and grip of the track, and cars driven with the same keys on every
# surface. Run it again after changing the Godot game's handling or track:
#
#   godot --headless --fixed-fps 120 --path game \
#       --script ../unreal/Tests/record_reference.gd -- "$PWD/unreal"
extends SceneTree

const TICKS := 120
const SURFACES := {"clay": 1, "asphalt": 7, "snow": 8}
## Seconds, throttle, brake, steer: a launch, a floored turn, a change of
## direction, a lifted-off turn and a stop with the wheel over.
const KEYS := [[4.0, 1.0, 0.0, 0.0], [3.0, 1.0, 0.0, 1.0], [2.0, 1.0, 0.0, -1.0], [1.5, 0.0, 0.0, -1.0], [1.5, 1.0, 0.0, 0.0], [3.0, 0.0, 1.0, 0.4]]

var _out := ""


func _initialize() -> void:
	_out = OS.get_cmdline_user_args()[0]
	_run.call_deferred()


func _run() -> void:
	_record_track()
	var cars := FileAccess.open(_out + "/Tests/reference/cars.csv", FileAccess.WRITE)
	cars.store_line("style,mass,com_y,com_z,fragility,inertia_xx,inertia_yy,inertia_zz,inertia_yz")
	for surface: String in SURFACES:
		var drive := FileAccess.open("%s/Tests/reference/drive_%s.csv" % [_out, surface], FileAccess.WRITE)
		drive.store_line("style,time,x,y,z,speed,yaw,gear,rpm")
		var runs := []
		for style in 6:
			runs.append(await _drive(style, SURFACES[surface], cars if surface == "clay" else null))
		for lines in runs:
			for line in lines:
				drive.store_line(line)
	quit()


func _record_track() -> void:
	var file := FileAccess.open(_out + "/Tests/reference/track.csv", FileAccess.WRITE)
	file.store_line("paving,along,lateral,x,y,z,right_x,right_y,right_z,up_x,up_y,up_z,to_turn,limit,surface,mu")
	for paving in 3:
		var track = load("res://scripts/track/oval_track.gd").new()
		track.paving = paving
		var ground = load("res://scripts/track/track_ground.gd").build(track)
		for i in 60:
			var along: float = i * track.lap_length() / 60.0 + 0.37
			for lateral: float in [-12.0, -8.6, -4.0, 0.0, 3.3, 8.2, 9.8, 12.0]:
				var at: Vector3 = track.point_at(along, lateral)
				var pose: Transform3D = track.transform_at(along, lateral)
				file.store_line(",".join([paving, along, lateral, at.x, at.y, at.z, pose.basis.x.x, pose.basis.x.y, pose.basis.x.z,
					pose.basis.y.x, pose.basis.y.y, pose.basis.y.z, track.distance_to_turn(along), track.corner_speed_limit(along, lateral),
					ground.get_surface(at), ground.get_friction(at)].map(func(v): return str(v))))
		if paving == 0:
			var damp: PackedFloat32Array = load("res://scripts/track/track_ground.gd").damp_map(track.track_width, track.lap_length())
			var inc := FileAccess.open(_out + "/Source/DemolitionHill/Core/src/damp_map.inc", FileAccess.WRITE)
			inc.store_line("// How damp the clay is (or icy the snow), 0-255: 36 across from the inner wall, 256 along")
			inc.store_line("// the lap. Written by unreal/Tests/record_reference.gd.")
			for row in damp.size() / 36:
				inc.store_line(",".join(Array(damp.slice(row * 36, row * 36 + 36)).map(func(v): return str(roundi(v * 255.0)))) + ",")
		track.free()


func _keys(throttle: float, brake: float, steer: float) -> void:
	for pair in [["throttle", throttle], ["brake", brake], ["steer_left", maxf(-steer, 0.0)], ["steer_right", maxf(steer, 0.0)]]:
		if pair[1] > 0.0:
			Input.action_press(pair[0], pair[1])
		else:
			Input.action_release(pair[0])


func _drive(style: int, surface: int, cars: FileAccess) -> Array:
	var ground := StaticBody3D.new()
	ground.set_meta("dh_surface", surface)
	var box := BoxShape3D.new()
	box.size = Vector3(4000.0, 2.0, 4000.0)
	var collider := CollisionShape3D.new()
	collider.shape = box
	collider.position.y = -1.0
	ground.add_child(collider)
	root.add_child(ground)
	var car = load("res://scenes/vehicles/sedan.tscn").instantiate()
	car.audio_enabled = false
	car.body_style = style
	car.can_sleep = false
	car.position.y = 0.8
	ground.add_child(car)
	var driver := Node.new()
	driver.set_script(load("res://scripts/vehicle/player_driver.gd"))
	car.add_child(driver)
	_keys(0.0, 0.0, 0.0)
	for i in 3 * TICKS:
		await physics_frame
	if cars != null:
		var state := PhysicsServer3D.body_get_direct_state(car.get_rid())
		# World axes turned to the car's own.
		var axes: Basis = car.global_basis.orthonormalized()
		var inertia := axes.transposed() * state.inverse_inertia_tensor.inverse() * axes
		cars.store_line(",".join([style, car.mass, car.center_of_mass.y, car.center_of_mass.z, car.fragility, inertia.x.x, inertia.y.y, inertia.z.z, inertia.y.z].map(func(v): return str(v))))
	var lines := []
	var tick := 0
	for key in KEYS:
		_keys(key[1], key[2], key[3])
		for i in int(key[0] * TICKS):
			if tick % 12 == 0:
				var ahead: Vector3 = -car.global_basis.z
				lines.append(",".join([style, tick / float(TICKS), car.global_position.x, car.global_position.y, car.global_position.z, car.linear_velocity.length(),
					rad_to_deg(atan2(ahead.x, -ahead.z)), car.get_gear(), car.get_engine_rpm()].map(func(v): return str(v))))
			tick += 1
			await physics_frame
	ground.free()
	return lines
