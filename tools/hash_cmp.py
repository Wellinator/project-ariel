#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - the images of two board runs compared by their [hash] lines.

    hash_cmp.py captures/RUN_A captures/RUN_B [--only PREFIX[,PREFIX...]] [--differ]

The test programs print, per iteration, `[hash] iteration K: color 0x........[, depth 0x........]`:
the CRC-32 of every byte of the color image (and of the raw depth surface). For every case that has
a log with [hash] lines in BOTH runs (tests/<case>.log), the two lists of lines must be equal: the
same images bit for bit, the pixels the per-pixel checks do not judge included.

Use: a change that must not alter any image (sdk/PROPOSAL-blend.md's condition: the default state
with SX_MRT0..7_BLEND_OPT = 0 against run 20261105-133125-phase3). Cases that exist in one run only,
or without [hash] lines, are listed and not judged. A/B cases (their logs hold only echoed hash
lines of two programs) compare the same way.

--only: judge only the cases whose name starts with one of the prefixes.
--differ: the control mode: exit 0 only if at least one common case DIFFERS (two runs known to draw
something else must not compare equal).
Exit 0: at least one common case and all of them equal (or, with --differ, some differ); 1 otherwise.
"""
import os
import re
import sys

ANSI = re.compile(r'\x1b\[[0-9;]*m')
HASH = re.compile(r'\[hash\].*')


def hashes(run):
    out = {}
    d = os.path.join(run, 'tests')
    if not os.path.isdir(d):
        return out
    for name in sorted(os.listdir(d)):
        if not name.endswith('.log'):
            continue
        with open(os.path.join(d, name), encoding='utf-8', errors='replace') as fh:
            lines = [m.group(0).strip() for m in (HASH.search(ANSI.sub('', x)) for x in fh) if m]
        if lines:
            out[name[:-4]] = lines
    return out


def main(argv):
    differ = '--differ' in argv
    argv = [a for a in argv if a != '--differ']
    only = None
    if '--only' in argv:
        k = argv.index('--only')
        only = tuple(argv[k + 1].split(','))
        del argv[k:k + 2]
    if len(argv) != 2:
        print(__doc__)
        return 1
    a, b = hashes(argv[0]), hashes(argv[1])
    common = [c for c in a if c in b and (only is None or c.startswith(only))]
    diff = [c for c in common if a[c] != b[c]]
    for c in diff:
        print('DIFFERENT %s' % c)
        for x, y in zip(a[c], b[c]):
            if x != y:
                print('    A: %s\n    B: %s' % (x, y))
        if len(a[c]) != len(b[c]):
            print('    %d lines in A, %d in B' % (len(a[c]), len(b[c])))
    only_a = sorted(c for c in a if c not in b)
    only_b = sorted(c for c in b if c not in a)
    print('%d case(s) with [hash] lines in both runs: %d equal, %d different' % (len(common), len(common) - len(diff),
                                                                               len(diff)))
    if only_a:
        print('only in A (%d, not judged): %s' % (len(only_a), ' '.join(only_a)))
    if only_b:
        print('only in B (%d, not judged): %s' % (len(only_b), ' '.join(only_b)))
    ok = bool(common) and (bool(diff) if differ else not diff)
    print('[%s] hash_cmp%s' % ('ok' if ok else 'ERROR', ' (control: the runs must differ)' if differ else ''))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
