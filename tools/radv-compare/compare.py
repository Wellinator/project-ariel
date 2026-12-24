#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Phase 5: the comparison table of one run (sdk/PROPOSAL-radv-compare.md, 3-5).

    compare.py RUN_TESTS_DIR [--md]

Reads the frame CSVs (tests/perf/frame_csv.h: frame,cpu_begin_ns,cpu_submit_ns,gpu_begin_ns,
gpu_end_ns,flip_ns) that tests/plans/radv-final.tests writes, named

    <side>-<case>-<rep>.csv      side: ariel, ariel-rvs, vkm, vks      rep: a, b

  ariel      the SDK, its defaults (the VS in the PS5's form: NGG 64 per subgroup, CU mode)
  ariel-rvs  the SDK with RADV's VS form (tests/perf/cube_inst_vs_radv.asb: NGG 128, WGP mode)
  vkm        Vulkan on RADV, matched (linear color, RADV_DEBUG=nohiz,nonggc)
  vks        Vulkan on RADV, as shipped (optimal color with DCC, HTILE, NGG culling)

and derives, per side and repetition, only quantities the clears cancel out of (option 3):
  per draw  (P(draws N) - P(inst N)) / N for N = 4096 and 16384, P = the bottom-to-bottom
            period's p50 (cases cu-inst-N, cu-draws-N)
  per layer (P(64 layers) - P(16 layers)) / 48, opaque and MAX (cases od-opaque-K, od-max-K)
  per layer, max, one frame in flight
            Ariel only (case od-max1-64: overdraw --in-flight 1 --layer-ts): the p50, over every
            frame of <csv>.layers.csv (frame,gpu_fill_ns,l0_ns..l63_ns), of the intervals
            l_i - l_(i-1) for i >= 1. The MAX slope with 2 frames in flight depends on when the CP
            starts the next frame (tools/radv-compare/README/max-layer-roll.md, "What the context roll really does"); with one
            frame in flight every layer runs at one rate, so this is the structure-independent
            number. No other side writes it (the table prints "(reference)").
  alu      the dispatch interval's p50, TOP to BOTTOM (case alu; Ariel's alu_test --ts both
            writes that pair): THE CONTROL
The percentile is the sorted value at index round(p (n - 1)), the programs' rule.

Tolerance (option 4A): for a quantity compared between two sides, 3 x the larger of the two
sides' spreads |a - b| between the repetitions. A difference above it is reported as a
difference; below, as "equal within the tolerance". The ALU is the same code on both sides: if
Ariel and vkm differ by more than its tolerance AND by more than the code-placement band below,
the harness measures the sides differently and nothing else is read (the table is not printed;
exit 3).

The code-placement band (decided 2026-11-06 after the locked run refused, docs/DECISIONS.md,
tools/radv-compare/README/locked-run.md "The locked run and the ALU control"): the same ALU loop moved in memory changes
its time by up to PLACEMENT_BAND_PCT (Ariel's own blob with s_nop at the entry, the largest of
eight pairs: +0.575 %, 20261106-151402-phase5-alu-place; the aligned control equal). RADV places
its build of the loop elsewhere, so an ALU difference inside that band does not say the harness
differs; it says that differences below the band in shader-bound quantities cannot be attributed
to the driver. The table then prints that note.

Exit: 0 table printed, 1 usage / missing CSV, 3 the ALU control failed.
"""
import csv
import os
import sys

SIDES = ('ariel', 'ariel-rvs', 'vkm', 'vks')
SIDE_NAME = {
    'ariel': 'Ariel (PS5 VS form)',
    'ariel-rvs': "Ariel (RADV's VS form)",
    'vkm': 'RADV matched',
    'vks': 'RADV as shipped',
}
REPS = ('a', 'b')
PLACEMENT_BAND_PCT = 0.58   # the measured 0.575 % rounded up to the printed precision (see above)


def p50(v):
    v = sorted(v)
    return v[int(0.5 * (len(v) - 1) + 0.5)]


def rows(path):
    with open(path, newline='') as f:
        r = csv.DictReader(f)
        return [(int(x['gpu_begin_ns']), int(x['gpu_end_ns'])) for x in r]


def period_p50(path):
    """bottom to bottom of consecutive frames with both timestamps, in ns (the programs' [gpu period])"""
    rs = rows(path)
    per = [b[1] - a[1] for a, b in zip(rs, rs[1:]) if a[1] and b[1] and b[1] >= a[1]]
    if not per:
        raise ValueError(f'{path}: no frame pair')
    return p50(per)


def interval_p50(path):
    rs = rows(path)
    iv = [e - b for b, e in rs if b and e and e >= b]
    if not iv:
        raise ValueError(f'{path}: no interval')
    return p50(iv)


def layer_step_p50(path):
    """<path>.layers.csv: the p50 of l_i - l_(i-1), i >= 1, over every frame, in ns"""
    lp = path + '.layers.csv'
    if not os.path.exists(lp):
        raise Missing(lp)
    st = []
    with open(lp, newline='') as f:
        r = csv.reader(f)
        head = next(r)
        cols = [i for i, h in enumerate(head) if h.startswith('l') and h.endswith('_ns')]
        if len(cols) < 2:
            raise ValueError(f'{lp}: fewer than two layer columns')
        for row in r:
            v = [int(row[i]) for i in cols]
            st += [b - a for a, b in zip(v, v[1:]) if a and b and b >= a]
    if not st:
        raise ValueError(f'{lp}: no layer interval')
    return p50(st)


class Missing(Exception):
    pass


def csvpath(d, side, case, rep):
    p = os.path.join(d, f'{side}-{case}-{rep}.csv')
    if not os.path.exists(p):
        raise Missing(p)
    return p


def derive(d):
    """{quantity: {side: {rep: value}}}, values in ns; sides without the cases are left out."""
    q = {}

    def put(name, side, rep, val):
        q.setdefault(name, {}).setdefault(side, {})[rep] = val

    for side in SIDES:
        for rep in REPS:
            for n in (4096, 16384):
                try:
                    pi = period_p50(csvpath(d, side, f'cu-inst-{n}', rep))
                    pd = period_p50(csvpath(d, side, f'cu-draws-{n}', rep))
                except Missing:
                    continue
                put(f'per draw, N = {n}', side, rep, (pd - pi) / n)
            for m in ('opaque', 'max'):
                try:
                    p16 = period_p50(csvpath(d, side, f'od-{m}-16', rep))
                    p64 = period_p50(csvpath(d, side, f'od-{m}-64', rep))
                except Missing:
                    continue
                put(f'per layer, {m}', side, rep, (p64 - p16) / 48)
            try:
                put('per layer, max, one frame in flight', side, rep,
                    layer_step_p50(csvpath(d, side, 'od-max1-64', rep)))
            except Missing:
                pass
            try:
                put('alu (control)', side, rep, interval_p50(csvpath(d, side, 'alu', rep)))
            except Missing:
                pass
    return q


def mean(r):
    return sum(r.values()) / len(r)


def spread(r):
    return abs(r['a'] - r['b']) if len(r) == 2 else None


def judge(qa, qb):
    """(difference in ns, tolerance in ns, verdict) for side b against side a; both need 2 reps"""
    sa, sb = spread(qa), spread(qb)
    if sa is None or sb is None:
        return None, None, 'not judged (a repetition missing)'
    tol = 3 * max(sa, sb)
    dif = mean(qb) - mean(qa)
    return dif, tol, 'differs' if abs(dif) > tol else 'equal within the tolerance'


def fmt_ns(v, unit):
    return f'{v / 1e3:.2f} us' if unit == 'us' else f'{v:.2f} ns'


def main():
    args = sys.argv[1:]
    md = '--md' in args
    args = [a for a in args if a != '--md']
    if len(args) != 1 or not os.path.isdir(args[0]):
        sys.exit(__doc__)
    q = derive(args[0])
    alu = q.get('alu (control)', {})
    if 'ariel' not in alu or 'vkm' not in alu:
        print('[error] the ALU control needs ariel-alu-{a,b}.csv and vkm-alu-{a,b}.csv')
        return 1
    dif, tol, verdict = judge(alu['ariel'], alu['vkm'])
    if dif is None:
        print('[error] the ALU control needs both repetitions of both sides (ariel-alu-{a,b}.csv, vkm-alu-{a,b}.csv)')
        return 1
    pct = 100 * dif / mean(alu['ariel'])
    in_band = abs(pct) <= PLACEMENT_BAND_PCT
    ok = verdict.startswith('equal') or in_band
    print(f"[{'ok' if ok else 'ERROR'}] ALU control: Ariel {mean(alu['ariel']) / 1e3:.2f} us, "
          f"RADV {mean(alu['vkm']) / 1e3:.2f} us, difference {dif / 1e3:+.3f} us ({pct:+.3f} %), "
          f"tolerance {tol / 1e3:.3f} us: {verdict}")
    if not ok:
        print(f'[ERROR] the same code timed differently beyond the code-placement band ({PLACEMENT_BAND_PCT} %): '
              'the harness measures the sides differently; nothing else is read')
        return 3
    if verdict != 'equal within the tolerance':
        print(f'[note] the ALU difference is inside the code-placement band ({PLACEMENT_BAND_PCT} %, the same loop moved '
              'in memory): the harness is taken as equal; shader-bound differences below the band are not attributable')
    sep = ' | ' if md else '  '
    head = ['quantity', 'side', 'rep a', 'rep b', 'spread', 'against Ariel (PS5 VS form)', 'tolerance', 'verdict']
    if md:
        print('| ' + ' | '.join(head) + ' |')
        print('|' + '---|' * len(head))
    else:
        print(sep.join(head))
    for name in q:
        unit = 'us' if name.startswith('alu') else 'ns'
        for side in SIDES:
            if side not in q[name]:
                continue
            r = q[name][side]
            cells = [name, SIDE_NAME[side], fmt_ns(r['a'], unit) if 'a' in r else '-', fmt_ns(r['b'], unit) if 'b' in r else '-',
                     fmt_ns(spread(r), unit) if spread(r) is not None else '-']
            if side != 'ariel' and 'ariel' in q[name]:
                d, t, v = judge(q[name]['ariel'], r)
                base = mean(q[name]['ariel'])
                cells += ([f'{fmt_ns(d, unit)} ({100 * d / base:+.1f} %)' if base else fmt_ns(d, unit), fmt_ns(t, unit), v]
                          if d is not None else ['-', '-', v])
            else:
                cells += ['(reference)', '-', '-']
            print(('| ' + ' | '.join(cells) + ' |') if md else sep.join(cells))
    return 0


if __name__ == '__main__':
    sys.exit(main())
