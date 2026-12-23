# SPDX-License-Identifier: GPL-3.0-or-later
# What turns the fair into a Christmas one on the snow track: a big lit tree
# with presents in the infield, firs round the ground, snowmen, snow on the
# roofs and more of it coming down. Visual only, all generated here.
class_name Christmas
extends Node3D

const LIGHT_COLORS := [Color(1.0, 0.12, 0.08), Color(0.15, 1.0, 0.25), Color(1.0, 0.72, 0.25), Color(0.95, 0.95, 1.0), Color(0.2, 0.45, 1.0)]
const NEEDLES := Color(0.025, 0.075, 0.04)
const TRUNK := Color(0.07, 0.045, 0.03)
const BIG_TREE_HEIGHT := 13.0
const TREE_LIGHTS := 260
const FIRS_OUTSIDE := 90
const FIRS_INFIELD := 14
const FLAKES := 4200
## Metres of snowfall round the camera.
const SNOWFALL := Vector3(24.0, 9.0, 24.0)

## Where the firs stand (a MultiMesh can't be read back without a renderer).
var fir_places: Array[Transform3D] = []

var _track: OvalTrack
var _snowfall: GPUParticles3D


func build(track: OvalTrack, bulb_material: Material, light_budget: int) -> void:
	_track = track
	var rng := RandomNumberGenerator.new()
	rng.seed = 1225
	_build_firs(rng)
	_build_big_tree(rng, bulb_material, light_budget)
	_build_snowmen(rng)
	_build_snowfall()


func _process(_delta: float) -> void:
	var camera := get_viewport().get_camera_3d()
	if camera != null and _snowfall != null:
		# Ahead of the camera and above it; flakes already falling stay put.
		_snowfall.global_position = camera.global_position + Vector3.UP * 4.0 - camera.global_basis.z * Vector3(1.0, 0.0, 1.0) * 12.0


# --- Trees ----------------------------------------------------------------------

## A fir one metre tall, tiers of branches on a trunk.
static func fir_mesh(sides := 9) -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	_cone(st, 0.0, 0.2, 0.035, 0.03, 6, TRUNK, 0.0)
	var tiers := 6
	for i in tiers:
		var f := float(i) / tiers
		var bottom := lerpf(0.1, 0.84, f)
		_cone(st, bottom, minf(bottom + 0.3 - 0.1 * f, 1.0), lerpf(0.3, 0.075, f), 0.0 if i == tiers - 1 else lerpf(0.09, 0.02, f), sides, NEEDLES, 0.35)
	return st.commit()


## A tier of branches: `droop` pulls every other corner in and down.
static func _cone(st: SurfaceTool, bottom: float, top: float, wide: float, narrow: float, sides: int, color: Color, droop: float) -> void:
	var corners := sides * (2 if droop > 0.0 else 1)
	st.set_color(color)
	for i in corners:
		var ring: Array[Vector3] = []
		for k: int in [i, i + 1]:
			var turn := TAU * k / corners
			var tucked := droop if k % 2 == 1 else 0.0
			var out := Vector3(cos(turn), 0.0, sin(turn))
			ring.append(out * wide * (1.0 - tucked) + Vector3.UP * (bottom + tucked * wide * 0.25))
			ring.append(out * narrow + Vector3.UP * top)
		for corner in [ring[0], ring[2], ring[1], ring[1], ring[2], ring[3]]:
			var outward := Vector3(corner.x, 0.0, corner.z).normalized() if Vector2(corner.x, corner.z).length() > 0.001 else Vector3.UP
			st.set_normal((outward + Vector3.UP * (0.9 if droop > 0.0 else 0.0)).normalized())
			st.add_vertex(corner)


func _build_firs(rng: RandomNumberGenerator) -> void:
	# Clear of the grandstand, the booths, the towers, the parked cars and,
	# behind the turns, the foot of the banking.
	var straight := _track.straight_length
	var turn: float = PI * _track.turn_radius
	var outside := _track.track_width * 0.5
	for i in FIRS_OUTSIDE:
		var d := rng.randf() * _track.lap_length()
		var nearest := 19.0
		if d < straight:
			nearest = 44.0  # beyond the car park
		elif d > straight + turn and d < straight * 2.0 + turn:
			nearest = 20.0  # behind the stand
		var size := rng.randf_range(4.0, 9.0)
		_place_fir(rng, _track.point_at(d, outside + nearest + rng.randf_range(0.0, 34.0)) * Vector3(1.0, 0.0, 1.0), size)
	for i in FIRS_INFIELD:
		var along := (float(i) / FIRS_INFIELD - 0.5) * (straight + 8.0) + 3.0
		if absf(along) < 11.0:
			continue
		_place_fir(rng, Vector3(rng.randf_range(-9.0, 9.0), 0.0, along), rng.randf_range(2.2, 4.0))
	var firs := MultiMesh.new()
	firs.transform_format = MultiMesh.TRANSFORM_3D
	firs.mesh = fir_mesh()
	firs.instance_count = fir_places.size()
	for i in fir_places.size():
		firs.set_instance_transform(i, fir_places[i])
	_add_multimesh("Firs", firs, SurfaceMaterials.snow_dusted(0.85, 0.0, 0.76))


func _place_fir(rng: RandomNumberGenerator, at: Vector3, size: float) -> void:
	var wide := size * rng.randf_range(0.9, 1.25)
	fir_places.append(Transform3D(Basis(Vector3.UP, rng.randf() * TAU) * Basis.from_scale(Vector3(wide, size, wide)), at))


func _build_big_tree(rng: RandomNumberGenerator, bulb_material: Material, light_budget: int) -> void:
	var root := Node3D.new()
	root.name = "ChristmasTree"
	add_child(root)
	var tree := MeshInstance3D.new()
	tree.mesh = fir_mesh(14)
	tree.scale = Vector3.ONE * BIG_TREE_HEIGHT
	tree.material_override = SurfaceMaterials.snow_dusted(0.85, 0.0, 0.76)
	root.add_child(tree)
	# Lights wound round it from the bottom up.
	var ball := SphereMesh.new()
	ball.radius = 0.16
	ball.height = 0.32
	ball.radial_segments = 8
	ball.rings = 4
	var lights := MultiMesh.new()
	lights.transform_format = MultiMesh.TRANSFORM_3D
	lights.use_colors = true
	lights.mesh = ball
	lights.instance_count = TREE_LIGHTS + 1
	for i in TREE_LIGHTS:
		var f := pow(float(i) / TREE_LIGHTS, 0.8)
		var turn := f * TAU * 11.0
		var out := lerpf(0.29, 0.03, f) * BIG_TREE_HEIGHT * rng.randf_range(0.95, 1.05)
		lights.set_instance_transform(i, Transform3D(Basis.IDENTITY, Vector3(cos(turn) * out, lerpf(0.12, 0.98, f) * BIG_TREE_HEIGHT, sin(turn) * out)))
		lights.set_instance_color(i, LIGHT_COLORS[i % LIGHT_COLORS.size()])
	lights.set_instance_transform(TREE_LIGHTS, Transform3D(Basis.from_scale(Vector3.ONE * 4.0), Vector3.UP * (BIG_TREE_HEIGHT + 0.3)))
	lights.set_instance_color(TREE_LIGHTS, Color(1.0, 0.8, 0.3))
	_add_multimesh("TreeLights", lights, bulb_material, root)
	var glow := OmniLight3D.new()
	glow.light_color = Color(1.0, 0.75, 0.5)
	glow.light_energy = 3.0
	glow.omni_range = 20.0
	glow.position = Vector3(4.5, 3.0, 0.0)
	glow.visible = light_budget >= 16
	root.add_child(glow)
	# Presents heaped round the foot, each with a ribbon.
	var box := BoxMesh.new()
	box.size = Vector3.ONE
	var presents := MultiMesh.new()
	presents.transform_format = MultiMesh.TRANSFORM_3D
	presents.use_colors = true
	presents.mesh = box
	presents.instance_count = 22 * 3
	for i in 22:
		var size := Vector3(rng.randf_range(0.5, 1.3), rng.randf_range(0.4, 1.0), rng.randf_range(0.5, 1.3))
		var out := rng.randf_range(3.6, 6.0)
		var at := Vector3(cos(i * 2.4) * out, size.y * 0.5, sin(i * 2.4) * out)
		var basis := Basis(Vector3.UP, rng.randf() * TAU)
		var paper: Color = LIGHT_COLORS[i % LIGHT_COLORS.size()] * 0.45
		var ribbon: Color = Color(0.7, 0.55, 0.2) if i % 2 == 0 else Color(0.6, 0.6, 0.62)
		presents.set_instance_transform(i * 3, Transform3D(basis.scaled_local(size), at))
		presents.set_instance_color(i * 3, paper)
		presents.set_instance_transform(i * 3 + 1, Transform3D(basis.scaled_local(size * Vector3(0.16, 1.02, 1.02)), at))
		presents.set_instance_color(i * 3 + 1, ribbon)
		presents.set_instance_transform(i * 3 + 2, Transform3D(basis.scaled_local(size * Vector3(1.02, 1.02, 0.16)), at))
		presents.set_instance_color(i * 3 + 2, ribbon)
	var paper_material := StandardMaterial3D.new()
	paper_material.vertex_color_use_as_albedo = true
	paper_material.roughness = 0.4
	_add_multimesh("Presents", presents, paper_material, root)


# --- Snow -----------------------------------------------------------------------

func _build_snowmen(rng: RandomNumberGenerator) -> void:
	var ball := SphereMesh.new()
	ball.radius = 0.5
	ball.height = 1.0
	ball.radial_segments = 20
	ball.rings = 10
	var parts: Array = []  # [Transform3D, Color]
	for spot: Vector3 in [Vector3(7.5, 0.0, 9.0), Vector3(-7.0, 0.0, -10.0), Vector3(8.0, 0.0, -34.0), Vector3(-8.5, 0.0, 36.0)]:
		var facing := Transform3D(Basis(Vector3.UP, rng.randf_range(-0.5, 0.5) + (PI * 0.5 if spot.x > 0.0 else -PI * 0.5)), spot)
		var white := Color(0.68, 0.72, 0.78)
		var coal := Color(0.01, 0.01, 0.012)
		for part in [[Vector3(0, 0.6, 0), Vector3.ONE * 1.5, white], [Vector3(0, 1.6, 0), Vector3.ONE * 1.1, white], [Vector3(0, 2.35, 0), Vector3.ONE * 0.75, white],
				[Vector3(-0.13, 2.45, 0.33), Vector3.ONE * 0.09, coal], [Vector3(0.13, 2.45, 0.33), Vector3.ONE * 0.09, coal],
				[Vector3(0, 2.35, 0.48), Vector3(0.09, 0.09, 0.45), Color(0.75, 0.2, 0.02)],
				[Vector3(0, 1.75, 0.52), Vector3.ONE * 0.1, coal], [Vector3(0, 1.45, 0.53), Vector3.ONE * 0.1, coal],
				[Vector3(0, 2.02, 0), Vector3(0.78, 0.2, 0.78), Color(0.45, 0.02, 0.02)], [Vector3(0, 2.72, 0), Vector3(0.95, 0.07, 0.95), coal], [Vector3(0, 2.92, 0), Vector3(0.58, 0.5, 0.58), coal]]:
			parts.append([facing * Transform3D(Basis.from_scale(part[1]), part[0]), part[2]])
	var snowmen := MultiMesh.new()
	snowmen.transform_format = MultiMesh.TRANSFORM_3D
	snowmen.use_colors = true
	snowmen.mesh = ball
	snowmen.instance_count = parts.size()
	for i in parts.size():
		snowmen.set_instance_transform(i, parts[i][0])
		snowmen.set_instance_color(i, parts[i][1])
	var material := StandardMaterial3D.new()
	material.vertex_color_use_as_albedo = true
	material.roughness = 0.9
	_add_multimesh("Snowmen", snowmen, material)


func _build_snowfall() -> void:
	_snowfall = GPUParticles3D.new()
	_snowfall.name = "Snowfall"
	_snowfall.amount = maxi(200, int(FLAKES * CarEffects.density))
	_snowfall.lifetime = 7.0
	_snowfall.preprocess = 7.0
	_snowfall.local_coords = false
	_snowfall.visibility_aabb = AABB(-SNOWFALL * 1.5, SNOWFALL * 3.0)
	var process := ParticleProcessMaterial.new()
	process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	process.emission_box_extents = SNOWFALL
	process.direction = Vector3(0.35, -1.0, 0.1)
	process.spread = 12.0
	process.initial_velocity_min = 1.2
	process.initial_velocity_max = 2.2
	process.gravity = Vector3.ZERO
	process.turbulence_enabled = CarEffects.density >= 1.0
	process.turbulence_noise_strength = 0.35
	process.turbulence_influence_min = 0.02
	process.turbulence_influence_max = 0.06
	process.scale_min = 0.5
	process.scale_max = 1.3
	_snowfall.process_material = process
	var flake := QuadMesh.new()
	flake.size = Vector2(0.065, 0.065)
	var material := StandardMaterial3D.new()
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	material.albedo_texture = CarEffects.puff_texture()
	material.albedo_color = Color(0.8, 0.85, 0.95, 0.85)
	material.distance_fade_mode = BaseMaterial3D.DISTANCE_FADE_PIXEL_ALPHA
	material.distance_fade_min_distance = 0.6
	material.distance_fade_max_distance = 2.0
	flake.material = material
	_snowfall.draw_pass_1 = flake
	_snowfall.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(_snowfall)


func _add_multimesh(node_name: String, multimesh: MultiMesh, material: Material, parent: Node = self) -> void:
	var instance := MultiMeshInstance3D.new()
	instance.name = node_name
	instance.multimesh = multimesh
	instance.material_override = material
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(instance)
