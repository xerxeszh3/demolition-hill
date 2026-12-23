// SPDX-License-Identifier: GPL-3.0-or-later
// Untouched snow over the infield and the fairground. The far ground hands
// over to the sky panorama's own fields, like terrain_ground.gdshader.
shader_type spatial;
render_mode diffuse_burley, specular_schlick_ggx;

#include "res://shaders/include/snow.gdshaderinc"

uniform sampler2D macro_noise : filter_linear_mipmap, repeat_enable;
uniform sampler2D horizon_panorama : source_color, filter_linear, hint_default_black;
uniform float horizon_energy = 0.0;
uniform float horizon_start = 200.0;
uniform float horizon_end = 700.0;
uniform vec3 fog_color : source_color = vec3(0.06, 0.075, 0.1);
uniform float fog_density = 0.0035;
uniform float fog_sky_affect = 0.15;

varying vec3 world_pos;

void vertex() {
	world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	float dist = length(world_pos - CAMERA_POSITION_WORLD);
	float macro = texture(macro_noise, world_pos.xz * 0.009).r;
	vec3 lumps = snow_lumps(macro_noise, world_pos.xz);
	float near = smoothstep(60.0, 15.0, dist);
	float far = 0.0;
	if (horizon_energy > 0.0) {
		far = smoothstep(horizon_start, horizon_end, length(world_pos.xz) + (macro - 0.5) * 120.0);
		vec3 dir = normalize(world_pos - CAMERA_POSITION_WORLD);
		vec2 pano_uv = vec2(fract(atan(dir.x, -dir.z) / TAU), acos(clamp(dir.y, -1.0, 1.0)) / PI);
		EMISSION = textureLod(horizon_panorama, pano_uv, 0.0).rgb * horizon_energy * far;
	}
	EMISSION += vec3(0.7, 0.8, 1.0) * snow_glint(world_pos.xz, VIEW, dist) * 0.6;
	ALBEDO = snow_albedo(lumps.z) * mix(0.85, 1.08, macro) * (1.0 - far);
	ROUGHNESS = 0.92;
	SPECULAR = 0.25 * (1.0 - far);
	NORMAL_MAP = vec3(clamp(vec2(0.5) - lumps.xy * 2.6 * near, 0.0, 1.0), 1.0);
	NORMAL_MAP_DEPTH = 1.0;
	FOG = vec4(fog_color, mix(1.0 - exp(-fog_density * dist), fog_sky_affect, far));
}
