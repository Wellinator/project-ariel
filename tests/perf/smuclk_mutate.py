#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: the mutation run of smuclk_verdict.py's and smuclk_target.py's
own rules.

    smuclk_mutate.py [--jobs N]

The pattern of tests/perf/clksw_mutate.py (research/bc250-power-telemetry-reading.md section 9:
mutated copies of the verdict's rules; amendment 7 G7; amendment 8 H3 for smuclk_target.py).
Each mutant changes the part of one file above its selftest marker at exactly one place: a
rule's comparison, a threshold, a term, a control, a data check; it is killed when the mutated
copy's --selftest exits non-zero. Copies are written to a temporary directory; a mutated
smuclk_target.py sits beside an unmutated copy of smuclk_verdict.py, which it imports. One line
per mutant, then the survivors.

Exit: 0 when the survivors are exactly the EXPECTED_SURVIVORS table below (each with its reason);
1 when a mutant survives that is not in the table, or a listed one is killed (the table is kept
honest both ways), or a mutant does not match its source text exactly once; 3 usage. It takes
about 20 minutes on the dev PC (8 CPUs, 156 mutants; not part of `make check`;
`make mutate-smuclk`).
"""
import concurrent.futures as cf
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
VERDICT = "smuclk_verdict.py"
TARGET = "smuclk_target.py"
MARKS = {VERDICT: "# ---------------------------------------------------------------- selftest: the "
                  "synthetic board",
         TARGET: "# ---------------------------------------------------------------- selftest "
                 "(amendment 8's table)"}

# name: why the selftest cannot see it (equivalent, below what the synthetic data resolves, print
# only); the first run's 31 selftest gaps were closed by worlds and controls in both selftests
NF = ("below what the synthetic data resolves: the board of section 9 has no random term (dm exact, "
      "v an integer), so every judged ratio is exactly 1 or many tolerances away; ")
EXPECTED_SURVIVORS = {
    # equivalent
    "sampler: same-rate off": "equivalent: epoch() has d_lo >= lo, so lo > hi (same-rate failing) "
                              "implies d_lo > hi (the epoch empty), the same 'epoch' data FAIL",
    "load: same-rate off": "equivalent: as for the sampler (no polls: d_lo = lo), the empty epoch "
                           "gives the same 'epoch' data FAIL",
    "TRAIN split: held-out = all reps": "equivalent: a train repetition's plain window ratio lies "
                                        "between its own ratios with dm +-1 and dr +-s, so it never "
                                        "exceeds the train tol_qs",
    "K5: C3 not computed ignored": "equivalent for the class: C3 is missing only without a ctl-P "
                                   "tolerance (a 'tol' data FAIL, rule 1) or without stall cases "
                                   "(S4's judge's missing-repetition FAIL, 's4', rule 1)",
    "K6: not arrived not a K6 failure": "equivalent for the class: wave 0 not arrived is already an "
                                        "'arrived' data FAIL (rule 1); only the reported K6 flag "
                                        "differs",
    "rule 5: the repetition count dropped": "equivalent: a judged repetition is dropped only after a "
                                            "data FAIL (missing, records, epoch, tol, arrived, awin), "
                                            "which stops at rule 1",
    "rule 6: the L-disc gate dropped": "equivalent: Rr / Rc = 1 + gL, so L-clk and L-req both "
                                       "holding put 1 + gL inside L-disc's bounds; with every L-clk "
                                       "required, L-disc implies not L-req",
    "rule 7: the H-disc gate dropped": "equivalent: Lr / Lc = q_H / q_s, so H-clk and H-req both "
                                       "holding put it inside H-disc's bounds; with every H-req "
                                       "required, H-disc implies not H-clk",
    "classes: req tested before clk": "equivalent: a discriminating read has hi < 1 - rB, so "
                                      "lo <= u <= hi and abs(u - 1) <= rB exclude each other",
    "T1: no read under load ignored": "equivalent: past rule 3 every rd-load-P repetition passed "
                                      "load_checks, whose 'underload' check asks a read under load",
    "gate: the rule dropped": "equivalent: X['rp'] is set only after rules 1-3 returned (the ramp "
                              "rules precede rule 4)",
    "T2: a change at the old read's tb": "equivalent at the data: every ramp read lasts READ_T with "
                                         "the same gap, so the change times move by a constant and "
                                         "their intervals do not change",
    "T2: the first interval kept": "equivalent at the data: the held worlds' intervals are one "
                                   "hold each, so one more does not move their median",
    "T1: every load read, not under load": "equivalent at the data: in every judged target world the "
                                           "load's reads all answer P, under load or not",
    "v_B mean": "equivalent at the data: v is constant in the arrived window of every world",
    "hc: dev_rd dropped": "equivalent at the data: the synthetic load repetitions are identical, "
                          "dev_rd = 0",
    # print only
    "disturbance: ramp stalls never SEEN (print only)": "printing only: the disturbance report never "
                                                        "changes a class",
    "lag: a tie to the later shift (print only)": "printing only: the best-fit lag is reported, "
                                                  "never judged",
    # below what the noise-free synthetic data resolves (a tolerance's size or a boundary)
    "bound_qs: > -> >=": NF + "two float maxima are never equal",
    "v_bound: <= -> <": NF + "the held-out v equal the train v (h = 0 < t)",
    "within: <= -> <": NF + "no ratio lands exactly on its tolerance",
    "outside: strict -> inclusive": NF + "no ratio lands exactly on a bound",
    "MOVE: > -> >=": NF + "the move is 0 or about 1, never tr(2000)",
    "windows: HEAD -> 0": NF + "the waves' first intervals are not disturbed (the board's head "
                          "is), so windows from sample 0 read the same rate",
    "bound_qs: held-out with the steps": NF + "the repetitions differ only in the lattice phase, "
                                         "so the held-out worst with steps does not pass the "
                                         "train's; the 0.3 % control is far above either",
    "tr: the anchor's tol_v dropped": NF + "Rr is exactly 1 (request) or near 2 (clock)",
    "gL: P / ANCHOR dropped": NF + "the sensor's q(2000) / q(1000) = 1.991 is outside L-disc's "
                              "bounds whether or not it is divided by 2; only a sensor world with "
                              "q(2000) = 2 q(1000) would tell them apart",
    "hc: tol_qs dropped": NF + "q_H / q_s and the v ratios sit far from the bounds",
    "hr: tol_vH dropped": NF + "q_H / q_s and the v ratios sit far from the bounds",
    "K3: against tr": NF + "vr is about 2, far from either tolerance",
    "eB: tol_qs term dropped": NF + "a true clock read's u lies between its own q_pre and q_post",
    "eB: 2 -> 1": NF + "a true clock read's u lies between its own q_pre and q_post",
    "eB: 2 -> 4": NF + "the lead / lag worlds miss by milliseconds, far more than 4 tolerances",
    "rB: 2 -> 1": NF + "a request read's u is exactly 1",
    "disc: rB dropped": NF + "no ramp read lies in the 2 tol_v band below 1 (reads move the clock "
                        "about 1 % each)",
    "clk: strict bounds": NF + "u never equals a bound",
    "req: rB -> eB": NF + "a request read's u is exactly 1",
    # kept: not reachable on section 9's board without a different sampler
    "T3: the counted gate off": "below what the synthetic data resolves: the synthetic sampler "
                                "runs from t_sub + 20 us, about 100 ms before t1, so every "
                                "discriminating read's span moved 1.2 ms earlier has defined "
                                "windows; a read without them needs a sampler that starts inside "
                                "the ramp, which neither S4's sampler nor the board's does",
    "T3: MIN_COUNTED 0.9 -> 1.0": "below what the synthetic data resolves: as above, every "
                                  "discriminating read is counted (100 %)",
}

# verdict mutants: (name, exact source text, replacement), in smuclk_verdict.py
M = [
    # rule 1's data checks: results.tsv, the kernel logs
    ("case status not checked", "elif tuple(st) != (\"PASS\", \"0\"):", "elif False:"),
    ("klog: no log not a fail", "fail(\"klog\", f\"run {R['which']}: {c}: no kernel log\")", "None"),
    ("klog: NOWRITE 3 -> 4", "KLOG_NOWRITE, KLOG_WRITE = 3, 6", "KLOG_NOWRITE, KLOG_WRITE = 4, 6"),
    ("klog: dbg- not a zero case", "if case.startswith((\"dbg-\", \"rd-idle-\")):",
     "if case.startswith(\"rd-idle-\"):"),
    ("klog: line text not checked",
     "ok = len(lines) == n and all(l.rstrip().endswith(sj.UNSUPPORTED) for l in lines)",
     "ok = len(lines) == n"),
    ("klog: count not checked",
     "ok = len(lines) == n and all(l.rstrip().endswith(sj.UNSUPPORTED) for l in lines)",
     "ok = all(l.rstrip().endswith(sj.UNSUPPORTED) for l in lines)"),
    # S4's judge on the run's own cases, K5
    ("s4: other runs' cases not filtered", "if lead is not None and lead not in mine:\n            continue",
     "if False:\n            continue"),
    ("s4: fails ignored", "fail(\"s4\", f\"run {R['which']}: S4's judge: {f}\")", "None"),
    ("s4: C4 not taken as K4", "if c.startswith(\"C4 \"):", "if False:"),
    ("K5: C3's why ignored", "kfail(\"K5\", f\"C3 at {P} MHz: {y}\")", "None"),
    ("K5: at 1000 only", "    for P in (1000, 2000):\n        if P not in c3:",
     "    for P in (1000,):\n        if P not in c3:"),
    ("K5: C3 not computed ignored",
     "kfail(\"K5\", f\"C3 not computed at {P} MHz (no tolerance or no stall case)\")", "None"),
    # read checks
    ("read: ret not checked", "        if ret != 0:\n", "        if False:\n"),
    ("read: ta < tb -> <=", "if not ta < tb:", "if not ta <= tb:"),
    ("read: write overlap -> contained", "if t1 and tb > t0 and ta < t1:",
     "if t1 and ta > t0 and tb < t1:"),
    ("sampler: write span not passed", "read_checks(rep, name, fail, csw[\"t0\"], csw[\"t1\"])",
     "read_checks(rep, name, fail)"),
    # sampler checks
    ("sampler: csw_error ignored", "if rep[\"csw_error\"] or rep[\"csw\"] is None:",
     "if rep[\"csw\"] is None:"),
    ("sampler: same-rate off",
     "    if not ep[\"same_rate\"]:\n        fail(\"epoch\", f\"{name}: the same-rate check: the 8",
     "    if False:\n        fail(\"epoch\", f\"{name}: the same-rate check: the 8"),
    ("sampler: epoch empty off",
     "    if not ep[\"ok\"]:\n        fail(\"epoch\", f\"{name}: the epoch intersection (brackets",
     "    if False:\n        fail(\"epoch\", f\"{name}: the epoch intersection (brackets"),
    ("sampler: K4 off",
     "kfail(\"K4\", f\"{name}: the same-rate check with s_memtime gives a common offset\")\n"
     "    csw = rep[\"csw\"]",
     "None\n    csw = rep[\"csw\"]"),
    ("defined: check off", "if nd < MIN_DEFINED:", "if False:"),
    ("defined: 32 -> 20", "MIN_DEFINED = 32 ", "MIN_DEFINED = 20 "),
    ("w2end off", "if rep[\"end2\"] != END_PAST:", "if False:"),
    ("levelA off", "elif not xw[\"level\"]:", "elif False:"),
    ("window check off", "if not xw[\"window\"]:", "if False:"),
    ("arrived check off", "if not xw[\"arrived\"]:\n                    fail(\"arrived\"",
     "if False:\n                    fail(\"arrived\""),
    ("awin: MIN_ARRIVED 3 -> 2", "MIN_ARRIVED = 3 ", "MIN_ARRIVED = 2 "),
    ("awin: < -> <=", "if len(awd) < MIN_ARRIVED:", "if len(awd) <= MIN_ARRIVED:"),
    ("premise off", "if an[\"q\"][b] < an[\"q\"][a] * (1 - 2 * tqB):", "if False:"),
    # the load's checks
    ("load: load_error ignored", "if lr.get(\"load_error\"):", "if False:"),
    ("load: bracket count off", "if len(lr[\"br\"]) != LOAD_BRACKETS:", "if False:"),
    ("load: record count off", "if len(lr[\"recs\"]) != LOAD_GROUPS:", "if False:"),
    ("load: LOAD_GROUPS 4096 -> 4095", "LOAD_GROUPS, LOAD_BRACKETS = 4096, 16",
     "LOAD_GROUPS, LOAD_BRACKETS = 4095, 16"),
    ("load: workgroup index off", "if wg != j or not m1 > m0 or not r1 > r0:",
     "if not m1 > m0 or not r1 > r0:"),
    ("load: m1 > m0 off", "if wg != j or not m1 > m0 or not r1 > r0:", "if wg != j or not r1 > r0:"),
    ("load: c1 > c0 off", "if not lr[\"c1\"] > lr[\"c0\"]:", "if False:"),
    ("load: same-rate off",
     "    if not ep[\"same_rate\"]:\n        fail(\"epoch\", f\"{name}: the same-rate check: no common",
     "    if False:\n        fail(\"epoch\", f\"{name}: the same-rate check: no common"),
    ("load: K4 off",
     "kfail(\"K4\", f\"{name}: the same-rate check with s_memtime gives a common offset\")\n"
     "    read_checks(lr",
     "None\n    read_checks(lr"),
    ("load: read checks off", "    read_checks(lr, name, fail)\n    ul = under_load",
     "    ul = under_load"),
    ("load: under-load check off", "if reads and not ul:", "if False:"),
    # rule 1 itself
    ("rule 1: K failures do not stop", "    if fails or ctl:\n        return finish(X, 1)",
     "    if fails:\n        return finish(X, 1)"),
    ("rule 1: data fails do not stop", "    if fails or ctl:\n        return finish(X, 1)",
     "    if ctl:\n        return finish(X, 1)"),
    # the windows and tol_qs, the noise-bound check of q
    ("windows: WIN 32 -> 16", "WIN = 32 ", "WIN = 16 "),
    ("windows: HEAD -> 0", "if min(pre[0], qw[0], post[0]) < HEAD or", "if min(pre[0], qw[0], post[0]) < 0 or"),
    ("q_s mean", "    return med(qs), qs\n", "    return statistics.mean(qs), qs\n"),
    ("tol_qs: dm step dropped", "                for em in (-1, 1):\n", "                for em in (0,):\n"),
    ("bound_qs off", "            if h > ttr:\n", "            if False:\n"),
    ("bound_qs: > -> >=", "            if h > ttr:\n", "            if h >= ttr:\n"),
    ("bound_qs: held-out with the steps", "ttr, h = qs_bound(tr, qtr), qs_plain(ho, qtr)",
     "ttr, h = qs_bound(tr, qtr), qs_bound(ho, qtr)"),
    ("TRAIN split: train = all reps", "tr = [(rep, an) for k, rep, an in ra if k < TRAIN]",
     "tr = [(rep, an) for k, rep, an in ra if True]"),
    ("TRAIN split: held-out = all reps", "ho = [(rep, an) for k, rep, an in ra if k >= TRAIN]",
     "ho = [(rep, an) for k, rep, an in ra if True]"),
    # rule 2
    ("rule 2 off", "    if zero:\n", "    if False:\n"),
    ("rule 2: steady reads not looked at",
     "            if 0 in rep[\"v\"]:\n                zero.append(rep[\"name\"])\n        for _, lr",
     "            if False:\n                zero.append(rep[\"name\"])\n        for _, lr"),
    ("rule 2: load reads not looked at", "if any(lr[\"v\"][i] == 0 for i in ul):", "if False:"),
    ("rule 2: ramp reads not looked at", "        if 0 in row[\"rep\"][\"v\"]:\n", "        if False:\n"),
    # v's tolerances, rule 3
    ("v_tol: step dropped", "return vL, max(abs(v / vL - 1) for v in vs) + step / vL, step",
     "return vL, max(abs(v / vL - 1) for v in vs), step"),
    ("v_tol: all-equal step 0", "if len(d) > 1 else 1", "if len(d) > 1 else 0"),
    ("v_L mean", "    vL = med(vs)\n", "    vL = statistics.mean(vs)\n"),
    ("v_bound: <= -> <", "return h <= t, t, h", "return h < t, t, h"),
    ("rule 3: steady v bound ignored",
     "            nb_fail.append(f\"{x['case']}: v's held-out worst {h:.6f} > train tol_v {t:.6f}\")",
     "            pass"),
    ("rule 3: load v bound ignored",
     "            nb_fail.append(f\"rd-load-{P}-{msg}: v_H's held-out worst {h:.6f} > train tol_vH {t:.6f}\")",
     "            pass"),
    ("rule 3 off", "    if nb_fail:\n", "    if False:\n"),
    # the steady rules (section 5)
    ("Rc: vr * qr", "z[\"Rc\"], z[\"tc\"] = vr / qr,", "z[\"Rc\"], z[\"tc\"] = vr * qr,"),
    ("tc: tol_qs dropped", "z[\"tc\"] = vr / qr, x[\"tol_v\"] + A[\"tol_v\"] + x[\"tol_qs\"] + A[\"tol_qs\"]",
     "z[\"tc\"] = vr / qr, x[\"tol_v\"] + A[\"tol_v\"]"),
    ("Rr: P / ANCHOR dropped", "z[\"Rr\"], z[\"tr\"] = vr / (P / ANCHOR),", "z[\"Rr\"], z[\"tr\"] = vr,"),
    ("tr: the anchor's tol_v dropped", "x[\"tol_v\"] + A[\"tol_v\"]\n        z[\"gL\"]",
     "x[\"tol_v\"]\n        z[\"gL\"]"),
    ("gL: P / ANCHOR dropped", "z[\"gL\"] = qr / (P / ANCHOR) - 1", "z[\"gL\"] = qr - 1"),
    ("L-clk always", "z[\"Lclk\"], z[\"Lreq\"] = within(z[\"Rc\"], z[\"tc\"]), within(z[\"Rr\"], z[\"tr\"])",
     "z[\"Lclk\"], z[\"Lreq\"] = True, within(z[\"Rr\"], z[\"tr\"])"),
    ("L-req always", "z[\"Lclk\"], z[\"Lreq\"] = within(z[\"Rc\"], z[\"tc\"]), within(z[\"Rr\"], z[\"tr\"])",
     "z[\"Lclk\"], z[\"Lreq\"] = within(z[\"Rc\"], z[\"tc\"]), True"),
    ("L-disc never", "z[\"Ldisc\"] = outside(", "z[\"Ldisc\"] = False and outside("),
    ("within: <= -> <", "    return abs(x - 1) <= t\n", "    return abs(x - 1) < t\n"),
    ("outside: strict -> inclusive", "    return x < lo or x > hi\n", "    return x <= lo or x >= hi\n"),
    ("Lc: q_H / q_s dropped", "z[\"Lc\"] = (y[\"v_H\"] / x[\"v_L\"]) / hq", "z[\"Lc\"] = (y[\"v_H\"] / x[\"v_L\"])"),
    ("hc: dev_rd dropped", "z[\"hc\"] = x[\"tol_v\"] + y[\"tol_vH\"] + y[\"dev_rd\"] + x[\"tol_qs\"]",
     "z[\"hc\"] = x[\"tol_v\"] + y[\"tol_vH\"] + x[\"tol_qs\"]"),
    ("hc: tol_qs dropped", "z[\"hc\"] = x[\"tol_v\"] + y[\"tol_vH\"] + y[\"dev_rd\"] + x[\"tol_qs\"]",
     "z[\"hc\"] = x[\"tol_v\"] + y[\"tol_vH\"] + y[\"dev_rd\"]"),
    ("hr: tol_vH dropped", "z[\"Lr\"], z[\"hr\"] = y[\"v_H\"] / x[\"v_L\"], x[\"tol_v\"] + y[\"tol_vH\"]",
     "z[\"Lr\"], z[\"hr\"] = y[\"v_H\"] / x[\"v_L\"], x[\"tol_v\"]"),
    ("H-clk always", "z[\"Hclk\"], z[\"Hreq\"] = within(z[\"Lc\"], z[\"hc\"]), within(z[\"Lr\"], z[\"hr\"])",
     "z[\"Hclk\"], z[\"Hreq\"] = True, within(z[\"Lr\"], z[\"hr\"])"),
    ("H-req always", "z[\"Hclk\"], z[\"Hreq\"] = within(z[\"Lc\"], z[\"hc\"]), within(z[\"Lr\"], z[\"hr\"])",
     "z[\"Hclk\"], z[\"Hreq\"] = within(z[\"Lc\"], z[\"hc\"]), True"),
    ("H-disc never", "z[\"Hdisc\"] = outside(hq,", "z[\"Hdisc\"] = False and outside(hq,"),
    # K2, K3
    ("K2: the clock half not required", "k2_ok = all(not S[P][\"K2\"][2] and not S[P][\"K2\"][3] for P in POINTS)",
     "k2_ok = all(not S[P][\"K2\"][3] for P in POINTS)"),
    ("K2: the request half not required", "k2_ok = all(not S[P][\"K2\"][2] and not S[P][\"K2\"][3] for P in POINTS)",
     "k2_ok = all(not S[P][\"K2\"][2] for P in POINTS)"),
    ("K2: nearest -> P itself", ".get(P, nearest(P))", ".get(P, P)"),
    ("K3 ignored", "k3_ok = all(not S[P][\"K3\"][1] for P in POINTS if P != ANCHOR)", "k3_ok = True"),
    ("K3 at the anchor too", "k3_ok = all(not S[P][\"K3\"][1] for P in POINTS if P != ANCHOR)",
     "k3_ok = all(not S[P][\"K3\"][1] for P in POINTS)"),
    ("K3: against tr", "z[\"K3\"] = (vr / k3x, within(vr / k3x, z[\"tc\"]))",
     "z[\"K3\"] = (vr / k3x, within(vr / k3x, z[\"tr\"]))"),
    # MOVE (rule 4)
    ("MOVE off", "    if not move > trB:\n", "    if False:\n"),
    ("MOVE: > -> >=", "    if not move > trB:\n", "    if not move >= trB:\n"),
    # the ramp's classification
    ("eB: tol_qs term dropped", "eB, rB = 2 * xB[\"tol_v\"] + 2 * xB[\"tol_qs\"], 2 * xB[\"tol_v\"]",
     "eB, rB = 2 * xB[\"tol_v\"], 2 * xB[\"tol_v\"]"),
    ("eB: 2 -> 1", "eB, rB = 2 * xB[\"tol_v\"] + 2 * xB[\"tol_qs\"], 2 * xB[\"tol_v\"]",
     "eB, rB = xB[\"tol_v\"] + xB[\"tol_qs\"], 2 * xB[\"tol_v\"]"),
    ("eB: 2 -> 4", "eB, rB = 2 * xB[\"tol_v\"] + 2 * xB[\"tol_qs\"], 2 * xB[\"tol_v\"]",
     "eB, rB = 4 * xB[\"tol_v\"] + 4 * xB[\"tol_qs\"], 2 * xB[\"tol_v\"]"),
    ("rB: 2 -> 1", "eB, rB = 2 * xB[\"tol_v\"] + 2 * xB[\"tol_qs\"], 2 * xB[\"tol_v\"]",
     "eB, rB = 2 * xB[\"tol_v\"] + 2 * xB[\"tol_qs\"], xB[\"tol_v\"]"),
    ("disc off", "if not an[\"post\"][i] / qB * (1 + eB) < 1 - rB:", "if False:"),
    ("disc: (1 + eB) -> (1 - eB)", "if not an[\"post\"][i] / qB * (1 + eB) < 1 - rB:",
     "if not an[\"post\"][i] / qB * (1 - eB) < 1 - rB:"),
    ("disc: rB dropped", "if not an[\"post\"][i] / qB * (1 + eB) < 1 - rB:",
     "if not an[\"post\"][i] / qB * (1 + eB) < 1:"),
    ("clk: lo with (1 + eB)", "lo, hi = an[\"pre\"][i] / qB * (1 - eB), an[\"post\"][i] / qB * (1 + eB)",
     "lo, hi = an[\"pre\"][i] / qB * (1 + eB), an[\"post\"][i] / qB * (1 + eB)"),
    ("clk: hi with (1 - eB)", "lo, hi = an[\"pre\"][i] / qB * (1 - eB), an[\"post\"][i] / qB * (1 + eB)",
     "lo, hi = an[\"pre\"][i] / qB * (1 - eB), an[\"post\"][i] / qB * (1 - eB)"),
    ("clk: pre and post swapped", "lo, hi = an[\"pre\"][i] / qB * (1 - eB), an[\"post\"][i] / qB * (1 + eB)",
     "lo, hi = an[\"post\"][i] / qB * (1 - eB), an[\"pre\"][i] / qB * (1 + eB)"),
    ("clk: strict bounds", "\"clk\" if lo <= u <= hi else", "\"clk\" if lo < u < hi else"),
    ("req: rB -> eB", "\"req\" if abs(u - 1) <= rB else", "\"req\" if abs(u - 1) <= eB else"),
    ("classes: req tested before clk",
     "row[\"cls\"][i] = \"clk\" if lo <= u <= hi else \"req\" if abs(u - 1) <= rB else \"none\"",
     "row[\"cls\"][i] = \"req\" if abs(u - 1) <= rB else \"clk\" if lo <= u <= hi else \"none\""),
    ("v_B mean", "row[\"v_B\"] = med([rep[\"v\"][i] for i in row[\"aw\"]])",
     "row[\"v_B\"] = statistics.mean([rep[\"v\"][i] for i in row[\"aw\"]])"),
    # K1, K6
    ("K1: s 2 ms -> 1 ms", "K1_S = 2 * TICK_MS", "K1_S = 1 * TICK_MS"),
    ("K1: MIN_ELIG 3 -> 4", "MIN_ELIG = 3 ", "MIN_ELIG = 4 "),
    ("K1: +s only", "row[\"elig\"][+K1_S] >= MIN_ELIG and row[\"elig\"][-K1_S] >= MIN_ELIG for row",
     "row[\"elig\"][+K1_S] >= MIN_ELIG for row"),
    ("K1: -s only", "row[\"elig\"][+K1_S] >= MIN_ELIG and row[\"elig\"][-K1_S] >= MIN_ELIG for row",
     "row[\"elig\"][-K1_S] >= MIN_ELIG for row"),
    ("K1: separation -> never", "if slo > hi or shi < lo:", "if slo > hi and shi < lo:"),
    ("K6: no read between ignored", "                    if not inside:\n", "                    if False:\n"),
    ("K6: not arrived not a K6 failure", "if lv is None or not mw[0][\"arrived\"]:", "if lv is None:"),
    # rules 5-9
    ("rule 5: MIN_DISC 3 -> 2", "MIN_DISC = 3 ", "MIN_DISC = 2 "),
    ("rule 5: MIN_DISC 3 -> 4", "MIN_DISC = 3 ", "MIN_DISC = 4 "),
    ("rule 5: the repetition count dropped", "if short or len(judged) < REPS:", "if short:"),
    ("rule 6: none reads allowed", "if (cnt[\"req\"] == cnt[\"none\"] == 0 and", "if (cnt[\"req\"] == 0 and"),
    ("rule 6: L-clk not required", "every(\"Lclk\") and every(\"Hclk\")", "every(\"Hclk\")"),
    ("rule 6: H-clk not required", "every(\"Lclk\") and every(\"Hclk\")", "every(\"Lclk\")"),
    ("rule 6: the L-disc gate dropped",
     "            and all(not S[P][\"Lreq\"] for P in POINTS if S[P][\"Ldisc\"])\n", "            and True\n"),
    ("rule 6: K2 ignored", "        if k1_ok and k2_ok and k3_ok:\n", "        if k1_ok and k3_ok:\n"),
    ("rule 6: K1 ignored", "        if k1_ok and k2_ok and k3_ok:\n", "        if k2_ok and k3_ok:\n"),
    ("rule 6: K1 failing gives FAIL", "return finish(X, 6, sub=\"INCONCLUSIVE\")", "return finish(X, 6, sub=\"FAIL\")"),
    ("rule 7: none reads allowed", "if (cnt[\"clk\"] == cnt[\"none\"] == 0 and", "if (cnt[\"clk\"] == 0 and"),
    ("rule 7: H-req not required", "every(\"Lreq\") and every(\"Hreq\")", "every(\"Lreq\")"),
    ("rule 7: the H-disc gate dropped",
     "            and all(not S[P][\"Hclk\"] for P in POINTS if S[P][\"Hdisc\"])):\n", "            and True):\n"),
    ("rule 7: K2 ignored", "        if k2_ok and k3_ok:\n            return finish(X, 7)",
     "        if k3_ok:\n            return finish(X, 7)"),
    ("rule 8 off", "    if cnt[\"clk\"] == cnt[\"req\"] == 0:\n", "    if False:\n"),
    ("rule 8: clk reads allowed", "    if cnt[\"clk\"] == cnt[\"req\"] == 0:\n", "    if cnt[\"req\"] == 0:\n"),
    # the disturbance report and the lag (printed beside the verdict, never a class)
    ("disturbance: steady stalls never SEEN", "(\"SEEN\" if s_ else \"NONE\", len(s_))", "(\"NONE\", len(s_))"),
    ("disturbance: load <= -> <", "(\"NONE\" if dv <= tl else \"SEEN\", dv, tl)",
     "(\"NONE\" if dv < tl else \"SEEN\", dv, tl)"),
    ("disturbance: ramp stalls never SEEN (print only)", "dist[c] = (\"SEEN\" if n_ else \"NONE\", n_)",
     "dist[c] = (\"NONE\", n_)"),
    ("lag: a tie to the later shift (print only)", "if best is None or bad < best[1] or",
     "if best is None or bad <= best[1] or"),
]

# target mutants, in smuclk_target.py
MT = [
    ("T1: steady reads not checked",
     "            if n:\n                bad.append(f\"rd-ctl-",
     "            if False:\n                bad.append(f\"rd-ctl-"),
    ("T1: load reads not checked",
     "            if n:\n                bad.append(f\"rd-load-",
     "            if False:\n                bad.append(f\"rd-load-"),
    ("T1: every load read, not under load", "n = sum(1 for i in ul if lr[\"v\"][i] != P)",
     "n = sum(1 for v in lr[\"v\"] if v != P)"),
    ("T1: no read under load ignored", "        if nl == 0:\n", "        if False:\n"),
    ("T1: H-disc ignored", "    if not S[2000][\"Hdisc\"]:\n", "    if False:\n"),
    ("T1: H-disc at 1000", "    if not S[2000][\"Hdisc\"]:\n", "    if not S[1000][\"Hdisc\"]:\n"),
    ("T2: falls ignored", "        if falls:\n", "        if False:\n"),
    ("T2: rises counted as falls", "falls = sum(1 for _, a, b in ch if b < a)",
     "falls = sum(1 for _, a, b in ch if b > a)"),
    ("T2: change count off", "if len(ch) < T2_MIN_CHANGES:", "if False:"),
    ("T2: MIN_CHANGES 15 -> 25", "T2_MIN_CHANGES = 15 ", "T2_MIN_CHANGES = 25 "),
    ("T2: MIN_CHANGES 15 -> 5", "T2_MIN_CHANGES = 15 ", "T2_MIN_CHANGES = 5 "),
    ("T2: LO 0.8 -> 0.1 ms", "T2_LO, T2_HI = 8 * TICK_MS // 10,", "T2_LO, T2_HI = 1 * TICK_MS // 10,"),
    ("T2: HI 1.2 -> 1.0 ms", ", 12 * TICK_MS // 10    # H3: [0.8, 1.2] ms", ", 10 * TICK_MS // 10    # H3"),
    ("T2: HI 1.2 -> 2.5 ms", ", 12 * TICK_MS // 10    # H3: [0.8, 1.2] ms", ", 25 * TICK_MS // 10    # H3"),
    ("T2: the interval check off", "if m is None or not T2_LO <= m <= T2_HI:", "if m is None:"),
    ("T2: the first interval kept", "for a, b in zip(ch, ch[1:])][1:]", "for a, b in zip(ch, ch[1:])]"),
    ("T2: a change at the old read's tb", "out.append(((rep[\"tb\"][a] + rep[\"ta\"][b]) / 2,",
     "out.append((rep[\"tb\"][a],"),
    ("T3: BACK 1.2 -> 0 ms", "T3_BACK = 12 * TICK_MS // 10 ", "T3_BACK = 0 * TICK_MS // 10 "),
    ("T3: BACK 1.2 -> 2.4 ms", "T3_BACK = 12 * TICK_MS // 10 ", "T3_BACK = 24 * TICK_MS // 10 "),
    ("T3: moved later, not earlier", "back = V.shifted(rep, an, i, -T3_BACK)", "back = V.shifted(rep, an, i, T3_BACK)"),
    ("T3: lo' with (1 + eB)", "if not back[0] / qB * (1 - eB) <= u", "if not back[0] / qB * (1 + eB) <= u"),
    ("T3: eB dropped from lo'", "if not back[0] / qB * (1 - eB) <= u", "if not back[0] / qB <= u"),
    ("T3: hi from the moved span", "<= an[\"post\"][i] / qB * (1 + eB):", "<= back[1] / qB * (1 + eB):"),
    ("T3: outside reads ignored", "        if out:\n", "        if False:\n"),
    ("T3: the counted gate off", "if not disc or counted < T3_MIN_COUNTED * len(disc):", "if not disc:"),
    ("T3: MIN_COUNTED 0.9 -> 1.0", "T3_MIN_COUNTED = 0.9 ", "T3_MIN_COUNTED = 1.0 "),
    ("gate: the rule dropped", "if X[\"rule\"] < 4 or \"rp\" not in X:", "if \"rp\" not in X:"),
    ("outcome: any test passing supports", "outcome = \"SUPPORTED\" if not failed else",
     "outcome = \"SUPPORTED\" if len(failed) < 3 else"),
]

ALL = [(VERDICT,) + m for m in M] + [(TARGET,) + m for m in MT]


def run(n, fname, name, old, new, srcs, out):
    src = srcs[fname]
    head, mark, tail = src.partition(MARKS[fname])
    c = head.count(old)
    if not mark or c != 1:
        return n, name, f"BAD MUTANT ({c} matches)"
    d = os.path.join(out, f"m{n:03d}")
    os.makedirs(d)
    if fname == TARGET:
        # the mutated target imports the unmutated verdict beside it (its own sys.path insert)
        with open(os.path.join(d, VERDICT), "w", encoding="utf-8", newline="\n") as f:
            f.write(srcs[VERDICT])
    path = os.path.join(d, fname)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(head.replace(old, new) + mark + tail)
    # the copy imports clksw_judge / smuclk_judge (and theirs) through HERE: point it home
    p = subprocess.run([sys.executable, "-I", "-c",
                        "import sys, runpy; p, h, t = sys.argv[1:4]; sys.argv = [p, '--selftest']; "
                        "sys.path[:0] = [h, t]; "
                        "runpy.run_path(p, run_name='__main__')",
                        path, HERE, os.path.join(HERE, "..", "..", "tools")],
                       capture_output=True, text=True)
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
    names = [m[1] for m in ALL]
    pairs = [(m[0], m[2], m[3]) for m in ALL]
    if (len(set(names)) != len(names) or len(set(pairs)) != len(pairs)
            or not set(EXPECTED_SURVIVORS) <= set(names)):
        print("the mutant names or changes are not unique, or a listed survivor is not a mutant")
        return 1
    srcs = {}
    for fname in (VERDICT, TARGET):
        with open(os.path.join(HERE, fname), encoding="utf-8") as f:
            srcs[fname] = f.read()
    with tempfile.TemporaryDirectory(prefix="smuclk_mutate_") as out:
        with cf.ThreadPoolExecutor(jobs) as ex:
            res = sorted(ex.map(lambda a: run(*a, srcs, out),
                                [(i, *m) for i, m in enumerate(ALL)]))
    for n, name, r in res:
        print(f"{n:3d} {name}: {r}", flush=True)
    bad = [name for _, name, r in res if r.startswith("BAD")]
    surv = [name for _, name, r in res if r == "SURVIVED"]
    unexpected = [s for s in surv if s not in EXPECTED_SURVIVORS]
    gone = [s for s in EXPECTED_SURVIVORS if s not in surv]
    print(f"{len(res) - len(surv) - len(bad)} killed, {len(surv)} survived, of {len(res)} "
          f"({len(M)} verdict, {len(MT)} target)")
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
