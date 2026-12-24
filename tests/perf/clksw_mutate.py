#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S4: the mutation run of clksw_judge.py's own rules.

    clksw_mutate.py [--jobs N]

Each mutant changes the judge's part of clksw_judge.py (above the selftest marker) at exactly
one place; it is killed when the mutated copy's --selftest exits non-zero. Copies are written to
a temporary directory. One line per mutant, then the survivors.

Exit: 0 when the survivors are exactly the EXPECTED_SURVIVORS table below (each with its reason);
1 when a mutant survives that is not in the table, or a listed one is killed (the table is
kept honest both ways), or a mutant does not match its source text exactly once; 3 usage.
It takes about 70 minutes on the dev PC (8 CPUs, 167 mutants; not part of `make check`;
`make mutate-clksw`).
"""
import concurrent.futures as cf
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "clksw_judge.py")
MARK = "# ---------------------------------------------------------------- selftest"

# name: why the selftest cannot see it (equivalent, or below what the synthetic data resolves)
EXPECTED_SURVIVORS = {
    "N >= 8, waves >= 1": "unreachable: any change of N or waves in a file breaks the size check "
                          "first",
    "arrived with tol_q(A)": "the last quarter's median sits on a level, so both tolerances agree",
    "C3 cond 2: exactly -> contains": "equivalent: every interval of the three stall cases but "
                                      "S + 1 is in tol_dm(P), against the same level, so none "
                                      "can be above it; only S + 1 can be a stall (dm) there",
    "C3 cond 4: > -> >=": "equivalent here: a step of exactly 2 t (a median of integers "
                          "against a measured tolerance's multiple) does not occur",
    "C2 leave only": "equivalent: for B = A leave and arrive use the same test, so one exists "
                     "iff the other does",
    "TSC 100 -> 10 per us (print only)": "printing only; every compared number is in ticks",
    "noise bound: held-out against the full median": "equivalent: when the check holds the "
                                                     "medians differ negligibly",
    "A4 level A reads the head": "equivalent at the files' sizes: two intervals do not move "
                                 "the median of the 'before' intervals (about 256 per wave "
                                 "in the synthetic files, 12020 or more on the board's)",
}

M = [
    # reader / data checks
    ("file magic", "if magic != FILE_MAGIC:", "if False:"),
    ("version", "if ver != VERSION:", "if False:"),
    ("zero words", "if (z0, z1, z2) != (0, 0, 0):", "if False:"),
    ("A, B vs name", "if (a, b) != (A, B):", "if False:"),
    ("flags vs name", "if flags != FLAGS[kind]:", "if False:"),
    ("E vs name", "if kind == \"stall\" and E != case_e(case):", "if False:"),
    ("E from the name: always 400", "return STALL_E[m.group(1) or \"\"] if m else None",
     "return 400 if m else None"),
    ("N >= 8, waves >= 1", "if N < 8 or waves < 1:", "if False:"),
    ("stall S bound >= -> >", "if S == NO_STALL or S + 1 >= N:", "if S == NO_STALL or S + 1 > N:"),
    ("S in non-stall", "elif S != NO_STALL:", "elif False:"),
    ("bracket count off", "if nb != BRACKETS:", "if False:"),
    ("bracket count: any even count", "if nb != BRACKETS:", "if nb < 2 or nb % 2:"),
    ("bracket count 16 -> 14", "BRACKETS = 16 ", "BRACKETS = 14 "),
    ("file size", "if len(buf) != size:", "if False:"),
    ("write t0/t1", "if write and not 0 < t0 <= t1:", "if False:"),
    ("no-write t0/t1/od5", "if not write and (t0 or t1 or od5):", "if False:"),
    ("OD_VDDC step 1 not read", "if od1 == 0:", "if False:"),
    ("OD_VDDC step 1 judged against 993", "if od1 == 0:", "if od1 != OD_MV:"),
    ("poll k < N -> <= N", "if not (k == -1 or 0 <= k < N):", "if not (k == -1 or 0 <= k <= N):"),
    ("shader magic", "if sh[0] != SHADER_MAGIC:", "if False:"),
    ("wg", "if sh[2] != w:", "if False:"),
    ("shader N", "if sh[3] != N:", "if False:"),
    ("shader L S E", "if (sh[4], sh[5], sh[6]) != (L, S, E):", "if False:"),
    ("shader zeros", "if any(sh[7:]):", "if False:"),
    ("marker sample", "if m[i] == mk and r[i] == mk]", "if m[i] == mk and r[i] == mk and False]"),
    ("m increasing", "i = first_not_increasing(m)", "i = 0"),
    ("r increasing", "i = first_not_increasing(r)", "i = 0"),
    ("increasing <= -> <", "if b <= a), 0)", "if b < a), 0)"),
    # epoch
    ("bracket interval ends swapped",
     "return max(b[col] - b[3] for b in brs), min(b[col] - b[0] for b in brs)",
     "return max(b[col] - b[0] for b in brs), min(b[col] - b[3] for b in brs)"),
    ("polls ignored", "d_lo = max([lo] + [r0[k] - tp1 for k, tp1 in seen])", "d_lo = lo"),
    ("poll bound with t_p0", "seen = [(k, tp1) for _, k, tp1 in rep[\"polls\"] if k >= 0]",
     "seen = [(k, tp0) for tp0, k, tp1 in rep[\"polls\"] if k >= 0]"),
    ("same-rate check off", "return {\"same_rate\": lo <= hi,", "return {\"same_rate\": True,"),
    ("epoch empty check off", "\"ok\": d_lo <= hi,", "\"ok\": True,"),
    ("C4 always empty", "\"c4_empty\": max(lbm, lam) > min(hbm, ham)", "\"c4_empty\": True"),
    ("C4 with r", "lbm, hbm = offsets(br[:h], 2)", "lbm, hbm = offsets(br[:h], 1)"),
    # tolerances
    ("tol_q x 0.9", "\"tq\": max(abs(n / (d + e) / qP - 1)",
     "\"tq\": 0.9 * max(abs(n / (d + e) / qP - 1)"),
    ("tol_q x 1.1", "\"tq\": max(abs(n / (d + e) / qP - 1)",
     "\"tq\": 1.1 * max(abs(n / (d + e) / qP - 1)"),
    ("q_P mean", "    qP = med(qs)\n", "    qP = statistics.mean(qs)\n"),
    # tol_dm and the level (Amendment 2)
    ("level: mean", "    return med(dm[1:])\n", "    return statistics.mean(dm[1:])\n"),
    ("tol_dm: S + 1 not excluded", "skip = rep[\"S\"] + 1 if rep[\"kind\"] == \"stall\" else None",
     "skip = None"),
    ("tol_dm: S + 2 excluded for S + 1", "skip = rep[\"S\"] + 1 if", "skip = rep[\"S\"] + 2 if"),
    ("tol_dm: ctl-P only (no stall cases)",
     "base = [c] + (stall_cases(P) if P in STALL_P else [])", "base = [c]"),
    ("tol_dm x 0.9", "= med(lvls), max((d + 1) / lv for d, lv in dtr + dho)",
     "= med(lvls), 0.9 * max((d + 1) / lv for d, lv in dtr + dho)"),
    ("tol_dm x 1.1", "= med(lvls), max((d + 1) / lv for d, lv in dtr + dho)",
     "= med(lvls), 1.1 * max((d + 1) / lv for d, lv in dtr + dho)"),
    ("dm_nom mean of the levels", "T[\"dmn\"], T[\"tdm\"], T[\"n_dm\"] = med(lvls),",
     "T[\"dmn\"], T[\"tdm\"], T[\"n_dm\"] = statistics.mean(lvls),"),
    # the noise-bound check
    ("noise bound: check off", "                    if h_ > t_:\n", "                    if False:\n"),
    ("noise bound: > -> >=", "                    if h_ > t_:\n", "                    if h_ >= t_:\n"),
    ("noise bound: q train = all reps",
     "tr = tolerance(qs[:ntrain], ns[:ntrain], drs[:ntrain], st)", "tr = tolerance(qs, ns, drs, st)"),
    ("noise bound: dm train = all reps", "tdm_tr = max((d + 1) / lv for d, lv in dtr)\n",
     "tdm_tr = max((d + 1) / lv for d, lv in dtr + dho)\n"),
    ("noise bound: q only (dm dropped)", "(\"dm\", tdm_tr, hdm, \" \".join(base))):", "):"),
    ("noise bound: dm only (q dropped)",
     "(\"q\", tr[\"tq\"], hq, c),\n                                        "
     "(\"dm\", tdm_tr, hdm, \" \".join(base))):",
     "(\"dm\", tdm_tr, hdm, \" \".join(base)),):"),
    ("noise bound: held-out against the full median",
     "hq = max(abs(x / tr[\"q\"] - 1) for x in qs[ntrain:])",
     "hq = max(abs(x / T[\"q\"] - 1) for x in qs[ntrain:])"),
    ("noise bound: train reps 0-3", "TRAIN_REPS = 3 ", "TRAIN_REPS = 4 "),
    ("noise bound: judged tolerances from train only",
     "            T = tol[P] = tolerance(qs, ns, drs, st)\n",
     "            T = tol[P] = tolerance(qs[:ntrain], ns[:ntrain], drs[:ntrain], st)\n"),
    ("noise bound: judged tol_dm from train only",
     "= med(lvls), max((d + 1) / lv for d, lv in dtr + dho)",
     "= med(lvls), max((d + 1) / lv for d, lv in dtr)"),
    # Amendment 4: the head and the readers' steps
    ("A4 HEAD 2 -> 0", "HEAD = 2 ", "HEAD = 0 "),
    ("A4 HEAD 2 -> 1", "HEAD = 2 ", "HEAD = 1 "),
    ("A4 HEAD 2 -> 3", "HEAD = 2 ", "HEAD = 3 "),
    ("A4 q tolerance reads the head",
     "qs += q[HEAD + 1:]           # Amendment 4: the head left out\n"
     "                ns += [x - lv + R for x in dm[HEAD + 1:]]\n"
     "                drs += dr[HEAD + 1:]",
     "qs += q[1:]\n                ns += [x - lv + R for x in dm[1:]]\n"
     "                drs += dr[1:]"),
    ("A4 dm tolerance reads the head", "for i in range(HEAD + 1, len(dm)) if i != skip]",
     "for i in range(1, len(dm)) if i != skip]"),
    ("A4 level A reads the head", "qa = med(q[HEAD + 1:nb])", "qa = med(q[1:nb])"),
    ("A4 C3 search reads the head", "sd = [i for i in range(HEAD + 1, N) if dm[i] / lv - 1",
     "sd = [i for i in range(1, N) if dm[i] / lv - 1"),
    ("A4 head premise off", "if max(hd) > max(bk):", "if False:"),
    ("A4 head premise >=", "if max(hd) > max(bk):", "if max(hd) >= max(bk):"),
    ("A4 head premise at HEAD + 2", "(hd if i == HEAD + 1 else bk)",
     "(hd if i == HEAD + 2 else bk)"),
    ("A4 q step off", "for e in (-s, s)),", "for e in (0,)),"),
    ("A4 q step 2 s", "for e in (-s, s)),", "for e in (-2 * s, 2 * s)),"),
    ("A4 q step later only", "for e in (-s, s)),", "for e in (s,)),"),
    ("A4 dm step off (judged)", "= med(lvls), max((d + 1) / lv for d, lv in dtr + dho)",
     "= med(lvls), max(d / lv for d, lv in dtr + dho)"),
    ("A4 dm step off (train)", "tdm_tr = max((d + 1) / lv for d, lv in dtr)\n",
     "tdm_tr = max(d / lv for d, lv in dtr)\n"),
    ("A4 dm step 2", "= med(lvls), max((d + 1) / lv for d, lv in dtr + dho)",
     "= med(lvls), max((d + 2) / lv for d, lv in dtr + dho)"),
    ("A4 held-out dm with the step", "hdm = max(d / lv for d, lv in dho)",
     "hdm = max((d + 1) / lv for d, lv in dho)"),
    # measures
    ("T0 with d_hi", "    T0 = t0 + d_lo\n", "    T0 = t0 + d_hi\n"),
    ("level with tol_q(B)", "x[\"level\"] = abs(qa / TA[\"q\"] - 1) <= TA[\"tq\"]",
     "x[\"level\"] = abs(qa / TA[\"q\"] - 1) <= TB[\"tq\"]"),
    ("level mean", "qa = med(q[HEAD + 1:nb])", "qa = statistics.mean(q[HEAD + 1:nb])"),
    ("level check off", "x[\"level\"] = abs(qa / TA[\"q\"] - 1) <= TA[\"tq\"]", "x[\"level\"] = True"),
    ("C5 with tol_q(B)", "x[\"c5_pass\"] = abs(qa / TB[\"q\"] - 1) <= TA[\"tq\"]",
     "x[\"c5_pass\"] = abs(qa / TB[\"q\"] - 1) <= TB[\"tq\"]"),
    ("C5 off", "if x.get(\"c5_pass\"):", "if False:"),
    ("window with d_lo", "x[\"window\"] = r[n34] > t1 + d_hi", "x[\"window\"] = r[n34] > t1 + d_lo"),
    ("window with t0", "x[\"window\"] = r[n34] > t1 + d_hi", "x[\"window\"] = r[n34] > t0 + d_hi"),
    ("3N/4 -> N/2", "n34 = 3 * N // 4", "n34 = N // 2"),
    ("3N/4 -> 7N/8", "n34 = 3 * N // 4", "n34 = 7 * N // 8"),
    ("arrived with tol_q(A)", "x[\"arrived\"] = abs(x[\"qB\"] / TB[\"q\"] - 1) <= TB[\"tq\"]",
     "x[\"arrived\"] = abs(x[\"qB\"] / TB[\"q\"] - 1) <= TA[\"tq\"]"),
    ("arrived always", "x[\"arrived\"] = abs(x[\"qB\"] / TB[\"q\"] - 1) <= TB[\"tq\"]",
     "x[\"arrived\"] = True"),
    ("leave with tol_q(B)", "if abs(q[i] / TA[\"q\"] - 1) > TA[\"tq\"]), None)",
     "if abs(q[i] / TA[\"q\"] - 1) > TB[\"tq\"]), None)"),
    ("leave with q_B", "if abs(q[i] / TA[\"q\"] - 1) > TA[\"tq\"]), None)",
     "if abs(q[i] / TB[\"q\"] - 1) > TA[\"tq\"]), None)"),
    ("leave searched in before too", "leave = next((i for i in range(nb, N)",
     "leave = next((i for i in range(1, N)"),
    ("arrive with tol_q(A)", "if abs(q[j] / TB[\"q\"] - 1) > TB[\"tq\"]),",
     "if abs(q[j] / TB[\"q\"] - 1) > TA[\"tq\"]),"),
    ("arrive first not last", "arrive = next((j for j in range(N - 1, nb - 1, -1)",
     "arrive = next((j for j in range(nb, N)"),
    ("arrive fallback off", "if arrive is None and rep[\"A\"] != rep[\"B\"] and nb > 1:", "if False:"),
    ("arrive fallback for B = A", "if arrive is None and rep[\"A\"] != rep[\"B\"] and nb > 1:",
     "if arrive is None and nb > 1:"),
    ("arrive fallback last before -> first after", "        arrive = nb - 1\n", "        arrive = nb\n"),
    ("lat_leave lo with d_lo", "x[\"lat_leave\"] = (r[i - 1] - t0 - d_hi,",
     "x[\"lat_leave\"] = (r[i - 1] - t0 - d_lo,"),
    ("lat_leave hi with d_hi", "x[\"lat_leave\"] = (r[i - 1] - t0 - d_hi, r[i] - t0 - d_lo)",
     "x[\"lat_leave\"] = (r[i - 1] - t0 - d_hi, r[i] - t0 - d_hi)"),
    ("lat_arrive r_j both", "x[\"lat_arrive\"] = (r[j - 1] - t0 - d_hi,",
     "x[\"lat_arrive\"] = (r[j] - t0 - d_hi,"),
    ("lat_leave_t1 against t0", "x[\"lat_leave_t1\"] = (r[i - 1] - t1 - d_hi,",
     "x[\"lat_leave_t1\"] = (r[i - 1] - t0 - d_hi,"),
    ("lat_arrive_t1 against t0", "x[\"lat_arrive_t1\"] = (r[j - 1] - t1 - d_hi, r[j] - t1 - d_lo)",
     "x[\"lat_arrive_t1\"] = (r[j - 1] - t1 - d_hi, r[j] - t0 - d_lo)"),
    ("before-return with d_hi", "x[\"leave_before_ret\"] = r[i] <= t1 + d_lo",
     "x[\"leave_before_ret\"] = r[i] <= t1 + d_hi"),
    ("after-return with d_lo", "x[\"leave_after_ret\"] = r[i - 1] >= t1 + d_hi",
     "x[\"leave_after_ret\"] = r[i - 1] >= t1 + d_lo"),
    ("before-return with r_{i-1}", "x[\"leave_before_ret\"] = r[i] <= t1 + d_lo",
     "x[\"leave_before_ret\"] = r[i - 1] <= t1 + d_lo"),
    ("length lo", "x[\"length\"] = (r[arrive - 1] - r[leave],",
     "x[\"length\"] = (r[arrive - 1] - r[leave - 1],"),
    ("stall q: q_min -> q_max", "qmin = min(TA[\"q\"], TB[\"q\"])", "qmin = max(TA[\"q\"], TB[\"q\"])"),
    ("stall q: max tol -> min tol", "thr_q = qmin * (1 - max(TA[\"tq\"], TB[\"tq\"]))",
     "thr_q = qmin * (1 - min(TA[\"tq\"], TB[\"tq\"]))"),
    ("stall q: tol dropped", "thr_q = qmin * (1 - max(TA[\"tq\"], TB[\"tq\"]))", "thr_q = qmin"),
    ("stall dm: max tol -> min tol", "tdm = max(TA[\"tdm\"], TB[\"tdm\"])",
     "tdm = min(TA[\"tdm\"], TB[\"tdm\"])"),
    ("stall dm: tol_dm(B) alone", "tdm = max(TA[\"tdm\"], TB[\"tdm\"])", "tdm = TB[\"tdm\"]"),
    ("stall dm: level -> dm_nom", "lv = level(dm)                          # Amendment 2",
     "lv = max(TA[\"dmn\"], TB[\"dmn\"])  # Amendment 2"),
    ("stall dm: excess against dm_nom", "ex.append((\"dm\", (dm[i] - lv) / q[i]))",
     "ex.append((\"dm\", (dm[i] - TB[\"dmn\"]) / q[i]))"),
    ("stall dm: cycles against dm_nom", "\"dm_cycles\": dm[i] - lv if sd else None",
     "\"dm_cycles\": dm[i] - TB[\"dmn\"] if sd else None"),
    ("stall q excess at q_max", "ex.append((\"q\", dr[i] - (dm[i] - lv + TA[\"R\"]) / qmin))",
     "ex.append((\"q\", dr[i] - (dm[i] - lv + TA[\"R\"]) / max(TA[\"q\"], TB[\"q\"])))"),
    ("A3: stall q excess without the level", "ex.append((\"q\", dr[i] - (dm[i] - lv + TA[\"R\"]) / qmin))",
     "ex.append((\"q\", dr[i] - dm[i] / qmin))"),
    ("stall dm excess at q_min", "ex.append((\"dm\", (dm[i] - lv) / q[i]))",
     "ex.append((\"dm\", (dm[i] - lv) / qmin))"),
    ("stalls searched before T0 too", "    for i in range(nb, N):\n        sq, sd",
     "    for i in range(1, N):\n        sq, sd"),
    ("stall q off", "sq, sd = q[i] < thr_q, dm[i] / lv - 1 > tdm",
     "sq, sd = False, dm[i] / lv - 1 > tdm"),
    ("stall dm off", "sq, sd = q[i] < thr_q, dm[i] / lv - 1 > tdm", "sq, sd = q[i] < thr_q, False"),
    ("stall place with d_lo", "\"place\": (r[i - 1] - t0 - d_hi, r[i] - t0 - d_lo),",
     "\"place\": (r[i - 1] - t0 - d_lo, r[i] - t0 - d_lo),"),
    # C3 (Amendment 2)
    ("C3 off", "    ctrl += c3why\n", "    ctrl += []\n"),
    ("C3 at 1000 only", "    for P in STALL_P:\n        if P not in tol:\n            continue\n"
     "        T = tol[P]\n        xs, rows",
     "    for P in (1000,):\n        if P not in tol:\n            continue\n"
     "        T = tol[P]\n        xs, rows"),
    ("C3 cond 1 off", "if not T[\"tdm\"] < 0.5:", "if False:"),
    ("C3 cond 1: < 0.5 -> < 0.7", "if not T[\"tdm\"] < 0.5:", "if not T[\"tdm\"] < 0.7:"),
    ("C3 cond 1: < 0.5 -> < 0.4", "if not T[\"tdm\"] < 0.5:", "if not T[\"tdm\"] < 0.4:"),
    ("C3 cond 2 off", "            if not x[\"cond2\"]:\n", "            if False:\n"),
    ("C3 cond 2: exactly -> contains", "\"cond2\": sd == [S + 1] and not sq",
     "\"cond2\": S + 1 in sd and not sq"),
    ("C3 cond 2: stall (q) dropped", "\"cond2\": sd == [S + 1] and not sq",
     "\"cond2\": sd == [S + 1]"),
    ("C3 cond 2: threshold 2 tol_dm", "if dm[i] / lv - 1 > T[\"tdm\"]]",
     "if dm[i] / lv - 1 > 2 * T[\"tdm\"]]"),
    ("C3 cond 2: against dm_nom", "sd = [i for i in range(HEAD + 1, N) if dm[i] / lv - 1",
     "sd = [i for i in range(HEAD + 1, N) if dm[i] / T[\"dmn\"] - 1"),
    ("C3 x against dm_nom", "\"x\": dm[S + 1] - lv,", "\"x\": dm[S + 1] - T[\"dmn\"],"),
    ("C3 x at S + 2", "\"x\": dm[S + 1] - lv,", "\"x\": dm[S + 2] - lv,"),
    ("C3 X mean", "X = {E: med(v) for E, v in xs.items()}",
     "X = {E: statistics.mean(v) for E, v in xs.items()}"),
    ("C3 cond 3 off", "if abs(x[\"x\"] - X[E]) > 2 * x[\"t\"]:", "if False:"),
    ("C3 cond 3: 2 t -> t", "if abs(x[\"x\"] - X[E]) > 2 * x[\"t\"]:",
     "if abs(x[\"x\"] - X[E]) > x[\"t\"]:"),
    ("C3 cond 3: 2 t -> 3 t", "if abs(x[\"x\"] - X[E]) > 2 * x[\"t\"]:",
     "if abs(x[\"x\"] - X[E]) > 3 * x[\"t\"]:"),
    ("C3 cond 4 off", "if not d1 > 2 * t or not d2 > 2 * t:", "if False:"),
    ("C3 cond 4: first step only", "if not d1 > 2 * t or not d2 > 2 * t:", "if not d1 > 2 * t:"),
    ("C3 cond 4: second step only", "if not d1 > 2 * t or not d2 > 2 * t:",
     "if not d2 > 2 * t:"),
    ("C3 cond 4: 2 t -> t", "if not d1 > 2 * t or not d2 > 2 * t:",
     "if not d1 > t or not d2 > t:"),
    ("C3 cond 4: 2 t -> 3 t", "if not d1 > 2 * t or not d2 > 2 * t:",
     "if not d1 > 3 * t or not d2 > 3 * t:"),
    ("C3 cond 4: > -> >=", "if not d1 > 2 * t or not d2 > 2 * t:",
     "if not d1 >= 2 * t or not d2 >= 2 * t:"),
    ("C3 cond 5 off", "if abs(sec) > 4 * t:", "if False:"),
    ("C3 cond 5: 4 t -> 2 t", "if abs(sec) > 4 * t:", "if abs(sec) > 2 * t:"),
    ("C3 cond 5: 4 t -> 6 t", "if abs(sec) > 4 * t:", "if abs(sec) > 6 * t:"),
    ("C3 cond 5: weight 2 -> 1", "sec = X[1200] - 2 * X[800] + X[400]",
     "sec = X[1200] - X[800] + X[400]"),
    # controls
    ("C1 off", "if x[\"leave\"] is None:\n                        ctrl.append",
     "if False:\n                        ctrl.append"),
    ("C2 leave only", "elif x[\"leave\"] is not None or x[\"arrive\"] is not None:",
     "elif x[\"leave\"] is not None:"),
    ("C2 off", "elif x[\"leave\"] is not None or x[\"arrive\"] is not None:", "elif False:"),
    ("C4 off", "if not ep[\"c4_empty\"]:", "if False:"),
    # answers
    ("NOT ARRIVED all -> any", "if not all(x[\"arrived\"] for _, _, x in xs):",
     "if not any(x[\"arrived\"] for _, _, x in xs):"),
    ("answer lower bound median", "a[key] = (min(v[0] for v in ivs),",
     "a[key] = (med([v[0] for v in ivs]),"),
    ("answer upper bound median", "max(v[1] for v in ivs))", "med([v[1] for v in ivs]))"),
    ("answer middle mean", "med([(v[0] + v[1]) / 2 for v in ivs]),",
     "statistics.mean([(v[0] + v[1]) / 2 for v in ivs]),"),
    ("before-return all -> any", "if all(x[\"leave_before_ret\"] for _, _, x in xs):",
     "if any(x[\"leave_before_ret\"] for _, _, x in xs):"),
    ("after-return all -> any", "elif all(x[\"leave_after_ret\"] for _, _, x in xs):",
     "elif any(x[\"leave_after_ret\"] for _, _, x in xs):"),
    ("stall word always NONE", "word = \"SEEN\" if stalls else \"NONE\"", "word = \"NONE\""),
    ("B = A stalls not counted", "                stalls.append((c, k, w, s))",
     "                stalls.append((c, k, w, s)) if A != B else None"),
    # files and runs
    ("missing repetition off", "if f\"{c}-r{k}.bin\" not in names:\n                fails",
     "if False:\n                fails"),
    ("repetition beyond >= -> >", "int(mt.group(2)) >= REPS", "int(mt.group(2)) > REPS"),
    ("extras not judged", "cases = want + extra", "cases = want"),
    ("TSC 100 -> 10 per us (print only)", "TSC_PER_US = 100.0", "TSC_PER_US = 10.0"),
    # Amendment 3: q against the wave's own level, its reference R and its premise
    ("A3 off: q = dm / dr", "(x - lv + R) / y for x, y", "x / y for x, y"),
    ("A3: the level not taken off", "(x - lv + R) / y for x, y", "(x + R) / y for x, y"),
    ("A3: divided by the level", "(x - lv + R) / y for x, y", "x / lv / y for x, y"),
    ("A3: R the mean of the levels", "R = det[\"R\"] = med(rl) if rl else 0",
     "R = det[\"R\"] = statistics.mean(rl) if rl else 0"),
    ("A3 premise off", "        if not D / qcm < st:\n            fails",
     "        if False:\n            fails"),
    ("A3 premise: < -> <=", "        if not D / qcm < st:\n            fails",
     "        if not D / qcm <= st:\n            fails"),
    ("A3 premise: the r step 1", "        st = det[\"r_step\"]\n", "        st = 1\n"),
    ("A3 premise: D = 0", "D = max(det[\"lvls\"]) - min(det[\"lvls\"])", "D = 0"),
    ("A3 premise at the fastest clock", "qcm = min(T[\"q\"] for T in tol.values())",
     "qcm = max(T[\"q\"] for T in tol.values())"),
]


def run(n, name, old, new, src, out):
    head, mark, tail = src.partition(MARK)
    c = head.count(old)
    if not mark or c != 1:
        return n, name, f"BAD MUTANT ({c} matches)"
    path = os.path.join(out, f"m{n:03d}.py")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(head.replace(old, new) + mark + tail)
    p = subprocess.run([sys.executable, "-I", path, "--selftest"], capture_output=True, text=True)
    if p.returncode == 0:
        return n, name, "SURVIVED"
    fl = [ln for ln in p.stdout.splitlines() if ln.startswith("FAIL:")]
    why = fl[0][:100] if fl else (p.stderr.strip().splitlines() or ["?"])[-1][:100]
    return n, name, f"killed ({len(fl)} cases; {why})"


def main(argv):
    jobs = os.cpu_count() or 4
    if argv[:1] == ["--jobs"] and len(argv) == 2 and argv[1].isdigit() and int(argv[1]) > 0:
        jobs = int(argv[1])
    elif argv:
        print(__doc__.split("\n\n")[1], file=sys.stderr)
        return 3
    names = [m[0] for m in M]
    if len(set(names)) != len(names) or not set(EXPECTED_SURVIVORS) <= set(names):
        print("the mutant names are not unique, or a listed survivor is not a mutant")
        return 1
    with open(SRC, encoding="utf-8") as f:
        src = f.read()
    with tempfile.TemporaryDirectory(prefix="clksw_mutate_") as out:
        with cf.ThreadPoolExecutor(jobs) as ex:
            res = sorted(ex.map(lambda a: run(*a, src, out),
                                [(i, *m) for i, m in enumerate(M)]))
    for n, name, r in res:
        print(f"{n:3d} {name}: {r}", flush=True)
    bad = [name for _, name, r in res if r.startswith("BAD")]
    surv = [name for _, name, r in res if r == "SURVIVED"]
    unexpected = [s for s in surv if s not in EXPECTED_SURVIVORS]
    gone = [s for s in EXPECTED_SURVIVORS if s not in surv]
    print(f"{len(res) - len(surv) - len(bad)} killed, {len(surv)} survived, of {len(res)}")
    print("survivors:")
    for s in surv:
        print(f"  {s}: {EXPECTED_SURVIVORS.get(s, 'NOT EXPECTED')}")
    if bad:
        print(f"FAIL: mutants that do not match their source exactly once: {', '.join(bad)}")
    if unexpected:
        print(f"FAIL: unexpected survivors: {', '.join(unexpected)}")
    if gone:
        print(f"FAIL: listed survivors now killed (remove them from the table): {', '.join(gone)}")
    ok = not (bad or unexpected or gone)
    print("mutation run PASS" if ok else "mutation run FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
