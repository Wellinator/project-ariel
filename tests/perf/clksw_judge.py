#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S4: the clock change's latency and whether in-flight work stalls,
its verdict, on the PC (no GPU).

    clksw_judge.py [--runs LIST] DIR [DIR ...]   judge the raw files found by name in the dirs
    clksw_judge.py --selftest                    judge synthetic runs (temp dir), with controls

The design, pre-registered and binding, is research/bc250-power-clock-switch/design.md ("The raw data",
"The clocks on one time line", "What is judged", "The runs") with its amendment, Amendments 2,
3 and 4 (research/bc250-power-clock-switch/runs-and-amendments.md); this script follows it.

Input: one file per repetition, <case>-r<k>.bin, k = 0..4 (the repetition index from 0, as
clk_test's rep), each name at most once over all the directories. The cases expected are those
of the design's runs named by --runs (a comma list of 1..4, default 1,2,3,4; run 1 is always
needed: its ctl-* and stall-* cases give the tolerances, its stall-* cases are control C3):
  run 1  ctl-1000 ctl-1250 ctl-2000 stall-1000 stall-1000-e800 stall-1000-e1200
         stall-2000 stall-2000-e800 stall-2000-e1200
  run 2  same-1000 same-2000
  run 3  sw-1000-2000 sw-2000-1000
  run 4  sw-1000-1250 sw-1250-1000
Every expected case needs its 5 files (a file missing is a data-check FAIL). A file of another
same-P or sw-A-B case (P, A, B in 1000, 1250, 2000) found in the directories is judged too, with
the same 5-file rule, and named as such; any other .bin name is listed and ignored. A case's
name fixes its A, B and flags (ctl: no-write; stall: no-write and stall control; same, sw: a
write) and, for a stall case, E (stall-P: 400; stall-P-e800: 800; stall-P-e1200: 1200); the
file header must say the same (and the shader header the file header's L, S, E).

The file (little-endian), byte offsets:
  0                      20 x u32: magic 0x31575343, version 1, A, B, flags (bit 0 no-write,
                         bit 1 stall control), N, L, waves, S, E, F ms, settle ms, nb (brackets),
                         np (polls), OD_VDDC after step 1, OD_VDDC after step 5 (0 = no read),
                         marker, 3 zero words
  80                     4 x u64: t_sub, t0, t1, t_fence (TSC; t0 = t1 = 0 when no write)
  112                    nb x {u64 t_a, u64 r_e, u64 m_e, u64 t_b}, 32 bytes each, the first
                         nb / 2 before the sampler, the rest after
  112 + 32 nb            np x {u64 t_p0, i64 k (-1 none seen), u64 t_p1}, 24 bytes each
  112 + 32 nb + 24 np    waves x (16 x u32: magic 0xC1C75A00, HW_ID1, wg, N, L, S, E, 9 zeros;
                         then N x {u64 m, u64 r}), 64 + 16 N bytes each
The file size must be exactly that sum.

Definitions (interval i = samples i - 1, i of one wave; dm, dr, q = (dm - lvl + R) / dr):
  the level (Amendment 2): lvl, per wave and repetition, the median of its dm_i over i = 1..N-1.
  q (Amendment 3): q_i = (dm_i - lvl + R) / dr_i, dm_i against its own wave's level, R the
  median level of every ctl-* wave (one value per judge call), in every rule that reads q.
  the head (Amendment 4): intervals 1..HEAD (HEAD = 2) of every wave are its start transient;
  no tolerance, noise-bound value, level A, C5 or search (leave, arrive, stalls, C3) reads them.
  per no-write control P: q_P the median over every interval i > HEAD, wave and repetition of
  ctl-P; tol_q(P) (Amendment 4) the largest abs(q_i dr_i / ((dr_i -+ s) q_P) - 1) there, each
  interval's q with its dr read one r step s earlier or later (s below).
  tol_dm(P) (Amendments 2, 4): the largest (abs(dm_i - lvl) + 1) / lvl, each interval i > HEAD
  against its own wave's and repetition's level and one cycle (the counter's step) beyond it,
  over ctl-P and the stall cases at P (stall-P, stall-P-e800, stall-P-e1200) except their
  interval S + 1; at 1250, ctl-1250 alone. dm_nom(P), the median of those levels, is reported.
  The head's premise (Amendment 4, a data check): per P over the same cases, the largest
  abs(dm_i - lvl) at i = HEAD + 1 must not exceed the largest at i > HEAD + 1.
  epoch: d = r - t in the intersection of every bracket's [r_e - t_b, r_e - t_a] and every poll's
  d >= r_k - t_p1 (wave 0's sample k); w = d_hi - d_lo; T0 = t0 + d_lo; an interval is "before"
  when r_i <= T0, else "after"; leave, arrive, latency, stall (q) as the design's table; stall
  (dm), "after" intervals: dm_i / lvl - 1 > max(tol_dm(A), tol_dm(B)) (Amendment 2's
  dm_i > lvl (1 + max(..)), written as the tolerance's own quotient so that the interval which
  set a tolerance is not above it by a rounding), its excess dm_i - lvl cycles, in time at the
  interval's own q. Times are printed in us of the TSC (100 MHz by the kernel's comment).
  C3 (Amendment 2), at P = 1000 and 2000 over stall-P, stall-P-e800, stall-P-e1200: per wave
  and repetition x = dm_{S+1} - lvl, t = tol_dm(P) lvl; X(E) the median of x over the case's
  waves and repetitions. C3 holds at P when (1) tol_dm(P) < 0.5; (2) in every wave and
  repetition the stall (dm) intervals (dm_i / lvl - 1 > tol_dm(P), every interval i > HEAD) are
  exactly [S + 1] and there is no stall (q); (3) abs(x - X(E)) <= 2 t for every wave and
  repetition; (4) X(800) - X(400) > 2 t and X(1200) - X(800) > 2 t; (5) abs(X(1200) - 2 X(800)
  + X(400)) <= 4 t. In (4) and (5), which compare medians over many waves, t is the largest of
  the waves' t at P (the amendment names no wave there). Reported per P: the slope
  a = (X(1200) - X(400)) / 800, the offset b = X(400) - 400 a, and S3's 21 for comparison.

  Amendment 3's premise (a data check): D, the largest level minus the smallest over every
  wave judged, over the controls' smallest median clock (cycles per tick) must be below s, the
  gcd of every dr of the ctl cases (the r step): dr does not see the level.
  the noise-bound check (the design's amendment, Amendment 2 for dm, Amendment 4's head and
  step): per P, tol_q from ctl-P reps 0-2 alone must hold for the plain deviation
  abs(q_i / q_P - 1) of every interval i > HEAD of its reps 3-4; tol_dm from reps 0-2 of its
  cases (ctl-P and the stall cases at P) alone for the plain abs(dm_i / lvl - 1) of every
  interval i > HEAD of their reps 3-4 (S + 1 excluded); else a data-check FAIL ("the noise is
  not bounded at this sample size"); the judged tolerances are those of all 5 reps.

Exit: 0 an answer (VERDICT NONE or SEEN: the stall answer, the latency per transition or NOT
ARRIVED in the reason); 1 VERDICT FAIL (a data check or a control); 3 a usage or input error (a
directory unreadable, a name found twice). The last line is
"VERDICT: <NONE|SEEN|FAIL> (<reason>)".
--selftest exits 0 only when every synthetic case gives its expected verdict and numbers.
"""
import io
import math
import os
import random
import re
import shutil
import statistics
import struct
import sys
import tempfile
from array import array
from bisect import bisect_right

FILE_MAGIC = 0x31575343
VERSION = 1
SHADER_MAGIC = 0xC1C75A00
HDR_FMT = "<20I4Q"
HDR_SIZE = struct.calcsize(HDR_FMT)          # 112
BR_FMT, BR_SIZE = "<4Q", 32
POLL_FMT, POLL_SIZE = "<QqQ", 24
WAVE_HDR, SAMPLE = 64, 16
NO_STALL = 0xFFFFFFFF
# OD_VDDC is the firmware's measured VDDGFX, not the request (Linux v6.18.62
# cyan_skillfish_ppt.c, cyan_skillfish_print_clk_levels, case SMU_OD_VDDC_CURVE: metrics
# Current.Voltage[1]): reported, not judged; only its read is checked. S4 run 1 (2026-11-26)
# read 987 and 981 mV at 2000 MHz for the 1000 mV request.
OD_MV = 993            # the synthetic files' reading (S3's value at 1000 mV)
CLOCKS = (1000, 1250, 2000)
REPS = 5
BRACKETS = 16          # the design's 8 epoch brackets before the sampler and 8 after
TRAIN_REPS = 3         # the noise-bound check: tolerances of ctl reps 0-2, held out 3-4
HEAD = 2               # Amendment 4: the start transient, intervals 1-2 (the 180 ctl / stall
                       # waves of 2026-11-26/27: every dm off its level was interval 1 or 2)
CYC_PER_ITER = 21      # S3's cycles per loop iteration (reported beside C3's slope, not judged)
TSC_PER_US = 100.0     # the TSC's 100 MHz, the kernel's comment (gfx_v10_0.c)
FLAGS = {"ctl": 1, "stall": 3, "same": 0, "sw": 0}
STALL_P = (1000, 2000)                 # C3's clocks
STALL_E = {"": 400, "-e800": 800, "-e1200": 1200}   # Amendment 2: three sizes per clock
RUNS = {1: ["ctl-1000", "ctl-1250", "ctl-2000"]
        + [f"stall-{P}{s}" for P in STALL_P for s in STALL_E],
        2: ["same-1000", "same-2000"],
        3: ["sw-1000-2000", "sw-2000-1000"],
        4: ["sw-1000-1250", "sw-1250-1000"]}
REP_RE = re.compile(r"(.+)-r(\d+)\.bin")
BIG = sys.byteorder == "big"


class DataError(Exception):
    pass


class InputError(Exception):
    pass


def med(v):
    return statistics.median(v)


def us(ticks):
    return ticks / TSC_PER_US


def case_kind(case):
    """(kind, A, B) from a case name, or None."""
    m = re.fullmatch(r"(ctl|same)-(\d+)|stall-(\d+)(-e800|-e1200)?", case)
    if m:
        kind = "stall" if m.group(3) else m.group(1)
        p = int(m.group(3) or m.group(2))
        return (kind, p, p) if p in CLOCKS else None
    m = re.fullmatch(r"sw-(\d+)-(\d+)", case)
    if m:
        a, b = int(m.group(1)), int(m.group(2))
        return ("sw", a, b) if a in CLOCKS and b in CLOCKS and a != b else None
    return None


def case_e(case):
    """A stall case's E from its name (stall-P 400, stall-P-e800 800, stall-P-e1200 1200)."""
    m = re.fullmatch(r"stall-\d+(-e800|-e1200)?", case)
    return STALL_E[m.group(1) or ""] if m else None


def stall_cases(P):
    return [f"stall-{P}{s}" for s in STALL_E]


def level(dm):
    """Amendment 2's level: the median of a wave's dm_i, i = 1..N-1 (dm[0] unused)."""
    return med(dm[1:])


def first_not_increasing(x):
    return next((i for i, (a, b) in enumerate(zip(x, x[1:]), 1) if b <= a), 0)


def read_rep(path, case):
    """Every record check of FAIL item 1 that one file can make; raises DataError."""
    case_kind(case)
    name = os.path.basename(path)
    with open(path, "rb") as f:
        buf = f.read()
    return parse_rep(buf, case, name)


def parse_rep(buf, case, name):
    """read_rep's checks on a CSW1 file's bytes (buf), named name in the messages; raises
    DataError. smuclk_judge.read_smc1 parses an SMC1 mode-3 file's CSW1 part with it."""
    kind, A, B = case_kind(case)

    def bad(msg):
        raise DataError(f"{name}: {msg}")

    if len(buf) < HDR_SIZE:
        bad(f"{len(buf)} bytes, shorter than the {HDR_SIZE}-byte header")
    (magic, ver, a, b, flags, N, L, waves, S, E, F, settle, nb, npl, od1, od5, marker,
     z0, z1, z2, t_sub, t0, t1, t_fence) = struct.unpack_from(HDR_FMT, buf, 0)
    if magic != FILE_MAGIC:
        bad(f"file magic 0x{magic:08x}, not 0x{FILE_MAGIC:08x}")
    if ver != VERSION:
        bad(f"version {ver}, not {VERSION}")
    if (z0, z1, z2) != (0, 0, 0):
        bad("the header's 3 zero words are not zero")
    if (a, b) != (A, B):
        bad(f"A {a}, B {b}; the case name says {A}, {B}")
    if flags != FLAGS[kind]:
        bad(f"flags {flags}, a {kind} case has {FLAGS[kind]}")
    if kind == "stall" and E != case_e(case):
        bad(f"E {E}; the case name says {case_e(case)}")
    if N < 8 or waves < 1:
        bad(f"N {N} (< 8) or waves {waves} (< 1)")
    if kind == "stall":
        if S == NO_STALL or S + 1 >= N:
            bad(f"stall control with S {S}: none, or no interval S + 1 in N {N}")
    elif S != NO_STALL:
        bad(f"S {S} in a case without the stall control (0xFFFFFFFF expected)")
    if nb != BRACKETS:
        bad(f"{nb} brackets, not the design's {BRACKETS} (8 before the sampler, 8 after)")
    size = HDR_SIZE + BR_SIZE * nb + POLL_SIZE * npl + waves * (WAVE_HDR + SAMPLE * N)
    if len(buf) != size:
        bad(f"{len(buf)} bytes, the header's counts give {size}")
    write = not flags & 1
    if write and not 0 < t0 <= t1:
        bad(f"a write case with t0 {t0}, t1 {t1} (0 < t0 <= t1 expected)")
    if not write and (t0 or t1 or od5):
        bad("a no-write case with t0, t1 or the second OD_VDDC not 0")
    if od1 == 0:
        bad("OD_VDDC not read after step 1 (0)")
    off = HDR_SIZE
    br = [struct.unpack_from(BR_FMT, buf, off + BR_SIZE * i) for i in range(nb)]
    off += BR_SIZE * nb
    polls = [struct.unpack_from(POLL_FMT, buf, off + POLL_SIZE * i) for i in range(npl)]
    off += POLL_SIZE * npl
    for i, (tp0, k, tp1) in enumerate(polls):
        if not (k == -1 or 0 <= k < N):
            bad(f"poll {i}: k {k}, not -1 or 0..N-1")
    mk = marker | (marker << 32)
    wl = []
    for w in range(waves):
        sh = struct.unpack_from("<16I", buf, off)
        if sh[0] != SHADER_MAGIC:
            bad(f"wave {w}: shader header magic 0x{sh[0]:08x}, not 0x{SHADER_MAGIC:08x}")
        if sh[2] != w:
            bad(f"wave {w}: wg {sh[2]}, expected {w}")
        if sh[3] != N:
            bad(f"wave {w}: N {sh[3]} in the shader header, the file header says {N}")
        if (sh[4], sh[5], sh[6]) != (L, S, E):
            bad(f"wave {w}: L, S, E {sh[4:7]} in the shader header, the file header says "
                f"{(L, S, E)}")
        if any(sh[7:]):
            bad(f"wave {w}: the shader header's 9 zero dwords are not zero")
        s = array("Q")
        s.frombytes(buf[off + WAVE_HDR:off + WAVE_HDR + SAMPLE * N])
        if BIG:
            s.byteswap()
        m, r = s[0::2], s[1::2]
        if mk in m:
            miss = [i for i in range(N) if m[i] == mk and r[i] == mk]
            if miss:
                bad(f"wave {w}: {len(miss)} samples missing (all four dwords the marker "
                    f"0x{marker:08x}), the first {miss[0]}")
        i = first_not_increasing(m)
        if i:
            bad(f"wave {w}: m not increasing at sample {i}")
        i = first_not_increasing(r)
        if i:
            bad(f"wave {w}: r not increasing at sample {i}")
        wl.append({"hwid1": sh[1], "m": m, "r": r})
        off += WAVE_HDR + SAMPLE * N
    return {"name": name, "kind": kind, "A": A, "B": B, "N": N, "L": L, "S": S, "E": E,
            "F": F, "settle": settle, "od1": od1, "od5": od5, "t_sub": t_sub, "t0": t0,
            "t1": t1, "t_fence": t_fence, "br": br, "polls": polls, "w": wl, "write": write}


def offsets(brs, col):
    """The intersection [lo, hi] of the brackets' offset intervals [x_e - t_b, x_e - t_a],
    x = r_e (col 1) or m_e (col 2)."""
    return max(b[col] - b[3] for b in brs), min(b[col] - b[0] for b in brs)


def epoch(rep):
    br = rep["br"]
    h = len(br) // 2
    lb, hb = offsets(br[:h], 1)
    la, ha = offsets(br[h:], 1)
    lo, hi = max(lb, la), min(hb, ha)
    r0 = rep["w"][0]["r"]
    seen = [(k, tp1) for _, k, tp1 in rep["polls"] if k >= 0]
    d_lo = max([lo] + [r0[k] - tp1 for k, tp1 in seen])
    lbm, hbm = offsets(br[:h], 2)
    lam, ham = offsets(br[h:], 2)
    return {"same_rate": lo <= hi, "ok": d_lo <= hi, "d_lo": d_lo, "d_hi": hi, "w": hi - d_lo,
            "br_lo": lo, "c4_empty": max(lbm, lam) > min(hbm, ham), "seen": len(seen),
            "polls": len(rep["polls"])}


def wave_intervals(m, r, R):
    """Lists indexed by interval i = 1..N-1 (index 0 unused); q (Amendment 3) is
    (dm_i - lvl + R) / dr_i: dm_i against the wave's own level lvl, on the reference level R."""
    dm = [0] + [b - a for a, b in zip(m, m[1:])]
    dr = [0] + [b - a for a, b in zip(r, r[1:])]
    lv = level(dm)
    q = [0.0] + [(x - lv + R) / y for x, y in zip(dm[1:], dr[1:])]
    return dm, dr, q


def tolerance(qs, ns, drs, s):
    """q_P and tol_q(P) from the q = n / dr (intervals i > HEAD, n = dm - lvl + R) of ctl-P;
    tol_q (Amendment 4) with each interval's dr read one r step s earlier and later,
    n / (dr -+ s) (the same operations as a held-out q, n / dr; tol_dm in judge())."""
    qP = med(qs)
    return {"q": qP, "tq": max(abs(n / (d + e) / qP - 1) for n, d in zip(ns, drs)
                               for e in (-s, s)),
            "dr": med(drs), "n": len(qs), "sd_q": statistics.pstdev([x / qP - 1 for x in qs])}


def level_devs(rep, wv):
    """(lvl, [(i, abs(dm_i - lvl))]) of one wave: every interval i > HEAD (Amendment 4), a stall
    case's S + 1 excluded."""
    dm = wave_intervals(wv["m"], wv["r"], 0)[0]
    lv = level(dm)
    skip = rep["S"] + 1 if rep["kind"] == "stall" else None
    return lv, [(i, abs(dm[i] - lv)) for i in range(HEAD + 1, len(dm)) if i != skip]


def measure_wave(rep, wv, ep, TA, TB):
    """The measures table for one wave of a write repetition A -> B (B = A included)."""
    N, t0, t1 = rep["N"], rep["t0"], rep["t1"]
    d_lo, d_hi = ep["d_lo"], ep["d_hi"]
    r = wv["r"]
    dm, dr, q = wave_intervals(wv["m"], r, TA["R"])
    T0 = t0 + d_lo
    cnt = bisect_right(r, T0)              # samples 0..cnt-1 have r <= T0
    nb = max(cnt, 1)                        # intervals 1..nb-1 before, nb..N-1 after
    x = {"hwid1": wv["hwid1"], "n_before": nb - 1, "dr_med": med(dr[1:])}
    x["level"] = None
    # Amendment 4: level A from the "before" intervals past the head; without one it is a data
    # check FAIL, so every "after" interval searched below (nb on) is past the head too
    if nb > HEAD + 1:
        qa = med(q[HEAD + 1:nb])
        x["qA"] = qa
        x["level"] = abs(qa / TA["q"] - 1) <= TA["tq"]
        x["c5_pass"] = abs(qa / TB["q"] - 1) <= TA["tq"]
    n34 = 3 * N // 4
    x["window"] = r[n34] > t1 + d_hi
    x["qB"] = med(q[n34 + 1:N])
    x["arrived"] = abs(x["qB"] / TB["q"] - 1) <= TB["tq"]
    leave = next((i for i in range(nb, N) if abs(q[i] / TA["q"] - 1) > TA["tq"]), None)
    arrive = next((j for j in range(N - 1, nb - 1, -1) if abs(q[j] / TB["q"] - 1) > TB["tq"]),
                  None)
    if arrive is None and rep["A"] != rep["B"] and nb > 1:
        arrive = nb - 1
    x["leave"], x["arrive"] = leave, arrive
    x["lat_leave"] = x["lat_arrive"] = x["lat_leave_t1"] = x["lat_arrive_t1"] = None
    x["length"] = None
    if leave is not None:
        i = leave
        x["lat_leave"] = (r[i - 1] - t0 - d_hi, r[i] - t0 - d_lo)
        x["lat_leave_t1"] = (r[i - 1] - t1 - d_hi, r[i] - t1 - d_lo)
        x["leave_before_ret"] = r[i] <= t1 + d_lo
        x["leave_after_ret"] = r[i - 1] >= t1 + d_hi
        x["leave_r"] = (r[i - 1], r[i])
    if arrive is not None:
        j = arrive
        x["lat_arrive"] = (r[j - 1] - t0 - d_hi, r[j] - t0 - d_lo)
        x["lat_arrive_t1"] = (r[j - 1] - t1 - d_hi, r[j] - t1 - d_lo)
    if leave is not None and arrive is not None:
        x["length"] = (r[arrive - 1] - r[leave], r[arrive] - r[leave - 1])
        # reported: the q of the intervals between leave and arrive, and those off both levels
        x["between"] = [q[k] for k in range(leave + 1, arrive)]
        x["inter"] = [q[k] for k in range(leave, arrive + 1)
                      if abs(q[k] / TA["q"] - 1) > TA["tq"] and abs(q[k] / TB["q"] - 1) > TB["tq"]]
    x["window_us"] = us(r[N - 1] - t0 - d_hi)
    # stalls, "after" intervals only
    qmin = min(TA["q"], TB["q"])
    thr_q = qmin * (1 - max(TA["tq"], TB["tq"]))
    tdm = max(TA["tdm"], TB["tdm"])
    lv = level(dm)                          # Amendment 2: the wave's own level
    x["lvl"] = lv
    st = []
    for i in range(nb, N):
        sq, sd = q[i] < thr_q, dm[i] / lv - 1 > tdm
        if sq or sd:
            ex = []
            if sq:
                ex.append(("q", dr[i] - (dm[i] - lv + TA["R"]) / qmin))
            if sd:
                ex.append(("dm", (dm[i] - lv) / q[i]))
            st.append({"i": i, "kinds": tuple(k for k, _ in ex), "excess": ex,
                       "place": (r[i - 1] - t0 - d_hi, r[i] - t0 - d_lo),
                       "dm_cycles": dm[i] - lv if sd else None})
    x["stalls"] = st
    return x


def stall_wave(rep, wv, T):
    """C3's measures for one wave of a stall-control repetition (Amendment 2): every interval
    i > HEAD (Amendment 4) searched against the wave's own level."""
    N, S = rep["N"], rep["S"]
    dm, dr, q = wave_intervals(wv["m"], wv["r"], T["R"])
    lv = level(dm)
    thr_q = T["q"] * (1 - T["tq"])
    sd = [i for i in range(HEAD + 1, N) if dm[i] / lv - 1 > T["tdm"]]
    sq = [i for i in range(HEAD + 1, N) if q[i] < thr_q]
    return {"sd": sd, "sq": sq, "lvl": lv, "x": dm[S + 1] - lv, "t": T["tdm"] * lv,
            "cond2": sd == [S + 1] and not sq, "hwid1": wv["hwid1"]}


def verdict(pr, code, word, reason):
    pr(f"VERDICT: {word} ({reason})")
    return code, word, reason


def iv(a):
    return f"[{us(a[0]):.2f}, {us(a[1]):.2f}]"


def judge(dirs, runs=(1, 2, 3, 4), out=None):
    """Returns (exit code, verdict word, reason, details dict)."""
    out = out or sys.stdout
    pr = lambda *a: print(*a, file=out)
    det = {"fails": [], "ctrl": [], "tol": {}, "reps": {}, "c3": {}, "c3w": {}, "answers": {},
           "lvls": []}
    fails, ctrl = det["fails"], det["ctrl"]
    try:
        names = find_files(dirs)
    except InputError as e:
        pr(f"INPUT ERROR: {e}")
        return (*verdict(pr, 3, "FAIL", f"input: {e}"), det)

    want = [c for n in sorted(runs) for c in RUNS[n]]
    extra, ignored = [], []
    for fn in sorted(names):
        mt = REP_RE.fullmatch(fn)
        kd = case_kind(mt.group(1)) if mt else None
        if not kd or (mt.group(1) not in want and kd[0] not in ("same", "sw")):
            ignored.append(fn)
            continue
        if mt.group(1) not in want and mt.group(1) not in extra:
            extra.append(mt.group(1))
        if mt.group(2) != str(int(mt.group(2))) or int(mt.group(2)) >= REPS:
            fails.append(f"{fn}: a repetition beyond the design's r0..r{REPS - 1}")
    cases = want + extra
    det["cases"] = cases
    pr(f"runs {','.join(str(n) for n in sorted(runs))}: cases {' '.join(want)}"
       + (f"; also found and judged: {' '.join(extra)}" if extra else ""))
    if ignored:
        pr(f"ignored (not a case of the design): {' '.join(ignored)}")
    for c in cases:
        for k in range(REPS):
            if f"{c}-r{k}.bin" not in names:
                fails.append(f"{c}-r{k}.bin: repetition file missing (the board tool writes none "
                             f"after a fence timeout, exit 2, or a changed guard, exit 5)")

    loaded = {}

    def load(c, k):
        """Each file read and checked once (the stall cases serve the tolerances and C3)."""
        if (c, k) not in loaded:
            loaded[(c, k)] = load1(c, k)
        return loaded[(c, k)]

    def load1(c, k):
        fn = f"{c}-r{k}.bin"
        if fn not in names:
            return None
        try:
            rep = read_rep(names[fn], c)
        except DataError as e:
            fails.append(str(e))
            return None
        ep = epoch(rep)
        if not ep["same_rate"]:
            fails.append(f"{fn}: the same-rate check: the 8 brackets before and the 8 after have "
                         f"no common offset (by {ep['br_lo'] - ep['d_hi']} ticks)")
        elif not ep["ok"]:
            fails.append(f"{fn}: the epoch intersection (brackets and polls) is empty (by "
                         f"{ep['d_lo'] - ep['d_hi']} ticks)")
        if not ep["c4_empty"]:
            ctrl.append(f"C4 (the epoch is not a constant-rate fake) did not fail: {fn}: the "
                        f"same-rate check with s_memtime gives a common offset")
        det["reps"][(c, k)] = {"ep": ep, "waves": [], "od": (rep["od1"], rep["od5"]),
                               "write_len": rep["t1"] - rep["t0"],
                               "hwid1": [wv["hwid1"] for wv in rep["w"]]}
        rep["ep"] = ep
        if ep["ok"]:
            det["lvls"].extend(level(wave_intervals(wv["m"], wv["r"], 0)[0]) for wv in rep["w"])
        return rep if ep["ok"] else None

    # 1. the tolerances: q from ctl-P; dm (Amendment 2) from ctl-P and the stall cases at P, each
    # interval against its own wave's and repetition's level
    tol = det["tol"]
    # Amendment 3's reference level R: the median of the levels of every ctl-* wave (dm does not
    # depend on the clock, Amendment 2: one R for every clock)
    rl, st = [], 0
    for P in CLOCKS:
        for k in range(REPS):
            rep = load(f"ctl-{P}", k)
            if rep is None:
                continue
            for wv in rep["w"]:
                dm, dr, _ = wave_intervals(wv["m"], wv["r"], 0)
                rl.append(level(dm))
                st = math.gcd(st, *dr[1:])   # Amendment 3's r step s: every dr of the ctl cases
    R = det["R"] = med(rl) if rl else 0
    det["r_step"] = st
    for P in CLOCKS:
        c = f"ctl-{P}"
        qs, ns, drs = [], [], []
        ntrain = None
        for k in range(REPS):
            rep = load(c, k)
            if k == TRAIN_REPS:
                ntrain = len(qs)
            if rep is None:
                continue
            for wv in rep["w"]:
                dm, dr, q = wave_intervals(wv["m"], wv["r"], R)
                lv = level(dm)
                qs += q[HEAD + 1:]           # Amendment 4: the head left out
                ns += [x - lv + R for x in dm[HEAD + 1:]]
                drs += dr[HEAD + 1:]
        base = [c] + (stall_cases(P) if P in STALL_P else [])
        # (abs(dm_i - lvl), lvl) of reps 0-2 and of reps 3-4; the levels; Amendment 4's head
        # premise: the deviations at interval HEAD + 1 and at every later one
        dtr, dho, lvls, hd, bk = [], [], [], [], []
        for cc in base:
            for k in range(REPS):
                rep = load(cc, k)
                if rep is None:
                    continue
                for wv in rep["w"]:
                    lv, dv = level_devs(rep, wv)
                    lvls.append(lv)
                    for i, d in dv:
                        (dtr if k < TRAIN_REPS else dho).append((d, lv))
                        (hd if i == HEAD + 1 else bk).append(d)
        if qs and dtr + dho:
            T = tol[P] = tolerance(qs, ns, drs, st)
            T["R"] = R
            # Amendment 4: one cycle, the counter's step, beyond each interval's deviation
            T["dmn"], T["tdm"], T["n_dm"] = med(lvls), max((d + 1) / lv for d, lv in dtr + dho), \
                len(dtr + dho)
            T["base"] = base
            if hd and bk:
                T["head"] = (max(hd), max(bk))
                if max(hd) > max(bk):
                    fails.append(f"{' '.join(base)}: Amendment 4's head premise: the start "
                                 f"transient reaches interval {HEAD + 1} at {P} MHz: its largest "
                                 f"abs(dm - lvl) {max(hd)} cycles > {max(bk)}, the largest of "
                                 f"every later interval")
            # the noise-bound check (the design's amendment; Amendment 2 for dm; Amendment 4):
            # the tolerances of reps 0-2 alone must hold for every interval of reps 3-4
            if 0 < ntrain < len(qs) and dtr and dho:
                tr = tolerance(qs[:ntrain], ns[:ntrain], drs[:ntrain], st)
                hq = max(abs(x / tr["q"] - 1) for x in qs[ntrain:])
                tdm_tr = max((d + 1) / lv for d, lv in dtr)
                hdm = max(d / lv for d, lv in dho)
                T["bound"] = (tr["tq"], hq, tdm_tr, hdm)
                for nm, t_, h_, src in (("q", tr["tq"], hq, c),
                                        ("dm", tdm_tr, hdm, " ".join(base))):
                    if h_ > t_:
                        fails.append(f"{src}: the noise is not bounded at this sample size: "
                                     f"{P} MHz, {nm}: the held-out repetitions' worst "
                                     f"deviation {h_:.6f} > the train tolerance "
                                     f"(reps 0-{TRAIN_REPS - 1}) {t_:.6f}")
            else:
                fails.append(f"{c}: the noise-bound check needs valid train and held-out "
                             f"repetitions at {P} MHz")
        else:
            fails.append(f"{c}: no repetition passed its data checks: no tolerance at {P} MHz")
    pr(f"tolerances (each the largest deviation over the intervals i > {HEAD} where nothing "
       f"happened, one step of its reader beyond (Amendment 4): q of ctl-P against q_P, dr read "
       f"one r step s = {st} ticks earlier or later; dm of ctl-P and the stall cases at P, S + 1 "
       f"excluded, each against its own wave's and repetition's level, plus one cycle; no factor "
       f"chosen by hand)")
    pr(f"  {'P':>5} {'q ivals':>8} {'q_P':>10} {'tol_q':>9} {'sd(q)':>9} {'dm ivals':>9} "
       f"{'dm_nom':>8} {'tol_dm':>9} {'t cyc':>6} {'dr med us':>9} {'min pause us':>12}")
    for P, T in tol.items():
        T["pause"] = min(T["tq"], T["tdm"]) * T["dr"]
        pr(f"  {P:>5} {T['n']:>8} {T['q']:10.5f} {T['tq']:9.6f} {T['sd_q']:9.6f} {T['n_dm']:>9} "
           f"{T['dmn']:8.1f} {T['tdm']:9.6f} {T['tdm'] * T['dmn']:6.2f} {us(T['dr']):9.3f} "
           f"{us(T['pause']):12.4f}")
    pr(f"  q_i = (dm_i - lvl + R) / dr_i (Amendment 3), R = {det.get('R')} cycles, the median "
       f"level of the ctl-* waves")
    pr("  dm_nom = the median of the levels (reported, not judged); t cyc = tol_dm x dm_nom; "
       "min pause = min(tol_q, tol_dm) x the median interval: the smallest pause that case "
       "could have seen")
    pr(f"  Amendment 4's head premise: the largest abs(dm - lvl) at interval {HEAD + 1} against "
       f"the largest at every later interval (cycles); must not exceed it")
    for P, T in tol.items():
        if "head" in T:
            h_, b_ = T["head"]
            pr(f"  {P:>5} interval {HEAD + 1}: {h_}, later: {b_} {'ok' if h_ <= b_ else 'EXCEEDS'}")
    pr(f"  the noise-bound check: tolerances of reps 0-{TRAIN_REPS - 1} (train) against the "
       f"worst plain deviation of reps {TRAIN_REPS}-{REPS - 1} (held out); must hold")
    for P, T in tol.items():
        if "bound" in T:
            a, b, c_, d_ = T["bound"]
            pr(f"  {P:>5} q: train {a:.6f}, held-out max {b:.6f} {'ok' if b <= a else 'EXCEEDS'}"
               f"; dm: train {c_:.6f}, held-out max {d_:.6f} {'ok' if d_ <= c_ else 'EXCEEDS'}")

    # 2. C3 (Amendment 2), the stall detector sees a pause of the size asked, per P over its
    # three stall cases
    c3why = []
    for P in STALL_P:
        if P not in tol:
            continue
        T = tol[P]
        xs, rows = {}, []
        for c in stall_cases(P):
            if c not in cases:
                continue
            E = case_e(c)
            for k in range(REPS):
                rep = load(c, k)
                if rep is None:
                    continue
                res = [stall_wave(rep, wv, T) for wv in rep["w"]]
                det["c3w"][(c, k)] = res
                for w, x in enumerate(res):
                    xs.setdefault(E, []).append(x["x"])
                    rows.append((c, k, w, E, rep["S"], x))
        X = {E: med(v) for E, v in xs.items()}
        d3 = det["c3"][P] = {"X": X}
        why = []
        if not T["tdm"] < 0.5:
            why.append(f"condition 1: tol_dm({P}) {T['tdm']:.6f} >= 0.5")
        for c, k, w, E, S, x in rows:
            pr(f"  C3 {c}-r{k} wave {w}: level {x['lvl']}, stall (dm) at {x['sd'][:4]}"
               f"{'...' if len(x['sd']) > 4 else ''} (S + 1 = {S + 1}), stall (q) "
               f"{len(x['sq'])}, x {x['x']:.1f} cycles (t {x['t']:.2f})")
            if not x["cond2"]:
                why.append(f"condition 2 (exactly [S + 1], no stall (q)): {c}-r{k} wave {w}: "
                           f"stall (dm) at {x['sd'][:4]}, not exactly [{S + 1}]; "
                           f"{len(x['sq'])} stall (q)")
            if abs(x["x"] - X[E]) > 2 * x["t"]:
                why.append(f"condition 3 (the same size everywhere): {c}-r{k} wave {w}: x "
                           f"{x['x']:.1f}, X({E}) {X[E]:.1f}, apart by more than 2 t = "
                           f"{2 * x['t']:.2f}")
        if all(E in X for E in STALL_E.values()):
            t = max(x["t"] for *_, x in rows)
            d1, d2 = X[800] - X[400], X[1200] - X[800]
            sec = X[1200] - 2 * X[800] + X[400]
            a = (X[1200] - X[400]) / 800
            b = X[400] - 400 * a
            d3.update({"t": t, "a": a, "b": b, "sec": sec})
            if not d1 > 2 * t or not d2 > 2 * t:
                why.append(f"condition 4 (the size grows with E): X(800) - X(400) {d1:.1f}, "
                           f"X(1200) - X(800) {d2:.1f}, not both > 2 t = {2 * t:.2f}")
            if abs(sec) > 4 * t:
                why.append(f"condition 5 (the size is linear in E): X(1200) - 2 X(800) + X(400) "
                           f"{sec:.1f}, beyond 4 t = {4 * t:.2f}")
            pr(f"  C3 at {P} MHz: X(400) {X[400]:.1f}, X(800) {X[800]:.1f}, X(1200) "
               f"{X[1200]:.1f} cycles; steps {d1:.1f}, {d2:.1f} (> 2 t = {2 * t:.2f}); second "
               f"difference {sec:.1f} (<= 4 t = {4 * t:.2f}); reported: slope a {a:.4f} cycles "
               f"per extra iteration, offset b {b:.1f} cycles (S3: {CYC_PER_ITER} cycles per "
               f"iteration)")
        d3["why"] = why
        for y in why:
            c3why.append(f"C3 (the stall detector sees a pause of the size asked) did not fail at "
                         f"{P} MHz: {y}")
    ctrl += c3why

    # 3. the write repetitions
    for c in cases:
        kd = case_kind(c)
        if kd[0] not in ("same", "sw"):
            continue
        _, A, B = kd
        for k in range(REPS):
            rep = load(c, k)
            if rep is None or A not in tol or B not in tol:
                continue
            fn = rep["name"]
            dr = det["reps"][(c, k)]
            for w, wv in enumerate(rep["w"]):
                x = measure_wave(rep, wv, rep["ep"], tol[A], tol[B])
                dr["waves"].append(x)
                if x["level"] is None:
                    fails.append(f"{fn} wave {w}: the level A check: no interval before the write "
                                 f"past the start transient (intervals 1..{HEAD})")
                elif not x["level"]:
                    fails.append(f"{fn} wave {w}: the level A check: q_A' {x['qA']:.5f} against "
                                 f"q_{A} {tol[A]['q']:.5f}, beyond tol_q({A}) {tol[A]['tq']:.6f}")
                if not x["window"]:
                    fails.append(f"{fn} wave {w}: the window check: sample 3N/4 has r <= t1 + d_hi")
                if A != B:
                    if x["leave"] is None:
                        ctrl.append(f"C1 (the detector sees a change) did not fail: {fn} wave "
                                    f"{w}: no leave")
                    if x.get("c5_pass"):
                        ctrl.append(f"C5 (the level check sees a wrong clock) did not fail: {fn} "
                                    f"wave {w}: level A passes against q_{B}")
                elif x["leave"] is not None or x["arrive"] is not None:
                    ctrl.append(f"C2 (no change where none was asked) did not fail: {fn} wave "
                                f"{w}: leave {x['leave']}, arrive {x['arrive']}")

    # Amendment 3's premise: the levels' spread, in time at the slowest control clock, below
    # the r step (the gcd of every dr of the ctl cases), so that dr does not see the level
    if det["lvls"] and tol and det.get("r_step"):
        D = max(det["lvls"]) - min(det["lvls"])
        qcm = min(T["q"] for T in tol.values())
        st = det["r_step"]
        det["premise"] = (D, D / qcm, st)
        pr(f"Amendment 3's premise: the levels {min(det['lvls'])}..{max(det['lvls'])} cycles over "
           f"{len(det['lvls'])} waves, spread D {D} cycles = {D / qcm:.3f} ticks at the slowest "
           f"control clock ({qcm:.5f} cycles per tick), against the r step {st} ticks: "
           f"{'holds' if D / qcm < st else 'FAILS'} (q's numerator is level-free; the level's "
           f"time, D / q, is what dr could still see)")
        if not D / qcm < st:
            fails.append(f"Amendment 3's premise: the levels' spread is visible in dr: {D} cycles "
                         f"= {D / qcm:.3f} ticks at {qcm:.5f} cycles per tick, not below the r "
                         f"step {st} ticks")

    # the epoch of every repetition, and what was read back
    pr("epoch per repetition: d = r - t in [d_lo, d_hi] (ticks), w in us; polls that saw a "
       "sample; write length t1 - t0 (us); OD_VDDC after steps 1 / 5 (mV, 0 = no read); HW_ID1")
    for (c, k), d in sorted(det["reps"].items(), key=lambda kv: (cases.index(kv[0][0]), kv[0][1])):
        ep = d["ep"]
        pr(f"  {c}-r{k}: [{ep['d_lo']}, {ep['d_hi']}] w {us(ep['w']):.2f}; polls {ep['seen']}/"
           f"{ep['polls']}; write {us(d['write_len']):.1f}; OD_VDDC {d['od'][0]} / {d['od'][1]}; "
           f"HW_ID1 {' '.join(f'0x{h:08x}' for h in d['hwid1'])}")

    # per repetition and wave
    pr("per switch repetition and wave: leave / arrive interval index; latency against t0 (us); "
       "arrived; stalls")
    for (c, k), d in sorted(det["reps"].items(), key=lambda kv: (cases.index(kv[0][0]), kv[0][1])):
        for w, x in enumerate(d["waves"]):
            s = (f"  {c}-r{k} w{w}: before {x['n_before']}, leave {x['leave']}, arrive "
                 f"{x['arrive']}")
            if x["lat_leave"]:
                s += f", lat_leave {iv(x['lat_leave'])}"
            if x["lat_arrive"]:
                s += f", lat_arrive {iv(x['lat_arrive'])}"
            s += f", {'arrived' if x['arrived'] else 'NOT ARRIVED'}, stalls {len(x['stalls'])}"
            pr(s)
    reasons = []
    if fails:
        pr("DATA CHECKS FAILED:")
        for f in fails:
            pr(f"  {f}")
        reasons.append(f"data check: {fails[0]}" + (f" (+{len(fails) - 1} more)"
                                                     if len(fails) > 1 else ""))
    if ctrl:
        pr("CONTROLS THAT DID NOT FAIL:")
        for f in ctrl:
            pr(f"  {f}")
        for n in ("C1", "C2", "C3", "C4", "C5"):
            hit = [f for f in ctrl if f.startswith(n + " ")]
            if hit:
                reasons.append(f"control {n} did not fail ({len(hit)}x)")
    det["why"] = "\n".join(fails + ctrl)
    if reasons:
        return (*verdict(pr, 1, "FAIL", "; ".join(reasons)), det)
    pr("controls: C1 C2 C3 C4 C5 each failed as required")

    # the answers
    stalls = []
    words = []
    for c in cases:
        kd = case_kind(c)
        if kd[0] not in ("same", "sw"):
            continue
        _, A, B = kd
        xs = [(k, w, x) for k in range(REPS) for w, x in enumerate(det["reps"][(c, k)]["waves"])]
        for k, w, x in xs:
            for s in x["stalls"]:
                stalls.append((c, k, w, s))
        TA, TB = tol[A], tol[B]
        pause = min(max(TA["tq"], TB["tq"]), max(TA["tdm"], TB["tdm"])) * med(
            [x["dr_med"] for _, _, x in xs])
        a = {"pause": pause}
        det["answers"][c] = a
        pr(f"{c}: the smallest pause it could have seen {us(pause):.4f} us")
        if A == B:
            continue
        if not all(x["arrived"] for _, _, x in xs):
            a["word"] = "NOT ARRIVED"
            win = min(x["window_us"] for _, _, x in xs if not x["arrived"])
            a["window_us"] = win
            pr(f"  NOT ARRIVED: the latency is more than the window, {win:.1f} us after t0 + d_hi "
               f"(a repetition's last quarter not at {B}); a new pre-registered case with a "
               f"longer N is needed")
            words.append(f"{c} NOT ARRIVED")
            continue
        a["word"] = "LATENCY"
        for key in ("lat_leave", "lat_arrive", "lat_leave_t1", "lat_arrive_t1", "length"):
            ivs = [x[key] for _, _, x in xs]
            a[key] = (min(v[0] for v in ivs), med([(v[0] + v[1]) / 2 for v in ivs]),
                      max(v[1] for v in ivs))
        if all(x["leave_before_ret"] for _, _, x in xs):
            a["ret"] = "before"
        elif all(x["leave_after_ret"] for _, _, x in xs):
            a["ret"] = "after"
        else:
            a["ret"] = "unresolved"
        for key, label in (("lat_leave", "leave after t0"), ("lat_arrive", "arrive after t0"),
                           ("lat_leave_t1", "leave after t1"), ("lat_arrive_t1", "arrive after t1"),
                           ("length", "transition length")):
            lo, mid, hi = a[key]
            pr(f"  {label:>17}: {us(lo):10.2f} .. {us(hi):10.2f} us, median middle {us(mid):.2f}")
        pr(f"  the change starts {a['ret']} the write returns")
        words.append(f"{c} leave {us(a['lat_leave'][1]):.1f} us, arrive "
                     f"{us(a['lat_arrive'][1]):.1f} us, {a['ret']} the return")
        # reported: the shape of the change, the waves against each other, the write's length
        inter = [v for _, _, x in xs for v in x.get("inter", [])]
        nint = sum(1 for _, _, x in xs if x.get("inter"))
        pr(f"  reported: intervals off both levels between leave and arrive: {len(inter)} in "
           f"{nint}/{len(xs)} repetition-waves"
           + (f", q {min(inter):.3f}..{max(inter):.3f} (q_{A} {TA['q']:.3f}, q_{B} "
              f"{TB['q']:.3f})" if inter else "")
           + "; one step when only straddling intervals appear, a ramp when more")
        a["inter"] = inter
        for k in range(REPS):
            ws = det["reps"][(c, k)]["waves"]
            if len(ws) >= 2:
                d0, d1 = ws[0]["leave_r"], ws[1]["leave_r"]
                pr(f"  reported: r{k} leave of wave 1 against wave 0: "
                   f"{us(d1[0] - d0[1]):.2f} .. {us(d1[1] - d0[0]):.2f} us")
    det["stalls"] = stalls
    pr("stalls over every switch and B = A repetition (place against t0 in us; excess in us):")
    for c, k, w, s in stalls:
        pr(f"  {c}-r{k} w{w} interval {s['i']} {'+'.join(s['kinds'])}: place {iv(s['place'])}, "
           + ", ".join(f"excess ({kd}) {us(e):.3f}" for kd, e in s["excess"])
           + (f" ({s['dm_cycles']:.0f} cycles)" if s["dm_cycles"] is not None else ""))
    pr("reported, not judged: the edge temperature is in the runner's snapshots, not in these files")
    word = "SEEN" if stalls else "NONE"
    reason = (f"stall {word}" + (f": {len(stalls)} intervals" if stalls else "")
              + ("; " + "; ".join(words) if words else ""))
    return (*verdict(pr, 0, word, reason), det)


def find_files(dirs):
    names = {}
    for d in dirs:
        try:
            ents = sorted(os.listdir(d))
        except OSError as e:
            raise InputError(f"{d}: {e.strerror}")
        for fn in ents:
            if not fn.endswith(".bin"):
                continue
            p = os.path.join(d, fn)
            if fn in names:
                raise InputError(f"{fn} found twice: {names[fn]} and {p}")
            names[fn] = p
    return names


# ---------------------------------------------------------------- selftest (synthetic data)
#
# Times in TSC ticks (100 MHz). The clock f in s_memtime cycles per tick (MHz / 100). Each
# sample interval is W_SYN cycles of the wave's work (+ an integer noise in -3..3; m and r are
# the floors of the true counts, no other jitter). The noise is discrete with every value common,
# so each control sees its whole range: the assumption under which a tolerance that is the
# control's largest deviation is not exceeded by chance in the other runs (with a noise whose
# extremes are rare, e.g. Gaussian, or an r read jitter, the literal rules flag noise: false
# stalls, C2 and C3 failing; see the report of 2026-11-26). dm does not depend on the clock (run
# 1 repeated: the level 8516 or 8517 cycles at 1000, 1250 and 2000 alike); Amendment 2's level,
# one per wave, assumes it (an earlier model with 2 ticks per sample not clock-bound gave
# 8420 cycles at 1000 MHz and 8440 at 2000: with one level per wave, the part of a switch wave at
# its other clock is off its level by 20 cycles, a false stall (dm)). A repetition's level can be
# moved by a constant (ov lvl: cycles added to every interval, both waves; ov i2: to interval 2
# alone), as run 1 repeated moved it by a cycle from one repetition to the next. The wave advances
# only while the clock runs and the wave is not held; m counts the clock (held or not), r the time. N is
# SYN_N = 1024 per wave (not 131072: the rules depend on N only through 3N/4 and S), 2 waves,
# 5 repetitions, 16 brackets, the write at about sample N/4.

SYN_N = 1024
F_SYN = {1000: 10.0, 1250: 12.5, 2000: 19.81}
W_SYN = 8400.0
RTT = 3000.0
WRITE_LEN = 20000.0
LAT = 30000.0
MARKER = 0xA5A5A5A5
ALL_CASES = [c for n in sorted(RUNS) for c in RUNS[n]]
INF = float("inf")


class Curve:
    """The clock f(t) (piecewise constant from events) and the wave's work rate (f, or 0 while
    held)."""
    def __init__(self, f0, events, holds=()):
        ev = sorted(events)
        self.ct = [0.0] + [t for t, _ in ev]
        self.cf = [f0] + [f for _, f in ev]
        self.cm = [0.0]
        for i in range(1, len(self.ct)):
            self.cm.append(self.cm[-1] + self.cf[i - 1] * (self.ct[i] - self.ct[i - 1]))
        pts = sorted(set(self.ct + [a for a, _ in holds] + [a + d for a, d in holds]))
        self.wt = pts
        self.wr = [0.0 if any(a <= p < a + d for a, d in holds) else self.f_at(p) for p in pts]

    def f_at(self, t):
        return self.cf[bisect_right(self.ct, t) - 1]

    def m_at(self, t):
        i = bisect_right(self.ct, t) - 1
        return self.cm[i] + self.cf[i] * (t - self.ct[i])

    def advance(self, t, W):
        i = bisect_right(self.wt, t) - 1
        while True:
            rate = self.wr[i]
            end = self.wt[i + 1] if i + 1 < len(self.wt) else INF
            if rate > 0:
                need = W / rate
                if t + need <= end:
                    return t + need
                W -= rate * (end - t)
            t = end
            i += 1


def synth_rep(case, k, seed=1, **ov):
    """One repetition's file bytes and its truth. ov: f0 (start clock), events [(dt from t0, f)],
    lat, holds [(dt from t0, duration, wave)], extra {interval: cycles} (a stall case's default
    {S + 1: 21 E}), lvl (cycles added to every interval), i2 (cycles added to interval 2), bump
    (wave, sample, cycles), rate, r_off, rq (the r step: every r read rounded down to a multiple
    of it, the board's 4 ticks; default 1), jit (the work's per-interval noise, -jit..jit cycles;
    default 3; 0 is the board's dm, constant to a cycle), rj (each r read late by 0..rj ticks,
    uniform; default 0), gauss (dm's Gaussian sigma in cycles, in place of jit; with it each r
    read 0..3 ticks late unless gr), gr (each r read with a Gaussian error of this sigma, ticks),
    head ({interval: cycles} added, Amendment 4's start transient), polls (visible), od1, od5,
    write_len. A stall case's E is its name's."""
    kind, A, B = case_kind(case)
    rnd = random.Random(f"{seed}/{case}/{k}")
    N = SYN_N
    f0 = ov.get("f0", F_SYN[A])
    write = kind in ("same", "sw")
    S = N // 2 if kind == "stall" else NO_STALL
    E = case_e(case) if kind == "stall" else 0
    T = 1.0e7 * (k + 1) + rnd.uniform(0, 1000)
    t_sub = T + 60000
    ts = [t_sub + 2000 + 37 * w for w in range(2)]
    t0 = ts[0] + (N // 4) * W_SYN / f0 + rnd.uniform(0, 900)
    t1 = t0 + ov.get("write_len", WRITE_LEN) * (1 + rnd.uniform(0, 0.1))
    if "events" in ov:
        events = [(t0 + dt, f) for dt, f in ov["events"]]
    elif kind == "sw":
        events = [(t0 + ov.get("lat", LAT) + rnd.uniform(0, 2000), F_SYN[B])]
    else:
        events = []
    holds = ov.get("holds", [])
    extra = dict(ov.get("extra", {S + 1: CYC_PER_ITER * E} if kind == "stall" else {}))
    extra[2] = extra.get(2, 0) + ov.get("i2", 0)
    for i, v in ov.get("head", {}).items():
        extra[i] = extra.get(i, 0) + v
    lvl = ov.get("lvl", 0)
    rate = ov.get("rate", 1.0)
    gauss = ov.get("gauss", 0)
    gr = ov.get("gr", 0)
    r_off = ov.get("r_off", 3_000_000_000)
    m_off = 70_000_000_000
    clk = Curve(f0, events)

    rq = ov.get("rq", 1)
    jit = ov.get("jit", 3)
    rj = ov.get("rj", 0)

    def rr(t):
        v = int(r_off + rate * t + (rnd.gauss(0, gr) if gr else rnd.random() * 3 if gauss else 0)
                + (rnd.uniform(0, rj) if rj else 0))
        return v - v % rq

    waves, times0, t_end = [], None, 0.0
    for w in range(2):
        cur = Curve(f0, events, [(t0 + a, d) for a, d, ww in holds if ww == w])
        t = ts[w]
        times = [t]
        for i in range(1, N):
            t = cur.advance(t, W_SYN + (rnd.gauss(0, gauss) if gauss else rnd.randint(-jit, jit))
                            + lvl + extra.get(i, 0))
            times.append(t)
        m = [int(m_off + clk.m_at(x)) for x in times]
        r = [rr(x) for x in times]
        if "bump" in ov and ov["bump"][0] == w:
            m[ov["bump"][1]] += ov["bump"][2]
        waves.append((m, r))
        times0 = times0 or times
        t_end = max(t_end, times[-1])
    t_fence = t_end + 3000
    brs = []
    for base in (T, t_fence + 20000):
        for j in range(8):
            ta = base + j * 6000
            te = ta + rnd.uniform(400, RTT - 400)
            tb = ta + RTT + rnd.uniform(0, 200)
            brs.append((int(ta), rr(te), int(m_off + clk.m_at(te)), int(tb) + 1))
    polls = []
    p = t_sub + 1000
    while p < t_fence:
        if ov.get("polls", True):
            kk = bisect_right(times0, p + 40) - 1     # written within [t_p0, t_p1]
        else:
            kk = -1
        polls.append((int(p), kk, int(p + 80)))
        p += 15000
    od1 = ov.get("od1", OD_MV)
    od5 = ov.get("od5", OD_MV if write else 0)
    hdr = struct.pack(HDR_FMT, FILE_MAGIC, VERSION, A, B, FLAGS[kind], N, 400, 2, S, E, 100, 500,
                      len(brs), len(polls), od1, od5, MARKER, 0, 0, 0, int(t_sub),
                      int(t0) if write else 0, int(t1) if write else 0, int(t_fence))
    body = [hdr] + [struct.pack(BR_FMT, *b) for b in brs] + [struct.pack(POLL_FMT, *pl)
                                                           for pl in polls]
    for w, (m, r) in enumerate(waves):
        body.append(struct.pack("<16I", SHADER_MAGIC, 0x100 * (w + 1) + 0x12, w, N, 400, S, E,
                                *([0] * 9)))
        s = array("Q", bytes(16 * N))
        s[0::2] = array("Q", m)
        s[1::2] = array("Q", r)
        if BIG:
            s.byteswap()
        body.append(s.tobytes())
    truth = {"t0": int(t0), "t1": int(t1), "events": [(e - int(t0), f) for e, f in events],
             "holds": holds, "d": r_off}
    return b"".join(body), truth


# the base data: polls invisible in same-2000 (the epoch from the brackets alone), one write
# repetition with OD_VDDC not read after step 5 (0: no read, not judged)
BASE_OV = {("same-2000", k): {"polls": False} for k in range(REPS)}
BASE_OV[("sw-1000-1250", 2)] = {"od5": 0}
_CACHE = {}


def build(d, spec):
    """spec: {"all": ov, (case, k): ov, "post": [(case, k, fn)], "delete": [(case, k)]}."""
    truths = {}
    for c in ALL_CASES:
        for k in range(REPS):
            ov = dict(BASE_OV.get((c, k), {}))
            ov.update(spec.get("all", {}))
            ov.update(spec.get((c, k), {}))
            key = (c, k, repr(sorted(ov.items())))
            if key not in _CACHE:
                _CACHE[key] = synth_rep(c, k, **ov)
            data, truths[(c, k)] = _CACHE[key]
            for pc, pk, fn in spec.get("post", []):
                if (pc, pk) == (c, k):
                    data = fn(data)
            for pc, pk, nm in spec.get("copy", []):
                if (pc, pk) == (c, k):
                    with open(os.path.join(d, nm), "wb") as f:
                        f.write(data)
            if (c, k) in spec.get("delete", []):
                continue
            with open(os.path.join(d, f"{c}-r{k}.bin"), "wb") as f:
                f.write(data)
    return truths


def poke(b, off, fmt, *val):
    n = struct.calcsize(fmt)
    return b[:off] + struct.pack(fmt, *val) + b[off + n:]


def wave_off(b, w):
    N, nb, npl = (struct.unpack_from("<I", b, 4 * i)[0] for i in (5, 12, 13))
    return HDR_SIZE + BR_SIZE * nb + POLL_SIZE * npl + w * (WAVE_HDR + SAMPLE * N)


def sample_off(b, w, i):
    return wave_off(b, w) + WAVE_HDR + SAMPLE * i


def swap_m(b, w, i):
    o1, o2 = sample_off(b, w, i), sample_off(b, w, i + 1)
    m1, m2 = b[o1:o1 + 8], b[o2:o2 + 8]
    return b[:o1] + m2 + b[o1 + 8:o2] + m1 + b[o2 + 8:]


def shift_r(b, w, i, dt):
    """Sample i of wave w read dt ticks later (dt < 0: earlier)."""
    o = sample_off(b, w, i) + 8
    return poke(b, o, "<Q", struct.unpack_from("<Q", b, o)[0] + dt)


def stop_r(b, w, i, dt):
    """A clock stop of dt ticks in interval i of wave w: samples i .. N-1 read dt ticks later."""
    N = struct.unpack_from("<I", b, 20)[0]
    for j in range(i, N):
        b = shift_r(b, w, j, dt)
    return b


def set_t1_window(b, delta):
    """t1 = r(sample 3N/4 of wave 0) - d_hi + delta (d_hi from the brackets alone)."""
    nb = struct.unpack_from("<I", b, 48)[0]
    N = struct.unpack_from("<I", b, 20)[0]
    hi = min(struct.unpack_from(BR_FMT, b, HDR_SIZE + BR_SIZE * j)[1]
             - struct.unpack_from(BR_FMT, b, HDR_SIZE + BR_SIZE * j)[0] for j in range(nb))
    r34 = struct.unpack_from("<Q", b, sample_off(b, 0, 3 * N // 4) + 8)[0]
    return poke(b, 96, "<Q", r34 - hi + delta)


def first_poll_seen(b):
    nb, npl = (struct.unpack_from("<I", b, 4 * i)[0] for i in (12, 13))
    for j in range(npl):
        o = HDR_SIZE + BR_SIZE * nb + POLL_SIZE * j
        if struct.unpack_from("<q", b, o + 8)[0] >= 0:
            return o
    raise AssertionError("no poll saw a sample")


def shift_after_brackets(b, dt):
    """Move the after-sampler brackets' TSC stamps by dt: a TSC that ran at another rate."""
    nb = struct.unpack_from("<I", b, 48)[0]
    for j in range(nb // 2, nb):
        o = HDR_SIZE + BR_SIZE * j
        ta, re_, me, tb = struct.unpack_from(BR_FMT, b, o)
        b = b[:o] + struct.pack(BR_FMT, ta + dt, re_, me, tb + dt) + b[o + BR_SIZE:]
    return b


def drop_two_brackets(b):
    """Remove bracket 7 (the last before) and 15 (the last after) and say nb = 14: a file
    consistent in its size, with fewer brackets than the design's."""
    o7, o15 = HDR_SIZE + BR_SIZE * 7, HDR_SIZE + BR_SIZE * 15
    b = b[:o7] + b[o7 + BR_SIZE:o15] + b[o15 + BR_SIZE:]
    return poke(b, 48, "<I", 14)


def m_from_r(b):
    """C4 passing: every bracket's m_e a constant-rate counter (r_e + a constant)."""
    nb = struct.unpack_from("<I", b, 48)[0]
    for j in range(nb):
        o = HDR_SIZE + BR_SIZE * j
        ta, re_, me, tb = struct.unpack_from(BR_FMT, b, o)
        b = b[:o] + struct.pack(BR_FMT, ta, re_, re_ + 12345, tb) + b[o + BR_SIZE:]
    return b


def independent(d):
    """The pre-registered rules computed again from the raw files with nothing of judge()'s
    (its own reader, sample by sample): the tolerances (Amendment 2's for dm), every write
    repetition's leave, arrive, latency intervals and stall list (against the wave's level), C3's
    X(E) per clock."""
    def rd(path):
        b = open(path, "rb").read()
        h = struct.unpack("<20I", b[:80])
        t0, t1 = struct.unpack("<QQ", b[88:104])
        N, nb, npl = h[5], h[12], h[13]
        o = 112
        brs = [struct.unpack("<QQQQ", b[o + 32 * j:o + 32 * j + 32]) for j in range(nb)]
        o += 32 * nb
        pls = [struct.unpack("<QqQ", b[o + 24 * j:o + 24 * j + 24]) for j in range(npl)]
        o += 24 * npl
        ws = []
        for w in range(h[7]):
            o += 64
            ms, rs = [], []
            for i in range(N):
                mm, rv = struct.unpack("<QQ", b[o + 16 * i:o + 16 * i + 16])
                ms.append(mm)
                rs.append(rv)
            o += 16 * N
            ws.append((ms, rs))
        return {"N": N, "S": h[8], "E": h[9], "t0": t0, "t1": t1, "brs": brs, "pls": pls,
                "ws": ws}

    def ivl(ms, rs, R):
        """(dm, dr, q) per interval, q = (dm - L + R) / dr, L the wave's level (Amendment 3)."""
        L = statistics.median([ms[i] - ms[i - 1] for i in range(1, len(ms))])
        return [(ms[i] - ms[i - 1], rs[i] - rs[i - 1],
                 (ms[i] - ms[i - 1] - L + R) / (rs[i] - rs[i - 1])) for i in range(1, len(ms))]

    def levelof(ms):
        dd = [ms[i] - ms[i - 1] for i in range(1, len(ms))]     # dd[i - 1] is interval i
        return dd, statistics.median(dd)

    tl, c3 = {}, {}
    ctl = [w for P in CLOCKS for k in range(REPS)
           for w in rd(os.path.join(d, f"ctl-{P}-r{k}.bin"))["ws"]]
    R = statistics.median([levelof(ms)[1] for ms, rs in ctl])
    s = 0                                   # Amendment 3's r step: every dr of the ctl cases
    for ms, rs in ctl:
        for i in range(1, len(rs)):
            s = math.gcd(s, rs[i] - rs[i - 1])
    for P in CLOCKS:
        qq = []                             # (q, numerator, dr) of every interval past the head
        for k in range(REPS):
            f = rd(os.path.join(d, f"ctl-{P}-r{k}.bin"))
            for ms, rs in f["ws"]:
                L = levelof(ms)[1]
                qq += [(c, a - L + R, b) for i, (a, b, c) in enumerate(ivl(ms, rs, R), 1)
                       if i > HEAD]
        qP = statistics.median([c for c, _, _ in qq])
        levels, dev, xs = [], [], {}
        for c in [f"ctl-{P}"] + [c for c in ALL_CASES if c.startswith(f"stall-{P}")]:
            for k in range(REPS):
                f = rd(os.path.join(d, f"{c}-r{k}.bin"))
                st = c.startswith("stall")
                for ms, rs in f["ws"]:
                    dd, L = levelof(ms)
                    levels.append(L)
                    dev += [(abs(v - L) + 1) / L for i, v in enumerate(dd, 1)
                            if i > HEAD and not (st and i == f["S"] + 1)]
                    if st:
                        xs.setdefault(f["E"], []).append(dd[f["S"]] - L)
        tl[P] = (qP, max(max(abs(n / (b - s) / qP - 1), abs(n / (b + s) / qP - 1))
                         for _, n, b in qq), statistics.median(levels), max(dev))
        if xs:
            c3[P] = {e: statistics.median(v) for e, v in xs.items()}
    res = {}
    for c in ALL_CASES:
        kind, A, B = case_kind(c)
        if kind not in ("same", "sw"):
            continue
        qa, ta, da, tda = tl[A]
        qb, tb, db, tdb = tl[B]
        for k in range(REPS):
            f = rd(os.path.join(d, f"{c}-r{k}.bin"))
            lo = max(re_ - tb_ for ta_, re_, me, tb_ in f["brs"])
            hi = min(re_ - ta_ for ta_, re_, me, tb_ in f["brs"])
            for t_p0, kk, t_p1 in f["pls"]:
                if kk >= 0:
                    lo = max(lo, f["ws"][0][1][kk] - t_p1)
            t0, t1 = f["t0"], f["t1"]
            out = []
            for ms, rs in f["ws"]:
                iv_ = ivl(ms, rs, R)         # iv_[i - 1] is interval i
                L = levelof(ms)[1]
                aft = [i for i in range(1, f["N"]) if rs[i] > t0 + lo]
                lv = next((i for i in aft if abs(iv_[i - 1][2] / qa - 1) > ta), None)
                ar = next((i for i in reversed(aft) if abs(iv_[i - 1][2] / qb - 1) > tb), None)
                if ar is None and A != B:
                    ar = aft[0] - 1
                st = []
                for i in aft:
                    dm_, dr_, q_ = iv_[i - 1]
                    e = []
                    if q_ < min(qa, qb) * (1 - max(ta, tb)):
                        e.append(("q", dr_ - (dm_ - L + R) / min(qa, qb)))
                    if dm_ / L - 1 > max(tda, tdb):
                        e.append(("dm", (dm_ - L) / q_))
                    if e:
                        st.append((i, e, (rs[i - 1] - t0 - hi, rs[i] - t0 - lo)))
                y = {"leave": lv, "arrive": ar, "stalls": st, "arrived": abs(statistics.median(
                    [iv_[i - 1][2] for i in range(3 * f["N"] // 4 + 1, f["N"])]) / qb - 1) <= tb}
                for nm, x0 in (("", t0), ("_t1", t1)):
                    y["lat_leave" + nm] = None if lv is None else (rs[lv - 1] - x0 - hi,
                                                                   rs[lv] - x0 - lo)
                    y["lat_arrive" + nm] = None if ar is None else (rs[ar - 1] - x0 - hi,
                                                                    rs[ar] - x0 - lo)
                y["length"] = None if lv is None or ar is None else (rs[ar - 1] - rs[lv],
                                                                     rs[ar] - rs[lv - 1])
                y["ret"] = None if lv is None else (rs[lv] <= t1 + lo, rs[lv - 1] >= t1 + hi)
                out.append(y)
            res[(c, k)] = out
    return tl, res, c3


def compare(det, ind):
    tl, res, c3 = ind
    bad = []
    for P, X in c3.items():
        got = det["c3"].get(P, {}).get("X")
        if got != X:
            bad.append(f"C3 {P}: X {got} != {X}")
    for P in CLOCKS:
        T = det["tol"].get(P)
        if T is None:
            bad.append(f"tolerance {P} missing")
            continue
        for a, b, nm in zip((T["q"], T["tq"], T["dmn"], T["tdm"]), tl[P],
                            ("q", "tol_q", "dm_nom", "tol_dm")):
            if abs(a - b) > 1e-12 * max(1.0, abs(b)):
                bad.append(f"{P} {nm} {a!r} != {b!r}")
    for key, out in res.items():
        ws = det["reps"].get(key, {}).get("waves", [])
        if len(ws) != len(out):
            bad.append(f"{key}: {len(ws)} waves judged, {len(out)} recomputed")
            continue
        for w, (x, y) in enumerate(zip(ws, out)):
            for nm in ("leave", "arrive", "lat_leave", "lat_arrive", "lat_leave_t1",
                       "lat_arrive_t1", "length", "arrived"):
                if x[nm] != y[nm]:
                    bad.append(f"{key} w{w} {nm} {x[nm]} != {y[nm]}")
            if y["ret"] is not None and (x["leave_before_ret"], x["leave_after_ret"]) != y["ret"]:
                bad.append(f"{key} w{w} before / after the return {y['ret']}")
            a = [(s["i"], [(kd, round(e, 9)) for kd, e in s["excess"]], s["place"])
                 for s in x["stalls"]]
            b = [(i, [(kd, round(e, 9)) for kd, e in ex], pl) for i, ex, pl in y["stalls"]]
            if a != b:
                bad.append(f"{key} w{w} stalls {a[:2]} != {b[:2]}")
    # the answers over all repetitions and waves of each transition
    for c in sorted({k[0] for k in res}):
        ys = [y for k in range(REPS) for y in res[(c, k)]]
        a = det["answers"].get(c, {})
        kind, A, B = case_kind(c)
        if A == B:
            continue
        if not all(y["arrived"] for y in ys):
            if a.get("word") != "NOT ARRIVED":
                bad.append(f"{c}: {a.get('word')}, not NOT ARRIVED")
            continue
        for nm in ("lat_leave", "lat_arrive", "lat_leave_t1", "lat_arrive_t1", "length"):
            v = [y[nm] for y in ys]
            want = (min(x[0] for x in v), statistics.median([(x[0] + x[1]) / 2 for x in v]),
                    max(x[1] for x in v))
            if a.get(nm) != want:
                bad.append(f"{c} {nm} {a.get(nm)} != {want}")
        ret = ("before" if all(y["ret"][0] for y in ys) else
               "after" if all(y["ret"][1] for y in ys) else "unresolved")
        if a.get("ret") != ret:
            bad.append(f"{c} the return {a.get('ret')} != {ret}")
    return bad


def truth_latency(det, truths, cases):
    """The known latency inside its reported interval: leave around the first clock event, arrive
    around the last (slack: the r read's 3-tick jitter, and the part of an interval a change can
    hide in while the straddling q stays within tolerance, tol_q / abs(q_B / q_A - 1) of it)."""
    bad = []
    for c in cases:
        kind, A, B = case_kind(c)
        if kind != "sw":
            continue
        TA, TB = det["tol"][A], det["tol"][B]
        for k in range(REPS):
            ev = truths[(c, k)]["events"]
            for w, x in enumerate(det["reps"][(c, k)]["waves"]):
                for nm, tc in (("lat_leave", ev[0][0]), ("lat_arrive", ev[-1][0])):
                    lo, hi = x[nm]
                    slack = 3 + 2 * x["dr_med"] * max(TA["tq"], TB["tq"]) / abs(TB["q"] / TA["q"] - 1)
                    if not lo - slack <= tc <= hi + slack:
                        bad.append(f"{c}-r{k} w{w} {nm} {iv(x[nm])} misses the truth {us(tc):.2f}")
                    if hi - lo > 2 * x["dr_med"] + det["reps"][(c, k)]["ep"]["w"]:
                        bad.append(f"{c}-r{k} w{w} {nm} wider than an interval plus w")
    return bad


def check_stalls(det, want):
    """want: [(case, rep, wave, kind, start from t0, duration[, cycles])]: exactly these, each
    one interval whose place holds the pause and whose excess is the pause's length within 10
    ticks; with cycles (a stall (dm)), its excess dm_i - lvl within 8 cycles of them (the
    per-interval noise of -3..3 cycles and the floors of m: at most 5 off the level)."""
    got = det.get("stalls", [])
    bad = []
    if len(got) != len(want):
        bad.append(f"{len(got)} stalls, expected {len(want)}")
    for c, k, w, kind, t, dur, *cyc in want:
        hit = [s for cc, kk, ww, s in got if (cc, kk, ww) == (c, k, w)]
        if len(hit) != 1 or hit[0]["kinds"] != (kind,):
            bad.append(f"{c}-r{k} w{w}: {[(s['i'], s['kinds']) for s in hit]}, expected one {kind}")
            continue
        s = hit[0]
        if not (s["place"][0] - 3 <= t and t + dur <= s["place"][1] + 3):
            bad.append(f"{c}-r{k} w{w}: place {iv(s['place'])} does not hold the pause")
        if abs(s["excess"][0][1] - dur) > 10:
            bad.append(f"{c}-r{k} w{w}: excess {s['excess'][0][1]:.1f}, the pause {dur}")
        if cyc and abs(s["dm_cycles"] - cyc[0]) > 8:
            bad.append(f"{c}-r{k} w{w}: excess {s['dm_cycles']} cycles, the pause {cyc[0]}")
    return bad


def check_extra(det, ex):
    """One extra check of a selftest case: ("stalls", want) check_stalls; ("tolcyc", c) every
    tol_dm(P) x dm_nom(P) at most c cycles (a moved level not taken into the tolerance); ("only",
    [condition ...]) the FAIL is C3's alone, each line naming one of these conditions; ("c3ab", a,
    b) at 1000 and 2000 every X(E) within t of a E + b, the slope within 2 t / 800 of a and the
    offset within 2 t of b (X(400) off by t and 400 times the slope's error)."""
    if not isinstance(ex, tuple):
        return []
    bad = []
    if ex[0] == "stalls":
        bad += check_stalls(det, ex[1])
    elif ex[0] == "tolcyc":
        for P, T in det["tol"].items():
            if T["tdm"] * T["dmn"] > ex[1]:
                bad.append(f"tol_dm({P}) {T['tdm'] * T['dmn']:.2f} cycles > {ex[1]}")
    elif ex[0] == "only":
        c3 = [f for f in det["ctrl"] if f.startswith("C3 ")]
        if det["fails"] or len(c3) != len(det["ctrl"]) or not c3:
            bad.append(f"not C3 alone: {(det['fails'] + det['ctrl'])[:2]}")
        bad += [f"another condition: {f[:120]}" for f in c3
                if not any(f"MHz: {n}" in f for n in ex[1])]
    elif ex[0] == "c3ab":
        for P in STALL_P:
            c = det["c3"].get(P, {})
            if "a" not in c:
                bad.append(f"C3 {P}: no slope")
                continue
            t = c["t"]
            for E, x in c["X"].items():
                if abs(x - (ex[1] * E + ex[2])) > t:
                    bad.append(f"C3 {P}: X({E}) {x}, not {ex[1]} E + {ex[2]} within t {t:.2f}")
            if abs(c["a"] - ex[1]) > 2 * t / 800 or abs(c["b"] - ex[2]) > 2 * t:
                bad.append(f"C3 {P}: a {c['a']:.4f}, b {c['b']:.2f}")
    return bad


def gaussian_noise_bound(seeds=range(1, 21), need=16):
    """The noise-bound check sees unbounded noise: control noise with a Gaussian tail (dm sigma
    20 cycles, each r read with a Gaussian error of sigma 7 ticks), every other case bounded.
    For an iid continuous noise the held-out 40 % has the larger maximum with probability 2 / 5
    per clock and measure, so one run is caught with probability about 1 - 0.6^6 = 0.95 (6
    clock-measure pairs, taken as independent). Amendment 4's step (one cycle for dm, one r step
    for q, 1 tick here) lowers that: a held-out maximum must now beat the train one by more than
    a step, so the check is blind to a tail finer than its reader's step, and the control's
    tails are made wide against the step (sigma 20 steps for dm, about 10 for dr); seeds 1-30
    caught 27 when this was written (seeds 1-10 alone 7). Over 20 seeds at least 16 FAILs are
    required (the design's 8 of 10 ratio). Before Amendment 4: dm sigma 2 cycles and an r
    jitter of 0..3 ticks, 10 seeds, at least 8. Each FAIL must be this check's own."""
    hit, other = 0, []
    for sd in seeds:
        with tempfile.TemporaryDirectory(prefix="clksw_judge_") as d:
            build(d, {(f"ctl-{P}", k): {"gauss": 20, "gr": 7, "seed": sd} for P in CLOCKS
                      for k in range(REPS)})
            code, word, reason, det = judge([d], out=io.StringIO())
        caught = code == 1 and "the noise is not bounded at this sample size" in det.get("why", "")
        hit += caught
        if code == 1 and not caught:
            other.append(sd)
    ok = hit >= need and not other
    print(f"{'ok' if ok else 'FAIL'}: the noise-bound check with Gaussian-tailed control noise: "
          f"FAIL in {hit} of {len(seeds)} seeds (at least {need} required)"
          + (f"; a FAIL of another kind at seeds {other}" if other else ""))
    return ok


def selftest():
    N = SYN_N
    lat_late = 0.72 * N * W_SYN / F_SYN[1000]       # the change after sample 0.97 N
    B = "sw-1000-2000"
    S1 = N // 2 + 1                                 # the stall interval S + 1
    T100 = {("ctl-1000", 0): {"extra": {300: 100}}}    # tol_dm(1000) about 100 cycles
    # the board's model (Amendment 3): dm constant to a cycle, each r read 0..8 ticks late and
    # rounded down to a multiple of 4 (2026-11-27: every dr a multiple of 4, dr 416-428 at 2000)
    BOARD = {"all": {"rq": 4, "jit": 0, "rj": 8}}
    BOARD_EXACT = {"all": {"rq": 4, "jit": 0, "rj": 0}}     # every r read on time

    def mrg(*ds):
        out = {}
        for x in ds:
            out.update(x)
        return out

    def c3x(P, e4, e8, e12):
        """The three stall cases at P with these excesses at S + 1 (every repetition)."""
        return {(c, k): {"extra": {S1: e}} for c, e in zip(stall_cases(P), (e4, e8, e12))
                for k in range(REPS)}

    cases = [
        # (name, spec, exit, word, needles in the reason / why, extra check)
        ("step changes, no stall", {}, 0, "NONE", ("sw-1000-2000 leave",), "truth"),
        ("the noise-bound check holds with bounded noise", {}, 0, "NONE", (), "bound"),
        ("the noise-bound check: a held-out slow interval (dm + 50 cycles, q unchanged)",
         {("ctl-1000", 3): {"extra": {400: 50}}}, 1, "FAIL",
         ("not bounded at this sample size: 1000 MHz, dm",), None),
        ("the noise-bound check: a held-out clock stop of 5 ticks (q, dm unchanged)",
         {("ctl-1250", 4): {"events": [(100000, 0.0), (100005, 12.5)]}}, 1, "FAIL",
         ("not bounded at this sample size: 1250 MHz, q",), None),
        ("the change before the write returns", {(B, k): {"lat": 2000} for k in range(REPS)},
         0, "NONE", ("before the return",), "truth"),
        ("a ramp through 1500 MHz", {(B, k): {"events": [(LAT, 15.0), (LAT + 20000, F_SYN[2000])]}
                                     for k in range(REPS)}, 0, "NONE", (), "ramp"),
        ("a pause with the clock stopped (stall q), one repetition",
         {("sw-2000-1000", 2): {"events": [(LAT, 10.0), (150000, 0.0), (151500, 10.0)]}},
         0, "SEEN", ("stall SEEN: 2 intervals",),
         ("stalls", [("sw-2000-1000", 2, 0, "q", 150000, 1500),
                     ("sw-2000-1000", 2, 1, "q", 150000, 1500)])),
        ("the same pause in the board's model, its repetition's level 2 cycles up: the "
         "excess on the level-free numerator (the recomputation compares it)",
         mrg(BOARD, {("sw-2000-1000", 2): {"events": [(LAT, 10.0), (150000, 0.0),
                                                      (151500, 10.0)], "lvl": 2}}), 0, "SEEN", ("stall SEEN: 2 intervals",),
         ("stalls", [("sw-2000-1000", 2, 0, "q", 150000, 1500),
                     ("sw-2000-1000", 2, 1, "q", 150000, 1500)])),
        ("C3 in the board's model: stall-1000 (E = 400) one cycle up in every repetition (0.1 "
         "tick): each x against its own level, 21 E (against dm_nom X(400) would be 1 off, t 0)",
         mrg(BOARD, {("stall-1000", k): {"lvl": 1} for k in range(REPS)}), 0, "NONE", (),
         ("c3ab", 21, 0)),
        ("Amendment 3's premise at exactly one step: one write repetition 10 cycles up (1.000 "
         "tick at 1000 MHz, the r step 1)", {("same-1000", 2): {"lvl": 10}}, 1, "FAIL",
         ("the levels' spread is visible in dr: 10 cycles = 1.000 ticks",), None),
        ("(g) a pause with the wave held (stall dm), B = A, one wave, its repetition's level 10 "
         "cycles up (the board's model): at its place, its excess against the level",
         mrg(BOARD, {("same-1000", 3): {"holds": [(100000, 600, 1)], "lvl": 10}}), 0, "SEEN",
         ("stall SEEN: 1 ",), ("stalls", [("same-1000", 3, 1, "dm", 100000, 600, 6000)])),
        ("(h) Amendment 3: the board's model, the write repetitions of sw-1000-2000, same-2000 and "
         "sw-2000-1000 one cycle up (2026-11-27's 8517 against 8516): no false leave, arrive or "
         "C2", mrg(BOARD, {(c, k): {"lvl": 1} for c in (B, "same-2000", "sw-2000-1000")
                           for k in range(REPS)}), 0, "NONE", ("stall NONE",), "truth"),
        ("Amendment 3's premise: one write repetition 15 cycles up, every r read (1.5 ticks at "
         "1000 MHz, the r step 1)", {("same-1000", 2): {"lvl": 15}}, 1, "FAIL",
         ("the levels' spread is visible in dr: 15 cycles",), None),
        ("a pause with the wave held after 1000 -> 2000 (stall dm against the wave's level)",
         {(B, 3): {"holds": [(150000, 600, 0)]}}, 0, "SEEN", ("stall SEEN: 1 ",),
         ("stalls", [(B, 3, 0, "dm", 150000, 600, 600 * F_SYN[2000])])),
        ("(a) per-repetition levels, the board's model: ctl and stall repetitions 1 and 3 one "
         "cycle up (the stall cases' interval 2 two), two write repetitions two up: no stall, C3 "
         "holds, tol_dm not widened (1 cycle; against dm_nom it would be 2)",
         mrg(BOARD, {(c, k): {"lvl": 1, "i2": 1 if c[:3] == "sta" else 0} for c in ALL_CASES
                     if c[:3] in ("ctl", "sta") for k in (1, 3)},
             {("same-1000", 2): {"lvl": 2}, (B, 1): {"lvl": 2}}),
         0, "NONE", ("stall NONE",), [("stalls", []), ("tolcyc", 1.5)]),
        ("(a2) Amendment 4: the same with the stall repetitions 1 and 3 two cycles up, beyond "
         "tol_dm (one cycle) against dm_nom: C3 searches each against its own level: no stall, "
         "C3 holds",
         mrg(BOARD, {(c, k): {"lvl": 2} for c in ALL_CASES if c[:3] == "sta" for k in (1, 3)}),
         0, "NONE", ("stall NONE",), [("stalls", []), ("tolcyc", 1.000001)]),
        ("(i) Amendment 4: the board's model with 2026-11-27's start transient (interval 1 two "
         "cycles low, interval 2 one high) in every write repetition and in the held-out ctl and "
         "stall repetitions 3-4 alone: no stall, no false leave or C2, the noise bound and the "
         "head premise hold, tol_dm one cycle (the counter's step; with the head it would be 3)",
         mrg(BOARD, {(c, k): {"head": {1: -2, 2: 1}} for c in ALL_CASES for k in range(REPS)
                     if c[:3] in ("sam", "sw-") or k >= TRAIN_REPS}),
         0, "NONE", ("stall NONE",), [("stalls", []), ("tolcyc", 1.000001)]),
        ("(j) Amendment 4's head premise, the board's model: the transient one interval longer "
         "in a train repetition (ctl-1250-r1 interval 3 one cycle low; it would widen tol_dm, "
         "not fail the noise bound)",
         mrg(BOARD, {("ctl-1250", 1): {"head": {1: -2, 2: 1, 3: -1}}}), 1, "FAIL",
         ("Amendment 4's head premise: the start transient reaches interval 3 at 1250 MHz",), None),
        ("(j2) Amendment 4's head premise, jit 3: ctl-1000-r1 interval 3 ten cycles up (beyond "
         "every later interval's 3)", {("ctl-1000", 1): {"head": {3: 10}}}, 1, "FAIL",
         ("Amendment 4's head premise: the start transient reaches interval 3 at 1000 MHz",), None),
        ("(i2) Amendment 4: a transient beyond every tolerance, the board's model: interval 1 "
         "400 cycles up and interval 2 five in every repetition of every case: outside every "
         "rule (C3 searches past the head, the head premise from interval 3)",
         mrg(BOARD, {(c, k): {"head": {1: 400, 2: 5}} for c in ALL_CASES for k in range(REPS)}),
         0, "NONE", ("stall NONE",), [("stalls", []), ("tolcyc", 1.000001)]),
        ("(i3) Amendment 4: the same interval 1, 400 cycles up, in the held-out ctl and stall "
         "repetitions 3-4 alone: neither tolerance nor the noise bound reads it",
         mrg(BOARD, {(c, k): {"head": {1: 400}} for c in ALL_CASES for k in range(TRAIN_REPS, REPS)
                     if c[:3] in ("ctl", "sta")}),
         0, "NONE", ("stall NONE",), "bound"),
        ("(l) Amendment 4's cycle step: the board's model, one held-out interval one cycle up "
         "(ctl-2000-r3 wave 0, 600): at the train tolerance's edge, the noise bound holds",
         mrg(BOARD, {("ctl-2000", 3): {"extra": {600: 1}}}), 0, "NONE", ("stall NONE",), "bound"),
        ("(l2) Amendment 4's cycle step: the same interval two cycles up: beyond it",
         mrg(BOARD, {("ctl-2000", 3): {"extra": {600: 2}}}), 1, "FAIL",
         ("not bounded at this sample size: 2000 MHz, dm",), None),
        ("(l3) Amendment 4's cycle step: the board's model, one interval of a write repetition one "
         "cycle up (sw-1000-2000-r2, 700): within tol_dm, no stall",
         mrg(BOARD, {(B, 2): {"extra": {700: 1}}}), 0, "NONE", ("stall NONE",),
         ("stalls", [])),
        ("(k) Amendment 4's r step: the board's model, every r on time (dr 840 at 1000 MHz); one "
         "held-out sample (ctl-1000-r4 wave 1, 500) read one step (4 ticks) early: dr 836 and "
         "844, at the train tolerance's edge: the noise bound holds",
         mrg(BOARD_EXACT, {"post": [("ctl-1000", 4, lambda b: shift_r(b, 1, 500, -4))]}),
         0, "NONE", ("stall NONE",), "bound"),
        ("(k2) Amendment 4's r step: the same sample read two steps (8 ticks) early: beyond it",
         mrg(BOARD_EXACT, {"post": [("ctl-1000", 4, lambda b: shift_r(b, 1, 500, -8))]}),
         1, "FAIL", ("not bounded at this sample size: 1000 MHz, q",), None),
        ("(k3) Amendment 4's r step in a stall search: the board's model, every r on time; a "
         "clock stop of two steps (8 ticks) at 1000 MHz after 2000 -> 1000 (sw-2000-1000-r2 "
         "wave 0, 900): dr 848, 0.0094 below q(1000), within tol_q(2000) 0.0096 (the larger of "
         "the two clocks'): no stall (against tol_q(1000), 0.0048, it would be one)",
         mrg(BOARD_EXACT, {"post": [("sw-2000-1000", 2, lambda b: stop_r(b, 0, 900, 8))]}),
         0, "NONE", ("stall NONE",), ("stalls", [])),
        ("the change about when the write returns (unresolved)",
         {(B, k): {"lat": 20000} for k in range(REPS)}, 0, "NONE", ("unresolved",), "truth"),
        ("the change before T0: arrive is the last interval before",
         {("sw-1250-1000", 2): {"lat": -6000}}, 0, "NONE", ("sw-1250-1000 leave",), None),
        ("a late change, still arrived (0.82 N)",
         {("sw-1000-1250", 1): {"lat": 0.57 * N * W_SYN / 10.0}}, 0, "NONE",
         ("sw-1000-1250 leave",), "truth"),
        ("a pause before the write (not searched): no stall",
         {(B, 2): {"holds": [(-60000, 600, 0)]}}, 0, "NONE", ("stall NONE",), None),
        ("a hold just above tol_dm(1000) (315 cycles, t about 300): seen, its excess",
         {("ctl-1000", 0): {"extra": {300: 300}}, ("same-1000", 2): {"holds": [(100000, 31.5, 0)]}},
         0, "SEEN", ("stall SEEN: 1 ",), ("stalls", [("same-1000", 2, 0, "dm", 100000, 31.5, 315)])),
        ("a hold below the larger tol_dm (15 cycles at 1000 after 2000, tol_dm(2000) about 33 "
         "cycles, tol_dm(1000) about 5): no stall",
         mrg({("sw-2000-1000", k): {"holds": [(200000, 1.5, 0)]} for k in range(REPS)},
              {("ctl-2000", 0): {"extra": {300: 30}}}), 0, "NONE", ("stall NONE",), None),
        ("the window just held (t1 + d_hi 10 ticks before sample 3N/4's r)",
         {"post": [("sw-1250-1000", 3, lambda b: set_t1_window(b, -10))]}, 0, "NONE",
         ("stall NONE",), None),
        ("C3 holds with tol_dm(2000) 0.45", {("ctl-2000", 2): {"extra": {300: 0.45 * W_SYN}}},
         0, "NONE", ("stall NONE",), None),
        ("NOT ARRIVED: one repetition's change after the last quarter's start",
         {("sw-1000-1250", 1): {"lat": lat_late}}, 0, "NONE", ("sw-1000-1250 NOT ARRIVED",
                                                              "sw-1000-2000 leave"), None),
        ("a constant offset of its own in every case (still judged)",
         {(c, k): {"r_off": 1_000_000_000 + 7919 * i} for i, c in enumerate(ALL_CASES)
          for k in range(REPS)}, 0, "NONE", ("sw-1000-2000 leave",), "truth"),
        # the controls, each passing at a single repetition
        ("C1: a switch repetition without a change", {(B, 4): {"events": []}}, 1, "FAIL",
         ("control C1 ",), None),
        ("C2: a B = A repetition with a change", {("same-2000", 0): {"events": [(LAT, 12.5)]}},
         1, "FAIL", ("control C2 ",), None),
        ("C2: a clock stop in a B = A repetition (a stall (q) there is a leave)",
         {("same-1000", 1): {"events": [(100000, 0.0), (101500, 10.0)]}}, 1, "FAIL",
         ("control C2 ",), None),
        ("C3: no stall in the stall control (one repetition)", {("stall-2000", 1): {"extra": {}}},
         1, "FAIL", ("control C3 ", "condition 2"), None),
        ("C3: no stall at E = 400, the other two sizes on its line (condition 2 alone)",
         c3x(2000, 0, 16800, 33600), 1, "FAIL", ("condition 2",), ("only", ["condition 2"])),
        ("C3: the stall one interval late", {("stall-1000", 2): {"extra": {S1 + 1: 8400}}},
         1, "FAIL", ("control C3 ",), None),
        ("(e) C3: one repetition's excess 40 cycles over (about 9 t): the same size",
         {("stall-1000", 0): {"extra": {S1: 8440}}}, 1, "FAIL", ("condition 3",),
         ("only", ["condition 3"])),
        ("C3 holds: one repetition's excess 1.5 t over (t about 100 cycles)",
         mrg(T100, {("stall-1000", 2): {"extra": {S1: 8550}}}), 0, "NONE", (), None),
        ("C3: one repetition's excess 2.5 t over (t about 100 cycles): the same size",
         mrg(T100, {("stall-1000", 2): {"extra": {S1: 8650}}}), 1, "FAIL", ("condition 3",),
         ("only", ["condition 3"])),
        ("(c) C3: X(1200) 100 cycles off the line (about 20 t): linear",
         c3x(1000, 8400, 16800, 25300), 1, "FAIL", ("condition 5 (the size is linear",),
         ("only", ["condition 5"])),
        ("C3 holds: X(1200) 3 t off the line (t about 100 cycles)",
         mrg(T100, c3x(1000, 8400, 16800, 25500)), 0, "NONE", (), None),
        ("C3: X(1200) 5 t off the line (t about 100 cycles): linear",
         mrg(T100, c3x(1000, 8400, 16800, 25700)), 1, "FAIL", ("condition 5",),
         ("only", ["condition 5"])),
        ("C3 holds: steps of 2.5 t (t about 100 cycles)",
         mrg(T100, c3x(1000, 8400, 8650, 8900)), 0, "NONE", (), None),
        ("(d) C3: a constant excess at all three E: grows", c3x(2000, 8400, 8400, 8400), 1,
         "FAIL", ("condition 4 (the size grows",), ("only", ["condition 4"])),
        ("C3: the first step 1.5 t (t about 100 cycles): grows",
         mrg(T100, c3x(1000, 8400, 8550, 8850)), 1, "FAIL", ("condition 4",),
         ("only", ["condition 4"])),
        ("C3: the second step 1.5 t (t about 100 cycles): grows",
         mrg(T100, c3x(1000, 8400, 8700, 8850)), 1, "FAIL", ("condition 4",),
         ("only", ["condition 4"])),
        ("C3 holds: a pause of 1.5 t at E = 400 is seen (t about 100 cycles)",
         mrg(T100, c3x(1000, 150, 8550, 16950)), 0, "NONE", (), None),
        ("(b) C3 holds: the excess 21 E - 5 at every E (run 1 repeated's 8395 at E = 400)",
         mrg(c3x(1000, 8395, 16795, 25195), c3x(2000, 8395, 16795, 25195)), 0, "NONE", (),
         ("c3ab", 21, -5)),
        ("C3 holds: a stall case's interval (not S + 1) sets tol_dm(2000) (30 cycles, rep 0)",
         {("stall-2000-e800", 0): {"extra": {S1: 16800, 100: 30}}}, 0, "NONE", (), None),
        ("the noise-bound check: a held-out stall-case interval 50 cycles up (not S + 1)",
         {("stall-1000-e1200", 4): {"extra": {S1: 25200, 400: 50}}}, 1, "FAIL",
         ("not bounded at this sample size: 1000 MHz, dm",), None),
        ("C3: a second stall (dm)", {("stall-2000", 1): {"extra": {S1: 8400, 100: 8400}}},
         1, "FAIL", ("control C3 ",), None),
        ("C3: a stall (q) in the stall control",
         {("stall-1000", 4): {"events": [(100000, 0.0), (101500, 10.0)]}}, 1, "FAIL",
         ("control C3 ", "1 stall (q)"), ("only", ["condition 2"])),
        ("C3: tol_dm(2000) 0.6, the sizes 12000 cycles apart (condition 1 alone)",
         mrg({("ctl-2000", 2): {"extra": {300: 0.6 * W_SYN}}}, c3x(2000, 8400, 20400, 32400)),
         1, "FAIL", ("control C3 ", "tol_dm(2000)"), ("only", ["condition 1"])),
        ("C4: a constant-rate s_memtime in one repetition", {"post": [("sw-1250-1000", 2, m_from_r)]},
         1, "FAIL", ("control C4 ",), None),
        ("C5: tol_q(1000) 0.15 and one repetition starting between 1000 and 1250",
         {("ctl-1000", 0): {"bump": (0, 300, int(0.15 * W_SYN))},
          ("sw-1000-1250", 3): {"f0": 11.25}}, 1, "FAIL", ("control C5 ",), None),
        # the data checks, one corruption each
        ("file magic", {"post": [("ctl-1250", 1, lambda b: poke(b, 0, "<I", 0x31575344))]}, 1,
         "FAIL", ("file magic",), None),
        ("version", {"post": [("sw-2000-1000", 0, lambda b: poke(b, 4, "<I", 2))]}, 1, "FAIL",
         ("version 2",), None),
        ("flags against the case", {"post": [(B, 3, lambda b: poke(b, 16, "<I", 1))]}, 1, "FAIL",
         ("flags 1",), None),
        ("A against the case", {"post": [(B, 3, lambda b: poke(b, 8, "<I", 1250))]}, 1, "FAIL",
         ("the case name says",), None),
        ("shader header magic", {"post": [("same-1000", 2,
                                           lambda b: poke(b, wave_off(b, 1), "<I", 0))]},
         1, "FAIL", ("shader header magic",), None),
        ("wg", {"post": [("stall-2000", 0, lambda b: poke(b, wave_off(b, 1) + 8, "<I", 0))]}, 1,
         "FAIL", ("wg 0, expected 1",), None),
        ("N in the shader header", {"post": [(B, 1, lambda b: poke(b, wave_off(b, 0) + 12, "<I",
                                                                    N - 1))]},
         1, "FAIL", ("N 1023 in the shader header",), None),
        ("a sample not written (marker)", {"post": [("sw-2000-1000", 1, lambda b: poke(
            b, sample_off(b, 0, 700), "<4I", *[MARKER] * 4))]}, 1, "FAIL",
         ("samples missing",), None),
        ("m not increasing", {"post": [("ctl-2000", 4, lambda b: swap_m(b, 1, 500))]}, 1, "FAIL",
         ("m not increasing at sample 501",), None),
        ("r not increasing", {"post": [("same-2000", 3, lambda b: poke(
            b, sample_off(b, 0, 600) + 8, "<Q",
            struct.unpack_from("<Q", b, sample_off(b, 0, 599) + 8)[0]))]}, 1, "FAIL",
         ("r not increasing at sample 600",), None),
        ("a repetition file missing", {"delete": [("stall-2000", 4)]}, 1, "FAIL",
         ("stall-2000-r4.bin: repetition file missing",), None),
        ("a stall size's repetition file missing", {"delete": [("stall-1000-e800", 2)]}, 1,
         "FAIL", ("stall-1000-e800-r2.bin: repetition file missing",), None),
        ("(f) E against the case name: a consistent file with E 400 named e800",
         {"post": [("stall-1000-e800", 1, lambda b: poke(poke(poke(
             b, 36, "<I", 400), wave_off(b, 0) + 24, "<I", 400), wave_off(b, 1) + 24, "<I",
             400))]}, 1, "FAIL", ("E 400; the case name says 800",), None),
        ("E in the file header alone (1200 in e800): the case name", {"post": [(
            "stall-2000-e800", 3, lambda b: poke(b, 36, "<I", 1200))]}, 1, "FAIL",
         ("E 1200; the case name says 800",), None),
        ("E in the shader header alone", {"post": [(
            "stall-2000-e1200", 0, lambda b: poke(b, wave_off(b, 1) + 24, "<I", 400))]}, 1,
         "FAIL", ("L, S, E",), None),
        ("a truncated file", {"post": [("ctl-1000", 3, lambda b: b[:-16])]}, 1, "FAIL",
         ("bytes, the header's counts give",), None),
        ("the epoch: brackets before and after disjoint (one repetition)",
         {"post": [("sw-1000-1250", 4, lambda b: shift_after_brackets(b, 20000))]}, 1, "FAIL",
         ("same-rate check",), None),
        ("the epoch with a different rate (r at 1.01 x the TSC, every file)",
         {"all": {"rate": 1.01}}, 1, "FAIL", ("same-rate check",), None),
        ("the epoch: a poll's bound beyond the brackets", {"post": [("sw-1250-1000", 0, lambda b: poke(
            b, first_poll_seen(b) + 16, "<Q",
            struct.unpack_from("<Q", b, first_poll_seen(b))[0] - 50000))]}, 1, "FAIL",
         ("epoch intersection (brackets and polls) is empty",), None),
        ("level A: a repetition starting at 1250", {(B, 2): {"f0": 12.5}}, 1, "FAIL",
         ("the level A check",), None),
        ("level A near its bound: 1.6 tol_q(1000) high, within tol_q(2000)",
         {(B, 1): {"f0": 10.0 * 1.0036}}, 1, "FAIL", ("the level A check",), None),
        ("the window just missed (t1 + d_hi 10 ticks after sample 3N/4's r)",
         {"post": [("sw-1250-1000", 3, lambda b: set_t1_window(b, 10))]}, 1, "FAIL",
         ("the window check",), None),
        ("the header's zero words", {"post": [("ctl-2000", 0, lambda b: poke(b, 72, "<I", 1))]},
         1, "FAIL", ("3 zero words",), None),
        ("S in a case without the stall control", {"post": [("ctl-1250", 4, lambda b: poke(
            b, 32, "<I", 5))]}, 1, "FAIL", ("S 5 in a case without",), None),
        ("S with no interval S + 1", {"post": [("stall-1000", 3, lambda b: poke(
            b, 32, "<I", N - 1))]}, 1, "FAIL", ("no interval S + 1",), None),
        ("L in the shader header", {"post": [("same-2000", 1, lambda b: poke(
            b, wave_off(b, 1) + 16, "<I", 401))]}, 1, "FAIL", ("L, S, E",), None),
        ("the shader header's zero dwords", {"post": [("sw-1250-1000", 1, lambda b: poke(
            b, wave_off(b, 0) + 60, "<I", 7))]}, 1, "FAIL", ("9 zero dwords",), None),
        ("a poll's k beyond N", {"post": [("ctl-1000", 1, lambda b: poke(
            b, first_poll_seen(b) + 8, "<q", N))]}, 1, "FAIL", (f"k {N}, not",), None),
        ("an odd bracket count", {"post": [("ctl-1000", 4, lambda b: poke(b, 48, "<I", 15))]},
         1, "FAIL", ("15 brackets",), None),
        ("14 brackets (7 before, 7 after), the file consistent",
         {"post": [("sw-1000-1250", 0, drop_two_brackets)]}, 1, "FAIL",
         ("14 brackets, not the design's 16",), None),
        ("a write case with t0 0", {"post": [("same-1000", 0, lambda b: poke(b, 88, "<Q", 0))]},
         1, "FAIL", ("a write case with t0 0",), None),
        ("a no-write case with t1 set", {"post": [("stall-2000", 2, lambda b: poke(
            b, 96, "<Q", 5))]}, 1, "FAIL", ("a no-write case with",), None),
        ("a no-write case with the second OD_VDDC", {"post": [("ctl-2000", 1, lambda b: poke(
            b, 60, "<I", OD_MV))]}, 1, "FAIL", ("a no-write case with",), None),
        ("a repetition beyond r4", {"copy": [("ctl-1000", 0, "ctl-1000-r5.bin")]}, 1,
         "FAIL", ("ctl-1000-r5.bin: a repetition beyond",), None),
        ("an extra case found is judged: its missing repetition", {"copy": [
            ("sw-1000-2000", 0, "sw-2000-1250-r0.bin")]}, 1, "FAIL",
         ("sw-2000-1250-r1.bin: repetition file missing",), None),
        ("the window: t1 late", {"post": [("sw-2000-1000", 1, lambda b: poke(
            b, 96, "<Q", struct.unpack_from("<Q", b, 88)[0] + 10 ** 7))]}, 1, "FAIL",
         ("the window check",), None),
        ("OD_VDDC not read after step 1", {"post": [("ctl-1000", 2, lambda b: poke(b, 56, "<I", 0))]},
         1, "FAIL", ("OD_VDDC not read after step 1",), None),
        ("OD_VDDC is a measurement: run 1's 987 / 981 mV are not judged", {"post": [
            ("ctl-2000", 0, lambda b: poke(b, 56, "<I", 987)),
            (B, 0, lambda b: poke(b, 60, "<I", 981))]}, 0, "NONE", (), None),
    ]
    all_ok = True
    shown = False
    for name, spec, want_code, want_word, needles, extra in cases:
        with tempfile.TemporaryDirectory(prefix="clksw_judge_") as d:
            truths = build(d, spec)
            buf = io.StringIO()
            code, word, reason, det = judge([d], out=buf)
            bad = []
            if code != want_code or word != want_word:
                bad.append(f"exit {code} {word}, expected {want_code} {want_word}")
            hay = reason + "\n" + det.get("why", "")
            bad += [f"'{n}' not in the reason" for n in needles if n not in hay]
            if code == 0:
                bad += compare(det, independent(d))
            if extra == "truth":
                bad += truth_latency(det, truths, det["cases"])
            elif extra == "ramp":
                bad += truth_latency(det, truths, [B])
                inter = det["answers"].get(B, {}).get("inter", [])
                # the 1500 MHz level (q 15) seen on its own in every repetition and wave
                n15 = sum(1 for v in inter if abs(v / 15.0 - 1) < 0.01)
                if n15 < 10 * REPS * 2:
                    bad.append(f"the ramp's 1500 MHz level in {n15} intervals")
                if det["answers"].get("sw-2000-1000", {}).get("inter") is None:
                    bad.append("no intermediate list for sw-2000-1000")
            elif extra == "bound":
                for P in CLOCKS:
                    a, b_, c_, d_ = det["tol"][P].get("bound", (0, 1, 0, 1))
                    if b_ > a or d_ > c_:
                        bad.append(f"{P}: the noise-bound check does not hold")
            for ex in (extra if isinstance(extra, list) else [extra]):
                bad += check_extra(det, ex)
            if code == 0 and extra != "ramp" and not name.startswith("a ramp"):
                n = sum(len(det["answers"][c].get("inter", [])) for c in det["answers"])
                # a step change: at most the straddling intervals are off both levels
                if n > 2 * REPS * 2 * 4:
                    bad.append(f"{n} intermediate intervals in a step-change run")
        ok = not bad
        if not ok or not shown and code == 0:
            sys.stdout.write(buf.getvalue())
            shown = shown or code == 0
        for b in bad[:6]:
            print(f"  {b}")
        last = buf.getvalue().strip().splitlines()[-1]
        print(f"{'ok' if ok else 'FAIL'}: {name}: exit {code} (expected {want_code} "
              f"{want_word}): {last[:160]}")
        all_ok &= ok
    all_ok &= gaussian_noise_bound()
    # usage and input errors
    with tempfile.TemporaryDirectory(prefix="clksw_judge_") as d:
        os.makedirs(os.path.join(d, "a"))
        os.makedirs(os.path.join(d, "b"))
        for s in ("a", "b"):
            with open(os.path.join(d, s, "ctl-1000-r0.bin"), "wb") as f:
                f.write(b"x")
        code = judge([os.path.join(d, "a"), os.path.join(d, "b")], out=io.StringIO())[0]
        ok = code == 3
        print(f"{'ok' if ok else 'FAIL'}: a name found in two directories: exit {code} (expected 3)")
        all_ok &= ok
    print(f"selftest: synthetic N {N} per wave, 2 waves, {REPS} repetitions, {len(ALL_CASES)} cases")
    print("selftest PASS" if all_ok else "selftest FAIL")
    return 0 if all_ok else 1


def main(argv):
    if argv == ["--selftest"]:
        return selftest()
    runs = (1, 2, 3, 4)
    if argv[:1] == ["--runs"] and len(argv) >= 2:
        try:
            runs = tuple(sorted({int(x) for x in argv[1].split(",")}))
        except ValueError:
            runs = ()
        argv = argv[2:]
        if not runs or 1 not in runs or any(n not in RUNS for n in runs):
            print("--runs: a comma list of 1..4 that includes 1", file=sys.stderr)
            return 3
    if not argv or any(a.startswith("-") for a in argv):
        print(__doc__.split("\n\n")[1], file=sys.stderr)
        return 3
    return judge(argv, runs)[0]


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
