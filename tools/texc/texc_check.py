#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - texc against RADV (sdk/PROPOSAL-mips-tiling.md, step 2; README.md, "Checks").

    texc_check.py ./texc tests/graphics/desc_ref/radv_desc_tex.txt tests/graphics/desc_ref/radv_hic_tex.txt

1. Layout: for every `tex tiled ... view=0+N` line of radv_desc_tex.txt in a format texc writes,
   texc's SW_MODE (RADV's word 3 [24:20]), size and alignment are RADV's; for every `tex linear`
   line, texc --linear gives RADV's size, alignment, and each level's offset and row pitch
   (vkGetImageSubresourceLayout).
2. Bytes: for every line of radv_hic_tex.txt (RADV's host image copy of the known pattern), texc
   --pattern gives the same SW_MODE, size, alignment and CRC-32 of the image's bytes; except where
   the board showed RADV's host image copy wrong (OPEN), which must still differ (and still agree on
   mode, size, alignment).
3. Controls, each must be seen: two texels of level 0 swapped (--control-swap) changes texc's CRC
   in every case at least 2 texels wide; another swizzle mode (--control-sw) changes it for every
   tiled case.
4. The --in path: the pattern written to a file and read back gives --pattern's bytes; --mips box
   gives the hand-computed means; a file of the wrong size is refused.
5. Refusals: each wrong request exits 1 with its reason.
Exit 0 if everything holds, 1 otherwise.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

FORMATS = {'R8G8B8A8_UNORM': 4, 'B8G8R8A8_UNORM': 4, 'R8G8B8A8_SRGB': 4, 'R8_UNORM': 1, 'R8G8_UNORM': 2}
FAILS = []
# Where RADV's host image copy is wrong (README.md, "Where RADV's host image copy is wrong"):
# (format, SW_MODE). Found 2026-11-05: the same elements in another order (256-byte blocks swapped),
# the same mode, size and alignment. The board read texc's bytes right and RADV's wrong (run
# 20261105-173200-phase3-atxprobe). The difference must still be there: if a Mesa update makes the
# two equal, that is news to record, not a silent pass.
OPEN = {('R8G8_UNORM', 27)}


def fail(msg):
    FAILS.append(msg)
    print('[FAIL] ' + msg)


def texc(exe, *args, expect=0):
    r = subprocess.run([exe] + list(args), capture_output=True, text=True)
    if r.returncode != expect:
        fail('texc %s: exit %d, expected %d (%s)' % (' '.join(args), r.returncode, expect, r.stderr.strip()))
        return None
    return r


ATX = re.compile(r'^atx +(\S+) (\d+)x(\d+) levels=(\d+) sw=(\d+) size=(\d+) align=(\d+) crc=([0-9a-f]{8})(.*)$')


def atx_line(exe, fmt, w, h, levels, *extra):
    r = texc(exe, '--format', fmt, '--size', '%dx%d' % (w, h), '--levels', str(levels), '--print', *extra)
    if r is None:
        return None
    m = ATX.match(r.stdout.strip())
    if not m:
        fail('texc printed %r' % r.stdout)
        return None
    lv = [tuple(int(v) for v in re.match(r'L\d+=(\d+)\+(\d+)/(\d+)', t).groups()) for t in m.group(9).split()]
    return {'sw': int(m.group(5)), 'size': int(m.group(6)), 'align': int(m.group(7)), 'crc': m.group(8), 'levels': lv}


def pattern_byte(level, x, y, c):
    """tex_pattern.h ariel_tex_pattern_byte(), the same arithmetic in 32 bits."""
    M = 0xFFFFFFFF
    h = ((level * 0x9E3779B1) ^ (x * 0x85EBCA77) ^ (y * 0xC2B2AE3D) ^ (c * 0x27D4EB2F) ^ 0xA5A5A5A5) & M
    h ^= h >> 16
    h = (h * 0x85EBCA6B) & M
    h ^= h >> 13
    h = (h * 0xC2B2AE35) & M
    h ^= h >> 16
    return h & 0xFF


def dim(d, level):
    return max(d >> level, 1)


def main():
    exe, desc_ref, hic_ref = sys.argv[1:4]
    n = {'layout_tiled': 0, 'layout_linear': 0, 'bytes': 0, 'open': 0, 'swap': 0, 'sw': 0, 'skipped_fmt': 0}

    # 1. layouts against radv_desc_tex.txt
    desc_re = re.compile(r'^tex +(linear|tiled) (\S+) (\d+)x(\d+) levels=(\d+) view=0\+\d+ va=\S+ size=(\d+) '
                         r'align=(\d+)(.*?): (\S+) (\S+) (\S+) (\S+)')
    for line in open(desc_ref):
        m = desc_re.match(line)
        if not m:
            continue
        kind, fmt, w, h, levels, size, align = m.group(1), m.group(2), *map(int, m.group(3, 4, 5, 6, 7))
        if fmt not in FORMATS:
            n['skipped_fmt'] += 1
            continue
        sw = (int(m.group(12), 16) >> 20) & 31
        got = atx_line(exe, fmt, w, h, levels, '--pattern', *(['--linear'] if kind == 'linear' else []))
        if got is None:
            continue
        what = '%s %s %dx%d/%d' % (kind, fmt, w, h, levels)
        if (got['sw'], got['size'], got['align']) != (sw, size, align):
            fail('%s: texc sw %d size %d align %d, RADV %d %d %d' % (what, got['sw'], got['size'], got['align'],
                                                                     sw, size, align))
        if kind == 'linear':
            radv = [tuple(map(int, t.split('=')[1].split('/'))) for t in m.group(8).split()]
            mine = [(o, p) for (o, s, p) in got['levels']]
            if mine != radv:
                fail('%s: texc levels %s, RADV %s' % (what, mine, radv))
            n['layout_linear'] += 1
        else:
            n['layout_tiled'] += 1

    # 2. bytes against RADV's host image copy; 3. the controls
    hic_re = re.compile(r'^hic +(\S+) (\d+)x(\d+) levels=(\d+) sw=(\d+) size=(\d+) align=(\d+) crc=([0-9a-f]{8})$')
    for line in open(hic_ref):
        m = hic_re.match(line)
        if not m:
            continue
        fmt, (w, h, levels, sw, size, align), crc = m.group(1), map(int, m.group(2, 3, 4, 5, 6, 7)), m.group(8)
        what = '%s %dx%d/%d' % (fmt, w, h, levels)
        got = atx_line(exe, fmt, w, h, levels, '--pattern')
        if got is None:
            continue
        if (got['sw'], got['size'], got['align']) != (sw, size, align):
            fail('%s: texc sw %d size %d align %d, RADV %d %d %d' %
                 (what, got['sw'], got['size'], got['align'], sw, size, align))
        elif (fmt, sw) in OPEN:
            # RADV's host image copy is wrong here (the board): the difference must still be there
            if got['crc'] == crc:
                fail('%s: texc now EQUALS RADV\'s host image copy: the recorded difference is gone, update OPEN' % what)
            else:
                n['open'] += 1
        elif got['crc'] != crc:
            fail('%s: texc crc %s, RADV\'s host image copy %s' % (what, got['crc'], crc))
        else:
            n['bytes'] += 1
        if w >= 2:
            c = atx_line(exe, fmt, w, h, levels, '--pattern', '--control-swap')
            if c and c['crc'] == got['crc']:
                fail('%s: control --control-swap NOT seen (same CRC)' % what)
            elif c:
                n['swap'] += 1
        if sw:
            other = '22' if sw != 22 else '27'
            c = atx_line(exe, fmt, w, h, levels, '--pattern', '--control-sw', other)
            if c and (c['crc'] == got['crc'] or c['sw'] == sw):
                fail('%s: control --control-sw %s NOT seen' % (what, other))
            elif c:
                n['sw'] += 1
    if n['bytes'] + n['open'] != 50 or n['layout_tiled'] != 50 or n['layout_linear'] != 50:
        fail('cases: %d + %d open bytes, %d tiled and %d linear layouts (50 each expected)' %
             (n['bytes'], n['open'], n['layout_tiled'], n['layout_linear']))

    # 4. the --in path
    with tempfile.TemporaryDirectory() as d:
        w, h, levels, bpp = 300, 7, 4, 2
        raw = bytearray()
        for lv in range(levels):
            for y in range(dim(h, lv)):
                for x in range(dim(w, lv)):
                    raw += bytes(pattern_byte(lv, x, y, c) for c in range(bpp))
        f = os.path.join(d, 'p.raw')
        open(f, 'wb').write(raw)
        a = atx_line(exe, 'R8G8_UNORM', w, h, levels, '--in', f)
        b = atx_line(exe, 'R8G8_UNORM', w, h, levels, '--pattern')
        if not a or not b or a['crc'] != b['crc']:
            fail('--in: the pattern read from a file gives another image than --pattern')
        texc(exe, '--format', 'R8G8_UNORM', '--size', '300x7', '--levels', '4', '--in', f, '--print', '--mips', 'box',
             expect=1)   # the file holds four levels, --mips box wants level 0 only: refused by its size
        # --mips box by hand: R8 3x2 level 0 [[10, 20, 30], [40, 50, 61]] -> level 1 (1x1):
        # texels (0,0) (1,0) (0,1) (1,1) = 10 + 20 + 40 + 50 = 120, (120 + 2) / 4 = 30
        # R8 2x2 [[0, 1], [2, 4]] -> (7 + 2) / 4 = 2 (rounded down from 2.25)
        for (w, h, l0, want) in ((3, 2, [10, 20, 30, 40, 50, 61], 30), (2, 2, [0, 1, 2, 4], 2)):
            f = os.path.join(d, 'm.raw')
            open(f, 'wb').write(bytes(l0))
            out = os.path.join(d, 'm.atx')
            r = texc(exe, '--format', 'R8_UNORM', '--size', '%dx%d' % (w, h), '--levels', '2', '--linear', '--in', f,
                     '--mips', 'box', '--out', out, '--print')
            if r is None:
                continue
            blob = open(out, 'rb').read()
            lv = ATX.match(r.stdout.strip()).group(9).split()
            off1 = int(re.match(r'L1=(\d+)', lv[1]).group(1))
            got = blob[512 + off1]
            if got != want:
                fail('--mips box %dx%d: level 1 = %d, by hand %d' % (w, h, got, want))
            off0, pitch0 = map(int, re.match(r'L0=(\d+)\+\d+/(\d+)', lv[0]).groups())   # smallest level first
            b0 = 512 + off0
            if list(blob[b0:b0 + w]) != l0[:w] or list(blob[b0 + pitch0:b0 + pitch0 + w]) != l0[w:]:
                fail('--mips box %dx%d: level 0 not the input' % (w, h))
            hdr = struct.unpack_from('<4I', blob, 0)
            if hdr[0] != 0x31585441 or hdr[1] != 1:
                fail('the .atx header starts with %r' % (hdr,))

    # 5. refusals, each for its reason
    refusals = [
        (['--size', '4x4', '--pattern', '--print'], '--format is required'),
        (['--format', 'R32_SFLOAT', '--size', '4x4', '--pattern', '--print'], 'not supported'),
        (['--format', 'R8_UNORM', '--size', '0x4', '--pattern', '--print'], 'outside 1..16384'),
        (['--format', 'R8_UNORM', '--size', '16385x1', '--pattern', '--print'], 'outside 1..16384'),
        (['--format', 'R8_UNORM', '--size', '4by4', '--pattern', '--print'], 'WIDTHxHEIGHT'),
        (['--format', 'R8_UNORM', '--size', '256x256', '--levels', '10', '--pattern', '--print'], '(1..9)'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--levels', '0', '--pattern', '--print'], '(1..3)'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--levels', 'two', '--pattern', '--print'], 'a number or full'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--print'], 'exactly one of --in FILE and --pattern'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--pattern', '--in', 'x', '--print'], 'exactly one of'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--pattern', '--mips', 'box', '--print'], 'needs --in'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--in', '/nonexistent', '--mips', 'kaiser', '--print'],
         'only box'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--in', '/nonexistent', '--print'], 'cannot open'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--pattern'], 'nothing to do'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--pattern', '--linear', '--control-sw', '22', '--print'],
         'for a tiled chain'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--pattern', '--control-sw', '9', '--print'], '22, 26 or 27'),
        (['--format', 'R8_UNORM', '--size', '1x4', '--pattern', '--control-swap', '--print'], 'at least 2 texels'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--pattern', '--control-swap', '--out', '/tmp/x.atx'],
         'never written'),
        (['--format', 'R8_UNORM', '--size', '4x4', '--pattern', '--print', '--bogus'], 'unknown argument'),
        (['--format', 'R8_UNORM', '--size'], 'needs a value'),
    ]
    for args, why in refusals:
        r = texc(exe, *args, expect=1)
        if r is not None and why not in r.stderr:
            fail('refusal %s: reason %r, expected it to say %r' % (' '.join(args), r.stderr.strip(), why))

    print('[texc_check] layouts = RADV: %d tiled, %d linear (%d R32_SFLOAT lines not texc formats); bytes = RADV\'s '
          'host image copy: %d, RADV wrong (board), still different: %d; controls seen: swap %d, other mode %d; --in / --mips box by '
          'hand; %d refusals' % (n['layout_tiled'], n['layout_linear'], n['skipped_fmt'], n['bytes'], n['open'], n['swap'],
                                 n['sw'], len(refusals)))
    if FAILS:
        print('[texc_check] %d failure(s)' % len(FAILS))
        return 1
    print('[ok] texc_check')
    return 0


if __name__ == '__main__':
    sys.exit(main())
