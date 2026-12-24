# SPDX-License-Identifier: MIT
# Converts TheHoodieGuy02's CC0 "Dualshock 4.svg" (OpenGameArt, "8th Gen Console Vector Gamepad
# Collection") into the prototype's pad drawing: shapes only, the prototype's classes, no colours,
# no Sony symbols, labels, light bar, touchpad texture or speaker grille.
import re, sys
src, out = sys.argv[1], sys.argv[2]
s = open(src, encoding="utf8").read()

def group(name):
    m = re.search(r'<g id="%s">(.*?)</g>' % re.escape(name), s, re.S)
    assert m, name
    return m.group(1)

def elems(txt):
    return [m.group(0) for m in re.finditer(r'<(path|polygon|circle|rect|ellipse)\b[^>]*/>', txt)]

def restyle(el, cls):
    el = re.sub(r'\s(class|id)="[^"]*"', "", el)
    return el.replace("<", "<", 1).replace("/>", ' class="%s"/>' % cls).replace("  ", " ")

parts = []
body = re.search(r'<path id="Stick"[^>]*/>', s).group(0)
parts.append(restyle(body, "body"))
for side, lit in (("Left", "lb"), ("Right", "rb")):
    a, b = elems(group(side + "_x0020_Shoulder"))
    parts.append(restyle(a, "@{%s}" % lit)); parts.append(restyle(b, "p"))
for side in ("Left", "Right"):
    base, ring, cap = elems(group(side + "_x0020_Stick"))
    parts += [restyle(base, "well"), restyle(ring, "well"), restyle(cap, "p")]
parts.append(restyle(elems(group("D-pad"))[0], "well"))
for d, lit in (("Up", "up"), ("Down", "down"), ("Left", "left"), ("Right", "right")):
    parts.append(restyle(elems(group("D-pad_x0020_" + d))[0], "@{%s}" % lit))
tp = re.search(r'<g id="Touchpad">(.*?)</g>', s, re.S).group(1)
parts.append(restyle(elems(tp)[0], "p"))
fb = re.search(r'<g id="Face_x0020_Buttons">(.*?)<g id="Triangle">', s, re.S).group(1)
parts.append(restyle(elems(fb)[0], "well"))
for n, lit in (("Triangle", "top"), ("Square", "west"), ("Cross", "bottom"), ("Circle", "east")):
    parts.append(restyle(elems(group(n))[0], "@{%s}" % lit))
parts.append(restyle(re.search(r'<circle id="Home_x0020_Button"[^>]*/>', s).group(0), "@{home}"))
for n in ("Options", "Share"):
    g = re.search(r'<g id="%s">(.*?)</g>' % n, s, re.S).group(1)
    parts.append(restyle(re.search(r'<rect\b[^>]*/>', g).group(0), "p"))

txt = "\n".join(parts)
txt = re.sub(r'(\d+\.\d{1,2})\d*', r'\1', txt)   # two decimals are plenty at this size
open(out, "w", encoding="utf8").write(txt)
print(len(txt), "chars,", len(parts), "shapes")
