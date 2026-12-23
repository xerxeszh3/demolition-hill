# SPDX-License-Identifier: GPL-3.0-or-later
# Procedural greybox dirt oval: two straights joined by semicircular turns,
# in clay or asphalt, concrete walls inside and out, and a racing line (Path3D) for lap progress
# and, later, the truck's route. Rebuilt on load, never saved into the scene.
@tool
class_name OvalTrack
extends Node3D

const SURFACE_PACKED_DIRT := 1  # the groomed racing surface
const SURFACE_CONCRETE := 4
const WALL_SEGMENT_LENGTH := 3.0
## How far the walls reach below the ground, so a tilted one leaves no gap.
const WALL_FOOT := 0.3
## The banking rises over this much of the straight before a turn and this
## much of the turn itself (and falls the same way on the way out).
const BANK_LEAD_IN := 30.0
const BANK_IN_TURN := 20.0
## The earth behind the outer wall falls away at 1 in this.
const EMBANKMENT_RUN := 1.4
const SURFACE_STEP := 1.0  # metres along the lap per row of the surface mesh
const SURFACE_COLUMNS := 6

## Same order as dh::vehicle::Paving.
enum Paving { DIRT, PAVED, SNOW }
const PAVING_NAMES := ["Dirt", "Paved", "Snow"]
## Grip against clay, which is what callers plan for.
const PAVING_GRIP := [1.0, 1.18, 0.63]
## How much of `bank_angle` each gets: a rear-wheel-drive car that has nosed
## into the inner wall has to be able to back up the slope again.
const PAVING_BANK := [1.0, 1.0, 0.6]

@export var paving := Paving.DIRT:
	set(v):
		paving = v
		_queue_rebuild()

@export var straight_length := 100.0:
	set(v):
		straight_length = v
		_queue_rebuild()
@export var turn_radius := 32.0:
	set(v):
		turn_radius = v
		_queue_rebuild()
@export var track_width := 18.0:
	set(v):
		track_width = v
		_queue_rebuild()
## Slope of the turns, degrees: the inside edge stays at ground level and the
## outside rises. 0 = a flat oval. The straights are flat.
@export_range(0.0, 30.0) var bank_angle := 10.0:
	set(v):
		bank_angle = v
		_queue_rebuild()
@export var wall_height := 1.1
@export var wall_thickness := 0.7

var racing_line: Path3D
## Tyre marks painted into a texture the track shader reads.
var wear: TrackWear
var _rebuild_pending := false


func _ready() -> void:
	_rebuild()


## Length of the centreline, metres.
func lap_length() -> float:
	return 2.0 * straight_length + TAU * turn_radius


## Point on the track at `distance` metres from the start line, offset
## sideways by `lateral` metres (positive = outside of the oval; measured on
## the map, not up the slope).
func point_at(distance: float, lateral := 0.0) -> Vector3:
	var at := _flat_point_at(distance, lateral)
	at.y = height_at(distance, lateral)
	return at


func _flat_point_at(distance: float, lateral: float) -> Vector3:
	var d := fposmod(distance, lap_length())
	var half := straight_length * 0.5
	var r := turn_radius + lateral
	# Segment 1: right-hand straight, heading -Z.
	if d < straight_length:
		return Vector3(turn_radius + lateral, 0.0, half - d)
	d -= straight_length
	# Segment 2: far turn around (0, 0, -half).
	var turn := PI * turn_radius
	if d < turn:
		var a := d / turn_radius
		return Vector3(cos(a) * r, 0.0, -half - sin(a) * r)
	d -= turn
	# Segment 3: left-hand straight, heading +Z.
	if d < straight_length:
		return Vector3(-turn_radius - lateral, 0.0, -half + d)
	d -= straight_length
	# Segment 4: near turn around (0, 0, +half).
	var b := d / turn_radius
	return Vector3(-cos(b) * r, 0.0, half + sin(b) * r)


## Slope across the track at `distance`: metres up per metre outward.
func bank_slope(distance: float) -> float:
	if banking() <= 0.0:
		return 0.0
	# Both halves of the lap are the same: a straight, then a turn.
	var turn := PI * turn_radius
	var d := fposmod(distance, straight_length + turn)
	var into_turn := -minf(d, straight_length - d) if d < straight_length else minf(d - straight_length, straight_length + turn - d)
	var lead_in := minf(BANK_LEAD_IN, straight_length * 0.4)
	var in_turn := minf(BANK_IN_TURN, turn * 0.25)
	var t := clampf((into_turn + lead_in) / (lead_in + in_turn), 0.0, 1.0)
	return tan(deg_to_rad(banking())) * (0.5 - 0.5 * cos(PI * t))


## Height of the ground above the infield.
func height_at(distance: float, lateral := 0.0) -> float:
	var inner := -track_width * 0.5
	if lateral <= inner:
		return 0.0
	var slope := bank_slope(distance)
	if slope <= 0.0:
		return 0.0
	var crest := _crest()
	if lateral <= crest:
		return slope * (lateral - inner)
	return maxf(slope * (crest - inner) - (lateral - crest) / EMBANKMENT_RUN, 0.0)


## Slope of the turns on this surface, degrees.
func banking() -> float:
	return bank_angle * PAVING_BANK[paving]


## Lateral position where the slope ends, just behind the outer wall.
func _crest() -> float:
	return track_width * 0.5 + wall_thickness + 0.2


## Inverse of point_at for a point in this node's space: Vector2(distance
## along the lap, lateral offset from the centreline).
func track_coords(local_pos: Vector3) -> Vector2:
	var half := straight_length * 0.5
	var x := local_pos.x
	var z := local_pos.z
	if absf(z) <= half:
		if x >= 0.0:
			return Vector2(half - z, x - turn_radius)
		return Vector2(straight_length + PI * turn_radius + (z + half), -x - turn_radius)
	if z < -half:
		var a := atan2(-(z + half), x)
		return Vector2(straight_length + a * turn_radius, Vector2(x, z + half).length() - turn_radius)
	var b := atan2(z - half, -x)
	return Vector2(2.0 * straight_length + PI * turn_radius + b * turn_radius, Vector2(x, z - half).length() - turn_radius)


## Distance along the track from `distance` to the start of the next turn
## (0 if already in a turn).
func distance_to_turn(distance: float) -> float:
	var d := fposmod(distance, lap_length())
	var turn := PI * turn_radius
	var segment_starts := [0.0, straight_length, straight_length + turn, 2.0 * straight_length + turn]
	if d < segment_starts[1]:
		return segment_starts[1] - d
	if d < segment_starts[2]:
		return 0.0
	if d < segment_starts[3]:
		return segment_starts[3] - d
	return 0.0


## Fastest sensible speed at `distance`: the turn's grip limit, plus whatever
## can still be braked away before the next turn.
func corner_speed_limit(distance: float, lateral := 0.0, grip := 0.6, braking := 5.0) -> float:
	grip *= PAVING_GRIP[paving]
	braking *= PAVING_GRIP[paving]
	# The slope carries part of the load: least where the turn starts and ends.
	var to_turn := distance_to_turn(distance)
	var slope := bank_slope(distance + to_turn)
	var carried := (grip + slope) / maxf(1.0 - grip * slope, 0.2)
	var turn_speed := sqrt(carried * 9.81 * maxf(turn_radius + lateral, 5.0))
	return sqrt(turn_speed * turn_speed + 2.0 * braking * to_turn)


## Transform on the ground facing the direction of travel, tilted with the
## slope: +X runs up it to the outside, +Y out of the ground.
func transform_at(distance: float, lateral := 0.0) -> Transform3D:
	var here := point_at(distance, lateral)
	var back := (here - point_at(distance + 0.5, lateral)).normalized()
	var flat := level_transform_at(distance, lateral)
	var on_slope := absf(lateral) <= _crest()
	var outward := flat.basis.x + (Vector3.UP * bank_slope(distance) if on_slope else Vector3.ZERO)
	var up := back.cross(outward).normalized()
	return Transform3D(Basis(up.cross(back), up, back), here)


## The same without any tilt, at the infield's level.
func level_transform_at(distance: float, lateral := 0.0) -> Transform3D:
	var here := _flat_point_at(distance, lateral)
	var ahead := _flat_point_at(distance + 0.5, lateral)
	return Transform3D.IDENTITY.looking_at(ahead - here, Vector3.UP).translated(here)


## Point `height` metres straight out of the ground (so along a tilted wall).
func raised(distance: float, lateral: float, height: float) -> Vector3:
	var xform := transform_at(distance, lateral)
	return xform.origin + xform.basis.y * height


## Fraction of a lap (0..1) for the point on the track closest to `world_pos`.
func lap_fraction(world_pos: Vector3) -> float:
	# Exact, and far cheaper than searching the racing line's curve: this is
	# asked for every car several times a physics step.
	return clampf(track_coords(to_local(world_pos)).x / lap_length(), 0.0, 1.0)


func _queue_rebuild() -> void:
	if not is_inside_tree() or _rebuild_pending:
		return
	_rebuild_pending = true
	_rebuild.call_deferred()


func _rebuild() -> void:
	_rebuild_pending = false
	for child in get_children():
		child.free()
	wear = TrackWear.new()
	wear.name = "Wear"
	wear.track = self
	add_child(wear)
	_build_ground()
	_build_track_surface()
	_build_walls(track_width * 0.5 + wall_thickness * 0.5, "OuterWall")
	_build_walls(-track_width * 0.5 - wall_thickness * 0.5, "InnerWall")
	_build_racing_line()
	var details := TrackDetails.new()
	details.name = "Details"
	add_child(details)
	details.build(self)


func _build_ground() -> void:
	var body := StaticBody3D.new()
	body.name = "Ground"
	body.set_meta("dh_surface", SURFACE_PACKED_DIRT)
	body.set_meta("dh_ground_map", TrackGround.build(self))
	var shape := BoxShape3D.new()
	shape.size = Vector3(600.0, 2.0, 600.0)
	var collider := CollisionShape3D.new()
	collider.shape = shape
	collider.position.y = -1.0
	body.add_child(collider)
	if banking() > 0.0:
		_build_banking(body)
	# The visible ground runs on well past the collider so it meets the sky's
	# horizon in the fog instead of ending at an edge.
	var mesh := PlaneMesh.new()
	mesh.size = Vector2(3000.0, 3000.0)
	var visual := MeshInstance3D.new()
	visual.mesh = mesh
	visual.material_override = _open_ground()
	body.add_child(visual)
	add_child(body)


## What lies outside the oval, and on the back of the banking.
func _open_ground() -> ShaderMaterial:
	return SurfaceMaterials.snow_ground() if paving == Paving.SNOW else SurfaceMaterials.fairground()


## The slopes themselves, on top of the flat ground: the turns as something to
## drive on, and the bare earth behind the outer wall.
func _build_banking(body: StaticBody3D) -> void:
	var half := track_width * 0.5
	var laterals: Array[float] = []
	for i in SURFACE_COLUMNS + 1:
		laterals.append(lerpf(-half, half, float(i) / SURFACE_COLUMNS))
	laterals.append(_crest())
	var most := tan(deg_to_rad(banking())) * (_crest() + half)
	var foot := _crest() + most * EMBANKMENT_RUN
	var faces := PackedVector3Array()
	var earth := SurfaceTool.new()
	earth.begin(Mesh.PRIMITIVE_TRIANGLES)
	var steps := int(lap_length() / SURFACE_STEP)
	for i in steps:
		var d0 := lap_length() * i / steps
		var d1 := lap_length() * (i + 1) / steps
		if bank_slope(d0) <= 0.0 and bank_slope(d1) <= 0.0:
			continue
		for k in laterals.size() - 1:
			_quad(faces, point_at(d0, laterals[k]), point_at(d0, laterals[k + 1]), point_at(d1, laterals[k]), point_at(d1, laterals[k + 1]))
		# To the foot of the slope, which comes in as the turn flattens out.
		var bank := PackedVector3Array()
		var top0 := point_at(d0, _crest())
		var top1 := point_at(d1, _crest())
		var foot0 := _flat_point_at(d0, _crest() + top0.y * EMBANKMENT_RUN)
		var foot1 := _flat_point_at(d1, _crest() + top1.y * EMBANKMENT_RUN)
		_quad(bank, top0, foot0, top1, foot1)
		faces.append_array(bank)
		# Bare earth shows behind the wall as well.
		_quad(bank, point_at(d0, half), top0, point_at(d1, half), top1)
		for vertex in bank:
			earth.set_uv(Vector2(vertex.x, vertex.z))
			earth.add_vertex(vertex)
	var shape := ConcavePolygonShape3D.new()
	shape.set_faces(faces)
	var collider := CollisionShape3D.new()
	collider.name = "Banking"
	collider.shape = shape
	body.add_child(collider)
	earth.generate_normals()
	earth.generate_tangents()
	var visual := MeshInstance3D.new()
	visual.name = "Embankment"
	visual.mesh = earth.commit()
	visual.material_override = _open_ground()
	body.add_child(visual)


## Two triangles facing up from inner and outer points at the start (a, b) and
## end (c, d) of a stretch. Clockwise seen from above: Godot's front faces.
static func _quad(into: PackedVector3Array, a: Vector3, b: Vector3, c: Vector3, d: Vector3) -> void:
	for corner in [a, c, b, b, c, d]:
		into.append(corner)


func _build_track_surface() -> void:
	# UV.x runs across the track (0 inner, 1 outer) and UV.y along the lap
	# (0-1), which the dirt shader and the tyre-wear map use. The same grid as
	# the collision, a centimetre up.
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var steps := int(lap_length() / SURFACE_STEP)
	var half := track_width * 0.5
	for i in steps + 1:
		var f := float(i) / steps
		for k in SURFACE_COLUMNS + 1:
			var u := float(k) / SURFACE_COLUMNS
			var lateral := lerpf(-half, half, u)
			var xform := transform_at(lap_length() * f, lateral)
			st.set_normal(xform.basis.y)
			st.set_uv(Vector2(u, f))
			st.add_vertex(xform.origin + Vector3.UP * 0.01)
	for i in steps:
		for k in SURFACE_COLUMNS:
			var a := i * (SURFACE_COLUMNS + 1) + k
			var c := a + SURFACE_COLUMNS + 1
			for index in [a, c, a + 1, a + 1, c, c + 1]:
				st.add_index(index)
	st.generate_tangents()
	var visual := MeshInstance3D.new()
	visual.name = "TrackSurface"
	visual.mesh = st.commit()
	var material: ShaderMaterial
	match paving:
		Paving.PAVED: material = SurfaceMaterials.asphalt(wear.texture())
		Paving.SNOW: material = SurfaceMaterials.snow_track(wear.texture())
		_: material = SurfaceMaterials.track(wear.texture())
	material.set_shader_parameter("lap_length", lap_length())
	material.set_shader_parameter("track_width", track_width)
	visual.material_override = material
	add_child(visual)


func _build_walls(lateral: float, wall_name: String) -> void:
	var body := StaticBody3D.new()
	body.name = wall_name
	body.set_meta("dh_surface", SURFACE_CONCRETE)
	var physics := PhysicsMaterial.new()
	physics.friction = 0.25
	physics.bounce = 0.15
	body.physics_material_override = physics

	var radius := absf(turn_radius + lateral)
	var length := lap_length() if is_zero_approx(lateral) else 2.0 * straight_length + TAU * radius
	var count := int(ceil(length / WALL_SEGMENT_LENGTH))
	var box := BoxMesh.new()
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.mesh = box
	multimesh.instance_count = count
	# Square to the ground, so it leans in with the banking.
	var tall := wall_height + WALL_FOOT
	box.size = Vector3(wall_thickness, tall, 1.0)

	for i in count:
		# Walk the centreline so segment ends line up with the wall's own path.
		var d0 := lap_length() * i / count
		var d1 := lap_length() * (i + 1) / count
		var p0 := raised(d0, lateral, (wall_height - WALL_FOOT) * 0.5)
		var p1 := raised(d1, lateral, (wall_height - WALL_FOOT) * 0.5)
		var seg_len := p0.distance_to(p1) + 0.15
		var up := transform_at((d0 + d1) * 0.5, lateral).basis.y
		var xform := Transform3D(Basis.looking_at(p1 - p0, up), (p0 + p1) * 0.5)

		var shape := BoxShape3D.new()
		shape.size = Vector3(wall_thickness, tall, seg_len)
		var collider := CollisionShape3D.new()
		collider.shape = shape
		collider.transform = xform
		body.add_child(collider)
		multimesh.set_instance_transform(i, xform.scaled_local(Vector3(1.0, 1.0, seg_len)))

	var visual := MultiMeshInstance3D.new()
	visual.multimesh = multimesh
	var material := SurfaceMaterials.wall(paving == Paving.SNOW)
	material.set_shader_parameter("ground_offset", (wall_height - WALL_FOOT) * 0.5)
	visual.material_override = material
	body.add_child(visual)
	add_child(body)


func _build_racing_line() -> void:
	racing_line = Path3D.new()
	racing_line.name = "RacingLine"
	var curve := Curve3D.new()
	curve.bake_interval = 0.5
	var steps := int(lap_length() / 2.0)
	for i in steps + 1:  # repeat the first point to close the loop
		curve.add_point(point_at(lap_length() * i / steps))
	racing_line.curve = curve
	add_child(racing_line)
