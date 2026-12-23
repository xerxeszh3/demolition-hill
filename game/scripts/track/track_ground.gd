# SPDX-License-Identifier: GPL-3.0-or-later
# Tells the physics where the grip is: the same packed groove, loose cushion
# and damp patches that shaders/track_dirt.gdshader draws, or the packed and
# deep snow and icy patches of shaders/track_snow.gdshader. Keep the numbers
# here in step with those shaders.
class_name TrackGround
extends RefCounted

const DAMP_COLUMNS := 36  # half a metre each
const DAMP_ROWS := 256  # about 1.6 m each
# From the shader, as fractions of the track's width.
const GROOVE_CENTER := 0.38
const GROOVE_WIDTH := 0.32
const GROOVE_PACKED := 0.55
const GROOVE_LOOSE := 1.05


static func build(track: OvalTrack) -> DHOvalGround:
	var width := track.track_width
	var ground := DHOvalGround.new()
	ground.set_shape(track.straight_length, track.turn_radius, width)
	ground.set_paving(track.paving)
	if track.paving == OvalTrack.Paving.PAVED:
		return ground
	ground.set_groove(
		(GROOVE_CENTER - 0.5) * width,
		GROOVE_PACKED * GROOVE_WIDTH * width,
		(GROOVE_LOOSE - GROOVE_PACKED) * GROOVE_WIDTH * width,
	)
	ground.set_damp_map(damp_map(width, track.lap_length()), DAMP_COLUMNS)
	return ground


## How wet the clay (or icy the snow) is, 0-1, inner wall to outer for each step along the lap.
static func damp_map(width: float, lap: float) -> PackedFloat32Array:
	var noise := SurfaceMaterials.macro_noise_image()
	var map := PackedFloat32Array()
	map.resize(DAMP_COLUMNS * DAMP_ROWS)
	for row in DAMP_ROWS:
		var along := (row + 0.5) / DAMP_ROWS * lap
		for column in DAMP_COLUMNS:
			var u := (column + 0.5) / DAMP_COLUMNS
			var patchy := _sample(noise, Vector2(u * width * 0.035, along * 0.012) + Vector2.ONE * 0.21)
			var cushion := smoothstep(0.82, 0.98, u) + (1.0 - smoothstep(0.0, 0.06, u)) * 0.6
			map[row * DAMP_COLUMNS + column] = smoothstep(0.56, 0.7, patchy) * (1.0 - cushion)
	return map


## Repeating bilinear lookup, like the shader's sampler.
static func _sample(image: Image, uv: Vector2) -> float:
	var size := image.get_size()
	var at := uv * Vector2(size) - Vector2.ONE * 0.5
	var cell := Vector2i(at.floor())
	var f := at - at.floor()
	var value := func(x: int, y: int) -> float:
		return image.get_pixel(posmod(cell.x + x, size.x), posmod(cell.y + y, size.y)).r
	return lerpf(lerpf(value.call(0, 0), value.call(1, 0), f.x), lerpf(value.call(0, 1), value.call(1, 1), f.x), f.y)
