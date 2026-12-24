#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - every tri_blend_test command of a plan, checked on the CPU before the board.

    plan_blend_ref.py PLAN.tests [--bin ./tri_blend_test]

Runs each `./tests/graphics/tri_blend_test ARGS` found in the plan's commands (a line may hold several: the
A/B cases) as `tri_blend_test ARGS --ref-only`: no device, only the reference. It must exit 0: the
arguments parse, the SDK accepts the equation, no expected value lies on a rounding tie, and a
control's planted state is predicted to differ from the intended one by more than the tolerances
(tests/graphics/tri_blend_test.c). A plan line that would fail on the board for its inputs, not for the
hardware, is caught here.

Controls of this check (each must be refused by --ref-only, exit 1): inputs with a rounding tie,
and a control that cannot be seen (straight alpha with source alpha 1 against "blending off").
Exit 0 if every command passes and both controls are refused, 1 otherwise (or no command found).
"""
import re
import subprocess
import sys


def commands(path):
    out = []
    with open(path, encoding='utf-8') as fh:
        for i, line in enumerate(fh, 1):
            t = line.strip()
            if not t or t.startswith('#'):
                continue
            f = line.split('|')
            if len(f) < 4:
                continue
            for m in re.finditer(r'\./tests/graphics/tri_blend_test((?:\s+[^\s)&;|]+)*)', f[3]):
                out.append((i, f[0].strip(), m.group(1).split()))
    return out


def run(binary, args):
    return subprocess.run([binary] + args + ['--ref-only'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          universal_newlines=True)


def main(argv):
    binary = './tri_blend_test'
    if '--bin' in argv:
        k = argv.index('--bin')
        binary = argv[k + 1]
        del argv[k:k + 2]
    if len(argv) != 1:
        print(__doc__)
        return 1
    cmds = commands(argv[0])
    bad = 0
    for line, name, args in cmds:
        r = run(binary, args)
        if r.returncode != 0:
            bad += 1
            last = [x for x in r.stdout.splitlines() if x.startswith('[error]') or x.startswith('usage')][-1:]
            print('%s:%d: %s: tri_blend_test %s --ref-only exits %d: %s' % (argv[0], line, name, ' '.join(args),
                                                                         r.returncode, ' '.join(last)))
    tie = run(binary, ['--preset', 'alpha', '--src', '1,0,0.5,0.5'])
    unseen = run(binary, ['--preset', 'alpha', '--src', '1,0,1,1', '--control', 'off'])
    ctl = tie.returncode == 1 and 'rounding tie' in tie.stdout and unseen.returncode == 1 and 'cannot be seen' in unseen.stdout
    ok = cmds and not bad and ctl
    print('[%s] plan_blend_ref: %d tri_blend_test command(s) in %s, %d refused; controls (a rounding tie, a control '
          'that cannot be seen) %s' % ('ok' if ok else 'ERROR', len(cmds), argv[0], bad,
                                       'refused' if ctl else 'NOT refused'))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
