#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Phase 5: compare.py against synthetic CSVs whose answers are known.

    compare_test.py        (make -C tools/radv-compare check)

Case 1: every period is exact, so the derivations must give the values put in: Ariel 43 ns per
draw, RADV matched 25 ns; per layer 84.4 / 214.4 us (Ariel) and 80 / 200 us (RADV); the ALU the
same on both sides with a 0.1 us spread. The table must say "differs" for the draw cost and
"equal within the tolerance" for the ALU. The MAX layer with one frame in flight (Ariel only):
162 us per layer inside every frame, frames apart by a gap that grows (it must not leak in); its
control: rep b's <csv>.layers.csv removed leaves that cell empty.
Case 2 (control): RADV's ALU 1 % slower with a 0.1 us spread: compare.py must refuse (exit 3).
Case 5: RADV's ALU 0.3 % slower (beyond 3x the spread, inside the code-placement band): the table
is printed with the note; its control: 0.7 % (beyond the band) is refused (exit 3).
Case 3 (control): a CSV missing (vkm-alu-b.csv): the ALU control cannot run (exit 1).
Case 4: tests/plans/radv-final.tests writes exactly the CSVs compare.py reads (and a control that a
missing case is seen).
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FRAMES = 300


def write(d, name, period_ns, length_ns=None):
    """frames back to back: bottom k = t0 + k * period; top = bottom - length (an interval)"""
    with open(os.path.join(d, name + '.csv'), 'w', newline='') as f:
        f.write('frame,cpu_begin_ns,cpu_submit_ns,gpu_begin_ns,gpu_end_ns,flip_ns\n')
        t0 = 10_000_000_000
        for k in range(FRAMES):
            end = t0 + k * period_ns
            beg = end - (length_ns if length_ns is not None else period_ns // 2)
            f.write(f'{k},{k},{k},{beg},{end},\n')


def layers(d, name, step_ns, frames=60, k=64):
    """<name>.csv plus <name>.csv.layers.csv: layer i of frame f completes at fill + 500 us + i * step;
    frames 2 ms apart plus a gap that grows with the frame (as measured with one in flight), which
    the derivation must not see (only l_i - l_(i-1) inside a frame)"""
    write(d, name, 2_000_000)
    with open(os.path.join(d, name + '.csv.layers.csv'), 'w', newline='') as f:
        f.write('frame,gpu_fill_ns,' + ','.join(f'l{i}_ns' for i in range(k)) + '\n')
        for fr in range(frames):
            fill = 10_000_000_000 + fr * (k * step_ns + 2_000_000) + fr * fr * 1000
            f.write(f'{fr},{fill},' + ','.join(str(fill + 500_000 + i * step_ns) for i in range(k)) + '\n')


def scene(d, sides, alu_vkm_us=18181.4):
    for side, per_draw, opaque, mx in sides:
        for rep, jitter in (('a', 0), ('b', 2)):
            for n in (4096, 16384):
                inst = 170_000 + jitter
                write(d, f'{side}-cu-inst-{n}-{rep}', inst)
                write(d, f'{side}-cu-draws-{n}-{rep}', inst + per_draw * n)
            for m, per in (('opaque', opaque), ('max', mx)):
                write(d, f'{side}-od-{m}-16-{rep}', 300_000 + 16 * per + jitter)
                write(d, f'{side}-od-{m}-64-{rep}', 300_000 + 64 * per + jitter)
            if side == 'ariel':
                layers(d, f'ariel-od-max1-64-{rep}', 162_000 + jitter)
        alu = 18181.4 if side == 'ariel' else alu_vkm_us
        if side in ('ariel', 'vkm'):
            write(d, f'{side}-alu-a', 25_000_000, int(alu * 1000))
            write(d, f'{side}-alu-b', 25_000_000, int(alu * 1000) + 100)


def run(d):
    p = subprocess.run([sys.executable, '-I', os.path.join(HERE, 'compare.py'), d], capture_output=True, text=True)
    return p.returncode, p.stdout


def main():
    bad = 0
    with tempfile.TemporaryDirectory() as d:
        scene(d, [('ariel', 43, 84_400, 214_400), ('vkm', 25, 80_000, 200_000)])
        rc, out = run(d)
        want = ['ALU control', 'equal within the tolerance', 'per draw, N = 4096  Ariel (PS5 VS form)  43.00 ns  43.00 ns',
                'per draw, N = 4096  RADV matched  25.00 ns  25.00 ns  0.00 ns  -18.00 ns (-41.9 %)  0.00 ns  differs',
                'per layer, opaque  Ariel (PS5 VS form)  84400.00 ns', 'per layer, max  RADV matched  200000.00 ns',
                'per layer, max, one frame in flight  Ariel (PS5 VS form)  162000.00 ns  162002.00 ns  2.00 ns  (reference)']
        miss = [w for w in want if w not in out]
        print(f"[{'ok' if rc == 0 and not miss else 'FAIL'}] case 1: known values derived, exit {rc}")
        for w in miss:
            print(f'  missing: {w}')
        bad += rc != 0 or bool(miss)
    with tempfile.TemporaryDirectory() as d:
        scene(d, [('ariel', 43, 84_400, 214_400), ('vkm', 25, 80_000, 200_000)])
        os.remove(os.path.join(d, 'ariel-od-max1-64-b.csv.layers.csv'))
        rc, out = run(d)
        ok = rc == 0 and 'per layer, max, one frame in flight  Ariel (PS5 VS form)  162000.00 ns  -  -' in out
        print(f"[{'ok' if ok else 'FAIL'}] case 1 control: rep b's layers.csv missing: that cell is empty, exit {rc}")
        bad += not ok
    with tempfile.TemporaryDirectory() as d:
        scene(d, [('ariel', 43, 84_400, 214_400), ('vkm', 25, 80_000, 200_000)], alu_vkm_us=18181.4 * 1.01)
        rc, out = run(d)
        ok = rc == 3 and 'nothing else is read' in out and 'per draw' not in out
        print(f"[{'ok' if ok else 'FAIL'}] case 2 (control): RADV's ALU 1 % off: refused with exit {rc}")
        bad += not ok
    with tempfile.TemporaryDirectory() as d:
        scene(d, [('ariel', 43, 84_400, 214_400), ('vkm', 25, 80_000, 200_000)], alu_vkm_us=18181.4 * 1.003)
        rc, out = run(d)
        ok = rc == 0 and 'inside the code-placement band' in out and 'per draw, N = 4096' in out
        print(f"[{'ok' if ok else 'FAIL'}] case 5: RADV's ALU 0.3 % off (beyond 3x the spread, inside the placement band): "
              f"table printed with the note, exit {rc}")
        bad += not ok
    with tempfile.TemporaryDirectory() as d:
        scene(d, [('ariel', 43, 84_400, 214_400), ('vkm', 25, 80_000, 200_000)], alu_vkm_us=18181.4 * 1.007)
        rc, out = run(d)
        ok = rc == 3 and 'beyond the code-placement band' in out
        print(f"[{'ok' if ok else 'FAIL'}] case 5 control: 0.7 % off (just beyond the band): refused with exit {rc}")
        bad += not ok
    with tempfile.TemporaryDirectory() as d:
        scene(d, [('ariel', 43, 84_400, 214_400), ('vkm', 25, 80_000, 200_000)])
        os.remove(os.path.join(d, 'vkm-alu-b.csv'))
        rc, out = run(d)
        ok = rc == 1 and 'needs both repetitions' in out
        print(f"[{'ok' if ok else 'FAIL'}] case 3 (control): a repetition's ALU CSV missing: refused with exit {rc}")
        bad += not ok
    # case 4: the closing plan writes exactly the CSVs compare.py reads (no case missing, none extra)
    plan = os.path.join(HERE, '..', '..', 'tests', 'plans', 'radv-final.tests')
    with open(plan) as f:
        got = set(re.findall(r'--csv "\$ARIEL_TESTS_DIR/([^"]+)\.csv"', f.read()))
    want = set()
    for rep in ('a', 'b'):
        want |= {f'{s}-alu-{rep}' for s in ('ariel', 'vkm')}
        want.add(f'ariel-od-max1-64-{rep}')
        want |= {f'{s}-od-{m}-{k}-{rep}' for s in ('ariel', 'vkm', 'vks') for m in ('opaque', 'max') for k in (16, 64)}
        want |= {f'{s}-cu-{mo}-{n}-{rep}' for s in ('ariel', 'ariel-rvs', 'vkm', 'vks')
                 for mo in ('inst', 'draws') for n in (4096, 16384)}
    ok = got == want
    print(f"[{'ok' if ok else 'FAIL'}] case 4: tests/plans/radv-final.tests writes the {len(want)} CSVs compare.py reads"
          + ('' if ok else f': missing {sorted(want - got)}, extra {sorted(got - want)}'))
    bad += not ok
    # control for case 4: the same comparison sees one case removed
    ok = (got - {'vks-cu-draws-16384-b'}) != want
    print(f"[{'ok' if ok else 'FAIL'}] case 4 control: a plan without vks-cu-draws-16384-b would be seen")
    bad += not ok
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
