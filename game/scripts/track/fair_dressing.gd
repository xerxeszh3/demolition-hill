# SPDX-License-Identifier: GPL-3.0-or-later
# Night at the county fair, built around an OvalTrack: dark sky and moon,
# light towers over the track, a grandstand with a crowd, string lights on
# the wall, tyre stacks, an infield, food booths and a turning Ferris wheel.
# Purely visual: no collision except what the track itself provides.
# Repeated things are MultiMeshes so this stays cheap (120 fps target, and a
# Steam Deck as a client).
class_name FairDressing
extends Node3D

@export var track_path := NodePath("../Track")
@export var environment_path := NodePath("../WorldEnvironment")
@export var moon_path := NodePath("../Sun")
## Light towers around the oval.
@export var tower_count := 8

const BULB_SHADER := """
shader_type spatial;
render_mode unshaded, cull_disabled;
uniform float brightness = 3.0;
void fragment() {
	ALBEDO = COLOR.rgb * brightness;
}
"""

## Night sky: Kloppenheim 02 by Greg Zaal, CC0 (Poly Haven).
const SKY_HDRI := preload("res://assets/sky/kloppenheim_02_4k.hdr")
## Where the moon sits in that panorama (u, v), measured from the image.
const MOON_UV := Vector2(0.599, 0.404)
const SKY_ENERGY := 0.2
## Snow throws back several times the light clay does, so the lamps are turned
## down for it.
const SNOW_LIGHT := 0.45

var _track: OvalTrack
var _wheel: Node3D
var _bulb_material: ShaderMaterial
var _snowy := false


func _ready() -> void:
	_track = get_node_or_null(track_path) as OvalTrack
	if _track == null:
		return
	_snowy = _track.paving == OvalTrack.Paving.SNOW
	_bulb_material = ShaderMaterial.new()
	var shader := Shader.new()
	shader.code = BULB_SHADER
	_bulb_material.shader = shader
	_set_night()
	# Ground for sparks and debris particles to bounce on.
	var floor_collision := GPUParticlesCollisionBox3D.new()
	floor_collision.size = Vector3(800.0, 2.0, 800.0)
	floor_collision.position = Vector3(0.0, -1.0, 0.0)
	add_child(floor_collision)
	_build_infield()
	_build_towers()
	_build_catch_fence()
	_build_string_lights()
	_build_parking()
	_build_tyre_stacks()
	_build_grandstand()
	_build_booths()
	_build_ferris_wheel()
	if _snowy:
		var christmas := Christmas.new()
		christmas.name = "Christmas"
		add_child(christmas)
		christmas.build(_track, _bulb_material, _light_budget())
	_build_reflections()


func _process(delta: float) -> void:
	if _wheel != null:
		_wheel.rotate_object_local(Vector3.FORWARD, delta * 0.08)


# --- Sky and moon ---------------------------------------------------------------

func _set_night() -> void:
	var world := get_node_or_null(environment_path) as WorldEnvironment
	if world != null and world.environment != null:
		var env := world.environment.duplicate() as Environment
		var sky_material := PanoramaSkyMaterial.new()
		sky_material.panorama = SKY_HDRI
		sky_material.energy_multiplier = SKY_ENERGY
		var sky := Sky.new()
		sky.sky_material = sky_material
		sky.radiance_size = Sky.RADIANCE_SIZE_256
		env.sky = sky
		env.background_mode = Environment.BG_SKY
		# Image-based ambient and reflections from the real night sky.
		env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
		env.ambient_light_energy = 1.4
		env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
		env.tonemap_mode = Environment.TONE_MAPPER_AGX
		env.tonemap_exposure = 1.0
		env.fog_enabled = true
		env.fog_mode = Environment.FOG_MODE_EXPONENTIAL
		env.fog_light_color = Color(0.05, 0.062, 0.085) if _snowy else Color(0.035, 0.04, 0.05)
		env.fog_density = 0.0035
		env.fog_sky_affect = 0.15
		env.fog_aerial_perspective = 0.5
		var ground := SurfaceMaterials.snow_ground() if _snowy else SurfaceMaterials.fairground()
		ground.set_shader_parameter("horizon_panorama", SKY_HDRI)
		ground.set_shader_parameter("horizon_energy", SKY_ENERGY)
		ground.set_shader_parameter("fog_color", env.fog_light_color)
		ground.set_shader_parameter("fog_density", env.fog_density)
		ground.set_shader_parameter("fog_sky_affect", env.fog_sky_affect)
		# Haze around the tower lamps (Settings turns it off on lower presets).
		env.volumetric_fog_enabled = true
		env.volumetric_fog_density = 0.0009
		env.volumetric_fog_albedo = Color(0.85, 0.85, 0.85)
		env.volumetric_fog_anisotropy = 0.55
		env.volumetric_fog_length = 160.0
		env.volumetric_fog_ambient_inject = 0.0
		env.volumetric_fog_sky_affect = 0.0
		env.glow_enabled = true
		env.glow_intensity = 0.7
		env.glow_hdr_threshold = 1.0
		env.glow_bloom = 0.02
		env.ssao_enabled = true
		env.ssao_radius = 1.2
		env.ssao_intensity = 1.6
		env.ssr_enabled = true
		env.ssr_max_steps = 48
		env.ssil_enabled = true
		env.adjustment_enabled = true
		env.adjustment_contrast = 1.12
		env.adjustment_saturation = 1.04
		world.environment = env
	var moon := get_node_or_null(moon_path) as DirectionalLight3D
	if moon != null:
		moon.light_color = Color(0.62, 0.7, 0.92)
		moon.light_energy = 0.12
		moon.shadow_enabled = true
		# Only the lamps should light the haze; moonlit fog builds a grey wall.
		moon.light_volumetric_fog_energy = 0.0
		var toward_moon := panorama_direction(MOON_UV)
		moon.global_basis = Basis.looking_at(-toward_moon, Vector3.UP if absf(toward_moon.y) < 0.99 else Vector3.FORWARD)


## World direction of a point (u, v) in an equirectangular sky panorama, as
## Godot maps it (u = atan(x, -z) / TAU wrapped to 0-1, v = acos(y) / PI).
static func panorama_direction(uv: Vector2) -> Vector3:
	var azimuth := uv.x * TAU
	var polar := uv.y * PI
	return Vector3(sin(azimuth) * sin(polar), cos(polar), -cos(azimuth) * sin(polar))


# --- Ground ---------------------------------------------------------------------

func _build_infield() -> void:
	var inner := -_track.track_width * 0.5 - 0.6
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	st.set_normal(Vector3.UP)
	var steps := 96
	var center := Vector3(0.0, 0.02, 0.0)
	# UV.x: 0 in the middle, 1 at the track edge, where the grass wears away.
	for i in steps:
		var a := _track.point_at(_track.lap_length() * i / steps, inner) + Vector3.UP * 0.02
		var b := _track.point_at(_track.lap_length() * (i + 1) / steps, inner) + Vector3.UP * 0.02
		for corner in [[center, 0.0], [b, 1.0], [a, 1.0]]:
			st.set_uv(Vector2(corner[1], 0.0))
			st.add_vertex(corner[0])
	st.generate_tangents()
	var mesh := MeshInstance3D.new()
	mesh.name = "Infield"
	mesh.mesh = st.commit()
	mesh.material_override = SurfaceMaterials.snow_ground() if _snowy else SurfaceMaterials.infield()
	add_child(mesh)
	if _light_budget() >= 16 and not _snowy:  # not on the Low and Deck presets
		var grass := InfieldGrass.new()
		grass.name = "Grass"
		add_child(grass)
		grass.build(_track)


# --- Reflections ----------------------------------------------------------------

## The venue itself in the paint and puddles (lamps, stand, wheel) instead of
## only the sky. Captured once.
func _build_reflections() -> void:
	var half := Vector3(_track.turn_radius + 40.0, 40.0, _track.straight_length * 0.5 + _track.turn_radius + 40.0)
	var probe := ReflectionProbe.new()
	probe.name = "VenueReflections"
	probe.size = half * 2.0
	probe.position = Vector3(0.0, 4.0, 0.0)
	probe.origin_offset = Vector3.ZERO
	probe.max_distance = 400.0
	probe.box_projection = false
	probe.ambient_mode = ReflectionProbe.AMBIENT_DISABLED
	probe.update_mode = ReflectionProbe.UPDATE_ONCE
	add_child(probe)


# --- Light towers ---------------------------------------------------------------

func _build_towers() -> void:
	var outside := _track.track_width * 0.5 + 7.0
	var settings := get_node_or_null("/root/Settings")
	var shadowed: int = settings.shadowed_lights() if settings != null else 0
	for i in tower_count:
		var distance := _track.lap_length() * (i + 0.5) / tower_count
		var base := _track.point_at(distance, outside)
		var toward_track := (_track.point_at(distance, 0.0) - base).normalized()
		var tower := Node3D.new()
		tower.name = "Tower%d" % i
		tower.position = base
		add_child(tower)
		_box(tower, Vector3(0.4, 18.0, 0.4), Vector3(0, 9.0, 0), Color(0.3, 0.3, 0.32))
		var head := Node3D.new()
		head.position = Vector3(0, 18.2, 0)
		tower.add_child(head)
		head.look_at(head.global_position + toward_track, Vector3.UP)
		var panel := _box(head, Vector3(3.2, 1.4, 0.3), Vector3.ZERO, Color(0.2, 0.2, 0.2))
		panel.rotation = Vector3(deg_to_rad(-30.0), 0, 0)
		var lamps := _box(head, Vector3(2.9, 1.1, 0.05), Vector3(0, -0.05, -0.18), Color.WHITE)
		lamps.rotation = panel.rotation
		lamps.material_override = _glow_material(Color(1.0, 0.95, 0.85), 6.0)
		var spot := SpotLight3D.new()
		spot.light_color = Color(1.0, 0.94, 0.82)
		spot.light_energy = 30.0 * (SNOW_LIGHT if _snowy else 1.0)
		spot.light_volumetric_fog_energy = 3.0
		spot.spot_range = 95.0
		spot.spot_angle = 58.0
		spot.spot_attenuation = 0.8
		# Spread round the lap when only some of them cast shadows.
		spot.shadow_enabled = (i % maxi(tower_count / maxi(shadowed, 1), 1) == 0) and shadowed > 0
		spot.shadow_bias = 0.04
		spot.shadow_normal_bias = 1.2
		spot.shadow_blur = 1.3
		# Low and Deck presets light every other tower (the lamps still glow).
		spot.visible = tower_count <= _light_budget() or i % 2 == 0
		tower.add_child(spot)
		spot.position = Vector3(0, 17.5, 0)
		spot.look_at(_track.point_at(distance, -2.0) + Vector3.UP * 0.0, Vector3.UP)


# --- String lights along the outer wall -----------------------------------------

func _build_string_lights() -> void:
	# Festoon bulbs on a wire along the top rail of the catch fence, sagging
	# between the posts.
	var lateral := _fence_lateral()
	var top := _track.wall_height + FENCE_HEIGHT - 0.05
	var spacing := 1.0
	var count := int(_track.lap_length() / spacing)
	var colors: Array = Christmas.LIGHT_COLORS if _snowy \
		else [Color(1, 0.3, 0.2), Color(1, 0.78, 0.35), Color(0.35, 0.9, 0.4), Color(0.35, 0.55, 1.0), Color(1, 0.5, 0.85)]
	var sphere := SphereMesh.new()
	sphere.radius = 0.045
	sphere.height = 0.1
	sphere.radial_segments = 8
	sphere.rings = 4
	var bulbs := _multimesh(sphere, count, true)
	var wire_mesh := BoxMesh.new()
	wire_mesh.size = Vector3(0.012, 0.012, 1.0)
	var wires := _multimesh(wire_mesh, count, false)
	var points: Array[Vector3] = []
	for i in count:
		var d := _track.lap_length() * i / count
		var sag := 0.32 * sin(PI * fmod(d, FENCE_POST_SPACING) / FENCE_POST_SPACING)
		points.append(_track.raised(d, lateral, top - sag))
	for i in count:
		var p := points[i]
		var q := points[(i + 1) % count]
		bulbs.set_instance_transform(i, Transform3D(Basis.IDENTITY, p + Vector3.DOWN * 0.07))
		bulbs.set_instance_color(i, colors[i % colors.size()])
		var xform := Transform3D.IDENTITY.looking_at(q - p, Vector3.UP)
		xform.origin = (p + q) * 0.5
		wires.set_instance_transform(i, xform.scaled_local(Vector3(1.0, 1.0, p.distance_to(q))))
	# Dimmer among the snow: brighter bulbs burn out to white, colour and all.
	_bulb_material.set_shader_parameter("brightness", 2.2 if _snowy else 6.0)
	_add_multimesh("StringLights", bulbs, _bulb_material)
	_add_multimesh("StringWire", wires, _material(Color(0.02, 0.02, 0.02), 0.6))


# --- Catch fence on the outer wall ----------------------------------------------

const FENCE_HEIGHT := 2.8
const FENCE_POST_SPACING := 3.0


func _fence_lateral() -> float:
	return _track.track_width * 0.5 + _track.wall_thickness * 0.5


## Chain-link: an alpha-tested diamond weave on a ribbon over the wall, with
## galvanised posts and a top rail.
func _build_catch_fence() -> void:
	var lateral := _fence_lateral()
	var bottom := _track.wall_height
	var steps := int(_track.lap_length() / 2.0)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for i in steps:
		var d0 := _track.lap_length() * i / steps
		var d1 := _track.lap_length() * (i + 1) / steps
		var a := _track.transform_at(d0, lateral)
		var b := _track.transform_at(d1, lateral)
		var corners := [[a, Vector2(d0, 0)], [b, Vector2(d1, 0)], [a, Vector2(d0, FENCE_HEIGHT)],
			[b, Vector2(d1, 0)], [b, Vector2(d1, FENCE_HEIGHT)], [a, Vector2(d0, FENCE_HEIGHT)]]
		for c in corners:
			var uv: Vector2 = c[1]
			st.set_normal(a.basis.x)
			st.set_uv(uv / 0.32)  # one texture tile = 4 diamonds = 32 cm
			st.add_vertex(c[0].origin + c[0].basis.y * (bottom + uv.y))
	var fence := MeshInstance3D.new()
	fence.name = "CatchFence"
	fence.mesh = st.commit()
	var material := StandardMaterial3D.new()
	material.albedo_texture = _chain_link_texture()
	material.albedo_color = Color(0.62, 0.63, 0.64)
	material.metallic = 0.7
	material.roughness = 0.45
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	material.alpha_scissor_threshold = 0.4
	material.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC
	fence.material_override = material
	fence.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(fence)
	# Posts and top rail.
	var posts := int(_track.lap_length() / FENCE_POST_SPACING)
	var post_mesh := CylinderMesh.new()
	post_mesh.top_radius = 0.035
	post_mesh.bottom_radius = 0.035
	post_mesh.height = FENCE_HEIGHT + 0.1
	post_mesh.radial_segments = 8
	var post_mm := _multimesh(post_mesh, posts, false)
	var rail_mesh := CylinderMesh.new()
	rail_mesh.top_radius = 0.025
	rail_mesh.bottom_radius = 0.025
	rail_mesh.height = 1.0
	rail_mesh.radial_segments = 6
	var rail_mm := _multimesh(rail_mesh, posts, false)
	for i in posts:
		var d := _track.lap_length() * i / posts
		var p := _track.raised(d, lateral, bottom + FENCE_HEIGHT)
		var q := _track.raised(_track.lap_length() * (i + 1) / posts, lateral, bottom + FENCE_HEIGHT)
		post_mm.set_instance_transform(i, Transform3D(_track.transform_at(d, lateral).basis, _track.raised(d, lateral, bottom + FENCE_HEIGHT * 0.5)))
		var along := (q - p)
		var basis := Basis(Quaternion(Vector3.UP, along.normalized())) * Basis.from_scale(Vector3(1.0, along.length(), 1.0))
		rail_mm.set_instance_transform(i, Transform3D(basis, (p + q) * 0.5))
	var steel := _material(Color(0.55, 0.56, 0.57), 0.4)
	steel.metallic = 0.8
	_add_multimesh("FencePosts", post_mm, steel)
	_add_multimesh("FenceRail", rail_mm, steel)


## Diamond chain-link weave, generated: 2x2 diamonds per tile.
static func _chain_link_texture() -> ImageTexture:
	var size := 128
	var image := Image.create(size, size, false, Image.FORMAT_RGBA8)
	var cell := size / 2.0
	for y in size:
		for x in size:
			# Distance to the nearest diagonal wire in both directions.
			var u := fposmod(x + y, cell) - cell * 0.5
			var v := fposmod(x - y, cell) - cell * 0.5
			var wire := minf(absf(absf(u) - cell * 0.5), absf(absf(v) - cell * 0.5))
			var a := clampf(1.0 - (wire - 1.2) / 1.0, 0.0, 1.0)
			var shade := 0.75 + 0.25 * clampf(1.0 - wire / 2.2, 0.0, 1.0)
			image.set_pixel(x, y, Color(shade, shade, shade, a))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


# --- Tyre stacks on the infield side --------------------------------------------

func _build_tyre_stacks() -> void:
	var lateral := -_track.track_width * 0.5 - _track.wall_thickness - 0.6
	var spacing := 5.0
	var stacks := int(_track.lap_length() / spacing)
	var torus := TorusMesh.new()
	torus.inner_radius = 0.22
	torus.outer_radius = 0.42
	torus.rings = 20
	torus.ring_segments = 10
	var multimesh := _multimesh(torus, stacks * 3, true)
	var rng := RandomNumberGenerator.new()
	rng.seed = 77
	for i in stacks:
		var p := _track.point_at(_track.lap_length() * i / stacks, lateral)
		for level in 3:
			var index := i * 3 + level
			# Stacked by hand: a little off-centre and tilted.
			var basis := Basis(Vector3.UP, rng.randf() * TAU) * Basis(Vector3.RIGHT, rng.randf_range(-0.05, 0.05))
			var offset := Vector3(rng.randf_range(-0.06, 0.06), 0.1 + level * 0.2, rng.randf_range(-0.06, 0.06))
			multimesh.set_instance_transform(index, Transform3D(basis, p + offset))
			# Painted tyres go grubby; bare rubber varies a little.
			var white := (i + level) % 4 == 0
			var shade := rng.randf_range(0.025, 0.05)
			multimesh.set_instance_color(index, Color(0.5, 0.48, 0.44) if white else Color(shade, shade, shade))
	var material := _material(Color.WHITE, 0.82)
	material.vertex_color_use_as_albedo = true
	_add_multimesh("TyreStacks", multimesh, SurfaceMaterials.snow_dusted(0.82) if _snowy else material)


# --- Grandstand and crowd -------------------------------------------------------

## Fills most of the seats, with a few people on their feet.
func _seat_crowd(root: Node3D, mid: Vector3, out: Vector3, along: Vector3, first: float, stand_length: float, tiers: int) -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 99
	# Night-out clothes: denim, black, greys, whites, reds, olive, tan.
	var clothes := [Color(0.05, 0.09, 0.2), Color(0.02, 0.02, 0.025), Color(0.12, 0.12, 0.13), Color(0.5, 0.49, 0.45),
		Color(0.3, 0.03, 0.025), Color(0.08, 0.1, 0.04), Color(0.25, 0.18, 0.1), Color(0.06, 0.14, 0.25), Color(0.35, 0.28, 0.05)]
	var per_row := int(stand_length / 0.62)
	var places := {Spectators.Pose.SITTING: [], Spectators.Pose.SITTING_CAP: [], Spectators.Pose.STANDING: []}
	for tier in tiers:
		for s in per_row:
			if rng.randf() > 0.82:
				continue
			var roll := rng.randf()
			var pose := Spectators.Pose.STANDING if roll < 0.1 else (Spectators.Pose.SITTING_CAP if roll < 0.4 else Spectators.Pose.SITTING)
			var offset := -stand_length * 0.5 + (s + rng.randf_range(0.35, 0.65)) * stand_length / per_row
			var hips := _seat_height(tier) + (0.88 if pose == Spectators.Pose.STANDING else 0.46)
			var at := mid + out * (first + tier * 1.2 + rng.randf_range(0.2, 0.3)) + along * offset + Vector3.UP * hips
			# Facing the track, heads turned up or down it.
			var turned := Basis.looking_at(-out, Vector3.UP) * Basis(Vector3.UP, rng.randf_range(-0.45, 0.45))
			var size := rng.randf_range(0.9, 1.08)
			var top: Color = clothes[rng.randi_range(0, clothes.size() - 1)] * rng.randf_range(0.8, 1.2)
			places[pose].append([Transform3D(turned.scaled(Vector3.ONE * size), at), Color(top, rng.randf())])
	for pose in places:
		var people := MultiMesh.new()
		people.transform_format = MultiMesh.TRANSFORM_3D
		people.use_custom_data = true
		people.mesh = Spectators.figure(pose)
		people.instance_count = places[pose].size()
		for i in places[pose].size():
			people.set_instance_transform(i, places[pose][i][0])
			people.set_instance_custom_data(i, places[pose][i][1])
		_add_multimesh("Crowd%d" % pose, people, Spectators.material(), root)


const STAND_LIGHTS := 5


## Points along the stand (one per third) for the crowd to be heard from.
static func grandstand_seats(track: OvalTrack) -> Array[Vector3]:
	var middle := track.straight_length * 1.5 + PI * track.turn_radius
	var seats: Array[Vector3] = []
	for i in 3:
		seats.append(track.point_at(middle + (i - 1) * track.straight_length * 0.25, track.track_width * 0.5 + 7.0) + Vector3.UP * 3.0)
	return seats


func _build_grandstand() -> void:
	# Along the back straight (segment 3), outside the wall.
	var straight_start := _track.straight_length + PI * _track.turn_radius
	var stand_length := _track.straight_length * 0.7
	var start := straight_start + (_track.straight_length - stand_length) * 0.5
	var tiers := 6
	var first := _track.track_width * 0.5 + 3.0
	var root := Node3D.new()
	root.name = "Grandstand"
	add_child(root)
	var mid := _track.point_at(start + stand_length * 0.5, 0.0)
	var along := (_track.point_at(start + stand_length, 0.0) - _track.point_at(start, 0.0)).normalized()
	var out := _track.transform_at(start + stand_length * 0.5).basis.x
	if (_track.point_at(start + stand_length * 0.5, 1.0) - mid).dot(out) < 0.0:
		out = -out
	var facing := Basis.looking_at(along, Vector3.UP)
	var concrete := SurfaceMaterials.pbr("concrete034", 0.0, 0.5, Color(0.7, 0.69, 0.66))
	var aluminium := _material(Color(0.66, 0.67, 0.68), 0.35)
	aluminium.metallic = 0.85
	for tier in tiers:
		# Concrete tier from the ground to the seat, an aluminium bench on top.
		var seat := _seat_height(tier)
		var step := _box(root, Vector3(1.2, seat, stand_length), Vector3.ZERO, Color.WHITE)
		step.material_override = concrete
		step.global_position = mid + out * (first + tier * 1.2) + Vector3.UP * seat * 0.5
		step.global_basis = facing
		var bench := _box(root, Vector3(0.35, 0.05, stand_length), Vector3.ZERO, Color.WHITE)
		bench.material_override = aluminium
		bench.global_position = mid + out * (first + tier * 1.2 + 0.3) + Vector3.UP * (seat + 0.42)
		bench.global_basis = facing
	# Roof on columns along the back.
	var roof_height := _seat_height(tiers) + 3.5
	var roof := _box(root, Vector3(tiers * 1.2 + 2.0, 0.12, stand_length + 2.0), Vector3.ZERO, Color(0.5, 0.13, 0.1))
	(roof.material_override as StandardMaterial3D).metallic = 0.5
	(roof.material_override as StandardMaterial3D).roughness = 0.55
	roof.global_position = mid + out * (first + tiers * 0.6) + Vector3.UP * roof_height
	roof.global_basis = facing
	if _snowy:
		_snow_on(roof)
	var columns := int(stand_length / 8.0) + 1
	for c in columns:
		var at := -stand_length * 0.5 + c * stand_length / (columns - 1)
		var column := _box(root, Vector3(0.18, roof_height, 0.18), Vector3.ZERO, Color(0.3, 0.3, 0.32))
		column.global_position = mid + out * (first + tiers * 1.2 + 0.3) + along * at + Vector3.UP * roof_height * 0.5
	# Work lights under the roof's front edge, turned on the seats.
	var lights := STAND_LIGHTS if _light_budget() >= 16 else 2
	for i in lights:
		var spot := along * ((i + 0.5) / lights - 0.5) * stand_length
		var tube := _box(root, Vector3(0.14, 0.08, 2.4), Vector3.ZERO, Color.WHITE)
		tube.material_override = _bulb_material
		tube.global_position = mid + out * (first - 0.4) + spot + Vector3.UP * (roof_height - 0.12)
		tube.global_basis = facing
		var light := SpotLight3D.new()
		light.light_color = Color(1.0, 0.86, 0.68)
		light.light_energy = 5.0
		light.spot_range = 16.0
		light.spot_angle = 68.0
		light.spot_attenuation = 0.8
		light.light_specular = 0.3
		root.add_child(light)
		light.look_at_from_position(tube.global_position, mid + out * (first + 4.5) + spot + Vector3.UP * 1.2)
	_seat_crowd(root, mid, out, along, first, stand_length, tiers)


func _seat_height(tier: int) -> float:
	return 0.8 + tier * 0.6


# --- Food booths ----------------------------------------------------------------

const AWNING_STRIPES := 9


func _build_booths() -> void:
	# Around the outside of the near turn (segment 4).
	var turn_start := 2.0 * _track.straight_length + PI * _track.turn_radius
	var signs := [Color(1.0, 0.3, 0.2), Color(1.0, 0.85, 0.2), Color(0.3, 0.8, 1.0), Color(0.9, 0.35, 1.0), Color(0.4, 1.0, 0.4)]
	var count := 5
	for i in count:
		var d := turn_start + PI * _track.turn_radius * (i + 0.5) / count
		var xform := _track.transform_at(d, _track.track_width * 0.5 + 9.0)
		var booth := Node3D.new()
		booth.name = "Booth%d" % i
		booth.transform = xform
		add_child(booth)
		booth.rotate_object_local(Vector3.UP, -PI * 0.5)
		var walls := _box(booth, Vector3(4.0, 2.6, 3.0), Vector3(0, 1.3, 0), Color.WHITE)
		walls.material_override = SurfaceMaterials.pbr("planks023a", 0.0, 0.5, Color(0.8, 0.76, 0.7))
		# Lit serving hatch over a counter, under a striped awning.
		var hatch := _box(booth, Vector3(3.2, 1.0, 0.04), Vector3(0, 1.65, -1.5), Color.WHITE)
		hatch.material_override = _glow_material(Color(1.0, 0.72, 0.4), 0.9)
		_box(booth, Vector3(3.5, 0.07, 0.5), Vector3(0, 1.1, -1.7), Color(0.4, 0.3, 0.2))
		for stripe in AWNING_STRIPES:
			var width := 4.4 / AWNING_STRIPES
			var cloth := _box(booth, Vector3(width, 0.06, 1.6), Vector3((stripe + 0.5) * width - 2.2, 2.5, -2.0),
				signs[i].darkened(0.25) if stripe % 2 == 0 else Color(0.8, 0.78, 0.72))
			cloth.rotation = Vector3(deg_to_rad(15.0), 0, 0)
		if _snowy:
			_snow_on(walls)
		var sign := _box(booth, Vector3(3.0, 0.6, 0.1), Vector3(0, 3.2, -1.4), Color.WHITE)
		sign.material_override = _glow_material(signs[i], 3.0)
		if _light_budget() < 16:
			continue  # booth lights are the first to go on lower presets
		var light := OmniLight3D.new()
		light.light_color = signs[i].lerp(Color.WHITE, 0.5)
		light.light_energy = 1.5
		light.omni_range = 8.0
		light.position = Vector3(0, 2.2, -2.5)
		booth.add_child(light)


# --- Ferris wheel ---------------------------------------------------------------

func _build_ferris_wheel() -> void:
	var radius := 16.0
	var far_end := Vector3(0.0, 0.0, -_track.straight_length * 0.5 - _track.turn_radius - 45.0)
	var stand := Node3D.new()
	stand.name = "FerrisWheel"
	stand.position = far_end
	add_child(stand)
	for side in [-1.0, 1.0]:
		for lean in [-1.0, 1.0]:
			var leg := _box(stand, Vector3(0.5, radius + 4.0, 0.5), Vector3.ZERO, Color(0.4, 0.4, 0.45))
			leg.position = Vector3(lean * 4.0, (radius + 2.0) * 0.5, side * 1.5)
			leg.rotation = Vector3(0, 0, lean * 0.22)
	_wheel = Node3D.new()
	_wheel.position = Vector3(0, radius + 2.0, 0)
	stand.add_child(_wheel)
	var spokes := 16
	for i in spokes:
		var spoke := _box(_wheel, Vector3(0.18, radius * 2.0, 0.18), Vector3.ZERO, Color(0.5, 0.5, 0.55))
		spoke.rotation = Vector3(0, 0, PI * i / spokes)
	var rim_bulbs := 96
	var sphere := SphereMesh.new()
	sphere.radius = 0.22
	sphere.height = 0.44
	sphere.radial_segments = 8
	sphere.rings = 4
	var multimesh := _multimesh(sphere, rim_bulbs + spokes * 2, true)
	for i in rim_bulbs:
		var a := TAU * i / rim_bulbs
		multimesh.set_instance_transform(i, Transform3D(Basis.IDENTITY, Vector3(cos(a), sin(a), 0) * radius))
		multimesh.set_instance_color(i, Color.from_hsv(float(i) / rim_bulbs, 0.8, 1.0))
	for i in spokes * 2:
		# Gondolas: bigger warm lights at the end of each spoke.
		var a := TAU * i / (spokes * 2)
		var t := Transform3D(Basis.IDENTITY.scaled(Vector3.ONE * 2.2), Vector3(cos(a), sin(a), 0) * (radius + 0.8))
		multimesh.set_instance_transform(rim_bulbs + i, t)
		multimesh.set_instance_color(rim_bulbs + i, Color(1.0, 0.75, 0.35))
	_add_multimesh("Bulbs", multimesh, _bulb_material, _wheel)
	var glow := OmniLight3D.new()
	glow.light_color = Color(1.0, 0.7, 0.5)
	glow.light_energy = 3.0
	glow.omni_range = 40.0
	glow.position = Vector3(0, radius + 2.0, 6.0)
	stand.add_child(glow)


# --- Parked cars ----------------------------------------------------------------

## Spectators' cars in rows on the grass beyond the far turn and the front
## straight: one merged low-detail car mesh, instanced with paint colours.
func _build_parking() -> void:
	var styles := [CarBodyBuilder.Style.SEDAN, CarBodyBuilder.Style.WAGON, CarBodyBuilder.Style.HATCH]
	var rng := RandomNumberGenerator.new()
	rng.seed = 2024
	var spots: Array = [[], [], []]
	var half := _track.straight_length * 0.5
	var out := _track.turn_radius + _track.track_width * 0.5 + 14.0
	for row in 4:
		for i in 22:
			if rng.randf() < 0.25:
				continue
			# Rows along the front straight, outside the fence, nose to tail
			# alternating per row.
			var x := out + row * 7.0
			var z := -half + 6.0 + i * 3.2 + rng.randf_range(-0.3, 0.3)
			var yaw := (PI * 0.5 if row % 2 == 0 else -PI * 0.5) + rng.randf_range(-0.08, 0.08)
			spots[rng.randi_range(0, styles.size() - 1)].append(Transform3D(Basis(Vector3.UP, yaw), Vector3(x, 0.0, z)))
	# Everyday colours: silvers, black, white, dark reds and blues, beige.
	var paints := [Color(0.5, 0.5, 0.51), Color(0.03, 0.03, 0.035), Color(0.75, 0.75, 0.73), Color(0.3, 0.05, 0.04),
		Color(0.06, 0.1, 0.24), Color(0.25, 0.27, 0.2), Color(0.55, 0.47, 0.34), Color(0.14, 0.15, 0.16)]
	var material := _material(Color.WHITE, 0.35)
	material.vertex_color_use_as_albedo = true
	material.metallic = 0.4
	material.clearcoat_enabled = true
	material.clearcoat = 0.7
	for k in styles.size():
		var list: Array = spots[k]
		var multimesh := _multimesh(_parked_car_mesh(styles[k]), list.size(), true)
		for i in list.size():
			multimesh.set_instance_transform(i, list[i])
			multimesh.set_instance_color(i, paints[rng.randi_range(0, paints.size() - 1)])
		_add_multimesh("ParkedCars%d" % k, multimesh, SurfaceMaterials.snow_dusted(0.35, 0.4, 0.75) if _snowy else material)


## One merged mesh per body style from the derby cars' own generator, kept
## clean: white (takes the instance colour) on paint, near-black openings
## and tyres.
static func _parked_car_mesh(style: int) -> ArrayMesh:
	var p := CarBodyBuilder.profile(style)
	# Seen from across the track: a coarser loft of the same shape.
	p.ring = 24
	p.spacing = 0.3
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var ride := 0.7
	var body := CarBodyBuilder.body_mesh(p)
	_append_mesh(st, body, Transform3D(Basis.IDENTITY, Vector3(0.0, ride, 0.0)), false)
	var cabin := CarShape.cabin(p.cabin)
	_append_mesh(st, cabin, Transform3D(Basis.IDENTITY, CarBodyBuilder.cabin_position(p) + Vector3(0.0, ride, 0.0)), false)
	var tyre := CylinderMesh.new()
	tyre.top_radius = 0.33
	tyre.bottom_radius = 0.33
	tyre.height = 0.24
	tyre.radial_segments = 12
	tyre.rings = 1
	for z in [-1.5, 1.5]:
		for x in [-0.84, 0.84]:
			_append_mesh(st, tyre, Transform3D(Basis(Vector3.BACK, PI * 0.5), Vector3(x, 0.33, z)), true)
	return st.commit()


## Appends a mesh's first surface: vertex colours become white on paint and
## near-black on openings (alpha 0) or everywhere when dark is set.
static func _append_mesh(st: SurfaceTool, mesh: Mesh, xform: Transform3D, dark: bool) -> void:
	var arrays := mesh.surface_get_arrays(0)
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
	var colors = arrays[Mesh.ARRAY_COLOR]
	var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
	for idx in indices:
		var opening: bool = colors != null and (colors as PackedColorArray)[idx].a < 0.1
		st.set_color(Color(0.025, 0.025, 0.03) if dark or opening else Color.WHITE)
		st.set_normal(xform.basis * normals[idx])
		st.add_vertex(xform * vertices[idx])


# --- Helpers --------------------------------------------------------------------

func _light_budget() -> int:
	var settings := get_node_or_null("/root/Settings")
	return settings.light_budget() if settings != null else 64


func _multimesh(mesh: Mesh, count: int, colors: bool) -> MultiMesh:
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.use_colors = colors
	multimesh.mesh = mesh
	multimesh.instance_count = count
	return multimesh


func _add_multimesh(node_name: String, multimesh: MultiMesh, material: Material, parent: Node = self) -> void:
	var instance := MultiMeshInstance3D.new()
	instance.name = node_name
	instance.multimesh = multimesh
	instance.material_override = material
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(instance)


func _box(parent: Node3D, size: Vector3, position: Vector3, color: Color) -> MeshInstance3D:
	var mesh := BoxMesh.new()
	mesh.size = size
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.material_override = _material(color, 0.85)
	instance.position = position
	parent.add_child(instance)
	return instance


## A blanket of snow on top of a box.
func _snow_on(box: MeshInstance3D) -> void:
	var size := (box.mesh as BoxMesh).size
	var snow := _box(box, Vector3(size.x, 0.22, size.z), Vector3(0.0, size.y * 0.5 + 0.1, 0.0), Color.WHITE)
	snow.material_override = SurfaceMaterials.snow_ground()


func _material(color: Color, roughness: float) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.roughness = roughness
	return material


func _glow_material(color: Color, energy: float) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.emission_enabled = true
	material.emission = color
	material.emission_energy_multiplier = energy
	return material
