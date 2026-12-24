#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-test of tools/claims.py on a temporary claims file (nothing under private/ is touched).

    claims_test.py            the checks; exit 0 when all pass
    claims_test.py --control  the same checks with ARIEL_CLAIMS_CTL=no-overlap, which makes
                              `claim` accept an overlapping claim: the checks must FAIL (exit 0
                              when they do), which proves they see a double claim.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def run(env, *args):
    p = subprocess.run([sys.executable, '-I', os.path.join(HERE, 'claims.py')] + list(args),
                       capture_output=True, text=True, env=env)
    return p.returncode, p.stdout + p.stderr


def checks(env, tmp):
    f = os.path.join(tmp, 'claims.tsv')
    cov = os.path.join(tmp, 'cov.tsv')
    with open(cov, 'w', encoding='utf-8', newline='\n') as o:
        o.write('class\tlibrary\tnid\tname\tkind\ttitles\tslots\tmodules\n')
        for lib, nid in (('libA', 'n1'), ('libA', 'n2'), ('libB', 'n3'), ('libB', 'n4'), ('libC', 'n5')):
            o.write('A\t%s\t%s\tname\tfunc\tE\t1\teboot.bin\n' % (lib, nid))
    res = []

    def ok(what, cond):
        res.append(cond)
        print('%s  %s' % ('PASS' if cond else 'FAIL', what))

    rc, _ = run(env, '--file', f, 'claim', 'libA', '--track', 't1')
    ok('a free library is claimed', rc == 0)
    rc, out = run(env, '--file', f, 'claim', 'libA', '--track', 't2')
    ok('a whole-library claim refuses another track', rc == 1 and 'REFUSED' in out)
    rc, out = run(env, '--file', f, 'claim', 'libA', '--nids', 'n2', '--track', 't2')
    ok('it refuses a NID claim by another track too', rc == 1 and 'REFUSED' in out)
    rc, _ = run(env, '--file', f, 'claim', 'libB', '--nids', 'n3', '--track', 't1')
    ok('a NID claim is accepted', rc == 0)
    rc, _ = run(env, '--file', f, 'claim', 'libB', '--nids', 'n4', '--track', 't2')
    ok('another track may claim other NIDs of that library', rc == 0)
    rc, out = run(env, '--file', f, 'claim', 'libB', '--nids', 'n3,n9', '--track', 't2')
    ok('but not an overlapping NID', rc == 1 and 'REFUSED' in out)
    rc, out = run(env, '--file', f, 'check', cov, '--track', 't2')
    rows = {l.split()[0]: l.split() for l in out.splitlines() if l.startswith('lib') and not l.startswith('library')}
    ok('check: libA is all held by t1 (free 0, mine 0, t1 2)',
       rows.get('libA', [])[1:] == ['0', '0', 't1', '2'])
    ok('check: libB is split (mine 1, t1 1)', rows.get('libB', [])[1:] == ['0', '1', 't1', '1'])
    ok('check: libC is free', rows.get('libC', [])[1:3] == ['1', '0'])
    rc, _ = run(env, '--file', f, 'release', 'libA', '--commit', 'abc1234', '--track', 't1')
    ok('release by the holder', rc == 0)
    rc, _ = run(env, '--file', f, 'release', 'libA', '--track', 't2')
    ok('release by a track without a claim fails', rc == 1)
    rc, _ = run(env, '--file', f, 'claim', 'libA', '--track', 't2')
    ok('a landed library can be claimed again (what is left of it)', rc == 0)
    rc, out = run(env, '--file', f, 'list')
    ok('list shows the landed row with its commit', rc == 0 and 'landed' in out and 'abc1234' in out)
    ok('no lock file is left', not os.path.exists(f + '.lock'))
    return all(res), len(res)


def main():
    control = '--control' in sys.argv[1:]
    env = dict(os.environ)
    env.pop('ARIEL_CLAIMS', None)
    env.pop('ARIEL_CLAIMS_CTL', None)
    if control:
        env['ARIEL_CLAIMS_CTL'] = 'no-overlap'
    with tempfile.TemporaryDirectory() as tmp:
        good, n = checks(env, tmp)
    if control:
        print('claims_test control: the checks %s with overlap accepted' %
              ('FAILED as they must' if not good else 'still pass: THE TEST IS BLIND'))
        return 0 if not good else 1
    print('claims_test: %d checks, %s' % (n, 'all pass' if good else 'FAILURES'))
    return 0 if good else 1


if __name__ == '__main__':
    sys.exit(main())
