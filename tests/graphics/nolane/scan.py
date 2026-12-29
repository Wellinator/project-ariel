#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - tools/shader_export_scan.py on nolane_test's own pixel shaders, read from the
blobs the test loads.

    scan.py nolane_*_fs.asb

Every path of every program must pass an export with done before its s_endpgm ("clean"), and no other note but
`empty-done` (every format is given as not 0: nolane_check has each form's own). Two controls per program: done cleared in its last export, and that export replaced by s_nop, must
both be "flagged". Exit 1 on any difference. Run in ariel-dev:f44 (llvm-mc, llvm-objdump)."""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../tools'))
import shader_export_scan as scan  # noqa: E402

CODE_OFFSET = 32      # code_offset, code_bytes: sdk/include/ariel/shader.h
names, progs = [], []
for path in sys.argv[1:]:
    with open(path, 'rb') as f:
        blob = f.read()
    at, size = struct.unpack_from('<II', blob, CODE_OFFSET)
    code = blob[at:at + size]
    w = list(struct.unpack(f'<{len(code) // 4}I', code))
    if w[-3] >> 26 != 0x3e or not w[-3] >> 11 & 1 or w[-1] != 0xbf810000:
        sys.exit(f'[FAIL] {path}: does not end with an export with done and s_endpgm')
    for what, end in (('', w[-3:]), (', control: no done', [w[-3] & ~(1 << 11), w[-2], w[-1]]),
                      (', control: no export', [0xbf800000, 0xbf800000, w[-1]])):
        names.append((os.path.basename(path) + what, 'flagged' if what else 'clean'))
        progs.append((struct.pack(f'<{len(w)}I', *w[:-3], *end), scan.PIXEL, {scan.COL_FORMAT: 0x44444, scan.Z_FORMAT: 9}))
bad = not progs
for (name, want), r in zip(names, scan.analyse([(c, t, dict(cx)) for c, t, cx in progs])):
    ok = r['result'] == want and (want != 'clean' or set(r['notes']) <= {'empty-done'})
    bad |= not ok
    print(f'[{"ok" if ok else "FAIL"}] {name}: {r["result"]}, {r["ends"]} s_endpgm {r["notes"] or ""}')
print(f'[scan] {len(names) // 3} programs')
sys.exit(bad)
