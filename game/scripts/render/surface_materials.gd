# SPDX-License-Identifier: GPL-3.0-or-later
# Photoscanned PBR materials for the track and its surroundings, built once
# and shared. Textures are CC0 from ambientCG (see ASSETS.md).
class_name SurfaceMaterials
extends RefCounted

const TEXTURES := "res://assets/textures/"
const TRACK_SHADER := preload("res://shaders/track_dirt.gdshader")
const ASPHALT_SHADER := preload("res://shaders/track_asphalt.gdshader")
const SNOW_TRACK_SHADER := preload("res://shaders/track_snow.gdshader")
const SNOW_GROUND_SHADER := preload("res://shaders/snow_ground.gdshader")
const SNOW_DUSTED_SHADER := preload("res://shaders/snow_dusted.gdshader")
const GROUND_SHADER := preload("res://shaders/terrain_ground.gdshader")
const WALL_SHADER := preload("res://shaders/wall_concrete.gdshader")
const DECK_SHADER := preload("res://shaders/trailer_deck.gdshader")
const SIGN_SHADER := preload("res://shaders/wall_sign.gdshader")

static var _cache := {}


## Seamless value noise shared by every shader for large-scale variation.
static func macro_noise() -> Texture2D:
	if not _cache.has("noise"):
		var image := macro_noise_image().duplicate() as Image
		image.generate_mipmaps()
		_cache["noise"] = ImageTexture.create_from_image(image)
	return _cache["noise"]


## The same noise on the CPU, so the physics can find the damp patches the
## track shader draws.
static func macro_noise_image() -> Image:
	if not _cache.has("noise_image"):
		var noise := FastNoiseLite.new()
		noise.noise_type = FastNoiseLite.TYPE_SIMPLEX_SMOOTH
		noise.frequency = 0.008
		noise.fractal_octaves = 4
		_cache["noise_image"] = noise.get_seamless_image(512, 512)
	return _cache["noise_image"]


static func _layer(material: ShaderMaterial, prefix: String, set_name: String) -> void:
	material.set_shader_parameter(prefix + "albedo", load(TEXTURES + set_name + "/albedo.jpg"))
	material.set_shader_parameter(prefix + "normal", load(TEXTURES + set_name + "/normal.jpg"))
	material.set_shader_parameter(prefix + "orh", load(TEXTURES + set_name + "/orh.jpg"))


## Trailer plate or planks with mud carried aboard (`mud` 0-1).
static func deck(set_name: String, metal: float, scale: float, mud: float) -> ShaderMaterial:
	var key := "deck:%s:%s" % [set_name, mud]
	if not _cache.has(key):
		var material := ShaderMaterial.new()
		material.shader = DECK_SHADER
		for map in ["albedo", "normal", "orh"]:
			material.set_shader_parameter(map + "_tex", load(TEXTURES + set_name + "/" + map + ".jpg"))
		material.set_shader_parameter("mud_albedo", load(TEXTURES + "muddytracks/albedo.jpg"))
		material.set_shader_parameter("rust_albedo", load(TEXTURES + "rust009/albedo.jpg"))
		material.set_shader_parameter("macro_noise", macro_noise())
		material.set_shader_parameter("metal", metal)
		material.set_shader_parameter("texture_scale", scale)
		material.set_shader_parameter("mud_amount", mud)
		_cache[key] = material
	return _cache[key]


## Clay oval. Each track gets its own copy so its wear map is its own.
static func track(wear_map: Texture2D = null) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = TRACK_SHADER
	_layer(material, "groove_", "muddytracks")
	material.set_shader_parameter("tread_prints", load(TEXTURES + "muddytracks/tread.jpg"))
	_layer(material, "loose_", "ground112")
	material.set_shader_parameter("macro_noise", macro_noise())
	if wear_map != null:
		material.set_shader_parameter("wear_map", wear_map)
	return material


## Paved oval, with its own wear map like the clay one.
static func asphalt(wear_map: Texture2D = null) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = ASPHALT_SHADER
	_layer(material, "a_", "asphalt031")
	material.set_shader_parameter("macro_noise", macro_noise())
	if wear_map != null:
		material.set_shader_parameter("wear_map", wear_map)
	return material


## Snow oval, with its own wear map like the clay one.
static func snow_track(wear_map: Texture2D = null) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = SNOW_TRACK_SHADER
	material.set_shader_parameter("macro_noise", macro_noise())
	if wear_map != null:
		material.set_shader_parameter("wear_map", wear_map)
	return material


## Snow over the infield and fairground of the snow track.
static func snow_ground() -> ShaderMaterial:
	if not _cache.has("snow_ground"):
		var material := ShaderMaterial.new()
		material.shader = SNOW_GROUND_SHADER
		material.set_shader_parameter("macro_noise", macro_noise())
		_cache["snow_ground"] = material
	return _cache["snow_ground"]


## Vertex-coloured things with snow lying on them, on faces nearer level than
## `settles` (a cosine).
static func snow_dusted(roughness := 0.85, metallic := 0.0, settles := 0.55, albedo: Texture2D = null) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = SNOW_DUSTED_SHADER
	material.set_shader_parameter("roughness", roughness)
	material.set_shader_parameter("metallic", metallic)
	material.set_shader_parameter("settles", settles)
	if albedo != null:
		material.set_shader_parameter("albedo_tex", albedo)
	return material


## Fairground outside the oval: gravel with patches of trampled grass.
static func fairground() -> ShaderMaterial:
	if not _cache.has("fairground"):
		var material := ShaderMaterial.new()
		material.shader = GROUND_SHADER
		_layer(material, "a_", "gravel043")
		_layer(material, "b_", "ground037")
		material.set_shader_parameter("macro_noise", macro_noise())
		material.set_shader_parameter("a_tile", 2.2)
		material.set_shader_parameter("b_tile", 4.0)
		material.set_shader_parameter("b_amount", 0.12)
		material.set_shader_parameter("field_radius", 135.0)
		material.set_shader_parameter("a_roughness", Vector2(0.55, 1.0))
		material.set_shader_parameter("b_roughness", Vector2(0.6, 0.95))
		material.set_shader_parameter("tint", Color(0.85, 0.82, 0.78))
		_cache["fairground"] = material
	return _cache["fairground"]


## Infield grass, worn to dirt toward the track (needs UV.x = 1 at the edge).
static func infield() -> ShaderMaterial:
	if not _cache.has("infield"):
		var material := ShaderMaterial.new()
		material.shader = GROUND_SHADER
		_layer(material, "a_", "grass004")
		_layer(material, "b_", "ground037")
		material.set_shader_parameter("macro_noise", macro_noise())
		material.set_shader_parameter("a_tile", 2.5)
		material.set_shader_parameter("b_tile", 3.5)
		material.set_shader_parameter("b_amount", 0.2)
		material.set_shader_parameter("use_edge_mask", true)
		material.set_shader_parameter("a_roughness", Vector2(0.7, 0.95))
		material.set_shader_parameter("b_roughness", Vector2(0.6, 0.95))
		material.set_shader_parameter("tint", Color(0.62, 0.68, 0.58))
		_cache["infield"] = material
	return _cache["infield"]


static func wall(snowy := false) -> ShaderMaterial:
	var key := "wall:%s" % snowy
	if not _cache.has(key):
		var material := ShaderMaterial.new()
		material.shader = WALL_SHADER
		material.set_shader_parameter("albedo_tex", load(TEXTURES + "concrete034/albedo.jpg"))
		material.set_shader_parameter("normal_tex", load(TEXTURES + "concrete034/normal.jpg"))
		material.set_shader_parameter("orh_tex", load(TEXTURES + "concrete034/orh.jpg"))
		material.set_shader_parameter("mud_albedo", load(TEXTURES + "muddytracks/albedo.jpg"))
		material.set_shader_parameter("macro_noise", macro_noise())
		material.set_shader_parameter("snowy", snowy)
		_cache[key] = material
	return _cache[key]


## Sponsor signs (see wall_sign.gdshader for the per-instance data).
static func signs() -> ShaderMaterial:
	if not _cache.has("signs"):
		var material := ShaderMaterial.new()
		material.shader = SIGN_SHADER
		material.set_shader_parameter("signs", load("res://assets/signs/signs.png"))
		material.set_shader_parameter("macro_noise", macro_noise())
		material.set_shader_parameter("concrete", load(TEXTURES + "concrete034/albedo.jpg"))
		_cache["signs"] = material
	return _cache["signs"]


## A standard PBR material from one packed texture set, projected in object
## space (so it travels with a moving body). Cached per set and settings.
static func pbr(set_name: String, metallic := 0.0, scale := 1.0, tint := Color.WHITE) -> StandardMaterial3D:
	var key := "pbr:%s:%s:%s:%s" % [set_name, metallic, scale, tint]
	if not _cache.has(key):
		var material := StandardMaterial3D.new()
		material.albedo_texture = load(TEXTURES + set_name + "/albedo.jpg")
		material.albedo_color = tint
		material.normal_enabled = true
		material.normal_texture = load(TEXTURES + set_name + "/normal.jpg")
		var orh: Texture2D = load(TEXTURES + set_name + "/orh.jpg")
		material.roughness_texture = orh
		material.roughness_texture_channel = BaseMaterial3D.TEXTURE_CHANNEL_GREEN
		material.ao_enabled = true
		material.ao_texture = orh
		material.ao_texture_channel = BaseMaterial3D.TEXTURE_CHANNEL_RED
		material.metallic = metallic
		material.uv1_triplanar = true
		material.uv1_scale = Vector3.ONE * scale
		material.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC
		_cache[key] = material
	return _cache[key]
