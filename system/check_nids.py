#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - checks Ariel's NID table (system/libs/nid_table.c): every entry's NID is the hash
of its name (tools/ps5scan/ps5scan.py nid(), AnyPS5 6c1efc7 NidCompute.cpp), and the C function
it points to has the same name (or, for a data object, "ariel_" + the name without leading
underscores, or "ariel_libc_" + it where that name is taken). Run by `make -C system check`. Exit 0 ok, 1 a mismatch."""
import os
import re
import sys

sys.dont_write_bytecode = True   # never leave a .pyc next to tools/ps5scan
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'tools', 'ps5scan'))
import ps5scan  # noqa: E402

ROW = re.compile(r'\{\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]+)",\s*\(void \*\)&?(\w+)\s*\}')
src = open(os.path.join(HERE, 'libs', 'nid_table.c'), encoding='utf-8').read()
rows = ROW.findall(src)
bad = 0
for lib, nid, name, fn in rows:
    want = ps5scan.nid(name)
    # 'ariel_libc_' when 'ariel_' + the name is taken (libc's exit; libkernel's _exit is ariel_exit)
    if want != nid or fn not in (name, 'ariel_' + name.lstrip('_'), 'ariel_libc_' + name.lstrip('_')):
        print(f'[bad] {lib} {nid} {name} -> {fn}: the hash of the name is {want}')
        bad += 1
# control: the check must see a wrong NID
if ps5scan.nid('sceKernelGetProcParam') != '959qrazPIrg' or ps5scan.nid('sceKernelGetProcParamX') == '959qrazPIrg':
    print('[bad] the hash itself is wrong (control)')
    bad += 1
print(f'[nids] {len(rows)} entries, {bad} wrong')
sys.exit(1 if bad or not rows else 0)
