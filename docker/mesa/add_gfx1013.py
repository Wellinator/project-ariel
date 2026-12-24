#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - add the BC-250 (gfx1013) entry to Mesa's drm-shim device table.

    add_gfx1013.py <mesa>/src/amd/common/amdgpu_devices.c gfx1013_device.inc

Mesa 26.2.6 knows CHIP_GFX1013 but has no drm-shim entry for it. gfx1013_device.inc is
the board's own amdgpu_dump_states output (README.md). It goes in as the last element of
amdgpu_devices[]; AMDGPU_GPU_ID=gfx1013 selects it.
"""
import sys

src, inc = sys.argv[1], sys.argv[2]
END = "\n};\n\nconst size_t num_amdgpu_devices"
s = open(src, encoding="utf-8", newline="").read()
if '.name = "gfx1013"' in s:
    sys.exit("add_gfx1013: the table already has a gfx1013 entry")
if s.count(END) != 1:
    sys.exit("add_gfx1013: the end of amdgpu_devices[] is not where expected (Mesa changed?)")
entry = open(inc, encoding="utf-8", newline="").read()
s = s.replace(END, "\n" + entry + END[1:])
open(src, "w", encoding="utf-8", newline="").write(s)
print("add_gfx1013: entry added")
