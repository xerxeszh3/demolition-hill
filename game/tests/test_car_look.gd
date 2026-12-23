# SPDX-License-Identifier: GPL-3.0-or-later
# Procedural car bodies, player car settings and synthesized sounds.
extends "res://tests/test_base.gd"

const SEDAN := preload("res://scenes/vehicles/sedan.tscn")
const NET_SESSION := preload("res://scripts/net/net_session.gd")


func _styled_car(style: int) -> Car:
	var car: Car = SEDAN.instantiate()
	car.body_style = style
	car.number = 42
	car.audio_enabled = false
	car.position = Vector3(0.0, 0.8, 0.0)
	car.freeze = true
	spawn(car)
	return car


func test_every_body_style_builds_a_dense_painted_body() -> void:
	for style in CarBodyBuilder.STYLE_NAMES.size():
		# Arrange / Act
		var car := _styled_car(style)
		var arrays := (car.get_node("Body") as MeshInstance3D).mesh.surface_get_arrays(0)

		# Assert
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		assert_true(vertices.size() > 500, "style %d body too coarse to crush (%d vertices)" % [style, vertices.size()])
		assert_true(arrays[Mesh.ARRAY_COLOR] != null, "style %d body has no panel colours" % style)
		assert_true(car.has_node("Details"), "style %d has no details" % style)
		car.free()


func test_styled_body_crushes_and_keeps_its_panel_colours() -> void:
	# Arrange
	var car := _styled_car(CarBodyBuilder.Style.WAGON)
	car.freeze = false
	await physics_frames(2)
	var body := car.get_node("Body") as MeshInstance3D
	var hit := Vector3(0.0, 0.0, -2.7)
	var before: PackedVector3Array = body.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	var nearest := 0
	for i in before.size():
		if before[i].distance_to(hit) < before[nearest].distance_to(hit):
			nearest = i

	# Act: the signal a nose hit produces.
	car.impacted.emit(hit, Vector3(0.0, 0.0, 1.0), 20000.0, 40.0)
	# Hits are batched; wait for the next mesh rebuild.
	await tree.create_timer(0.12).timeout
	await tree.process_frame

	# Assert: the nose pushed back (toward +Z), colours intact.
	var arrays := body.mesh.surface_get_arrays(0)
	var after: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	assert_true(after[nearest].z > before[nearest].z + 0.05, "styled body was not crushed")
	assert_true(arrays[Mesh.ARRAY_COLOR] != null, "crushing lost the panel colours")


func test_body_style_keeps_the_same_colliders() -> void:
	# Arrange / Act
	var plain: Car = SEDAN.instantiate()
	plain.audio_enabled = false
	spawn(plain)
	var van := _styled_car(CarBodyBuilder.Style.VAN)

	# Assert: what it weighs differs (test_car_specs.gd), what it hits with doesn't.
	assert_true(van.get_node("LowerCollider").shape.size == plain.get_node("LowerCollider").shape.size, "style changed the collider")


func test_player_look_from_the_network_is_clamped() -> void:
	# Arrange
	var hostile := {"paint": Color(5, -2, 0.5, 0.1), "style": 99, "number": -7}

	# Act
	var entry := NET_SESSION._entry("x", hostile)

	# Assert
	assert_true(entry.paint == Color(1, 0, 0.5, 1), "paint not clamped to an opaque colour: %s" % entry.paint)
	assert_true(entry.style == NET_SESSION.STYLE_COUNT - 1, "style not clamped: %d" % entry.style)
	assert_true(entry.number == 0, "number not clamped: %d" % entry.number)


func test_player_look_with_wrong_types_falls_back_to_defaults() -> void:
	# Arrange / Act
	var entry := NET_SESSION._entry("x", {"paint": "red", "style": "van", "number": 4.5})

	# Assert
	assert_true(entry.paint == Color.WHITE and entry.style == 0 and entry.number == 0, "bad types kept: %s" % entry)


func test_generated_body_normals_face_outward() -> void:
	for style in CarBodyBuilder.STYLE_NAMES.size():
		# Arrange
		var p := CarBodyBuilder.profile(style)
		var mesh := CarBodyBuilder.body_mesh(p, Vector4(-1.5, 1.5, -0.37, 0.45))
		var arrays := mesh.surface_get_arrays(0)
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]

		# Act: compare each normal with the direction away from the body's axis.
		var outward := 0
		for i in vertices.size():
			var away := Vector3(vertices[i].x, vertices[i].y - 0.0, 0.0)
			if absf(vertices[i].z) > p.length * 0.5 - 0.01:
				away = Vector3(0.0, 0.0, signf(vertices[i].z))
			if normals[i].dot(away) > 0.0:
				outward += 1

		# Assert
		assert_true(outward > vertices.size() * 0.9, "style %d: only %d of %d normals face out" % [style, outward, vertices.size()])


func test_generated_body_fits_the_collider_footprint() -> void:
	# Arrange / Act
	var aabb := CarBodyBuilder.body_mesh(CarBodyBuilder.profile(CarBodyBuilder.Style.SEDAN)).get_aabb()

	# Assert: same footprint as the 2 x 5.4 m collider, within the trim.
	assert_almost(aabb.size.z, 5.44, "body length", 0.02)
	assert_true(aabb.size.x > 1.9 and aabb.size.x < 2.1, "body width %f" % aabb.size.x)


func test_car_details_merge_into_six_meshes() -> void:
	# Arrange / Act
	var car := _styled_car(CarBodyBuilder.Style.SEDAN)
	var meshes := car.get_node("Details").find_children("*", "MeshInstance3D", false, false)

	# Assert
	assert_true(meshes.size() == 6, "expected Chrome, Trim, Lamps, PaintTrim, Cab and RunningGear, got %d meshes" % meshes.size())
	car.free()


func test_pickup_paints_every_bed_panel() -> void:
	# Arrange
	var truck: Car = load("res://scenes/vehicles/pickup.tscn").instantiate()
	truck.audio_enabled = false
	truck.freeze = true

	# Act
	spawn(truck)
	var panels := truck.find_children("BedPanel*", "MeshInstance3D", true, false)

	# Assert
	assert_true(panels.size() == 4, "found %d bed panels" % panels.size())
	for panel in panels:
		assert_true((panel as MeshInstance3D).get_instance_shader_parameter("paint") == truck.paint, "%s not painted" % panel.name)
	truck.free()


func test_hand_made_model_replaces_generated_body() -> void:
	# Arrange: a minimal glTF with a Body mesh, in a temporary model folder.
	var dir := "user://test_car_models"
	DirAccess.make_dir_recursive_absolute(dir)
	var scene := Node3D.new()
	scene.name = "Sedan"
	var body := MeshInstance3D.new()
	body.name = "Body"
	var box := BoxMesh.new()
	box.size = Vector3(2.0, 0.8, 5.2)
	box.subdivide_width = 4
	box.subdivide_depth = 10
	body.mesh = box
	scene.add_child(body)
	body.owner = scene
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	document.append_from_scene(scene, state)
	document.write_to_filesystem(state, dir + "/sedan.glb")
	scene.free()
	var saved_dirs := CarModels.search_dirs
	CarModels.search_dirs = [dir]
	CarModels.clear_cache()

	# Act
	var car := _styled_car(CarBodyBuilder.Style.SEDAN)
	var size := (car.get_node("Body") as MeshInstance3D).mesh.get_aabb().size

	# Assert
	CarModels.search_dirs = saved_dirs
	CarModels.clear_cache()
	DirAccess.remove_absolute(dir + "/sedan.glb")
	DirAccess.remove_absolute(dir)
	assert_true(size.is_equal_approx(Vector3(2.0, 0.8, 5.2)), "model body not used: %s" % size)
	assert_true(not (car.get_node("Cabin") as Node3D).visible, "cabin should hide when the model has none")
	car.free()


func test_bodies_taper_toward_both_ends() -> void:
	for style in CarBodyBuilder.STYLE_NAMES.size():
		var p := CarBodyBuilder.profile(style)
		var half: float = p.length * 0.5
		var name: String = CarBodyBuilder.STYLE_NAMES[style]
		assert_true(CarShape.taper(p, -half) < 0.97 and CarShape.taper(p, half) < 0.99, "%s is a box" % name)
		assert_almost(CarShape.taper(p, 0.0), 1.0, "%s narrows at the doors" % name, 1e-6)
		assert_true(CarShape.end_inset(p, -1.0, 0.8, 0.0) > CarShape.end_inset(p, -1.0, 0.0, 0.0) + 0.02, "%s has a flat nose" % name)


func test_fenders_stand_above_the_hood() -> void:
	# Arrange
	var p := CarBodyBuilder.profile(CarBodyBuilder.Style.MUSCLE)
	var section := CarShape._body_section(0.97, -0.5, 0.28, p, -1.6)

	# Act: highest point over the fender, lowest between it and the bulge.
	var fender := -INF
	var valley := INF
	for point in section:
		if point.y > 0.2 and point.x > 0.8:
			fender = maxf(fender, point.y)
		elif point.y > 0.2 and point.x > 0.45 and point.x < 0.7:
			valley = minf(valley, point.y)

	# Assert
	assert_true(fender > valley + 0.005, "hood isn't set between the fenders (%.3f, %.3f)" % [fender, valley])


func test_torn_off_hood_keeps_its_own_panel() -> void:
	# Arrange / Act
	var car := _styled_car(CarBodyBuilder.Style.SEDAN)
	var body := car.get_node("Body") as MeshInstance3D

	# Assert
	for lid in CarBodyBuilder.lids_of(car):
		for param in ["panel", "side_panels", "seams"]:
			assert_true(lid.get_instance_shader_parameter(param) == body.get_instance_shader_parameter(param), "%s lost %s" % [lid.name, param])
	car.free()


func test_number_is_painted_on_the_skin_so_dents_cannot_hide_it() -> void:
	for style in CarBodyBuilder.STYLE_NAMES.size():
		# Arrange / Act
		var car := _styled_car(style)

		# Assert
		for part in ["Body", "Cabin"]:
			var painted: Vector4 = (car.get_node(part) as MeshInstance3D).get_instance_shader_parameter("number")
			assert_true(painted.z == 4.0 and painted.w == 2.0, "style %d %s number: %s" % [style, part, painted])
		assert_true(car.find_children("*", "Label3D", true, false).is_empty(), "style %d number floats off the skin" % style)
		car.free()


func test_roof_rails_are_part_of_the_cabin_so_they_bend_with_it() -> void:
	# Arrange
	var car := _styled_car(CarBodyBuilder.Style.VAN)
	var bare := CarShape.cabin(CarBodyBuilder.profile(CarBodyBuilder.Style.VAN).cabin)

	# Act
	var built := (car.get_node("Cabin") as MeshInstance3D).mesh

	# Assert
	var count := func(mesh: Mesh) -> int: return mesh.surface_get_array_len(0)
	assert_true(count.call(built) > count.call(bare), "no rails in the cabin mesh")
