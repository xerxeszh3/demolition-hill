// SPDX-License-Identifier: GPL-3.0-or-later
// Anything left out in the snow (trees, parked cars, bales, tyres): its own
// vertex or instance colour, white wherever it faces up.
shader_type spatial;
render_mode diffuse_burley, specular_schlick_ggx;

#include "res://shaders/include/snow.gdshaderinc"

uniform sampler2D albedo_tex : source_color, hint_default_white, filter_linear_mipmap, repeat_enable;
uniform float roughness = 0.85;
uniform float metallic = 0.0;
// How far from level a face can be and still hold snow (the cosine).
uniform float settles : hint_range(0.0, 1.0) = 0.55;

varying float upward;
varying vec3 world_pos;

void vertex() {
	upward = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz).y;
	world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	float ragged = fract(sin(dot(floor(world_pos * 9.0), vec3(12.9, 78.2, 37.7))) * 43758.5) - 0.5;
	float snow = smoothstep(settles - 0.12, settles + 0.12, upward + ragged * 0.14);
	ALBEDO = mix(COLOR.rgb * texture(albedo_tex, UV).rgb, SNOW_WHITE, snow);
	ROUGHNESS = mix(roughness, 0.92, snow);
	METALLIC = metallic * (1.0 - snow);
	SPECULAR = mix(0.5, 0.25, snow);
}
