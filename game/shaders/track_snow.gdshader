// SPDX-License-Identifier: GPL-3.0-or-later
// Snow oval: a packed, greying groove where the cars run, deep ploughed snow
// toward the walls and blue ice where the packed snow has been polished.
// Tyre lines build up through the round (wear_map, painted by TrackWear).
//
// UV.x is the lateral position across the track (0 inner wall, 1 outer),
// UV.y the distance along the lap as a fraction (0-1). The groove, the deep
// snow and the ice are where TrackGround tells the physics they are.
shader_type spatial;
render_mode diffuse_burley, specular_schlick_ggx;

#include "res://shaders/include/snow.gdshaderinc"

uniform sampler2D macro_noise : filter_linear_mipmap, repeat_enable;
// R: rubbered-in tyre tracks, G: freshly scuffed snow.
uniform sampler2D wear_map : hint_default_black, filter_linear, repeat_enable;
uniform float groove_center = 0.38;
uniform float groove_width = 0.32;
uniform float lap_length = 401.0;
uniform float track_width = 18.0;

varying vec3 world_pos;

void vertex() {
	world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	float across = UV.x * track_width;
	float along = UV.y * lap_length;
	float dist = length(VERTEX);
	float macro = texture(macro_noise, world_pos.xz * 0.011).r;
	vec2 wear = texture(wear_map, UV).rg;

	float off_groove = abs(UV.x - groove_center) / groove_width + (macro - 0.5) * 0.5;
	float cushion = clamp(smoothstep(0.82, 0.98, UV.x) + smoothstep(0.06, 0.0, UV.x) * 0.6, 0.0, 1.0);
	float packed = clamp(1.0 - smoothstep(0.55, 1.05, off_groove) + wear.r * 0.7, 0.0, 1.0) * (1.0 - cushion);
	float patchy = texture(macro_noise, vec2(across * 0.035, along * 0.012) + 0.21).r;
	float ice = smoothstep(0.56, 0.7, patchy) * (1.0 - cushion);

	// Deep snow is lumpy; packed snow has fine ruts drawn out along the lap.
	vec3 lumps = snow_lumps(macro_noise, world_pos.xz);
	// They wander with the cars and are trodden out in places.
	float wander = across + (texture(macro_noise, vec2(along * 0.006, 0.37)).r - 0.5) * 5.0;
	float rut = texture(macro_noise, vec2(wander * 0.42, along * 0.021)).r;
	float rut_next = texture(macro_noise, vec2((wander + 0.05) * 0.42, along * 0.021)).r;
	float worn = smoothstep(0.35, 0.65, texture(macro_noise, world_pos.xz * 0.045 + 0.6).r);

	vec3 albedo = snow_albedo(lumps.z);
	// Exhaust, rubber and a little of the clay below come through.
	vec3 packed_snow = mix(vec3(0.43, 0.47, 0.53), vec3(0.56, 0.6, 0.66), smoothstep(0.38, 0.62, mix(rut, lumps.z, 0.35 + 0.4 * worn)));
	albedo = mix(albedo, packed_snow * mix(0.88, 1.06, macro), packed * 0.9);
	vec3 blue_ice = mix(vec3(0.17, 0.27, 0.36), vec3(0.32, 0.44, 0.53), smoothstep(0.3, 0.7, lumps.z));
	albedo = mix(albedo, blue_ice, ice * 0.85);
	albedo *= 1.0 - wear.r * 0.3 * (1.0 - ice * 0.5);
	albedo = mix(albedo, SNOW_WHITE, wear.g * 0.5 * (1.0 - ice));

	float roughness = mix(mix(0.92, 0.6, packed), 0.13, ice);

	// Start line: two rows of dyed squares in red and green.
	float from_line = along - lap_length * step(0.5, UV.y);
	if (abs(from_line) < 1.0) {
		vec2 cell = floor(vec2(across, from_line + 1.0));
		float even = mod(cell.x + cell.y, 2.0);
		float kept = smoothstep(0.3, 0.55, lumps.z + 0.08 - wear.r * 0.3) * smoothstep(1.0, 0.94, abs(from_line));
		albedo = mix(albedo, mix(vec3(0.5, 0.03, 0.03), vec3(0.03, 0.27, 0.07), even), kept * 0.85);
	}

	float near = smoothstep(60.0, 15.0, dist);
	vec2 lean = mix(lumps.xy * 2.6, vec2((rut_next - rut) * 1.6 * (1.0 - worn * 0.6), 0.0) + lumps.xy * 0.9, packed) * (1.0 - ice * 0.85) * near;
	NORMAL_MAP = vec3(clamp(vec2(0.5) - lean, 0.0, 1.0), 1.0);
	NORMAL_MAP_DEPTH = 1.0;
	ALBEDO = albedo;
	ROUGHNESS = roughness;
	SPECULAR = mix(0.25, 0.6, ice);
	EMISSION = vec3(0.7, 0.8, 1.0) * snow_glint(world_pos.xz, VIEW, dist) * (1.0 - packed * 0.7) * 0.6;
}
