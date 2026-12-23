# SPDX-License-Identifier: GPL-3.0-or-later
# Visual side of a car: places the wheel meshes from the native sim and holds
# the paint colour. Physics lives in DHVehicle (C++), driven by notifications,
# so overriding _ready/_physics_process here is safe.
class_name Car
extends DHVehicle

const WHEEL_NODES := ["Wheels/FL", "Wheels/FR", "Wheels/RL", "Wheels/RR"]
const DAMAGE_VISUALS := preload("res://scripts/vehicle/damage_visuals.gd")
## Steel wheels: primer, black, rusty, white.
const RIM_TONES := [Color(0.3, 0.3, 0.31), Color(0.05, 0.05, 0.05), Color(0.3, 0.17, 0.1), Color(0.7, 0.7, 0.68)]
## Mud gained per metre driven: a full coat after about two laps.
const DIRT_PER_METRE := 1.0 / 800.0
## Wet clay sticks faster, by surface; pavement and grass leave cars alone.
const MUD_RATE := {0: 0.7, 1: 1.0, 2: 2.2}

## Damage zones (DHVehicle.get_zone_health).
enum Zone { FRONT, REAR, LEFT, RIGHT, ENGINE, RADIATOR, WHEEL_FL, WHEEL_FR, WHEEL_RL, WHEEL_RR }

@export var paint := Color(0.55, 0.12, 0.08):
	set(value):
		paint = value
		_apply_paint()

## Body style (CarBodyBuilder.Style), which also sets what the car weighs
## (CarSpecs), or -1 to keep the scene's meshes.
@export var body_style := -1
## Number painted on the doors and roof.
@export var number := 0
## Add engine, tyre and crash sounds.
@export var audio_enabled := true
## Tow truck body (CarBodyBuilder.build_pickup) instead of a derby car.
@export var truck_body := false

## Show dents and smoke even when the damage simulation is off (network
## clients, where the host simulates damage and replicates it).
var show_damage := false

var _wheels: Array[Node3D] = []
var _damage_visuals: Node
## 0 (clean) to 1 (caked), shown by the paint and tyre shaders.
var dirt := 0.2
var _grime_timer := 0.0


func _ready() -> void:
	add_to_group(TrackWear.GROUP)
	for path in WHEEL_NODES:
		_wheels.append(get_node(path) as Node3D)
	if body_style >= 0:
		CarSpecs.apply(self, body_style)
		CarBodyBuilder.build(self, body_style, number, hash(name) ^ number)
	elif truck_body:
		CarBodyBuilder.build_pickup(self, hash(name))
	var rng := RandomNumberGenerator.new()
	rng.seed = hash(name) ^ number
	dirt = rng.randf_range(0.1, 0.35)
	CarBodyBuilder.dress_wheels(self, RIM_TONES[rng.randi_range(0, RIM_TONES.size() - 1)])
	if audio_enabled:
		var audio := CarAudio.new()
		audio.name = "Audio"
		audio.engine_sound = CarAudio.voice_for(body_style, truck_body, hash(name) ^ number)
		add_child(audio)
	var effects := CarEffects.new()
	effects.name = "Effects"
	add_child(effects)
	if Settings.headlights():
		var lights := CarLights.new()
		lights.name = "Lights"
		add_child(lights)
	if damage_enabled or show_damage:
		_damage_visuals = DAMAGE_VISUALS.new()
		_damage_visuals.name = "DamageVisuals"
		add_child(_damage_visuals)
		var loose := LooseParts.new()
		loose.name = "LooseParts"
		add_child(loose)
	# Wheels roll over fallen bumpers instead of climbing them.
	wheel_collision_mask &= ~LooseParts.DEBRIS_LAYER
	_apply_paint()


func _process(delta: float) -> void:
	var bent := damage_enabled or show_damage
	for i in _wheels.size():
		var xf := get_wheel_transform(i)
		if bent:
			xf = _bend_wheel(xf, i)
		_wheels[i].transform = xf
	_update_grime(delta)


## A hammered wheel sits crooked: the top leans in (bent suspension) and a
## front wheel toes out. Purely visual; grip loss lives in the simulation.
func _bend_wheel(xf: Transform3D, index: int) -> Transform3D:
	var wear := 1.0 - clampf(get_zone_health(Zone.WHEEL_FL + index) / 100.0, 0.0, 1.0)
	if wear < 0.15:
		return xf
	var side := -1.0 if xf.origin.x < 0.0 else 1.0
	var camber := Basis(Vector3.BACK, side * wear * 0.16)
	var toe := Basis(Vector3.UP, side * wear * 0.08) if index < 2 else Basis.IDENTITY
	return Transform3D(toe * camber * xf.basis, xf.origin)


## Puts the car upright at `xform` (raised slightly) and clears all motion.
func respawn(xform: Transform3D) -> void:
	var target := xform
	target.origin += Vector3.UP * 1.0
	PhysicsServer3D.body_set_state(get_rid(), PhysicsServer3D.BODY_STATE_TRANSFORM, target)
	PhysicsServer3D.body_set_state(get_rid(), PhysicsServer3D.BODY_STATE_LINEAR_VELOCITY, Vector3.ZERO)
	PhysicsServer3D.body_set_state(get_rid(), PhysicsServer3D.BODY_STATE_ANGULAR_VELOCITY, Vector3.ZERO)
	reset_dynamics()
	reset_physics_interpolation()


func _apply_paint() -> void:
	var body := get_node_or_null("Body") as MeshInstance3D
	if body == null:
		return
	# One shared paint shader; this car's colour and grime are per instance.
	# Built bodies are seen from inside too, once panels come off.
	var mat := CarBodyBuilder.panel_material() if body_style >= 0 else CarBodyBuilder.paint_material()
	body.material_override = mat
	body.set_instance_shader_parameter("paint", paint)
	# Built bodies have a painted cabin with open windows, seen from both sides.
	var cabin := get_node_or_null("Cabin") as MeshInstance3D
	if cabin != null and (body_style >= 0 or truck_body):
		cabin.material_override = CarBodyBuilder.panel_material()
		cabin.set_surface_override_material(0, null)
		cabin.set_instance_shader_parameter("paint", paint)
	for lid in CarBodyBuilder.panels_of(self):
		lid.material_override = CarBodyBuilder.panel_material()
		lid.set_instance_shader_parameter("paint", paint)
		lid.set_instance_shader_parameter("tear_zone", Vector2(99.0, -99.0))
	for trim in find_children("PaintTrim", "MeshInstance3D", true, false):
		(trim as MeshInstance3D).set_instance_shader_parameter("paint", paint)
	for panel in find_children("BedPanel*", "MeshInstance3D", true, false):
		(panel as MeshInstance3D).set_instance_shader_parameter("paint", paint)
	if _damage_visuals != null:
		_damage_visuals.set_base_paint(paint)


## Mud builds up as the car runs on the clay, from a lightly dusty start.
func _update_grime(delta: float) -> void:
	var speed := absf(get_forward_speed())
	if speed < 1.0:
		return
	var rate: float = MUD_RATE.get(get_wheel_surface(0), 0.0) if is_wheel_in_contact(0) else 0.0
	dirt = minf(dirt + speed * delta * DIRT_PER_METRE * rate, 1.0)
	_grime_timer -= delta
	if _grime_timer > 0.0:
		return
	_grime_timer = 0.5
	for path in ["Body", "Cabin", "Details/PaintTrim"]:
		var mesh := get_node_or_null(path) as MeshInstance3D
		if mesh != null:
			mesh.set_instance_shader_parameter("dirt_amount", dirt * (0.5 if path == "Cabin" else 1.0))
	for panel in CarBodyBuilder.panels_of(self):
		panel.set_instance_shader_parameter("dirt_amount", dirt)
	for wheel in CarBodyBuilder.WHEEL_NAMES:
		var tire := get_node_or_null("Wheels/%s/Tire" % wheel) as MeshInstance3D
		if tire != null:
			tire.set_instance_shader_parameter("dirt_amount", 0.3 + dirt * 0.7)
