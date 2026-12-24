# SPDX-License-Identifier: MIT
"""Builds Ariel's three brand arts from one geometry (O5 of the decision page logo-orbitword.html):
the lockup (name and orbit), the mark (orbit only), the name (wordmark only), and the mark's
small cut for 24 to 48 px."""
import math, io, os, sys

OUT = sys.argv[1]
os.makedirs(OUT, exist_ok=True)

W = 5.5                          # the letters' stroke
RING = 3.5                       # the orbit's stroke, lighter than the letters
CX, CY, R = 14, 28, 50           # the orbit is centred on the a's bowl: the a is Uranus
DOT = 4.25                       # the i's dot, Ariel the moon
GAP = (16 - W / 2) - (5 + DOT)   # the wordmark's i gap between stem cap and dot: 4

def P(deg):
    a = math.radians(deg)
    return (CX + R * math.cos(a), CY + R * math.sin(a))

def arc(p0, p1, large, sweep):
    return f"M{p0[0]:.2f} {p0[1]:.2f}A{R} {R} 0 {large} {sweep} {p1[0]:.2f} {p1[1]:.2f}"

# where the orbit crosses the x-height band (y 16 to 40) is the i's stem
TH_TOP = math.degrees(math.asin((16 - CY) / R))
TH_BOT = math.degrees(math.asin((40 - CY) / R))
TH_DOT = TH_TOP - math.degrees((W / 2 + GAP + DOT) / R)
TH_RES = TH_DOT - math.degrees((DOT + GAP + RING / 2) / R)
TH_BELOW = TH_BOT + math.degrees((W / 2 + GAP + RING / 2) / R)
MOON = P(TH_DOT)

A = '<path class="w" d="M26 16V40M26 28A12 12 0 1 1 2 28A12 12 0 1 1 26 28"/>'
REL = ('<path class="w" d="M40 40V16M40 28C40 20 45 16 52 16"/>'
       '<path class="w" d="M76 28H100A12 12 0 1 0 96.5 36.5"/>'
       '<path class="w" d="M112 2V33C112 38 115 40 119 40"/>')
ORBIT = (f'<path class="o" d="{arc(P(TH_RES), P(TH_BELOW), 1, 0)}"/>'
         f'<path class="w" d="{arc(P(TH_TOP), P(TH_BOT), 0, 1)}"/>')
MOON_SVG = f'<circle class="m" cx="{MOON[0]:.2f}" cy="{MOON[1]:.2f}" r="{DOT}"/>'
# the mark alone has no letters to complete, so its orbit is one continuous line at the orbit's
# weight, broken only around the moon (the same gap on both sides)
TH_CONT = TH_DOT + math.degrees((DOT + GAP + RING / 2) / R)
ORBIT_CONT = f'<path class="o" d="{arc(P(TH_RES), P(TH_CONT), 1, 0)}"/>'
# the name alone: the wordmark the prototype already draws (straight stem, dot above it)
I_STRAIGHT = '<path class="w" d="M64 16V40"/><circle class="m" cx="64" cy="5" r="4.25"/>'

STYLE = (f'<style>.w,.o{{fill:none;stroke:var(--ariel-ink,#EAF7F5);stroke-linecap:round;stroke-linejoin:round}}'
         f'.w{{stroke-width:{W}}}.o{{stroke-width:{RING}}}.m{{fill:var(--ariel-moon,#5EE1C9)}}</style>')

def svg(name, title, vb, body):
    w, h = vb[2], vb[3]
    s = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{" ".join(f"{v:g}" for v in vb)}" '
         f'width="{w * 4:g}" height="{h * 4:g}" role="img" aria-label="{title}">'
         f'<title>{title}</title>{STYLE}{body}</svg>\n')
    io.open(os.path.join(OUT, name), 'w', encoding='utf8', newline='\n').write(s)
    return s

# margins: the stroke's half width plus 1 unit
m = RING / 2 + 1
lock_vb = (CX - R - m, CY - R - m, (119 + W / 2 + 1) - (CX - R - m), 2 * (R + m))
mark_vb = (CX - R - m, CY - R - m, 2 * (R + m), 2 * (R + m))
name_vb = (-W / 2 - 1, -W / 2 - 1 + 0.75 - 0.75, 119 + W + 2, 40 + W + 2)

# the small cut (the author's choice S3, 2026-11-06), for 24 to 48 px: the mark alone redrawn
# heavier. The orbit tightens to radius 42 (no i stem to meet, so the radius is free) and every
# stroke grows so the thinnest line stays near 2 px at 24 px; the moon keeps its angle on the orbit.
SR, SRING, SW, SDOT, SGAP = 42, 8, 10, 8.5, 7
def SP(deg):
    a = math.radians(deg)
    return (CX + SR * math.cos(a), CY + SR * math.sin(a))
S_HALF = math.degrees((SDOT + SGAP + SRING / 2) / SR)
S_MOON = SP(TH_DOT)
s0, s1 = SP(TH_DOT - S_HALF), SP(TH_DOT + S_HALF)
SMALL = (f'<path class="o" style="stroke-width:{SRING}" d="M{s0[0]:.2f} {s0[1]:.2f}A{SR} {SR} 0 1 0 {s1[0]:.2f} {s1[1]:.2f}"/>'
         f'<path class="w" style="stroke-width:{SW}" d="M26 16V40M26 28A12 12 0 1 1 2 28A12 12 0 1 1 26 28"/>'
         f'<circle class="m" cx="{S_MOON[0]:.2f}" cy="{S_MOON[1]:.2f}" r="{SDOT}"/>')
sm = SRING / 2 + 1
small_vb = (CX - SR - sm, CY - SR - sm, 2 * (SR + sm), 2 * (SR + sm))

svg('ariel-lockup.svg', 'Ariel', lock_vb, ORBIT + A + REL + MOON_SVG)
svg('ariel-mark.svg', 'Ariel', mark_vb, ORBIT_CONT + A + MOON_SVG)
svg('ariel-name.svg', 'Ariel', name_vb, A + REL + I_STRAIGHT)
svg('ariel-mark-small.svg', 'Ariel', small_vb, SMALL)
print('moon', [round(v, 2) for v in MOON], 'stem bow', round(R - math.sqrt(R * R - 144), 2))
print('small', [round(v, 2) for v in small_vb], 'px per unit at 24 px', round(24 / small_vb[2], 3))
print('lockup', [round(v, 2) for v in lock_vb]); print('mark', [round(v, 2) for v in mark_vb]); print('name', [round(v, 2) for v in name_vb])
