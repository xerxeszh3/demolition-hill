# SPDX-License-Identifier: GPL-3.0-or-later
# Berms, clods, wall signs, start gantry and hay bales round the oval.
extends "res://tests/test_base.gd"


func _track() -> OvalTrack:
	var track := OvalTrack.new()
	tree.root.add_child(track)
	return track


func test_track_details_are_visual_only() -> void:
	# Arrange / Act
	var track := _track()
	var details := track.get_node("Details")

	# Assert
	assert_true(details.find_children("*", "CollisionObject3D", true, false).is_empty(), "details must not touch handling")
	assert_true(details.get_child_count() <= 18, "%d batches: too many draw calls" % details.get_child_count())
	track.free()


func test_berms_stay_low_and_against_their_wall() -> void:
	# Arrange
	var track := _track()
	var half := track.track_width * 0.5

	# Act / Assert
	for berm in ["OuterBerm", "InnerBerm"]:
		var side := 1.0 if berm == "OuterBerm" else -1.0
		var mesh := (track.get_node("Details/" + berm) as MeshInstance3D).mesh
		var arrays := mesh.surface_get_arrays(0)
		for vertex in arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array:
			var coords := track.track_coords(vertex)
			var lateral := coords.y
			var height := vertex.y - track.height_at(coords.x, lateral)
			if height < 0.0 or height > 0.45 or lateral * side < half - 2.2 or lateral * side > half + 0.05:
				assert_true(false, "%s vertex out of place: %s (lateral %.2f)" % [berm, vertex, lateral])
				break
		var up := 0
		for normal in arrays[Mesh.ARRAY_NORMAL] as PackedVector3Array:
			up += 1 if normal.y > 0.0 else 0
		assert_true(up == arrays[Mesh.ARRAY_NORMAL].size(), "%s faces down in places" % berm)
	track.free()


func test_wall_signs_face_the_track() -> void:
	# Arrange
	var track := _track()
	var signs := (track.get_node("Details") as TrackDetails).sign_places

	# Act / Assert
	assert_true(signs.size() > 12, "only %d signs" % signs.size())
	for i in signs.size():
		var xf := signs[i]
		var before := absf(track.track_coords(xf.origin).y)
		var after := absf(track.track_coords(xf.origin + xf.basis.z).y)
		assert_true(after < before, "sign %d faces away from the track" % i)
	track.free()


func test_gantry_clears_the_truck_and_stands_outside_the_walls() -> void:
	# Arrange
	var track := _track()
	var bars := (track.get_node("Details") as TrackDetails).gantry_bars
	var wall := track.track_width * 0.5 + track.wall_thickness

	# Act / Assert
	assert_true(bars.size() > 50, "only %d bars" % bars.size())
	for i in bars.size():
		var bar := bars[i]
		assert_true(absf(bar.origin.x) > wall or bar.origin.y > 4.5, "bar %d is in the way at %s" % [i, bar.origin])
	track.free()
