# SPDX-License-Identifier: MIT
# Project Ariel - checks of frame_blocks (frame_blocks.c): synthetic bursts with known squares.
#   python3 -I frame_blocks_check.py ./frame_blocks
# Every burst is a 256x192 gradient that moves one pixel per flip (a smooth change, like a fog or a
# camera pan, with a hard edge where it wraps). A square that is drawn on every other flip must be
# found, in its place and size; a square that turns on and stays, and no square at all, must not.
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

W, H, N = 256, 192, 6


def png(path, rgb, sub_rows=False):
    """texc's PNG (8-bit RGB); sub_rows writes every other row with filter 1 (Sub)."""
    raw = bytearray()
    for y in range(H):
        row = rgb[y * W * 3:(y + 1) * W * 3]
        if sub_rows and y % 2:
            raw.append(1)
            raw += bytes((row[x] - (row[x - 3] if x >= 3 else 0)) & 255 for x in range(len(row)))
        else:
            raw.append(0)
            raw += row
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b""))


def frame(k, squares):
    rgb = bytearray(W * H * 3)
    for y in range(H):
        for x in range(W):
            o = (y * W + x) * 3
            rgb[o:o + 3] = bytes(((x + k) & 255, y & 255, 128))
    for sqr in squares:
        (sx, sy, s, on), fill = sqr[:4], (sqr[4] if len(sqr) > 4 else None)
        if on(k):
            for y in range(sy, sy + s):
                for x in range(sx, sx + s):
                    o = (y * W + x) * 3
                    if fill == "checker":
                        rgb[o:o + 3] = b"\xff\xff\xff" if (x // 2 + y // 2) % 2 else b"\x00\x00\x00"
                    elif fill is not None:
                        rgb[o:o + 3] = bytes(fill)
                    else:
                        rgb[o:o + 3] = b"\xff\xff\xff" if (x + k) & 255 < 128 else b"\x00\x00\x00"
    return rgb


def run(tool, squares, sub_rows=False):
    d = tempfile.mkdtemp(prefix="frame_blocks_")
    try:
        for k in range(N):
            png(os.path.join(d, "frame-060s-%d.png" % k), frame(k, squares), sub_rows)
        out = subprocess.run([tool, d], check=True, capture_output=True, text=True).stdout
    finally:
        shutil.rmtree(d)
    return out


def regions(out, bs):
    for line in out.splitlines():
        if line.strip().startswith("%dx%d: flicker blocks" % (bs, bs)):
            return int(line.split("regions")[1])
    raise SystemExit("no %dx%d line in:\n%s" % (bs, bs, out))


bad = 0


def expect(what, got, want):
    global bad
    ok = got == want
    bad += not ok
    print("[%s] %s: %r (expected %r)" % ("ok" if ok else "bad", what, got, want))


tool = sys.argv[1]
odd = lambda k: k % 2 == 1
both = [(64, 32, 16, odd), (128, 128, 64, odd)]
out = run(tool, both)
# middle frames 1..4 each see both squares flip (on-off-on or off-on-off): 4 x 2 regions at 8x8
expect("two squares every other flip: 8x8 regions", regions(out, 8), 8)
expect("the 64 px square: one 64x64 region in each of the 4 middle frames", regions(out, 64), 4)
expect("8x8: the 64 px square is one region of 64 blocks, in place",
       "64 block(s), x 128 y 128, 64x64 px" in out, True)
expect("64x64: the 64 px square is one block, in place", "1 block(s), x 128 y 128, 64x64 px" in out, True)
expect("the 16 px square found in place", "4 block(s), x 64 y 32, 16x16 px" in out, True)
expect("a row filter (Sub) reads the same", run(tool, both, sub_rows=True) == out, True)

# controls: each must find nothing
ctrl = 0
out = run(tool, [])
ctrl += regions(out, 8) == 0 and regions(out, 64) == 0
print("[control] the moving gradient alone: %d / %d regions (must be 0 / 0)" % (regions(out, 8), regions(out, 64)))
stays = [(64, 32, 16, lambda k: k >= 2), (128, 128, 64, lambda k: k >= 2)]
out = run(tool, stays)
ctrl += regions(out, 8) == 0 and regions(out, 64) == 0
print("[control] squares that turn on and stay: %d / %d regions (must be 0 / 0)" % (regions(out, 8),
      regions(out, 64)))
expect("both controls find nothing", ctrl, 2)


def squares(out):
    for line in out.splitlines():
        if line.strip().startswith("solid 8x8 for one flip"):
            return int(line.split("px")[-1])
    raise SystemExit("no solid line in:\n%s" % out)


# solid squares there for one flip only (the glitch of title B: one colour, gone the flip before
# and after); one 8-aligned of 40 px in frame 3 and one 48 px off the grid in frame 2 (its whole
# 8x8 blocks are 40x40 from x 104 y 64)
blue = (9, 33, 50)
once = [(72, 40, 40, lambda k: k == 3, blue), (100, 60, 48, lambda k: k == 2, (200, 90, 10))]
out = run(tool, once)
expect("solid squares for one flip: two squares", squares(out), 2)
expect("the 40 px one in place and colour",
       "frame 3: square 40x40 px at x 72 y 40, 25 block(s), colour 9 33 50" in out, True)
expect("the 48 px one off the grid: its whole blocks",
       "frame 2: square 40x40 px at x 104 y 64, 25 block(s), colour 200 90 10" in out, True)
expect("the per-frame count (middle frames 1-4)", "squares per middle frame: 0 1 1 0" in out, True)
expect("the 64 px square every other flip (solid black when on): frames 1 and 3",
       squares(run(tool, both)), 2)

# controls: each must count no square, and each changes one thing from the case found above
ctrl = 0
out = run(tool, [])
ctrl += squares(out) == 0
print("[control] the moving gradient alone: %d squares (must be 0)" % squares(out))
out = run(tool, [(72, 40, 40, lambda k: k >= 3, blue)])
ctrl += squares(out) == 0
print("[control] a solid square that comes and stays: %d squares (must be 0)" % squares(out))
out = run(tool, [(72, 40, 40, lambda k: k == 3, "checker")])
ctrl += squares(out) == 0 and regions(out, 8) > 0
print("[control] a textured square for one flip: %d squares (must be 0), %d flicker regions (> 0)"
      % (squares(out), regions(out, 8)))
expect("the three solid controls count nothing", ctrl, 3)
print("[frame_blocks_check] %d bad" % bad)
sys.exit(1 if bad else 0)
