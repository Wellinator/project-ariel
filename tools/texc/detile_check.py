#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - the check of texc --detile (a flipped display buffer to a PNG; README.md).

The tiled bytes come from texc's own tiling (the .atx path, whose SW_64KB_R_X layout the board
read right: README.md, run 20261105-173200-phase3-atxprobe), so the check proves that --detile
puts every pixel back where texc's addrlib surface put it, and that the PNG holds those pixels
(decoded here with zlib, not by texc). Also: the frame dump's size formula in
system/libs/videoout.c (both sides rounded up to 128) equals addrlib's surface size.
--scale OWxOH (ariel-run --pad-control's frame, sdk/PROPOSAL-scripted-input.md step 2): the PNG
equals a box filter computed here from the known pixels, at an even factor (4 x 4) and an uneven one.
Controls (each must fail): another swizzle mode (SW_64KB_D_X), the tiled bytes read as linear,
the other pixel format, a truncated file (refused), a scale that drops rows (--control-scale rows),
a scale larger than the frame (refused).

  python3 detile_check.py ./texc
Exit 0 = every check held and every control failed as it must.
"""
import os
import struct
import subprocess
import sys
import tempfile
import zlib

TEXC = sys.argv[1] if len(sys.argv) > 1 else './texc'
RGBA = '0x8000000022000000'
BGRA = '0x8000000000000000'
RGBA10 = '0x8100000022000000'
BGRA10 = '0x8100000000000000'   # title F's 10-bit display buffers
bad = 0
checks = 0


def check(what, ok):
    global bad, checks
    checks += 1
    if not ok:
        bad += 1
        print('[bad] ' + what)
    else:
        print('[ok]  ' + what)


def png_rgb(path):
    """the RGB bytes of an 8-bit RGB PNG with filter 0 on every row (what texc writes)"""
    data = open(path, 'rb').read()
    assert data[:8] == b'\x89PNG\r\n\x1a\n', 'not a PNG'
    pos, idat, w, h = 8, b'', 0, 0
    while pos < len(data):
        n, = struct.unpack('>I', data[pos:pos + 4])
        typ, body = data[pos + 4:pos + 8], data[pos + 8:pos + 8 + n]
        crc, = struct.unpack('>I', data[pos + 8 + n:pos + 12 + n])
        assert zlib.crc32(typ + body) == crc, 'chunk CRC'
        if typ == b'IHDR':
            w, h, depth, ctype = struct.unpack('>IIBB', body[:10])
            assert (depth, ctype) == (8, 2), 'not 8-bit RGB'
        elif typ == b'IDAT':
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    row = w * 3 + 1
    assert len(raw) == row * h
    out = bytearray()
    for y in range(h):
        assert raw[y * row] == 0, 'filter not 0'
        out += raw[y * row + 1:(y + 1) * row]
    return w, h, bytes(out)


def run(args):
    return subprocess.run([TEXC] + args, capture_output=True, text=True)


def mismatches(a, b):
    return sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3])


def box(rgb, w, h, ow, oh):
    """texc's --scale: the rounded mean of the source pixels in [ox*w//ow, (ox+1)*w//ow) x
    [oy*h//oh, (oy+1)*h//oh), per channel"""
    out = bytearray()
    for oy in range(oh):
        y0, y1 = oy * h // oh, (oy + 1) * h // oh
        for ox in range(ow):
            x0, x1 = ox * w // ow, (ox + 1) * w // ow
            n = (x1 - x0) * (y1 - y0)
            for c in range(3):
                t = sum(rgb[(y * w + x) * 3 + c] for y in range(y0, y1) for x in range(x0, x1))
                out.append((t + n // 2) // n)
    return bytes(out)


W, H = 384, 256
with tempfile.TemporaryDirectory() as d:
    raw = bytearray()
    for y in range(H):
        for x in range(W):
            raw += bytes((x & 255, y & 255, (x * 7 + y * 13) & 255, 0x5a))
    rgb = bytes(b for i, b in enumerate(raw) if i % 4 != 3)
    swapped = bytearray(rgb)
    swapped[0::3], swapped[2::3] = rgb[2::3], rgb[0::3]
    rawp = os.path.join(d, 'in.raw')
    open(rawp, 'wb').write(raw)
    atx = os.path.join(d, 't.atx')
    r = run(['--format', 'R8G8B8A8_UNORM', '--size', '%dx%d' % (W, H), '--levels', '1', '--in', rawp,
             '--out', atx, '--print'])
    check('texc tiles the input in SW_64KB_R_X (sw=27)', r.returncode == 0 and ' sw=27 ' in r.stdout)
    tiled = os.path.join(d, 't.bin')
    open(tiled, 'wb').write(open(atx, 'rb').read()[512:])
    lin = os.path.join(d, 'l.bin')
    open(lin, 'wb').write(raw)
    png = os.path.join(d, 'o.png')

    def detile(src, layout, pf, extra=()):
        if os.path.exists(png):
            os.unlink(png)
        r = run(['--detile', src, str(W), str(H), layout, str(W), pf, png] + list(extra))
        return r.returncode, (png_rgb(png) if r.returncode == 0 else None)

    rc, got = detile(tiled, 'tiled', RGBA)
    check('tiled R8G8B8A8: every pixel back in place', rc == 0 and got == (W, H, rgb))
    rc, got = detile(tiled, 'tiled', BGRA)
    check('tiled B8G8R8A8: red and blue swapped', rc == 0 and got == (W, H, bytes(swapped)))
    rc, got = detile(lin, 'linear', RGBA)
    check('linear R8G8B8A8: every pixel', rc == 0 and got == (W, H, rgb))

    # 10-bit (bit 56): the same dwords read as 2:10:10:10, each field to 8 bits rounded; computed here
    def ten(red_low):
        out = bytearray()
        for i in range(0, len(raw), 4):
            v = int.from_bytes(raw[i:i + 4], 'little')
            lo, mid, hi = v & 0x3ff, (v >> 10) & 0x3ff, (v >> 20) & 0x3ff
            for f in ((lo, mid, hi) if red_low else (hi, mid, lo)):
                out.append((f * 255 + 511) // 1023)
        return bytes(out)
    rc, got = detile(tiled, 'tiled', BGRA10)
    check('tiled 10-bit B8G8R8A8 (title F): every pixel, red in bits 20-29', rc == 0 and got == (W, H, ten(False)))
    rc, got = detile(lin, 'linear', RGBA10)
    check('linear 10-bit R8G8B8A8: every pixel, red in bits 0-9', rc == 0 and got == (W, H, ten(True)))
    check('control: the 10-bit frame read as 8-bit is not its image',
          detile(tiled, 'tiled', BGRA)[1][2] != ten(False))
    check('control: a PQ format (0x8100070400000000) is refused (exit 1)',
          detile(tiled, 'tiled', '0x8100070400000000')[0] == 1)

    # controls
    rc, got = detile(tiled, 'tiled', RGBA, ('--control-sw', '26'))
    n = mismatches(got[2], rgb) if rc == 0 else -1
    check('control: SW_64KB_D_X puts pixels elsewhere (%d of %d differ)' % (n, W * H), n > 0)
    rc, got = detile(tiled, 'linear', RGBA)
    n = mismatches(got[2], rgb) if rc == 0 else -1
    check('control: the tiled bytes read as linear differ (%d of %d)' % (n, W * H), n > 0)
    check('control: the other pixel format is not the image', detile(tiled, 'tiled', BGRA)[1][2] != rgb)
    # --scale: a box filter, at 4 x 4 and at an uneven factor; the control drops rows
    for ow, oh in ((96, 64), (100, 70)):
        rc, got = detile(tiled, 'tiled', RGBA, ('--scale', '%dx%d' % (ow, oh)))
        check('--scale %dx%d: the box filter of every pixel' % (ow, oh),
              rc == 0 and got == (ow, oh, box(rgb, W, H, ow, oh)))
    rc, got = detile(tiled, 'tiled', RGBA, ('--scale', '96x64', '--control-scale', 'rows'))
    n = mismatches(got[2], box(rgb, W, H, 96, 64)) if rc == 0 else -1
    check('control: a scale that drops rows differs (%d of %d)' % (n, 96 * 64), n > 0)
    check('control: a scale larger than the frame is refused (exit 1)',
          detile(tiled, 'tiled', RGBA, ('--scale', '%dx%d' % (W + 1, H)))[0] == 1)
    short = os.path.join(d, 's.bin')
    open(short, 'wb').write(open(tiled, 'rb').read()[:-4])
    check('control: a truncated frame is refused (exit 1)', detile(short, 'tiled', RGBA)[0] == 1)

# the frame dump's size (videoout.c: w and h rounded up to 128, 4 bytes) against addrlib's surface
for w, h in ((3840, 2160), (1920, 1080), (200, 130)):
    r = run(['--format', 'R8G8B8A8_UNORM', '--size', '%dx%d' % (w, h), '--levels', '1', '--pattern',
             '--control-sw', '27', '--print'])
    size = next((int(t[5:]) for t in r.stdout.split() if t.startswith('size=')), -1)
    want = (w + 127) // 128 * 128 * ((h + 127) // 128 * 128) * 4
    check('frame dump size %dx%d: addrlib %d, videoout.c %d' % (w, h, size, want), size == want)

print('[detile] %d checks, %d bad' % (checks, bad))
sys.exit(1 if bad else 0)
