#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the marine dust over the backdrop (DESIGN.md "the water"; the prototype's
// #particles, shell/design/home.html): one instanced draw, one instance a mote. The CPU writes
// each mote's fixed numbers once (launcher/dust.h, a seeded generator) and only the time each
// frame; where the mote is at that time is computed here, with no state: sinking at vy, carried
// by the current at vx, swaying amp sin(t / 3 + ph) (the integral of the prototype's
// cos(now / 3000 + ph) sw), wrapping at the stage's edges one margin out (the bottom edge moves
// it on by .618 of the width, the prototype's new random x). Every product is `precise`: no fused
// multiply-add, so launcher/dust.h's float reference computes the same numbers.
//
// Binding 0 at vertex rate (stride 8): the quad's corner, 0 or 1 in each axis. Binding 1 at
// instance rate (stride 48): the mote.
layout(set = 0, binding = 0, std140) uniform dust {
	vec4 res;       // 2 / width, 2 / height, pixels per stage unit (height / 1080), the time (s)
	vec4 span;      // the stage's width and height in its units, the opacity, 1 with the scrim
	vec4 tint;      // the dust colour, rgb; a: 1 / height
	vec4 ground;    // the scrim's ground, rgb
};
layout(location = 0) in vec2 a_corner;
layout(location = 1) in vec4 a_move;    // x at t = 0 less the sway's, y at t = 0, vx, vy (stage units, per s)
layout(location = 2) in vec4 a_look;    // the margin, the size (< 0: a square of side -size; > 0: a sprite that wide), alpha, phase
layout(location = 3) in vec4 a_sway;    // x: the sway's amplitude (stage units)

layout(location = 0) out vec2 v_px;             // the pixel's position on the screen
layout(location = 1) flat out vec4 v_p;         // the square's corner or the sprite's centre (px), its size (px, signed), alpha

void main()
{
	precise float t = res.w;
	precise float m = a_look.x;
	precise float sy = span.y + 2.0 * m;
	precise float y = a_move.y + a_move.w * t + m;
	precise float k = floor(y / sy);
	y = y - sy * k - m;
	precise float sx = span.x + 2.0 * m;
	precise float x = a_move.x + a_move.z * t + a_sway.x * sin(t * 0.33333334 + a_look.w) + k * (span.x * 0.618034) + m;
	x = x - sx * floor(x / sx) - m;
	precise float a = a_look.z * (0.8 + 0.2 * sin(t * 1.1111112 + a_look.w * 3.0));
	precise vec2 p = vec2(x, y) * res.z;
	precise float size = a_look.y * res.z;
	precise vec2 lo, hi;
	if (size < 0.0) {               // a square from p, one pixel of margin for its coverage
		lo = p - 1.0;
		hi = p - size + 1.0;
	} else {                        // a sprite around p
		lo = p - 0.5 * size - 1.0;
		hi = p + 0.5 * size + 1.0;
	}
	precise vec2 q = mix(lo, hi, a_corner);
	gl_Position = vec4(q * res.xy - 1.0, 0.0, 1.0);
	v_px = q;
	v_p = vec4(p, size, a);
}
