#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S3: the clock-sensor test's verdict, on the PC (no GPU).

    clk_judge.py DIR [DIR ...]     judge the CSVs found by name in the directories
    clk_judge.py --selftest        judge synthetic runs (temp dir), with controls

The design is research/bc250-ps5-power-model.md section 10 ("S3: the clock-sensor test, its
design"); this script follows it.

Input, found by name in the directories (each name at most once over all of them), for every
point P in 1000, 2000, 1250, 1750, 1500, 1000b (P's requested MHz is its number; 1000b is the
repeat of 1000, the anchor is 1000):
  calib-<P>-4096.csv, calib-<P>-8192.csv   alu_test --iters 4096 / 8192 (tests/perf/frame_csv.h
      header frame,cpu_begin_ns,cpu_submit_ns,gpu_begin_ns,gpu_end_ns,flip_ns; one row per
      repetition; T = gpu_end_ns - gpu_begin_ns)
  clk-<P>-long.csv, clk-<P>-short.csv      clk_test, two window lengths: first line
      "# clk_test loops=N groups=G waves_per_wg=1 counter_khz=K reps=R", then the header
      rep,wg,wave,se,sa,wgp,simd,c0,c1,m0,r0,m1,r1, one row per wave per repetition; c0 / c1 =
      the CP's counter (counter_khz) before / after the repetition's dispatch, m = s_memtime,
      r = s_memrealtime, 0 / 1 = start / end of the wave's window.

Definitions:
  dev(x)  = the largest |x_i / median(x) - 1| over the repetitions.
  q       = per wave (m1 - m0) / (r1 - r0) [s_memtime ticks per s_memrealtime tick];
            q_rep = median over the repetition's waves; q_P = median of q_rep (long window).
  s_P     = (median T8192 - median T4096) / 4096 [ns per iteration];
            f_cal(P) = 1000 MHz * s_1000 / s_P.
            dev(s_P) = (T8192 * dev(T8192) + T4096 * dev(T4096)) / (T8192 - T4096) (T medians):
            the worst-case relative error of a difference whose two terms each err by their dev.
  a_i     = (dr_long_i - dr_short_i) / (dc_long_i - dc_short_i), repetition i of long paired
            with repetition i of short, dr_i = max r1 - min r0, dc_i = c1 - c0 [s_memrealtime
            ticks per CP tick]; a_P = median a_i.
  f_rt    = a_P * counter_khz / 1000 [MHz, the rate of s_memrealtime].
  f_est   = f_rt * q_P [MHz, the rate of s_memtime].
  tol_P   = dev(q_rep, P) + dev(q_rep, 1000) + dev(s_P) + dev(s_1000)  (no hand factor).
  gap_P   = |f_req(P) / f_req(nearest other request) - 1| (1000 and 1000b are not each other's
            nearest; on a tie the smaller relative gap). Inconclusive (FAIL) when
            tol_P >= gap_P / 2.

Checks:
  (a) every a_P within dev(a_i, P) + max over P of dev(a_i) of the mean of the a_P.
  (b) |(q_P / q_1000) / (f_cal(P) / 1000) - 1| <= tol_P at every point.
  (d) each SE's q_P (median over repetitions of the median over that SE's waves) within tol_P
      of q_P. Reported: the per-SE median of m - q_P * r over the long window's samples [ticks].
Controls, on the same data; each MUST fail, or the verdict is FAIL:
  1. (b) with f_cal(P) replaced by 1000 must fail at every point whose request is not 1000.
  2. (b) against the nearest other point's f_cal must fail at every point.
  3. (a) with m in place of r, within each SE (dm_SE,i = max m1 - min m0 over that SE's waves
     in repetition i, a_SE from the long / short pair as for a) must fail for every SE.
Reported, not judged: f_rt, f_est against the request and f_cal, q_short / q_long - 1 (the read
latency's bias), whether every r0 / r1 lies in [c0, c1] of its repetition, s_memtime ticks per
loop iteration ((median dm long - median dm short) / (loops long - loops short)), the ranges of
r0 - c0 and c1 - r1, and how many waves read r0 before c0.

Exit: 0 VERDICT PASS, 1 VERDICT FAIL, 3 an input file missing or malformed (named).
--selftest exits 0 only when every synthetic case gives its expected result.
"""
import csv
import io
import os
import random
import statistics
import sys
import tempfile

POINTS = ["1000", "2000", "1250", "1750", "1500", "1000b"]
ANCHOR = "1000"
ITERS = (4096, 8192)
CALIB_HEADER = ["frame", "cpu_begin_ns", "cpu_submit_ns", "gpu_begin_ns", "gpu_end_ns",
                "flip_ns"]
CLK_HEADER = ["rep", "wg", "wave", "se", "sa", "wgp", "simd", "c0", "c1", "m0", "r0", "m1",
              "r1"]


class InputError(Exception):
    pass


def req_mhz(p):
    return int(p.rstrip("b"))


def med(x):
    return statistics.median(x)


def dev(x):
    m = med(x)
    if m == 0:
        return float("inf")
    return max(abs(v / m - 1) for v in x)


def find(dirs, name):
    hits = [os.path.join(d, name) for d in dirs if os.path.isfile(os.path.join(d, name))]
    if not hits:
        raise InputError(f"{name}: missing (looked in {', '.join(dirs)})")
    if len(hits) > 1:
        raise InputError(f"{name}: found more than once ({', '.join(hits)})")
    return hits[0]


def read_calib(path):
    with open(path, newline="", encoding="ascii", errors="strict") as f:
        rows = list(csv.reader(f))
    if not rows or [c.strip() for c in rows[0]] != CALIB_HEADER:
        raise InputError(f"{path}: header is not {','.join(CALIB_HEADER)}")
    t = []
    for n, row in enumerate(rows[1:], 2):
        if not row:
            continue
        try:
            b, e = int(row[3]), int(row[4])
        except (IndexError, ValueError):
            raise InputError(f"{path}: line {n}: gpu_begin_ns / gpu_end_ns not integers")
        if e <= b:
            raise InputError(f"{path}: line {n}: gpu_end_ns <= gpu_begin_ns")
        t.append(e - b)
    if len(t) < 2:
        raise InputError(f"{path}: fewer than 2 repetitions")
    return t


def read_clk(path):
    with open(path, newline="", encoding="ascii", errors="strict") as f:
        first = f.readline().strip()
        rest = f.read()
    parts = first.split()
    if len(parts) < 2 or parts[0] != "#" or parts[1] != "clk_test":
        raise InputError(f"{path}: first line is not '# clk_test ...'")
    meta = {}
    for kv in parts[2:]:
        k, sep, v = kv.partition("=")
        try:
            meta[k] = int(v)
        except ValueError:
            raise InputError(f"{path}: first line: '{kv}' is not key=integer")
    for k in ("loops", "groups", "waves_per_wg", "counter_khz", "reps"):
        if k not in meta:
            raise InputError(f"{path}: first line has no {k}=")
    rows = list(csv.reader(io.StringIO(rest)))
    if not rows or [c.strip() for c in rows[0]] != CLK_HEADER:
        raise InputError(f"{path}: header is not {','.join(CLK_HEADER)}")
    reps = {}
    for n, row in enumerate(rows[1:], 3):
        if not row:
            continue
        if len(row) != len(CLK_HEADER):
            raise InputError(f"{path}: line {n}: {len(row)} fields, not {len(CLK_HEADER)}")
        try:
            v = dict(zip(CLK_HEADER, (int(c) for c in row)))
        except ValueError:
            raise InputError(f"{path}: line {n}: a field is not a decimal integer")
        if v["m1"] <= v["m0"] or v["r1"] <= v["r0"] or v["c1"] <= v["c0"]:
            raise InputError(f"{path}: line {n}: m1 <= m0, r1 <= r0 or c1 <= c0")
        rep = reps.setdefault(v["rep"], [])
        if rep and (rep[0]["c0"], rep[0]["c1"]) != (v["c0"], v["c1"]):
            raise InputError(f"{path}: line {n}: c0 / c1 differ within repetition {v['rep']}")
        rep.append(v)
    want = meta["groups"] * meta["waves_per_wg"]
    if len(reps) != meta["reps"]:
        raise InputError(f"{path}: {len(reps)} repetitions, header says {meta['reps']}")
    for r, w in reps.items():
        if len(w) != want:
            raise InputError(f"{path}: repetition {r}: {len(w)} waves, expected {want}")
    return meta, reps


def q_wave(w):
    return (w["m1"] - w["m0"]) / (w["r1"] - w["r0"])


def q_reps(reps, se=None):
    out = []
    for r in sorted(reps):
        ws = [w for w in reps[r] if se is None or w["se"] == se]
        if ws:
            out.append(med([q_wave(w) for w in ws]))
    return out


def span(ws, a, b):
    return max(w[b] for w in ws) - min(w[a] for w in ws)


def slopes(long_reps, short_reps, cnt0, cnt1, path, se=None):
    """a_i per repetition; with se, dr / dm over that SE's waves only."""
    if sorted(long_reps) != sorted(short_reps):
        raise InputError(f"{path}: long and short windows have different repetition numbers")
    a = []
    for i in sorted(long_reps):
        L, S = long_reps[i], short_reps[i]
        dcl, dcs = L[0]["c1"] - L[0]["c0"], S[0]["c1"] - S[0]["c0"]
        if se is not None:
            L = [w for w in L if w["se"] == se]
            S = [w for w in S if w["se"] == se]
            if not L or not S:
                raise InputError(f"{path}: repetition {i}: SE {se} has no wave in a window")
        if dcl == dcs:
            raise InputError(f"{path}: repetition {i}: dc_long == dc_short")
        a.append((span(L, cnt0, cnt1) - span(S, cnt0, cnt1)) / (dcl - dcs))
    return a


def nearest(p):
    others = [o for o in dict.fromkeys(req_mhz(x) for x in POINTS) if o != req_mhz(p)]
    f = req_mhz(p)
    best = min(others, key=lambda o: (abs(o - f), abs(f / o - 1)))
    return best, abs(f / best - 1)


def point_of_req(mhz):
    return next(p for p in POINTS if req_mhz(p) == mhz)


def judge(dirs, out=sys.stdout):
    """Returns (exit code, list of reasons, details dict)."""
    pr = lambda *a: print(*a, file=out)
    try:
        cal, lng, sht = {}, {}, {}
        khz = None
        for p in POINTS:
            cal[p] = {it: read_calib(find(dirs, f"calib-{p}-{it}.csv")) for it in ITERS}
            for kind, store in (("long", lng), ("short", sht)):
                path = find(dirs, f"clk-{p}-{kind}.csv")
                meta, reps = read_clk(path)
                if khz is None:
                    khz = meta["counter_khz"]
                elif meta["counter_khz"] != khz:
                    raise InputError(f"{path}: counter_khz={meta['counter_khz']}, others {khz}")
                store[p] = (path, meta, reps)
        for p in POINTS:
            if lng[p][1]["loops"] <= sht[p][1]["loops"]:
                raise InputError(f"{lng[p][0]}: loops not above the short window's")
            slopes(lng[p][2], sht[p][2], "r0", "r1", lng[p][0])
            for se in {w["se"] for P in POINTS for ws in lng[P][2].values() for w in ws}:
                slopes(lng[p][2], sht[p][2], "m0", "m1", lng[p][0], se)
    except InputError as e:
        pr(f"INPUT ERROR: {e}")
        return 3, [str(e)], {}
    except OSError as e:
        pr(f"INPUT ERROR: {e}")
        return 3, [str(e)], {}
    except UnicodeDecodeError as e:
        pr(f"INPUT ERROR: a file is not ASCII ({e})")
        return 3, [str(e)], {}

    S = {}
    ses = sorted({w["se"] for p in POINTS for ws in lng[p][2].values() for w in ws})
    for p in POINTS:
        t4, t8 = med(cal[p][4096]), med(cal[p][8192])
        if t8 <= t4:
            pr(f"INPUT ERROR: calib-{p}: median T8192 <= median T4096")
            return 3, [f"calib-{p}: median T8192 <= median T4096"], {}
        d4, d8 = dev(cal[p][4096]), dev(cal[p][8192])
        S[p] = {"s": (t8 - t4) / 4096, "dev_s": (t8 * d8 + t4 * d4) / (t8 - t4)}
        qr = q_reps(lng[p][2])
        qs = q_reps(sht[p][2])
        S[p].update(q=med(qr), dev_q=dev(qr), q_short=med(qs))
        a = slopes(lng[p][2], sht[p][2], "r0", "r1", lng[p][0])
        S[p].update(a=med(a), dev_a=dev(a))
        for se in ses:
            am = slopes(lng[p][2], sht[p][2], "m0", "m1", lng[p][0], se)
            S[p][f"am{se}"], S[p][f"dev_am{se}"] = med(am), dev(am)
        inside = all(w["c0"] <= w[k] <= w["c1"] for reps in (lng[p][2], sht[p][2])
                     for ws in reps.values() for w in ws for k in ("r0", "r1"))
        S[p]["r_in_c"] = inside
        # Reported, not judged: s_memtime ticks per loop iteration (the two windows' median dm
        # differ by the loops alone), and where r0 / r1 fall against c0 / c1 [CP ticks].
        dml = med([w["m1"] - w["m0"] for ws in lng[p][2].values() for w in ws])
        dms = med([w["m1"] - w["m0"] for ws in sht[p][2].values() for w in ws])
        S[p]["m_per_loop"] = (dml - dms) / (lng[p][1]["loops"] - sht[p][1]["loops"])
        allw = [w for reps in (lng[p][2], sht[p][2]) for ws in reps.values() for w in ws]
        S[p]["r0_c0"] = (min(w["r0"] - w["c0"] for w in allw), max(w["r0"] - w["c0"] for w in allw))
        S[p]["c1_r1"] = (min(w["c1"] - w["r1"] for w in allw), max(w["c1"] - w["r1"] for w in allw))
        S[p]["r0_before_c0"] = (sum(1 for w in allw if w["r0"] < w["c0"]), len(allw))
    A = S[ANCHOR]
    reasons = []
    ctrl_fail = {1: True, 2: True, 3: True}
    for p in POINTS:
        x = S[p]
        x["f_cal"] = 1000.0 * A["s"] / x["s"]
        x["tol"] = x["dev_q"] + A["dev_q"] + x["dev_s"] + A["dev_s"]
        nb, gap = nearest(p)
        x["nearest"], x["half_gap"] = nb, gap / 2
        x["ratio"] = (x["q"] / A["q"]) / (x["f_cal"] / 1000.0) - 1
        x["ok_b"] = abs(x["ratio"]) <= x["tol"]
        x["inconclusive"] = x["tol"] >= x["half_gap"]
        x["f_rt"] = x["a"] * khz / 1000.0
        x["f_est"] = x["f_rt"] * x["q"]

    # (a), and control 3 the same way with m, per SE
    def check_a(key, dkey):
        mean = statistics.fmean(S[p][key] for p in POINTS)
        lim = max(S[p][dkey] for p in POINTS)
        bad = [p for p in POINTS if abs(S[p][key] / mean - 1) > S[p][dkey] + lim]
        return mean, bad
    mean_a, bad_a = check_a("a", "dev_a")
    ctl3 = {se: check_a(f"am{se}", f"dev_am{se}") for se in ses}

    pr(f"counter_khz={khz}; q in s_memtime ticks per s_memrealtime tick, a in s_memrealtime "
       f"ticks per CP tick, f_* in MHz")
    pr(f"{'point':>6} {'req':>5} {'f_cal':>9} {'q':>10} {'a':>9} {'f_rt':>9} {'f_est':>9} "
       f"{'ratio-1':>9} {'tol':>8} {'gap/2':>7}  verdict")
    for p in POINTS:
        x = S[p]
        v = "PASS"
        if x["inconclusive"]:
            v = "FAIL inconclusive"
        elif not x["ok_b"]:
            v = "FAIL (b)"
        pr(f"{p:>6} {req_mhz(p):>5} {x['f_cal']:9.2f} {x['q']:10.6f} {x['a']:9.6f} "
           f"{x['f_rt']:9.3f} {x['f_est']:9.2f} {x['ratio']:+9.5f} {x['tol']:8.5f} "
           f"{x['half_gap']:7.4f}  {v}")
        if x["inconclusive"]:
            reasons.append(f"inconclusive at {p} (tol {x['tol']:.4f} >= gap/2 "
                           f"{x['half_gap']:.4f})")
        if not x["ok_b"]:
            reasons.append(f"(b) at {p} (|ratio-1| {abs(x['ratio']):.5f} > tol {x['tol']:.5f})")
    pr("reported: f_est / req - 1, f_est / f_cal - 1, q_short / q_long - 1, r in [c0,c1]")
    for p in POINTS:
        x = S[p]
        pr(f"  {p:>6}: {x['f_est'] / req_mhz(p) - 1:+.5f} {x['f_est'] / x['f_cal'] - 1:+.5f} "
           f"{x['q_short'] / x['q'] - 1:+.6f} {'yes' if x['r_in_c'] else 'no'}")
    pr("reported: s_memtime ticks per loop iteration; r0 - c0 and c1 - r1 [CP ticks, min..max]; "
       "waves with r0 < c0")
    for p in POINTS:
        x = S[p]
        pr(f"  {p:>6}: {x['m_per_loop']:.5f}; {x['r0_c0'][0]}..{x['r0_c0'][1]}; "
           f"{x['c1_r1'][0]}..{x['c1_r1'][1]}; {x['r0_before_c0'][0]} of {x['r0_before_c0'][1]}")
    pr(f"(a) mean a {mean_a:.6f}; per point |a/mean-1| vs dev_a(P)+max dev_a: "
       + ", ".join(f"{p} {abs(S[p]['a'] / mean_a - 1):.5f}/"
                   f"{S[p]['dev_a'] + max(S[o]['dev_a'] for o in POINTS):.5f}" for p in POINTS)
       + ("  PASS" if not bad_a else f"  FAIL at {', '.join(bad_a)}"))
    if bad_a:
        reasons.append(f"(a) at {', '.join(bad_a)}")

    # (d)
    bad_d = []
    pr(f"(d) per SE q / q_P - 1 (tol_P), and median m - q_P*r [ticks], SEs {ses}")
    for p in POINTS:
        x = S[p]
        cells = []
        for se in ses:
            qs = q_reps(lng[p][2], se)
            if not qs:
                continue
            d = med(qs) / x["q"] - 1
            resid = med([w[m] - x["q"] * w[r] for ws in lng[p][2].values() for w in ws
                         if w["se"] == se for m, r in (("m0", "r0"), ("m1", "r1"))])
            flag = "" if abs(d) <= x["tol"] else "!"
            if flag:
                bad_d.append(f"{p} SE{se}")
            cells.append(f"SE{se} {d:+.5f}{flag} {resid:.0f}")
        pr(f"  {p:>6} (tol {x['tol']:.5f}): " + "; ".join(cells))
    pr("(d) " + ("PASS" if not bad_d else f"FAIL at {', '.join(bad_d)}"))
    if bad_d:
        reasons.append(f"(d) at {', '.join(bad_d)}")

    # controls
    pr("controls (each must fail):")
    c1 = []
    for p in POINTS:
        if req_mhz(p) == req_mhz(ANCHOR):
            continue
        r = abs(S[p]["q"] / A["q"] - 1)
        c1.append((p, r > S[p]["tol"], r))
    ok1 = all(f for _, f, _ in c1)
    pr("  1 f_cal := 1000: " + ", ".join(f"{p} {r:.4f} {'fails' if f else 'PASSES'}"
                                         for p, f, r in c1)
       + ("  -> control failed as required" if ok1 else "  -> CONTROL DID NOT FAIL"))
    c2 = []
    for p in POINTS:
        fn = S[point_of_req(S[p]["nearest"])]["f_cal"]
        r = abs((S[p]["q"] / A["q"]) / (fn / 1000.0) - 1)
        c2.append((p, r > S[p]["tol"], r))
    ok2 = all(f for _, f, _ in c2)
    pr("  2 nearest f_cal: " + ", ".join(f"{p} {r:.4f} {'fails' if f else 'PASSES'}"
                                         for p, f, r in c2)
       + ("  -> control failed as required" if ok2 else "  -> CONTROL DID NOT FAIL"))
    ok3 = all(bad for _, bad in ctl3.values())
    pr("  3 (a) with m, per SE: " + "; ".join(
        f"SE{se} mean {mean:.6f} outside at {', '.join(bad) or 'none'} "
        f"{'fails' if bad else 'PASSES'}" for se, (mean, bad) in ctl3.items())
       + ("  -> control failed as required" if ok3 else "  -> CONTROL DID NOT FAIL"))
    for n, ok in ((1, ok1), (2, ok2), (3, ok3)):
        ctrl_fail[n] = ok
        if not ok:
            reasons.append(f"control {n} did not fail")

    if reasons:
        pr("VERDICT FAIL: " + "; ".join(reasons))
        return 1, reasons, {"controls_failed": ctrl_fail}
    pr("VERDICT PASS")
    return 0, reasons, {"controls_failed": ctrl_fail}


# ---------------------------------------------------------------- selftest (synthetic data)

TRUE_MHZ = {"1000": 1000.0, "2000": 1981.0, "1250": 1250.0, "1750": 1750.0, "1500": 1500.0,
            "1000b": 1000.0}


def synth(d, seed=1, cal_noise=2e-4, m_const=False, r_follows=False, slow_se=None):
    """Writes one synthetic run of every point into d. Times in us; counters as integers.
    Calibration T = iters * K / f + O; m counts at f (MHz = ticks per us), r and the CP's
    counter at 100 MHz, each with its own offset; 4 SEs, 4 waves each."""
    rnd = random.Random(seed)
    K, O, KHZ = 500.0, 170.0, 100000
    CPI, LOOPS = 4, {"long": 200000, "short": 50000}
    NSE, GROUPS, REPS = 4, 16, 10
    t = 1.0e6
    c_off, r_off, m_off = 5_000_000_000, 3_000_000_123, 70_000_000_456
    for p in POINTS:
        f = TRUE_MHZ[p]
        for it in ITERS:
            with open(os.path.join(d, f"calib-{p}-{it}.csv"), "w", newline="") as fh:
                fh.write(",".join(CALIB_HEADER) + "\n")
                for i in range(20):
                    T = (it * K / f + O) * (1 + rnd.gauss(0, cal_noise))
                    b = 1_000_000_000 + i * 10_000_000
                    fh.write(f"{i},{b - 5000},{b - 2000},{b},{b + int(T * 1000)},\n")
        fm = 1000.0 if m_const else f
        fr = 100.0 * f / 1000.0 if r_follows else 100.0
        for kind, loops in LOOPS.items():
            lines = [f"# clk_test loops={loops} groups={GROUPS} waves_per_wg=1 "
                     f"counter_khz={KHZ} reps={REPS}", ",".join(CLK_HEADER)]
            for rep in range(REPS):
                t0 = t
                c0 = int(c_off + 100.0 * t0)
                d0 = t0 + 15.0 + rnd.uniform(0, 5)
                waves, end = [], 0.0
                for wg in range(GROUPS):
                    se = wg % NSE
                    fse = fm * (0.95 if se == slow_se else 1.0)
                    ts = d0 + rnd.uniform(0, 2)
                    te = ts + loops * CPI / f + rnd.uniform(0, 0.5)
                    lat = 0.3
                    m0, m1 = int(m_off + fse * ts), int(m_off + fse * te)
                    r0, r1 = int(r_off + fr * (ts + lat)), int(r_off + fr * (te + lat))
                    end = max(end, te + lat)
                    waves.append((wg, se, m0, r0, m1, r1))
                t = end + 2.0 + rnd.uniform(0, 2)
                c1 = int(c_off + 100.0 * t)
                for wg, se, m0, r0, m1, r1 in waves:
                    lines.append(f"{rep},{wg},0,{se},0,{wg // NSE},0,{c0},{c1},{m0},{r0},"
                                 f"{m1},{r1}")
                t += 50.0
            with open(os.path.join(d, f"clk-{p}-{kind}.csv"), "w", newline="") as fh:
                fh.write("\n".join(lines) + "\n")
        t += 1.0e6


def selftest():
    cases = [
        ("base", {}, 0, None),
        ("s_memtime at a constant rate", {"m_const": True}, 1, "(b)"),
        ("s_memrealtime following the clock", {"r_follows": True}, 1, "(a)"),
        ("one SE's s_memtime 5 % slower", {"slow_se": 2}, 1, "(d)"),
        ("calibration noise above half the gap", {"cal_noise": 0.03}, 1, "inconclusive"),
        ("a missing file", {"_missing": "clk-1500-short.csv"}, 3, "clk-1500-short.csv"),
    ]
    all_ok = True
    for name, kw, want, needle in cases:
        kw = dict(kw)
        missing = kw.pop("_missing", None)
        with tempfile.TemporaryDirectory(prefix="clk_judge_") as d:
            synth(d, **kw)
            if missing:
                os.remove(os.path.join(d, missing))
            buf = io.StringIO()
            code, reasons, det = judge([d], buf)
        ok = code == want
        if ok and needle:
            ok = any(needle in r for r in reasons)
        if ok and name == "base":
            ok = all(det["controls_failed"].values())
        if ok and "slow_se" in kw:
            ok = det["controls_failed"][3]
        if name == "base" or not ok:
            sys.stdout.write(buf.getvalue())
        last = buf.getvalue().strip().splitlines()[-1]
        print(f"{'ok' if ok else 'FAIL'}: {name}: exit {code} (expected {want}): {last}")
        all_ok &= ok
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
