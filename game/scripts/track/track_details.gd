# SPDX-License-Identifier: GPL-3.0-or-later
# Small things that make the oval look raced on: dirt or snow plowed up against
# the walls, clods thrown to the edges, signs painted on the concrete, a start
# gantry and hay bales. All visual (no collision, so handling is untouched)
# and batched: a handful of draw calls in total.
@tool
class_name TrackDetails
extends Node3D

const SIGN_SIZE := Vector2(6.4, 0.86)
const SIGN_ROWS := 8
const GANTRY_HEIGHT := 6.4
## Clods are split along the lap so far ones can be culled.
const CLOD_SECTORS := 10
const CLODS_PER_SECTOR := 420
const CLOD_RANGE := 55.0

## Where the wall signs hang and the gantry's bars run (kept because a
## MultiMesh can't be read back without a renderer).
var sign_places: Array[Transform3D] = []
var gantry_bars: Array[Transform3D] = []

var _track: OvalTrack
var _rng := RandomNumberGenerator.new()


func build(track: OvalTrack) -> void:
	_track = track
	_rng.seed = 41
	if track.paving != OvalTrack.Paving.PAVED:
		var half := track.track_width * 0.5
		var ground := (track.get_node("TrackSurface") as MeshInstance3D).material_override
		# The plough leaves more snow along the walls than the cars do clay.
		var more := 1.45 if track.paving == OvalTrack.Paving.SNOW else 1.0
		_add_mesh("OuterBerm", _berm(half, -1.0, 0.26 * more, 1.5), ground)
		_add_mesh("InnerBerm", _berm(-half, 1.0, 0.17 * more, 1.0), ground)
		_build_clods()
	_build_signs()
	_build_gantry()
	_build_bales()


# --- Dirt -------------------------------------------------------------------

## Dirt plowed against a wall: a lumpy wedge round the whole lap. `inward` is
## the direction (+1/-1 lateral) from the wall to the racing surface.
func _berm(wall: float, inward: float, height: float, width: float) -> ArrayMesh:
	var noise := FastNoiseLite.new()
	noise.seed = 3 + int(inward)
	noise.frequency = 0.11
	noise.fractal_octaves = 3
	var profile := [Vector2(0.0, 1.0), Vector2(0.22, 0.86), Vector2(0.5, 0.42), Vector2(0.78, 0.12), Vector2(1.0, 0.0)]
	var steps := int(_track.lap_length())
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	st.set_smooth_group(0)
	var columns := profile.size()
	for i in steps + 1:
		var f := float(i) / steps
		# The noise wraps with the lap because it's sampled in world space.
		var here := _track.point_at(_track.lap_length() * f, wall)
		var lump := 0.65 + 0.6 * noise.get_noise_2d(here.x, here.z)
		var spread := 0.8 + 0.5 * noise.get_noise_2d(here.z + 90.0, here.x)
		for k in columns:
			var lateral: float = wall + inward * profile[k].x * width * spread
			var at := _track.point_at(_track.lap_length() * f, lateral)
			var bump := 0.03 * noise.get_noise_2d(at.x * 9.0, at.z * 9.0)
			at = _track.raised(_track.lap_length() * f, lateral, maxf(profile[k].y * height * lump + bump * profile[k].y, 0.0) + (0.012 if k < columns - 1 else 0.004))
			st.set_uv(Vector2(lateral / _track.track_width + 0.5, f))
			st.add_vertex(at)
	for i in steps:
		for k in columns - 1:
			var a := i * columns + k
			var b := a + columns
			var quad := [a, b, a + 1, a + 1, b, b + 1] if inward > 0.0 else [a, a + 1, b, a + 1, b + 1, b]
			for index in quad:
				st.add_index(index)
	st.generate_normals()
	st.generate_tangents()
	return st.commit()


## Clods and stones, thick along the edges and rare on the racing line.
func _build_clods() -> void:
	var mesh := SphereMesh.new()
	mesh.radius = 0.5
	mesh.height = 0.8
	mesh.radial_segments = 6
	mesh.rings = 3
	var material: Material = SurfaceMaterials.snow_ground() if _track.paving == OvalTrack.Paving.SNOW \
		else SurfaceMaterials.pbr("ground112", 0.0, 0.9, Color(0.78, 0.66, 0.56))
	var half := _track.track_width * 0.5
	var sector := _track.lap_length() / CLOD_SECTORS
	for s in CLOD_SECTORS:
		var center := _track.point_at(sector * (s + 0.5))
		var multimesh := MultiMesh.new()
		multimesh.transform_format = MultiMesh.TRANSFORM_3D
		multimesh.mesh = mesh
		multimesh.instance_count = CLODS_PER_SECTOR
		for i in CLODS_PER_SECTOR:
			# Distance in from a wall: most within a couple of metres.
			var from_wall := minf(0.3 + 8.0 * pow(_rng.randf(), 2.6), half)
			var lateral := (half - from_wall) * (1.0 if _rng.randf() < 0.62 else -1.0)
			var size := _rng.randf_range(0.03, 0.1) * (1.8 if _rng.randf() < 0.07 else 1.0)
			var xf := Transform3D(Basis.from_euler(Vector3(_rng.randf() * TAU, _rng.randf() * TAU, 0.0)).scaled(Vector3(size, size * 0.7, size * 1.2)), Vector3.ZERO)
			xf.origin = _track.raised(sector * (s + _rng.randf()), lateral, size * 0.15 + maxf(0.0, 0.16 - from_wall * 0.14)) - center
			multimesh.set_instance_transform(i, xf)
		var clods := _add_multimesh("Clods%d" % s, multimesh, material)
		clods.position = center
		clods.visibility_range_end = CLOD_RANGE + sector * 0.5


# --- Walls ------------------------------------------------------------------

## Signs on both straights: every stretch of the outer wall, fewer inside.
func _build_signs() -> void:
	var half := _track.track_width * 0.5
	var places: Array[Transform3D] = []
	for straight in 2:
		var start := straight * (_track.straight_length + PI * _track.turn_radius)
		var spacing := SIGN_SIZE.x + 2.2
		var count := int((_track.straight_length - 6.0) / spacing)
		var first := (_track.straight_length - (count - 1) * spacing) * 0.5
		for i in count:
			places.append(_sign_transform(start + first + i * spacing, half - 0.03, true))
			if i % 2 == 0:
				places.append(_sign_transform(start + first + i * spacing, -half + 0.03, false))
	sign_places = places.duplicate()
	var banner := _track.level_transform_at(0.0)
	for back in 2:
		var face := banner
		if back == 1:
			face.basis = face.basis.rotated(Vector3.UP, PI)
		# Clear of the truss on both sides.
		face.origin += face.basis.z * 0.42 + Vector3.UP * (_gantry_height() - 0.1)
		face.basis = face.basis.scaled_local(Vector3(1.6, 1.75, 1.0))
		places.append(face)
	var quad := QuadMesh.new()
	quad.size = SIGN_SIZE
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.use_custom_data = true
	multimesh.mesh = quad
	multimesh.instance_count = places.size()
	for i in places.size():
		var on_gantry := i >= places.size() - 2
		multimesh.set_instance_transform(i, places[i])
		multimesh.set_instance_custom_data(i, Color(0.0, 0.0, 0.5) if on_gantry
			else Color(1 + (i * 3) % (SIGN_ROWS - 1), _rng.randf_range(0.25, 0.9), _rng.randf()))
	_add_multimesh("Signs", multimesh, SurfaceMaterials.signs())


## On a wall, facing the track.
func _sign_transform(distance: float, lateral: float, outer: bool) -> Transform3D:
	var along := _track.transform_at(distance, lateral)
	# transform_at faces travel with +X to the outside.
	var basis := along.basis * Basis(Vector3.UP, -PI * 0.5 if outer else PI * 0.5)
	return Transform3D(basis, along.origin + along.basis.y * (_track.wall_height * 0.54))


# --- Gantry and bales ----------------------------------------------------------

## A truss over the start line on two lattice legs outside the walls.
func _build_gantry() -> void:
	var across := _track.track_width * 0.5 + _track.wall_thickness + 0.7
	var height := _gantry_height()
	var bars: Array[Transform3D] = []
	var w := 0.3
	for corner in [Vector2(-w, -w), Vector2(w, -w), Vector2(-w, w), Vector2(w, w)]:
		bars.append(_bar(Vector3(-across - w, height + corner.x, corner.y), Vector3(across + w, height + corner.x, corner.y), 0.07))
		for side in [-1.0, 1.0]:
			bars.append(_bar(Vector3(side * across + corner.x, 0.0, corner.y), Vector3(side * across + corner.x, height + w, corner.y), 0.07))
	var bays := int(across * 2.0 / 0.9)
	for i in bays:
		var x0 := -across + across * 2.0 * i / bays
		var x1 := -across + across * 2.0 * (i + 1) / bays
		var up := w if i % 2 == 0 else -w
		for z in [-w, w]:
			bars.append(_bar(Vector3(x0, height - up, z), Vector3(x1, height + up, z), 0.035))
	for side in [-1.0, 1.0]:
		for i in 7:
			var y0 := height * i / 7.0
			var y1 := height * (i + 1) / 7.0
			var lean := w if i % 2 == 0 else -w
			for z in [-w, w]:
				bars.append(_bar(Vector3(side * across - lean, y0, z), Vector3(side * across + lean, y1, z), 0.035))
	gantry_bars = bars
	var box := BoxMesh.new()
	box.size = Vector3.ONE
	var steel := StandardMaterial3D.new()
	steel.albedo_color = Color(0.55, 0.56, 0.57)
	steel.metallic = 0.7
	steel.roughness = 0.45
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.mesh = box
	multimesh.instance_count = bars.size()
	for i in bars.size():
		multimesh.set_instance_transform(i, bars[i])
	_add_multimesh("Gantry", multimesh, steel).transform = _track.level_transform_at(0.0)


## Above the infield; the outside of the track has already begun to rise here.
func _gantry_height() -> float:
	return GANTRY_HEIGHT + _track.height_at(0.0, _track.track_width * 0.5)


## A square bar between two points, as a scaled unit cube.
static func _bar(from: Vector3, to: Vector3, thickness: float) -> Transform3D:
	var direction := to - from
	var up := Vector3.RIGHT if absf(direction.normalized().y) > 0.95 else Vector3.UP
	var basis := Basis.looking_at(direction, up).scaled_local(Vector3(thickness, thickness, direction.length()))
	return Transform3D(basis, (from + to) * 0.5)


## Hay bales behind the inner wall through both turns, some stacked.
func _build_bales() -> void:
	var lateral := -_track.track_width * 0.5 - _track.wall_thickness - 0.55
	var places: Array[Transform3D] = []
	for turn in 2:
		var start := _track.straight_length + turn * (_track.straight_length + PI * _track.turn_radius)
		var d := 4.0
		while d < PI * _track.turn_radius - 4.0:
			if _rng.randf() < 0.72:
				var xf := _track.transform_at(start + d, lateral)
				xf.basis = xf.basis.rotated(Vector3.UP, _rng.randf_range(-0.12, 0.12))
				places.append(xf.translated(Vector3.UP * 0.25))
				if _rng.randf() < 0.3:
					places.append(xf.translated(Vector3.UP * 0.74).rotated_local(Vector3.UP, _rng.randf_range(-0.25, 0.25)))
			# The centreline is longer than the inner edge.
			d += 1.35 * _track.turn_radius / (_track.turn_radius + lateral)
	var box := BoxMesh.new()
	box.size = Vector3(0.5, 0.48, 1.05)
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.use_colors = true
	multimesh.mesh = box
	multimesh.instance_count = places.size()
	for i in places.size():
		multimesh.set_instance_transform(i, places[i])
		multimesh.set_instance_color(i, Color.from_hsv(_rng.randf_range(0.1, 0.13), _rng.randf_range(0.45, 0.6), _rng.randf_range(0.6, 0.85)))
	var straw := _straw()
	_add_multimesh("HayBales", multimesh, SurfaceMaterials.snow_dusted(1.0, 0.0, 0.55, straw.albedo_texture)
		if _track.paving == OvalTrack.Paving.SNOW else straw)


## Straw: short streaks along the bale, dark between flakes, two strings.
static func _straw() -> StandardMaterial3D:
	var size := 128
	var rng := RandomNumberGenerator.new()
	rng.seed = 8
	var image := Image.create(size, size, false, Image.FORMAT_RGB8)
	image.fill(Color(0.42, 0.38, 0.3))
	for i in 2600:
		var x := rng.randi() % size
		var y := rng.randi() % size
		var shade := rng.randf_range(0.45, 1.0)
		var length := rng.randi_range(4, 16)
		var drift := rng.randf_range(-0.35, 0.35)
		for k in length:
			image.set_pixel(posmod(x + k, size), posmod(y + int(k * drift), size), Color(shade, shade * 0.95, shade * 0.85))
	image.generate_mipmaps()
	var material := StandardMaterial3D.new()
	material.albedo_texture = ImageTexture.create_from_image(image)
	material.vertex_color_use_as_albedo = true
	material.roughness = 1.0
	material.uv1_scale = Vector3(3.0, 2.0, 1.0)
	return material


# --- Helpers ----------------------------------------------------------------

func _add_mesh(node_name: String, mesh: Mesh, material: Material) -> void:
	var instance := MeshInstance3D.new()
	instance.name = node_name
	instance.mesh = mesh
	instance.material_override = material
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(instance)


func _add_multimesh(node_name: String, multimesh: MultiMesh, material: Material) -> MultiMeshInstance3D:
	var instance := MultiMeshInstance3D.new()
	instance.name = node_name
	instance.multimesh = multimesh
	instance.material_override = material
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(instance)
	return instance
