#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - test plan lint.

    plan_lint.py PLAN.tests [PLAN.tests ...]
    plan_lint.py --self-test

The board runner reads each plan line with `IFS='|' read -r name mode tmo cmd question`
(tools/remote/ariel-run.sh), so a '|' inside the command (a pipe, `||`) silently moves the rest of
the command into the visual question: the command is cut short and the runner then waits for an
answer at the board's keyboard. Found 2026-11-05 (run 20261105-150727-phase3-blendprobe hung there;
the 13 `ngg-ab-*` A/B cases of tests/plans/graphics.tests had the same `|| exit 3` and had never run).

Checks, per non-comment line: exactly 5 fields; a name; a mode in {gfx-ok, kms}; a positive integer
timeout; a command. Exit 0 if every plan passes, 1 otherwise.
--self-test: a line with `||` in the command must be refused, a well-formed one accepted (control).
"""
import sys

MODES = {'gfx-ok', 'kms'}


def check_line(line):
    f = line.rstrip('\n').split('|')
    if len(f) != 5:
        return '%d fields, expected 5 (a "|" inside the command?)' % len(f)
    name, mode, tmo, cmd = (x.strip() for x in f[:4])
    if not name:
        return 'no name'
    if mode not in MODES:
        return 'mode %r not in %s' % (mode, sorted(MODES))
    if not tmo.isdigit() or int(tmo) <= 0:
        return 'timeout %r is not a positive integer' % tmo
    if not cmd:
        return 'no command'
    return None


def lint(path):
    bad = 0
    with open(path, encoding='utf-8') as fh:
        for i, line in enumerate(fh, 1):
            t = line.strip()
            if not t or t.startswith('#'):
                continue
            why = check_line(line)
            if why:
                bad += 1
                print('%s:%d: %s' % (path, i, why))
    return bad


def main(argv):
    if argv == ['--self-test']:
        good = 'a | gfx-ok | 60 | if [ "$x" != "$y" ]; then exit 3; fi |\n'
        broken = 'a | gfx-ok | 60 | [ "$x" = "$y" ] || exit 3 |\n'
        ok = check_line(good) is None and check_line(broken) is not None
        print('[%s] plan_lint self-test: a well-formed line accepted, a "||" in the command refused'
              % ('ok' if ok else 'ERROR'))
        return 0 if ok else 1
    if not argv:
        print(__doc__)
        return 1
    bad = sum(lint(p) for p in argv)
    print('[%s] plan_lint: %d plan(s), %d bad line(s)' % ('ok' if not bad else 'ERROR', len(argv), bad))
    return 0 if not bad else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
