#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the marine dust's pixels (shell/ui_dust.vert places the motes; launcher/dust.h).
// The prototype's two shapes: a small mote is canvas fillRect(x, y, r, r) (the square's coverage of
// the pixel, as the canvas antialiases it); a large or near one is the pre-blurred sprite drawn
// size wide around its centre (a radial gradient: 1 at the centre, .45 at .35 of the radius, 0 at
// the rim, linear between), here computed at the pixel instead of sampled from a texture. The
// square is in the dust colour (the canvas's fillStyle); the sprite is white, as the prototype's
// (fillStyle does not colour drawImage, and its sprite is drawn in white).
//
// The prototype draws the dust under the .scrim; the launcher's blurred frame has the scrim in it
// already (launcher/backdrop.h). With d' that frame's pixel, a the scrim's alpha on the line, g the
// ground, c the dust colour and al the mote's alpha, dust-then-scrim is
//   d' (1 - al) + al (c (1 - a) + g a)
// one pass of premultiplied blending: colour ONE, ONE_MINUS_SRC_ALPHA; the target's alpha byte kept
// (alpha ZERO, ONE, separate). Without a scrim (the title page: its scrim is drawn after) a = 0.
layout(set = 0, binding = 0, std140) uniform dust {
	vec4 res;
	vec4 span;      // z: the opacity, w: 1 with the scrim
	vec4 tint;      // the dust colour, rgb; a: 1 / height
	vec4 ground;    // the scrim's ground, rgb
};
layout(location = 0) in vec2 v_px;
layout(location = 1) flat in vec4 v_p;
layout(location = 0) out vec4 out_color;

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
	vec2 c = v_px;
	float v;
	if (v_p.z < 0.0) {
		vec2 o = clamp(min(c + 0.5, v_p.xy - v_p.z) - max(c - 0.5, v_p.xy), 0.0, 1.0);
		v = o.x * o.y;
	} else {
		float d = length(c - v_p.xy) / (0.5 * v_p.z);
		v = d < 0.35 ? mix(1.0, 0.45, d / 0.35) : max(mix(0.45, 0.0, (d - 0.35) / 0.65), 0.0);
	}
	float al = v * v_p.w * span.z;
	float a = span.w * scrim(c.y * tint.a);
	vec3 col = v_p.z < 0.0 ? tint.rgb : vec3(1.0);  // the sprite is white: fillStyle colours fillRect only
	out_color = vec4((col * (1.0 - a) + ground.rgb * a) * al, al);
}
