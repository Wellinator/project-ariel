#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Phase 5: a compute blob with its code moved by N s_nop at the entry.

    asb_shift.py IN.asb N OUT.asb
    asb_shift.py --check       (make -C tools/radv-compare check)

Why (tools/radv-compare/README/locked-run.md, "The locked run and the ALU control"): RADV's build of tests/perf/alu.comp places the loop at
byte 184 of the code (8 bytes before a 64-byte line: 4 lines), Ariel's alu_aco.asb at byte 192
(aligned: 3 lines). Inserting N `s_nop 0` (0xbf800000, the word ACO itself emits before the loop)
at the entry moves every instruction by 4 N bytes and changes nothing else: every branch is
relative (SOPP simm16), and the code reads no PC. N = 14 puts the loop at 248 = 184 mod 64,
RADV's placement in a 64-byte line; N = 16 at 256, aligned again (the control: equal to the original);
N = 62 at 440 = 184 mod 256, RADV's offset in a 256-byte block.

The header fields that change: code_bytes, code_crc32 and header_crc32 (sdk/include/ariel/shader.h,
ARIEL_ASB_COMMON_FIELDS words 9 and 10, the last word of the header). The CRC is the one
sdk/src/shader.c ariel_crc32() checks; --check proves this script's CRC equals the original blob's
fields before it trusts its own (the control), and that the shifted code is the original's words
after N nops.
"""
import os
import struct
import sys
import zlib

NOP = 0xBF800000
HERE = os.path.dirname(os.path.abspath(__file__))


def fields(b):
    w = struct.unpack_from('<12I', b, 0)
    return {'magic': w[0], 'header_bytes': w[2], 'code_offset': w[8], 'code_bytes': w[9], 'code_crc32': w[10]}


def crc_ok(b):
    f = fields(b)
    code = b[f['code_offset']:f['code_offset'] + f['code_bytes']]
    hcrc = struct.unpack_from('<I', b, f['header_bytes'] - 4)[0]
    return (zlib.crc32(code) == f['code_crc32'], zlib.crc32(b[:f['header_bytes'] - 4]) == hcrc)


def shift(b, n):
    f = fields(b)
    if f['magic'] != 0x31425341:
        raise ValueError('not an ASB1 blob')
    code = b[f['code_offset']:f['code_offset'] + f['code_bytes']]
    new = struct.pack('<I', NOP) * n + code
    h = bytearray(b[:f['code_offset']])
    struct.pack_into('<2I', h, 36, len(new), zlib.crc32(new))
    struct.pack_into('<I', h, f['header_bytes'] - 4, zlib.crc32(bytes(h[:f['header_bytes'] - 4])))
    return bytes(h) + new


def check():
    src = os.path.join(HERE, '..', '..', 'tests', 'perf', 'alu_aco.asb')
    b = open(src, 'rb').read()
    c, h = crc_ok(b)
    print(f"[{'ok' if c and h else 'FAIL'}] control: this script's CRC-32 equals alu_aco.asb's code and header fields")
    bad = not (c and h)
    for n in (14, 16, 62):
        out = os.path.join(HERE, f'alu_aco_nop{n}.asb')
        s = open(out, 'rb').read()
        f, g = fields(b), fields(s)
        same = s == shift(b, n)
        body = s[g['code_offset'] + 4 * n:] == b[f['code_offset']:f['code_offset'] + f['code_bytes']]
        ok = same and body and all(crc_ok(s))
        print(f"[{'ok' if ok else 'FAIL'}] alu_aco_nop{n}.asb = alu_aco.asb with {n} s_nop at the entry (loop at byte {192 + 4 * n})")
        bad |= not ok
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ['--check']:
        return check()
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    b = open(sys.argv[1], 'rb').read()
    open(sys.argv[3], 'wb').write(shift(b, int(sys.argv[2])))
    return 0


if __name__ == '__main__':
    sys.exit(main())
