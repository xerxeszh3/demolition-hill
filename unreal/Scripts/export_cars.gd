# SPDX-License-Identifier: GPL-3.0-or-later
# Writes the Godot game's car bodies out for Unreal, one GLB for each style and
# one for the wheel. What the Godot shaders cut away as they draw (windows and
# wheel arches) is cut out of the mesh here, and each kind of surface gets a
# material slot of its own. Vertex colours carry the tints.
#
#   godot --headless --path game --script ../unreal/Scripts/export_cars.gd -- "$PWD/unreal/Art"
#
# Add a name (Sedan, Van...) at the end for just that one; the wheel comes with
# the sedan.
extends SceneTree

const NAMES := ["Sedan", "Coupe", "Wagon", "Hatch", "Van", "Muscle"]
const SLOTS := ["Paint", "Primer", "Rust", "Chrome", "Trim", "Lamps", "Cab", "Tyre", "Rim"]
const FINEST := 0.012  # metres; edges being cut are split down to this

var _out := ""


func _initialize() -> void:
	_out = OS.get_cmdline_user_args()[0]
	_run.call_deferred()


func _run() -> void:
	var args := OS.get_cmdline_user_args()
	var only := args[1] if args.size() > 1 else ""
	for style in NAMES.size():
		if only != "" and only != NAMES[style]:
			continue
		var car = load("res://scenes/vehicles/sedan.tscn").instantiate()
		car.audio_enabled = false
		car.body_style = style
		car.name = "Car%d" % style
		root.add_child(car)
		for i in 3:
			await physics_frame
		var tools := {}
		for mesh in car.find_children("*", "MeshInstance3D", true, false):
			if mesh.is_visible_in_tree() and mesh.mesh != null and not car.get_node("Wheels").is_ancestor_of(mesh):
				_take(tools, mesh, car.global_transform.affine_inverse() * mesh.global_transform)
		_write(NAMES[style], tools)
		if style == 0:
			var wheel := {}
			_take(wheel, car.get_node("Wheels/FL/Tire"), Transform3D.IDENTITY)
			_write("Wheel", wheel)
		car.free()
	quit()


func _take(tools: Dictionary, node: MeshInstance3D, xform: Transform3D) -> void:
	for surface in node.mesh.get_surface_count():
		var flat := ArrayMesh.new()
		flat.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, node.mesh.surface_get_arrays(surface))
		var arrays := flat.surface_get_arrays(0)
		var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
		var uvs = arrays[Mesh.ARRAY_TEX_UV]
		var colors = arrays[Mesh.ARRAY_COLOR]
		var index = arrays[Mesh.ARRAY_INDEX]
		var count: int = index.size() if index != null and index.size() > 0 else points.size()
		var skin := _skin(node, surface)
		for t in range(0, count, 3):
			var corners := []
			for k in 3:
				var i: int = index[t + k] if index != null and index.size() > 0 else t + k
				corners.append([points[i], normals[i], uvs[i] if uvs != null else Vector2.ZERO, colors[i] if colors != null else Color.WHITE])
			for piece in _panels(node, corners) if skin == "Paint" else [corners]:
				_cut(tools, node, skin, piece, xform)


## A triangle split along the seams between panels, so that each piece has one
## kind of surface (see _panel_kind).
func _panels(node: MeshInstance3D, corners: Array) -> Array:
	var seams: Vector4 = _param(node, "seams", Vector4.ONE * 99.0)
	if seams.w > 90.0:
		return [corners]
	var seams2: Vector4 = _param(node, "seams2", Vector4(99.0, -9.0, 0.0, 0.0))
	var arches: Vector4 = _param(node, "arches", Vector4.ZERO)
	var pieces := [corners]
	for at in [arches.x - arches.w - 0.17, seams.x, seams.y, seams.z, seams.w]:
		pieces = _split(pieces, Vector3.AXIS_Z, at)
	for at in [-seams2.w, seams2.w]:
		pieces = _split(pieces, Vector3.AXIS_X, at)
	return pieces


func _split(triangles: Array, axis: int, at: float) -> Array:
	var pieces := []
	for corners in triangles:
		var low := []
		var high := []
		for k in 3:
			var a: Array = corners[k]
			var b: Array = corners[(k + 1) % 3]
			var fa: float = a[0][axis] - at
			var fb: float = b[0][axis] - at
			if fa <= 0.0:
				low.append(a)
			if fa >= 0.0:
				high.append(a)
			if fa * fb < 0.0:
				var m := _between(a, b, fa / (fa - fb))
				low.append(m)
				high.append(m)
		for side in [low, high]:
			for k in range(2, side.size()):
				pieces.append([side[0], side[k - 1], side[k]])
	return pieces


## What a mesh is made of, by the shader that draws it.
func _skin(node: MeshInstance3D, surface: int) -> String:
	var material := node.get_active_material(surface)
	if material is ShaderMaterial:
		var shader: String = material.shader.resource_path.get_file()
		if shader.begins_with("car_tire"):
			return "Tyre"
		if shader.begins_with("car_lamp"):
			return "Lamps"
		if shader.begins_with("car_interior"):
			return "Cab"
		return "Paint"
	return "Chrome" if "Chrome" in str(node.name) else "Trim"


func _param(node: MeshInstance3D, name: String, fallback: Variant) -> Variant:
	var value = node.get_instance_shader_parameter(name)
	return fallback if value == null else value


## Metres of metal left at a point: below zero the shader cuts it away.
func _left(node: MeshInstance3D, p: Vector3, n: Vector3, color: Color) -> float:
	var left := 1.0
	var arches: Vector4 = _param(node, "arches", Vector4.ZERO)
	if arches.w > 0.0 and (absf(p.x) > 0.5 or (absf(n.x) > 0.35 and color.a > 0.1)):
		var bite := arches.w * (1.0 if color.a > 0.1 else 0.985)
		left = minf(Vector2(p.z - arches.x, p.y - arches.z).length(), Vector2(p.z - arches.y, p.y - arches.z).length()) - bite
	var dims: Vector4 = _param(node, "cabin_dims", Vector4.ZERO)
	if dims.x <= 0.0:
		return left
	if n.y < -0.6 and p.y < -dims.y * 0.45:
		return -1.0
	var shape: Vector2 = _param(node, "cabin_shape", Vector2(0.88, 0.16))
	var panel: Vector4 = _param(node, "panel", Vector4.ZERO)
	var top := p.y / dims.y + 0.5
	var mid := (top - 0.5) * dims.y
	if absf(n.x) > 0.5:
		var front := -dims.x * 0.5 + dims.z * top
		var length := dims.x * 0.5 - dims.w * top - front
		var along := p.z - front
		var cuts := [0.0, minf(panel.x, panel.y), maxf(panel.x, panel.y), 1.0]
		var from := 0.0
		for i in range(1, 4):
			if cuts[i] > 1.5:
				continue
			var a: float = from * length + (0.075 if from < 0.01 else 0.032)
			var b: float = cuts[i] * length - (0.085 if cuts[i] > 0.99 else 0.032)
			if b - a > 0.1:
				var half := Vector2((b - a) * 0.5, dims.y * 0.355)
				left = minf(left, _rounded_box(Vector2(along - (a + b) * 0.5, mid), half, minf(0.055, half.x * 0.4)))
			from = cuts[i]
	elif absf(n.y) <= 0.93:
		left = minf(left, _rounded_box(Vector2(p.x, mid), Vector2(shape.x * (1.0 - shape.y * top) - 0.085, dims.y * 0.37), 0.08))
	return left


func _rounded_box(at: Vector2, half: Vector2, radius: float) -> float:
	var q := at.abs() - half + Vector2.ONE * radius
	return q.max(Vector2.ZERO).length() + minf(maxf(q.x, q.y), 0.0) - radius


## Keeps the part of a triangle the shader would draw.
func _cut(tools: Dictionary, node: MeshInstance3D, skin: String, corners: Array, xform: Transform3D) -> void:
	if skin != "Paint":
		_emit(tools, node, skin, corners, xform)
		return
	# One facing for the whole triangle, or its corners could disagree on
	# which window they belong to.
	var facing: Vector3 = (corners[0][1] + corners[1][1] + corners[2][1]).normalized()
	var left := []
	for c in corners:
		left.append(_left(node, c[0], facing, c[3]))
	var longest := 0
	var length := 0.0
	for k in 3:
		var edge: float = corners[k][0].distance_to(corners[(k + 1) % 3][0])
		if edge > length:
			length = edge
			longest = k
	# Nowhere near a cut: the field can't change faster than distance.
	if left.min() > length:
		_emit(tools, node, skin, corners, xform)
		return
	if left.max() < -length:
		return
	if length > FINEST * 2.0:
		var a: Array = corners[longest]
		var b: Array = corners[(longest + 1) % 3]
		var c: Array = corners[(longest + 2) % 3]
		var m := _between(a, b, 0.5)
		_cut(tools, node, skin, [a, m, c], xform)
		_cut(tools, node, skin, [m, b, c], xform)
		return
	var kept := []
	for k in 3:
		var a: Array = corners[k]
		var b: Array = corners[(k + 1) % 3]
		var fa: float = left[k]
		var fb: float = left[(k + 1) % 3]
		if fa >= 0.0:
			kept.append(a)
		if (fa >= 0.0) != (fb >= 0.0):
			kept.append(_between(a, b, fa / (fa - fb)))
	for k in range(2, kept.size()):
		_emit(tools, node, skin, [kept[0], kept[k - 1], kept[k]], xform)


func _between(a: Array, b: Array, t: float) -> Array:
	return [a[0].lerp(b[0], t), a[1].lerp(b[1], t).normalized(), a[2].lerp(b[2], t), a[3].lerp(b[3], t)]


func _emit(tools: Dictionary, node: MeshInstance3D, skin: String, corners: Array, xform: Transform3D) -> void:
	var slot := skin
	var middle: Vector3 = (corners[0][0] + corners[1][0] + corners[2][0]) / 3.0
	var facing: Vector3 = (corners[0][1] + corners[1][1] + corners[2][1]).normalized()
	var tint := Color.WHITE
	if skin == "Tyre" and corners[0][3].a > 0.5:
		slot = "Rim"
	elif skin == "Paint":
		var code: float = (corners[0][3].a + corners[1][3].a + corners[2][3].a) / 3.0
		if _param(node, "cabin_dims", Vector4.ZERO).x > 0.0:
			code = 1.0  # the shader paints all of a cabin but its openings, which are cut out by now
		elif code < 0.15:
			return  # a window with no pane in it
		if code > 0.9 and _param(node, "seams", Vector4.ONE * 99.0).w < 90.0:
			tint = load("res://scripts/vehicle/car_body_builder.gd").PANEL_TINTS[_panel_kind(node, middle, facing)]
			code = tint.a
		slot = "Paint" if code > 0.85 else ("Primer" if code > 0.5 else "Rust")
	if not tools.has(slot):
		tools[slot] = SurfaceTool.new()
		tools[slot].begin(Mesh.PRIMITIVE_TRIANGLES)
	var into: SurfaceTool = tools[slot]
	for c in corners:
		var color: Color = c[3]
		if skin == "Paint":
			color = Color(minf(color.r * tint.r, 1.0), minf(color.g * tint.g, 1.0), minf(color.b * tint.b, 1.0))
		into.set_color(color)
		into.set_uv(c[2])
		into.set_normal((xform.basis * c[1]).normalized())
		into.add_vertex(xform * c[0])


## The shader's panel_kind().
func _panel_kind(node: MeshInstance3D, p: Vector3, n: Vector3) -> int:
	var seams: Vector4 = _param(node, "seams", Vector4.ONE * 99.0)
	var seams2: Vector4 = _param(node, "seams2", Vector4(99.0, -9.0, 0.0, 0.0))
	var arches: Vector4 = _param(node, "arches", Vector4.ZERO)
	var panel: Vector4 = _param(node, "panel", Vector4.ZERO)
	var sides: Vector4 = _param(node, "side_panels", Vector4.ZERO)
	if n.y > 0.55 and absf(p.x) < seams2.w and p.z < seams.w:
		return int(panel.z)
	if p.z < arches.x - arches.w - 0.17:
		return int(sides.x)
	if p.z < seams.x:
		return int(sides.y)
	if p.z < (seams.y if seams.y < 90.0 else seams.z):
		return int(sides.z)
	return int(sides.w) if p.z < seams.z else int(panel.w)


func _write(name: String, tools: Dictionary) -> void:
	var mesh := ArrayMesh.new()
	var triangles := 0
	for slot in SLOTS:
		if not tools.has(slot):
			continue
		var material := StandardMaterial3D.new()
		material.resource_name = slot
		material.vertex_color_use_as_albedo = true
		tools[slot].index()
		tools[slot].generate_tangents()
		tools[slot].set_material(material)
		tools[slot].commit(mesh)
		triangles += mesh.surface_get_arrays(mesh.get_surface_count() - 1)[Mesh.ARRAY_INDEX].size() / 3
	mesh.resource_name = name
	var node := MeshInstance3D.new()
	node.name = name
	node.mesh = mesh
	var state := GLTFState.new()
	var document := GLTFDocument.new()
	document.append_from_scene(node, state)
	var error := document.write_to_filesystem(state, "%s/%s.glb" % [_out, name])
	print("%s: %d triangles in %d slots%s" % [name, triangles, mesh.get_surface_count(), "" if error == OK else ", NOT WRITTEN"])
	node.free()
