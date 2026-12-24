# SPDX-License-Identifier: MIT
"""Builds Ariel's three generic avatars (PRODUCT.md, "Users on the console"; the author,
2026-11-13: pre-baked pictures, never the name's initial, three generic ones first).

Each avatar is a 120 x 120 square: a ground of its own colour, lit from the surface (lighter at
the top, as the backdrop's water is), and one sea creature drawn in the brand's grammar: one
rounded stroke (4 units, the wordmark's line at this scale) over a faint fill of the same ink.
The figure stays inside a circle of radius 48 about the centre, so the art survives any crop the
screens choose (circle or rounded square, decided with "Who is playing?", U3).

The three are told apart by silhouette first (a spiral, a bell over lines, a wide wing) and by
hue second (teal, indigo, coral), so neither colour alone carries the difference.

Usage (Python 3, no packages): python avatars.py <out dir>
"""
import math, os, sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "."
os.makedirs(OUT, exist_ok=True)

STROKE = 4.0
SAFE = 48.0          # every drawn point (stroke included) within this radius of (60, 60)


def f(v):
    return f"{v:.2f}".rstrip("0").rstrip(".")


def poly(points):
    return "M" + "L".join(f"{f(x)} {f(y)}" for x, y in points)


# --- 1. Nautilus: a logarithmic spiral, growth 3x per turn, with its chamber walls ----------
def nautilus():
    b = math.log(3) / (2 * math.pi)
    R_END, TURNS = 42.0, 1.8
    te = 4 * math.pi                       # the aperture faces right (angle 0, y down)
    ts = te - TURNS * 2 * math.pi
    # the pole sits so the last whorl is centred: right 42, left 42 e^-b*pi, up and down likewise
    r = lambda t: R_END * math.exp(b * (t - te))
    px = 60 - (r(te) - r(te - math.pi)) / 2
    py = 60 + (r(te - math.pi / 2) - r(te - 3 * math.pi / 2)) / 2
    P = lambda t: (px + r(t) * math.cos(t), py + r(t) * math.sin(t))
    n = 240
    spiral = [P(ts + (te - ts) * i / n) for i in range(n + 1)]
    last = [P(te - 2 * math.pi + 2 * math.pi * i / 120) for i in range(121)]
    fill = poly(last) + "Z"
    walls = []
    for k in range(1, 7):                  # six chamber walls, 45 degrees apart, bowed forward
        t = te - k * math.radians(45)
        a, c = P(t), P(t - 2 * math.pi)
        mx, my = (a[0] + c[0]) / 2, (a[1] + c[1]) / 2
        bow = 0.22 * math.dist(a, c)
        dx, dy = -math.sin(t), math.cos(t)  # the spiral's forward direction at t
        walls.append(f"M{f(c[0])} {f(c[1])}Q{f(mx + bow * dx)} {f(my + bow * dy)} {f(a[0])} {f(a[1])}")
    a, c = P(te), P(te - 2 * math.pi)
    aperture = f"M{f(a[0])} {f(a[1])}L{f(c[0])} {f(c[1])}"
    strokes = [poly(spiral), aperture] + walls
    pts = spiral
    return fill, strokes, [], pts


# --- 2. Jellyfish: a domed bell with a scalloped rim, four drifting tentacles ---------------
def jelly():
    rim_y, left, right = 56.0, 32.0, 88.0
    bell = f"M{f(left)} {f(rim_y)}C{f(left)} 22 {f(right)} 22 {f(right)} {f(rim_y)}"
    w = (right - left) / 4
    for i in range(4):                     # rim scallops, each bulging down
        x1 = right - (i + 1) * w
        bell += f"A{f(w / 2)} 4.5 0 0 1 {f(x1)} {f(rim_y)}"
    fill = bell + "Z"
    tentacles, pts = [], []
    for i, (length, phase) in enumerate([(30, 0.0), (40, 1.6), (36, 3.1), (26, 4.4)]):
        x0 = right - (i + 0.5) * w
        line = []
        for s in range(41):
            y = rim_y + 7 + length * s / 40
            amp = 3.2 * (s / 40)           # still at the rim, swaying more toward the tip
            line.append((x0 + amp * math.sin(phase + (y - rim_y) / 5.5), y))
        tentacles.append(poly(line))
        pts += line
    inner = f"M42 48C43 36 77 36 78 48"     # the bell's inner wall, a lighter line
    bubbles = [(88, 32, 3.2), (94, 42, 2.2)]
    pts += [(left, rim_y), (right, rim_y), (60, 30)] + [(x + r, y - r) for x, y, r in bubbles]
    return fill, [bell] + tentacles, [inner], pts, bubbles


# --- 3. Manta: seen from above, wide wings, the two head lobes, a long thin tail ------------
def manta():
    body = ("M54 43"
            "C44 41 31 45 17 58"           # left leading edge to the wingtip
            "C31 62 44 68 52 79"           # left trailing edge
            "Q60 86 68 79"                 # the rear of the body
            "C76 68 89 62 103 58"          # right trailing edge
            "C89 45 76 41 66 43"           # right leading edge
            "Q60 39 54 43Z")               # the head's front
    lobes = ["M54 43Q49 38 51 33", "M66 43Q71 38 69 33"]
    tail = "M60 84L60 104"
    ridge = "M60 50L60 74"
    pts = [(17, 58), (103, 58), (51, 33), (69, 33), (60, 104)]
    return body, [body] + lobes + [tail], [ridge], pts


AVATARS = [
    # id, name, why, ground top, ground bottom, ink
    ("nautilus", "Nautilus", "a spiral: the shell grows by one rule, chamber after chamber",
     "#2F8193", "#0B2F3C", "#EAF7F5", nautilus),
    ("jelly", "Jellyfish", "a bell over lines: it drifts with the water, never against it",
     "#5C5FB0", "#191B47", "#F0EEFF", jelly),
    ("manta", "Manta", "a wide wing: it glides near the surface where the light comes in",
     "#C97F5E", "#55251F", "#FFF1E8", manta),
]


def svg(aid, name, top, bottom, ink, built):
    fill, strokes, light, pts = built[:4]
    circles = built[4] if len(built) > 4 else []
    for x, y in pts:                       # the figure stays inside the safe circle
        assert math.dist((x, y), (60, 60)) + STROKE / 2 <= SAFE + 0.01, (aid, x, y)
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 120 120" width="240" height="240"'
           f' role="img" aria-label="{name}"><title>{name}</title>',
           f'<defs><radialGradient id="g-{aid}" cx="60" cy="-10" r="140" gradientUnits="userSpaceOnUse">'
           f'<stop offset="0" stop-color="{top}"/><stop offset="1" stop-color="{bottom}"/></radialGradient></defs>',
           f'<rect width="120" height="120" fill="url(#g-{aid})"/>',
           f'<g fill="none" stroke="{ink}" stroke-linecap="round" stroke-linejoin="round">',
           f'<path d="{fill}" fill="{ink}" fill-opacity=".12" stroke="none"/>']
    out += [f'<path d="{d}" stroke-width="{f(STROKE * 0.6)}" stroke-opacity=".55"/>' for d in light]
    out += [f'<path d="{d}" stroke-width="{f(STROKE)}"/>' for d in strokes]
    out += [f'<circle cx="{f(x)}" cy="{f(y)}" r="{f(r)}" stroke-width="{f(STROKE * 0.6)}"/>'
            for x, y, r in circles]
    out.append("</g></svg>")
    return "".join(out)


for aid, name, why, top, bottom, ink, make in AVATARS:
    path = os.path.join(OUT, f"avatar-{aid}.svg")
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(svg(aid, name, top, bottom, ink, make()) + "\n")
    print(path)
