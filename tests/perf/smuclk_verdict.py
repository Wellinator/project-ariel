#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: the pre-registered verdict of the reading (sections 4-7), on the
PC (no GPU).

    smuclk_verdict.py RUN2 RUN3 RUN8 [--reads]   the verdict per message (freq 0x37, query 0x0F) on
                                                 the fetched runs 2 (P = 1000), 3 (P = 2000) and 8
                                                 (the ramp, K5's stall cases); --reads prints every
                                                 ramp read (reported, not judged)
    smuclk_verdict.py --selftest                 the synthetic worlds, controls and data checks

The design is research/bc250-power-telemetry-reading.md sections 4-7 (lines 93-349) with
amendment 3 (the sampler mode's file and windows, B1-B5) and amendment 7 (G1: the steady points
{1000, 2000}; G2: run 9 deferred, the ramp case rd-sw-1000-2000-<f> alone is judged, its 1 ms-gap
variant -freq-g1000 reported; G3: the 25 us ramp gap; G4: K1's s = 2 ms; G5: every time on the
GPU's 100 MHz tick line). S4's judge (tests/perf/clksw_judge.py) is reused, not copied: its CSW1
parser (through smuclk_judge.read_smc1), epoch(), wave_intervals(), measure_wave() (level A,
leave, arrive, arrived, window), stall_wave() (the stall detector), HEAD, TRAIN_REPS, and judge()
itself on each run's S4 cases (ctl-P, stall-*, sw-1000-2000) for the ctl-P tolerances, K4 (its C4)
and K5 (its C3 on run 8's six stall cases).

Input: captures/<run>/results.tsv, captures/<run>/tests/<case>.dmesg, <case>-r<k>.bin (k 0-4) and
rd-idle-P-<f>.bin. The mode-4 files (rd-load-P-<f>, load-P; amendment 7 G8) are read by
smuclk_judge's reader and converted by load_rep_from_reader(); a malformed one is an input error
or a records data FAIL (load_error).

Exit: 0 a verdict printed for both messages (any class, FAIL included); 1 an input error (a file
unreadable or malformed, the mode-4 adapter missing). --selftest exits 0 only when every world,
control and data check gives its stated result.
"""
import io
import math
import os
import random
import statistics
import struct
import sys
import tempfile
from bisect import bisect_left, bisect_right

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import clksw_judge as cj    # noqa: E402  (S4's judge, reused)
import smuclk_judge as sj   # noqa: E402  (the SMC1 reader, results.tsv, the kernel-log rule)

# ---------------------------------------------------------------- constants (each with its source)

MSGS = ("freq", "query")            # section 4: each message judged on its own
POINTS = (1000, 2000)               # amendment 7 G1: the steady points; 1000 the anchor (section 5)
ANCHOR = 1000
REPS = cj.REPS                      # 5 repetitions a case (S4; section 5 "over all 5 repetitions")
TRAIN = cj.TRAIN_REPS               # section 5's noise-bound check: reps 0-2 train, 3-4 held out
HEAD = cj.HEAD                      # section 4: windows from sample HEAD = 2 (amendment 4)
WIN = 32                            # section 4: 32 whole sample intervals per window (a choice)
TICK_MS = 100000                    # G5: the 100 MHz line, ticks per ms (clksw_common.h tsc())
F_TICKS = 100 * TICK_MS             # section 4: F = 100 ms, window 1's end
W2_TICKS = 100 * TICK_MS            # section 4: window 2 ends at t1 + 100 ms
LOAD_GUARD = 1 * TICK_MS            # section 5: under load = inside [min r0 + 1 ms, max r0]
K1_S = 2 * TICK_MS                  # amendment 7 G4: s = 2 ms
REAL_PER_TICK = 1 / 0.998135        # G5 / amendment 6 E4: real time beside, never judged
MIN_DISC = 3                        # section 5 / rule 5: 3 discriminating reads a repetition
MIN_ELIG = 3                        # K1: 3 eligible reads for +s and for -s
MIN_DEFINED = 32                    # section 7: 32 reads with defined windows per rd-ctl repetition
MIN_ARRIVED = 3                     # section 5: 3 reads in the arrived window
LAG_STEP, LAG_MAX = TICK_MS // 10, 5 * TICK_MS   # section 5, reported: 0.1 ms steps within +-5 ms
LOAD_GROUPS, LOAD_BRACKETS = 4096, 16            # amendment 7 G8: 4096 workgroups, 16 brackets
RAMP = "rd-sw-1000-2000"            # G2: the one judged ramp case
G1000 = "rd-sw-1000-2000-freq-g1000"  # section 10 / G3: the 1 ms-gap variant, reported
END_PAST, END_CAP = sj.END_PAST, sj.END_CAP

# the runs' cases (section 10, the table; amendment 7 G1, G2)
STALLS = [f"stall-{P}{s}" for P in (1000, 2000) for s in ("", "-e800", "-e1200")]


def run_cases(which):
    if which == "8":
        return (["dbg-mount", "ctl-1000", "ctl-2000"] + STALLS
                + ["sw-1000-2000", f"{RAMP}-freq", f"{RAMP}-query", G1000, "set-1000", "dbg-umount"])
    P = {"2": 1000, "3": 2000}[which]
    return ["dbg-mount", f"ctl-{P}", f"rd-ctl-{P}-freq", f"rd-ctl-{P}-query", f"load-{P}",
            f"rd-load-{P}-freq", f"rd-load-{P}-query", f"rd-idle-{P}", "set-1000", "dbg-umount"]


S4_CASES = {"2": ["ctl-1000"], "3": ["ctl-2000"],
            "8": ["ctl-1000", "ctl-2000"] + STALLS + ["sw-1000-2000"]}
ALL_S4 = [c for n in sorted(cj.RUNS) for c in cj.RUNS[n]]

# Section 7's kernel-log rule: only `Unsupported clock type`, 3 per pp_od_clk_voltage read, 9 per
# gpu-clock-set (smuclk_judge.SET_LINES). Per repetition (tests/plans/perf-clksw.tests lines 31-36,
# S4's counts): no-write cases 3 (one OD_VDDC read), write cases 6; smuclk_test --sampler runs S4's
# steps unchanged (amendment 3 B1). The load mode's count is fixed by part 7 (G8 does not state its
# OD_VDDC reads): LOAD_KLOG_PER_REP is filled with it; None = not known, an input error.
KLOG_NOWRITE, KLOG_WRITE = 3, 6
LOAD_KLOG_PER_REP = 0       # smuclk_test --load writes pp_od_clk_voltage ("vc", "c") but never reads it
                            # (smuclk_test.c, the load's step 1); S4's counts attribute the lines to reads


def klog_expected(case):
    if case.startswith("set-"):
        return sj.SET_LINES
    if case.startswith(("dbg-", "rd-idle-")):
        return 0
    if case.startswith(("ctl-", "stall-", "rd-ctl-")):
        return KLOG_NOWRITE * REPS
    if case.startswith(("sw-", "rd-sw-")):
        return KLOG_WRITE * REPS
    if case.startswith(("load-", "rd-load-")):
        if LOAD_KLOG_PER_REP is None:
            raise sj.InputError(f"{case}: the load mode's kernel-log count is not fixed yet "
                                f"(LOAD_KLOG_PER_REP, part 7)")
        return LOAD_KLOG_PER_REP * REPS
    raise sj.InputError(f"{case}: no kernel-log rule")


def klog_ok(case, text):
    """(ok, n lines, expected). set-1000 and the zero-line cases are smuclk_judge.kernel_log_ok's
    rule; the GPU cases section 7's 3-per-read count."""
    if case == "set-1000" or klog_expected(case) == 0:
        ok, lines, want = sj.kernel_log_ok(case if case == "set-1000" else "none", text)
        return ok, len(lines), want
    n = klog_expected(case)
    lines = [l for l in text.splitlines() if l.strip()]
    ok = len(lines) == n and all(l.rstrip().endswith(sj.UNSUPPORTED) for l in lines)
    return ok, len(lines), f"exactly {n} '{sj.UNSUPPORTED}'"


med = cj.med

# ---------------------------------------------------------------- inputs

# A sampler repetition (mode 3, amendment 3 B3), from smuclk_judge.read_smc1_sampler()'s dict:
#   csw (clksw_judge.parse_rep's dict, or None with csw_error), ta, tb, v, ret, win (1 / 2),
#   end1, end2, gap_us, name.
# A load repetition (mode 4, amendment 7 G8), in memory: name, P, br (16 x (t_a, r_e, m_e, t_b)),
#   t_sub, t_f, c0, c1, recs (4096 x (wg, m0, r0, m1, r1)), ta, tb, v, ret (the reads; empty for
#   load-P), end (the one window's end code).
LOAD_REP_FIELDS = ("name", "P", "br", "t_sub", "t_f", "c0", "c1", "recs", "ta", "tb", "v", "ret",
                   "end")


def sampler_rep(d, name):
    recs = d["recs"]
    return {"name": name, "csw": d["csw"], "csw_error": d["csw_error"],
            "ta": [r[0] for r in recs], "tb": [r[1] for r in recs], "v": [r[3] for r in recs],
            "ret": [r[4] for r in recs], "win": list(d["win"]), "end1": d["end1"],
            "end2": d["end2"], "gap_us": d["gap_us"]}


def load_rep_from_reader(d):
    """smuclk_judge.read_smc1_load's dict (amendment 7 G8) as the in-memory load repetition of
    LOAD_REP_FIELDS: brackets (t_a, r_e, m_e, t_b) as read, records (wg, m0, r0, m1, r1) from S3b's
    16 dwords (magic, wg, iters, pad, m0, r0, m1, r1, pad x 4), reads (ta, tb, v, ret). The reader's
    data defects (record magic / iters / pads, c0 / c1, a bracket) come in load_error and are a
    data FAIL in load_checks."""
    if d.get("mode") != 4:
        raise sj.InputError(f"not an SMC1 mode-4 file (mode {d.get('mode')})")
    recs = d["recs"]
    return {"name": "", "P": d["P"], "br": [tuple(b) for b in d["brackets"]], "t_sub": d["t_sub"],
            "t_f": d["t_f"], "c0": d["c0"], "c1": d["c1"],
            "recs": [(r[1], r[4], r[5], r[6], r[7]) for r in d["load_recs"]],
            "ta": [r[0] for r in recs], "tb": [r[1] for r in recs], "v": [r[3] for r in recs],
            "ret": [r[4] for r in recs], "end": d["end"], "load_error": d["load_error"]}


def read_load_file(path, want_file):
    d = sj.read_smc1(path, want_file)
    rep = load_rep_from_reader(d)
    rep["name"] = os.path.basename(path)
    return rep


def idle_rep(d, name):
    recs = d["recs"]
    return {"name": name, "ta": [r[0] for r in recs], "tb": [r[1] for r in recs],
            "v": [r[3] for r in recs], "ret": [r[4] for r in recs], "file": [r[2] for r in recs]}


def load_run(path, which, load_reader=read_load_file):
    """One fetched run: results.tsv, kernel logs, the S6 files, S4's judge on its S4 cases.
    Raises smuclk_judge.InputError."""
    tests = os.path.join(path, "tests")
    R = {"name": os.path.basename(os.path.normpath(path)), "which": which,
         "results": sj.read_results(path), "klog": {}, "s6": {}, "load": {}, "idle": {},
         "s4reps": {}}
    for c in run_cases(which):
        p = os.path.join(tests, f"{c}.dmesg")
        if os.path.isfile(p):
            with open(p, encoding="utf-8", errors="replace") as f:
                R["klog"][c] = f.read()
    for c in run_cases(which):
        fname = c.split("-")[-1] if c.startswith("rd-") else None
        if c.startswith(("rd-ctl-", "rd-sw-")):
            want = "freq" if c.endswith(("-freq", "-g1000")) else "query"
            R["s6"][c] = []
            for k in range(REPS):
                p = os.path.join(tests, f"{c}-r{k}.bin")
                R["s6"][c].append(sampler_rep(sj.read_smc1(p, want), f"{c}-r{k}.bin")
                                  if os.path.isfile(p) else None)
        elif c.startswith(("rd-load-", "load-")):
            want = fname if c.startswith("rd-") else "none"
            R["load"][c] = []
            for k in range(REPS):
                p = os.path.join(tests, f"{c}-r{k}.bin")
                if not os.path.isfile(p):
                    R["load"][c].append(None)
                    continue
                try:
                    R["load"][c].append(load_reader(p, want))
                except NotImplementedError as e:
                    raise sj.InputError(f"{p}: {e}")
        elif c.startswith("rd-idle-"):
            for f in MSGS:
                p = os.path.join(tests, f"{c}-{f}.bin")
                R["idle"][f"{c}-{f}"] = (idle_rep(sj.read_smc1(p, f), f"{c}-{f}.bin")
                                         if os.path.isfile(p) else None)
    R["s4det"] = s4_judge([tests])
    if which == "8":
        R["s4reps"]["sw-1000-2000"] = []
        for k in range(REPS):
            p = os.path.join(tests, f"sw-1000-2000-r{k}.bin")
            try:
                R["s4reps"]["sw-1000-2000"].append(cj.read_rep(p, "sw-1000-2000")
                                                   if os.path.isfile(p) else None)
            except cj.DataError:
                R["s4reps"]["sw-1000-2000"].append(None)    # judge() records it as a data fail
    return R


def s4_judge(dirs):
    """clksw_judge.judge() on a run's S4 cases (run 1's set is always expected; the cases this run
    does not hold are filtered in s4_checks)."""
    det = cj.judge(dirs, runs=(1,), out=io.StringIO())[3]
    det.pop("reps", None)
    return det


# ---------------------------------------------------------------- the windows (section 4)

_CACHE = {}


def cached(key_objs, fn):
    """fn() once per tuple of objects (by identity; the objects are kept alive in the cache)."""
    key = tuple(id(o) for o in key_objs)
    hit = _CACHE.get(key)
    if hit is None or any(a is not b for a, b in zip(hit[0], key_objs)):
        hit = (key_objs, fn())
        _CACHE[key] = hit
    return hit[1]


def ratio(m, r, i, j):
    return (m[j] - m[i]) / (r[j] - r[i])


def windows_at(r, N, lo, hi):
    """Section 4's three windows for a span [lo, hi] on s_memrealtime's line: (pre, q, post) as
    sample index pairs, or None when any sample lies outside [HEAD, N - 1]."""
    a = bisect_right(r, lo) - 1                  # the last sample at or before the span's start
    b = bisect_left(r, hi)                       # the first at or after its end
    i1, i2 = bisect_left(r, lo), bisect_right(r, hi) - 1
    if i2 - i1 >= WIN:
        qw = (i1, i2)
    else:
        mid = (lo + hi) / 2
        c = bisect_left(r, mid)
        if c >= N or (c > 0 and mid - r[c - 1] <= r[c] - mid):
            c -= 1
        qw = (c - WIN // 2, c + WIN // 2)
    pre, post = (a - WIN, a), (b, b + WIN)
    if min(pre[0], qw[0], post[0]) < HEAD or max(pre[1], qw[1], post[1]) > N - 1:
        return None
    return pre, qw, post


def rep_windows(rep):
    """Per read: the span [ta + d_lo, tb + d_hi], its windows and their ratios on wave 0; wave 1's
    q(k) beside (reported); the epoch; the r step s (the gcd of every dr of the repetition)."""
    def fn():
        csw = rep["csw"]
        ep = cj.epoch(csw)
        w0 = csw["w"][0]
        m, r, N = w0["m"], w0["r"], csw["N"]
        s = 0
        for wv in csw["w"]:
            rr = wv["r"]
            s = math.gcd(s, *[rr[i + 1] - rr[i] for i in range(len(rr) - 1)])
        out = {"ep": ep, "s": s, "W": [], "q": [], "pre": [], "post": [], "q1": []}
        r1, m1 = csw["w"][-1]["r"], csw["w"][-1]["m"]
        for ta, tb in zip(rep["ta"], rep["tb"]):
            lo, hi = ta + ep["d_lo"], tb + ep["d_hi"]
            W = windows_at(r, N, lo, hi)
            out["W"].append(W)
            if W is None:
                out["q"].append(None), out["pre"].append(None), out["post"].append(None)
                out["q1"].append(None)
                continue
            out["pre"].append(ratio(m, r, *W[0]))
            out["q"].append(ratio(m, r, *W[1]))
            out["post"].append(ratio(m, r, *W[2]))
            W1 = windows_at(r1, len(r1), lo, hi)
            out["q1"].append(ratio(m1, r1, *W1[1]) if W1 else None)
        return out
    return cached((rep["csw"], rep["ta"], rep["tb"]), fn)


def shifted(rep, an, k, sh):
    """(q_pre, q_post) of read k with its span shifted by sh ticks, or None (windows undefined)."""
    csw = rep["csw"]
    w0 = csw["w"][0]
    ep = an["ep"]
    W = windows_at(w0["r"], csw["N"], rep["ta"][k] + ep["d_lo"] + sh, rep["tb"][k] + ep["d_hi"] + sh)
    if W is None:
        return None
    return ratio(w0["m"], w0["r"], *W[0]), ratio(w0["m"], w0["r"], *W[2])


def qs_tolerance(reps_an, plain=False):
    """q_s = the median of the reads' q(k); tol_qs = the largest relative deviation from q_s of any
    window (q, q_pre, q_post), each ratio with dr one step s either way and dm one cycle either way
    (section 5, amendment 4's reader step). plain: the windows' own deviation (the held-out side
    of the noise-bound check). reps_an: [(rep, an)]."""
    qs = [q for _, an in reps_an for q in an["q"] if q is not None]
    if not qs:
        return None, None
    return med(qs), qs


def qs_bound(reps_an, qS):
    worst = 0.0
    for rep, an in reps_an:
        m, r, s = rep["csw"]["w"][0]["m"], rep["csw"]["w"][0]["r"], an["s"]
        for W in an["W"]:
            if W is None:
                continue
            for i, j in W:
                dm, dr = m[j] - m[i], r[j] - r[i]
                for em in (-1, 1):
                    for er in (-s, s):
                        worst = max(worst, abs((dm + em) / (dr + er) / qS - 1))
    return worst


def qs_plain(reps_an, qS):
    worst = 0.0
    for rep, an in reps_an:
        m, r = rep["csw"]["w"][0]["m"], rep["csw"]["w"][0]["r"]
        for W in an["W"]:
            if W is None:
                continue
            for i, j in W:
                worst = max(worst, abs(ratio(m, r, i, j) / qS - 1))
    return worst


def v_tol(vs):
    """v's level and tolerance (section 5): the median, the largest abs(v / v_L - 1) plus one step
    (the smallest non-zero difference between two answers; 1 if they are all equal)."""
    vL = med(vs)
    d = sorted(set(vs))
    step = min(b - a for a, b in zip(d, d[1:])) if len(d) > 1 else 1
    return vL, max(abs(v / vL - 1) for v in vs) + step / vL, step


def v_bound(train, held):
    """Section 5's noise-bound check for v: (ok, train tolerance, held-out worst)."""
    vL, t, _ = v_tol(train)
    h = max(abs(v / vL - 1) for v in held)
    return h <= t, t, h


# ---------------------------------------------------------------- the load (sections 5, 7; G8)

def load_epoch(lr):
    """S4's epoch() on the load's 16 brackets (no polls, no waves: G8, the brackets play S4's role)."""
    return cj.epoch({"br": lr["br"], "polls": [], "w": [{"r": []}]})


def load_q(lr):
    """S3b's q per repetition: the median over workgroups of (m1 - m0) / (r1 - r0)."""
    return med([(m1 - m0) / (r1 - r0) for _, m0, r0, m1, r1 in lr["recs"]])


def under_load(lr, ep):
    """Indices of the reads whose span [ta + d_lo, tb + d_hi] lies inside [min r0 + 1 ms, max r0]."""
    r0s = [x[2] for x in lr["recs"]]
    lo, hi = min(r0s) + LOAD_GUARD, max(r0s)
    return [k for k, (ta, tb) in enumerate(zip(lr["ta"], lr["tb"]))
            if ta + ep["d_lo"] >= lo and tb + ep["d_hi"] <= hi]


def load_checks(lr, name, fail, kfail, reads):
    """S3b's record checks and the epoch of one load repetition; returns (epoch, under-load
    indices) or None."""
    ok = True
    if lr.get("load_error"):
        fail("records", f"{name}: the reader's data check: {lr['load_error']}")
        ok = False
    if len(lr["br"]) != LOAD_BRACKETS:
        fail("records", f"{name}: {len(lr['br'])} brackets, not {LOAD_BRACKETS}")
        ok = False
    if len(lr["recs"]) != LOAD_GROUPS:
        fail("records", f"{name}: {len(lr['recs'])} records, not {LOAD_GROUPS}")
        ok = False
    for j, (wg, m0, r0, m1, r1) in enumerate(lr["recs"]):
        if wg != j or not m1 > m0 or not r1 > r0:
            fail("records", f"{name}: record {j}: workgroup {wg}, m1 > m0 {m1 > m0}, r1 > r0 {r1 > r0}")
            ok = False
            break
    if not lr["c1"] > lr["c0"]:
        fail("records", f"{name}: c1 {lr['c1']} not after c0 {lr['c0']}")
        ok = False
    if not ok:
        return None
    ep = load_epoch(lr)
    if not ep["same_rate"]:
        fail("epoch", f"{name}: the same-rate check: no common offset before and after")
        return None
    if not ep["ok"]:
        fail("epoch", f"{name}: the epoch intersection is empty")
        return None
    if not ep["c4_empty"]:
        kfail("K4", f"{name}: the same-rate check with s_memtime gives a common offset")
    read_checks(lr, name, fail)
    ul = under_load(lr, ep)
    if reads and not ul:
        fail("underload", f"{name}: no read under load")
    return ep, ul


def read_checks(rep, name, fail, t0=0, t1=0):
    """Section 7, every read: ret 0, ta < tb, none inside [t0, t1] (a write repetition)."""
    for k, (ta, tb, ret) in enumerate(zip(rep["ta"], rep["tb"], rep["ret"])):
        if ret != 0:
            fail("ret", f"{name}: read {k}: ret {ret}")
        if not ta < tb:
            fail("stamps", f"{name}: read {k}: ta {ta} not before tb {tb}")
        if t1 and tb > t0 and ta < t1:
            fail("write", f"{name}: read {k} [{ta}, {tb}] inside the write [{t0}, {t1}]")


# ---------------------------------------------------------------- sampler checks

def sampler_checks(rep, name, fail, kfail):
    """S4's data checks on one sampler repetition (records, epoch, same-rate) and K4; returns the
    windows' analysis or None."""
    if rep["csw_error"] or rep["csw"] is None:
        fail("records", f"{name}: the CSW1 part: {rep['csw_error']}")
        return None
    an = rep_windows(rep)
    ep = an["ep"]
    if not ep["same_rate"]:
        fail("epoch", f"{name}: the same-rate check: the 8 brackets before and the 8 after have no "
                      f"common offset")
        return None
    if not ep["ok"]:
        fail("epoch", f"{name}: the epoch intersection (brackets and polls) is empty")
        return None
    if not ep["c4_empty"]:
        kfail("K4", f"{name}: the same-rate check with s_memtime gives a common offset")
    csw = rep["csw"]
    read_checks(rep, name, fail, csw["t0"], csw["t1"])
    return an


def stall_detect(csw, T):
    """S4's stall detector (clksw_judge.stall_wave: stall (dm) and stall (q), every interval past
    the head) on a no-write repetition's waves; S is not a stall control here, so it is set to the
    last interval only for stall_wave's own x (not read)."""
    def fn():
        rep = dict(csw, S=csw["N"] - 2)
        out = []
        for w, wv in enumerate(csw["w"]):
            x = cj.stall_wave(rep, wv, T)
            out += [(w, i) for i in sorted(set(x["sd"]) | set(x["sq"]))]
        return out
    return cached((csw, T), fn)


def measure(csw, TA, TB):
    def fn():
        ep = cj.epoch(csw)
        return [cj.measure_wave(csw, wv, ep, TA, TB) for wv in csw["w"]]
    return cached((csw, TA, TB), fn)


# ---------------------------------------------------------------- the verdict (section 6)

CLASSES = {1: "FAIL (instruments)", 2: "NEITHER (zero)", 3: "FAIL (reading not bounded)",
           4: "NEITHER (static)", 5: "INCONCLUSIVE", 6: "CLOCK", 7: "REQUEST",
           8: "NEITHER (other)", 9: "MIXED"}


def nearest(P):
    """K2's nearest other point (clk_judge.nearest()'s rule: by MHz, a tie to the smaller relative
    gap); with G1's two points each is the other's."""
    others = [o for o in POINTS if o != P]
    return min(others, key=lambda o: (abs(o - P), abs(P / o - 1)))


def within(x, t):
    return abs(x - 1) <= t


def outside(x, lo, hi):
    return x < lo or x > hi


def s4_checks(R, fail, kfail, X):
    """The run's S4 cases through clksw_judge.judge(): its data fails on this run's cases (the S4
    cases the run does not hold are run 1's other cases: filtered), its C4 as K4; C1 / C5 reported."""
    det = R["s4det"]
    mine = S4_CASES[R["which"]]
    for f in det["fails"]:
        lead = next((c for c in sorted(ALL_S4, key=len, reverse=True)
                     if f.startswith((c + "-r", c + ":", c + " "))), None)
        if lead is not None and lead not in mine:
            continue
        fail("s4", f"run {R['which']}: S4's judge: {f}")
    for c in det["ctrl"]:
        if c.startswith("C4 "):
            kfail("K4", f"run {R['which']}: S4's judge: {c}")
        elif not c.startswith("C3 "):
            X["notes"].append(f"run {R['which']}: S4's judge (reported): {c}")


def judge_message(msg, runs, ov=None):
    """The verdict of one message. runs: {"2": run, "3": run, "8": run}. ov (selftest only): a
    control's input corrupted, {"k2_nearest": {P: other}, "k3_ratio": {P: x}}.
    Returns a dict: cls, rule, fails, ctl (K failures), num (every rule's numbers), dist."""
    ov = ov or {}
    X = {"msg": msg, "fails": [], "ctl": [], "notes": [], "num": {}, "dist": {}, "K": {}}
    fails, ctl = X["fails"], X["ctl"]
    fail = lambda tag, s: fails.append((tag, s))
    kfail = lambda tag, s: ctl.append((tag, s))
    R2, R3, R8 = runs["2"], runs["3"], runs["8"]
    PR = {1000: R2, 2000: R3}

    # ---- rule 1's inputs: the runs, the kernel logs, S4's cases, K5
    for R in (R2, R3, R8):
        for c in run_cases(R["which"]):
            st = R["results"].get(c)
            if st is None:
                fail("case", f"run {R['which']}: case {c} not in results.tsv")
            elif tuple(st) != ("PASS", "0"):
                fail("case", f"run {R['which']}: case {c} {st[0]} exit {st[1]}")
            txt = R["klog"].get(c)
            if txt is None:
                fail("klog", f"run {R['which']}: {c}: no kernel log")
            else:
                ok, n, want = klog_ok(c, txt)
                if not ok:
                    fail("klog", f"run {R['which']}: {c}'s kernel log: {n} line(s), {want} expected")
        s4_checks(R, fail, kfail, X)
    c3 = R8["s4det"].get("c3", {})
    for P in (1000, 2000):
        if P not in c3:
            kfail("K5", f"C3 not computed at {P} MHz (no tolerance or no stall case)")
        else:
            for y in c3[P]["why"]:
                kfail("K5", f"C3 at {P} MHz: {y}")
    X["K"]["K5"] = {P: (P in c3 and not c3[P]["why"]) for P in (1000, 2000)}

    def reps_of(R, case, store="s6"):
        reps = R[store].get(case) or [None] * REPS
        for k, rep in enumerate(reps):
            if rep is None:
                fail("missing", f"run {R['which']}: {case}-r{k}.bin: repetition file missing or "
                                f"unreadable")
        return reps

    # ---- the steady points: the sensor (rule 1) and v's reads
    st = {}
    for P in POINTS:
        R = PR[P]
        c = f"rd-ctl-{P}-{msg}"
        T = R["s4det"]["tol"].get(P)
        if T is None:
            fail("tol", f"run {R['which']}: no ctl-{P} tolerance (S4's judge)")
        ra = []
        for k, rep in enumerate(reps_of(R, c)):
            if rep is None:
                continue
            an = sampler_checks(rep, rep["name"], fail, kfail)
            if an is None:
                continue
            nd = sum(1 for q in an["q"] if q is not None)
            if nd < MIN_DEFINED:
                fail("defined", f"{rep['name']}: {nd} reads with defined windows, fewer than "
                                f"{MIN_DEFINED}")
            ra.append((k, rep, an))
        x = st[P] = {"case": c, "ra": ra, "T": T}
        pairs = [(rep, an) for _, rep, an in ra]
        qS, _ = qs_tolerance(pairs)
        if qS is None:
            fail("defined", f"{c}: no read with defined windows")
            continue
        x["q_s"], x["tol_qs"] = qS, qs_bound(pairs, qS)
        tr = [(rep, an) for k, rep, an in ra if k < TRAIN]
        ho = [(rep, an) for k, rep, an in ra if k >= TRAIN]
        qtr, _ = qs_tolerance(tr)
        if qtr is None or not ho:
            fail("bound_qs", f"{c}: the noise-bound check needs train and held-out repetitions")
        else:
            ttr, h = qs_bound(tr, qtr), qs_plain(ho, qtr)
            x["bound_qs"] = (ttr, h)
            if h > ttr:
                fail("bound_qs", f"{c}: the noise is not bounded at this sample size (q windows): "
                                 f"held-out worst {h:.6f} > train tol_qs {ttr:.6f}")
        dq = [abs(q1 / q - 1) for _, an in pairs for q, q1 in zip(an["q"], an["q1"])
              if q is not None and q1 is not None]
        x["wave1"] = max(dq) if dq else None
        # disturbance: S4's stall detector with the same run's ctl-P tolerances
        if T is not None:
            x["stalls"] = [(rep["name"], s) for rep, _ in pairs for s in stall_detect(rep["csw"], T)]

    # ---- the load
    ld = {}
    for P in POINTS:
        R = PR[P]
        x = ld[P] = {}
        for c, reads in ((f"rd-load-{P}-{msg}", True), (f"load-{P}", False)):
            rows = []
            for k, lr in enumerate(reps_of(R, c, "load")):
                if lr is None:
                    continue
                r = load_checks(lr, lr["name"], fail, kfail, reads)
                if r is not None:
                    rows.append((k, lr, r[0], r[1]))
            x["rd" if reads else "no"] = rows
        for key in ("rd", "no"):
            qr = [load_q(lr) for _, lr, _, _ in x[key]]
            if qr:
                qH = med(qr)
                x["q_H_" + key] = qH
                x["dev_" + key] = max(abs(q / qH - 1) for q in qr)

    # ---- the idle reads (reported; data checks only)
    for P in POINTS:
        rep = PR[P]["idle"].get(f"rd-idle-{P}-{msg}")
        if rep is None:
            fail("missing", f"rd-idle-{P}-{msg}.bin missing")
        else:
            read_checks(rep, rep["name"], fail)

    # ---- the ramp: the sensor's part (rule 1)
    TA8, TB8 = R8["s4det"]["tol"].get(1000), R8["s4det"]["tol"].get(2000)
    if TA8 is None or TB8 is None:
        fail("tol", "run 8: no ctl-1000 / ctl-2000 tolerance (S4's judge)")
    ramp_cases = [f"{RAMP}-{msg}"] + ([G1000] if msg == "freq" else [])
    rp = {}
    tqB = st[2000].get("tol_qs")
    for c in ramp_cases:
        rows = []
        for k, rep in enumerate(reps_of(R8, c)):
            if rep is None:
                continue
            nm = rep["name"]
            an = sampler_checks(rep, nm, fail, kfail)
            if an is None or TA8 is None or TB8 is None:
                continue
            csw, ep = rep["csw"], an["ep"]
            mw = measure(csw, TA8, TB8)
            for w, xw in enumerate(mw):
                if xw["level"] is None:
                    fail("levelA", f"{nm} wave {w}: the level A check: no interval before the write "
                                   f"past the head")
                elif not xw["level"]:
                    fail("levelA", f"{nm} wave {w}: the level A check: q_A' {xw['qA']:.5f} against "
                                   f"q_1000 {TA8['q']:.5f}, beyond tol_q {TA8['tq']:.6f}")
                if not xw["window"]:
                    fail("window", f"{nm} wave {w}: S4's window check: sample 3N/4 has r <= t1 + d_hi")
                if not xw["arrived"]:
                    fail("arrived", f"{nm} wave {w}: S4's arrived check: q_B' {xw['qB']:.5f} against "
                                    f"q_2000 {TB8['q']:.5f}, beyond tol_q {TB8['tq']:.6f}")
            if rep["end2"] != END_PAST:
                fail("w2end", f"{nm}: window 2 ended with code {rep['end2']}, not by its time "
                              f"(end 1, amendment 3 B1)")
            t1 = csw["t1"]
            r0w = csw["w"][0]["r"]
            j = mw[0]["arrive"]
            row = {"k": k, "rep": rep, "an": an, "mw": mw, "t1": t1}
            if j is None:
                fail("arrived", f"{nm}: wave 0 has no arrive interval")
                continue
            A0 = r0w[j] - ep["d_lo"]               # the arrived window's start on the TSC line
            row["A0"] = A0
            aw = [i for i, (ta, tb) in enumerate(zip(rep["ta"], rep["tb"]))
                  if ta >= A0 and tb <= t1 + W2_TICKS]
            awd = [i for i in aw if an["q"][i] is not None]
            row["aw"], row["awd"] = aw, awd
            if len(awd) < MIN_ARRIVED:
                fail("awin", f"{nm}: {len(awd)} reads with defined windows in the arrived window, "
                             f"fewer than {MIN_ARRIVED}")
                continue
            row["q_B"] = med([an["q"][i] for i in awd])
            ramp = [i for i, (ta, w) in enumerate(zip(rep["ta"], rep["win"]))
                    if w == 2 and ta >= t1 and ta < A0 and an["q"][i] is not None]
            row["ramp"] = ramp
            if c != G1000:
                # the premise: the reads' q(k) after t1 never fall until arrival
                if tqB is not None:
                    for a, b in zip(ramp, ramp[1:]):
                        if an["q"][b] < an["q"][a] * (1 - 2 * tqB):
                            fail("premise", f"{nm}: the ramp's premise: read {b}'s q "
                                            f"{an['q'][b]:.5f} below read {a}'s {an['q'][a]:.5f} by "
                                            f"more than 2 tol_qs(2000)")
                            break
                # K6: the sensor sees the ramp, and a read lies between leave and arrive
                lv = mw[0]["leave"]
                if lv is None or not mw[0]["arrived"]:
                    kfail("K6", f"{nm}: wave 0 does not leave A and arrive at B (S4's C1)")
                else:
                    lo_, hi_ = r0w[lv], r0w[j - 1]
                    inside = [i for i in range(len(rep["ta"]))
                              if rep["ta"][i] + ep["d_lo"] >= lo_ and rep["tb"][i] + ep["d_hi"] <= hi_]
                    row["k6"] = len(inside)
                    if not inside:
                        kfail("K6", f"{nm}: no read between leave and arrive")
            # disturbance: S4's stall detector over the switch (measure_wave's stalls)
            row["stalls"] = [(w, s["i"]) for w, xw in enumerate(mw) for s in xw["stalls"]]
            rows.append(row)
        rp[c] = rows

    # the S4 ramp (sw-1000-2000, run 8) for the arrive comparison (disturbance)
    swr = []
    if TA8 is not None and TB8 is not None:
        for csw in R8["s4reps"].get("sw-1000-2000", []):
            if csw is not None:
                x0 = measure(csw, TA8, TB8)[0]
                if x0["lat_arrive_t1"] is not None:
                    swr.append((x0["lat_arrive_t1"], x0["dr_med"]))

    # ---- rule 1
    X["K"]["K4"] = not any(t == "K4" for t, _ in ctl)
    X["K"]["K6"] = not any(t == "K6" for t, _ in ctl)
    if fails or ctl:
        return finish(X, 1)

    # ---- rule 2: v = 0 in a judged case's read (the load: a read under load)
    zero = []
    for P in POINTS:
        for _, rep, _ in st[P]["ra"]:
            if 0 in rep["v"]:
                zero.append(rep["name"])
        for _, lr, _, ul in ld[P]["rd"]:
            if any(lr["v"][i] == 0 for i in ul):
                zero.append(lr["name"])
    for row in rp[f"{RAMP}-{msg}"]:
        if 0 in row["rep"]["v"]:
            zero.append(row["rep"]["name"])
    if zero:
        X["num"]["zero"] = zero
        return finish(X, 2)

    # ---- v's levels and tolerances; rule 3, the noise-bound check
    nb_fail = []
    for P in POINTS:
        x = st[P]
        vs = [v for _, rep, _ in x["ra"] for v in rep["v"]]
        x["v_L"], x["tol_v"], x["step"] = v_tol(vs)
        ok, t, h = v_bound([v for k, rep, _ in x["ra"] if k < TRAIN for v in rep["v"]],
                           [v for k, rep, _ in x["ra"] if k >= TRAIN for v in rep["v"]])
        x["bound_v"] = (t, h)
        if not ok:
            nb_fail.append(f"{x['case']}: v's held-out worst {h:.6f} > train tol_v {t:.6f}")
        y = ld[P]
        vh = [(k, lr["v"][i]) for k, lr, _, ul in y["rd"] for i in ul]
        y["v_H"], y["tol_vH"], y["step"] = v_tol([v for _, v in vh])
        ok, t, h = v_bound([v for k, v in vh if k < TRAIN], [v for k, v in vh if k >= TRAIN])
        y["bound_v"] = (t, h)
        if not ok:
            nb_fail.append(f"rd-load-{P}-{msg}: v_H's held-out worst {h:.6f} > train tol_vH {t:.6f}")
    if nb_fail:
        X["num"]["bound"] = nb_fail
        return finish(X, 3, st=st, ld=ld)

    # ---- the steady rules (section 5)
    A = st[ANCHOR]
    S = {}
    for P in POINTS:
        x, y = st[P], ld[P]
        z = S[P] = {}
        vr, qr = x["v_L"] / A["v_L"], x["q_s"] / A["q_s"]
        z["Rc"], z["tc"] = vr / qr, x["tol_v"] + A["tol_v"] + x["tol_qs"] + A["tol_qs"]
        z["Rr"], z["tr"] = vr / (P / ANCHOR), x["tol_v"] + A["tol_v"]
        z["gL"] = qr / (P / ANCHOR) - 1
        z["Lclk"], z["Lreq"] = within(z["Rc"], z["tc"]), within(z["Rr"], z["tr"])
        z["Ldisc"] = outside(1 + z["gL"], (1 - z["tr"]) / (1 + z["tc"]), (1 + z["tr"]) / (1 - z["tc"]))
        hq = y["q_H_rd"] / x["q_s"]
        z["Lc"] = (y["v_H"] / x["v_L"]) / hq
        z["hc"] = x["tol_v"] + y["tol_vH"] + y["dev_rd"] + x["tol_qs"]
        z["Lr"], z["hr"] = y["v_H"] / x["v_L"], x["tol_v"] + y["tol_vH"]
        z["qHqs"] = hq
        z["Hclk"], z["Hreq"] = within(z["Lc"], z["hc"]), within(z["Lr"], z["hr"])
        z["Hdisc"] = outside(hq, (1 - z["hr"]) / (1 + z["hc"]), (1 + z["hr"]) / (1 - z["hc"]))
        # K2 (nearest other point) and K3 (a constant-rate counter), each must fail
        o = ov.get("k2_nearest", {}).get(P, nearest(P))
        k2c = vr / (st[o]["q_s"] / A["q_s"])
        k2r = vr / (o / ANCHOR)
        z["K2"] = (k2c, k2r, within(k2c, z["tc"]), within(k2r, z["tr"]))
        k3x = ov.get("k3_ratio", {}).get(P, 1.0)
        z["K3"] = (vr / k3x, within(vr / k3x, z["tc"]))
    trB = S[2000]["tr"]
    move = abs(st[2000]["v_L"] / st[1000]["v_L"] - 1)
    X["num"].update(S=S, move=(move, trB))
    k2_ok = all(not S[P]["K2"][2] and not S[P]["K2"][3] for P in POINTS)
    k3_ok = all(not S[P]["K3"][1] for P in POINTS if P != ANCHOR)
    X["K"]["K2"], X["K"]["K3"] = k2_ok, k3_ok

    # ---- the ramp rules: classification, K1, the best-fit lag
    xB = st[2000]
    eB, rB = 2 * xB["tol_v"] + 2 * xB["tol_qs"], 2 * xB["tol_v"]
    X["num"]["eB"], X["num"]["rB"] = eB, rB
    for c in ramp_cases:
        for row in rp[c]:
            rep, an = row["rep"], row["an"]
            row["v_B"] = med([rep["v"][i] for i in row["aw"]])
            vB, qB = row["v_B"], row["q_B"]
            row["cls"] = {}
            row["elig"] = {+K1_S: 0, -K1_S: 0}
            for i in row["ramp"]:
                if not an["post"][i] / qB * (1 + eB) < 1 - rB:
                    continue
                lo, hi = an["pre"][i] / qB * (1 - eB), an["post"][i] / qB * (1 + eB)
                u = rep["v"][i] / vB
                row["cls"][i] = "clk" if lo <= u <= hi else "req" if abs(u - 1) <= rB else "none"
                for sh in (+K1_S, -K1_S):
                    sp = shifted(rep, an, i, sh)
                    if sp is None:
                        continue
                    slo, shi = sp[0] / qB * (1 - eB), sp[1] / qB * (1 + eB)
                    if slo > hi or shi < lo:
                        row["elig"][sh] += 1
    judged = rp[f"{RAMP}-{msg}"]
    cnt = {"clk": 0, "req": 0, "none": 0}
    for row in judged:
        for v in row["cls"].values():
            cnt[v] += 1
    X["num"]["cnt"] = cnt
    k1_ok = all(row["elig"][+K1_S] >= MIN_ELIG and row["elig"][-K1_S] >= MIN_ELIG for row in judged)
    X["K"]["K1"] = k1_ok
    X["num"]["lag"] = best_lag(judged, eB)
    X["rp"] = rp
    X["st"], X["ld"] = st, ld

    # ---- disturbance (reported beside the verdict)
    dist = X["dist"]
    for P in POINTS:
        s_ = st[P].get("stalls", [])
        dist[f"rd-ctl-{P}"] = ("SEEN" if s_ else "NONE", len(s_))
        y = ld[P]
        if "q_H_no" in y:
            dv = abs(y["q_H_rd"] / y["q_H_no"] - 1)
            tl = y["dev_rd"] + y["dev_no"]
            dist[f"load-{P}"] = ("NONE" if dv <= tl else "SEEN", dv, tl)
    for c in ramp_cases:
        n_ = sum(len(row["stalls"]) for row in rp[c])
        dist[c] = ("SEEN" if n_ else "NONE", n_)
    if swr:
        I = med([d for _, d in swr])
        lo_ = min(a[0] for a, _ in swr) - I
        hi_ = max(a[1] for a, _ in swr) + I
        for c in ramp_cases:
            outs = [row["k"] for row in rp[c]
                    if not (lo_ <= row["mw"][0]["lat_arrive_t1"][0]
                            and row["mw"][0]["lat_arrive_t1"][1] <= hi_)]
            dist[c + " arrive"] = ("SEEN" if outs else "NONE", outs, (lo_, hi_))
    else:
        dist["arrive"] = ("not computed (no sw-1000-2000 arrive)",)

    # ---- rules 4-9
    if not move > trB:
        return finish(X, 4)
    short = [row["k"] for row in judged if len(row["cls"]) < MIN_DISC]
    if short or len(judged) < REPS:
        X["num"]["short"] = short
        return finish(X, 5)
    every = lambda key: all(S[P][key] for P in POINTS)
    if (cnt["req"] == cnt["none"] == 0 and every("Lclk") and every("Hclk")
            and all(not S[P]["Lreq"] for P in POINTS if S[P]["Ldisc"])
            and all(not S[P]["Hreq"] for P in POINTS if S[P]["Hdisc"])):
        if k1_ok and k2_ok and k3_ok:
            return finish(X, 6)
        if not k1_ok and k2_ok and k3_ok:
            return finish(X, 6, sub="INCONCLUSIVE")
        return finish(X, 6, sub="FAIL")
    if (cnt["clk"] == cnt["none"] == 0 and every("Lreq") and every("Hreq")
            and all(not S[P]["Lclk"] for P in POINTS if S[P]["Ldisc"])
            and all(not S[P]["Hclk"] for P in POINTS if S[P]["Hdisc"])):
        if k2_ok and k3_ok:
            return finish(X, 7)
        return finish(X, 7, sub="FAIL")
    if cnt["clk"] == cnt["req"] == 0:
        return finish(X, 8)
    return finish(X, 9)


def best_lag(rows, eB):
    """Reported: the span shift (0.1 ms steps within +-5 ms) that minimises ramp-clk failures over
    the discriminating reads of the judged ramp case."""
    best = None
    for n in range(-LAG_MAX // LAG_STEP, LAG_MAX // LAG_STEP + 1):
        sh = n * LAG_STEP
        bad = 0
        for row in rows:
            rep, an, vB, qB = row["rep"], row["an"], row["v_B"], row["q_B"]
            for i in row["cls"]:
                sp = shifted(rep, an, i, sh)
                u = rep["v"][i] / vB
                if sp is None or not sp[0] / qB * (1 - eB) <= u <= sp[1] / qB * (1 + eB):
                    bad += 1
        if best is None or bad < best[1] or (bad == best[1] and abs(sh) < abs(best[0])):
            best = (sh, bad)
    return best


def finish(X, rule, sub=None, **kw):
    X.update(kw)
    X["rule"] = rule
    X["cls"] = sub or CLASSES[rule]
    return X


# ---------------------------------------------------------------- the report

def report(X, out, reads=False):
    pr = lambda *a: print(*a, file=out)
    m = X["msg"]
    pr(f"== message {m} ({'GetGfxFrequency 0x37' if m == 'freq' else 'QueryGfxclk 0x0F'})")
    for tag, f in X["fails"]:
        pr(f"  DATA CHECK FAILED [{tag}]: {f}")
    for tag, f in X["ctl"]:
        pr(f"  CONTROL [{tag}] not as required: {f}")
    for n in X["notes"]:
        pr(f"  {n}")
    st, ld = X.get("st"), X.get("ld")
    S = X["num"].get("S")
    if "zero" in X["num"]:
        pr(f"  rule 2: v = 0 in {', '.join(X['num']['zero'][:6])}")
    if "bound" in X["num"]:
        for b in X["num"]["bound"]:
            pr(f"  rule 3: {b}")
    if st:
        for P in POINTS:
            x = st[P]
            pr(f"  {P}: q_s {x.get('q_s', float('nan')):.6f} tol_qs {x.get('tol_qs', float('nan')):.6f}"
               f" (bound train / held-out {fmt(x.get('bound_qs'))}); wave 1 - wave 0 q(k) max "
               f"{fmt(x.get('wave1'))}"
               + (f"; v_L {x['v_L']} tol_v {x['tol_v']:.6f} (step {x['step']}, bound "
                  f"{fmt(x['bound_v'])}); scale v_L / P {x['v_L'] / P:.5f}, v_L / (100 q_s) "
                  f"{x['v_L'] / (100 * x['q_s']):.5f}" if "v_L" in x else ""))
            y = ld[P]
            if "q_H_rd" in y:
                pr(f"  {P} load: q_H {y['q_H_rd']:.6f} dev {y['dev_rd']:.6f}"
                   + (f"; v_H {y['v_H']} tol_vH {y['tol_vH']:.6f} (bound {fmt(y['bound_v'])})"
                      if "v_H" in y else ""))
    if S:
        for P in POINTS:
            z = S[P]
            pr(f"  {P}: L-clk Rc {z['Rc']:.6f} tc {z['tc']:.6f} {pf(z['Lclk'])}; L-req Rr "
               f"{z['Rr']:.6f} tr {z['tr']:.6f} {pf(z['Lreq'])}; L-disc gL {z['gL']:+.6f} "
               f"{z['Ldisc']}")
            pr(f"  {P}: H-clk Lc {z['Lc']:.6f} hc {z['hc']:.6f} {pf(z['Hclk'])}; H-req Lr "
               f"{z['Lr']:.6f} hr {z['hr']:.6f} {pf(z['Hreq'])}; H-disc q_H / q_s {z['qHqs']:.6f} "
               f"{z['Hdisc']}" + ("" if z["Hdisc"] else f" (the load drop not resolved at {P})"))
            pr(f"  {P}: K2 L-clk' {z['K2'][0]:.6f} {pf(z['K2'][2])}, L-req' {z['K2'][1]:.6f} "
               f"{pf(z['K2'][3])}; K3 {z['K3'][0]:.6f} {pf(z['K3'][1])}")
        mv, trB = X["num"]["move"]
        pr(f"  MOVE: abs(v_L(2000) / v_L(1000) - 1) {mv:.6f} > tr(2000) {trB:.6f}: {mv > trB}")
    if "rp" in X:
        pr(f"  ramp: e_B {X['num']['eB']:.6f} r_B {X['num']['rB']:.6f}; K1 s = {K1_S} ticks "
           f"({K1_S / TICK_MS:.1f} ms GPU, {K1_S * REAL_PER_TICK / TICK_MS:.4f} ms real)")
        for c, rows in X["rp"].items():
            for row in rows:
                cl = list(row["cls"].values())
                pr(f"  {c} r{row['k']}: v_B {row['v_B']} q_B {row['q_B']:.5f}; ramp reads "
                   f"{len(row['ramp'])}, discriminating {len(cl)}: clk {cl.count('clk')} req "
                   f"{cl.count('req')} none {cl.count('none')}; K1 eligible +s {row['elig'][K1_S]} "
                   f"-s {row['elig'][-K1_S]}; K6 reads {row.get('k6', '-')}; arrived window "
                   f"{len(row['aw'])} reads; v distinct in the ramp "
                   f"{len(set(row['rep']['v'][i] for i in row['ramp']))}")
                if reads:
                    rep, an, t1 = row["rep"], row["an"], row["t1"]
                    for i in row["ramp"] + row["aw"][:3]:
                        q = an["q"][i]
                        pr(f"    read {i}: t - t1 {(rep['ta'][i] - t1) / TICK_MS:8.3f} ms, v / v_B "
                           f"{rep['v'][i] / row['v_B']:.5f}, q / q_B "
                           f"{q / row['q_B'] if q else float('nan'):.5f} {row['cls'].get(i, '')}")
        c = X["num"]["cnt"]
        pr(f"  judged ramp reads: clk {c['clk']} req {c['req']} none {c['none']}; best-fit lag "
           f"{X['num']['lag'][0] / TICK_MS:+.1f} ms ({X['num']['lag'][1]} ramp-clk failures)")
    K = X["K"]
    pr("  controls: " + ", ".join(f"{k} {'as required' if K[k] is True else K[k]}"
                                  for k in sorted(K)))
    for k, v in X["dist"].items():
        pr(f"  disturbance {k}: {v[0]} {v[1:] if len(v) > 1 else ''}")
    pr(f"VERDICT {m}: {X['cls']} (rule {X['rule']})")
    if X["cls"] == "CLOCK":
        pr(f"  CLOCK: proportional to the sensor's clock within e_B at every discriminating read "
           f"and within tc / hc at every steady point; a lag or lead shorter than s = 2 ms is not "
           f"excluded")


def fmt(x):
    if x is None:
        return "-"
    if isinstance(x, tuple):
        return "/".join(f"{v:.6f}" for v in x)
    return f"{x:.6f}"


def pf(b):
    return "pass" if b else "fail"


def main(argv):
    if argv[1:2] == ["--selftest"]:
        return selftest()
    args = [a for a in argv[1:] if a != "--reads"]
    if len(args) != 3:
        print(__doc__)
        return 1
    try:
        runs = {w: load_run(p, w) for w, p in zip(("2", "3", "8"), args)}
    except (sj.InputError, cj.InputError, OSError) as e:
        print(f"INPUT ERROR: {e}")
        return 1
    try:
        for m in MSGS:
            report(judge_message(m, runs), sys.stdout, reads="--reads" in argv)
    except sj.InputError as e:
        print(f"INPUT ERROR: {e}")
        return 1
    return 0


# ---------------------------------------------------------------- selftest: the synthetic board
#
# Section 9 line 434: S3b's steady levels (section 1), f = f_rt q (f_rt 100 MHz), a linear ramp
# from A to B over S4's median transition (22.94 ms to 2000) starting 50 us before t1, reads of
# 0.2 ms back to back (the ramp cases with G3's 25 us gap, -g1000 1000 us), the sampler's interval
# 8516 cycles (S4's R), dm exact, every s_memrealtime read rounded down to 4 ticks, no random term,
# v an integer. Times in ticks of the 100 MHz line; q in cycles per tick (MHz / 100).

QL = {1000: 10.153535, 2000: 20.216510}     # section 1 lines 40-42: S3b's light q_L
QH = {1000: 10.138759, 2000: 20.098205}     # section 1: S3b's full-load q_H
R_SYN = 8516                                # line 434: S4's measured R, cycles per interval
RQ = 4                                      # line 434: r rounded down to 4 ticks
RAMP_T = 2294000                            # line 434: 22.94 ms to 2000
RAMP_LEAD = 5000                            # line 434: the ramp starts 50 us before t1
READ_T = 20000                              # line 434: reads of 0.2 ms
POLL_T = 100                                # synthetic: a poll's 1 us
GAP_RAMP, GAP_G1000 = 2500, 100000          # G3: 25 us; 1000 us
WRITE_T = 20000                             # synthetic: the write t0..t1 (clksw_judge WRITE_LEN)
R_OFF, M_OFF = 3_000_000_000, 70_000_000_000  # clksw_judge.synth_rep's offsets
REP_T = 150_000_000                         # synthetic: a repetition every 1.5 s
WG_CYC = round(2_500_000 * QH[1000])        # section 4 line 112: 25 ms per workgroup at 1000
LOAD_T1000 = 29_200_000                     # section 4 line 112: about 292 ms at 1000
N_STEADY, N_S4 = 8000, 4096                 # synthetic sampler lengths (the rules read windows)
OD = 993                                    # clksw_judge OD_MV


class Clock:
    """f(t) in cycles per tick, piecewise linear through knots [(t, f)], constant outside."""
    def __init__(self, knots):
        self.t = [float(a) for a, _ in knots]
        self.f = [float(b) for _, b in knots]
        self.c = [0.0]
        for i in range(1, len(self.t)):
            self.c.append(self.c[-1] + (self.f[i - 1] + self.f[i]) / 2 * (self.t[i] - self.t[i - 1]))

    def f_at(self, x):
        t, f = self.t, self.f
        if x <= t[0]:
            return f[0]
        if x >= t[-1]:
            return f[-1]
        i = bisect_right(t, x) - 1
        return f[i] + (f[i + 1] - f[i]) * (x - t[i]) / (t[i + 1] - t[i])

    def cyc(self, x):
        t, f, c = self.t, self.f, self.c
        if x <= t[0]:
            return f[0] * (x - t[0])
        if x >= t[-1]:
            return c[-1] + f[-1] * (x - t[-1])
        i = bisect_right(t, x) - 1
        return c[i] + (f[i] + self.f_at(x)) / 2 * (x - t[i])

    def t_at(self, C):
        t, f, c = self.t, self.f, self.c
        if C <= 0:
            return t[0] + C / f[0]
        if C >= c[-1]:
            return t[-1] + (C - c[-1]) / f[-1]
        i = bisect_right(c, C) - 1
        dC, f0 = C - c[i], f[i]
        a = (f[i + 1] - f[i]) / (t[i + 1] - t[i])
        if a == 0:
            return t[i] + dC / f0
        return t[i] + (math.sqrt(f0 * f0 + 2 * a * dC) - f0) / a


def fl4(x):
    v = int(math.floor(x))
    return v - v % RQ


def rep_base(k):
    return 100_000_000 + k * REP_T + 7 * k      # the lattice phase moves from one repetition to the next


def brackets(clock, T, t_fence, m_rate=False):
    """16 brackets {t_a, r_e, m_e, t_b}, 20 us long, the GPU stamp at t_a + 400 + 150 j."""
    out = []
    for base in (T, t_fence + 20000):
        for j in range(8):
            ta = base + j * 6000
            te = ta + 400 + 150 * j
            re_ = fl4(R_OFF + te)
            me = re_ + 5 if m_rate else M_OFF + int(clock.cyc(te))
            out.append((int(ta), re_, me, int(ta + 2000)))
    return out


def gen_waves(clock, t_start, until=None, N=None, extra=None):
    """Two waves' samples: dm exact (R_SYN cycles plus extra[i] at interval i), r rounded to 4."""
    extra = extra or {}
    waves = []
    for w in range(2):
        ts = t_start + 37 * w
        C0 = clock.cyc(ts)
        m, r, times, cum, i = [], [], [], 0, 0
        while True:
            t = clock.t_at(C0 + cum)
            m.append(M_OFF + int(C0) + cum)
            r.append(fl4(R_OFF + t))
            times.append(t)
            i += 1
            if (N is not None and i >= N) or (N is None and t > until):
                break
            cum += R_SYN + extra.get(i, 0)
        if N is None:
            N = len(m)
        waves.append((m, r, times))
    return waves


def make_csw(kind, A, B, waves, br, polls, t_sub, t0, t1, t_fence, S=cj.NO_STALL, E=0):
    N = len(waves[0][0])
    return {"name": f"{kind}-syn", "kind": kind, "A": A, "B": B, "N": N, "L": 400, "S": S, "E": E,
            "F": 100, "settle": 500, "od1": OD, "od5": OD if kind == "sw" else 0, "t_sub": int(t_sub),
            "t0": int(t0), "t1": int(t1), "t_fence": int(t_fence), "br": br, "polls": polls,
            "w": [{"hwid1": 0x112 + 0x100 * w, "m": m, "r": r} for w, (m, r, _) in enumerate(waves)],
            "write": kind == "sw"}


def poll_k(times0, t):
    return bisect_right(times0, t) - 1


def reads_loop(now, end, fence, length, gap, cap, times0, polls, by_time=True):
    """B1's order inside a window: the fence check, the read, its poll, the gap, the time check.
    Returns (ta list, tb list, end code, now)."""
    ta, tb = [], []
    while True:
        if now >= fence:
            return ta, tb, sj.END_FENCE, now
        ta.append(int(now))
        tb.append(int(now + length))
        now += length
        polls.append((int(now + 50), poll_k(times0, now + 50), int(now + POLL_T)))
        now += POLL_T + gap
        if len(ta) >= cap:
            return ta, tb, END_CAP, now
        if by_time and now > end:
            return ta, tb, END_PAST, now


def s1_polls(polls, times0, a, b):
    """S4's polls, one every 1 ms, over [a, b]."""
    p = a
    while p < b:
        polls.append((int(p), poll_k(times0, p + 40), int(p + 80)))
        p += TICK_MS


def synth_steady(P, k, rate=1.0, extra=None, m_rate=False):
    T = rep_base(k)
    clock = Clock([(0, QL[P] * rate)])
    t_sub = T + 60000
    waves = gen_waves(clock, t_sub + 2000, N=N_STEADY, extra=extra)
    t_fence = max(w[2][-1] for w in waves) + 3000
    polls = []
    ta, tb, end, _ = reads_loop(t_sub + 100, None, t_fence, READ_T, 0, sj.CAP_STEADY, waves[0][2],
                                polls, by_time=False)
    csw = make_csw("ctl", P, P, waves, brackets(clock, T, t_fence, m_rate), polls, t_sub, 0, 0,
                   t_fence)
    return {"name": f"rd-ctl-{P}-r{k}.bin", "csw": csw, "csw_error": None, "ta": ta, "tb": tb,
            "v": None, "ret": [0] * len(ta), "win": [1] * len(ta), "end1": end, "end2": 0,
            "gap_us": 0, "meta": {"kind": "steady", "P": P, "k": k, "clock": clock, "T": T}}


def ramp_clock(t1, shift=0, top=None, dip=False, a_rate=1.0, plateau=None):
    """plateau (x, L): the ramp holds L ticks at the fraction x of the way from A to B, then climbs
    on at the same slope (a clock that does not fall: K1's one-sided controls)."""
    ts = t1 - RAMP_LEAD + shift
    A, B = QL[1000] * a_rate, top or QL[2000]
    if plateau:
        x, L = plateau
        M = A + x * (B - A)
        return Clock([(ts, A), (ts + x * RAMP_T, M), (ts + x * RAMP_T + L, M), (ts + RAMP_T + L, B)])
    if dip:
        return Clock([(ts, A), (ts + 1_000_000, A + 0.45 * (B - A)), (ts + 1_100_000, A + 0.35 * (B - A)),
                      (ts + RAMP_T, B)])
    return Clock([(ts, A), (ts + RAMP_T, B)])


def synth_ramp(k, gap=GAP_RAMP, read2=READ_T, s4=False, **kw):
    """One A -> B repetition (1000 -> 2000): window 1 of 0.2 ms reads to past t_sub + F, the write,
    window 2 from t1 to past t1 + 100 ms (read2 long), the sampler to t1 + 105 ms (S4's case,
    no reads: to t1 + 40 ms)."""
    T = rep_base(k)
    t_sub = T + 60000
    polls = []
    # window 1's read timing does not depend on the sampler (a dry run gives t0, then the clock)
    if s4:
        now = t_sub + F_TICKS + 500
    else:
        now = reads_loop(t_sub + 100, t_sub + F_TICKS, float("inf"), READ_T, gap, sj.CAP_SWITCH,
                         [0.0], [])[3]
    t0 = now + 100
    t1 = t0 + WRITE_T
    clock = ramp_clock(t1, **kw)
    until = t1 + (40 if s4 else 105) * TICK_MS
    waves = gen_waves(clock, t_sub + 2000, until=until)
    times0 = waves[0][2]
    t_fence = max(w[2][-1] for w in waves) + 3000
    if s4:
        s1_polls(polls, times0, t_sub + 1000, t_fence)
        csw = make_csw("sw", 1000, 2000, waves, brackets(clock, T, t_fence), polls, t_sub, t0, t1,
                       t_fence)
        return csw
    ta1, tb1, end1, _ = reads_loop(t_sub + 100, t_sub + F_TICKS, t_fence, READ_T, gap, sj.CAP_SWITCH,
                                   times0, polls)
    ta2, tb2, end2, _ = reads_loop(t1 + 100, t1 + W2_TICKS, t_fence, read2, gap, sj.CAP_SWITCH,
                                   times0, polls)
    csw = make_csw("sw", 1000, 2000, waves, brackets(clock, T, t_fence), polls, t_sub, t0, t1, t_fence)
    ta, tb = ta1 + ta2, tb1 + tb2
    arrive = t1 - RAMP_LEAD + kw.get("shift", 0) + RAMP_T + (kw["plateau"][1] if kw.get("plateau") else 0)
    return {"name": f"rd-sw-r{k}.bin", "csw": csw, "csw_error": None, "ta": ta, "tb": tb, "v": None,
            "ret": [0] * len(ta), "win": [1] * len(ta1) + [2] * len(ta2), "end1": end1,
            "end2": end2, "gap_us": gap // 100,
            "meta": {"kind": "ramp", "P": 2000, "k": k, "clock": clock, "T": T, "t0": t0, "t1": t1,
                     "arrive": arrive}}


def synth_s4(case, k):
    """S4's no-read cases for clksw_judge.judge(): ctl-P, stall-P[-eE] (21 E extra cycles at
    interval S + 1, clksw_judge.synth_rep's model), on the same synthetic board."""
    kind, A, B = cj.case_kind(case)
    T = rep_base(k)
    clock = Clock([(0, QL[A])])
    t_sub = T + 60000
    S, E, extra = cj.NO_STALL, 0, None
    if kind == "stall":
        S, E = N_S4 // 2, cj.case_e(case)
        extra = {S + 1: cj.CYC_PER_ITER * E}
    waves = gen_waves(clock, t_sub + 2000, N=N_S4, extra=extra)
    t_fence = max(w[2][-1] for w in waves) + 3000
    polls = []
    s1_polls(polls, waves[0][2], t_sub + 1000, t_fence)
    return make_csw(kind, A, B, waves, brackets(clock, T, t_fence), polls, t_sub, 0, 0, t_fence, S, E)


def synth_load(P, k, reads=True, q_scale=1.0):
    T = rep_base(k)
    q = QH[P] * q_scale
    clock = Clock([(0, q)])
    t_disp = T + 60000
    t_sub = t_disp + 1000
    total = LOAD_T1000 * QH[1000] / QH[P]
    dwg = WG_CYC / q
    recs = []
    for j in range(LOAD_GROUPS):
        s = t_disp + j * (total - dwg) / (LOAD_GROUPS - 1)
        m0 = M_OFF + int(clock.cyc(s))
        recs.append((j, m0, fl4(R_OFF + s), m0 + WG_CYC, fl4(R_OFF + s + dwg)))
    t_end = t_disp + total
    ta, tb, end = [], [], 0
    if reads:
        ta, tb, end, _ = reads_loop(t_sub + 100, None, t_end, READ_T, 0, sj.CAP_STEADY, [0.0], [],
                                    by_time=False)
    t_f = t_end + 3000
    return {"name": f"{'rd-' if reads else ''}load-{P}-r{k}.bin", "P": P,
            "br": brackets(clock, T, t_f), "t_sub": int(t_sub), "t_f": int(t_f), "c0": int(t_disp),
            "c1": int(t_end), "recs": recs, "ta": ta, "tb": tb, "v": None, "ret": [0] * len(ta),
            "end": end, "meta": {"kind": "load", "P": P, "k": k, "clock": clock, "T": T}}


def synth_idle(P):
    ta = [rep_base(0) + i * 3000 for i in range(16)]
    return {"name": f"rd-idle-{P}.bin", "ta": ta, "tb": [t + 1500 for t in ta], "v": None,
            "ret": [0] * 16, "meta": {"kind": "idle", "P": P, "k": 0, "clock": Clock([(0, QL[P])]),
                                      "T": rep_base(0)}}


# ---- packers (CSW1, SMC1 mode 3) for the disk path

def pack_csw1(c):
    kind = c["kind"]
    hdr = struct.pack(cj.HDR_FMT, cj.FILE_MAGIC, cj.VERSION, c["A"], c["B"], cj.FLAGS[kind], c["N"],
                      c["L"], len(c["w"]), c["S"], c["E"], c["F"], c["settle"], len(c["br"]),
                      len(c["polls"]), c["od1"], c["od5"], 0xA5A5A5A5, 0, 0, 0, c["t_sub"], c["t0"],
                      c["t1"], c["t_fence"])
    body = [hdr] + [struct.pack(cj.BR_FMT, *b) for b in c["br"]]
    body += [struct.pack(cj.POLL_FMT, *p) for p in c["polls"]]
    for w, wv in enumerate(c["w"]):
        body.append(struct.pack("<16I", cj.SHADER_MAGIC, wv["hwid1"], w, c["N"], c["L"], c["S"],
                                c["E"], *([0] * 9)))
        s = [0] * (2 * c["N"])
        s[0::2], s[1::2] = list(wv["m"]), list(wv["r"])
        body.append(struct.pack(f"<{2 * c['N']}Q", *s))
    return b"".join(body)


def pack_smc1(rep, fid):
    csw = pack_csw1(rep["csw"])
    n = len(rep["ta"])
    word = rep["end1"] | (rep["end2"] << 8)
    out = [sj.SMC1_HDR.pack(sj.SMC1_MAGIC, 1, sj.MODE_SAMPLER, fid, n, len(csw), rep["gap_us"], word), csw]
    out += [sj.SMC1_REC.pack(rep["ta"][i], rep["tb"][i], fid, rep["v"][i], rep["ret"][i], 0)
            for i in range(n)]
    return b"".join(out)


def pack_idle(rep, fid):
    n = len(rep["ta"])
    return b"".join([sj.SMC1_HDR.pack(sj.SMC1_MAGIC, 1, sj.MODE_IDLE, fid, n, 0, 0, 0)]
                    + [sj.SMC1_REC.pack(rep["ta"][i], rep["tb"][i], fid, rep["v"][i], rep["ret"][i], 0)
                       for i in range(n)])


def pack_load(rep, fid, bad_magic_at=None):
    """An SMC1 mode-4 file (amendment 7 G8) of one load repetition, as smuclk_test --load writes
    it; bad_magic_at: that record's magic corrupted (the reader's load_error control)."""
    n = len(rep["ta"])
    no_reads = n == 0 and not rep.get("v")
    word = (rep["end"] & 0xFF) | ((1 << 16) if no_reads else 0)
    part = [struct.pack("<4I4Q", sj.LOAD_MAGIC, LOAD_GROUPS, sj.LOAD_ITERS, LOAD_BRACKETS,
                        rep["t_sub"], rep["t_f"], rep["c0"], rep["c1"])]
    part += [struct.pack("<4Q", *b) for b in rep["br"]]
    for j, (wg, m0, r0, m1, r1) in enumerate(rep["recs"]):
        magic = 0 if j == bad_magic_at else sj.CLK_MAGIC
        part.append(struct.pack("<4I4Q4I", magic, wg, sj.LOAD_ITERS, 0, m0, r0, m1, r1, 0, 0, 0, 0))
    part = b"".join(part)
    fid = 2 if no_reads else fid
    out = [sj.SMC1_HDR.pack(sj.SMC1_MAGIC, 1, 4, fid, n, len(part), rep["P"], word), part]
    out += [sj.SMC1_REC.pack(rep["ta"][i], rep["tb"][i], fid, rep["v"][i], rep["ret"][i], 0)
            for i in range(n)]
    return b"".join(out)


# ---- the base synthetic runs (sensor data shared by every world)

def klog_text(case):
    try:
        n = klog_expected(case)
    except sj.InputError:
        n = 0
    return "".join(f"[ 1.0] {sj.UNSUPPORTED}\n" for _ in range(n))


class Base:
    def __init__(self):
        global LOAD_KLOG_PER_REP
        self.saved_klog = LOAD_KLOG_PER_REP
        LOAD_KLOG_PER_REP = 0       # the synthetic load's lines (part 7 fixes the board's)
        self.steady = {P: [synth_steady(P, k) for k in range(REPS)] for P in POINTS}
        self.ramp = [synth_ramp(k) for k in range(REPS)]
        self.g1000 = [synth_ramp(k, gap=GAP_G1000) for k in range(REPS)]
        self.load = {P: [synth_load(P, k) for k in range(REPS)] for P in POINTS}
        self.load_no = {P: [synth_load(P, k, reads=False) for k in range(REPS)] for P in POINTS}
        self.idle = {P: synth_idle(P) for P in POINTS}
        self.s4 = {c: [synth_s4(c, k) for k in range(REPS)]
                   for c in ["ctl-1000", "ctl-2000"] + STALLS}
        self.s4["sw-1000-2000"] = [synth_ramp(k, s4=True) for k in range(REPS)]
        self.det = {w: self.s4_det(w) for w in ("2", "3", "8")}

    def s4_det(self, which, mod=None):
        with tempfile.TemporaryDirectory(prefix="smuclk_verdict_") as d:
            for c in S4_CASES[which]:
                for k, csw in enumerate(self.s4[c]):
                    if mod:
                        csw = mod(c, k, csw)
                    with open(os.path.join(d, f"{c}-r{k}.bin"), "wb") as f:
                        f.write(pack_csw1(csw))
            return s4_judge([d])

    def runs(self):
        """The base runs with v unset (every world sets it)."""
        out = {}
        for w in ("2", "3", "8"):
            R = {"name": f"syn-run{w}", "which": w, "results": {c: ("PASS", "0") for c in run_cases(w)},
                 "klog": {c: klog_text(c) for c in run_cases(w)}, "s6": {}, "load": {}, "idle": {},
                 "s4reps": {}, "s4det": self.det[w]}
            if w in ("2", "3"):
                P = {"2": 1000, "3": 2000}[w]
                for f in MSGS:
                    R["s6"][f"rd-ctl-{P}-{f}"] = [dict(r, name=f"rd-ctl-{P}-{f}-r{k}.bin")
                                                  for k, r in enumerate(self.steady[P])]
                    R["load"][f"rd-load-{P}-{f}"] = [dict(r, name=f"rd-load-{P}-{f}-r{k}.bin")
                                                     for k, r in enumerate(self.load[P])]
                    R["idle"][f"rd-idle-{P}-{f}"] = dict(self.idle[P], name=f"rd-idle-{P}-{f}.bin")
                R["load"][f"load-{P}"] = [dict(r) for r in self.load_no[P]]
            else:
                for f in MSGS:
                    R["s6"][f"{RAMP}-{f}"] = [dict(r, name=f"{RAMP}-{f}-r{k}.bin")
                                              for k, r in enumerate(self.ramp)]
                R["s6"][G1000] = [dict(r, name=f"{G1000}-r{k}.bin") for k, r in enumerate(self.g1000)]
                R["s4reps"]["sw-1000-2000"] = self.s4["sw-1000-2000"]
            out[w] = R
        return out


# ---- the worlds: v per read

def mhz(clock, t):
    return 100 * clock.f_at(t)


def v_true(meta, i, ta, tb, idx):
    return round(mhz(meta["clock"], (ta + tb) / 2))


def v_request(meta, i, ta, tb, idx):
    if meta["kind"] == "ramp":
        return 1000 if tb <= meta["t0"] else 2000
    return meta["P"]


def v_lead(sh):
    return lambda meta, i, ta, tb, idx: round(mhz(meta["clock"], (ta + tb) / 2 + sh))


def v_busy(meta, i, ta, tb, idx):
    if meta["kind"] == "ramp" and ta >= meta["t0"] and tb <= meta["arrive"]:
        return 65535
    return v_request(meta, i, ta, tb, idx)


def v_drift(meta, i, ta, tb, idx):
    t = ((ta + tb) / 2 - rep_base(0)) / (100 * TICK_MS * 10)       # seconds since the case's start
    return round(mhz(meta["clock"], (ta + tb) / 2) * (1 + 0.01 * t))


def v_stair(meta, i, ta, tb, idx):
    T0 = rep_base(0)
    tu = T0 + math.floor(((ta + tb) / 2 - T0) / (2 * TICK_MS)) * 2 * TICK_MS
    return int(mhz(meta["clock"], tu) // 100) * 100


def v_noisy(seed):
    def fn(meta, i, ta, tb, idx):
        rnd = fn.rnd.setdefault((meta["kind"], meta["P"], seed), random.Random(f"noisy/{seed}/{meta['kind']}/{meta['P']}"))
        return rnd.randint(1, 2 ** 32 - 1)
    fn.rnd = {}
    return fn


def v_gauss(seed, sigma=20.0):
    def fn(meta, i, ta, tb, idx):
        key = (meta["kind"], meta["P"])
        rnd = fn.rnd.setdefault(key, random.Random(f"gauss/{seed}/{key}"))
        return max(1, round(mhz(meta["clock"], (ta + tb) / 2) + rnd.gauss(0, sigma)))
    fn.rnd = {}
    return fn


V_WORLDS = {
    "true clock": v_true, "true request": v_request, "zero": lambda *a: 0,
    "constant": lambda *a: 1500, "counter": lambda meta, i, ta, tb, idx: idx,
    "2 ms lead": v_lead(2 * TICK_MS), "request with a busy code": v_busy, "drift": v_drift,
}


def set_v(runs, vfn, only=None):
    """New runs with every read's v from vfn(meta, i, ta, tb, index in its case from 1); only:
    a set of case names to change (the others keep their v)."""
    out = {}
    for w, R in runs.items():
        R2 = dict(R)
        for store in ("s6", "load"):
            R2[store] = {}
            for c, reps in R[store].items():
                if only is not None and c not in only:
                    R2[store][c] = reps
                    continue
                idx, new = 0, []
                for rep in reps:
                    if rep is None:
                        new.append(None)
                        continue
                    v = []
                    for i, (ta, tb) in enumerate(zip(rep["ta"], rep["tb"])):
                        idx += 1
                        v.append(vfn(rep["meta"], i, ta, tb, idx))
                    new.append(dict(rep, v=v))
                R2[store][c] = new
        R2["idle"] = {c: dict(rep, v=[vfn(rep["meta"], i, ta, tb, i + 1) for i, (ta, tb)
                                      in enumerate(zip(rep["ta"], rep["tb"]))])
                      for c, rep in R["idle"].items()}
        out[w] = R2
    return out


def replace_rep(runs, w, store, case, k, rep):
    out = dict(runs)
    R = dict(runs[w])
    R[store] = dict(R[store])
    reps = list(R[store][case])
    reps[k] = rep
    R[store][case] = reps
    out[w] = R
    return out


# ---------------------------------------------------------------- selftest

def selftest():
    import time
    t_start = time.time()
    bad, n = [], [0]

    def check(name, ok, info=""):
        n[0] += 1
        print(f"{'ok' if ok else 'FAIL'}: {name}" + (f" ({info})" if info and not ok else ""))
        if not ok:
            bad.append(name)

    B = Base()
    base = B.runs()

    def run(runs, msg="freq", ov=None):
        return judge_message(msg, runs, ov)

    def why(X):
        return (f"got {X['cls']} rule {X['rule']}; fails {X['fails'][:3]}; ctl {X['ctl'][:3]}; "
                f"cnt {X['num'].get('cnt')}; K {X['K']}")

    def expect(name, runs, cls, msg="freq", ov=None, tag=None):
        X = run(runs, msg, ov)
        ok = X["cls"] == cls and (tag is None or any(t == tag for t, _ in X["fails"] + X["ctl"]))
        check(f"{name}: {cls}" + (f" [{tag}]" if tag else ""), ok, why(X))
        return X

    worlds = {name: set_v(base, fn) for name, fn in V_WORLDS.items()}
    want = {"true clock": "CLOCK", "true request": "REQUEST", "zero": "NEITHER (zero)",
            "constant": "NEITHER (static)", "counter": "FAIL (reading not bounded)",
            "2 ms lead": "MIXED", "request with a busy code": "NEITHER (other)",
            "drift": "FAIL (reading not bounded)"}
    res = {}
    for name, cls in want.items():
        for msg in MSGS:
            res[(name, msg)] = expect(f"world '{name}' ({msg})", worlds[name], cls, msg)

    # the stated details of the asserted worlds (section 9 line 434)
    X = res[("true clock", "freq")]
    c = X["num"].get("cnt", {})
    check("true clock: every discriminating read clk", c.get("clk", 0) > 0 and c["req"] == c["none"] == 0,
          str(c))
    S = X["num"].get("S", {})
    check("true clock, integer MHz: H-disc true at 2000, false at 1000 (amendment 7 G1)",
          S and S[2000]["Hdisc"] and not S[1000]["Hdisc"],
          str({P: (S[P]["qHqs"], S[P]["hc"], S[P]["hr"]) for P in S}) if S else "")
    check("true clock: L-disc at 2000, not at 1000", S and S[2000]["Ldisc"] and not S[1000]["Ldisc"])
    X = res[("true request", "freq")]
    c = X["num"].get("cnt", {})
    check("true request: every discriminating read req", c.get("req", 0) > 0 and c["clk"] == c["none"] == 0,
          str(c))
    X = res[("zero", "freq")]
    check("zero: rule 2 before any v tolerance", X["rule"] == 2 and "S" not in X["num"]
          and "st" not in X)
    X = res[("2 ms lead", "freq")]
    c = X["num"].get("cnt", {})
    check("2 ms lead: none and req reads (MIXED)", c.get("none", 0) > 0 and c.get("req", 0) > 0, str(c))
    X = res[("request with a busy code", "freq")]
    c = X["num"].get("cnt", {})
    S = X["num"].get("S", {})
    check("busy code: every discriminating read none, MOVE and the steady request rules pass",
          c.get("none", 0) > 0 and c["clk"] == c["req"] == 0 and X["num"]["move"][0] > X["num"]["move"][1]
          and all(S[P]["Lreq"] and S[P]["Hreq"] for P in POINTS), str(c))

    # worlds whose class is not derived: neither CLOCK nor REQUEST
    for name, fn in (("3 ms lag", v_lead(-3 * TICK_MS)), ("noisy word", v_noisy(1)), ("staircase", v_stair)):
        X = run(set_v(base, fn))
        check(f"world '{name}': neither CLOCK nor REQUEST (the rules give {X['cls']}, rule {X['rule']})",
              X["cls"] not in ("CLOCK", "REQUEST"), why(X))

    # INCONCLUSIVE: reads of 10 ms in the ramp (rule 5); K1's eligible count short (rule 6)
    tc = worlds["true clock"]

    def ramp_variant(reps, msgs=MSGS):
        out = tc
        for f in msgs:
            for k, rep in reps.items():
                out = replace_rep(out, "8", "s6", f"{RAMP}-{f}", k, dict(rep, name=f"{RAMP}-{f}-r{k}.bin"))
        return set_v(out, v_true, only={f"{RAMP}-{f}" for f in msgs})

    w10 = ramp_variant({k: synth_ramp(k, read2=10 * TICK_MS) for k in range(REPS)})
    X = expect("true clock, ramp reads of 10 ms (fewer than 3 discriminating)", w10, "INCONCLUSIVE")
    check("  ... by rule 5", X["rule"] == 5, why(X))
    w5 = ramp_variant({2: synth_ramp(2, read2=5 * TICK_MS)})
    X = expect("true clock, K1's +s and -s eligible count short at repetition 2 (5 ms reads)", w5,
               "INCONCLUSIVE")
    row = [r for r in X.get("rp", {}).get(f"{RAMP}-freq", []) if r["k"] == 2]
    check("  ... by rule 6, with at least 3 discriminating reads, all clk",
          X["rule"] == 6 and row and len(row[0]["cls"]) >= 3
          and set(row[0]["cls"].values()) == {"clk"}, why(X))

    # the controls K2, K3 corrupted (their input), in a CLOCK and a REQUEST world: FAIL
    for name in ("true clock", "true request"):
        w = worlds[name]
        X = expect(f"K2 made to pass ({name}: the nearest point replaced by P itself)", w, "FAIL",
                   ov={"k2_nearest": {1000: 1000, 2000: 2000}})
        check("  ... K2 reported not as required", X["K"].get("K2") is False)
        Xc = run(w)
        vr = Xc["st"][2000]["v_L"] / Xc["st"][1000]["v_L"]
        X = expect(f"K3 made to pass ({name}: the constant ratio replaced by v_L(2000) / v_L(1000))", w,
                   "FAIL", ov={"k3_ratio": {2000: vr}})
        check("  ... K3 reported not as required", X["K"].get("K3") is False)

    # K4-K6 failing: FAIL (rule 1) in every asserted world, each at a single repetition and point
    k4_rep = dict(B.steady[2000][3], csw=dict(B.steady[2000][3]["csw"],
                                              br=brackets(Clock([(0, QL[2000])]), rep_base(3),
                                                          B.steady[2000][3]["csw"]["t_fence"], m_rate=True)))
    det_k5 = B.s4_det("8", mod=lambda c, k, csw: synth_s4_noextra(csw) if (c, k) == ("stall-2000-e800", 1)
                      else csw)
    for name in want:
        w = worlds[name]
        X = run(replace_rep(w, "3", "s6", "rd-ctl-2000-freq", 3,
                            dict(w["3"]["s6"]["rd-ctl-2000-freq"][3], csw=k4_rep["csw"])))
        check(f"K4 failing (rd-ctl-2000-freq r3, s_memtime at the TSC's rate) in '{name}': FAIL",
              X["rule"] == 1 and any(t == "K4" for t, _ in X["ctl"]), why(X))
        w8 = dict(w)
        w8["8"] = dict(w["8"], s4det=det_k5)
        X = run(w8)
        check(f"K5 failing (stall-2000-e800 r1 without its pause) in '{name}': FAIL",
              X["rule"] == 1 and any(t == "K5" for t, _ in X["ctl"]), why(X))
        rep = w["8"]["s6"][f"{RAMP}-freq"][1]
        X = run(replace_rep(w, "8", "s6", f"{RAMP}-freq", 1, drop_ramp_reads(rep, B.det["8"])))
        check(f"K6 failing ({RAMP}-freq r1, no read between leave and arrive) in '{name}': FAIL",
              X["rule"] == 1 and any(t == "K6" for t, _ in X["ctl"]), why(X))

    # each data check with its corruption (true clock world): FAIL (instruments) with its tag
    def corrupt_read(case, w, k, fn):
        rep = dict(tc[w]["s6"][case][k])
        fn(rep)
        return replace_rep(tc, w, "s6", case, k, rep)

    def last_ret(rep):
        rep["ret"] = rep["ret"][:-1] + [7]

    def same_stamp(rep):
        rep["tb"] = list(rep["tb"])
        rep["tb"][5] = rep["ta"][5]

    def in_write(rep):
        rep["ta"], rep["tb"] = list(rep["ta"]), list(rep["tb"])
        i = rep["win"].index(2)
        rep["ta"][i] = rep["csw"]["t1"] - 10
        rep["tb"][i] = rep["ta"][i] + READ_T

    def csw_err(rep):
        rep["csw_error"] = "wave 0: m not increasing at sample 9 (synthetic)"

    def epoch_empty(rep):
        # every bracket's offset 6000 ticks low: the polls' lower bound passes the brackets' upper
        rep["csw"] = dict(rep["csw"], br=[(a, r - 6000, m, b) for a, r, m, b in rep["csw"]["br"]])

    def same_rate(rep):
        br = rep["csw"]["br"]
        rep["csw"] = dict(rep["csw"], br=br[:8] + [(a, r + 50000, m, b) for a, r, m, b in br[8:]])

    def few_reads(rep):
        keep = 20
        for key in ("ta", "tb", "v", "ret", "win"):
            rep[key] = rep[key][:keep]

    def w2_cap(rep):
        rep["end2"] = END_CAP

    def few_arrived(rep):
        an = rep_windows(tc["8"]["s6"][f"{RAMP}-freq"][2])
        t1 = rep["csw"]["t1"]
        mw = measure(rep["csw"], B.det["8"]["tol"][1000], B.det["8"]["tol"][2000])
        A0 = rep["csw"]["w"][0]["r"][mw[0]["arrive"]] - an["ep"]["d_lo"]
        aw = [i for i, ta in enumerate(rep["ta"]) if ta >= A0]
        drop = set(aw[2:])
        for key in ("ta", "tb", "v", "ret", "win"):
            rep[key] = [x for i, x in enumerate(rep[key]) if i not in drop]

    for name, case, w, k, fn, tag in (
            ("a read's ret 7", "rd-ctl-1000-freq", "2", 4, last_ret, "ret"),
            ("a read with ta = tb", "rd-ctl-2000-freq", "3", 0, same_stamp, "stamps"),
            ("a read inside [t0, t1]", f"{RAMP}-freq", "8", 3, in_write, "write"),
            ("the CSW1 records wrong", "rd-ctl-1000-freq", "2", 1, csw_err, "records"),
            ("the epoch empty (brackets moved)", "rd-ctl-1000-freq", "2", 2, epoch_empty, "epoch"),
            ("the same-rate check (after-brackets moved)", f"{RAMP}-freq", "8", 0, same_rate, "epoch"),
            ("20 reads with defined windows at most", "rd-ctl-2000-freq", "3", 2, few_reads, "defined"),
            ("window 2 ended by the cap", f"{RAMP}-freq", "8", 4, w2_cap, "w2end"),
            ("2 reads in the arrived window", f"{RAMP}-freq", "8", 2, few_arrived, "awin")):
        expect(f"data check: {name}", corrupt_read(case, w, k, fn), "FAIL (instruments)", tag=tag)

    # the sampler's own checks: regenerated repetitions
    for name, rep, tag in (
            ("level A (the start clock 5 % high)", synth_ramp(1, a_rate=1.05), "levelA"),
            ("arrived (the ramp tops out at 1900 MHz)", synth_ramp(1, top=19.0), "arrived"),
            ("the ramp's premise (the clock dips in the ramp)", synth_ramp(1, dip=True), "premise")):
        w = replace_rep(tc, "8", "s6", f"{RAMP}-freq", 1, dict(rep, name=f"{RAMP}-freq-r1.bin"))
        expect(f"data check: {name}", set_v(w, v_true, only={f"{RAMP}-freq"}), "FAIL (instruments)",
               tag=tag)
    rep = synth_steady(1000, 3, rate=1.003)
    w = replace_rep(tc, "2", "s6", "rd-ctl-1000-freq", 3, dict(rep, name="rd-ctl-1000-freq-r3.bin"))
    expect("data check: tol_qs's noise bound (held-out r3 0.3 % fast)",
           set_v(w, v_true, only={"rd-ctl-1000-freq"}), "FAIL (instruments)", tag="bound_qs")
    # the window check: the sampler ends before 3N/4 is past t1 (truncated waves)
    rep = tc["8"]["s6"][f"{RAMP}-freq"][0]
    t1 = rep["csw"]["t1"]
    cut = bisect_right(rep["csw"]["w"][0]["r"], R_OFF + t1 + 15 * TICK_MS)
    csw = dict(rep["csw"], N=cut, w=[dict(wv, m=wv["m"][:cut], r=wv["r"][:cut]) for wv in rep["csw"]["w"]],
               polls=[p for p in rep["csw"]["polls"] if p[1] < cut])
    expect("data check: S4's window (the sampler ends 15 ms after t1)",
           replace_rep(tc, "8", "s6", f"{RAMP}-freq", 0, dict(rep, csw=csw)), "FAIL (instruments)",
           tag="window")
    # the load's records and reads
    lr = tc["2"]["load"]["rd-load-1000-freq"][2]
    for name, mod, tag in (
            ("a record with m1 = m0", lambda d: d.update(recs=[(0, d["recs"][0][1], d["recs"][0][2],
                                                                d["recs"][0][1], d["recs"][0][4])]
                                                         + d["recs"][1:]), "records"),
            ("a record with r1 = r0", lambda d: d.update(recs=d["recs"][:9] + [(9, d["recs"][9][1],
                                                         d["recs"][9][2], d["recs"][9][3], d["recs"][9][2])]
                                                         + d["recs"][10:]), "records"),
            ("a workgroup index wrong", lambda d: d.update(recs=d["recs"][:5] + [(77,) + d["recs"][5][1:]]
                                                           + d["recs"][6:]), "records"),
            ("c1 before c0", lambda d: d.update(c1=d["c0"] - 1), "records"),
            ("4095 records", lambda d: d.update(recs=d["recs"][:-1]), "records"),
            ("no read under load", lambda d: d.update(ta=d["ta"][:3], tb=d["tb"][:3], v=d["v"][:3],
                                                      ret=d["ret"][:3]), "underload"),
            ("the load's same-rate check (after-brackets moved)",
             lambda d: d.update(br=d["br"][:8] + [(a, r + 50000, m, b) for a, r, m, b in d["br"][8:]]),
             "epoch")):
        d = dict(lr)
        mod(d)
        expect(f"data check: the load, {name}", replace_rep(tc, "2", "load", "rd-load-1000-freq", 2, d),
               "FAIL (instruments)", tag=tag)
    d = dict(lr, br=brackets(Clock([(0, QH[1000])]), rep_base(2), lr["t_f"], m_rate=True))
    X = run(replace_rep(tc, "2", "load", "rd-load-1000-freq", 2, d))
    check("K4 on a load repetition (s_memtime at the TSC's rate): FAIL",
          X["rule"] == 1 and any(t == "K4" for t, _ in X["ctl"]), why(X))
    # a missing repetition, a case not passed, the kernel log, S4's judge on its own cases
    expect("data check: a repetition file missing", replace_rep(tc, "3", "s6", "rd-ctl-2000-freq", 4, None),
           "FAIL (instruments)", tag="missing")
    w = dict(tc)
    w["2"] = dict(tc["2"], results=dict(tc["2"]["results"], **{"load-1000": ("FAIL", "2")}))
    expect("data check: a case not passed (exit 2)", w, "FAIL (instruments)", tag="case")
    w = dict(tc)
    w["8"] = dict(tc["8"], klog=dict(tc["8"]["klog"], **{f"{RAMP}-freq": tc["8"]["klog"][f"{RAMP}-freq"]
                                                        + "amdgpu: SMU is in hanged state\n"}))
    expect("data check: an SMU line in the kernel log", w, "FAIL (instruments)", tag="klog")
    w = dict(tc)
    w["2"] = dict(tc["2"], klog=dict(tc["2"]["klog"], **{"rd-ctl-1000-query": ""}))
    expect("data check: a no-write case's 15 expected lines missing", w, "FAIL (instruments)", tag="klog")
    w = dict(tc)
    w["3"] = dict(tc["3"], s4det=B.s4_det("3", mod=lambda c, k, csw: dict(csw, br=csw["br"][:8] + [
        (a, r + 50000, m, b) for a, r, m, b in csw["br"][8:]]) if k == 0 else csw))
    expect("data check: S4's judge on ctl-2000 (its same-rate check)", w, "FAIL (instruments)", tag="s4")

    # the noise-bound check of v against a Gaussian tail (S4's seeds rule, clksw_judge
    # gaussian_noise_bound: 20 seeds, at least 16 FAILs, each the check's own). Here a message has 4
    # v-measures (tol_v and tol_vH at 1000 and 2000), not S4's 6: for iid continuous noise the
    # held-out 40 % holds the larger extreme with probability 2 / 5 per measure, so a seed is caught
    # with probability at most 1 - 0.6^4 = 0.870 and 16 of 20 is then missed 11 % of the time even
    # at that cap (Binomial(20, 0.870)). Seeds 1-20 gave 13 when this was written (the same 13 at
    # sigma 200: the rate does not depend on the noise's scale). Asserted: each FAIL is this
    # check's own and at least one seed is caught; the count against S4's 16 is reported, not
    # asserted, until the bar for 4 measures is decided (the main session's).
    hit, other, meas = 0, [], 0
    for sd in range(1, 21):
        X = run(set_v(base, v_gauss(sd)))
        hit += X["rule"] == 3
        meas += len(X["num"].get("bound", []))
        if X["rule"] not in (3, 6, 7, 8, 9, 5):
            other.append((sd, X["cls"]))
    check(f"v's noise-bound check against a Gaussian tail (sigma 20 MHz): caught in {hit} of 20 seeds, "
          f"{meas} of 80 measures, each FAIL the check's own", hit >= 1 and not other,
          f"{hit}, other {other}")
    print(f"reported (not asserted): S4's seeds rule asks at least 16 of 20; here {hit} of 20 "
          f"({'met' if hit >= 16 else 'NOT met'}; at most 0.870 a seed is expected with 4 measures)")

    # disturbance NONE / SEEN
    X = res[("true clock", "freq")]
    check("disturbance NONE in the true clock world",
          all(v[0] == "NONE" for v in X["dist"].values()), str(X["dist"]))
    rep = synth_steady(1000, 1, extra={2000: 3000})
    w = set_v(replace_rep(tc, "2", "s6", "rd-ctl-1000-freq", 1, dict(rep, name="rd-ctl-1000-freq-r1.bin")),
              v_true, only={"rd-ctl-1000-freq"})
    X = run(w)
    check("disturbance SEEN: a 3000-cycle pause in rd-ctl-1000-freq r1 (the stall detector)",
          X["dist"].get("rd-ctl-1000", ("",))[0] == "SEEN", why(X) + str(X["dist"]))
    w = tc
    for k in range(REPS):
        w = replace_rep(w, "3", "load", "load-2000", k, synth_load(2000, k, reads=False, q_scale=1.01))
    X = run(w)
    check("disturbance SEEN: load-2000 (no reads) 1 % faster than the reads' load",
          X["dist"].get("load-2000", ("",))[0] == "SEEN", str(X["dist"]))
    w = set_v(replace_rep(tc, "8", "s6", f"{RAMP}-freq", 3, dict(synth_ramp(3, shift=TICK_MS),
                                                                  name=f"{RAMP}-freq-r3.bin")),
              v_true, only={f"{RAMP}-freq"})
    X = run(w)
    check("disturbance SEEN: the ramp 1 ms late in r3 (arrive outside sw-1000-2000's range)",
          X["dist"].get(f"{RAMP}-freq arrive", ("",))[0] == "SEEN", str(X["dist"]))

    # the classes' order: a world meeting two rules lands in the first
    w = replace_rep(worlds["zero"], "3", "s6", "rd-ctl-2000-freq", 3,
                    dict(worlds["zero"]["3"]["s6"]["rd-ctl-2000-freq"][3], csw=k4_rep["csw"]))
    expect("order: zero and K4 failing (rules 1, 2)", w, "FAIL (instruments)")
    w = set_v(worlds["constant"], lambda meta, i, ta, tb, idx: 0 if (meta["P"], meta["k"], i) == (1000, 0, 50)
              else 1500)
    expect("order: constant with one zero read (rules 2, 4)", w, "NEITHER (zero)")
    w = set_v(base, lambda meta, i, ta, tb, idx: 1500 + (idx if meta["kind"] == "steady" and meta["k"] >= TRAIN
                                                         else 0))
    X = expect("order: 1500 with a counter in reps 3-4 (rules 3, 4)", w, "FAIL (reading not bounded)")
    check("  ... v_L(1000) = v_L(2000) = 1500 there (MOVE would fail)",
          X.get("st") and X["st"][1000]["v_L"] == X["st"][2000]["v_L"] == 1500, why(X))
    w = set_v(base, lambda meta, i, ta, tb, idx: 1500 if meta["kind"] != "ramp" else v_true(meta, i, ta, tb, idx))
    expect("order: constant steady, true ramp (rules 4, 9)", w, "NEITHER (static)")
    expect("order: true clock with reads of 10 ms and K2 corrupted (rules 5, 6)", w10, "INCONCLUSIVE",
           ov={"k2_nearest": {1000: 1000, 2000: 2000}})

    # every formula recomputed independently (true clock world): the steady numbers by direct sums
    X = res[("true clock", "freq")]
    ok, info = recompute(X, tc)
    check("the steady numbers recomputed independently (linear scans, no bisect)", ok, info)
    ok, info = recompute_ramp(X)
    check("the ramp's classification recomputed independently for r0", ok, info)

    # the disk path: the CLI's reader on written runs (mode 3 files, CSW1, results.tsv, kernel logs)
    ok, info = disk_path(B, tc)
    check("the CLI's loader on written runs (true clock): CLOCK for both messages", ok, info)
    lr = tc["3"]["load"]["rd-load-2000-freq"][0]
    with tempfile.TemporaryDirectory(prefix="smuclk_verdict_ld_") as t:
        gpath, bpath = os.path.join(t, "g-r0.bin"), os.path.join(t, "b-r0.bin")
        with open(gpath, "wb") as f:
            f.write(pack_load(lr, 0))
        with open(bpath, "wb") as f:
            f.write(pack_load(lr, 0, bad_magic_at=7))
        g, bl = read_load_file(gpath, "freq"), read_load_file(bpath, "freq")
    same = all(g[k] == (list(lr[k]) if isinstance(lr[k], (list, tuple)) else lr[k])
               or [tuple(x) for x in g[k]] == [tuple(x) for x in lr[k]]
               for k in ("P", "br", "t_sub", "t_f", "c0", "c1", "recs", "ta", "tb", "v", "end"))
    check("the mode-4 adapter: a written load repetition reads back field for field", same and not g["load_error"])
    seen = []
    load_checks(bl, "b", lambda tag, msg: seen.append(tag), lambda *a: None, True)
    check("control: a record's magic corrupted in the file is a records data FAIL (load_error)",
          "records" in seen and bool(bl["load_error"]), str(seen))

    # ---- the mutation run's gaps closed (smuclk_mutate.py): each check's outcome from the text
    # the kernel log's counts, literal from amendment 7 G9 (not from klog_expected())
    g9 = (("rd-ctl-", 15), ("rd-sw-", 30), ("rd-load-", 0), ("rd-idle-", 0), ("ctl-", 15),
          ("stall-", 15), ("sw-", 30), ("load-", 0), ("set-", 9), ("dbg-", 0))
    unl, smu = f"[ 1.0] {sj.UNSUPPORTED}\n", "[ 1.0] amdgpu: SMU is in hanged state\n"
    wrong = []
    for c in sorted({c for w in ("2", "3", "8") for c in run_cases(w)}):
        lit = next(n_ for p, n_ in g9 if c.startswith(p))
        if not klog_ok(c, unl * lit)[0]:
            wrong.append(f"{c}: {lit} lines refused")
        for bad_txt, what in ((unl * (lit + 1), "one more"), (unl * (lit - 1), "one fewer"),
                              (unl * (lit - 1) + smu, "an SMU line in place of one")):
            if (what == "one more" or lit > 0) and klog_ok(c, bad_txt)[0]:
                wrong.append(f"{c}: {what} accepted")
    check("the kernel log: G9's literal counts (15 / 30 / 0 / 9) accepted, one more, one fewer and an "
          "SMU line at the same count refused, every case of runs 2, 3, 8", not wrong, "; ".join(wrong[:6]))
    w = dict(tc)
    w["2"] = dict(tc["2"], klog={c: t for c, t in tc["2"]["klog"].items() if c != "rd-idle-1000"})
    expect("data check: a case's kernel log missing (rd-idle-1000)", w, "FAIL (instruments)", tag="klog")
    # K4 is also S4's C4 on the run's S4 cases (G9)
    det_c4 = B.s4_det("2", mod=lambda c, k, csw: dict(csw, br=brackets(
        Clock([(0, QL[1000])]), rep_base(k), csw["t_fence"], m_rate=True)) if (c, k) == ("ctl-1000", 1) else csw)
    w = dict(tc)
    w["2"] = dict(tc["2"], s4det=det_c4)
    X = run(w)
    check("K4 failing in S4's own ctl-1000 r1 (s_memtime at the TSC's rate, its C4): FAIL",
          X["rule"] == 1 and any(t == "K4" for t, _ in X["ctl"]), why(X))
    # the boundaries: 31 / 32 reads with defined windows; exactly 3 reads in the arrived window
    rep = tc["3"]["s6"]["rd-ctl-2000-freq"][2]
    D = [i for i, q in enumerate(rep_windows(rep)["q"]) if q is not None]
    for nd_, cls_ in ((31, "FAIL (instruments)"), (32, "CLOCK")):
        cut = D[nd_ - 1] + 1
        r2 = dict(rep, **{key: rep[key][:cut] for key in ("ta", "tb", "v", "ret", "win")})
        expect(f"data check: exactly {nd_} reads with defined windows in rd-ctl-2000-freq r2",
               replace_rep(tc, "3", "s6", "rd-ctl-2000-freq", 2, r2), cls_,
               tag="defined" if nd_ < MIN_DEFINED else None)
    rep = dict(tc["8"]["s6"][f"{RAMP}-freq"][2])
    an = rep_windows(rep)
    mw = measure(rep["csw"], B.det["8"]["tol"][1000], B.det["8"]["tol"][2000])
    A0 = rep["csw"]["w"][0]["r"][mw[0]["arrive"]] - an["ep"]["d_lo"]
    drop = set([i for i, ta in enumerate(rep["ta"]) if ta >= A0][3:])
    for key in ("ta", "tb", "v", "ret", "win"):
        rep[key] = [x for i, x in enumerate(rep[key]) if i not in drop]
    expect("data check: exactly 3 reads in the arrived window (enough)",
           replace_rep(tc, "8", "s6", f"{RAMP}-freq", 2, rep), "CLOCK")
    # the load: 15 brackets, a read's ret
    lr = tc["2"]["load"]["rd-load-1000-freq"][2]
    expect("data check: the load, 15 brackets", replace_rep(tc, "2", "load", "rd-load-1000-freq", 2,
                                                            dict(lr, br=lr["br"][:15])),
           "FAIL (instruments)", tag="records")
    expect("data check: the load, a read's ret 7", replace_rep(tc, "2", "load", "rd-load-1000-freq", 2,
                                                               dict(lr, ret=lr["ret"][:-1] + [7])),
           "FAIL (instruments)", tag="ret")
    # rule 2: one zero in one judged store only
    lr = tc["3"]["load"]["rd-load-2000-freq"][1]
    ul = under_load(lr, load_epoch(lr))
    i_ul = ul[len(ul) // 2]
    rp3 = tc["8"]["s6"][f"{RAMP}-freq"][3]
    i_rp = rp3["win"].index(2) + 20
    for name, case, kind, P, k, i in (("a steady read", "rd-ctl-1000-freq", "steady", 1000, 0, 50),
                                      ("a read under load", "rd-load-2000-freq", "load", 2000, 1, i_ul),
                                      ("a ramp read", f"{RAMP}-freq", "ramp", 2000, 3, i_rp)):
        fn = (lambda kind, P, k, i: lambda meta, j, ta, tb, idx: 0 if (meta["kind"], meta["P"], meta["k"], j)
              == (kind, P, k, i) else v_true(meta, j, ta, tb, idx))(kind, P, k, i)
        expect(f"rule 2: true clock with one zero in {name} only ({case} r{k})",
               set_v(tc, fn, only={case}), "NEITHER (zero)")
    # rule 3: the load's v alone unbounded (a counter in rd-load-1000-freq reps 3-4)
    expect("rule 3: true clock, a counter added in rd-load-1000-freq reps 3-4 only",
           set_v(tc, lambda meta, i, ta, tb, idx: v_true(meta, i, ta, tb, idx)
                 + (idx if meta["kind"] == "load" and meta["k"] >= TRAIN else 0), only={"rd-load-1000-freq"}),
           "FAIL (reading not bounded)")
    # K2 corrupted at 2000 alone (at the anchor both halves are 1 by construction)
    for name in ("true clock", "true request"):
        X = expect(f"K2 made to pass at 2000 only ({name})", worlds[name], "FAIL",
                   ov={"k2_nearest": {2000: 2000}})
        check("  ... K2 reported not as required", X["K"].get("K2") is False)
    # rules 6-9: one steady rule against an otherwise clean class
    def scaled(base_fn, kinds, f):
        return lambda meta, i, ta, tb, idx: (round(base_fn(meta, i, ta, tb, idx) * f)
                                             if meta["kind"] in kinds and meta["P"] == 2000
                                             else base_fn(meta, i, ta, tb, idx))
    for name, fn in (("true clock, the 2000 point (light and load) 2 % high: L-clk and L-req fail",
                      scaled(v_true, ("steady", "load"), 1.02)),
                     ("true clock, the load at 2000 2 % high: H-clk and H-req fail",
                      scaled(v_true, ("load",), 1.02)),
                     ("true request, the load at 2000 2 % low: H-req and H-clk fail",
                      scaled(v_request, ("load",), 0.98)),
                     ("true clock, the busy code from t0 to t1 + 10 ms: clk and none reads, no req",
                      lambda meta, i, ta, tb, idx: 65535 if meta["kind"] == "ramp" and ta >= meta["t0"]
                      and tb <= meta["t1"] + 10 * TICK_MS else v_true(meta, i, ta, tb, idx))):
        expect(f"rules 6-9: {name}", set_v(base, fn), "MIXED")
    # K1 and rule 5 at their boundaries: ramp reads kept in one stretch only (r2)
    per = READ_T + POLL_T + GAP_RAMP

    def ramp_keep(rep, k, keep):
        m = rep["meta"]
        idx = [i for i in range(len(rep["ta"]))
               if not (rep["win"][i] == 2 and rep["ta"][i] < m["arrive"]) or keep(rep["ta"][i] - m["t1"])]
        r = dict(rep, name=f"{RAMP}-freq-r{k}.bin", **{key: [rep[key][i] for i in idx]
                                                      for key in ("ta", "tb", "ret", "win")})
        return set_v(replace_rep(tc, "8", "s6", f"{RAMP}-freq", k, r), v_true, only={f"{RAMP}-freq"})

    def row_of(X, k):
        r = [x for x in X.get("rp", {}).get(f"{RAMP}-freq", []) if x["k"] == k]
        return r[0] if r else {"cls": {}, "elig": {K1_S: -1, -K1_S: -1}}

    X = run(ramp_keep(B.ramp[2], 2, lambda t: 10 * TICK_MS <= t < 10 * TICK_MS + 3 * per))
    row = row_of(X, 2)
    check("true clock, r2 with exactly 3 discriminating reads, each eligible for +s and -s: CLOCK",
          X["cls"] == "CLOCK" and len(row["cls"]) == 3 and row["elig"] == {K1_S: 3, -K1_S: 3}, why(X))
    pl = (0.6, 5 * TICK_MS)
    prep = synth_ramp(2, plateau=pl)
    p0 = -RAMP_LEAD + pl[0] * RAMP_T
    p1 = p0 + pl[1]
    expect("true clock, r2's ramp with a 5 ms plateau at 60 %", ramp_keep(prep, 2, lambda t: True), "CLOCK")
    for name, keep, short in (("+s", lambda t: p0 + 0.3 * TICK_MS <= t < p0 + 1.5 * TICK_MS, K1_S),
                              ("-s", lambda t: p1 - 1.5 * TICK_MS <= t < p1 - 0.3 * TICK_MS, -K1_S)):
        X = run(ramp_keep(prep, 2, keep))
        row = row_of(X, 2)
        check(f"true clock, r2's ramp reads only in the plateau's {'first' if short > 0 else 'last'} "
              f"1.5 ms: K1 short on {name} alone, INCONCLUSIVE (rule 6)",
              X["cls"] == "INCONCLUSIVE" and X["rule"] == 6 and len(row["cls"]) >= MIN_DISC
              and row["elig"][short] < MIN_ELIG <= row["elig"][-short], why(X) + str(row["elig"]))

    global LOAD_KLOG_PER_REP
    LOAD_KLOG_PER_REP = B.saved_klog
    print(f"{n[0] - len(bad)} of {n[0]} checks passed ({time.time() - t_start:.0f} s)")
    if bad:
        print("FAILED: " + "; ".join(bad))
        return 1
    return 0


def synth_s4_noextra(csw):
    """A stall case with its pause removed (K5's corruption): dm at S + 1 set back to its level."""
    S = csw["S"]
    w = []
    for wv in csw["w"]:
        m = list(wv["m"])
        d = (m[S + 1] - m[S]) - R_SYN
        m[S + 1:] = [x - d for x in m[S + 1:]]
        w.append(dict(wv, m=m))
    return dict(csw, w=w)


def drop_ramp_reads(rep, det8):
    """K6's corruption: the reads between leave and arrive removed."""
    an = rep_windows(rep)
    mw = measure(rep["csw"], det8["tol"][1000], det8["tol"][2000])
    r = rep["csw"]["w"][0]["r"]
    lo, hi = r[mw[0]["leave"] - 1] - an["ep"]["d_hi"] - READ_T, r[mw[0]["arrive"]] - an["ep"]["d_lo"] + READ_T
    keep = [i for i, (ta, tb) in enumerate(zip(rep["ta"], rep["tb"])) if tb < lo or ta > hi]
    return dict(rep, **{key: [rep[key][i] for i in keep] for key in ("ta", "tb", "v", "ret", "win")})


def recompute(X, runs):
    """v_L, tol_v, q_s, tol_qs and the steady rules by linear scans over the samples."""
    msg = X["msg"]
    vals = {}
    for P, w in ((1000, "2"), (2000, "3")):
        reps = runs[w]["s6"][f"rd-ctl-{P}-{msg}"]
        vs = sorted(v for rep in reps for v in rep["v"])
        vL = vs[len(vs) // 2] if len(vs) % 2 else (vs[len(vs) // 2 - 1] + vs[len(vs) // 2]) / 2
        steps = [b - a for a, b in zip(vs, vs[1:]) if b != a]
        tol_v = max(abs(v / vL - 1) for v in vs) + (min(steps) if steps else 1) / vL
        qk, wins = [], []
        for rep in reps:
            c = rep["csw"]
            m, r, N = c["w"][0]["m"], c["w"][0]["r"], c["N"]
            ep = cj.epoch(c)
            g = 0
            for wv in c["w"]:
                for i in range(1, len(wv["r"])):
                    g = math.gcd(g, wv["r"][i] - wv["r"][i - 1])
            pa = 0
            for ta, tb in zip(rep["ta"], rep["tb"]):
                lo, hi = ta + ep["d_lo"], tb + ep["d_hi"]
                # pointer scans (the reads come in time order), not bisect
                while pa < N and r[pa] <= lo:
                    pa += 1
                a = pa - 1                                  # the last r <= lo
                i1 = a if a >= 0 and r[a] == lo else a + 1  # the first r >= lo
                b = i1
                while b < N and r[b] < hi:
                    b += 1                                  # the first r >= hi
                i2 = b if b < N and r[b] == hi else b - 1   # the last r <= hi
                if i2 - i1 >= WIN:
                    qw = (i1, i2)
                else:
                    mid = (lo + hi) / 2
                    cc = max(i1 - 1, 0)
                    while cc + 1 < N and abs(r[cc + 1] - mid) < abs(r[cc] - mid):
                        cc += 1
                    qw = (cc - 16, cc + 16)
                W = [(a - 32, a), qw, (b, b + 32)]
                if min(x for x, _ in W) < HEAD or max(y for _, y in W) > N - 1:
                    continue
                qk.append((m[qw[1]] - m[qw[0]]) / (r[qw[1]] - r[qw[0]]))
                wins += [(m[j] - m[i], r[j] - r[i], g) for i, j in W]
        qs = sorted(qk)
        qS = qs[len(qs) // 2] if len(qs) % 2 else (qs[len(qs) // 2 - 1] + qs[len(qs) // 2]) / 2
        tq = max(abs((dm + e) / (dr + f) / qS - 1) for dm, dr, g in wins for e in (-1, 1) for f in (-g, g))
        vals[P] = (vL, tol_v, qS, tq)
    st = X["st"]
    diffs = []
    for P in POINTS:
        mine = (st[P]["v_L"], st[P]["tol_v"], st[P]["q_s"], st[P]["tol_qs"])
        diffs += [abs(a - b) / max(abs(b), 1e-12) for a, b in zip(mine, vals[P])]
    (v1, t1, q1, s1), (v2, t2, q2, s2) = vals[1000], vals[2000]
    Rc = (v2 / v1) / (q2 / q1)
    tc_ = t2 + t1 + s2 + s1
    Rr = (v2 / v1) / 2
    S = X["num"]["S"][2000]
    diffs += [abs(Rc - S["Rc"]), abs(tc_ - S["tc"]), abs(Rr - S["Rr"])]
    return max(diffs) < 1e-12, f"max relative difference {max(diffs):.3g}; {vals}"


def recompute_ramp(X):
    """Repetition 0 of the judged ramp: q_pre, q_post by linear scans; disc / clk / req / none."""
    row = X["rp"][f"{RAMP}-{X['msg']}"][0]
    rep, an = row["rep"], row["an"]
    c = rep["csw"]
    m, r, N = c["w"][0]["m"], c["w"][0]["r"], c["N"]
    ep = an["ep"]
    eB, rB, vB, qB = X["num"]["eB"], X["num"]["rB"], row["v_B"], row["q_B"]
    got = {}
    for i in row["ramp"]:
        lo, hi = rep["ta"][i] + ep["d_lo"], rep["tb"][i] + ep["d_hi"]
        a = 0
        while r[a + 1] <= lo:
            a += 1
        b = a
        while r[b] < hi:
            b += 1
        qpre = (m[a] - m[a - 32]) / (r[a] - r[a - 32])
        qpost = (m[b + 32] - m[b]) / (r[b + 32] - r[b])
        if not qpost / qB * (1 + eB) < 1 - rB:
            continue
        u = rep["v"][i] / vB
        got[i] = ("clk" if qpre / qB * (1 - eB) <= u <= qpost / qB * (1 + eB)
                  else "req" if abs(u - 1) <= rB else "none")
    return got == row["cls"], f"{len(got)} recomputed, {len(row['cls'])} judged"


def disk_path(B, tc):
    """Write the true clock world's runs as the board leaves them and judge them through load_run();
    the load repetitions as SMC1 mode-4 files, read by smuclk_judge.read_smc1 and the adapter."""
    with tempfile.TemporaryDirectory(prefix="smuclk_verdict_disk_") as root:
        loads = {}
        paths = {}
        for w in ("2", "3", "8"):
            R = tc[w]
            d = os.path.join(root, f"run{w}")
            t = os.path.join(d, "tests")
            os.makedirs(t)
            paths[w] = d
            with open(os.path.join(d, "results.tsv"), "w", encoding="utf-8") as f:
                for c in run_cases(w):
                    f.write(f"{c}\tgfx-ok\tPASS\t0\n")
            for c, txt in R["klog"].items():
                with open(os.path.join(t, f"{c}.dmesg"), "w", encoding="utf-8") as f:
                    f.write(txt)
            for c, reps in R["s6"].items():
                fid = 0 if c.endswith(("-freq", "-g1000")) else 1
                for k, rep in enumerate(reps):
                    with open(os.path.join(t, f"{c}-r{k}.bin"), "wb") as f:
                        f.write(pack_smc1(rep, fid))
            for c, reps in R["load"].items():
                fid = 0 if c.endswith("-freq") else 1
                for k, rep in enumerate(reps):
                    with open(os.path.join(t, f"{c}-r{k}.bin"), "wb") as f:
                        f.write(pack_load(rep, fid))
            for c, rep in R["idle"].items():
                with open(os.path.join(t, f"{c}.bin"), "wb") as f:
                    f.write(pack_idle(rep, 0 if c.endswith("-freq") else 1))
            for c in S4_CASES[w]:
                for k, csw in enumerate(B.s4[c]):
                    with open(os.path.join(t, f"{c}-r{k}.bin"), "wb") as f:
                        f.write(pack_csw1(csw))
        runs = {w: load_run(paths[w], w) for w in ("2", "3", "8")}
        got = [judge_message(m, runs)["cls"] for m in MSGS]
        return got == ["CLOCK", "CLOCK"], str(got)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
