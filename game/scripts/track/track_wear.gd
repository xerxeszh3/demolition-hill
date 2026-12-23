# SPDX-License-Identifier: GPL-3.0-or-later
# Tyre marks that build up on the clay through a round. Each wheel on the
# track draws an additive line into a never-cleared SubViewport laid out in
# track space (x across the track, y along the lap), so the whole history
# costs one small texture and a handful of draw calls a frame.
#   R: rubbered-in, compacted line (every pass, more when sliding)
#   G: freshly scuffed dirt (slides and wheelspin)
class_name TrackWear
extends SubViewport

const SIZE := Vector2i(256, 4096)
const GROUP := "dh_cars"
const WHEELS := 4
## A tyre is ~0.22 m wide; the map is ~0.07 m a pixel across.
const TYRE_PIXELS := 3.0

var track: OvalTrack
var enabled := true
var _canvas: _WearCanvas
var _last := {}  # wheel key -> Vector2 map position


class _WearCanvas:
	extends Node2D
	var segments: Array = []  # [from, to, Color]

	func _draw() -> void:
		for s in segments:
			draw_line(s[0], s[1], s[2], TrackWear.TYRE_PIXELS)
		segments.clear()


func _init() -> void:
	size = SIZE
	disable_3d = true
	transparent_bg = true  # clears to black: no wear yet
	render_target_clear_mode = SubViewport.CLEAR_MODE_ONCE
	render_target_update_mode = SubViewport.UPDATE_ONCE
	_canvas = _WearCanvas.new()
	var additive := CanvasItemMaterial.new()
	additive.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
	_canvas.material = additive
	add_child(_canvas)


func texture() -> Texture2D:
	return get_texture()


## Map position (pixels) of a world point, or Vector2(-1, -1) off the track.
func map_position(world_pos: Vector3) -> Vector2:
	var coords := track.track_coords(track.to_local(world_pos))
	var across := (coords.y + track.track_width * 0.5) / track.track_width
	if across < 0.0 or across > 1.0:
		return Vector2(-1.0, -1.0)
	return Vector2(across * SIZE.x, fposmod(coords.x, track.lap_length()) / track.lap_length() * SIZE.y)


## Adds a mark between two map positions (exposed for tests).
func add_mark(from: Vector2, to: Vector2, rubber: float, scuff: float) -> void:
	_canvas.segments.append([from, to, Color(rubber, scuff, 0.0)])


const SAMPLE_INTERVAL := 1.0 / 30.0
var _sample_timer := 0.0


func _process(delta: float) -> void:
	if not enabled or track == null or Engine.is_editor_hint():
		return
	# Marks are segments between samples, so 30 Hz looks the same as every
	# frame at a fraction of the cost.
	_sample_timer -= delta
	if _sample_timer > 0.0:
		return
	_sample_timer += SAMPLE_INTERVAL
	if _sample_timer < 0.0:
		_sample_timer = 0.0
	for car in get_tree().get_nodes_in_group(GROUP):
		var vehicle := car as DHVehicle
		if vehicle == null:
			continue
		for wheel in WHEELS:
			_mark_wheel(vehicle, wheel)
	if not _canvas.segments.is_empty():
		_canvas.queue_redraw()
		render_target_update_mode = SubViewport.UPDATE_ONCE


func _mark_wheel(vehicle: DHVehicle, wheel: int) -> void:
	var key := vehicle.get_instance_id() * 8 + wheel
	var surface := vehicle.get_wheel_surface(wheel)
	if not vehicle.is_wheel_in_contact(wheel) or not (GroundSurface.is_soft(surface) or surface == GroundSurface.ASPHALT):
		_last.erase(key)
		return
	var here := map_position(vehicle.get_wheel_contact_point(wheel))
	if here.x < 0.0:
		_last.erase(key)
		return
	if not _last.has(key) or absf(here.y - _last[key].y) > SIZE.y * 0.5:
		_last[key] = here  # first contact, or wrapped across the start line
		return
	var previous: Vector2 = _last[key]
	if previous.distance_squared_to(here) < 1.0:
		return  # wait until the wheel has moved a pixel
	_last[key] = here
	var slip := vehicle.get_wheel_slip(wheel)
	var sliding := clampf(absf(slip.x) * 0.6 + absf(slip.y) * 1.5, 0.0, 1.0)
	if surface == GroundSurface.ASPHALT:
		# Rolling tyres leave next to nothing on tarmac; sliding ones, black lines.
		sliding = smoothstep(0.22, 0.8, sliding)
		add_mark(previous, here, 0.003 + sliding * 0.05, sliding * 0.45)
		return
	add_mark(previous, here, 0.012 + sliding * 0.08, sliding * 0.25)
