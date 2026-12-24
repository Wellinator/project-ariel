#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S3b: the clock sensor under the calibration's load, its verdict,
on the PC (no GPU).

    clkload_judge.py DIR [DIR ...]   judge the CSVs found by name in the directories
    clkload_judge.py --selftest      judge synthetic runs (temp dir), with controls

The design, pre-registered and binding, is research/bc250-power-clock-under-load.md ("What is
judged", "Controls", "Data checks", "Reported, not judged"); this script follows it. Its helpers
(med, dev, find, read_calib, read_clk, q_reps, nearest, POINTS) are tests/perf/clk_judge.py's.

Input, found by name in the directories (each name at most once over all of them), for every
point P in 1000, 2000, 1250, 1750, 1500, 1000b (the anchor is 1000):
  load-<P>-4096.csv, load-<P>-8192.csv          the alu.comp clock variant's frame CSVs
      (clk_judge.read_calib's format; T = gpu_end_ns - gpu_begin_ns per repetition)
  load-<P>-4096.rec.csv, load-<P>-8192.rec.csv  its records under load: first line
      "# alu_test clock iters=N groups=G counter_khz=K reps=R", then the header
      rep,wg,c0,c1,m0,r0,m1,r1, one row per workgroup per repetition; c0 / c1 the CP's counter
      around the repetition's dispatch, m = s_memtime, r = s_memrealtime, 0 / 1 = before / after
      the ALU loop; unsigned 64-bit decimals
  clk-<P>-long.csv                              the light sensor (clk_judge.read_clk's format)

Definitions (dev(x) and dev(s) as clk_judge's):
  s_P     = (median T8192 - median T4096) / 4096; f_cal(P) = 1000 MHz * s_1000 / s_P.
  q_H(P)  = median over repetitions of the median over workgroups of (m1-m0)/(r1-r0), 8192 records.
  q_L(P)  = clk_judge's q (median of q_reps of clk-<P>-long).
  R_H(P)  = (q_H(P)/q_H(1000)) / (f_cal(P)/1000),  tol_H = dev(q_H P) + dev(q_H 1000) + dev(s_P) + dev(s_1000)
  R_L(P)  = (q_H(P)/q_H(1000)) / (q_L(P)/q_L(1000)), tol_L = dev(q_H P) + dev(q_H 1000) + dev(q_L P) + dev(q_L 1000)
  H1 passes at P when |R_H - 1| <= tol_H; H2 when |R_L - 1| <= tol_L.
  gap(P)  = |(f_cal(P)/1000) / (q_L(P)/q_L(1000)) - 1|; P is discriminating when gap > tol_H + tol_L
            (1000 and 1000b never are).
Verdict over the discriminating points: none INCONCLUSIVE; H1 passes and H2 fails at every one
H1; the reverse H2; anything else MIXED, with x(P) = (R_L - 1) / ((f_cal/1000)/(q_L/q_L(1000)) - 1)
reported (0 = H2, 1 = H1).
Controls, each MUST fail, or the verdict is FAIL:
  1. H2 with q_L taken from the nearest other point (clk_judge.nearest) must fail at every point.
  2. H1 against the nearest other point's f_cal must fail at every point.
  3. H1 with q_H replaced by the heavy records' dr / dc (a constant-rate counter) must fail at
     every point but 1000 and 1000b.
  Controls 1 and 2 keep P's own tolerance, as clk_judge's control 2 does.
Data checks (FAIL before any verdict): every repetition 0..R-1 present with every workgroup
0..G-1 exactly once, m1 > m0, r1 > r0, c1 > c0, c0 / c1 constant within a repetition, iters
equal to the file name's, counter_khz the same in every record and light file, the 4096 and the
8192 records with the same repetitions.

Exit: 0 a verdict H1, H2, MIXED or INCONCLUSIVE; 1 VERDICT FAIL (a data check or a control);
3 an input file missing or malformed (named), or a usage error. The last line of the output is
"VERDICT: <H1|H2|MIXED|INCONCLUSIVE|FAIL> (<reason>)".
--selftest exits 0 only when every synthetic case gives its expected verdict.
"""
import csv
import io
import os
import random
import re
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clk_judge  # noqa: E402
from clk_judge import (POINTS, ANCHOR, ITERS, CALIB_HEADER, CLK_HEADER, InputError,  # noqa: E402
                       med, dev, find, read_calib, read_clk, q_reps, nearest, point_of_req,
                       req_mhz)

REC_HEADER = ["rep", "wg", "c0", "c1", "m0", "r0", "m1", "r1"]
U64 = 1 << 64


class DataError(Exception):
    pass


def read_rec(path, iters_want):
    with open(path, newline="", encoding="ascii", errors="strict") as f:
        first = f.readline().strip()
        rest = f.read()
    parts = first.split()
    if parts[:3] != ["#", "alu_test", "clock"]:
        raise InputError(f"{path}: first line is not '# alu_test clock ...'")
    meta = {}
    for kv in parts[3:]:
        k, _, v = kv.partition("=")
        try:
            meta[k] = int(v)
        except ValueError:
            raise InputError(f"{path}: first line: '{kv}' is not key=integer")
    for k in ("iters", "groups", "counter_khz", "reps"):
        if k not in meta:
            raise InputError(f"{path}: first line has no {k}=")
    rows = list(csv.reader(io.StringIO(rest)))
    if not rows or [c.strip() for c in rows[0]] != REC_HEADER:
        raise InputError(f"{path}: header is not {','.join(REC_HEADER)}")
    if meta["iters"] != iters_want:
        raise DataError(f"{path}: iters={meta['iters']}, the file name says {iters_want}")
    reps = {}
    for n, row in enumerate(rows[1:], 3):
        if not row:
            continue
        if len(row) != len(REC_HEADER):
            raise DataError(f"{path}: line {n}: {len(row)} fields, not {len(REC_HEADER)}")
        try:
            v = dict(zip(REC_HEADER, (int(c) for c in row)))
        except ValueError:
            raise DataError(f"{path}: line {n}: a field is not a decimal integer")
        if any(not 0 <= x < U64 for x in v.values()):
            raise DataError(f"{path}: line {n}: a field is not an unsigned 64-bit value")
        if v["m1"] <= v["m0"] or v["r1"] <= v["r0"] or v["c1"] <= v["c0"]:
            raise DataError(f"{path}: line {n}: m1 <= m0, r1 <= r0 or c1 <= c0")
        if not (0 <= v["rep"] < meta["reps"] and 0 <= v["wg"] < meta["groups"]):
            raise DataError(f"{path}: line {n}: rep {v['rep']} / wg {v['wg']} out of range")
        rep = reps.setdefault(v["rep"], {})
        if v["wg"] in rep:
            raise DataError(f"{path}: line {n}: rep {v['rep']} wg {v['wg']} twice")
        if rep:
            w0 = next(iter(rep.values()))
            if (w0["c0"], w0["c1"]) != (v["c0"], v["c1"]):
                raise DataError(f"{path}: line {n}: c0 / c1 differ within repetition {v['rep']}")
        rep[v["wg"]] = v
    for r in range(meta["reps"]):
        if r not in reps:
            raise DataError(f"{path}: repetition {r} missing")
        if len(reps[r]) != meta["groups"]:
            raise DataError(f"{path}: repetition {r}: {len(reps[r])} workgroups, expected "
                            f"{meta['groups']} (a record missing)")
    return meta, {r: list(ws.values()) for r, ws in reps.items()}


def q_rec(ws):
    return med([(w["m1"] - w["m0"]) / (w["r1"] - w["r0"]) for w in ws])


def q_rec_reps(reps):
    return [q_rec(reps[r]) for r in sorted(reps)]


def rt_slope(rec4, rec8):
    """dr / dc per repetition pair (8192 minus 4096): dr = max r1 - min r0 over the dispatch's
    workgroups, dc = c1 - c0; s_memrealtime ticks per CP tick. The difference of the two
    dispatches cancels the launch and drain overhead, as clk_judge's a (S3 (a))."""
    a = []
    for i in sorted(rec8):
        L, S = rec8[i], rec4[i]
        dcl, dcs = L[0]["c1"] - L[0]["c0"], S[0]["c1"] - S[0]["c0"]
        if dcl == dcs:
            raise DataError(f"repetition {i}: dc_8192 == dc_4096")
        a.append((clk_judge.span(L, "r0", "r1") - clk_judge.span(S, "r0", "r1")) / (dcl - dcs))
    return a


def verdict(pr, code, word, reason):
    pr(f"VERDICT: {word} ({reason})")
    return code, word, reason


def judge(dirs, out=sys.stdout):
    """Returns (exit code, verdict word, reason, details dict)."""
    pr = lambda *a: print(*a, file=out)
    det = {}
    try:
        cal, rec, lng = {}, {}, {}
        khz = None
        for p in POINTS:
            cal[p] = {it: read_calib(find(dirs, f"load-{p}-{it}.csv")) for it in ITERS}
            rec[p] = {}
            for it in ITERS:
                path = find(dirs, f"load-{p}-{it}.rec.csv")
                try:
                    meta, reps = read_rec(path, it)
                except DataError as e:
                    return (*verdict(pr, 1, "FAIL", f"data check: {e}"), det)
                rec[p][it] = (path, meta, reps)
            path = find(dirs, f"clk-{p}-long.csv")
            lng[p] = (path,) + read_clk(path)
            for path, meta, _ in [rec[p][it] for it in ITERS] + [lng[p]]:
                if khz is None:
                    khz = meta["counter_khz"]
                elif meta["counter_khz"] != khz:
                    return (*verdict(pr, 1, "FAIL", f"data check: {path}: counter_khz="
                                     f"{meta['counter_khz']}, others {khz}"), det)
            if sorted(rec[p][4096][2]) != sorted(rec[p][8192][2]):
                return (*verdict(pr, 1, "FAIL", f"data check: load-{p}: the 4096 and 8192 "
                                 f"records have different repetitions"), det)
    except (InputError, OSError) as e:
        pr(f"INPUT ERROR: {e}")
        return (*verdict(pr, 3, "FAIL", f"input: {e}"), det)
    except UnicodeDecodeError as e:
        pr(f"INPUT ERROR: a file is not ASCII ({e})")
        return (*verdict(pr, 3, "FAIL", f"input: a file is not ASCII"), det)

    S = {}
    for p in POINTS:
        t4, t8 = med(cal[p][4096]), med(cal[p][8192])
        if t8 <= t4:
            return (*verdict(pr, 1, "FAIL", f"data check: load-{p}: median T8192 <= "
                             f"median T4096"), det)
        d4, d8 = dev(cal[p][4096]), dev(cal[p][8192])
        x = S[p] = {"s": (t8 - t4) / 4096, "dev_s": (t8 * d8 + t4 * d4) / (t8 - t4)}
        r4, r8 = rec[p][4096][2], rec[p][8192][2]
        qh = q_rec_reps(r8)
        ql = q_reps(lng[p][2])
        x.update(qH=med(qh), dev_qH=dev(qh), qL=med(ql), dev_qL=dev(ql))
        x["qH4096"] = med(q_rec_reps(r4))
        try:
            a = rt_slope(r4, r8)
        except DataError as e:
            return (*verdict(pr, 1, "FAIL", f"data check: load-{p}: {e}"), det)
        x.update(a=med(a), dev_a=dev(a))
        # first / last half of the workgroups by r0, within each repetition
        h1, h2 = [], []
        for r in sorted(r8):
            ws = sorted(r8[r], key=lambda w: w["r0"])
            h = len(ws) // 2
            h1.append(q_rec(ws[:h]))
            h2.append(q_rec(ws[h:]))
        x["q_first"], x["q_last"] = med(h1), med(h2)
        dm8 = med([w["m1"] - w["m0"] for ws in r8.values() for w in ws])
        dm4 = med([w["m1"] - w["m0"] for ws in r4.values() for w in ws])
        x["m_per_iter"] = (dm8 - dm4) / 4096
    A = S[ANCHOR]
    for p in POINTS:
        x = S[p]
        x["f_cal"] = 1000.0 * A["s"] / x["s"]
        fc, qhr, qlr = x["f_cal"] / 1000.0, x["qH"] / A["qH"], x["qL"] / A["qL"]
        x["R_H"] = qhr / fc
        x["R_L"] = qhr / qlr
        x["tol_H"] = x["dev_qH"] + A["dev_qH"] + x["dev_s"] + A["dev_s"]
        x["tol_L"] = x["dev_qH"] + A["dev_qH"] + x["dev_qL"] + A["dev_qL"]
        x["H1"] = abs(x["R_H"] - 1) <= x["tol_H"]
        x["H2"] = abs(x["R_L"] - 1) <= x["tol_L"]
        x["gap_signed"] = fc / qlr - 1
        x["gap"] = abs(x["gap_signed"])
        x["disc"] = req_mhz(p) != req_mhz(ANCHOR) and x["gap"] > x["tol_H"] + x["tol_L"]
        x["x"] = (x["R_L"] - 1) / x["gap_signed"] if x["gap_signed"] != 0 else float("nan")
        # f_rt from the heavy records' dr / dc slope (8192 minus 4096) and counter_khz
        x["f_rt"] = x["a"] * khz / 1000.0
    det["S"] = S

    pr(f"counter_khz={khz}; q in s_memtime ticks per s_memrealtime tick; f_* in MHz")
    pr(f"{'point':>6} {'f_cal':>9} {'q_H':>10} {'q_L':>10} {'R_H-1':>9} {'tol_H':>8} "
       f"{'R_L-1':>9} {'tol_L':>8} {'gap':>8}  H1   H2   disc")
    for p in POINTS:
        x = S[p]
        pr(f"{p:>6} {x['f_cal']:9.2f} {x['qH']:10.6f} {x['qL']:10.6f} {x['R_H'] - 1:+9.5f} "
           f"{x['tol_H']:8.5f} {x['R_L'] - 1:+9.5f} {x['tol_L']:8.5f} {x['gap']:8.5f}  "
           f"{'pass' if x['H1'] else 'fail'} {'pass' if x['H2'] else 'fail'} "
           f"{'yes' if x['disc'] else 'no'}")

    pr("reported: D = q_H/q_L - 1; f_rt; f_rt*q_H; f_rt*q_L; q_H4096/q_H8192 - 1; "
       "first / last half by r0 q/q_H - 1; s_memtime ticks per ALU iteration")
    for p in POINTS:
        x = S[p]
        pr(f"  {p:>6}: {x['qH'] / x['qL'] - 1:+.6f}; {x['f_rt']:.4f}; {x['f_rt'] * x['qH']:.2f}; "
           f"{x['f_rt'] * x['qL']:.2f}; {x['qH4096'] / x['qH'] - 1:+.6f}; "
           f"{x['q_first'] / x['qH'] - 1:+.6f} / {x['q_last'] / x['qH'] - 1:+.6f}; "
           f"{x['m_per_iter']:.4f}")
    # the variant's s_1000 against S3's alu_aco (calib-1000-*.csv), when those are given too
    try:
        t3 = [med(read_calib(find(dirs, f"calib-1000-{it}.csv"))) for it in ITERS]
        s3 = (t3[1] - t3[0]) / 4096
        pr(f"reported: s_1000 variant {A['s']:.4f} ns/iter, S3 alu_aco {s3:.4f} ns/iter, "
           f"ratio - 1 {A['s'] / s3 - 1:+.5f}")
    except (InputError, OSError, UnicodeDecodeError):
        pr(f"reported: s_1000 variant {A['s']:.4f} ns/iter (S3's calib-1000-*.csv not given)")

    # controls
    reasons = []
    pr("controls (each must fail):")
    c1, c2, c3 = [], [], []
    for p in POINTS:
        x = S[p]
        nb = S[point_of_req(nearest(p)[0])]
        qhr = x["qH"] / A["qH"]
        r1 = abs(qhr / (nb["qL"] / A["qL"]) - 1)
        c1.append((p, r1 > x["tol_L"], r1))
        r2 = abs(qhr / (nb["f_cal"] / 1000.0) - 1)
        c2.append((p, r2 > x["tol_H"], r2))
        if req_mhz(p) != req_mhz(ANCHOR):
            r3 = abs((x["a"] / A["a"]) / (x["f_cal"] / 1000.0) - 1)
            t3 = x["dev_a"] + A["dev_a"] + x["dev_s"] + A["dev_s"]
            x["c3_r"], x["c3_tol"] = r3, t3
            c3.append((p, r3 > t3, r3))
    for n, name, c in ((1, "H2 with the nearest q_L", c1), (2, "H1 with the nearest f_cal", c2),
                       (3, "H1 with dr/dc as q_H", c3)):
        ok = all(f for _, f, _ in c)
        pr(f"  {n} {name}: " + ", ".join(f"{p} {r:.4f} {'fails' if f else 'PASSES'}"
                                         for p, f, r in c)
           + ("  -> control failed as required" if ok else "  -> CONTROL DID NOT FAIL"))
        if not ok:
            reasons.append(f"control {n} did not fail at "
                           + ", ".join(p for p, f, _ in c if not f))
    if reasons:
        return (*verdict(pr, 1, "FAIL", "; ".join(reasons)), det)

    disc = [p for p in POINTS if S[p]["disc"]]
    # the resolution of each verdict (research, "What is judged"): with the signed g = gap_signed,
    # R_L - 1 = x g and R_H - 1 = (x - 1) g (to first order), H1 accepts abs(x - 1) <= tol_H / gap
    # (x >= 1 - tol_H / gap from below) and H2 abs(x) <= tol_L / gap
    if disc:
        pr("x(P), the share of the gap the sensor sees as a clock drop (H1 accepts |x - 1| <= "
           "tol_H/gap, i.e. x >= 1 - tol_H/gap from below; H2 |x| <= tol_L/gap): "
           + ", ".join(f"{p} {S[p]['x']:.3f} (H1 >= {1 - S[p]['tol_H'] / S[p]['gap']:.2f}, "
                       f"H2 <= {S[p]['tol_L'] / S[p]['gap']:.3f})" for p in disc))
    xs = "x " + ", ".join(f"{p} {S[p]['x']:.3f}" for p in disc)
    if not disc:
        return (*verdict(pr, 0, "INCONCLUSIVE", "no discriminating point"), det)
    if all(S[p]["H1"] and not S[p]["H2"] for p in disc):
        return (*verdict(pr, 0, "H1", f"discriminating {', '.join(disc)}; {xs}"), det)
    if all(S[p]["H2"] and not S[p]["H1"] for p in disc):
        return (*verdict(pr, 0, "H2", f"discriminating {', '.join(disc)}; {xs}"), det)
    return (*verdict(pr, 0, "MIXED", xs), det)


# ---------------------------------------------------------------- selftest (synthetic data)

TRUE_MHZ = {"1000": 1000.0, "2000": 1981.0, "1250": 1250.0, "1750": 1750.0, "1500": 1500.0,
            "1000b": 1000.0}
# S3's measured (b) deviations: f_cal's deficit against the light sensor
DEFICIT = {"1000": 0.0, "2000": 0.00447, "1250": 0.00146, "1750": 0.00365, "1500": 0.00284,
           "1000b": 0.0}


def synth(d, share=1.0, gap=True, same_clock=False, seed=1, cal_noise=1e-5, stuck=()):
    """One synthetic run of every point into d. Times in us. The light clock is f; the ALU
    iteration takes K / (f (1 - dP)) us (dP the deficit), so f_cal falls short of the light clock
    by dP. The heavy clock is f (1 - share dP): share 1 = H1 (the ALU loop clock-bound at a lower
    clock), 0 = H2 (the clock unchanged, the deficit a non-clock part of the iteration time).
    s_memrealtime and the CP's counter run at 100 MHz."""
    rnd = random.Random(seed)
    K, O, KHZ, GROUPS, REPS = 40.0, 170.0, 100000, 64, 10
    t = 1.0e6
    c_off, r_off, m_off = 5_000_000_000, 3_000_000_123, 70_000_000_456
    for p in POINTS:
        # stuck: points whose clock write silently did not apply, left at the clock of another
        # point (a tuple: at 1000 MHz; a dict point -> point: at that point's clock)
        q = (stuck.get(p, p) if isinstance(stuck, dict) else ("1000" if p in stuck else p))
        f = 1000.0 if same_clock else TRUE_MHZ[q]
        dp = DEFICIT[q] if gap and not same_clock else 0.0
        sh = share.get(p, 0.0) if isinstance(share, dict) else share
        fh = f * (1 - sh * dp)
        it_us = K / (f * (1 - dp))
        for it in ITERS:
            with open(os.path.join(d, f"load-{p}-{it}.csv"), "w", newline="") as fh_:
                fh_.write(",".join(CALIB_HEADER) + "\n")
                for i in range(20):
                    T = (it * it_us + O) * (1 + rnd.gauss(0, cal_noise))
                    b = 1_000_000_000 + i * 10_000_000
                    fh_.write(f"{i},{b - 5000},{b - 2000},{b},{b + int(T * 1000)},\n")
            lines = [f"# alu_test clock iters={it} groups={GROUPS} counter_khz={KHZ} "
                     f"reps={REPS}", ",".join(REC_HEADER)]
            for rep in range(REPS):
                c0 = int(c_off + 100.0 * t)
                d0 = t + 15.0 + rnd.uniform(0, 1)
                rows, end = [], 0.0
                for wg in range(GROUPS):
                    ts = d0 + rnd.uniform(0, 2)
                    te = ts + it * it_us + rnd.uniform(0, 0.2)
                    lat = 0.3
                    m0, m1 = int(m_off + fh * ts), int(m_off + fh * te)
                    r0, r1 = int(r_off + 100.0 * (ts + lat)), int(r_off + 100.0 * (te + lat))
                    end = max(end, te + lat)
                    rows.append((wg, m0, r0, m1, r1))
                t = end + 2.0 + rnd.uniform(0, 1)
                c1 = int(c_off + 100.0 * t)
                for wg, m0, r0, m1, r1 in rows:
                    lines.append(f"{rep},{wg},{c0},{c1},{m0},{r0},{m1},{r1}")
                t += 50.0
            with open(os.path.join(d, f"load-{p}-{it}.rec.csv"), "w", newline="") as fh_:
                fh_.write("\n".join(lines) + "\n")
        loops, cpi, groups = 200000, 4, 16
        lines = [f"# clk_test loops={loops} groups={groups} waves_per_wg=1 counter_khz={KHZ} "
                 f"reps={REPS}", ",".join(CLK_HEADER)]
        for rep in range(REPS):
            c0 = int(c_off + 100.0 * t)
            d0 = t + 15.0
            rows, end = [], 0.0
            for wg in range(groups):
                ts = d0 + rnd.uniform(0, 2)
                te = ts + loops * cpi / f + rnd.uniform(0, 0.5)
                m0, m1 = int(m_off + f * ts), int(m_off + f * te)
                r0, r1 = int(r_off + 100.0 * (ts + 0.3)), int(r_off + 100.0 * (te + 0.3))
                end = max(end, te + 0.3)
                rows.append((wg, m0, r0, m1, r1))
            t = end + 2.0
            c1 = int(c_off + 100.0 * t)
            for wg, m0, r0, m1, r1 in rows:
                lines.append(f"{rep},{wg},0,{wg % 4},0,{wg // 4},0,{c0},{c1},{m0},{r0},{m1},{r1}")
            t += 50.0
        with open(os.path.join(d, f"clk-{p}-long.csv"), "w", newline="") as fh_:
            fh_.write("\n".join(lines) + "\n")
        t += 1.0e6


def drop_record(d, name, rep, wg):
    path = os.path.join(d, name)
    with open(path, newline="") as f:
        lines = f.read().splitlines()
    keep = [ln for ln in lines if not ln.startswith(f"{rep},{wg},")]
    assert len(keep) == len(lines) - 1
    with open(path, "w", newline="") as f:
        f.write("\n".join(keep) + "\n")


def independent(d):
    """The pre-registered formulas (research/bc250-power-clock-under-load.md, "What is judged"),
    computed again from the raw CSVs with nothing of judge()'s or clk_judge's: the selftest
    compares every R_H, R_L, tol_H, tol_L, gap and discriminating flag with judge()'s, so a term
    dropped from a tolerance or a changed threshold is seen."""
    import statistics as st

    def rows(name, skip):
        with open(os.path.join(d, name), newline="") as f:
            return [r for r in list(csv.reader(f))[skip:] if r]

    def dv(v):
        m = st.median(v)
        return max(abs(x / m - 1) for x in v)

    def q_by_rep(rs, irep, im0, ir0, im1, ir1):
        by = {}
        for r in rs:
            by.setdefault(int(r[irep]), []).append(
                (int(r[im1]) - int(r[im0])) / (int(r[ir1]) - int(r[ir0])))
        return [st.median(by[k]) for k in sorted(by)]

    out = {}
    for p in POINTS:
        t = {it: [int(r[4]) - int(r[3]) for r in rows(f"load-{p}-{it}.csv", 1)] for it in (4096, 8192)}
        t4, t8 = st.median(t[4096]), st.median(t[8192])
        # rec.csv: rep,wg,c0,c1,m0,r0,m1,r1; clk-*.csv: rep,...,c0(7),c1(8),m0(9),r0(10),m1(11),r1(12)
        qh = q_by_rep(rows(f"load-{p}-8192.rec.csv", 2), 0, 4, 5, 6, 7)
        ql = q_by_rep(rows(f"clk-{p}-long.csv", 2), 0, 9, 10, 11, 12)
        # control 3's real-time slope: per repetition (dr_8192 - dr_4096) / (dc_8192 - dc_4096),
        # dr = max r1 - min r0 over the dispatch, dc = c1 - c0
        sp = {}
        for it in (4096, 8192):
            for r in rows(f"load-{p}-{it}.rec.csv", 2):
                e = sp.setdefault((it, int(r[0])), [int(r[3]) - int(r[2]), [], []])
                e[1].append(int(r[5]))
                e[2].append(int(r[7]))
        av = [((max(sp[(8192, k)][2]) - min(sp[(8192, k)][1]))
               - (max(sp[(4096, k)][2]) - min(sp[(4096, k)][1])))
              / (sp[(8192, k)][0] - sp[(4096, k)][0]) for k in sorted(k for i, k in sp if i == 8192)]
        out[p] = {"a": st.median(av), "da": dv(av), "s": (t8 - t4) / 4096, "ds": (t8 * dv(t[8192]) + t4 * dv(t[4096])) / (t8 - t4),
                  "qH": st.median(qh), "dqH": dv(qh), "qL": st.median(ql), "dqL": dv(ql)}
    A = out["1000"]
    for p, x in out.items():
        fc = A["s"] / x["s"]
        x["R_H"] = (x["qH"] / A["qH"]) / fc
        x["R_L"] = (x["qH"] / A["qH"]) / (x["qL"] / A["qL"])
        x["tol_H"] = x["dqH"] + A["dqH"] + x["ds"] + A["ds"]
        x["tol_L"] = x["dqH"] + A["dqH"] + x["dqL"] + A["dqL"]
        x["gap"] = abs(fc / (x["qL"] / A["qL"]) - 1)
        x["disc"] = p not in ("1000", "1000b") and x["gap"] > x["tol_H"] + x["tol_L"]
        if p not in ("1000", "1000b"):
            x["c3_r"] = abs((x["a"] / A["a"]) / fc - 1)
            x["c3_tol"] = x["da"] + A["da"] + x["ds"] + A["ds"]
        x["H1"] = abs(x["R_H"] - 1) <= x["tol_H"]
        x["H2"] = abs(x["R_L"] - 1) <= x["tol_L"]
    disc = [p for p in POINTS if out[p]["disc"]]
    if not disc:
        word = "INCONCLUSIVE"
    elif all(out[p]["H1"] and not out[p]["H2"] for p in disc):
        word = "H1"
    elif all(out[p]["H2"] and not out[p]["H1"] for p in disc):
        word = "H2"
    else:
        word = "MIXED"
    return out, word


def matches(det, ind_word, word=None):
    ind, iword = ind_word
    bad = [] if word is None or word == iword else [f"verdict {word} != {iword}"]
    return bad + matches_points(det, ind)


def matches_points(det, ind):
    bad = []
    for p in POINTS:
        for k in ("R_H", "R_L", "tol_H", "tol_L", "gap", "c3_r", "c3_tol"):
            if k not in ind[p] and k not in det["S"][p]:
                continue
            if (k in ind[p]) != (k in det["S"][p]):
                bad.append(f"{p} {k} present in only one")
                continue
            a, b = det["S"][p][k], ind[p][k]
            if abs(a - b) > 1e-12 * max(1.0, abs(b)):
                bad.append(f"{p} {k} {a!r} != {b!r}")
        for k in ("disc", "H1", "H2"):
            if det["S"][p][k] != ind[p][k]:
                bad.append(f"{p} {k}")
    return bad


def set_c1_to_c0(d, name, rep):
    path = os.path.join(d, name)
    with open(path, newline="") as f:
        lines = f.read().splitlines()
    out = []
    for ln in lines:
        c = ln.split(",")
        if ln[:1].isdigit() and c[0] == str(rep):
            c[3] = c[2]
        out.append(",".join(c))
    with open(path, "w", newline="") as f:
        f.write("\n".join(out) + "\n")


def scale_light(d, p, k):
    """Multiply every light-sensor dm (m1 - m0) of point p by k: q_L(p) scales by k, its dev
    is unchanged (to the integer rounding of m1, about 1e-6 of a tick count near 1e6)."""
    path = os.path.join(d, f"clk-{p}-long.csv")
    with open(path, newline="") as f:
        lines = f.read().splitlines()
    out = lines[:2]
    for ln in lines[2:]:
        c = ln.split(",")
        c[11] = str(int(c[9]) + round((int(c[11]) - int(c[9])) * k))
        out.append(",".join(c))
    with open(path, "w", newline="") as f:
        f.write("\n".join(out) + "\n")


def edit_rows(path, fn, header_lines):
    """Rewrite a CSV's data rows through fn(fields) -> fields; the header lines are kept."""
    with open(path, newline="") as f:
        lines = f.read().splitlines()
    out = lines[:header_lines] + [",".join(fn(ln.split(","))) if ln else ln
                                  for ln in lines[header_lines:]]
    with open(path, "w", newline="") as f:
        f.write("\n".join(out) + "\n")


def edit_first_line(path, old, new):
    with open(path, newline="") as f:
        text = f.read()
    first, rest = text.split("\n", 1)
    assert old in first
    with open(path, "w", newline="") as f:
        f.write(first.replace(old, new) + "\n" + rest)


def scale_heavy(d, p, k):
    """Multiply every heavy dm (m1 - m0) of point p's 8192 records by k: q_H(p) scales by k."""
    def fn(c):
        c[6] = str(int(c[4]) + round((int(c[6]) - int(c[4])) * k))
        return c
    edit_rows(os.path.join(d, f"load-{p}-8192.rec.csv"), fn, 2)


def near_h2_bound():
    """H2's own pass rule: at S3's noise in an H2 world, 2000's R_L - 1 is set to 0.8 x and to
    1.2 x its tol_L (from the independent formulas); the judge must pass H2 there in the first
    run (verdict H2) and fail it in the second (verdict MIXED), so a tol_L changed by 25 % or
    more in H2's rule is seen."""
    ok = True
    for f, want_h2, want_word in ((0.8, True, "H2"), (1.2, False, "MIXED")):
        with tempfile.TemporaryDirectory(prefix="clkload_judge_") as d:
            synth(d, share=0.0, cal_noise=6e-5)
            x = independent(d)[0]["2000"]
            scale_heavy(d, "2000", (1 + f * x["tol_L"]) / x["R_L"])
            ind, iword = independent(d)
            code, word, reason, det = judge([d], io.StringIO())
        y = ind["2000"]
        got = det.get("S", {}).get("2000", {}).get("H2")
        good = (got is want_h2 and y["H2"] is want_h2 and word == want_word == iword
                and not matches_points(det, ind))
        print(f"{'ok' if good else 'FAIL'}: near H2's bound: 2000 (R_L - 1) / tol_L = "
              f"{(y['R_L'] - 1) / y['tol_L']:+.3f}, H2 {got}, verdict {word} (expected "
              f"{want_h2}, {want_word})")
        ok &= good
    return ok


def near_h1_bound():
    """H1's own pass rule, on both sides: at S3's noise in an H1 world, 2000's R_H - 1 is set to
    +-0.9 x and +-1.1 x its tol_H (scaling q_H there; from the independent formulas); the judge
    must pass H1 at +-0.9 (verdict H1) and fail it at +-1.1 (verdict MIXED), so a tol_H changed by
    10 % in H1's rule, or a one-sided rule, is seen."""
    ok = True
    for f, want_h1, want_word in ((0.9, True, "H1"), (-0.9, True, "H1"), (1.1, False, "MIXED"),
                                  (-1.1, False, "MIXED")):
        with tempfile.TemporaryDirectory(prefix="clkload_judge_") as d:
            synth(d, share=1.0, cal_noise=6e-5)
            x = independent(d)[0]["2000"]
            scale_heavy(d, "2000", (1 + f * x["tol_H"]) / x["R_H"])
            ind, iword = independent(d)
            code, word, reason, det = judge([d], io.StringIO())
        y = ind["2000"]
        got = det.get("S", {}).get("2000", {}).get("H1")
        good = (got is want_h1 and y["H1"] is want_h1 and word == want_word == iword
                and not matches_points(det, ind))
        print(f"{'ok' if good else 'FAIL'}: near H1's bound: 2000 (R_H - 1) / tol_H = "
              f"{(y['R_H'] - 1) / y['tol_H']:+.3f}, H1 {got}, verdict {word} (expected "
              f"{want_h1}, {want_word})")
        ok &= good
    return ok


def near_threshold():
    """The discrimination threshold itself: at S3's noise, 1500's gap is set to 1.03 x
    (tol_H + tol_L) and 1250's to 0.97 x, from the independent formulas; the judge must call
    1500 discriminating and 1250 not, so a threshold raised or lowered by 3 % or more is seen."""
    ok = True
    with tempfile.TemporaryDirectory(prefix="clkload_judge_") as d:
        synth(d, share=1.0, cal_noise=6e-5)
        for p, f in (("1500", 1.03), ("1250", 0.97)):
            ind = independent(d)[0]
            x, A = ind[p], ind["1000"]
            fc, qlr = A["s"] / x["s"], x["qL"] / A["qL"]
            g = f * (x["tol_H"] + x["tol_L"])
            scale_light(d, p, fc / (qlr * (1 + g)))
        ind = independent(d)[0]
        code, word, reason, det = judge([d], io.StringIO())
    S = det.get("S", {})
    for p, want in (("1500", True), ("1250", False)):
        thr = ind[p]["tol_H"] + ind[p]["tol_L"]
        got = S.get(p, {}).get("disc")
        good = got is want and ind[p]["disc"] is want
        print(f"{'ok' if good else 'FAIL'}: near the threshold: {p} gap / (tol_H + tol_L) = "
              f"{ind[p]['gap'] / thr:.4f}, discriminating {got} (expected {want})")
        ok &= good
    return ok


def selftest():
    cases = [
        ("H1: the clock drops under load", {"share": 1.0}, 0, "H1", None),
        ("H2: the ALU loop not clock-bound", {"share": 0.0}, 0, "H2", None),
        ("MIXED: half of each", {"share": 0.5}, 0, "MIXED", "x "),
        ("INCONCLUSIVE: no gap", {"gap": False}, 0, "INCONCLUSIVE", None),
        # every control must be seen not failing, each by its own number: a control that could
        # never fail would leave its number out of the reason
        ("every point at the same clock (controls pass)", {"same_clock": True}, 1, "FAIL",
         ("control 1 ", "control 2 ", "control 3 ")),
        # S3's own calibration noise: sigma 6e-5 per time gives tol_H 0.0014-0.0018 here, S3's
        # tol_P was 0.0015-0.0017 (research/bc250-ps5-power-model.md section 10); 1500, 1750 and
        # 2000 must still discriminate (at sigma 2e-4, tol_H 0.005, every point is INCONCLUSIVE)
        ("H1 at S3's calibration noise", {"share": 1.0, "cal_noise": 6e-5}, 0, "H1", None),
        # a share of 0.3 at S3's noise: below H1's bound (about 0.65), far above H2's
        ("MIXED x 0.3 at S3's calibration noise", {"share": 0.3, "cal_noise": 6e-5}, 0, "MIXED",
         "x "),
        # points of different kinds: H1 at 2000 only, H2 at the other discriminating points; the
        # verdict needs "at every one", so this is MIXED
        ("H1 at 2000, H2 elsewhere", {"share": {"2000": 1.0}, "cal_noise": 6e-5}, 0, "MIXED",
         "x "),
        ("H2 at S3's calibration noise", {"share": 0.0, "cal_noise": 6e-5},
         0, "H2", None),
        ("a missing record", {"_drop": ("load-1500-8192.rec.csv", 3, 17)}, 1, "FAIL",
         "a record missing"),
        ("a CP window c1 <= c0", {"_c1": ("load-1250-4096.rec.csv", 2)}, 1, "FAIL", "c1 <= c0"),
        # control 3 alone passing at one point, for every point it judges: the point's clock
        # write did not apply and the board stayed at 1000 MHz
        *[(f"{p} left at 1000 MHz", {"stuck": (p,), "cal_noise": 6e-5}, 1, "FAIL",
           re.compile(rf"control 3 did not fail at [^;]*\b{p}\b(?!b)"))
          for p in POINTS if req_mhz(p) != req_mhz(ANCHOR)],
        # control 1 or control 2 alone passing at one point, for every point but the anchor:
        # the point's clock write did not apply and the board stayed at its nearest point's clock
        # (gpu-clock-set reads no clock back); in an H2 world control 1 must name that point, in
        # an H1 world control 2 must (the regular expression: the point in that control's list)
        *[(f"{p} left at its nearest point's clock, H{2 - sh:.0f}",
           {"stuck": {p: point_of_req(nearest(p)[0])}, "share": sh, "cal_noise": 6e-5}, 1, "FAIL",
           re.compile(rf"control {1 if sh == 0 else 2} did not fail at [^;]*\b{p}\b(?!b)"))
          for p in POINTS if p != ANCHOR for sh in (0.0, 1.0)],
        # the data checks, one corruption each
        ("c0 differs within a repetition", {"_edit": ("rows", "load-2000-8192.rec.csv", 2,
         lambda c: c[:2] + [str(int(c[2]) + 1)] + c[3:] if c[0] == "4" and c[1] == "7" else c)},
         1, "FAIL", "differ within repetition"),
        ("m1 <= m0", {"_edit": ("rows", "load-1250-8192.rec.csv", 2,
         lambda c: c[:6] + [c[4]] + c[7:] if c[0] == "1" and c[1] == "3" else c)},
         1, "FAIL", "m1 <= m0"),
        ("r1 <= r0", {"_edit": ("rows", "load-1500-4096.rec.csv", 2,
         lambda c: c[:7] + [c[5]] if c[0] == "2" and c[1] == "5" else c)},
         1, "FAIL", "r1 <= r0"),
        ("a workgroup twice", {"_edit": ("rows", "load-1750-8192.rec.csv", 2,
         lambda c: c[:1] + ["8"] + c[2:] if c[0] == "6" and c[1] == "9" else c)},
         1, "FAIL", "twice"),
        ("a workgroup out of range", {"_edit": ("rows", "load-1000-8192.rec.csv", 2,
         lambda c: c[:1] + ["64"] + c[2:] if c[0] == "0" and c[1] == "0" else c)},
         1, "FAIL", "out of range"),
        ("a repetition out of range", {"_edit": ("rows", "load-1000b-4096.rec.csv", 2,
         lambda c: ["10"] + c[1:] if c[0] == "9" and c[1] == "0" else c)},
         1, "FAIL", "out of range"),
        ("iters against the file name", {"_edit": ("first", "load-1500-8192.rec.csv",
         "iters=8192", "iters=4096")}, 1, "FAIL", "the file name says"),
        ("counter_khz differs", {"_edit": ("first", "load-1750-4096.rec.csv",
         "counter_khz=100000", "counter_khz=99999")}, 1, "FAIL", "counter_khz"),
        ("4096 and 8192 records with different repetitions", {"_edit": ("first",
         "load-2000-4096.rec.csv", "reps=10", "reps=9"), "_drop_rep": ("load-2000-4096.rec.csv", 9)},
         1, "FAIL", "different repetitions"),
        ("median T8192 <= T4096", {"_swap": ("load-1500-4096.csv", "load-1500-8192.csv")},
         1, "FAIL", "T8192 <= median T4096"),
        ("a missing file", {"_missing": "clk-1750-long.csv"}, 3, "FAIL", "clk-1750-long.csv"),
    ]
    all_ok = True
    for name, kw, want_code, want_word, needle in cases:
        kw = dict(kw)
        drop = kw.pop("_drop", None)
        missing = kw.pop("_missing", None)
        c1bad = kw.pop("_c1", None)
        edit = kw.pop("_edit", None)
        drop_rep = kw.pop("_drop_rep", None)
        swap = kw.pop("_swap", None)
        need = {"1500", "1750", "2000"}
        with tempfile.TemporaryDirectory(prefix="clkload_judge_") as d:
            synth(d, **kw)
            if drop:
                drop_record(d, *drop)
            if c1bad:
                set_c1_to_c0(d, *c1bad)
            if edit and edit[0] == "rows":
                edit_rows(os.path.join(d, edit[1]), edit[3], edit[2])
            if edit and edit[0] == "first":
                edit_first_line(os.path.join(d, edit[1]), edit[2], edit[3])
            if drop_rep:
                edit_rows(os.path.join(d, drop_rep[0]),
                          lambda c: [] if c[0] == str(drop_rep[1]) else c, 2)
            if swap:
                a_, b_ = (os.path.join(d, n) for n in swap)
                os.replace(a_, a_ + ".tmp"); os.replace(b_, a_); os.replace(a_ + ".tmp", b_)
            if missing:
                os.remove(os.path.join(d, missing))
            buf = io.StringIO()
            code, word, reason, det = judge([d], buf)
        needles = (needle,) if isinstance(needle, (str, re.Pattern)) else (needle or ())
        ok = code == want_code and word == want_word and all(
            n.search(reason) if isinstance(n, re.Pattern) else n in reason for n in needles)
        if ok and want_word in ("H1", "H2", "MIXED", "INCONCLUSIVE"):
            with tempfile.TemporaryDirectory(prefix="clkload_judge_") as d2:
                synth(d2, **kw)
                bad = matches(det, independent(d2), word)
            if bad:
                print(f"  the formulas differ from the pre-registered ones: {'; '.join(bad[:4])}")
                ok = False
        if ok and want_word == "MIXED":
            # x at each discriminating point within 0.1 of the share synthesised there
            sh = kw.get("share", 1.0)
            ok = all(abs(det["S"][p]["x"] - (sh.get(p, 0.0) if isinstance(sh, dict) else sh)) < 0.1
                     for p in POINTS if det["S"][p]["disc"])
        if ok and want_word in ("H1", "H2"):
            ok = {p for p in POINTS if det["S"][p]["disc"]} >= need
        if want_word == "H1" or not ok:
            sys.stdout.write(buf.getvalue())
        last = buf.getvalue().strip().splitlines()[-1]
        print(f"{'ok' if ok else 'FAIL'}: {name}: exit {code} (expected {want_code} "
              f"{want_word}): {last}")
        all_ok &= ok
    all_ok &= near_threshold()
    all_ok &= near_h2_bound()
    all_ok &= near_h1_bound()
    print("selftest PASS" if all_ok else "selftest FAIL")
    return 0 if all_ok else 1


def main(argv):
    if argv == ["--selftest"]:
        return selftest()
    if not argv or any(a.startswith("-") for a in argv):
        print(__doc__.split("\n\n")[1], file=sys.stderr)
        return 3
    return judge(argv)[0]


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
