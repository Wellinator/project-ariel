#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the launcher's quads with the eased move (DESIGN.md "Focus": the ring slides
// between targets with the move, 260 ms ease-out; the prototype's --move and --ease on the cards'
// and the ring's left / width / height, shell/design/home.html). The same quads as ui.vert and
// the same outputs, so ui.frag and ui_img.frag draw them; positions in pixels instead of clip
// space. Every corner follows an anchor of its shape's box: where the box was shown when the move
// began (from) to its place at rest (to), at the eased factor e the CPU writes each frame (the
// state); the anchor is snapped to the nearest whole pixel (Chromium paints left / width boxes
// pixel-snapped) and the corner keeps its whole-pixel offset from it, so a shape's parts never
// open a gap. A quad at rest has from = to and offset 0: its corner is its pixel, whatever e is.
// Every operation is `precise` (no fused multiply-add), so launcher/ui.h ui_move_snap() computes
// the same pixels in float. The colour goes the same way, from the colour the quad was shown in
// when the move began to its colour at rest, linear at e (the Library's covers: the prototype's
// filter brightness(.82) eased with --move, a channel's brightness * value linear in the amount);
// a quad at rest has the two equal, so e cannot touch it. The mask of a window (the Library's
// .gridwrap mask-image): each corner's distance below the window's top and above its foot, in
// ramp lengths (the PS, shell/ui_move.frag / ui_move_img.frag, takes the smaller at the pixel's
// centre); a quad without a mask carries a window far off the screen. The change of screens (the
// prototype's .view: opacity 220 ms --ease, the view shown fading in from 0 while the one left is
// hidden at once): a quad of the view shown has its alpha times the view's factor v the CPU
// writes each frame (launcher/move.h view_factor; 1 at rest), any other quad keeps its alpha.
//
// Binding 0 (stride 84): to vec2 at 0, from vec2 at 8, offset vec2 at 16, atlas uv vec2 at 24,
// color vec4 at 32, the colour where the move began vec4 at 48 (flat, as ui.vert's), the mask
// vec4 at 64 (the window's top, 1 / the top ramp, the window's foot, 1 / the foot ramp; px), the
// view float at 80 (1: a quad of the view, faded with it; 0: not).
layout(set = 0, binding = 0, std140) uniform move {
	vec4 res;       // 2 / width, 2 / height, e, v
};
layout(location = 0) in vec2 a_to;
layout(location = 1) in vec2 a_from;
layout(location = 2) in vec2 a_off;
layout(location = 3) in vec2 a_uv;
layout(location = 4) in vec4 a_color;
layout(location = 5) in vec4 a_fcolor;
layout(location = 6) in vec4 a_mask;
layout(location = 7) in float a_view;

layout(location = 0) out vec2 v_uv;
layout(location = 1) flat out vec4 v_color;
layout(location = 2) out vec2 v_ramp;

void main()
{
	precise vec2 d = a_to - a_from;
	precise vec2 m = d * res.z;
	precise vec2 a = a_from + m;
	precise vec2 p = floor(a + 0.5) + a_off;
	gl_Position = vec4(p * res.xy - 1.0, 0.0, 1.0);
	v_uv = a_uv;
	precise vec4 dc = a_color - a_fcolor;
	precise vec4 mc = dc * res.z;
	precise vec4 c = a_fcolor + mc;
	float k = a_view > 0.5 ? res.w : 1.0;
	precise float ca = c.a * k;
	v_color = vec4(c.rgb, ca);
	precise float rt = (p.y - a_mask.x) * a_mask.y;
	precise float rb = (a_mask.z - p.y) * a_mask.w;
	v_ramp = vec2(rt, rb);
}
