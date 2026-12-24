#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: the pm_metrics judgement, on the PC (no GPU).

    pm_judge.py RUN_DIR [RUN_DIR ...]   section 8 on fetched runs (captures/<run>): run 10, and
                                        run 11 when it exists (its cases are optional)
    pm_judge.py --selftest              synthetic runs, every class and control, each seen

The design is research/bc250-power-telemetry-reading.md, section 8 (pre-registered; implemented as
written) and section 9's pm_judge.py row; the runs are section 10's runs 10-11. Input, from each
RUN_DIR: results.tsv (name, mode, status, exit, ...; read with tests/perf/smuclk_judge.py
read_results()) and tests/<case>.pms, tests/perf/pm_sample's PMS1 file:
  header 16 bytes, little-endian: u32 magic 0x31534D50 ('PMS1'), u32 version 1, u32 mode (2 pairs,
  3 window, 4 window with a mid-read, 5 pairs under load), u32 n_records; each record a 32-byte
  head u32 kind, u32 len, u32 seq, u32 arg, u64 t0_ns, u64 t1_ns (CLOCK_MONOTONIC around
  open..close), then len content bytes, then zero padding to a multiple of 8. Kinds: 0 pm_metrics
  (260 raw bytes), 1 gpu_metrics (raw), 2 power1_input, 3 in0_input, 4 in1_input (hwmon text
  "<int>\\n"), 5 debugfs freq, 6 debugfs query (text "GetGfxFrequency 0x%08x ret %d\\n" /
  "QueryGfxclk 0x%08x ret %d\\n"), 7 a load dispatch, 8 a bracket (mode 5).
  --pairs: per sequence the kinds 0, 2, 3, 4 (identities) then 1, 2 (wrap); --window: 113 kind-0
  reads, arg = the gap in ms before the read (read 0 none, arg 0); --window --mid-read: 17 kind-0 reads 50 ms apart, a
  kind-5 or kind-6 read in each gap.
  --load P (mode 5; research/bc250-power-telemetry-reading/amendment-2.md B5): per repetition a
  kind-8 bracket (seq 0), the --pairs sequences (seq counting from 0 across repetitions, arg = the
  repetition), the kind-7 dispatch (seq = P, arg = the repetition; content u64 c0, u64 c1, then
  4096 S3b records of 64 bytes), a kind-8 bracket (seq 1; content its one record). A record: 16 u32
  { 0xC1C70A1C, wg, iters, 0, m0 lo, m0 hi, r0 lo, r0 hi, m1 lo, m1 hi, r1 lo, r1 hi, 0, 0, 0, 0 }
  (tests/perf/alu_test.c); a bracket's t0 / t1 are t_a / t_b around its one-workgroup dispatch.
Cases: pm-pairs-idle, pm-window-idle, pm-window-freq, pm-window-query (run 10, required);
pm-pairs-load-1000, pm-pairs-load-2000 (run 11, mode 5 only; absent: R-a / R-b not judged, no load
data).

Reused, by import: tools/pm_metrics_read.py parse(), Refused, offset_of() and its layout constants
(the header, the Current / Average halves, SampleStartTime, SampleStopTime, Accnt);
tools/smu_metrics_check.py hwmon_from_mw(mw, '6.18') (the 6.18 power1_input conversion),
classify() (check W, unchanged), GM_SIZE and OFF_SOCKET (gpu_metrics v2.2, average_socket_power a
uint16 at byte 40; the v2.2 header test is read_gm()'s, applied to the bytes in the file).

Data checks (section 8; a fail is FAIL before any class, exit 1):
  - every case of the run passed (a case that did not pass may have left no file: the ArielOS
    runner writes none for SKIP rows, tools/remote/ariel-run-os.sh; that is its failure, not an
    input error);
  - header and size: every pm_metrics read accepted by parse() (structure_size 260, MP1 11.0.8,
    nothing past it), pad 0, pmmetrics_version 0, pmfw_version 0x00580600 (section 1);
  - every hwmon read one "<int>\\n" line, every gpu_metrics read v2.2 (read_gm()'s header test),
    every mid-read one line of its file's format with ret 0 (section 7, "every read");
  - identities I1 / I2 within 1 ms (a hwmon read whose t1 is less than 1e6 ns after the
    pm_metrics read's t0): exact, a mismatch FAIL. Their controls (I1 with
    Average.CurrentSocketPower, I2 with Voltage[0] and [1] swapped) must fail at least one judged
    pair, else the identity is "HOLDS, not discriminating (unproven)";
  - pm-window-idle: 16 reads in each gap group (read 0 in none: 113 reads, the amendment of
    2026-11-28 to section 8 line 401, whose "112 reads" is short by one);
  - pm-window-idle: for reads 5 ms or more apart (t0 of a read minus t1 of the previous one),
    (SampleStopTime_k - SampleStopTime_(k-1)) mod 2^32 non-zero and below 2^31;
  - the kernel log (section 7, last item): tests/<case>.dmesg of every case in results.tsv;
    set-1000 / set-2000 exactly 9 lines, each ending "amdgpu: Unsupported clock type"
    (gpu-clock-set reads pp_od_clk_voltage three times, 3 lines each;
    research/bc250-ps5-power-model.md section 10), every other case (pm-*, dbg-mount, dbg-umount)
    none. A row that did not pass fails on its own; its missing .dmesg is that failure's.
  - the load cases (amendment 2, B4): every record as B1 lists (magic, its workgroup, iters 65536,
    a bracket's 1, pads zero, m1 > m0, r1 > r0); every bracket t_a < t_b; the rate (amendment 5
    D1): k ns a tick, the least-squares line t = a + k r through the opening brackets'
    (r0, (t_a + t_b) / 2), exact; at least 2 repetitions, the opening r0 strictly increasing; per
    repetition the two brackets' offset intervals [t_a - k r0, t_b - k r0] (ns) overlap;
    per repetition at least one pair under load: its first read's t0 >= k min r1 + o_hi and its
    last read's t1 <= k max r0 + o_lo, [o_lo, o_hi] the hull of the two intervals (B2's window
    [min r1, max r0]; empty when max r0 <= min r1); the clock point, 100 MHz x the median over
    every workgroup of every dispatch of (m1 - m0) / (r1 - r0), strictly nearer to P than to any
    other of 1000, 1250, 1500, 1750, 2000 (a tie fails). S7 (research/bc250-power-characterization.md
    5.1, 8.2): a load case may also name an offset point P + k, 1003, 1504 or 1995; its clock is
    checked against P (1000, 1500, 2000; k is far below the 125 MHz half spacing), the offset itself
    is shown by 8.2's controls. Any other P in a case's name is an input error.
  R-a / R-b read only the load cases' pairs under load; R-c, I1 / I2 and W read every pair.
Classes (exit 0 whatever they are): the wrap W (CONFIRMED / REFUTED / NOT JUDGED), the rails
R-a / R-b / R-c (SANE / NOT SANE / NOT JUDGED), the window (H2 / OTHER (grows) / FIXED / OTHER,
H2 only with its shifted-gap control failing). Reported, not judged: as section 8 lists, and per
load case (amendment 2, B4) the pairs under load and outside, the windows, the clock point, the
brackets' widths, and (amendment 5) the fitted rate in MHz and the opening brackets' largest residual.

Exit: 0 every part judged has its class and no data check failed; 1 a data check failed; 3 input
error (results.tsv missing, a run-10 case not in the runs, a case in two runs, a file of a case
that passed missing (its .pms or .dmesg) or not PMS1 of its mode's shape).
"""
import io
import math
import os
import re
import statistics
import struct
import sys
import tempfile
from fractions import Fraction

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import pm_metrics_read as pmr       # noqa: E402  (pm_metrics' parser and layout)
import smu_metrics_check as smc     # noqa: E402  (hwmon_from_mw, check W's classify, gpu_metrics)
import smuclk_judge                 # noqa: E402  (results.tsv reader)

PMS_MAGIC = 0x31534D50              # 'P','M','S','1' little-endian (pm_sample.c)
PMS_VERSION = 1
MODE_PAIRS, MODE_WINDOW, MODE_MID, MODE_LOAD = 2, 3, 4, 5      # mode 5: amendment 2, B5
K_PM, K_GM, K_P1, K_IN0, K_IN1, K_FREQ, K_QUERY, K_LOAD, K_BRACKET = range(9)   # 7, 8: B5
HEAD_FMT = "<4I"
REC_FMT = "<4I2Q"                   # kind, len, seq, arg, t0_ns, t1_ns: 32 bytes
PAIR_KINDS = (K_PM, K_P1, K_IN0, K_IN1, K_GM, K_P1)
PMFW = 0x00580600                   # section 1 line 33, section 8 line 357
KERNEL = "6.18"                     # the image's kernel (section 1; hwmon_from_mw's 6.18 branch)
WITHIN_NS = 1000000                 # section 8 lines 362-364: ends less than 1 ms after the fetch began
W_ABOVE_UW = 66000000               # section 8 line 377: printed 66.000 W or more, true >= 66 W
W_BELOW_UW = 64255000               # section 8 line 378: printed 64.255 W or less, true < 65 W
GAPS_MS = (0, 2, 5, 10, 20, 50, 100)    # section 8 line 400
WINDOW_READS = 113                  # section 8 line 401 as amended: 16 cycles of 7 gaps need 113
GROUP_READS = 16                    # reads per gap group (read 0 in none; main session, 2026-11-28)
MID_READS = 17                      # pm_sample --window --mid-read: 16 gaps of 50 ms
MID_GAP_MS = 50
STOP_GAP_NS = 5000000               # section 8 line 407: reads 5 ms or more apart
PROP_MIN_GAP = 5                    # section 8 line 411: every gap of 5 ms or more
REF_GAP = 50                        # section 8 line 412: the 50 ms group
GROW_HI, GROW_LO = 100, 2           # section 8 line 409: min range_100 > max range_2
WRAP32 = 1 << 32
HALF32 = 1 << 31
IDLE = "pm-pairs-idle"
WIN = "pm-window-idle"
L1000, L2000 = "pm-pairs-load-1000", "pm-pairs-load-2000"
MIDS = {"pm-window-freq": K_FREQ, "pm-window-query": K_QUERY}
RUN10 = (IDLE, WIN, "pm-window-freq", "pm-window-query")
LOADS = (L1000, L2000)
SET_CASES = ("set-1000", "set-2000")    # gpu-clock-set's cases (section 10, runs 10-11)
SET_LINES = 9                       # 3 pp_od_clk_voltage reads x 3 lines (section 7; smuclk_judge.py)
UNSUPPORTED = "amdgpu: Unsupported clock type"
# amendment 2 (research/bc250-power-telemetry-reading/amendment-2.md), run 11's load cases:
CLK_MAGIC = 0xC1C70A1C              # S3b's record dword 0 (tests/perf/alu_test.c CLK_MAGIC)
REC_SIZE = 64                       # S3b's record: 16 u32 (alu_test.c lines 51-53)
LOAD_WG = 4096                      # B1: 4096 workgroups
LOAD_ITERS = 65536                  # B1: --iters 65536 (a bracket: --iters 1, one workgroup)
LOAD_HEAD = 16                      # B5: u64 c0, u64 c1 before the records
RT_NS = 10                          # B3's nominal 10 ns a tick (100 MHz); amendment 5 D1 fits k instead,
                                    # run 11 measured 99.81 MHz against CLOCK_MONOTONIC
RT_MHZ = 100                        # B4: the clock = 100 MHz x median (m1 - m0) / (r1 - r0)
STEP_POINTS = (1000, 1250, 1500, 1750, 2000)    # B4: S3's points, the nearest-point check's set
OFFSET_POINTS = {1003: 1000, 1504: 1500, 1995: 2000}    # S7 5.1: P + k, its check against P
CLOCK_POINTS = STEP_POINTS + tuple(OFFSET_POINTS)   # every P a load case may name
HWMON_RE = re.compile(r"-?[0-9]+\n")
MID_RE = {K_FREQ: re.compile(r"GetGfxFrequency 0x([0-9a-f]{8}) ret (-?[0-9]+)\n"),
          K_QUERY: re.compile(r"QueryGfxclk 0x([0-9a-f]{8}) ret (-?[0-9]+)\n")}


class InputError(Exception):
    pass


# ---------------------------------------------------------------- input
def read_pms(path):
    """(mode, records) of one PMS1 file; a malformed file is an input error."""
    with open(path, "rb") as f:
        b = f.read()
    if len(b) < 16:
        raise InputError(f"{path}: {len(b)} bytes, shorter than the PMS1 header")
    magic, ver, mode, n = struct.unpack_from(HEAD_FMT, b, 0)
    if magic != PMS_MAGIC or ver != PMS_VERSION:
        raise InputError(f"{path}: magic 0x{magic:08x} version {ver}, not PMS1 version 1")
    off, recs = 16, []
    for i in range(n):
        if off + 32 > len(b):
            raise InputError(f"{path}: record {i} of {n}: the file ends in its head")
        kind, ln, seq, arg, t0, t1 = struct.unpack_from(REC_FMT, b, off)
        off += 32
        pad = (-ln) % 8
        if off + ln + pad > len(b):
            raise InputError(f"{path}: record {i}: the file ends in its content")
        data = b[off:off + ln]
        if any(b[off + ln:off + ln + pad]):
            raise InputError(f"{path}: record {i}: padding not zero")
        off += ln + pad
        if kind > K_BRACKET or t1 < t0:
            raise InputError(f"{path}: record {i}: kind {kind}, t0 {t0} t1 {t1}")
        recs.append({"i": i, "kind": kind, "seq": seq, "arg": arg, "t0": t0, "t1": t1,
                     "data": data, "val": None})
    if off != len(b):
        raise InputError(f"{path}: {len(b) - off} bytes past the {n} records")
    return mode, recs


def load_point(case):
    """P, the point a load case is at: its name's number (B1; B5: the dispatch record's seq), one of
    CLOCK_POINTS, else an input error."""
    P = int(case.rsplit("-", 1)[1])
    if P not in CLOCK_POINTS:
        raise InputError(f"{case}: {P} MHz is not a clock point {CLOCK_POINTS}")
    return P


def load_reps(case, mode, recs):
    """B5's shape of a load case: per repetition a bracket (seq 0), the pair sequences (kinds as
    --pairs, seq counting from 0 across repetitions, arg = the repetition), the dispatch (seq = P,
    arg = the repetition, c0 c1 and 4096 records), a bracket (seq 1). The repetitions as
    (bracket, [six reads, ...], dispatch, bracket), or None when the file is not of that shape."""
    P, i, k, nseq, reps = load_point(case), 0, 0, 0, []
    br = lambda r, s: (r["kind"] == K_BRACKET and r["seq"] == s and r["arg"] == k
                       and len(r["data"]) == REC_SIZE)
    if mode != MODE_LOAD or not recs:
        return None
    while i < len(recs):
        if not br(recs[i], 0):
            return None
        b0, i, seqs = recs[i], i + 1, []
        while i < len(recs) and recs[i]["kind"] != K_LOAD:
            s = recs[i:i + 6]
            if len(s) != 6 or any(x["kind"] != PAIR_KINDS[j] or x["seq"] != nseq or x["arg"] != k
                                  for j, x in enumerate(s)):
                return None
            seqs.append(s)
            i, nseq = i + 6, nseq + 1
        if i + 1 >= len(recs):
            return None
        d = recs[i]
        if not (d["seq"] == P and d["arg"] == k and len(d["data"]) == LOAD_HEAD + LOAD_WG * REC_SIZE
                and br(recs[i + 1], 1)):
            return None
        reps.append((b0, seqs, d, recs[i + 1]))
        i, k = i + 2, k + 1
    return reps


def check_shape(path, case, mode, recs):
    """None, or a load case's repetitions (load_reps). A file not of its case's shape is an input
    error; mode 5 only for the load cases (B5: the other modes' readers refuse it)."""
    kinds = [r["kind"] for r in recs]
    reps = None
    if case in LOADS:
        reps = load_reps(case, mode, recs)
        ok = reps is not None
    elif case.startswith("pm-pairs-"):
        ok = mode == MODE_PAIRS and recs and len(recs) % 6 == 0 and all(
            kinds[i] == PAIR_KINDS[i % 6] and recs[i]["seq"] == recs[i - i % 6]["seq"]
            for i in range(len(recs)))
    elif case == WIN:
        ok = (mode == MODE_WINDOW and len(recs) >= 2 and set(kinds) == {K_PM}
              and all(r["arg"] in GAPS_MS for r in recs))
    else:
        ok = (mode == MODE_MID and len(recs) == 2 * MID_READS - 1
              and all(k == (K_PM if i % 2 == 0 else MIDS[case]) for i, k in enumerate(kinds))
              and all(r["arg"] == MID_GAP_MS for r in recs[2::2]))
    if not ok:
        raise InputError(f"{path}: mode {mode}, {len(recs)} records: not the shape of {case}")
    return reps


def decode(case, recs, fails):
    """Each record's value into r['val'] (None when the read fails its data check)."""
    for r in recs:
        where = f"{case} record {r['i']} (seq {r['seq']})"
        k, d = r["kind"], r["data"]
        if k == K_PM:
            try:
                m = pmr.parse(d)
            except pmr.Refused as e:
                fails.append(f"header: {where}: pm_metrics refused by parse(): {e}")
                continue
            h, bad = m["header"], []
            if h["pad"] != 0:
                bad.append(f"pad {h['pad']}")
            if h["pmmetrics_version"] != 0:
                bad.append(f"pmmetrics_version {h['pmmetrics_version']}")
            if h["pmfw_version"] != PMFW:
                bad.append(f"pmfw_version 0x{h['pmfw_version']:08x}, not 0x{PMFW:08x} (the "
                           f"header's offsets are then in question)")
            if bad:
                fails.append(f"header: {where}: " + ", ".join(bad))
                continue
            r["val"] = m
        elif k == K_GM:
            if len(d) < smc.GM_SIZE or struct.unpack_from("<HBB", d, 0) != (smc.GM_SIZE, 2, 2):
                fails.append(f"gpu_metrics: {where}: not v2.2 ({len(d)} bytes)")
                continue
            r["val"] = struct.unpack_from("<H", d, smc.OFF_SOCKET)[0]
        elif k in (K_LOAD, K_BRACKET):
            r["val"] = clk_records(k, d, where, fails)
        elif k in (K_P1, K_IN0, K_IN1):
            t = d.decode("ascii", "replace")
            if not HWMON_RE.fullmatch(t):
                fails.append(f"hwmon: {where}: {t!r} is not one '<int>\\n' line")
                continue
            r["val"] = int(t)
        else:
            mm = MID_RE[k].fullmatch(d.decode("ascii", "replace"))
            if not mm or int(mm.group(2)) != 0:
                fails.append(f"mid-read: {where}: {d!r} is not one line of its file with ret 0")
                continue
            r["val"] = (int(mm.group(1), 16), int(mm.group(2)))


def clk_records(k, d, where, fails):
    """B1's record checks, as alu_test --clock makes them, on a dispatch's content (c0, c1, then
    4096 records) or a bracket's (one record): magic, the workgroup, iters echoed, the pads zero,
    m1 > m0, r1 > r0. Their counters, or None (a data check failed)."""
    n, off, iters = (LOAD_WG, LOAD_HEAD, LOAD_ITERS) if k == K_LOAD else (1, 0, 1)
    a = struct.unpack_from(f"<{16 * n}I", d, off)
    q = lambda lo: [x | y << 32 for x, y in zip(a[lo::16], a[lo + 1::16])]
    m0, r0, m1, r1 = q(4), q(6), q(8), q(10)
    bad = []
    if any(x != CLK_MAGIC for x in a[0::16]):
        bad.append(f"magic not 0x{CLK_MAGIC:08X}")
    if list(a[1::16]) != list(range(n)):
        bad.append("a record not its workgroup's")
    if any(x != iters for x in a[2::16]):
        bad.append(f"iters not {iters}")
    if any(a[3::16]) or any(x for j in range(12, 16) for x in a[j::16]):
        bad.append("pads not zero")
    if any(y <= x for x, y in zip(m0, m1)):
        bad.append("m1 <= m0")
    if any(y <= x for x, y in zip(r0, r1)):
        bad.append("r1 <= r0")
    if bad:
        fails.append(f"load records: {where}: " + ", ".join(bad))
        return None
    c = struct.unpack_from("<2Q", d, 0) if k == K_LOAD else (None, None)
    return {"c0": c[0], "c1": c[1], "m0": m0, "r0": r0, "m1": m1, "r1": r1}


# ---------------------------------------------------------------- the load cases (data checks, B2-B4)
def fit_rate(case, reps, info, fails):
    """Amendment 5 D1: k (CPU ns a tick, exact) of the least-squares line t = a + k r through the
    opening brackets' (r0, (t_a + t_b) / 2); None, with a FAIL, when it cannot be fitted."""
    pts = [(Fraction(b0["val"]["r0"][0]), Fraction(b0["t0"] + b0["t1"], 2))
           for b0, _, _, _ in reps if b0["val"] is not None]
    if len(pts) < 2:
        fails.append(f"rate: {case}: {len(pts)} opening bracket(s), at least 2 needed to fit the rate")
        return None
    if any(y[0] <= x[0] for x, y in zip(pts, pts[1:])):
        fails.append(f"rate: {case}: the opening brackets' r0 not strictly increasing over the "
                     f"repetitions")
        return None
    n = len(pts)
    xm, ym = sum(x for x, _ in pts) / n, sum(y for _, y in pts) / n
    kt = sum((x - xm) * (y - ym) for x, y in pts) / sum((x - xm) ** 2 for x, _ in pts)
    info["f_fit"] = 1000 / kt
    info["resid_ns"] = max(abs(y - (ym + kt * (x - xm))) for x, y in pts)
    return kt


def load_check(case, reps, fails, rate=None):
    """B2-B4 on one load case: (its pair sequences under load, what is reported). The offsets use
    k fitted by fit_rate (amendment 5); rate (ns a tick) replaces it (the selftest's B3 control)."""
    P = load_point(case)
    under, info = [], {"under": 0, "outside": 0, "win_ns": [], "bw_ns": [], "clock": None,
                       "f_fit": None, "resid_ns": None}
    kt = rate if rate is not None else fit_rate(case, reps, info, fails)
    if kt is None:
        return under, info              # no rate: a FAIL already (amendment 5 D1)
    for k, (b0, seqs, disp, b1) in enumerate(reps):
        if b0["val"] is None or disp["val"] is None or b1["val"] is None:
            continue                    # its record check failed: a FAIL already
        iv = []
        for b in (b0, b1):
            info["bw_ns"].append(b["t1"] - b["t0"])
            if not b["t0"] < b["t1"]:
                fails.append(f"bracket: {case} repetition {k} seq {b['seq']}: t_a {b['t0']} not before "
                             f"t_b {b['t1']}")
            r0 = b["val"]["r0"][0]
            iv.append((b["t0"] - kt * r0, b["t1"] - kt * r0))           # D2: o = t - k r, in ns
        if not max(iv[0][0], iv[1][0]) <= min(iv[0][1], iv[1][1]):
            fails.append(f"bracket: {case} repetition {k}: the offset intervals {iv[0]} and {iv[1]} "
                         f"do not overlap (the time line is not trusted)")
        o_lo, o_hi = min(iv[0][0], iv[1][0]), max(iv[0][1], iv[1][1])  # B3: the hull
        w0, w1 = min(disp["val"]["r1"]), max(disp["val"]["r0"])         # B2: [min r1, max r0]
        info["win_ns"].append(kt * (w1 - w0))
        lo, hi = kt * w0 + o_hi, kt * w1 + o_lo
        n = 0
        for s in seqs:
            if w1 > w0 and s[0]["t0"] >= lo and s[5]["t1"] <= hi:
                under.append(s)
                n += 1
        info["under"] += n
        info["outside"] += len(seqs) - n
        if not n:
            fails.append(f"load: {case} repetition {k}: no pair under load ({len(seqs)} pair(s), the "
                         f"window {float(kt * (w1 - w0)):.0f} ns)")
    ds = [d["val"] for _, _, d, _ in reps]
    if all(v is not None for v in ds):
        q = [(m1 - m0) / (r1 - r0) for v in ds
             for m0, r0, m1, r1 in zip(v["m0"], v["r0"], v["m1"], v["r1"])]
        f = RT_MHZ * statistics.median(q)                               # B4: S3b's f_rt q
        info["clock"] = f
        Pn = OFFSET_POINTS.get(P, P)                                    # S7: P + k against P
        if not all(abs(f - Pn) < abs(f - p) for p in STEP_POINTS if p != Pn):
            fails.append(f"clock point: {case}: {f:.1f} MHz is not nearest to {Pn} among "
                         f"{STEP_POINTS} (the set-* case did not take)")
    return under, info


def load_report(case, info, pr):
    f = lambda xs: "/".join(f"{float(x) / 1e6:.4g}" for x in (min(xs), statistics.median(xs), max(xs))) if xs else "-"
    pr(f"{case} (reported): pairs under load {info['under']}, outside {info['outside']}; windows "
       f"min/med/max {f(info['win_ns'])} ms; brackets' widths min/med/max {f(info['bw_ns'])} ms; "
       f"clock point " + (f"{info['clock']:.1f} MHz" if info["clock"] is not None else "-")
       + "; s_memrealtime against CLOCK_MONOTONIC (amendment 5) "
       + (f"{float(info['f_fit']):.4f} MHz, opening brackets' largest residual "
          f"{float(info['resid_ns']) / 1e3:.1f} us" if info["f_fit"] is not None else "-"))


# ---------------------------------------------------------------- identities (data checks)
def identities(seqs, pr, fails):
    I = {n: {"judged": 0, "bad": [], "ctrl": 0, "same": 0, "other": 0} for n in ("I1", "I2")}
    for c, s in seqs:
        pm = s[0]
        m = pm["val"]
        if m is None:
            continue
        cur = m["Current"]
        tests = (("I1", s[1], smc.hwmon_from_mw(cur["CurrentSocketPower"], KERNEL),
                  smc.hwmon_from_mw(m["Average"]["CurrentSocketPower"], KERNEL), "power1_input"),
                 ("I2", s[2], cur["Voltage"][1], cur["Voltage"][0], "in0_input"),
                 ("I2", s[3], cur["Voltage"][0], cur["Voltage"][1], "in1_input"))
        for name, hw, want, ctrl, what in tests:
            if hw["val"] is None:
                continue
            x = I[name]
            if hw["t1"] - pm["t0"] < WITHIN_NS:
                x["judged"] += 1
                if hw["val"] != want:
                    x["bad"].append(f"{c} seq {pm['seq']}: {what} {hw['val']}, expected {want}")
                if hw["val"] != ctrl:
                    x["ctrl"] += 1
            elif hw["val"] == want:
                x["same"] += 1
            else:
                x["other"] += 1
    cls = {}
    for name, x in I.items():
        if x["bad"]:
            cls[name] = "FAIL"
            fails.append(f"{name}: {len(x['bad'])} mismatch(es) within 1 ms: " + "; ".join(x["bad"][:4]))
        elif not x["judged"]:
            cls[name] = "NOT JUDGED (no pair within 1 ms)"
        elif not x["ctrl"]:
            cls[name] = "HOLDS, not discriminating (unproven)"
        else:
            cls[name] = "HOLDS"
        pr(f"{name}: {cls[name]}: {x['judged']} pair(s) within 1 ms, {len(x['bad'])} mismatch(es); "
           f"control fails {x['ctrl']} of them; past 1 ms (reported): same {x['same']}, other {x['other']}")
    return cls


# ---------------------------------------------------------------- the wrap (class)
def wrap(seqs, pr):
    n = {"above": 0, "below": 0, "between": 0, "late": 0}
    late = {"same": 0, "wrap": 0, "other": 0}
    bad = []
    for c, s in seqs:
        gm, p1 = s[4], s[5]
        if gm["val"] is None or p1["val"] is None:
            continue
        v, hw = gm["val"], p1["val"]
        k = smc.classify(v, hw, KERNEL)
        k1 = smc.hwmon_from_mw(v + 65536, KERNEL) == hw
        if not p1["t1"] - gm["t0"] < WITHIN_NS:
            n["late"] += 1
            late[k] += 1
            continue
        if hw >= W_ABOVE_UW:
            n["above"] += 1
            if not (k == "wrap" and k1):
                bad.append(f"{c} seq {gm['seq']}: {hw / 1e6:.3f} W, gpu {v}: {k}, not wrap with k = 1")
        elif hw <= W_BELOW_UW:
            n["below"] += 1
            if k != "same":
                bad.append(f"{c} seq {gm['seq']}: {hw / 1e6:.3f} W, gpu {v}: {k}, not same")
        else:
            n["between"] += 1
    if bad:
        cls = "REFUTED"
    elif not n["above"]:
        cls = "NOT JUDGED"
    else:
        cls = "CONFIRMED"
    pr(f"W: {cls}: judged {n['above']} at 66.000 W or more, {n['below']} at 64.255 W or less; "
       f"not judged: {n['between']} between, {n['late']} past 1 ms {late}"
       + ("; " + "; ".join(bad[:4]) if bad else ""))
    return cls


# ---------------------------------------------------------------- the rails (class)
def rails(pms, under, pr):
    """R-a / R-b on the load cases' pairs under load (under; amendment 2, B4), R-c on every fetch."""
    p1 = {c: [m["Current"]["Power"][1] for m in ms] for c, ms in dict(pms, **under).items()}
    out = {}

    def above(hi, lo, name):
        if hi not in p1 or lo not in p1 or not p1[hi] or not p1[lo]:
            out[name] = "not judged: no load data"
        else:
            ok = min(p1[hi]) > max(p1[lo])
            out[name] = "pass" if ok else "FAIL"
            out[name + " data"] = (f"Power[1] {hi} {min(p1[hi])}..{max(p1[hi])} mW, "
                                   f"{lo} {min(p1[lo])}..{max(p1[lo])} mW")
    above(L2000, L1000, "R-a")
    above(L1000, IDLE, "R-b")
    viol = [(c, m["Current"]["Power"][0], m["Current"]["Power"][1], m["Current"]["CurrentSocketPower"])
            for c, ms in pms.items() for m in ms
            if m["Current"]["Power"][0] + m["Current"]["Power"][1] > m["Current"]["CurrentSocketPower"]]
    out["R-c"] = "FAIL" if viol else "pass"
    out["R-c data"] = (f"{len(viol)} fetch(es) with Power[0] + Power[1] > CurrentSocketPower"
                       + (f", first {viol[0]}" if viol else ""))
    failed = [r for r in ("R-a", "R-b", "R-c") if out[r] == "FAIL"]
    if failed:
        cls = "NOT SANE (" + ", ".join(failed) + ")"
    elif all(out[r] == "pass" for r in ("R-a", "R-b", "R-c")):
        cls = "SANE"
    else:
        cls = "NOT JUDGED (R-c pass; R-a, R-b not judged: no load data)"
    for r in ("R-a", "R-b", "R-c"):
        pr(f"{r}: {out[r]}" + (f" ({out[r + ' data']})" if r + " data" in out else ""))
    pr(f"rails: {cls}")
    out["rails"] = cls
    return out


# ---------------------------------------------------------------- the window (data check, class)
def window_rows(reads):
    rows = []
    for a, b in zip(reads, reads[1:]):
        ma, mb = a["val"], b["val"]
        rows.append({"k": b["i"], "g": b["arg"],
                     "dur": (mb["SampleStopTime"] - mb["SampleStartTime"]) % WRAP32,
                     "G": b["t0"] - a["t0"], "gap": b["t0"] - a["t1"],
                     "dstop": (mb["SampleStopTime"] - ma["SampleStopTime"]) % WRAP32,
                     "cont": (mb["SampleStartTime"] - ma["SampleStopTime"]) % WRAP32,
                     "acc": mb["Accnt"], "m": mb})
    return rows


def stop_check(rows):
    """The reads (index) whose SampleStopTime did not move forward, 5 ms or more after the last."""
    return [r["k"] for r in rows if r["gap"] >= STOP_GAP_NS and not 0 < r["dstop"] < HALF32]


def rel(a, b):
    if b == 0:
        return 0.0 if a == 0 else float("inf")
    return abs(a / b - 1)


def ratio_groups(pairs):
    """Per gap group: (the median dur / G, tol_g = the largest relative deviation from it)."""
    grp = {}
    for g, r in pairs:
        grp.setdefault(g, []).append(r)
    out = {}
    for g, rs in grp.items():
        m = statistics.median(rs)
        out[g] = (m, max(rel(r, m) for r in rs))
    return out


def proportional(rg):
    """The gaps of 5 ms or more whose median dur / G is not within tol_g + tol_50 of the 50 ms one's."""
    m50, t50 = rg[REF_GAP]
    return [g for g in sorted(rg) if g >= PROP_MIN_GAP and rel(rg[g][0], m50) > rg[g][1] + t50]


def window_class(rows):
    dur = {}
    for r in rows:
        dur.setdefault(r["g"], []).append(r["dur"])
    med = {g: statistics.median(v) for g, v in dur.items()}
    rng = {g: (min(v), max(v)) for g, v in dur.items()}
    grows = rng[GROW_HI][0] > rng[GROW_LO][1]
    prop_fail = proportional(ratio_groups((r["g"], r["dur"] / r["G"]) for r in rows))
    ctrl_fail = proportional(ratio_groups((a["g"], a["dur"] / b["G"]) for a, b in zip(rows, rows[1:])))
    fixed = all(rng[h][0] <= med[g] <= rng[h][1] for g in med for h in rng if h != g)
    if grows and not prop_fail:
        cls = "H2" if ctrl_fail else "NOT PROVEN (the H2 rule holds but its shifted-gap control did not fail)"
    elif grows:
        cls = "OTHER (grows)"
    elif fixed:
        cls = "FIXED"
    else:
        cls = "OTHER"
    return cls, {"grows": grows, "prop_fail": prop_fail, "ctrl_fail": ctrl_fail, "fixed": fixed,
                 "med": med, "rng": rng}


def window_report(rows, info, pr):
    rg = ratio_groups((r["g"], r["dur"] / r["G"]) for r in rows)
    for g in sorted(info["med"]):
        grp = [r for r in rows if r["g"] == g]
        pr(f"  gap {g:3d} ms: {len(grp)} reads, dur med {info['med'][g]} range {info['rng'][g][0]}.."
           f"{info['rng'][g][1]}, dur/G med {rg[g][0]:.6g} tol_g {rg[g][1]:.4g}; reported: contiguous "
           f"(cont 0) {sum(r['cont'] == 0 for r in grp)}, Accnt med {statistics.median(r['acc'] for r in grp)}")
    xs, ys = [r["G"] / 1e6 for r in rows], [r["dur"] for r in rows]
    mx, my = statistics.mean(xs), statistics.mean(ys)
    sxx = sum((x - mx) ** 2 for x in xs)
    pr(f"  reported: the window's unit, slope of dur against G: "
       f"{(sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sxx if sxx else float('nan')):.6g} per ms")
    z = [r for r in rows if r["g"] == 0]
    pr(f"  reported: Average at gap 0: {sum(r['m']['Average']['CurrentSocketPower'] == 0 for r in z)} of "
       f"{len(z)} reads with Average.CurrentSocketPower 0")


def mid_report(case, reads, plain, pr):
    rows = window_rows(reads)
    d = sorted(r["dur"] for r in rows)
    lo, hi = plain["rng"].get(REF_GAP, (None, None))
    m = statistics.median(d) if d else None
    pr(f"{case} (reported): {len(rows)} windows over a 50 ms gap with one read in it: dur med {m} "
       f"range {d[0] if d else '-'}..{d[-1] if d else '-'}; the plain 50 ms group {lo}..{hi}, its median "
       f"{plain['med'].get(REF_GAP)}; inside: {lo is not None and m is not None and lo <= m <= hi}; "
       f"SampleStopTime check (reported here): {stop_check(rows) or 'ok'}")


def pairs_report(pms, pr):
    for c, ms in pms.items():
        if not c.startswith("pm-pairs-") or not ms:
            continue
        cur = [m["Current"] for m in ms]
        f = lambda xs: "/".join(f"{x:.4g}" for x in (min(xs), statistics.median(xs), max(xs)))
        for i in (0, 1):
            vi = [x["Voltage"][i] * x["Current"][i] / 1000 / x["Power"][i] for x in cur if x["Power"][i]]
            pr(f"{c} (reported): Voltage[{i}] x Current[{i}] / 1000 over Power[{i}] min/med/max "
               f"{f(vi) if vi else '-'}")
        sh = [x["Power"][1] / x["CurrentSocketPower"] for x in cur if x["CurrentSocketPower"]]
        av = [m["Average"]["CurrentSocketPower"] / m["Current"]["CurrentSocketPower"]
              for m in ms if m["Current"]["CurrentSocketPower"]]
        pr(f"{c} (reported): Power[1] share of the socket {f(sh) if sh else '-'}; Average over Current "
           f"socket {f(av) if av else '-'}; GfxclkFrequency Current {f([x['GfxclkFrequency'] for x in cur])}"
           f", Average {f([m['Average']['GfxclkFrequency'] for m in ms])} MHz; CurrentSocketPower "
           f"against power1_average: not read by pm_sample (no PMS1 kind), not reported")


# ---------------------------------------------------------------- the judgement
def judge(dirs, out=sys.stdout):
    """Returns (exit code, summary)."""
    pr = lambda *a: print(*a, file=out)
    S = {"fails": [], "verdict": None}
    fails = S["fails"]
    try:
        res = {}
        for d in dirs:
            try:
                rows = smuclk_judge.read_results(d)
            except smuclk_judge.InputError as e:
                raise InputError(str(e))
            for c, v in rows.items():
                if c in res:
                    raise InputError(f"case {c} in two runs")
                res[c] = v + (d,)
        for c in RUN10:
            if c not in res:
                raise InputError(f"case {c} not in the runs (section 10, run 10)")
        for c, (st, ex, d) in res.items():
            passed = (st, ex) == ("PASS", "0")
            if not passed and c not in RUN10 + LOADS:
                fails.append(f"case: {c} {st} exit {ex} (a missing file is that failure's)")
            path = os.path.join(d, "tests", f"{c}.dmesg")
            if not os.path.isfile(path):
                if passed:
                    raise InputError(f"{path}: missing (the case passed)")
                if st == "FAIL":
                    fails.append(f"kernel log: {c}: a FAIL row without its .dmesg")
                continue
            with open(path, encoding="utf-8", errors="replace") as f:
                lines = [ln.rstrip() for ln in f.read().splitlines() if ln.strip()]
            want = SET_LINES if c in SET_CASES else 0
            odd = [ln for ln in lines if not ln.endswith(UNSUPPORTED)] if want else lines
            if len(lines) != want or odd:
                fails.append(f"kernel log: {c}: {len(lines)} line(s), expected {want}"
                             + (f" ending '{UNSUPPORTED}'" if want else "")
                             + f"; first: {(odd or lines or [''])[0]!r}")
        recs, reps = {}, {}
        for c in RUN10 + LOADS:
            if c not in res:
                continue
            st, ex, d = res[c]
            if (st, ex) != ("PASS", "0"):
                fails.append(f"case: {c} {st} exit {ex} (a missing file is that failure's)")
                continue
            path = os.path.join(d, "tests", f"{c}.pms")
            if not os.path.isfile(path):
                raise InputError(f"{path}: missing (the case passed)")
            mode, rs = read_pms(path)
            rp = check_shape(path, c, mode, rs)
            decode(c, rs, fails)
            recs[c] = rs
            if rp is not None:
                reps[c] = rp
    except InputError as e:
        pr(f"input error: {e}")
        S["verdict"] = "INPUT ERROR"
        return 3, S
    pr(f"cases: {', '.join(f'{c} {res[c][0]}' for c in RUN10 + LOADS if c in res)}")
    pms = {c: [r["val"] for r in rs if r["kind"] == K_PM and r["val"] is not None] for c, rs in recs.items()}
    pr(f"header and size: {sum(len(v) for v in pms.values())} pm_metrics reads accepted "
       f"(pmfw_version 0x{PMFW:08x})")
    under, S["under"], S["clock"] = {}, {}, {}
    for c, rp in reps.items():
        us, info = load_check(c, rp, fails)
        under[c] = [s[0]["val"] for s in us if s[0]["val"] is not None]
        S["under"][c], S["clock"][c] = (info["under"], info["outside"]), info["clock"]
        load_report(c, info, pr)
    seqs = []                           # every pair of every case (B4: I1 / I2 and W)
    for c, rs in recs.items():
        if c.startswith("pm-pairs-"):
            ps = [r for r in rs if r["kind"] not in (K_LOAD, K_BRACKET)]
            seqs += [(c, ps[i:i + 6]) for i in range(0, len(ps), 6)]
    S.update(identities(seqs, pr, fails))
    rows, win = [], None
    if WIN in recs:
        cnt = {g: sum(r["arg"] == g for r in recs[WIN][1:]) for g in GAPS_MS}
        if any(n != GROUP_READS for n in cnt.values()):
            fails.append(f"window: {len(recs[WIN])} reads, gap groups {cnt}: not {GROUP_READS} reads "
                         f"in each (read 0 in none)")
    if WIN in recs and all(r["val"] is not None for r in recs[WIN]):
        rows = window_rows(recs[WIN])
        stale = stop_check(rows)
        if stale:
            fails.append(f"window: SampleStopTime did not move forward (5 ms or more apart) at "
                         f"read(s) {stale}")
        pr(f"window data check (SampleStopTime): {'FAIL at ' + str(stale) if stale else 'pass'}")
    for f in fails:
        pr(f"FAIL (data) {f}")
    if fails:
        S["verdict"] = "FAIL"
        pr("verdict: FAIL (a data check failed; no class is given)")
        return 1, S
    S["W"] = wrap(seqs, pr)
    S.update(rails(pms, under, pr))
    cls, info = window_class(rows)
    S["window"], S["window_info"] = cls, info
    pr(f"window (H2): {cls}: GROWS {info['grows']}, proportionality fails at {info['prop_fail'] or 'none'}, "
       f"shifted-gap control fails at {info['ctrl_fail'] or 'none'}, FIXED rule {info['fixed']}")
    window_report(rows, info, pr)
    for c in MIDS:
        mid = [r for r in recs[c] if r["kind"] == K_PM]
        mid_report(c, mid, info, pr)
    pairs_report(pms, pr)
    S["verdict"] = "OK"
    pr(f"verdict: every judged part has its class; I1 {S['I1']}, I2 {S['I2']}, W {S['W']}, "
       f"rails {S['rails']}, window {S['window']}")
    return 0, S


# ---------------------------------------------------------------- selftest
T_BASE = 1000000000


def pm_blob(cs=48000, avs=None, v0=800, v1=800, p0=5000, p1=20000, start=0, stop=300, accnt=1,
            pmfw=PMFW, pad=0, ver=0, ip=pmr.MP1_CYAN_SKILLFISH, extra=0):
    """A pm_metrics read: pm_metrics_read.synth() with the fields section 8 uses poked at the
    parser's offsets (offset_of(), OFF_AVERAGE, OFF_WINDOW)."""
    b = bytearray(pmr.synth(extra=extra))
    struct.pack_into(pmr.HEADER_FMT, b, 0, pmr.STRUCTURE_SIZE, pad, ip, pmfw, ver)

    def put(half, name, idx, val):
        struct.pack_into("<I", b, pmr.HEADER_SIZE + half + pmr.offset_of(name) + 4 * idx, val)
    for half, sock in ((0, cs), (pmr.OFF_AVERAGE, cs if avs is None else avs)):
        put(half, "Voltage", 0, v0)
        put(half, "Voltage", 1, v1)
        put(half, "Current", 0, 6000)
        put(half, "Current", 1, 20000)
        put(half, "Power", 0, p0 if half == 0 else 0)     # Average's rails 0: R-a..R-c read Current
        put(half, "Power", 1, p1 if half == 0 else 0)
        put(half, "CurrentSocketPower", 0, sock)
    struct.pack_into("<3I", b, pmr.HEADER_SIZE + pmr.OFF_WINDOW, start % WRAP32, stop % WRAP32, accnt)
    return bytes(b)


def gm_blob(v, hdr=(smc.GM_SIZE, 2, 2)):
    b = bytearray(smc.GM_SIZE)
    struct.pack_into("<HBB", b, 0, *hdr)
    struct.pack_into("<H", b, smc.OFF_SOCKET, v & 0xffff)
    return bytes(b)


def txt(v):
    return f"{v}\n".encode()


def write_pms(path, mode, recs):
    with open(path, "wb") as f:
        f.write(struct.pack(HEAD_FMT, PMS_MAGIC, PMS_VERSION, mode, len(recs)))
        for kind, seq, arg, t0, t1, data in recs:
            f.write(struct.pack(REC_FMT, kind, len(data), seq, arg, t0, t1) + data
                    + b"\0" * ((-len(data)) % 8))


def seq_default(case, i):
    d = {"T": T_BASE + i * 50000000, "cs": 48000 + 13 * i, "avs": None, "v0": 800, "v1": 800,
         "p0": 5000, "p1": 20000 + 5 * i, "gm_true": 64997 + i % 3, "gm_v": None,
         "dt_p1": 400000, "dt_in0": 500000, "dt_in1": 600000, "dt_w": 300000,
         "hw_p1": None, "hw_in0": None, "hw_in1": None, "blob": {}, "gm_hdr": (smc.GM_SIZE, 2, 2),
         "raw_p1": None}
    if case == L1000:
        d.update(cs=70000 + 7 * i, p1=40000 + 5 * i, gm_true=65500 if i % 2 else 64998)
    if case == L2000:
        d.update(cs=80000 + 7 * i, p1=60000 + 5 * i, gm_true=66000 if i % 4 else 65600)
    return d


def pairs_recs(case, n=12, mod=None):
    out = []
    for i in range(n):
        out += pair_seq(case, i, mod)
    return out


def pair_seq(case, i, mod, arg=50, extra=None):
    """One --pairs sequence (six reads); extra: values set before mod (a load case's T, lo, hi)."""
    d = seq_default(case, i)
    d.update(extra or {})
    if mod:
        mod(case, i, d)
    T = d["T"]
    blob = pm_blob(cs=d["cs"], avs=d["avs"], v0=d["v0"], v1=d["v1"], p0=d["p0"], p1=d["p1"], **d["blob"])
    hp = d["hw_p1"] if d["hw_p1"] is not None else smc.hwmon_from_mw(d["cs"], KERNEL)
    h0 = d["hw_in0"] if d["hw_in0"] is not None else d["v1"]
    h1 = d["hw_in1"] if d["hw_in1"] is not None else d["v0"]
    gv = d["gm_v"] if d["gm_v"] is not None else d["gm_true"] & 0xffff
    return [(K_PM, i, arg, T, T + 300000, blob),
            (K_P1, i, arg, T + 300000, T + d["dt_p1"], d["raw_p1"] or txt(hp)),
            (K_IN0, i, arg, T + 400000, T + d["dt_in0"], txt(h0)),
            (K_IN1, i, arg, T + 500000, T + d["dt_in1"], txt(h1)),
            (K_GM, i, arg, T + 700000, T + 800000, gm_blob(gv, d["gm_hdr"])),
            (K_P1, i, arg, T + 800000, T + 700000 + d["dt_w"],
             txt(smc.hwmon_from_mw(d["gm_true"], KERNEL)))]


# A load case's synthetic time line, per repetition r (CPU ns; s_memrealtime r = (t - OFF0) / 10,
# or at L['k'] ns a tick with the opening bracket's read moment on that line, amendment 5):
# a bracket at base_r (r0 read 20 us after t_a, t_b 40 us after: offsets [OFF0 - 20 us, OFF0 +
# 20 us]); the dispatch submitted 0.1 ms later, its first workgroup 50 us after that, each loop
# 'loop' ticks, the starts spread over 'span' ticks; its fence seen 0.1 ms after the last ends; a
# bracket 50 us later (r0 read 30 us after t_a, t_b 40 us after: [OFF0 - 30 us, OFF0 + 10 us], so
# the hull is wider than either). Pairs j 0..4 inside the window, 1 ms after its start and 5 ms
# apart; pair 5 in the tail, 0.5 ms after the window's end.
OFF0 = 500000000
REP_NS = 100000000


def clk_rec(wg, iters, m0, r0, m1, r1, pokes=()):
    w = [0xC1C70A1C, wg, iters, 0, m0 & 0xffffffff, m0 >> 32, r0 & 0xffffffff, r0 >> 32,
         m1 & 0xffffffff, m1 >> 32, r1 & 0xffffffff, r1 >> 32, 0, 0, 0, 0]
    for j, v in pokes:
        w[j] = v
    return struct.pack("<16I", *w)


_DISPATCH = {}


def dispatch_blob(A, f, alt, span, loop, pokes):
    """c0, c1 and 4096 records: workgroup w starts at A + w * span / 4095, runs loop ticks at f MHz
    (alt: (count, f2), the first count workgroups at f2); pokes (w, dword, value), value 'copy'
    copying the field 4 dwords before (m1 = m0, r1 = r0)."""
    key = (A, f, alt, span, loop, pokes)
    if key not in _DISPATCH:
        b = bytearray(struct.pack("<2Q", 1000, 2000))
        pk = {}
        for w, j, v in pokes:
            pk.setdefault(w, []).append((j, v))
        for w in range(4096):
            r0 = A + (w * span) // 4095
            m0 = (5 << 32) + 1000 * w
            fw = alt[1] if alt and w < alt[0] else f
            rec = bytearray(clk_rec(w, 65536, m0, r0, m0 + loop * fw // 100, r0 + loop))
            for j, v in pk.get(w, ()):
                if v == "copy":
                    rec[4 * j:4 * j + 8] = rec[4 * j - 16:4 * j - 8]
                else:
                    struct.pack_into("<I", rec, 4 * j, v)
            b += rec
        _DISPATCH[key] = bytes(b)
    return _DISPATCH[key]


def load_recs(case, mod=None, lmod=None, reps=2):
    """A mode-5 file's records (B5). lmod(case, r, L) changes repetition r's parameters L."""
    P, out, ns = load_point(case), [], 0
    for r in range(reps):
        L = {"f": P + (15 if P == 1000 else 22), "alt": None, "pokes": (), "loop": 200000,
             "span": 2800000, "b0": (20000, 40000, 0), "b1": (30000, 40000, 0), "b0_pokes": (),
             "b1_pokes": (), "npairs": 6, "inside": 5, "k": Fraction(10)}
        if lmod:
            lmod(case, r, L)
        base = T_BASE + r * REP_NS
        # the repetition's clocks (amendment 5): r = (t - tm) / k + (tm - OFF0) / kl, tm the
        # opening bracket's read moment, so its r0 lies on the case's line of kl ns a tick (kl
        # = k unless set: r = (t - OFF0) / k; k = 10 as before)
        kr, tm = L["k"], base + L["b0"][0]
        kl = L.get("kl", kr)
        r_of = lambda t: math.floor(Fraction(t - tm) / kr + Fraction(tm - OFF0) / kl)

        def bracket(ta, read, width, shift, pokes, seq):
            r0 = r_of(ta + read - shift)
            return ((K_BRACKET, seq, r, ta, ta + width, clk_rec(0, 1, 7, r0, 50, r0 + 2, pokes)),
                    (ta - kr * r0, ta + width - kr * r0))
        b0, iv0 = bracket(base, *L["b0"], L["b0_pokes"], 0)
        ts = base + 100000
        A = r_of(ts + 50000)
        tf = ts + 50000 + math.ceil(kr * (L["span"] + L["loop"])) + 100000
        b1, iv1 = bracket(tf + 50000, *L["b1"], L["b1_pokes"], 1)
        lo = math.ceil(kr * (A + L["loop"]) + max(iv0[1], iv1[1]))     # the judge's window, D2
        hi = math.floor(kr * (A + L["span"]) + min(iv0[0], iv1[0]))
        out.append(b0)
        for j in range(L["npairs"]):
            T = lo + 1000000 + j * 5000000 if j < L["inside"] else hi + 500000
            out += pair_seq(case, ns, mod, arg=r, extra={"T": T, "lo": lo, "hi": hi})
            ns += 1
        out.append((K_LOAD, P, r, ts, tf, dispatch_blob(A, L["f"], L["alt"], L["span"], L["loop"],
                                                        tuple(L["pokes"]))))
        out.append(b1)
    return out


def base_mod(case, i, d):
    """The good world's details: each control fails at one judged pair only, a mismatch at
    exactly 1 ms (not judged), R-c met with equality, the wrap's not-judged pairs wrong."""
    if case == IDLE:
        if i == 3:
            d["avs"] = d["cs"] + 700
        if i == 4:
            d["v0"], d["v1"] = 750, 900
        if i == 5:
            d["dt_p1"], d["hw_p1"] = WITHIN_NS, smc.hwmon_from_mw(d["cs"], KERNEL) + 1
        if i == 6:
            d["dt_in0"], d["hw_in0"] = WITHIN_NS, d["v1"] + 1
        if i == 7:
            d["cs"] = d["p0"] + d["p1"]
        if i == 10:
            d["dt_p1"], d["hw_p1"] = 1500000, smc.hwmon_from_mw(d["cs"], KERNEL) - 1
    if case == L1000 and i == 1:
        d["gm_v"] = 1234                    # 65.128 W printed: not judged
    if case == L2000 and i == 2:
        d["dt_w"], d["gm_v"] = WITHIN_NS, 1234  # 66.000 W at exactly 1 ms: reported only


def window_recs(dur_of, off=1000, stop_set=None, blob_mod=None):
    """pm-window-idle: read 0 arg 0, then the gaps cycled; each read 0.3 ms; dur in firmware
    units of 1 us (dur_of(k, g, j, G_us)); windows contiguous unless stop_set[k](prev_stop)."""
    recs, cnt = [], {}
    t1 = prev_t0 = None
    stop = off
    for k in range(WINDOW_READS):
        g = 0 if k == 0 else GAPS_MS[(k - 1) % len(GAPS_MS)]
        t0 = T_BASE if k == 0 else t1 + g * 1000000
        if k == 0:
            dur = 300
        else:
            j = cnt.get(g, 0)
            cnt[g] = j + 1
            dur = dur_of(k, g, j, (t0 - prev_t0) // 1000)
        start = stop
        stop = (start + dur) % WRAP32
        if stop_set and k in stop_set:
            stop = stop_set[k](start) % WRAP32
        kw = dict(start=start, stop=stop, accnt=dur // 1000 + 1)
        if blob_mod and k in blob_mod:
            kw.update(blob_mod[k])
        prev_t0, t1 = t0, t0 + 300000
        recs.append((K_PM, k, g, t0, t1, pm_blob(**kw)))
    return recs


def h2_dur(k, g, j, G):
    if g == 50:
        return round(G * (1.0, 1.01, 0.99)[j % 3])
    if g == 100:
        return round(G * 1.015 * (1.0, 1.01, 0.99)[j % 3])
    return round(G * {0: 2.0, 2: 1.5}.get(g, 1.0))       # gaps 0 and 2 are not in the rule


def mid_recs(kind, line=None):
    recs, t1, stop = [], None, 1000
    for k in range(MID_READS):
        t0 = T_BASE if k == 0 else t1 + MID_GAP_MS * 1000000
        if k:
            recs.append((kind, k, 25, t1 + 25000000, t1 + 25400000,
                         line or (b"GetGfxFrequency 0x000003e8 ret 0\n" if kind == K_FREQ
                                  else b"QueryGfxclk 0x00000000 ret 0\n")))
        dur = 300 if k == 0 else 50300
        start, stop = stop, stop + dur
        recs.append((K_PM, k, 0 if k == 0 else MID_GAP_MS, t0, t0 + 300000,
                     pm_blob(start=start, stop=stop)))
        t1 = t0 + 300000
    return recs


def world_cases(pairs_mod=base_mod, dur_of=h2_dur, loads=LOADS, win=None, mids=None, lmod=None):
    m = lambda c, i, d: pairs_mod(c, i, d)
    cases = {IDLE: (MODE_PAIRS, pairs_recs(IDLE, mod=m)),
             WIN: (MODE_WINDOW, win if win is not None else window_recs(dur_of)),
             "pm-window-freq": (MODE_MID, (mids or {}).get("pm-window-freq") or mid_recs(K_FREQ)),
             "pm-window-query": (MODE_MID, (mids or {}).get("pm-window-query") or mid_recs(K_QUERY))}
    for c in loads:
        cases[c] = (MODE_LOAD, load_recs(c, mod=m, lmod=lmod))
    return cases


def set_dmesg(n=SET_LINES, text=UNSUPPORTED):
    return "".join(f"[2.{i:06d}] amdgpu 0000:01:00.0: {text}\n" for i in range(n))


def write_runs(root, cases, status=None, nofile=(), split=True, dup=False, dmesg=None, nodmesg=()):
    """Run 10 in root/r10 (with dbg-mount, dbg-umount), run 11 (the load cases, with set-2000 and
    set-1000) in root/r11 (split) or all in root/r10. Every case leaves its .dmesg (dmesg: case ->
    text; default set-*: the 9 expected lines, the rest empty) unless SKIP or in nodmesg."""
    status, dmesg = status or {}, dmesg or {}
    dirs = {}
    names = list(cases) + ["dbg-mount", "dbg-umount"] + (list(SET_CASES) if any(c in LOADS for c in cases) else [])
    for c in names:
        d = os.path.join(root, "r11" if split and (c in LOADS or c in SET_CASES) else "r10")
        dirs.setdefault(d, []).append(c)
        if dup and c == IDLE:
            dirs.setdefault(os.path.join(root, "r11"), []).append(c)
    for d, cs in dirs.items():
        os.makedirs(os.path.join(d, "tests"), exist_ok=True)
        with open(os.path.join(d, "results.tsv"), "w", newline="") as f:
            for c in cs:
                st, ex = status.get(c, ("PASS", "0"))
                f.write(f"{c}\tgfx-ok\t{st}\t{ex}\t1.0\t\t\tcmd\n")
        for c in cs:
            if status.get(c, ("PASS",))[0] == "SKIP":
                continue
            if c not in nodmesg:
                with open(os.path.join(d, "tests", f"{c}.dmesg"), "w") as f:
                    f.write(dmesg.get(c, set_dmesg() if c in SET_CASES else ""))
            if c in cases and c not in nofile:
                write_pms(os.path.join(d, "tests", f"{c}.pms"), *cases[c])
    return sorted(dirs)


def mod_with(*fns):
    def f(case, i, d):
        base_mod(case, i, d)
        for fn in fns:
            fn(case, i, d)
    return f


def at(case, i, **kw):
    def f(c, j, d):
        if c == case and j == i:
            for key, v in kw.items():
                d[key] = v(d) if callable(v) else v
    return f


def everywhere(**kw):
    def f(c, j, d):
        for key, v in kw.items():
            d[key] = v(d) if callable(v) else v
    return f


def rep_at(case, r, **kw):
    """lmod: repetition r of case (r None: every repetition) with L's keys set."""
    def f(c, k, L):
        if c == case and r in (None, k):
            L.update(kw)
    return f


def lmods(*fns):
    def f(c, k, L):
        for fn in fns:
            fn(c, k, L)
    return f


def load_edit(case, fn):
    """A world whose load case's mode-5 records are edited by fn (a shape test)."""
    return lambda: dict(world_cases(), **{case: (MODE_LOAD, fn(load_recs(case, mod=base_mod)))})


def selftest():
    ok_n, bad_n = 0, 0
    G = GAPS_MS

    def world(name, want_exit, want=None, fail_has=None, **kw):
        nonlocal ok_n, bad_n
        with tempfile.TemporaryDirectory(prefix="pm_judge_") as root:
            mk = kw.pop("make", None)
            cases = mk() if mk else world_cases(**{k: kw.pop(k) for k in list(kw)
                                                   if k in ("pairs_mod", "dur_of", "loads", "win", "mids",
                                                            "lmod")})
            dirs = write_runs(root, cases, **kw)
            buf = io.StringIO()
            try:
                code, S = judge(dirs, buf)
            except Exception as e:      # a judge that crashes is a failing selftest, not a pass
                code, S = f"crash {type(e).__name__}: {e}", {}
        got = {k: S.get(k) for k in (want or {})}
        bad = code != want_exit or got != (want or {})
        if fail_has and not any(fail_has in f for f in S.get("fails", [])):
            bad = True
        if bad:
            bad_n += 1
            print(f"BAD {name}: exit {code} (want {want_exit}), {got} (want {want}), "
                  f"fails {S.get('fails')} (want one with {fail_has!r})")
        else:
            ok_n += 1
            print(f"ok {name}: exit {code}" + (f", {got}" if got else "")
                  + (f", fail '{fail_has}'" if fail_has else ""))

    good = {"I1": "HOLDS", "I2": "HOLDS", "W": "CONFIRMED", "R-a": "pass", "R-b": "pass",
            "R-c": "pass", "rails": "SANE", "window": "H2", "verdict": "OK",
            "under": {L1000: (10, 2), L2000: (10, 2)}}
    world("good: both runs, every part judged", 0, good)
    world("good, one run directory", 0, good, split=False)

    # identities
    world("I1 off by one within 1 ms", 1, {"I1": "FAIL"}, "I1:",
          pairs_mod=mod_with(at(IDLE, 2, hw_p1=lambda d: smc.hwmon_from_mw(d["cs"], KERNEL) + 1)))
    world("I1 off by one within 1 ms under load", 1, {"I1": "FAIL"}, "I1:",
          pairs_mod=mod_with(at(L2000, 3, hw_p1=lambda d: smc.hwmon_from_mw(d["cs"], KERNEL) - 1)))
    world("I2 in0 off by one", 1, {"I2": "FAIL"}, "I2:",
          pairs_mod=mod_with(at(IDLE, 2, hw_in0=lambda d: d["v1"] + 1)))
    world("I2 in1 off by one", 1, {"I2": "FAIL"}, "I2:",
          pairs_mod=mod_with(at(IDLE, 2, hw_in1=lambda d: d["v0"] - 1)))
    world("I1 a mismatch 1 us inside 1 ms", 1, {"I1": "FAIL"}, "I1:",
          pairs_mod=mod_with(at(IDLE, 5, dt_p1=WITHIN_NS - 1)))
    world("I1 control not discriminating (Average = Current everywhere)", 0,
          {"I1": "HOLDS, not discriminating (unproven)", "I2": "HOLDS", "verdict": "OK"},
          pairs_mod=mod_with(everywhere(avs=None)))
    world("I1 control fails only past 1 ms: unproven", 0, {"I1": "HOLDS, not discriminating (unproven)"},
          pairs_mod=mod_with(everywhere(avs=None), at(IDLE, 5, avs=lambda d: d["cs"] + 700)))
    world("I2 control not discriminating (Voltage[0] = Voltage[1] everywhere)", 0,
          {"I1": "HOLDS", "I2": "HOLDS, not discriminating (unproven)"},
          pairs_mod=mod_with(at(IDLE, 4, v0=800, v1=800)))
    world("I2 control fails only past 1 ms: unproven", 0, {"I2": "HOLDS, not discriminating (unproven)"},
          pairs_mod=mod_with(at(IDLE, 4, v0=800, v1=800),
                             at(IDLE, 8, v0=750, v1=900, dt_in0=WITHIN_NS, dt_in1=WITHIN_NS)))
    world("I2 control through in1 only", 0, {"I2": "HOLDS"},
          pairs_mod=mod_with(at(IDLE, 4, dt_in0=WITHIN_NS)))
    world("I2 control through in0 only", 0, {"I2": "HOLDS"},
          pairs_mod=mod_with(at(IDLE, 4, dt_in1=WITHIN_NS)))
    world("identities: no pair within 1 ms", 0, {"I1": "NOT JUDGED (no pair within 1 ms)",
                                                 "I2": "NOT JUDGED (no pair within 1 ms)"},
          pairs_mod=mod_with(everywhere(dt_p1=2000000, dt_in0=2000000, dt_in1=2000000)))

    # the wrap
    world("W REFUTED: a 66.000 W pair other", 0, {"W": "REFUTED", "I1": "HOLDS"},
          pairs_mod=mod_with(at(L2000, 5, gm_v=1234)))
    world("W REFUTED: a 64.255 W pair other", 0, {"W": "REFUTED"},
          pairs_mod=mod_with(at(IDLE, 0, gm_v=1234)))
    world("W REFUTED: a 131.5 W pair wrap with k = 2", 0, {"W": "REFUTED"},
          pairs_mod=mod_with(at(L2000, 5, gm_true=131500)))
    world("W NOT JUDGED: no load (64.255 W pairs only)", 0,
          {"W": "NOT JUDGED", "R-a": "not judged: no load data", "R-b": "not judged: no load data",
           "R-c": "pass", "rails": "NOT JUDGED (R-c pass; R-a, R-b not judged: no load data)",
           "verdict": "OK"}, loads=())
    world("W NOT JUDGED: 65.128 W pairs (the not-judged band) only above 64.255", 0, {"W": "NOT JUDGED"},
          loads=(L1000,), pairs_mod=mod_with(at(L1000, 3, gm_v=4321)))
    world("W REFUTED before NOT JUDGED (no load, a 64.255 W pair other)", 0, {"W": "REFUTED"},
          loads=(), pairs_mod=mod_with(at(IDLE, 0, gm_v=1234)))
    world("W: 65.153 W true above 65.535 W, wrap, not judged", 0, {"W": "CONFIRMED"},
          pairs_mod=mod_with(at(L2000, 4, gm_true=65600)))

    # the rails
    world("R-a fails: load 2000 min = load 1000 max (under load)", 0,
          {"R-a": "FAIL", "R-b": "pass", "rails": "NOT SANE (R-a)"},
          pairs_mod=mod_with(at(L2000, 0, p1=40050)))
    world("R-b fails: load 1000 min = idle max", 0, {"R-a": "pass", "R-b": "FAIL", "rails": "NOT SANE (R-b)"},
          pairs_mod=mod_with(at(L1000, 0, p1=20055)))
    world("R-c fails in a pairs fetch", 0, {"R-c": "FAIL", "rails": "NOT SANE (R-c)"},
          pairs_mod=mod_with(at(IDLE, 7, cs=lambda d: d["p0"] + d["p1"] - 1)))
    world("R-c fails in a window fetch", 0, {"R-c": "FAIL", "rails": "NOT SANE (R-c)"},
          win=window_recs(h2_dur, blob_mod={9: {"cs": 25000, "p0": 5000, "p1": 20001}}))
    world("R-c fails in the Average half only: still pass (Current is judged)", 0, {"R-c": "pass"},
          pairs_mod=mod_with(at(IDLE, 9, avs=lambda d: 100)))
    world("R-a not judged without load 1000; R-b not judged", 0,
          {"R-a": "not judged: no load data", "R-b": "not judged: no load data"}, loads=(L2000,))
    world("R-a not judged without load 2000; R-b judged", 0,
          {"R-a": "not judged: no load data", "R-b": "pass",
           "rails": "NOT JUDGED (R-c pass; R-a, R-b not judged: no load data)"}, loads=(L1000,))

    # the load cases (amendment 2, B2-B5): pairs 5 and 11 of each are in the tail, outside
    U = {L1000: (10, 2), L2000: (10, 2)}
    world("load: R-a ignores an outside pair (load 2000's at 30 W)", 0,
          {"R-a": "pass", "rails": "SANE", "under": U}, pairs_mod=mod_with(at(L2000, 5, p1=30000)))
    world("load: R-a ignores an outside pair (load 1000's at 99.999 W)", 0,
          {"R-a": "pass", "R-b": "pass", "under": U}, pairs_mod=mod_with(at(L1000, 11, p1=99999)))
    world("load: R-b ignores an outside pair (load 1000's at 0.1 W)", 0,
          {"R-b": "pass", "under": U}, pairs_mod=mod_with(at(L1000, 5, p1=100)))
    world("load: R-a fails on an inside pair of repetition 1", 0, {"R-a": "FAIL"},
          pairs_mod=mod_with(at(L2000, 9, p1=30000)))
    world("load: R-c fails on an outside pair", 0, {"R-c": "FAIL", "rails": "NOT SANE (R-c)"},
          pairs_mod=mod_with(at(L2000, 11, cs=lambda d: d["p0"] + d["p1"] - 1)))
    world("load: I1 fails on an outside pair", 1, {"I1": "FAIL"}, "I1:",
          pairs_mod=mod_with(at(L1000, 5, hw_p1=lambda d: smc.hwmon_from_mw(d["cs"], KERNEL) + 1)))
    world("load: a pair starting at the window's start is under load", 0,
          {"under": {L1000: (10, 2), L2000: (10, 2)}}, pairs_mod=mod_with(at(L1000, 0, T=lambda d: d["lo"])))
    world("load: a pair starting 1 ns before the window is outside", 0,
          {"under": {L1000: (9, 3), L2000: (10, 2)}}, pairs_mod=mod_with(at(L1000, 0, T=lambda d: d["lo"] - 1)))
    world("load: a pair ending at the window's end is under load", 0,
          {"under": {L1000: (10, 2), L2000: (10, 2)}},
          pairs_mod=mod_with(at(L2000, 7, T=lambda d: d["hi"] - 700000 - d["dt_w"])))
    world("load: a pair ending 1 ns after the window is outside", 0,
          {"under": {L1000: (10, 2), L2000: (9, 3)}},
          pairs_mod=mod_with(at(L2000, 7, T=lambda d: d["hi"] - 700000 - d["dt_w"] + 1)))
    world("load: repetition 1 with no pair under load", 1, {"verdict": "FAIL"},
          "load: pm-pairs-load-2000 repetition 1: no pair", lmod=rep_at(L2000, 1, inside=0))
    world("load: repetition 0 with no pair at all", 1, {"verdict": "FAIL"},
          "load: pm-pairs-load-1000 repetition 0: no pair", lmod=rep_at(L1000, 0, npairs=0))
    world("load: an empty window (max r0 = min r1)", 1, {"verdict": "FAIL"},
          "load: pm-pairs-load-1000 repetition 1: no pair", lmod=rep_at(L1000, 1, span=200000))
    world("bracket: t_a = t_b", 1, {"verdict": "FAIL"}, "bracket: pm-pairs-load-1000 repetition 0 seq 0",
          lmod=rep_at(L1000, 0, b0=(0, 0, 0)))
    world("bracket: offset intervals 10 ns apart (below)", 1, {"verdict": "FAIL"},
          "bracket: pm-pairs-load-2000 repetition 1:", lmod=rep_at(L2000, 1, b1=(30000, 40000, -30010)))
    world("bracket: offset intervals touching (below; accepted)", 0, {"verdict": "OK", "under": U},
          lmod=rep_at(L2000, 1, b1=(30000, 40000, -30000)))
    world("bracket: offset intervals 10 ns apart (above)", 1, {"verdict": "FAIL"},
          "bracket: pm-pairs-load-1000 repetition 0:", lmod=rep_at(L1000, 0, b1=(30000, 40000, 50010)))
    world("bracket: offset intervals touching (above; accepted)", 0, {"verdict": "OK", "under": U},
          lmod=rep_at(L1000, 0, b1=(30000, 40000, 50000)))

    # amendment 5 (D6): the rate fitted from the opening brackets
    def b3_fixed(name, lmod, want_fail):
        """B3 as amendment 2 wrote it (10 ns a tick, not fitted) on pm-pairs-load-1000's records:
        want_fail True when it must report a non-overlap."""
        nonlocal ok_n, bad_n
        recs = [{"i": i, "kind": kd, "seq": sq, "arg": ag, "t0": t0, "t1": t1, "data": dt, "val": None}
                for i, (kd, sq, ag, t0, t1, dt) in enumerate(load_recs(L1000, mod=base_mod, lmod=lmod))]
        fails = []
        decode(L1000, recs, fails)
        load_check(L1000, load_reps(L1000, MODE_LOAD, recs), fails, rate=Fraction(RT_NS))
        got = any("do not overlap" in f for f in fails)
        if got != want_fail or any("do not overlap" not in f for f in fails):
            bad_n += 1
            print(f"BAD {name}: fails {fails} (want a non-overlap: {want_fail})")
        else:
            ok_n += 1
            print(f"ok {name}: B3 at 10 ns a tick " + ("fails" if got else "passes"))
    K9981 = Fraction(100000, 9981)      # 99.81 MHz, run 11's ratio (results-runs-1-10-11.md)
    K_OFF = Fraction(10) * Fraction(1004, 1000)                 # a rate 4000 ppm off 10 ns a tick
    every = lmods(rep_at(L1000, None, k=K9981), rep_at(L2000, None, k=K9981))
    world("rate: every repetition at 99.81 MHz (D2 accepts)", 0, {"verdict": "OK", "under": U}, lmod=every)
    b3_fixed("rate: every repetition at 99.81 MHz, B3 at 10 ns a tick (its control)", every, True)
    b3_fixed("rate: 100.000 MHz, B3 at 10 ns a tick (accepted)", None, False)
    world("rate: a broken line (repetition 1 at 4000 ppm off, opening on the line)", 1, {"verdict": "FAIL"},
          "bracket: pm-pairs-load-2000 repetition 1:", lmod=rep_at(L2000, 1, k=K_OFF, kl=Fraction(10)))
    world("rate: a broken line the other way (repetition 1 at -4000 ppm)", 1, {"verdict": "FAIL"},
          "bracket: pm-pairs-load-1000 repetition 1:", lmod=rep_at(L1000, 1, k=Fraction(10) * Fraction(996, 1000), kl=Fraction(10)))
    world("rate: one repetition (no slope)", 1, {"verdict": "FAIL"},
          "rate: pm-pairs-load-1000: 1 opening bracket", make=load_edit(L1000, lambda r: r[:39]))
    world("rate: the opening r0 not increasing", 1, {"verdict": "FAIL"},
          "rate: pm-pairs-load-2000: the opening brackets' r0 not strictly",
          lmod=rep_at(L2000, 1, b0=(20000, 40000, REP_NS + 1000000)))
    world("rate: the opening r0 equal", 1, {"verdict": "FAIL"},
          "rate: pm-pairs-load-1000: the opening brackets' r0 not strictly",
          lmod=rep_at(L1000, 1, b0=(20000, 40000, REP_NS)))
    world("rate: touching with unequal opening widths (the line through midpoints; accepted)", 0,
          {"verdict": "OK", "under": U},
          lmod=lmods(rep_at(L1000, 0, b0=(10000, 20000, 0), b1=(30000, 40000, 40000))))
    world("rate: 99.81 MHz, a pair ending 1 us before the window's end is under", 0,
          {"verdict": "OK", "under": U}, lmod=every,
          pairs_mod=mod_with(at(L2000, 7, T=lambda d: d["hi"] - 700000 - d["dt_w"] - 1000)))
    world("clock point: load 1000 at 1200 MHz (nearest 1250)", 1, {"verdict": "FAIL"},
          "clock point: pm-pairs-load-1000", lmod=rep_at(L1000, None, f=1200))
    world("clock point: load 1000 at 1124 MHz (accepted)", 0, {"verdict": "OK"},
          lmod=rep_at(L1000, None, f=1124))
    world("clock point: load 1000 at 1125 MHz (a tie: not nearest)", 1, {"verdict": "FAIL"},
          "clock point: pm-pairs-load-1000", lmod=rep_at(L1000, None, f=1125))
    world("clock point: load 2000 at 1876 MHz (accepted)", 0, {"verdict": "OK"},
          lmod=rep_at(L2000, None, f=1876))
    world("clock point: load 2000 at 1874 MHz (nearest 1750)", 1, {"verdict": "FAIL"},
          "clock point: pm-pairs-load-2000", lmod=rep_at(L2000, None, f=1874))
    world("clock point: the median, one workgroup at 1 THz (accepted)", 0, {"verdict": "OK"},
          lmod=rep_at(L1000, None, alt=(1, 10 ** 6)))
    world("clock point: over every dispatch (1015, then 1300 MHz)", 1, {"verdict": "FAIL"},
          "clock point: pm-pairs-load-1000", lmod=rep_at(L1000, 1, f=1300))

    # S7's offset points (research/bc250-power-characterization.md 5.1): a load case named P + k is
    # checked against P; read through the PMS1 file, load_reps, decode and load_check directly (the
    # judge's run 11 cases are 1000 and 2000 only)
    def offset_point(case, f, want_fail):
        nonlocal ok_n, bad_n
        fails = []
        with tempfile.TemporaryDirectory(prefix="pm_judge_") as root:
            p = os.path.join(root, "x.pms")
            write_pms(p, MODE_LOAD, load_recs(case, mod=base_mod, lmod=rep_at(case, None, f=f)))
            mode, recs = read_pms(p)
        try:
            reps = load_reps(case, mode, recs)
            decode(case, recs, fails)
            load_check(case, reps, fails)
        except Exception as e:          # a crash is a failing selftest
            fails.append(f"crash {type(e).__name__}: {e}")
        clk = [x for x in fails if x.startswith(f"clock point: {case}:")]
        good_ = bool(clk) == want_fail and len(clk) == len(fails)     # no other fail
        ok_n += good_
        bad_n += not good_
        print(f"{'ok' if good_ else 'BAD'} offset point: {case} at {f} MHz: fails {fails} "
              f"(want {'a clock point fail' if want_fail else 'none'})")
    for case, f, want_fail in (("pm-pairs-load-1003", 1003, False), ("pm-pairs-load-1003", 1001, False),
                               ("pm-pairs-load-1003", 1124, False), ("pm-pairs-load-1003", 1125, True),
                               ("pm-pairs-load-1504", 1376, False), ("pm-pairs-load-1504", 1374, True),
                               ("pm-pairs-load-1504", 1624, False), ("pm-pairs-load-1504", 1626, True),
                               ("pm-pairs-load-1995", 1997, False), ("pm-pairs-load-1995", 1876, False),
                               ("pm-pairs-load-1995", 1874, True)):
        offset_point(case, f, want_fail)
    for case, want in (("pm-pairs-load-1003", 1003), ("pm-pairs-load-1995", 1995), ("pm-pairs-load-1001", None),
                       ("pm-pairs-load-1500", 1500), ("pm-pairs-load-2003", None)):
        try:
            got = load_point(case)
        except InputError:
            got = None
        good_ = got == want
        ok_n += good_
        bad_n += not good_
        print(f"{'ok' if good_ else 'BAD'} load_point({case}): {got} (want {want}; None: an input error)")

    world("load records: a bad magic", 1, {"verdict": "FAIL"}, "load records: pm-pairs-load-1000",
          lmod=rep_at(L1000, 1, pokes=((100, 0, 0xC1C70A1D),)))
    world("load records: a record not its workgroup's", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L1000, 0, pokes=((100, 1, 101),)))
    world("load records: iters 65535", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L2000, 0, pokes=((7, 2, 65535),)))
    world("load records: pad dword 3", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L2000, 0, pokes=((4095, 3, 1),)))
    world("load records: pad dword 15", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L2000, 0, pokes=((4095, 15, 1),)))
    world("load records: m1 = m0", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L1000, 0, pokes=((5, 8, "copy"),)))
    world("load records: r1 = r0", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L1000, 0, pokes=((5, 10, "copy"),)))
    world("load records: a bracket's magic", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L1000, 1, b1_pokes=((0, 0),)))
    world("load records: a bracket with iters 65536", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L2000, 0, b0_pokes=((2, 65536),)))
    world("load records: a bracket's workgroup 1", 1, {"verdict": "FAIL"}, "load records:",
          lmod=rep_at(L2000, 0, b0_pokes=((1, 1),)))
    world("input: a load case's file in mode 2 (the plain pairs)", 3, {"verdict": "INPUT ERROR"},
          make=lambda: dict(world_cases(), **{L1000: (MODE_PAIRS, pairs_recs(L1000))}))
    world("input: a load case's mode-5 records in mode 2", 3, {"verdict": "INPUT ERROR"},
          make=lambda: dict(world_cases(), **{L1000: (MODE_PAIRS, load_recs(L1000, mod=base_mod))}))
    world("input: pm-pairs-idle in mode 5", 3, {"verdict": "INPUT ERROR"},
          make=lambda: dict(world_cases(), **{IDLE: (MODE_LOAD, pairs_recs(IDLE))}))
    world("input: the dispatch's seq not P (2000 in load 1000)", 3, {"verdict": "INPUT ERROR"},
          make=load_edit(L1000, lambda rs: [r if i != 37 else r[:1] + (2000,) + r[2:] for i, r in enumerate(rs)]))
    world("input: the closing bracket's seq 0", 3, {"verdict": "INPUT ERROR"},
          make=load_edit(L2000, lambda rs: rs[:-1] + [rs[-1][:1] + (0,) + rs[-1][2:]]))
    world("input: the closing bracket missing", 3, {"verdict": "INPUT ERROR"},
          make=load_edit(L2000, lambda rs: rs[:-1]))
    world("input: a pair's arg not its repetition", 3, {"verdict": "INPUT ERROR"},
          make=load_edit(L1000, lambda rs: [r if i != 41 else r[:2] + (0,) + r[3:] for i, r in enumerate(rs)]))
    world("input: the pairs' seq restarting in repetition 1", 3, {"verdict": "INPUT ERROR"},
          make=load_edit(L1000, lambda rs: [r if not 40 <= i < 76 else r[:1] + (r[1] - 6,) + r[2:]
                                            for i, r in enumerate(rs)]))
    world("input: the dispatch one record short", 3, {"verdict": "INPUT ERROR"},
          make=load_edit(L1000, lambda rs: [r if i != 37 else r[:5] + (r[5][:-64],) for i, r in enumerate(rs)]))
    world("input: the dispatch's arg not its repetition", 3, {"verdict": "INPUT ERROR"},
          make=load_edit(L2000, lambda rs: [r if i != 76 else r[:2] + (0,) + r[3:] for i, r in enumerate(rs)]))

    # the window
    world("window: SampleStopTime wraps across 2^32 (accepted)", 0, {"window": "H2", "verdict": "OK"},
          win=window_recs(h2_dur, off=WRAP32 - 2000000))
    world("window OTHER (grows): the 100 ms median 1.5 % off, its tol_g 0", 0, {"window": "OTHER (grows)"},
          dur_of=lambda k, g, j, Gu: round(Gu * 1.015) if g == 100 else h2_dur(k, g, j, Gu))
    world("window OTHER (grows): the 5 ms median 3 % off", 0, {"window": "OTHER (grows)"},
          dur_of=lambda k, g, j, Gu: round(Gu * 1.03) if g == 5 else h2_dur(k, g, j, Gu))
    world("window OTHER (grows): the 10 ms median 3 % off", 0, {"window": "OTHER (grows)"},
          dur_of=lambda k, g, j, Gu: round(Gu * 1.03) if g == 10 else h2_dur(k, g, j, Gu))
    world("window OTHER (grows): the 20 ms median 3 % off", 0, {"window": "OTHER (grows)"},
          dur_of=lambda k, g, j, Gu: round(Gu * 1.03) if g == 20 else h2_dur(k, g, j, Gu))
    world("window H2: a skewed 50 ms group (its median, not its mean)", 0, {"window": "H2"},
          dur_of=lambda k, g, j, Gu: (round(Gu * (1.32 if j == 0 else 1.0)) if g == 50 else
                                      round(Gu * 0.69) if g == 100 else round(Gu)))
    world("window FIXED: med_100 at the others' max", 0, {"window": "FIXED"},
          dur_of=lambda k, g, j, Gu: (1000 if j else 1020) if g == 100 else (990, 1000, 1010)[k % 3])
    world("window OTHER: the review's case (100 ms 1..200 median 150, 2 ms 2..3)", 0, {"window": "OTHER"},
          dur_of=lambda k, g, j, Gu: ((1, 200) + (150,) * 20)[j] if g == 100 else 2 + j % 2)
    world("window: the shifted-gap control passes, H2 withheld", 0,
          {"window": "NOT PROVEN (the H2 rule holds but its shifted-gap control did not fail)"},
          dur_of=lambda k, g, j, Gu: round(Gu * 1000) if (g, j) == (50, 0) else h2_dur(k, g, j, Gu))
    world("window: GROWS fails at max range_2 = min range_100", 0, {"window": "OTHER"},
          dur_of=lambda k, g, j, Gu: 100786 if (g, j) == (2, 0) else h2_dur(k, g, j, Gu))
    world("window data: SampleStopTime stale 5 ms after the last", 1, {"verdict": "FAIL"}, "window:",
          win=window_recs(h2_dur, stop_set={3: lambda s: s}))
    world("window data: SampleStopTime stale 20 ms after the last", 1, {"verdict": "FAIL"}, "window:",
          win=window_recs(h2_dur, stop_set={5: lambda s: s}))
    world("window data: SampleStopTime backwards", 1, {"verdict": "FAIL"}, "window:",
          win=window_recs(h2_dur, stop_set={4: lambda s: s - 5}))
    world("window data: SampleStopTime 2^31 ahead", 1, {"verdict": "FAIL"}, "window:",
          win=window_recs(h2_dur, stop_set={5: lambda s: s + HALF32}))
    world("window data: SampleStopTime 2^31 - 1 ahead (accepted)", 0, {"verdict": "OK"},
          win=window_recs(h2_dur, stop_set={6: lambda s: s + HALF32 - 1}))
    world("window data: stale 2 ms after the last (not checked)", 0, {"verdict": "OK"},
          win=window_recs(h2_dur, stop_set={2: lambda s: s}))

    # header and size, the other reads' formats
    world("header: pmfw_version 0x00580601", 1, {"verdict": "FAIL"}, "header:",
          win=window_recs(h2_dur, blob_mod={7: {"pmfw": 0x00580601}}))
    world("header: pmfw_version in a mid-read case", 1, {"verdict": "FAIL"}, "header:",
          mids={"pm-window-freq": [r if r[1] != 3 or r[0] != K_PM else
                                   r[:5] + (pm_blob(pmfw=0x00590600),) for r in mid_recs(K_FREQ)]})
    world("header: pad 1", 1, {"verdict": "FAIL"}, "header:",
          pairs_mod=mod_with(at(L1000, 2, blob={"pad": 1})))
    world("header: pmmetrics_version 1", 1, {"verdict": "FAIL"}, "header:",
          pairs_mod=mod_with(at(IDLE, 2, blob={"ver": 1})))
    world("header: refused by parse() (bytes past structure_size)", 1, {"verdict": "FAIL"}, "header:",
          pairs_mod=mod_with(at(IDLE, 2, blob={"extra": 4})))
    world("header: refused by parse() (MP1 13.0.6)", 1, {"verdict": "FAIL"}, "header:",
          pairs_mod=mod_with(at(IDLE, 2, blob={"ip": (13 << 24) | (6 << 8)})))
    world("hwmon: power1_input not an integer line", 1, {"verdict": "FAIL"}, "hwmon:",
          pairs_mod=mod_with(at(IDLE, 2, raw_p1=b"48.026\n")))
    world("gpu_metrics: not v2.2", 1, {"verdict": "FAIL"}, "gpu_metrics:",
          pairs_mod=mod_with(at(IDLE, 2, gm_hdr=(smc.GM_SIZE, 2, 1))))
    world("mid-read: ret -5", 1, {"verdict": "FAIL"}, "mid-read:",
          mids={"pm-window-freq": mid_recs(K_FREQ, b"GetGfxFrequency 0x00000000 ret -5\n")})
    world("mid-read: the other file's format", 1, {"verdict": "FAIL"}, "mid-read:",
          mids={"pm-window-query": mid_recs(K_QUERY, b"GetGfxFrequency 0x000003e8 ret 0\n")})

    # the runner's shapes and input errors
    world("SKIP shape: pm-window-idle FAIL, the rest SKIP, no files", 1, {"verdict": "FAIL"}, "case:",
          status={WIN: ("FAIL", "1"), "pm-window-freq": ("SKIP", "-"), "pm-window-query": ("SKIP", "-")},
          nofile=(WIN,), nodmesg=(WIN,))
    world("kernel log: an SMU line in pm-window-idle's", 1, {"verdict": "FAIL"}, "kernel log: pm-window-idle",
          dmesg={WIN: "[3.000001] amdgpu 0000:01:00.0: amdgpu: SMU: I'm not done with your previous command\n"})
    world("kernel log: set-2000 with 10 lines", 1, {"verdict": "FAIL"}, "kernel log: set-2000",
          dmesg={"set-2000": set_dmesg(10)})
    world("kernel log: set-1000 with 8 lines", 1, {"verdict": "FAIL"}, "kernel log: set-1000",
          dmesg={"set-1000": set_dmesg(8)})
    world("kernel log: set-1000 with 9 lines, one another line", 1, {"verdict": "FAIL"}, "kernel log: set-1000",
          dmesg={"set-1000": set_dmesg(8) + "[2.9] amdgpu 0000:01:00.0: amdgpu: SMU is resuming\n"})
    world("kernel log: dbg-mount with an Unsupported line", 1, {"verdict": "FAIL"}, "kernel log: dbg-mount",
          dmesg={"dbg-mount": set_dmesg(1)})
    world("kernel log: blank lines only (clean)", 0, {"verdict": "OK"}, dmesg={"pm-window-freq": "\n\n"})
    world("kernel log: a FAIL row (set-2000) without .dmesg", 1, {"verdict": "FAIL"}, "kernel log: set-2000",
          status={"set-2000": ("FAIL", "1"), L2000: ("SKIP", "-"), "set-1000": ("SKIP", "-")},
          nodmesg=("set-2000",))
    world("SKIP shape: set-1000 SKIP, no files", 1, {"verdict": "FAIL"}, "case: set-1000",
          status={"set-1000": ("SKIP", "-")})
    world("input: a passing case's .dmesg missing", 3, {"verdict": "INPUT ERROR"}, nodmesg=("dbg-umount",))
    world("SKIP shape: run 11's pm-pairs-load-2000 SKIP", 1, {"verdict": "FAIL"}, "case:",
          status={L2000: ("SKIP", "-")})
    world("input: a passing case's file missing", 3, {"verdict": "INPUT ERROR"}, nofile=(WIN,))
    world("input: a run-10 case not in the runs", 3, {"verdict": "INPUT ERROR"},
          make=lambda: {c: v for c, v in world_cases().items() if c != "pm-window-query"})
    world("input: a case in two runs", 3, {"verdict": "INPUT ERROR"}, dup=True)
    world("window data: 112 reads (the 100 ms group 15)", 1, {"verdict": "FAIL"}, "window: 112 reads",
          win=window_recs(h2_dur)[:112])
    world("window data: 113 reads, one 100 ms read with arg 50", 1, {"verdict": "FAIL"}, "window: 113 reads",
          win=window_recs(h2_dur)[:112] + [window_recs(h2_dur)[112][:2] + (50,) + window_recs(h2_dur)[112][3:]])
    world("input: a pairs sequence out of order", 3, {"verdict": "INPUT ERROR"},
          make=lambda: dict(world_cases(), **{IDLE: (MODE_PAIRS, pairs_recs(IDLE)[1:] + pairs_recs(IDLE)[:1])}))
    world("input: in0 and in1 swapped in a sequence", 3, {"verdict": "INPUT ERROR"},
          make=lambda: dict(world_cases(), **{IDLE: (MODE_PAIRS, (lambda r: r[:2] + [r[3], r[2]] + r[4:])(
              pairs_recs(IDLE)))}))
    world("input: a pairs record's seq not its sequence's", 3, {"verdict": "INPUT ERROR"},
          make=lambda: dict(world_cases(), **{IDLE: (MODE_PAIRS, [r if i != 8 else r[:1] + (99,) + r[2:]
                                                                for i, r in enumerate(pairs_recs(IDLE))])}))
    world("input: a query read in the freq case", 3, {"verdict": "INPUT ERROR"},
          mids={"pm-window-freq": mid_recs(K_QUERY)})
    world("input: a pairs file in window mode", 3, {"verdict": "INPUT ERROR"},
          make=lambda: dict(world_cases(), **{IDLE: (MODE_WINDOW, pairs_recs(IDLE))}))

    def raw(name, poke, want):
        nonlocal ok_n, bad_n
        with tempfile.TemporaryDirectory(prefix="pm_judge_") as root:
            p = os.path.join(root, "x.pms")
            write_pms(p, MODE_PAIRS, pairs_recs(IDLE, n=1))
            with open(p, "rb") as f:
                b = poke(bytearray(f.read()))
            with open(p, "wb") as f:
                f.write(b)
            try:
                read_pms(p)
                got = "accepted"
            except InputError:
                got = "refused"
        good_ = got == want
        ok_n += good_
        bad_n += not good_
        print(f"{'ok' if good_ else 'BAD'} PMS1 file: {name}: {got} (want {want})")

    def pk(fmt, off, *v):
        def f(b):
            struct.pack_into(fmt, b, off, *v)
            return b
        return f
    raw("as written", lambda b: b, "accepted")
    raw("bytes past the records", lambda b: b + bytes(8), "refused")
    raw("magic", pk("<I", 0, 0x31534D51), "refused")
    raw("version 2", pk("<I", 4, 2), "refused")
    raw("padding not zero", pk("<B", 16 + 32 + 260, 1), "refused")
    raw("t1 before t0", pk("<Q", 16 + 24, T_BASE - 1), "refused")
    raw("kind 9", pk("<I", 16, 9), "refused")
    raw("kind 8 (a bracket; its shape is check_shape's)", pk("<I", 16, 8), "accepted")
    raw("n_records one more", pk("<I", 12, 7), "refused")
    print(f"selftest: {ok_n} ok, {bad_n} BAD")
    return 1 if bad_n else 0


def main(argv):
    if argv == ["--selftest"]:
        return selftest()
    if argv and not any(a.startswith("-") for a in argv):
        return judge(argv)[0]
    print(__doc__.split("\n\n")[0], file=sys.stderr)
    print("usage: pm_judge.py RUN_DIR [RUN_DIR ...] | --selftest", file=sys.stderr)
    return 3


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
