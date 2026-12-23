// SPDX-License-Identifier: GPL-3.0-or-later
// Snow without photographs: lumps from the shared noise, a cold tint in the
// hollows and the odd glinting crystal.

// Darker than fresh snow really is, so floodlights don't burn it out.
const vec3 SNOW_WHITE = vec3(0.66, 0.7, 0.76);
const vec3 SNOW_HOLLOW = vec3(0.47, 0.54, 0.66);

float snow_height(sampler2D noise, vec2 at) {
	return texture(noise, at * 0.13).r * 0.6 + texture(noise, at * 0.61 + 0.37).r * 0.28 + texture(noise, at * 2.3 + 0.11).r * 0.12;
}

// Slope of the lumps in x and y (metres), from three samples.
vec3 snow_lumps(sampler2D noise, vec2 at) {
	const float STEP = 0.05;
	float here = snow_height(noise, at);
	return vec3(snow_height(noise, at + vec2(STEP, 0.0)) - here, snow_height(noise, at + vec2(0.0, STEP)) - here, here);
}

vec3 snow_albedo(float height) {
	return mix(SNOW_HOLLOW, SNOW_WHITE, smoothstep(0.36, 0.58, height));
}

// Crystals that flash as the eye moves; 0 almost everywhere.
float snow_glint(vec2 at, vec3 view, float dist) {
	vec2 cell = floor(at * 70.0);
	float pick = fract(sin(dot(cell, vec2(127.1, 311.7))) * 43758.5453);
	float facing = fract(pick * 57.0 + dot(view, vec3(9.0, 13.0, 11.0)));
	return step(0.985, pick) * smoothstep(0.9, 1.0, facing) * smoothstep(22.0, 4.0, dist);
}
