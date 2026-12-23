# SPDX-License-Identifier: GPL-3.0-or-later
# Flatbed trailer: steel deck long enough for two cars end to end, a wooden
# ramp at the back, a tongue up front for the ball hitch, and unpowered tandem
# axles (DHVehicle with powered = false). Collision and visuals are built
# from the exported dimensions. Origin is the deck centre; forward is -Z.
class_name Trailer
extends DHVehicle

const SURFACE_STEEL := 5
const SURFACE_WOOD := 6
## A car counts as on the trailer with at least this many wheels on it.
const WHEELS_TO_COUNT := 2

@export var deck_length := 12.0
@export var deck_width := 3.0
@export var deck_thickness := 0.25
@export var ramp_length := 3.4   # horizontal run
@export var ramp_drop := 0.75    # deck top to ramp tail; leaves ~10 cm ground clearance fully loaded
@export var tongue_length := 2.0
@export var hitch_height := -0.25  # local y of the hitch ball

## Lifts the ramp's toe clear of banked ground; null leaves the ramp as built.
var track: OvalTrack

## The toe hangs this far off the ground at least, metres.
const TOE_CLEARANCE := 0.07
const RAMP_RAISE_LIMIT := 0.35  # rad
const RAMP_SPEED := 0.6  # rad/s
const RAMP_STEP := 0.004  # rad; moving a collider costs, so not for less

var _wheels: Array[Node3D] = []
var _ramp_raise := 0.0


func _ready() -> void:
	# Holding the brake on the deck keeps a car put even when the rig stops,
	# rather than engaging reverse and backing it down the ramp.
	set_meta("dh_no_reverse", true)
	_build_deck()
	_build_ramp()
	_build_tongue()
	_build_wheels()


func _process(_delta: float) -> void:
	for i in _wheels.size():
		_wheels[i].transform = get_wheel_transform(i)


func _physics_process(delta: float) -> void:
	if track == null:
		return
	var wanted := _ramp_raise_wanted()
	if absf(wanted - _ramp_raise) < RAMP_STEP:
		return
	_set_ramp_raise(move_toward(_ramp_raise, wanted, RAMP_SPEED * delta))


## The ramp is hinged where it meets the deck. The rig is 17 m long and a
## banked turn is a bowl: held stiff, the toe would dig in and lift the
## trailer off its wheels.
func _ramp_raise_wanted() -> float:
	var top := deck_top()
	var root_z := deck_length * 0.5
	var short := -INF  # how far the toe is under its clearance, as built
	for side: float in [-0.5, 0.5]:
		var toe := track.to_local(to_global(Vector3(side * (deck_width - 0.2), top - ramp_drop, root_z + ramp_length)))
		var at := track.track_coords(toe)
		short = maxf(short, track.height_at(at.x, at.y) + TOE_CLEARANCE - toe.y)
	return clampf(short / ramp_length, 0.0, RAMP_RAISE_LIMIT)


func _set_ramp_raise(angle: float) -> void:
	_ramp_raise = angle
	var hinge := Vector3(0.0, deck_top(), deck_length * 0.5)
	var turned := Basis(Vector3.RIGHT, -angle)
	var pose := Transform3D(turned, hinge - turned * hinge)
	($RampCollider as CollisionShape3D).transform = pose
	($Ramp as Node3D).transform = pose


## Puts the ramp straight where it belongs, for a trailer that was just placed.
func settle_ramp() -> void:
	if track != null:
		_set_ramp_raise(_ramp_raise_wanted())


## Local position of the hitch coupler at the front of the tongue.
func hitch_local() -> Vector3:
	return Vector3(0.0, hitch_height, -deck_length * 0.5 - tongue_length)


func deck_top() -> float:
	return deck_thickness * 0.5


## Whether a world point sits above the deck footprint (within roof height).
func is_over_deck(world_pos: Vector3) -> bool:
	var p := to_local(world_pos)
	return absf(p.x) <= deck_width * 0.5 and absf(p.z) <= deck_length * 0.5 \
		and p.y > deck_top() - 0.3 and p.y < deck_top() + 2.5


## The rules' physical test: enough wheels on this trailer and the car's
## centre over the deck (a car hanging off the side or on the ramp doesn't count).
func carries(car: DHVehicle) -> bool:
	var id := get_instance_id()
	var wheels_on := 0
	for i in 4:
		if car.get_wheel_collider_id(i) == id:
			wheels_on += 1
	return wheels_on >= WHEELS_TO_COUNT and is_over_deck(car.global_position)


func _build_deck() -> void:
	var size := Vector3(deck_width, deck_thickness, deck_length)
	_add_box("Deck", size, Transform3D.IDENTITY, SURFACE_STEEL, Color(0.25, 0.26, 0.28), 0.5)
	($Deck as MeshInstance3D).material_override = SurfaceMaterials.deck("diamondplate008c", 0.75, 0.9, 1.0)
	# Yellow edge stripes so the deck reads clearly from the chase camera.
	for side in [-1.0, 1.0]:
		var stripe := MeshInstance3D.new()
		var mesh := BoxMesh.new()
		mesh.size = Vector3(0.12, 0.02, deck_length)
		stripe.mesh = mesh
		stripe.position = Vector3(side * (deck_width * 0.5 - 0.06), deck_top() + 0.01, 0.0)
		stripe.material_override = _material(Color(0.95, 0.75, 0.1), 0.6)
		add_child(stripe)


func _build_ramp() -> void:
	# A wedge: full thickness where it meets the deck, a knife edge at the toe,
	# so a loaded (squatting) trailer never drags its ramp in the dirt.
	var half_w := (deck_width - 0.2) * 0.5
	var root_z := deck_length * 0.5
	var top := deck_top()
	var toe := Vector3(0.0, top - ramp_drop, root_z + ramp_length)
	var root_bottom := -deck_thickness * 0.5
	var points := PackedVector3Array()
	for x in [-half_w, half_w]:
		points.append(Vector3(x, top, root_z))          # top at the deck edge
		points.append(Vector3(x, root_bottom, root_z))  # underside at the deck edge
		points.append(Vector3(x, toe.y, toe.z))         # toe edge
	var shape := ConvexPolygonShape3D.new()
	shape.points = points
	var collider := CollisionShape3D.new()
	collider.name = "RampCollider"
	collider.shape = shape
	collider.set_meta("dh_surface", SURFACE_WOOD)
	add_child(collider)

	var mesh := ArrayMesh.new()
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var l := [points[0], points[1], points[2]]
	var r := [points[3], points[4], points[5]]
	var quads := [[l[0], r[0], r[2], l[2]], [l[1], l[2], r[2], r[1]], [l[0], l[1], r[1], r[0]]]
	for q in quads:
		for tri in [[q[0], q[1], q[2]], [q[0], q[2], q[3]]]:
			for v in tri:
				st.add_vertex(v)
	for tri in [[l[0], l[2], l[1]], [r[0], r[1], r[2]]]:
		for v in tri:
			st.add_vertex(v)
	st.generate_normals()
	st.commit(mesh)
	var visual := MeshInstance3D.new()
	visual.name = "Ramp"
	visual.mesh = mesh
	visual.material_override = SurfaceMaterials.pbr("planks023a", 0.0, 0.6).duplicate()
	visual.material_override.cull_mode = BaseMaterial3D.CULL_DISABLED
	add_child(visual)


func _build_tongue() -> void:
	var start := Vector3(0.0, -0.05, -deck_length * 0.5)
	var end := hitch_local()
	var along := (end - start).normalized()
	var basis := Basis(Vector3.RIGHT, along.cross(Vector3.RIGHT), along)
	var size := Vector3(0.25, 0.2, start.distance_to(end))
	_add_box("Tongue", size, Transform3D(basis, (start + end) * 0.5), SURFACE_STEEL, Color(0.2, 0.2, 0.22), 0.5)
	($Tongue as MeshInstance3D).material_override = SurfaceMaterials.pbr("rust009", 0.3, 1.5)


func _build_wheels() -> void:
	var root := Node3D.new()
	root.name = "Wheels"
	add_child(root)
	var tire := CylinderMesh.new()
	tire.top_radius = get_wheel_radius()
	tire.bottom_radius = get_wheel_radius()
	tire.height = 0.24
	for wheel_name in ["FL", "FR", "RL", "RR"]:
		var pivot := Node3D.new()
		pivot.name = wheel_name
		var mesh := MeshInstance3D.new()
		mesh.name = "Tire"
		mesh.mesh = tire
		mesh.rotation.z = PI * 0.5
		pivot.add_child(mesh)
		root.add_child(pivot)
		_wheels.append(pivot)
	CarBodyBuilder.dress_wheels(self, Color(0.55, 0.45, 0.1))


func _add_box(box_name: String, size: Vector3, xform: Transform3D, surface: int, color: Color, roughness: float) -> void:
	var shape := BoxShape3D.new()
	shape.size = size
	var collider := CollisionShape3D.new()
	collider.name = box_name + "Collider"
	collider.shape = shape
	collider.transform = xform
	collider.set_meta("dh_surface", surface)
	add_child(collider)
	var mesh := BoxMesh.new()
	mesh.size = size
	var visual := MeshInstance3D.new()
	visual.name = box_name
	visual.mesh = mesh
	visual.transform = xform
	visual.material_override = _material(color, roughness)
	add_child(visual)


static func _material(color: Color, roughness: float) -> StandardMaterial3D:
	var mat := StandardMaterial3D.new()
	mat.albedo_color = color
	mat.roughness = roughness
	return mat
