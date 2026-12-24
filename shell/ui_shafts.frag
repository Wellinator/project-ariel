#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the light shafts over the backdrop (DESIGN.md "the water"; the prototype's
// #shafts, shell/design/home.html): straight, parallel beams entering from the surface at one
// slant, brightest under it and fading with depth; only each beam's strength breathes (the four
// strengths are the CPU's, launcher/shafts.h, so the time never reaches the GPU). The same VS
// (ui.vert): v_uv is the pixel's position on the screen (the quad's corners in pixels, read at the
// pixel centre), v_color.x the pass.
//
// The prototype screens the beams over the art and its .depth, under the .scrim; the launcher's
// blurred frame has the scrim already in it (launcher/backdrop.h). With d' that frame's pixel, a
// the scrim's alpha on the line and g the ground, screen-then-scrim is
//   d'(1 - s) + s (1 - a (1 - g))
// two passes of fixed blending: pass 0 exports s, blended ZERO, ONE_MINUS_SRC_COLOR (d' (1 - s));
// pass 1 exports s (1 - a (1 - g)), blended ONE, ONE. Without a scrim (the title page: its own
// scrim is drawn after) a = 0 and the two passes are the screen itself.
layout(set = 0, binding = 0, std140) uniform shafts {
	vec4 res;       // the screen's height, 1 / height, the slant (.32), the opacity (.9; the title page .27)
	vec4 beam;      // the four beams' strength this frame, each times its weight
	vec4 tint;      // the water colour, rgb; a: 1 with the scrim, 0 without
	vec4 ground;    // the scrim's ground, rgb
};
layout(location = 0) in vec2 v_uv;
layout(location = 1) flat in vec4 v_color;
layout(location = 0) out vec4 out_color;

float wave(float x, float f, float ph, float sharp)
{
	return pow(0.5 + 0.5 * sin(x * f + ph), sharp);
}

// The scrim's alpha at depth t: 45 % at 0, 25 % at .30, 72 % at .72, 100 % at 1, linear between.
float scrim(float t)
{
	if (t < 0.30)
		return mix(0.45, 0.25, t / 0.30);
	if (t < 0.72)
		return mix(0.25, 0.72, (t - 0.30) / 0.42);
	return mix(0.72, 1.0, min((t - 0.72) / 0.28, 1.0));
}

void main()
{
	float depth = v_uv.y * res.y;                   // 0 at the surface (the top)
	float x = v_uv.x * res.y + depth * res.z;       // one slant for every beam
	float v = wave(x, 7.0, 0.4, 6.0) * beam.x + wave(x, 11.3, 2.1, 10.0) * beam.y +
	          wave(x, 3.1, 4.0, 4.0) * beam.z + wave(x, 17.9, 5.2, 14.0) * beam.w;
	float k = clamp((depth - 1.05) / (0.2 - 1.05), 0.0, 1.0);
	float fall = exp(-depth * 2.8) * (k * k * (3.0 - 2.0 * k));
	float surface = exp(-depth * 40.0) * 0.35;
	vec3 s = res.w * clamp(tint.rgb * (v * fall * 0.42 + surface), 0.0, 1.0);
	if (v_color.x > 0.5)
		s *= vec3(1.0) - tint.a * scrim(depth) * (vec3(1.0) - ground.rgb);
	out_color = vec4(s, 0.0);
}
