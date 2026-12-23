# SPDX-License-Identifier: GPL-3.0-or-later
# Builds a junk car's visual body: one of several body styles lofted from
# profile curves by CarShape (dense, so DamageVisuals can still crush it),
# mismatched panels in primer and rust, wrap-around bumpers, grille, lamps,
# mirrors and handles merged by CarParts, and a painted number. A hand-made
# model in res://assets/cars or user://cars replaces a style's generated
# body (see CarModels and docs/CAR_MODELS.md).
#
# Every style keeps the same colliders and wheel positions; what it weighs
# and how it goes is in CarSpecs.
class_name CarBodyBuilder
extends RefCounted

enum Style { SEDAN, COUPE, WAGON, HATCH, VAN, MUSCLE }

const STYLE_NAMES := ["Sedan", "Coupe", "Wagon", "Hatch", "Van", "Muscle"]

## The sedan's lower collider; the generated bodies are built around it.
const BODY_SIZE := Vector3(2.0, 0.7, 5.4)
const BOTTOM := [[-2.72, -0.3], [-2.45, -0.45], [-1.9, -0.54], [1.9, -0.54], [2.45, -0.45], [2.72, -0.32]]

## Per style: centreline `top` curve of hood, deck and trunk ([z, y], front
## is -Z), the cabin, door seams as fractions of the cabin's base length
## [front door front, B seam (<0 none), last door rear], whether it has a
## trunk lid, lamp and grille types. Shared shape values are in COMMON.
const COMMON := {
	"length": 5.44, "half_width": 0.99, "bottom": BOTTOM, "plan_radius": 0.18,
	"shoulder": 0.07, "crown": 0.03, "tumble": 0.045, "tuck": 0.07, "flare": 0.022,
}
const STYLES := {
	Style.SEDAN: {
		"top": [[-2.72, 0.2], [-2.55, 0.24], [-1.9, 0.27], [-1.05, 0.31], [-0.95, 0.35], [1.55, 0.35], [1.65, 0.33], [2.5, 0.31], [2.72, 0.26]],
		"cabin": {"length": 2.5, "z": 0.3, "height": 0.62, "front_rake": 0.55, "rear_rake": 0.45, "roof_inset": 0.16},
		"doors": [0.02, 0.5, 0.93], "trunk": true, "lights": "round2", "grille": "bars",
	},
	Style.COUPE: {
		"top": [[-2.72, 0.19], [-2.5, 0.23], [-1.5, 0.27], [-0.75, 0.31], [-0.65, 0.35], [1.65, 0.35], [1.75, 0.32], [2.55, 0.3], [2.72, 0.25]],
		"cabin": {"length": 2.3, "z": 0.5, "height": 0.56, "front_rake": 0.7, "rear_rake": 0.75, "roof_inset": 0.2},
		"doors": [0.02, -1.0, 0.72], "trunk": true, "lights": "round1", "grille": "mesh",
	},
	Style.WAGON: {
		"top": [[-2.72, 0.2], [-2.55, 0.24], [-1.9, 0.27], [-1.1, 0.31], [-1.0, 0.35], [2.55, 0.35], [2.72, 0.32]],
		"cabin": {"length": 3.5, "z": 0.75, "height": 0.64, "front_rake": 0.55, "rear_rake": 0.08, "roof_inset": 0.14},
		"doors": [0.02, 0.36, 0.66], "trunk": false, "lights": "rect", "grille": "bars",
	},
	Style.HATCH: {
		"top": [[-2.72, 0.2], [-2.5, 0.24], [-1.4, 0.28], [-0.7, 0.31], [-0.6, 0.35], [2.4, 0.35], [2.72, 0.31]],
		"cabin": {"length": 3.0, "z": 0.9, "height": 0.66, "front_rake": 0.6, "rear_rake": 0.55, "roof_inset": 0.16},
		"doors": [0.02, -1.0, 0.55], "trunk": false, "lights": "rect", "grille": "slots",
	},
	Style.VAN: {
		"top": [[-2.72, 0.22], [-2.5, 0.27], [-1.75, 0.32], [-1.65, 0.35], [2.72, 0.35]],
		"cabin": {"length": 4.2, "z": 0.45, "height": 0.95, "front_rake": 0.9, "rear_rake": 0.05, "roof_inset": 0.1},
		"doors": [0.02, -1.0, 0.28], "trunk": false, "lights": "round1", "grille": "bars", "fender": 0.015, "bulge": 0.0, "tail_taper": 0.02,
	},
	Style.MUSCLE: {
		"top": [[-2.72, 0.18], [-2.5, 0.23], [-1.3, 0.28], [-0.6, 0.31], [-0.5, 0.35], [1.7, 0.35], [1.8, 0.33], [2.6, 0.33], [2.72, 0.3]],
		"cabin": {"length": 2.2, "z": 0.6, "height": 0.5, "front_rake": 0.7, "rear_rake": 0.6, "roof_inset": 0.2},
		"doors": [0.02, -1.0, 0.75], "trunk": true, "lights": "round1", "grille": "mesh", "flare": 0.04, "scoop": true, "bulge": 0.04, "fender": 0.045,
	},
}
## The tow truck: tall flat hood, cab, and a long flat deck under the bed.
const PICKUP := {
	"length": 5.9, "half_width": 1.02, "plan_radius": 0.16, "shoulder": 0.06, "crown": 0.02,
	"tumble": 0.03, "tuck": 0.06, "flare": 0.03,
	"top": [[-2.95, 0.28], [-2.8, 0.33], [-1.7, 0.38], [-1.55, 0.4], [2.95, 0.4]],
	"bottom": [[-2.95, -0.33], [-2.6, -0.5], [-2.1, -0.6], [2.1, -0.6], [2.6, -0.5], [2.95, -0.35]],
	"cabin": {"length": 1.86, "z": -0.6, "height": 0.83, "front_rake": 0.38, "rear_rake": 0.03, "roof_inset": 0.1, "half_width": 0.95},
	"doors": [0.03, -1.0, 0.92], "trunk": false, "lights": "rect", "grille": "bars",
}

## Vertex colours read by car_paint.gdshader: rgb tints the paint, alpha
## says what the surface is (1 paint, 0.66 primer, 0.33 rust, 0 opening).
const WINDOW_TINT := Color(0.06, 0.06, 0.07, 0.0)
## Panels: clean paint, primer, rusted through, sun-faded paint.
const PANEL_TINTS := [Color(1, 1, 1, 1), Color(0.55, 0.56, 0.58, 0.66), Color(1, 1, 1, 0.33), Color(1.2, 1.17, 1.1, 1)]
## Gap between the tyre and its arch, metres.
const ARCH_CLEARANCE := 0.09
const PAINT_SHADER := preload("res://shaders/car_paint.gdshader")
const PAINT_SHADER_LITE := preload("res://shaders/car_paint_lite.gdshader")
const PANEL_SHADER := preload("res://shaders/car_panel.gdshader")
const PANEL_SHADER_LITE := preload("res://shaders/car_panel_lite.gdshader")
const TIRE_SHADER := preload("res://shaders/car_tire.gdshader")
const WHEEL_NAMES := ["FL", "FR", "RL", "RR"]
const CHROME := Color(0.78, 0.78, 0.8)

static var _paint_material: ShaderMaterial
static var _panel_material: ShaderMaterial
static var _tire_material: ShaderMaterial
static var _tire_meshes := {}


## A style's full profile: COMMON overlaid with the style's own values.
static func profile(style: int) -> Dictionary:
	var p := COMMON.duplicate()
	p.merge(STYLES.get(style, STYLES[Style.SEDAN]), true)
	# The greenhouse starts just inside the body's shoulders.
	var cabin: Dictionary = p.cabin.duplicate()
	cabin.half_width = cabin.get("half_width", p.half_width - 0.07)
	p.cabin = cabin
	return p


## What each panel is made of (index into PANEL_TINTS): nose, front wing,
## front door, rear door, hood, rear quarter. Most keep the car's own paint.
static func pick_panels(rng: RandomNumberGenerator) -> Array[int]:
	var kinds: Array[int] = []
	for i in 6:
		kinds.append(0 if rng.randf() < 0.62 else rng.randi_range(1, PANEL_TINTS.size() - 1))
	return kinds


## Generated body mesh for a style.
static func body_mesh(p: Dictionary, arch := Vector4.ZERO, bed_from := INF) -> ArrayMesh:
	return CarShape.body(p, arch, [PANEL_TINTS[0]], bed_from)


## Where the cabin sits on a body of this profile (car local).
static func cabin_position(p: Dictionary) -> Vector3:
	var c: Dictionary = p.cabin
	var deck := CarShape._curve(p.top, c.z)
	return Vector3(0.0, deck + c.height * 0.5 - 0.02, c.z)


## Replaces the car's Body and Cabin meshes and adds details. Call before
## DamageVisuals is created so it picks up the dense meshes.
static func build(car: Node3D, style: int, number: int, seed_value: int) -> void:
	var p := profile(style)
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	var body := car.get_node_or_null("Body") as MeshInstance3D
	var cabin := car.get_node_or_null("Cabin") as MeshInstance3D
	var old := car.get_node_or_null("Details")
	if old != null:
		old.free()
	var details := Node3D.new()
	details.name = "Details"
	car.add_child(details)
	var arch := arch_for(car)
	var model := CarModels.find(STYLE_NAMES[clampi(style, 0, STYLE_NAMES.size() - 1)].to_lower())
	if not model.is_empty():
		_apply_model(model, body, cabin, details)
	else:
		if body != null:
			p.panels = pick_panels(rng)
			p.cuts = wing_cuts(p, arch)
			body.mesh = body_mesh(p, arch)
			var k: Array[int] = p.panels
			body.set_instance_shader_parameter("side_panels", Vector4(k[0], k[1], k[2], k[3]))
			body.set_instance_shader_parameter("arches", arch)
			_set_seams(body, p)
		if cabin != null:
			_shape_cabin(cabin, p)
		var parts := CarParts.new()
		var pieces := _add_parts(parts, p, rng, arch)
		parts.commit(details)
		_commit_pieces(details, pieces)
		CabInterior.install(details, body, p, arch, false, rng)
		if body != null:
			_split_lids(body, details, p, arch)
		if arch.w > 0.0:
			RunningGear.install(details, p, arch, absf((car as DHVehicle).get_wheel_transform(0).origin.x), rng)
		_paint_number(body, cabin, number, p, arch)
	if body != null:
		body.set_instance_shader_parameter("rust_amount", rng.randf_range(0.1, 0.7))
		body.set_instance_shader_parameter("seed", rng.randf() * 10.0)
		for lid in panels_of(car):
			# Same weathering as the body they were cut from.
			for param in ["seams", "seams2", "panel", "side_panels", "arches"]:
				lid.set_instance_shader_parameter(param, body.get_instance_shader_parameter(param))
			lid.set_instance_shader_parameter("rust_amount", body.get_instance_shader_parameter("rust_amount"))
			lid.set_instance_shader_parameter("seed", body.get_instance_shader_parameter("seed"))
	if cabin != null:
		cabin.set_instance_shader_parameter("rust_amount", rng.randf_range(0.0, 0.5))
		cabin.set_instance_shader_parameter("seed", rng.randf() * 10.0)


## The tow truck: long hood, cab, an open bed with side walls and a
## tailgate. Matches pickup.tscn's colliders the way build() matches the
## sedan's.
static func build_pickup(car: Node3D, seed_value: int) -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	var p := PICKUP
	var bed_from := 0.4
	var arch := arch_for(car)
	var body := car.get_node_or_null("Body") as MeshInstance3D
	var cabin := car.get_node_or_null("Cabin") as MeshInstance3D
	if body != null:
		# The organisers' truck: clean paint all over.
		body.mesh = body_mesh(p, arch, bed_from)
		body.set_instance_shader_parameter("arches", arch)
		body.set_instance_shader_parameter("rust_amount", rng.randf_range(0.1, 0.3))
		_set_seams(body, p)
	if cabin != null:
		_shape_cabin(cabin, p)
		cabin.set_surface_override_material(0, null)
	var details := Node3D.new()
	details.name = "Details"
	car.add_child(details)
	var top := 0.4
	var half_length: float = p.length * 0.5
	var bed_length := half_length - bed_from
	var wall_x: float = p.half_width - 0.06
	for side in [-1.0, 1.0]:
		_add_bed_panel(details, Vector3(0.07, 0.45, bed_length - 0.1), Vector3(side * wall_x, top + 0.22, bed_from + bed_length * 0.5 - 0.05))
	_add_bed_panel(details, Vector3(wall_x * 2.0 + 0.07, 0.45, 0.07), Vector3(0.0, top + 0.22, half_length - 0.12))
	_add_bed_panel(details, Vector3(wall_x * 2.0 + 0.07, 0.3, 0.06), Vector3(0.0, top + 0.15, bed_from + 0.03))
	var parts := CarParts.new()
	var pieces := _add_parts(parts, p, rng, arch, true)
	var c: Dictionary = p.cabin
	var roof_y: float = cabin_position(p).y + c.height * 0.5 + 0.03
	for x in [-0.45, -0.15, 0.15, 0.45]:
		# Amber roof marker lights: it's a working truck.
		parts.box(parts.lamps, Vector3(0.1, 0.045, 0.06), Vector3(x, roof_y, c.z - c.length * 0.5 + c.front_rake + 0.05), Color(1.0, 0.55, 0.1, 0.7))
	parts.commit(details)
	CabInterior.install(details, body, p, arch, true, rng)
	_commit_pieces(details, pieces)


## Cabin mesh and the shader's window layout for a profile.
static func _shape_cabin(cabin: MeshInstance3D, p: Dictionary) -> void:
	var c: Dictionary = p.cabin
	# The drip rails are part of it, so they bend with the roof they edge.
	cabin.mesh = _joined(CarShape.cabin(c), _drip_rails(c))
	cabin.position = cabin_position(p)
	cabin.set_instance_shader_parameter("cabin_dims", Vector4(c.length, c.height, c.front_rake, c.rear_rake))
	cabin.set_instance_shader_parameter("cabin_shape", Vector2(c.get("half_width", 0.88), c.roof_inset))
	# Pillars stand where the doors meet (fractions of the cabin's length).
	var doors: Array = p.doors
	var pillars := Vector2(doors[1] if doors[1] > 0.0 else 9.0, doors[2] if doors[2] < 0.86 else 9.0)
	cabin.set_instance_shader_parameter("panel", Vector4(pillars.x, pillars.y, _trim_type(cabin.get_parent()), 0.0))


## Door, hood and trunk seams and side trim for car_paint.gdshader.
static func _set_seams(body: MeshInstance3D, p: Dictionary) -> void:
	var c: Dictionary = p.cabin
	var cowl: float = c.z - c.length * 0.5
	var doors: Array = p.doors
	var front_door: float = cowl + doors[0] * c.length
	var b_seam: float = cowl + doors[1] * c.length if doors[1] >= 0.0 else 99.0
	var rear_door: float = cowl + doors[2] * c.length
	var trunk: float = c.z + c.length * 0.5 + 0.08 if p.get("trunk", false) else 99.0
	body.set_instance_shader_parameter("seams", Vector4(front_door, b_seam, rear_door, cowl - 0.03))
	var trim_type := _trim_type(body.get_parent())
	body.set_instance_shader_parameter("seams2", Vector4(trunk, -0.1, trim_type, p.half_width - CarShape.LID_INSET))
	# Fuel door behind the last door; pressed ribs on long flat tails.
	body.set_instance_shader_parameter("panel", Vector4(minf(rear_door + 0.32, p.length * 0.5 - 0.35), 0.12, p.panels[4] if p.has("panels") else 0, p.panels[5] if p.has("panels") else 0))
	# The nose and the tail behind the last door can tear open: there's an
	# engine bay and a trunk behind them (see _add_interior).
	body.set_instance_shader_parameter("tear_zone", Vector2(cowl - 0.03, rear_door + 0.1))


static func _panel_color(p: Dictionary, panel: int) -> Color:
	return PANEL_TINTS[p.panels[panel]] if p.has("panels") else PANEL_TINTS[0]


static func _trim_type(car: Node) -> float:
	return float(hash(car.name) % 3)


## Bumpers, grille, lamps, mirrors, handles, exhaust and wheel-well liners.
## Returns the pieces that can work loose (see _piece and LooseParts).
static func _add_parts(parts: CarParts, p: Dictionary, rng: RandomNumberGenerator, arch: Vector4, truck := false) -> Dictionary:
	var pieces := {}
	var half_length: float = p.length * 0.5
	var half_width: float = p.half_width
	var radius: float = p.plan_radius
	var nose := -half_length
	var tail := half_length
	var front_top := CarShape._curve(p.top, nose) - radius * CarShape.TOP_ROUND
	var front_bottom := CarShape._curve(p.bottom, nose) + radius * CarShape.BOTTOM_ROUND
	var rear_top := CarShape._curve(p.top, tail) - radius * CarShape.TOP_ROUND
	var rear_bottom := CarShape._curve(p.bottom, tail) + radius * CarShape.BOTTOM_ROUND
	# Half the junkers still wear their chrome; the rest are painted black.
	var chrome := truck or rng.randf() < 0.5
	var shade := rng.randf_range(0.04, 0.1)
	var bumper_color := CHROME if chrome else Color(shade, shade, shade * 1.05)
	var bumper_height := 0.19 if truck else 0.16
	# Bumpers hang off one end and then drop; which end is up to LooseParts.
	var bumper_span := half_width - 0.12
	var front_y := front_bottom - 0.03
	var front := _piece(pieces, "FrontBumper", Car.Zone.FRONT, Vector3(bumper_span, front_y, nose + 0.06), Vector3(-2.0 * bumper_span, 0.0, 0.0), Vector3.BACK, 50.0, 12.0, 1.0)
	var front_parts: CarParts = front.parts
	front_parts.bumper(front_parts.chrome if chrome else front_parts.dark, half_width * CarShape.taper(p, nose) - 0.01, nose - 0.04, 1.0, front_y, bumper_height, 0.12, 0.25, bumper_color)
	var rear_y := rear_bottom - 0.03
	var rear := _piece(pieces, "RearBumper", Car.Zone.REAR, Vector3(bumper_span, rear_y, tail - 0.06), Vector3(-2.0 * bumper_span, 0.0, 0.0), Vector3.BACK, 50.0, 12.0, 1.0)
	var rear_parts: CarParts = rear.parts
	rear_parts.bumper(rear_parts.chrome if chrome else rear_parts.dark, half_width * CarShape.taper(p, tail) - 0.01, tail + 0.04, -1.0, rear_y, bumper_height, 0.12, 0.25, bumper_color)
	# Front: headlamps either side of the grille, on the bowed fascia.
	var lamp_y := (front_top + front_bottom) * 0.5 + 0.03
	var at_nose := func(x: float, y: float) -> Vector3: return Vector3(x, y, nose + CarShape.end_inset(p, -1.0, x, y))
	var at_tail := func(x: float, y: float) -> Vector3: return Vector3(x, y, tail - CarShape.end_inset(p, 1.0, x, y))
	var face := half_width * CarShape.taper(p, nose) - radius
	var tail_face := half_width * CarShape.taper(p, tail) - radius
	var lights: String = p.lights
	var grille_half := face - 0.32
	var lens := Color(1.0, 0.95, 0.85, 0.55)
	for side in [-1.0, 1.0]:
		match lights:
			"round2":
				for x in [face - 0.11, face - 0.3]:
					_round_lamp(parts, at_nose.call(side * x, lamp_y), 0.075, lens)
				grille_half = face - 0.42
			"round1":
				_round_lamp(parts, at_nose.call(side * (face - 0.16), lamp_y), 0.1, lens)
			_:
				var at: Vector3 = at_nose.call(side * (face - 0.19), lamp_y)
				parts.box(parts.lamps, Vector3(0.28, 0.12, 0.025), at + Vector3(0.0, 0.0, -0.015), lens)
				parts.box(parts.chrome, Vector3(0.31, 0.15, 0.015), at + Vector3(0.0, 0.0, -0.006), CHROME)
		# Amber turn lamps in the front bumper ends.
		front_parts.box(front_parts.lamps, Vector3(0.12, 0.05, 0.02), Vector3(side * (face - 0.1), front_bottom - 0.03, nose - 0.105), Color(1.0, 0.5, 0.08, 0.15))
	var grille_height := minf(0.2, (front_top - front_bottom) * 0.55)
	_grille(parts, p.grille, grille_half, lamp_y, grille_height, at_nose.call(0.0, lamp_y).z)
	# A painted surround stands proud of the lamps and grille, so they sit in
	# a recess; the same round the tail lamps.
	_surround(parts, at_nose, -1.0, face + 0.035, lamp_y, grille_height * 0.5 + 0.035, _panel_color(p, 0))
	# Rear: tail lamps, reversing lamps, a blank plate.
	var tail_y := (rear_top + rear_bottom) * 0.5 + 0.03
	for side in [-1.0, 1.0]:
		if truck:
			parts.box(parts.lamps, Vector3(0.12, 0.3, 0.025), Vector3(side * (tail_face + 0.05), CarShape._curve(p.top, tail) + 0.2, tail + 0.012), Color(0.8, 0.04, 0.03, 0.35))
		else:
			parts.box(parts.lamps, Vector3(0.34, 0.12, 0.025), at_tail.call(side * (tail_face - 0.2), tail_y) + Vector3(0.0, 0.0, 0.012), Color(0.8, 0.04, 0.03, 0.35))
			parts.box(parts.lamps, Vector3(0.08, 0.12, 0.025), at_tail.call(side * (tail_face - 0.42), tail_y) + Vector3(0.0, 0.0, 0.012), Color(0.95, 0.95, 0.9, 0.03))
	if not truck:
		_surround(parts, at_tail, 1.0, tail_face + 0.03, tail_y, 0.095, _panel_color(p, 5))
	parts.box(parts.dark, Vector3(0.32, 0.16, 0.012), at_tail.call(0.0, rear_bottom + 0.1) + Vector3(0.0, 0.0, 0.008), Color(0.75, 0.74, 0.68))
	if arch.w > 0.0 and truck:
		_add_arch_lips(parts, p, arch, [arch.x, arch.y], [-1.0, 1.0])
	_add_trim(parts, p)
	# Mirrors (driver's side; both on the truck) and door handles.
	var c: Dictionary = p.cabin
	var cowl: float = c.z - c.length * 0.5
	var mirror_y := CarShape._curve(p.top, cowl) + 0.1
	for side in ([-1.0, 1.0] if truck else [-1.0]):
		# Mirrors swing down on their cable, then snap off.
		var zone := Car.Zone.LEFT if side < 0.0 else Car.Zone.RIGHT
		var mirror := _piece(pieces, "MirrorL" if side < 0.0 else "MirrorR", zone, Vector3(side * (half_width - 0.01), mirror_y, cowl + 0.25), Vector3(side * 0.12, 0.0, 0.0), Vector3.BACK, 70.0, 35.0, 1.75)
		var mirror_parts: CarParts = mirror.parts
		_add_mirror(mirror_parts, Vector3(side * (half_width - 0.01), mirror_y - 0.02, cowl + 0.25), side, truck)
	var doors: Array = p.doors
	var handle_z: Array = [cowl + doors[2] * c.length - 0.15]
	if doors[1] >= 0.0:
		handle_z.append(cowl + doors[1] * c.length - 0.15)
	for z in handle_z:
		var y := CarShape._curve(p.top, z) - 0.13
		for side in [-1.0, 1.0]:
			parts.box(parts.chrome, Vector3(0.025, 0.028, 0.14), Vector3(side * (half_width * 0.993 + 0.008), y, z), CHROME)
	# Exhaust out the back: the tailpipe sags and drags, then falls off.
	var pipe_y := rear_bottom - 0.08
	var exhaust := _piece(pieces, "Exhaust", Car.Zone.REAR, Vector3(0.55, pipe_y, tail - 0.23), Vector3(0.0, 0.0, 0.3), Vector3.RIGHT, 62.0, 25.0, 1.0)
	var exhaust_parts: CarParts = exhaust.parts
	exhaust_parts.cylinder_z(exhaust_parts.dark, 0.035, 0.3, Vector3(0.55, pipe_y, tail - 0.08), Color(0.22, 0.16, 0.12), 10)
	_add_interior(parts, p, arch, truck)
	if not truck:
		_add_cage(parts, p, arch, rng)
	# Dark wheel wells behind the arch cut-outs; a derby car's come away with
	# its wings (see _wing_extras).
	if arch.w > 0.0 and truck:
		for z in [arch.x, arch.y]:
			for side in [-1.0, 1.0]:
				_liner(parts, parts.dark, side, arch.z, z, arch.w, half_width, Color(0.015, 0.014, 0.013))
	return pieces


## What shows through a missing hood or torn metal: aprons, floor and
## firewall round an engine with a radiator ahead of it, and a trunk well
## behind the last door. All dark trim, merged, so it costs nothing extra.
## A derby car's engine and aprons are elsewhere (RunningGear, _wing_extras).
static func _add_interior(parts: CarParts, p: Dictionary, arch: Vector4, truck: bool) -> void:
	var half_length: float = p.length * 0.5
	var c: Dictionary = p.cabin
	var cowl: float = c.z - c.length * 0.5
	var wall_x: float = p.half_width - 0.2
	var black := Color(0.025, 0.025, 0.025)
	# Engine bay.
	var front := -half_length + 0.24
	var back := cowl - 0.06
	var mid := (front + back) * 0.5
	var bay_length := back - front
	var deck := CarShape._curve(p.top, mid) - 0.05
	var floor_y := CarShape._curve(p.bottom, mid) + 0.14
	var height := deck - floor_y
	if truck:
		for side in [-1.0, 1.0]:
			parts.box(parts.dark, Vector3(0.03, height, bay_length), Vector3(side * wall_x, floor_y + height * 0.5, mid), black)
		parts.box(parts.dark, Vector3(wall_x * 2.0, 0.03, bay_length), Vector3(0.0, floor_y, mid), black)
	if truck:
		parts.box(parts.dark, Vector3(wall_x * 2.0, height, 0.03), Vector3(0.0, floor_y + height * 0.5, back), black)
	parts.box(parts.dark, Vector3(wall_x * 1.7, height * 0.75, 0.06), Vector3(0.0, floor_y + height * 0.45, front + 0.06), Color(0.07, 0.07, 0.07))
	if truck:
		var block_length := minf(0.75, bay_length * 0.55)
		parts.box(parts.dark, Vector3(0.56, height * 0.6, block_length), Vector3(0.0, deck - 0.08 - height * 0.3, mid + 0.06), Color(0.14, 0.11, 0.09))
		for side in [-1.0, 1.0]:
			parts.box(parts.dark, Vector3(0.13, 0.06, block_length * 0.85), Vector3(side * 0.2, deck - 0.09, mid + 0.06), Color(0.32, 0.06, 0.04))
		var cleaner := CylinderMesh.new()
		cleaner.top_radius = 0.17
		cleaner.bottom_radius = 0.17
		cleaner.height = 0.07
		cleaner.radial_segments = 14
		cleaner.rings = 1
		parts.add_mesh(parts.dark, cleaner, Transform3D(Basis.IDENTITY, Vector3(0.0, deck - 0.03, mid + 0.06)), Color(0.05, 0.05, 0.05))
	# Trunk well (or a wagon's load bay) from behind the last door.
	var doors: Array = p.doors
	var rear_from: float = cowl + doors[2] * c.length + 0.12
	var rear_to := half_length - 0.2
	if truck or rear_to - rear_from < 0.2:
		return
	var rear_mid := (rear_from + rear_to) * 0.5
	var rear_deck := CarShape._curve(p.top, rear_mid) - 0.05
	# Clear of the axle, and between the wheels.
	var rear_floor := maxf(CarShape._curve(p.bottom, rear_mid) + 0.14, arch.z + 0.2)
	var tub := Color(0.05, 0.047, 0.043)
	wall_x = 0.5
	var rear_height := rear_deck - rear_floor
	for side in [-1.0, 1.0]:
		parts.box(parts.dark, Vector3(0.03, rear_height, rear_to - rear_from), Vector3(side * wall_x, rear_floor + rear_height * 0.5, rear_mid), tub)
	parts.box(parts.dark, Vector3(wall_x * 2.0, 0.03, rear_to - rear_from), Vector3(0.0, rear_floor, rear_mid), tub)
	parts.box(parts.dark, Vector3(wall_x * 2.0, rear_height, 0.03), Vector3(0.0, rear_floor + rear_height * 0.5, rear_to), tub)


## Roll cage (see CabInterior for the rest of the cab).
static func _add_cage(parts: CarParts, p: Dictionary, arch: Vector4, rng: RandomNumberGenerator) -> void:
	var c: Dictionary = p.cabin
	var at := CabInterior.plan(p, arch)
	var front: float = at.cowl
	var back: float = at.back
	var half: float = c.get("half_width", 0.88)
	var base: float = at.deck
	var roof_half: float = half * (1.0 - c.roof_inset) - 0.07
	var roof: float = base + c.height - 0.08
	# A hoop behind the driver, legs up the inside of the windscreen pillars
	# and rails joining them. Nothing crosses the windscreen.
	var pipe: Color = [Color(0.03, 0.03, 0.032), Color(0.35, 0.33, 0.05), Color(0.3, 0.3, 0.31)][rng.randi_range(0, 2)]
	var hoop_z := minf(at.hip.z + 0.4, back - c.rear_rake - 0.05)
	var screen_z: float = front + c.front_rake + 0.06
	for z in [hoop_z, screen_z]:
		parts.tube(parts.dark, Vector3(-roof_half, roof, z), Vector3(roof_half, roof, z), 0.024, pipe)
	for side in [-1.0, 1.0]:
		parts.tube(parts.dark, Vector3(side * (at.half - 0.04), at.floor, hoop_z), Vector3(side * (at.half - 0.03), base, hoop_z), 0.024, pipe)
		parts.tube(parts.dark, Vector3(side * (at.half - 0.03), base, hoop_z), Vector3(side * roof_half, roof, hoop_z), 0.024, pipe)
		var leg: Array[Vector3] = [Vector3(side * (at.half - 0.03), at.floor, at.front + 0.05)]
		for f in [0.0, 0.3, 0.6]:
			var x: float = half * (1.0 - c.roof_inset * f) - 0.05
			leg.append(cabin_position(p) + Vector3(side * x, (f - 0.5) * c.height, CarShape.cabin_end(c, -1.0, x, f) + 0.07))
		leg.append(Vector3(side * roof_half, roof, screen_z))
		parts.pipe(parts.dark, leg, 0.022, pipe)
		parts.tube(parts.dark, Vector3(side * roof_half, roof, hoop_z), Vector3(side * roof_half, roof, screen_z), 0.024, pipe)
	parts.tube(parts.dark, Vector3(half - 0.09, base, hoop_z), Vector3(-roof_half, roof, hoop_z), 0.02, pipe)


## Every painted panel that can come off: lids, front wings, rear quarters.
static func panels_of(car: Node) -> Array[MeshInstance3D]:
	var panels := lids_of(car)
	for wheel in WHEEL_NAMES:
		var wing := car.get_node_or_null("Details/Wing%s/Wing" % wheel) as MeshInstance3D
		if wing != null:
			panels.append(wing)
	return panels


## The hood and trunk lid cut out of a car (MeshInstance3D nodes).
static func lids_of(car: Node) -> Array[MeshInstance3D]:
	var lids: Array[MeshInstance3D] = []
	for path in ["Details/HoodPanel/Hood", "Details/TrunkPanel/TrunkLid"]:
		var lid := car.get_node_or_null(path) as MeshInstance3D
		if lid != null:
			lids.append(lid)
	return lids


## Cuts the hood (and the trunk lid, on styles with a trunk) out of the body
## mesh as separate panels hinged at the windscreen and rear window, so
## LooseParts can pop them open, flap them and tear them off.
static func _split_lids(body: MeshInstance3D, details: Node3D, p: Dictionary, arch: Vector4) -> void:
	var c: Dictionary = p.cabin
	var cowl: float = c.z - c.length * 0.5
	var lid_half_width: float = p.half_width - CarShape.LID_INSET
	# [node, mesh name, z from, z to, zone, pops at, tears off at, opens to, air]
	var lids: Array = [["HoodPanel", "Hood", -INF, cowl - 0.03, Car.Zone.FRONT, 60.0, 16.0, 1.45, 1.0]]
	if p.get("trunk", false):
		lids.append(["TrunkPanel", "TrunkLid", c.z + c.length * 0.5 + 0.08, INF, Car.Zone.REAR, 55.0, 6.0, 1.3, 0.15])
	var arrays := (body.mesh as ArrayMesh).surface_get_arrays(0)
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
	var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
	var keep := PackedInt32Array()
	var cut: Array[Array] = []  # plain Arrays: they append in place
	for lid in lids:
		cut.append([])
	var wings: Array[Array] = [[], [], [], []]
	var cuts: Vector2 = p.cuts
	var centre := Vector3.ZERO
	var normal := Vector3.ZERO
	for t in range(0, indices.size(), 3):
		var a := indices[t]
		var b := indices[t + 1]
		var d := indices[t + 2]
		if t % 6 == 0:
			# Both halves of a quad go the same way, so edges aren't sawtoothed.
			centre = Vector3.ZERO
			normal = Vector3.ZERO
			for k in range(t, mini(t + 6, indices.size())):
				centre += vertices[indices[k]]
				normal += normals[indices[k]]
			centre /= mini(6, indices.size() - t)
			normal /= mini(6, indices.size() - t)
		var up := normal.y
		var taken := -1
		if up > 0.55 and absf(centre.x) < lid_half_width:
			for i in lids.size():
				if centre.z > lids[i][2] and centre.z < lids[i][3]:
					taken = i
		if taken < 0 and arch.w > 0.0 and up > -0.5 and not (up > 0.55 and absf(centre.x) < lid_half_width):
			var facing := normal.z
			var wing := -1
			if centre.z < cuts.x and facing > -0.6:
				wing = 0
			elif centre.z > cuts.y and facing < 0.6:
				wing = 2
			if wing >= 0:
				wings[wing + (0 if centre.x < 0.0 else 1)].append_array([a, b, d])
				continue
		if taken < 0:
			keep.append(a)
			keep.append(b)
			keep.append(d)
		else:
			cut[taken].append(a)
			cut[taken].append(b)
			cut[taken].append(d)
	var trimmed := arrays.duplicate()
	trimmed[Mesh.ARRAY_INDEX] = keep
	var body_mesh := ArrayMesh.new()
	body_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, trimmed)
	body.mesh = body_mesh
	for i in 4:
		if not wings[i].is_empty():
			_add_wing(details, i, _sub_mesh(arrays, PackedInt32Array(wings[i])), p, arch)
	for i in lids.size():
		if cut[i].is_empty():
			continue
		var spec: Array = lids[i]
		var panel := _sub_mesh(arrays, PackedInt32Array(cut[i]))
		var panel_vertices: PackedVector3Array = panel.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		var bounds := AABB(panel_vertices[0], Vector3.ZERO)
		for v in panel_vertices:
			bounds = bounds.expand(v)
		# The hood hinges at its back edge, the trunk lid at its front.
		var hood: bool = spec[1] == "Hood"
		var hinge_z := bounds.end.z if hood else bounds.position.z
		var free_z := bounds.position.z if hood else bounds.end.z
		var hinge_y := CarShape._curve(p.top, hinge_z)
		var free_y := CarShape._curve(p.top, free_z)
		var node := Node3D.new()
		node.name = spec[0]
		details.add_child(node)
		var instance := MeshInstance3D.new()
		instance.name = spec[1]
		instance.mesh = panel
		node.add_child(instance)
		if hood and p.get("scoop", false):
			var scoop := CarParts.new()
			var dome := SphereMesh.new()
			dome.radius = 1.0
			dome.height = 2.0
			dome.radial_segments = 20
			dome.rings = 10
			var at := Vector3(0.0, CarShape._curve(p.top, -1.5) + 0.05, -1.45)
			scoop.add_mesh(scoop.paint, dome, Transform3D(Basis.from_scale(Vector3(0.34, 0.13, 0.66)), at), _panel_color(p, 4))
			scoop.box(scoop.dark, Vector3(0.34, 0.06, 0.3), at + Vector3(0.0, 0.045, -0.4), Color(0.01, 0.01, 0.01))
			scoop.commit(node)
		var meta := {
			"zone": spec[4], "hinge": Vector3(0.0, hinge_y, hinge_z), "reach": Vector3(0.0, free_y - hinge_y, free_z - hinge_z),
			"axis": Vector3.RIGHT, "dangle_at": spec[5], "drop_at": spec[6], "max_angle": spec[7],
			"lift": true, "air": spec[8],
		}
		for key in meta:
			node.set_meta("loose_" + key, meta[key])


## Where the front wings end and the rear quarters begin (car local z): at
## the door seams, or past the wheel arch if that reaches further.
static func wing_cuts(p: Dictionary, arch: Vector4) -> Vector2:
	var c: Dictionary = p.cabin
	var cowl: float = c.z - c.length * 0.5
	return Vector2(maxf(cowl + p.doors[0] * c.length, arch.x + arch.w + 0.03), minf(cowl + p.doors[2] * c.length, arch.y - arch.w - 0.03))


## A front wing or rear quarter (index as WHEEL_NAMES) with its arch lip and
## inner wheel well, which all tear off together (LooseParts).
static func _add_wing(details: Node3D, index: int, skin: ArrayMesh, p: Dictionary, arch: Vector4) -> void:
	var side := -1.0 if index % 2 == 0 else 1.0
	var axle := arch.x if index < 2 else arch.y
	var extras := CarParts.new()
	_add_arch_lips(extras, p, arch, [axle], [side])
	# Vertex alpha 0 is the paint shader's flat black.
	_liner(extras, extras.paint, side, arch.z, axle, arch.w, p.half_width, WINDOW_TINT)
	var node := Node3D.new()
	node.name = "Wing" + WHEEL_NAMES[index]
	details.add_child(node)
	var instance := MeshInstance3D.new()
	instance.name = "Wing"
	instance.mesh = _joined(skin, extras.paint.commit())
	node.add_child(instance)
	var bounds := skin.get_aabb()
	var inboard := bounds.position.z if index < 2 else bounds.end.z
	var hinge := Vector3(side * p.half_width, 0.0, bounds.end.z if index < 2 else bounds.position.z)
	var meta := {
		"zone": Car.Zone.WHEEL_FL + index, "hinge": hinge, "reach": Vector3(0.0, 0.0, inboard - hinge.z),
		"axis": Vector3.UP, "dangle_at": -1.0, "drop_at": 80.0, "max_angle": 0.1,
		"tears": true, "end_zone": Car.Zone.FRONT if index < 2 else Car.Zone.REAR,
	}
	for key in meta:
		node.set_meta("loose_" + key, meta[key])


## Two meshes as one surface, keeping the first one's vertex format.
static func _joined(first: ArrayMesh, second: ArrayMesh) -> ArrayMesh:
	var a := first.surface_get_arrays(0)
	var b := second.surface_get_arrays(0)
	var count := (a[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
	var added := (b[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
	for slot in [Mesh.ARRAY_VERTEX, Mesh.ARRAY_NORMAL, Mesh.ARRAY_COLOR]:
		var values = a[slot]
		values.append_array(b[slot])
		a[slot] = values
	if a[Mesh.ARRAY_TANGENT] != null:
		var tangents: PackedFloat32Array = a[Mesh.ARRAY_TANGENT]
		for i in added:
			tangents.append_array([0.0, 0.0, 1.0, 1.0])
		a[Mesh.ARRAY_TANGENT] = tangents
	if a[Mesh.ARRAY_TEX_UV] != null:
		var uvs: PackedVector2Array = a[Mesh.ARRAY_TEX_UV]
		uvs.resize(count + added)
		a[Mesh.ARRAY_TEX_UV] = uvs
	var indices: PackedInt32Array = a[Mesh.ARRAY_INDEX]
	if b[Mesh.ARRAY_INDEX] != null:
		for index in (b[Mesh.ARRAY_INDEX] as PackedInt32Array):
			indices.append(count + index)
	else:
		for index in added:
			indices.append(count + index)
	a[Mesh.ARRAY_INDEX] = indices
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, a)
	return mesh


## A mesh of the given triangles of `arrays`, with only the vertices they use.
static func _sub_mesh(arrays: Array, triangles: PackedInt32Array) -> ArrayMesh:
	var remap := {}
	var order := PackedInt32Array()
	var indices := PackedInt32Array()
	for index in triangles:
		if not remap.has(index):
			remap[index] = order.size()
			order.append(index)
		indices.append(remap[index])
	var out := []
	out.resize(Mesh.ARRAY_MAX)
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
	var new_vertices := PackedVector3Array()
	var new_normals := PackedVector3Array()
	for index in order:
		new_vertices.append(vertices[index])
		new_normals.append(normals[index])
	out[Mesh.ARRAY_VERTEX] = new_vertices
	out[Mesh.ARRAY_NORMAL] = new_normals
	if arrays[Mesh.ARRAY_COLOR] != null:
		var colors: PackedColorArray = arrays[Mesh.ARRAY_COLOR]
		var new_colors := PackedColorArray()
		for index in order:
			new_colors.append(colors[index])
		out[Mesh.ARRAY_COLOR] = new_colors
	if arrays[Mesh.ARRAY_TANGENT] != null:
		var tangents: PackedFloat32Array = arrays[Mesh.ARRAY_TANGENT]
		var new_tangents := PackedFloat32Array()
		for index in order:
			for k in 4:
				new_tangents.append(tangents[index * 4 + k])
		out[Mesh.ARRAY_TANGENT] = new_tangents
	if arrays[Mesh.ARRAY_TEX_UV] != null:
		var uvs: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
		var new_uvs := PackedVector2Array()
		for index in order:
			new_uvs.append(uvs[index])
		out[Mesh.ARRAY_TEX_UV] = new_uvs
	out[Mesh.ARRAY_INDEX] = indices
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, out)
	return mesh


## A part that can work loose. `hinge` is where it stays attached when it
## first lets go and `reach` the offset from there to its free end (car
## space); it swings about `axis`. It dangles once its damage zone drops
## below `dangle_at` health and falls off below `drop_at`, swinging at most
## `max_angle` radians (less if the free end reaches the ground).
static func _piece(pieces: Dictionary, name: String, zone: int, hinge: Vector3, reach: Vector3, axis: Vector3, dangle_at: float, drop_at: float, max_angle: float) -> Dictionary:
	var piece := {
		"parts": CarParts.new(),
		"meta": {
			"zone": zone, "hinge": hinge, "reach": reach, "axis": axis,
			"dangle_at": dangle_at, "drop_at": drop_at, "max_angle": max_angle,
		},
	}
	pieces[name] = piece
	return piece


## Each loose piece becomes a Node3D under Details holding its own merged
## meshes, tagged with its hinge for LooseParts.
static func _commit_pieces(details: Node3D, pieces: Dictionary) -> void:
	for name in pieces:
		var piece: Dictionary = pieces[name]
		var node := Node3D.new()
		node.name = name
		details.add_child(node)
		(piece.parts as CarParts).commit(node)
		var meta: Dictionary = piece.meta
		for key in meta:
			node.set_meta("loose_" + key, meta[key])


## A body-coloured lip round the lamps across one end of the car. `face_at`
## gives the skin at (x, y); `end` is -1 for the nose.
static func _surround(parts: CarParts, face_at: Callable, end: float, half: float, y: float, half_height: float, paint: Color) -> void:
	var steps := 6
	for dy in [-half_height, half_height]:
		for i in steps:
			var from: Vector3 = face_at.call(lerpf(-half, half, float(i) / steps), y + dy)
			var to: Vector3 = face_at.call(lerpf(-half, half, float(i + 1) / steps), y + dy)
			parts.bar(parts.paint, from + Vector3(0, 0, end * 0.012), to + Vector3(0, 0, end * 0.012), 0.022, 0.05, paint)
	for side in [-1.0, 1.0]:
		var at: Vector3 = face_at.call(side * half, y)
		parts.box(parts.paint, Vector3(0.025, half_height * 2.0 + 0.022, 0.05), at + Vector3(0, 0, end * 0.012), paint)


## Body-coloured lips round the wheel arches at `axles` on `sides`.
static func _add_arch_lips(parts: CarParts, p: Dictionary, arch: Vector4, axles: Array, sides: Array) -> void:
	for z in axles:
		for side in sides:
			var lip := _panel_color(p, 1 if z == arch.x else 5)
			var points: Array[Vector3] = []
			for i in 19:
				var a := lerpf(-0.3, PI + 0.3, i / 18.0)
				var at := Vector3(0.0, arch.z + sin(a) * (arch.w + 0.014), z + cos(a) * (arch.w + 0.014))
				if at.y < CarShape._curve(p.bottom, at.z) + 0.03:
					continue
				at.x = side * (CarShape.side_x(p, at.z, at.y, arch) - 0.002)
				points.append(at)
			parts.pipe(parts.paint, points, 0.014, lip)


## A chrome door mirror on a stalk from `base`: domed back, bezel and glass
## facing the driver. All chrome, so a loose one is a single draw call.
static func _add_mirror(parts: CarParts, base: Vector3, side: float, tall: bool) -> void:
	var half := Vector2(0.075, 0.115) if tall else Vector2(0.085, 0.055)
	var center := base + Vector3(side * 0.14, 0.05, -0.01)
	parts.pipe(parts.chrome, [base, base + Vector3(side * 0.06, 0.01, 0.0), center + Vector3(0.0, -half.y * 0.5, -0.015)], 0.009, CHROME)
	parts.box(parts.chrome, Vector3(0.012, 0.035, 0.06), base, CHROME)
	var shell := SphereMesh.new()
	shell.radius = 1.0
	shell.height = 1.0
	shell.is_hemisphere = true
	shell.radial_segments = 16
	shell.rings = 5
	# Dome toward the nose, turned in a touch toward the driver.
	var aim := Basis(Vector3.UP, side * 0.22)
	parts.add_mesh(parts.chrome, shell, Transform3D(aim * Basis(Vector3.RIGHT, -PI * 0.5) * Basis.from_scale(Vector3(half.x, 0.05, half.y)), center), CHROME)
	var disc := CylinderMesh.new()
	disc.top_radius = 1.0
	disc.bottom_radius = 1.0
	disc.height = 1.0
	disc.radial_segments = 16
	disc.rings = 0
	var facing := aim * Basis(Vector3.RIGHT, PI * 0.5)
	parts.add_mesh(parts.chrome, disc, Transform3D(facing * Basis.from_scale(Vector3(half.x, 0.012, half.y)), center + aim * Vector3(0.0, 0.0, 0.004)), CHROME)
	parts.add_mesh(parts.chrome, disc, Transform3D(facing * Basis.from_scale(Vector3(half.x * 0.88, 0.004, half.y * 0.84)), center + aim * Vector3(0.0, 0.0, 0.012)), Color(0.3, 0.34, 0.38))


## Wipers parked at the foot of the windscreen.
static func _add_trim(parts: CarParts, p: Dictionary) -> void:
	var c: Dictionary = p.cabin
	var origin := cabin_position(p)
	for x in [-0.42, 0.18]:
		var from := origin + Vector3(x, -0.4 * c.height, CarShape.cabin_end(c, -1.0, x, 0.1) - 0.02)
		var to := origin + Vector3(x + 0.4, -0.34 * c.height, CarShape.cabin_end(c, -1.0, x + 0.4, 0.16) - 0.02)
		parts.tube(parts.dark, from, to, 0.007, Color(0.02, 0.02, 0.02), 5)


## Rails along the edges of the roof and down its pillars, in cabin space.
static func _drip_rails(c: Dictionary) -> ArrayMesh:
	var parts := CarParts.new()
	var on_cabin := func(side: float, end: float, f: float) -> Vector3:
		var x: float = float(c.get("half_width", 0.88)) * (1.0 - c.roof_inset * f)
		return Vector3(side * (x + 0.004), (f - 0.5) * c.height, CarShape.cabin_end(c, end, x, f) - end * 0.02)
	for side in [-1.0, 1.0]:
		var rail: Array[Vector3] = [on_cabin.call(side, -1.0, 0.06), on_cabin.call(side, -1.0, 0.5), on_cabin.call(side, -1.0, 0.89),
			on_cabin.call(side, 1.0, 0.89), on_cabin.call(side, 1.0, 0.5), on_cabin.call(side, 1.0, 0.06)]
		# Enough points along it to follow a dent in the roof beside it.
		var fine: Array[Vector3] = [rail[0]]
		for i in rail.size() - 1:
			var steps := maxi(1, ceili(rail[i].distance_to(rail[i + 1]) / 0.12))
			for step in range(1, steps + 1):
				fine.append(rail[i].lerp(rail[i + 1], float(step) / steps))
		parts.pipe(parts.paint, fine, 0.011, Color.WHITE)
	return parts.paint.commit()


static func _round_lamp(parts: CarParts, at: Vector3, radius: float, lens: Color) -> void:
	parts.cylinder_z(parts.dark, radius + 0.02, 0.012, at + Vector3(0.0, 0.0, -0.004), Color(0.03, 0.03, 0.03))
	parts.cylinder_z(parts.lamps, radius, 0.025, at + Vector3(0.0, 0.0, -0.014), lens)
	parts.ring_z(parts.chrome, radius, radius + 0.018, at + Vector3(0.0, 0.0, -0.02), CHROME)


static func _grille(parts: CarParts, kind: String, half_width: float, y: float, height: float, nose: float) -> void:
	var z := nose - 0.012
	match kind:
		"slots":
			for dy in [-0.045, 0.045]:
				parts.box(parts.dark, Vector3(half_width * 2.0, 0.05, 0.025), Vector3(0.0, y + dy, z), Color(0.02, 0.02, 0.02))
		_:
			parts.box(parts.dark, Vector3(half_width * 2.0, height, 0.025), Vector3(0.0, y, z), Color(0.02, 0.02, 0.02))
			# Chrome surround.
			for dy in [-height * 0.5, height * 0.5]:
				parts.box(parts.chrome, Vector3(half_width * 2.0 + 0.03, 0.018, 0.02), Vector3(0.0, y + dy, z - 0.012), CHROME)
			for dx in [-half_width, half_width]:
				parts.box(parts.chrome, Vector3(0.018, height, 0.02), Vector3(dx, y, z - 0.012), CHROME)
			if kind == "bars":
				for k in range(1, 4):
					parts.box(parts.chrome, Vector3(half_width * 2.0, 0.012, 0.015), Vector3(0.0, y - height * 0.5 + height * k / 4.0, z - 0.01), CHROME)
			else:
				for k in range(1, 10):
					parts.box(parts.dark, Vector3(0.01, height, 0.02), Vector3(-half_width + half_width * 2.0 * k / 10.0, y, z - 0.01), Color(0.06, 0.06, 0.06))


## Dark inner wheel well: a half tube facing the wheel, closed on the
## inboard side, so the arch cut-out shows a well instead of the far side.
static func _liner(parts: CarParts, st: SurfaceTool, side: float, y: float, z: float, radius: float, half_width: float, color: Color) -> void:
	var inner := 0.42
	var outer := half_width - 0.01
	var steps := 12
	for i in steps:
		var a0 := lerpf(-0.25, PI + 0.25, float(i) / steps)
		var a1 := lerpf(-0.25, PI + 0.25, float(i + 1) / steps)
		var p0 := Vector3(0.0, y + sin(a0) * radius, z + cos(a0) * radius)
		var p1 := Vector3(0.0, y + sin(a1) * radius, z + cos(a1) * radius)
		var n0 := Vector3(0.0, -sin(a0), -cos(a0))
		var n1 := Vector3(0.0, -sin(a1), -cos(a1))
		var xi := Vector3(side * inner, 0.0, 0.0)
		var xo := Vector3(side * outer, 0.0, 0.0)
		parts._tri(st, [p0 + xi, p1 + xi, p0 + xo], [n0, n1, n0], color)
		parts._tri(st, [p1 + xi, p1 + xo, p0 + xo], [n1, n1, n0], color)
		# Inboard wall facing outward.
		var centre := Vector3(side * inner, y, z)
		var wall := Vector3(side, 0.0, 0.0)
		parts._tri(st, [centre, p0 + xi, p1 + xi], [wall, wall, wall], color)


## The number sprayed on both doors and the roof, drawn by the paint shader
## so it dents, scrapes and gets muddy with the metal.
static func _paint_number(body: MeshInstance3D, cabin: MeshInstance3D, number: int, p: Dictionary, arch: Vector4) -> void:
	var value := clampi(number, 0, 99)
	var tens := floorf(value / 10.0) if value > 9 else -1.0
	var ones := float(value % 10)
	var c: Dictionary = p.cabin
	var door_z: float = c.z - c.length * 0.5 + p.doors[2] * c.length * 0.5
	if arch.w > 0.0:
		door_z = maxf(door_z, arch.x + arch.w + 0.32)  # clear of the front wheel
	if body != null:
		body.set_instance_shader_parameter("number", Vector4(door_z, 0.02, tens, ones))
	if cabin != null:
		cabin.set_instance_shader_parameter("number", Vector4((c.front_rake - c.rear_rake) * 0.5, 0.0, tens, ones))


## Uses a hand-made model's meshes (already baked into car space).
static func _apply_model(model: Dictionary, body: MeshInstance3D, cabin: MeshInstance3D, details: Node3D) -> void:
	if body != null:
		body.mesh = model.body
		body.transform = Transform3D.IDENTITY
		body.set_instance_shader_parameter("arches", model.get("arches", Vector4.ZERO))
		body.set_instance_shader_parameter("seams", Vector4(99.0, 99.0, 99.0, 99.0))
		body.set_instance_shader_parameter("seams2", Vector4(99.0, -9.0, 0.0, 0.0))
	if cabin != null:
		if model.get("cabin") != null:
			cabin.mesh = model.cabin
			cabin.transform = Transform3D.IDENTITY
			cabin.set_surface_override_material(0, null)
		else:
			cabin.visible = false
		cabin.set_instance_shader_parameter("cabin_dims", Vector4.ZERO)
	for part in model.get("details", []):
		details.add_child((part as Node).duplicate())


## Wheel arches for car_paint.gdshader: front axle z, rear axle z, arch
## centre height and radius, from where the wheels hang on this vehicle.
static func arch_for(car: Node3D) -> Vector4:
	var vehicle := car as DHVehicle
	if vehicle == null:
		return Vector4.ZERO
	var front := vehicle.get_wheel_transform(0).origin
	var rear := vehicle.get_wheel_transform(2).origin
	# The transform is at full droop before the first tick; the car settles
	# about 8 cm onto its springs.
	return Vector4(front.z, rear.z, front.y + 0.08, vehicle.wheel_radius + ARCH_CLEARANCE)


## The paint material every car shares; looks differ by instance uniform.
## Settings turns this on for the Deck and Low presets (no clearcoat).
static var lite_paint := false


static func paint_material() -> ShaderMaterial:
	var shader := PAINT_SHADER_LITE if lite_paint else PAINT_SHADER
	if _paint_material != null and _paint_material.shader != shader:
		_paint_material = null
	if _paint_material == null:
		_paint_material = ShaderMaterial.new()
		_paint_material.shader = shader
		var textures := "res://assets/textures/"
		_paint_material.set_shader_parameter("rust_albedo", load(textures + "rust009/albedo.jpg"))
		_paint_material.set_shader_parameter("rust_normal", load(textures + "rust009/normal.jpg"))
		_paint_material.set_shader_parameter("rust_orh", load(textures + "rust009/orh.jpg"))
		_paint_material.set_shader_parameter("mud_albedo", load(textures + "muddytracks/albedo.jpg"))
		_paint_material.set_shader_parameter("macro_noise", SurfaceMaterials.macro_noise())
		_paint_material.set_shader_parameter("digits", load(textures + "numbers/digits.png"))
	return _paint_material


## The double-sided paint for loose panels (hood, trunk lid).
static func panel_material() -> ShaderMaterial:
	var shader := PANEL_SHADER_LITE if lite_paint else PANEL_SHADER
	if _panel_material != null and _panel_material.shader != shader:
		_panel_material = null
	if _panel_material == null:
		_panel_material = ShaderMaterial.new()
		_panel_material.shader = shader
		var base := paint_material()
		for param in ["rust_albedo", "rust_normal", "rust_orh", "mud_albedo", "macro_noise", "digits"]:
			_panel_material.set_shader_parameter(param, base.get_shader_parameter(param))
	return _panel_material


## Swaps the scene's plain cylinders for tyres with sidewalls and tread on
## steel wheels (any vehicle with Wheels/<name>/Tire nodes).
static func dress_wheels(car: Node3D, rim_color: Color) -> void:
	if _tire_material == null:
		_tire_material = ShaderMaterial.new()
		_tire_material.shader = TIRE_SHADER
		_tire_material.set_shader_parameter("mud_albedo", load("res://assets/textures/muddytracks/albedo.jpg"))
		_tire_material.set_shader_parameter("rust_albedo", load("res://assets/textures/rust009/albedo.jpg"))
		_tire_material.set_shader_parameter("macro_noise", SurfaceMaterials.macro_noise())
	for wheel in WHEEL_NAMES:
		var tire := car.get_node_or_null("Wheels/%s/Tire" % wheel) as MeshInstance3D
		if tire == null:
			continue
		var radius := 0.36
		var width := 0.26
		if tire.mesh is CylinderMesh:
			radius = (tire.mesh as CylinderMesh).top_radius
			width = (tire.mesh as CylinderMesh).height
		tire.mesh = tire_mesh(radius, width)
		tire.transform = Transform3D.IDENTITY
		tire.material_override = _tire_material
		tire.set_instance_shader_parameter("rim_color", rim_color)
		var hub := car.get_node_or_null("Wheels/%s/Spoke" % wheel) as Node3D
		if hub != null:
			hub.visible = false


## A tyre turned on a lathe around X: rounded shoulders and bulging
## sidewalls (COLOR.r = 1 on the tread), with dished steel wheels on both
## faces (COLOR.a = 1). Cached by size.
static func tire_mesh(radius: float, width: float) -> ArrayMesh:
	var key := Vector2(radius, width)
	if _tire_meshes.has(key):
		return _tire_meshes[key]
	var w := width * 0.5
	var rim := radius * 0.62
	# Profile from the inner bead to the outer bead: [radius, x, tread].
	var profile := [
		[rim, -w * 0.86, 0.0], [radius * 0.8, -w * 1.02, 0.0], [radius * 0.94, -w * 0.97, 0.0],
		[radius * 0.995, -w * 0.78, 1.0], [radius, -w * 0.4, 1.0], [radius, w * 0.4, 1.0],
		[radius * 0.995, w * 0.78, 1.0], [radius * 0.94, w * 0.97, 0.0], [radius * 0.8, w * 1.02, 0.0],
		[rim, w * 0.86, 0.0],
	]
	var segments := 36
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for i in segments:
		var a0 := TAU * i / segments
		var a1 := TAU * (i + 1) / segments
		for j in profile.size() - 1:
			var p: Array = profile[j]
			var q: Array = profile[j + 1]
			var corners := [[p, a0, j], [q, a0, j + 1], [p, a1, j], [q, a0, j + 1], [q, a1, j + 1], [p, a1, j]]
			for c in corners:
				var prof: Array = c[0]
				var angle: float = c[1]
				st.set_color(Color(prof[2], prof[1] / (w * 2.04) + 0.5, 0.0, 0.0))
				st.set_uv(Vector2(angle / TAU, float(c[2]) / (profile.size() - 1)))
				st.add_vertex(Vector3(prof[1], cos(angle) * prof[0], sin(angle) * prof[0]))
	# Steel wheels, each side: rolled lip, drop centre, vented dish, hub cap.
	var dish := [[rim, 0.86], [rim * 0.985, 0.95], [rim * 0.95, 0.96], [rim * 0.92, 0.88], [rim * 0.89, 0.4],
		[rim * 0.84, 0.3], [rim * 0.56, 0.52], [rim * 0.48, 0.5], [rim * 0.42, 0.4], [rim * 0.21, 0.4],
		[rim * 0.19, 0.6], [rim * 0.13, 0.67], [0.0, 0.69]]
	for side in [-1.0, 1.0]:
		for i in segments:
			var a0 := TAU * i / segments
			var a1 := TAU * (i + 1) / segments
			for j in dish.size() - 1:
				_wheel_quad(st, side, rim, [dish[j], a0], [dish[j + 1], a0], [dish[j], a1], [dish[j + 1], a1], w)
		for nut in LUG_NUTS:
			_add_lug_nut(st, side, rim, TAU * nut / LUG_NUTS, w)
	st.generate_normals()
	st.generate_tangents()
	var mesh := st.commit()
	_tire_meshes[key] = mesh
	return mesh


## One facet of a wheel's face; each corner is [[radius, depth], angle].
static func _wheel_quad(st: SurfaceTool, side: float, rim: float, p0: Array, q0: Array, p1: Array, q1: Array, w: float) -> void:
	# Clockwise seen from outside on both faces (Godot's front).
	for c in ([p0, q0, p1, q0, q1, p1] if side > 0.0 else [p0, p1, q0, q0, p1, q1]):
		var y: float = cos(c[1]) * c[0][0]
		var z: float = sin(c[1]) * c[0][0]
		_wheel_vertex(st, rim, Vector3(side * w * c[0][1], y, z))


static func _wheel_vertex(st: SurfaceTool, rim: float, at: Vector3) -> void:
	st.set_color(Color(0.0, 0.0, 0.0, 1.0))
	st.set_uv(Vector2(0.5 + at.y / (2.0 * rim), 0.5 + at.z / (2.0 * rim)))
	st.add_vertex(at)


const LUG_NUTS := 5


## A hexagonal nut standing on the wheel's mounting face.
static func _add_lug_nut(st: SurfaceTool, side: float, rim: float, angle: float, w: float) -> void:
	const SIZE := 0.011
	const HEIGHT := 0.018
	var center := Vector3(side * w * 0.4, cos(angle) * rim * 0.32, sin(angle) * rim * 0.32)
	var tip := center + Vector3(side * HEIGHT, 0.0, 0.0)
	for k in 6:
		var a := Vector3(0.0, cos(TAU * k / 6.0), sin(TAU * k / 6.0)) * SIZE
		var b := Vector3(0.0, cos(TAU * (k + 1) / 6.0), sin(TAU * (k + 1) / 6.0)) * SIZE
		var corners := [center + a, center + b, tip + a, center + b, tip + b, tip + a, tip, tip + a, tip + b]
		if side < 0.0:
			corners = [center + a, tip + a, center + b, center + b, tip + a, tip + b, tip, tip + b, tip + a]
		for at in corners:
			_wheel_vertex(st, rim, at)


static func _add_bed_panel(parent: Node3D, size: Vector3, position: Vector3) -> void:
	var mesh := BoxMesh.new()
	mesh.size = size
	var panel := MeshInstance3D.new()
	panel.name = "BedPanel%d" % parent.get_child_count()
	panel.mesh = mesh
	panel.material_override = paint_material()
	panel.position = position
	parent.add_child(panel)
