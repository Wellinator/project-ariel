#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S7: the mutation run of S7's judges and the word tests' check logic.

    char_mutate.py [--jobs N] [--only judge,fit,words] [--names FILE]

The pattern of tests/perf/clksw_mutate.py and smuclk_mutate.py (docs/DECISIONS.md 2026-11-29: one
mutation run per step, at its end). Each mutant changes one file above its selftest marker at
exactly one place: a rule's comparison, a threshold, a tolerance term, a control, a data check, a
reader's check. It is killed when the mutated copy's own test exits non-zero:
  char_judge.py       its --selftest (the worlds of char_judge_selftest.py, which import the
                      mutated copy: the copy is imported first, as char_judge);
  char_fit.py         its --selftest (in the file, below the marker);
  pc_words_test.py    python3 pc_words_test.py ./pc_sample (the dumps of the built program and the
  pm_words_test.py    controls on them); the check logic only (compare, the lint, structure()).
Copies are written to a temporary directory; a copy's HERE points at tests/perf. Before the mutants
each unmutated copy runs the same way and must pass (else exit 2: the harness, or a missing
pc_sample / pm_sample build, would kill every mutant). One line per mutant, then the survivors.

Exit: 0 when the survivors are exactly the EXPECTED_SURVIVORS table below (each with its reason);
1 when a mutant survives that is not in the table, or a listed one is killed (the table is kept
honest both ways), or a mutant does not match its source text exactly once; 2 an unmutated copy
fails; 3 usage. --only runs a subset, --names FILE only the mutants named in FILE (one name a
line; an unknown name is a usage error); the table is then checked for that subset only, but every
mutant of the whole set must still match its source text exactly once (checked before any run). Not part
of `make check` (`make mutate-char`, in the build container: the word tests run the built programs).
It takes about 70 minutes on the dev PC (8 CPUs; 432 mutants, char_judge's selftest 75 s each).
"""
import concurrent.futures as cf
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.normpath(os.path.join(HERE, "..", "..", "tools"))
JUDGE, FIT, PCW, PMW = "char_judge.py", "char_fit.py", "pc_words_test.py", "pm_words_test.py"
MARKS = {JUDGE: "# ================================================================ selftest",
         FIT: "# ---------------------------------------------------------------- selftest",
         PCW: "if __name__ == \"__main__\":", PMW: "if __name__ == \"__main__\":"}
GROUP = {JUDGE: "judge", FIT: "fit", PCW: "words", PMW: "words"}
HERE_LINE = "HERE = os.path.dirname(os.path.abspath(__file__))\n"
TIMEOUT = 900

# name: why the test cannot see it (equivalent, below what the synthetic world resolves, print only)
EXPECTED_SURVIVORS = {
    # char_judge.py
    "J W_q: the clocks mixed": "equivalent: the only refs of the same run and state at another clock "
                               "would be the offset's, whose state is 'off'; the workloads' refs have "
                               "no state",
    "J branch: --branch overrides run 0b": "equivalent: a --branch equal to run 0b's changes nothing; "
                                           "a different one makes the other branch's cases (all of "
                                           "runs 1-4 given) an input error either way",
    "J table: dT not given (print only)": "print only: char_fit.py reads dT for its report line, no "
                                          "rule uses it",
    "J load: a kind-9 record without --counters accepted": "equivalent: the next check wants the "
                                                           "closing bracket there and refuses the "
                                                           "kind-9 record (an input error either way)",
    "J H-cnt: one point enough": "equivalent for the class: one point makes the rule's median that "
                                 "point, and the control either passes (the point is L1-2000-cold) "
                                 "or is not judged: NOT A CLOCK either way, only the reason differs",
    # char_fit.py
    "F lstsq: too few points accepted": "equivalent: with m < n the columns past the m-th have no row "
                                        "below the diagonal, their pivots are 0 and the rank check "
                                        "refuses them (NotIdentified either way)",
    "F RANK_TOL 1e-3": "below the worlds' resolution: no world has a pivot between 1e-9 and 1e-3 of the "
                       "largest (a column is either cleanly identified or exactly collinear, A16); the "
                       "threshold is a numerical zero, not a measured tolerance",
    "F C_COUNT the mean": "below the worlds' resolution: the sensor points' C_COUNT agree within the q "
                          "noise (2e-5), so mean and median differ by < 1e-5, far inside every tolerance",
    "F c2: a miss at 2 tol": "below the worlds' resolution: the clock-only model's largest training "
                             "residual is either 0 (the c2 world, no activity term) or tens of tol_P",
    "F the judged form D-act when fitted": "equivalent since amendment 3 D2: D-act is fitted only when D-pow "
                                           "fails (the ACTIVITY + TEMPERATURE branch that also fitted it is gone), "
                                           "so 'act fitted' and 'D-pow failed' are the same condition",
    "F c5: the 2000 prediction": "equivalent in the worlds: every synthetic drop is linear in f, so the "
                                 "1000 and 2000 predictions miss 1500 by the same amount (A20); c5's "
                                 "verdict is the same with either",
}

# ---------------------------------------------------------------- char_judge.py
MJ = [
    # 7.5 (amendment 1 B1)
    ("J 7.5 family 0.05 -> 0.1", "NB_FAMILY = 0.05 ", "NB_FAMILY = 0.1 "),
    ("J nb_series: A 4 series per row -> 3", "14 * (4 if br == \"A\" else 9)", "14 * (3 if br == \"A\" else 9)"),
    ("J nb_series: B 9 series per row -> 8", "14 * (4 if br == \"A\" else 9)", "14 * (4 if br == \"A\" else 8)"),
    ("J nb_series: 14 sensor rows -> 13 (amendment 3 D2)", "return 14 * (4 if", "return 13 * (4 if"),
    ("J nb_series: the workloads not counted", "else 9) + 6 * 2 + 4 * 2", "else 9) + 6 * 2"),
    ("J nb_m: <= -> <", "        if p <= alpha:\n", "        if p < alpha:\n"),
    ("J nb_m: the second half n // 2", "    n2 = n - n // 2\n    for m", "    n2 = n // 2\n    for m"),
    ("J 7.5 rule: the m-th -> (m + 1)-th largest", "th = sorted(a, reverse=True)[m - 1]",
     "th = sorted(a, reverse=True)[min(m, len(a) - 1)]"),
    ("J 7.5 rule: >= th -> > th", "for i, v in enumerate(a) if v >= th)", "for i, v in enumerate(a) if v > th)"),
    ("J 7.5 rule: second half from n // 2 + 1", "return not all(i >= len(x) // 2 for", "return not all(i > len(x) // 2 for"),
    ("J 7.5 rule: deviation from the first half's median", "    c = med(x)\n    a = [abs(v - c)",
     "    c = med(x[:len(x) // 2])\n    a = [abs(v - c)"),
    ("J 7.5 off", "        elif not ok:\n            n = len(x)", "        elif False:\n            n = len(x)"),
    ("J dev: all zeros -> inf", "return 0.0 if all(v == 0 for v in x) else float(\"inf\")", "return float(\"inf\")"),
    # the kernel log (section 6)
    ("J kernel log off", "        if len(L) != want or odd:\n", "        if False:\n"),
    ("J kernel log: the set lines' text not read",
     "odd = [x for x in L if not x.endswith(UNSUPPORTED)] if want else L", "odd = [] if want else L"),
    ("J kernel log: more set lines accepted", "        if len(L) != want or odd:\n", "        if len(L) < want or odd:\n"),
    ("J SET_LINES 9 -> 8", "SET_LINES = 9\n", "SET_LINES = 8\n"),
    # 7.6 and the case's state
    ("J 7.6: exit 8 a FAIL", "NOT_JUDGED_EXITS = {8, 9, 48, 49}", "NOT_JUDGED_EXITS = {9, 48, 49}"),
    ("J 7.6: exit 9 a FAIL", "NOT_JUDGED_EXITS = {8, 9, 48, 49}", "NOT_JUDGED_EXITS = {8, 48, 49}"),
    ("J 7.6: exit 48 a FAIL", "NOT_JUDGED_EXITS = {8, 9, 48, 49}", "NOT_JUDGED_EXITS = {8, 9, 49}"),
    ("J 7.6: exit 49 a FAIL", "NOT_JUDGED_EXITS = {8, 9, 48, 49}", "NOT_JUDGED_EXITS = {8, 9, 48}"),
    ("J 7.6: every exit not judged",
     "        if ex in NOT_JUDGED_EXITS or (ex == L4_CUTOFF_EXIT and c[\"role\"][\"kind\"] == \"L4\"):\n",
     "        if True:\n"),
    ("J a case's data fails ignored", "    if c[\"fails\"]:\n        return f\"FAIL: {c['name']}",
     "    if False:\n        return f\"FAIL: {c['name']}"),
    ("J a case's kernel log ignored", "    if c.get(\"klog\"):\n", "    if False:\n"),
    # 7.2: the counts in every file
    ("J 7.2 counts differ: off", "    if len(seen) > 1:\n", "    if False:\n"),
    ("J 7.2 counts: kind-9 records not read", "            if r and r[\"pc\"]:\n", "            if False:\n"),
    # the branch (4.2.1)
    ("J branch: 3 samples -> 2", "br = \"A\" if n and min(n) >= 3 else \"B\"", "br = \"A\" if n and min(n) >= 2 else \"B\""),
    ("J branch: 3 samples -> 4", "br = \"A\" if n and min(n) >= 3 else \"B\"", "br = \"A\" if n and min(n) >= 4 else \"B\""),
    ("J branch: the best repetition", "br = \"A\" if n and min(n) >= 3 else \"B\"", "br = \"A\" if n and max(n) >= 3 else \"B\""),
    ("J inside: cp_e not read", "if lo <= s[\"cp_s\"] and s[\"cp_e\"] <= hi)", "if lo <= s[\"cp_s\"] <= hi)"),
    ("J windows: the second sample's cp_e not read", "if a[\"cp_s\"] >= lo and b[\"cp_e\"] <= hi]",
     "if a[\"cp_s\"] >= lo and b[\"cp_s\"] <= hi]"),
    ("J windows: the first sample's start not read", "if a[\"cp_s\"] >= lo and b[\"cp_e\"] <= hi]",
     "if b[\"cp_e\"] <= hi]"),
    ("J fit_line: the residual 0", "    res = max(abs(y - (a + k * x)) for x, y in pts)\n", "    res = 0\n"),
    # the sampler's brackets (K-c)
    ("J bracket counts: neighbours not checked",
     "if (k > 0 and a[\"cp_s\"] < spans[k - 1][1]) or (k + 1 < len(spans) and b[\"cp_e\"] > spans[k + 1][0]):",
     "if False:"),
    ("J bracket counts: s_lo by its cp_s", "lo = [x for x in s if x[\"cp_e\"] <= c0]", "lo = [x for x in s if x[\"cp_s\"] <= c0]"),
    ("J bracket counts: s_hi the last", "a, b = lo[-1], hi[0]", "a, b = lo[-1], hi[-1]"),
    ("J bracket counts: s_lo the first", "a, b = lo[-1], hi[0]", "a, b = lo[0], hi[0]"),
    # the slope (4.2.1 B)
    ("J slope: Y growth not required", "ok = n8 > n4 and y8 > y4", "ok = n8 > n4"),
    ("J slope: N growth not required", "ok = n8 > n4 and y8 > y4", "ok = y8 > y4"),
    ("J slope: N / Y at 8192 (the launch kept)", "return {\"s\": (n8 - n4) / (y8 - y4), \"tol\"",
     "return {\"s\": n8 / y8, \"tol\""),
    ("J slope tol: the Y term dropped",
     "tol = (dev(N8) * n8 + dev(N4) * n4) / (n8 - n4) + (dev(Y8) * y8 + dev(Y4) * y4) / (y8 - y4)",
     "tol = (dev(N8) * n8 + dev(N4) * n4) / (n8 - n4)"),
    ("J slope tol: the N term dropped",
     "tol = (dev(N8) * n8 + dev(N4) * n4) / (n8 - n4) + (dev(Y8) * y8 + dev(Y4) * y4) / (y8 - y4)",
     "tol = (dev(Y8) * y8 + dev(Y4) * y4) / (y8 - y4)"),
    ("J slope: both zero not ok", "    if n4 == n8 == 0:\n        return {\"s\": 0.0",
     "    if False:\n        return {\"s\": 0.0"),
    # the launch and the tail (7.2 B)
    ("J launch/tail off", "        if e > t:\n            return f\"the {nm} differs",
     "        if False:\n            return f\"the {nm} differs"),
    ("J launch/tail: the tail only",
     "for nm, f in ((\"launch\", lambda r: r[\"w0\"] - r[\"c0\"]), (\"tail\", lambda r: r[\"c1\"] - r[\"w1\"])):",
     "for nm, f in ((\"tail\", lambda r: r[\"c1\"] - r[\"w1\"]),):"),
    ("J launch/tail: the launch only",
     "for nm, f in ((\"launch\", lambda r: r[\"w0\"] - r[\"c0\"]), (\"tail\", lambda r: r[\"c1\"] - r[\"w1\"])):",
     "for nm, f in ((\"launch\", lambda r: r[\"w0\"] - r[\"c0\"]),):"),
    ("J launch/tail: positivity off", "        if med(a) <= 0 or med(b) <= 0:\n", "        if False:\n"),
    ("J launch/tail: tolerance one dev", "e, t = abs(med(b) / med(a) - 1), dev(a) + dev(b)",
     "e, t = abs(med(b) / med(a) - 1), dev(a)"),
    # the pairs
    ("J dev_P1 over every pair", "\"dev_P1\": dev(per) if len(per) > 1 else 0.0",
     "\"dev_P1\": dev([p[\"P1\"] for p in allp])"),
    ("J ThrottlerStatus the smallest (7.4, reported)", "\"thr\": max(p[\"thr\"] for p in allp)}",
     "\"thr\": min(p[\"thr\"] for p in allp)}"),
    ("J the point's temperature the mean", "\"T\": med([p[\"T\"] for p in allp])",
     "\"T\": statistics.mean([p[\"T\"] for p in allp])"),
    ("J the point's temperature the largest", "\"T\": med([p[\"T\"] for p in allp])", "\"T\": max([p[\"T\"] for p in allp])"),
    # K-a
    ("J K-a: the idle range not judged", "            if e <= t and below:\n", "            if e <= t:\n"),
    ("J K-a: the rule not judged", "            if e <= t and below:\n", "            if below:\n"),
    ("J K-a tol: q's dev dropped", "t = tg[2000] + tg[1000] + dq[2000] + dq[1000]", "t = tg[2000] + tg[1000]"),
    ("J K-a tol: GUI_ACTIVE's dev dropped", "t = tg[2000] + tg[1000] + dq[2000] + dq[1000]", "t = dq[2000] + dq[1000]"),
    ("J K-a: against the nominal ratio 2", "e = abs((g[2000] / g[1000]) / (q[2000] / q[1000]) - 1)",
     "e = abs((g[2000] / g[1000]) / 2 - 1)"),
    ("J K-a: rejection off", "    if ka[\"result\"].startswith(\"FAIL\"):\n", "    if False:\n"),
    ("J K-a: GUI_ACTIVE alone rejected", "rej |= {\"COUNT\", \"GUI_ACTIVE\"}", "rej |= {\"GUI_ACTIVE\"}"),
    # K-b
    ("J K-b: n = 2 not allowed", "ns = [nn for nn in (1, 2) if", "ns = [nn for nn in (1,) if"),
    ("J K-b: tolerance 1", "all(a == nn * e for a, e in m)", "all(abs(a - nn * e) <= 1 for a, e in m)"),
    ("J K-b: the brackets' VALU not expected",
     "e1 = len(reps) * (r[\"groups\"] * V(vt, r[\"blob\"], r[\"iters\"]) + 2 * V(vt, r[\"blob\"], 1))",
     "e1 = len(reps) * r[\"groups\"] * V(vt, r[\"blob\"], r[\"iters\"])"),
    ("J K-b: the K-c cases not counted", "r[\"tag\"] in (\"ka\", \"kc1\", \"kc2\")", "r[\"tag\"] in (\"ka\",)"),
    ("J K-b: the alu cases not counted", "if not (r[\"kind\"] == \"alu\" and not r[\"noclk\"]) and not",
     "if not False and not"),
    ("J K-b: the noclk case counted", "if not (r[\"kind\"] == \"alu\" and not r[\"noclk\"]) and not",
     "if not (r[\"kind\"] == \"alu\") and not"),
    ("J K-b: FMA from the alu kind only", "fma = r[\"kind\"] == \"alu\" or r[\"blob\"] == \"alu_aco_clock\"",
     "fma = r[\"kind\"] == \"alu\""),
    ("J K-b: LDS off", "        if fma and lds != 0:\n", "        if False:\n"),
    ("J K-b: coverage off", "            if not (S and S[0][\"cp_e\"] < lo and S[-1][\"cp_s\"] > hi):\n",
     "            if False:\n"),
    ("J K-b: coverage: the end only", "if not (S and S[0][\"cp_e\"] < lo and S[-1][\"cp_s\"] > hi):",
     "if not (S and S[-1][\"cp_s\"] > hi):"),
    ("J K-b: coverage: the start only", "if not (S and S[0][\"cp_e\"] < lo and S[-1][\"cp_s\"] > hi):",
     "if not (S and S[0][\"cp_e\"] < lo):"),
    ("J K-b: idle off", "        elif idle_valu != 0:\n", "        elif False:\n"),
    ("J K-b': rejection off", "    if kb2[\"result\"].startswith(\"FAIL\") or (kb[\"result\"].startswith(\"FAIL\") and kb2[\"result\"] != \"PASS\"):", "    if False:"),
    ("J K-b': rejection: K-b' FAIL alone ignored", "    if kb2[\"result\"].startswith(\"FAIL\") or (kb[\"result\"].startswith(\"FAIL\") and kb2[\"result\"] != \"PASS\"):",
     "    if kb[\"result\"].startswith(\"FAIL\") and kb2[\"result\"] != \"PASS\":"),
    ("J K-b': rejection: K-b failed and K-b' not judged kept", "    if kb2[\"result\"].startswith(\"FAIL\") or (kb[\"result\"].startswith(\"FAIL\") and kb2[\"result\"] != \"PASS\"):", "    if kb2[\"result\"].startswith(\"FAIL\"):"),
    ("J K-b': rejection: K-b' PASS does not restore", "    if kb2[\"result\"].startswith(\"FAIL\") or (kb[\"result\"].startswith(\"FAIL\") and kb2[\"result\"] != \"PASS\"):",
     "    if kb2[\"result\"].startswith(\"FAIL\") or kb[\"result\"].startswith(\"FAIL\"):"),
    ("J K-b: INSTS_VALU alone rejected", "rej |= {\"INSTS_VALU\", \"INSTS_LDS\"}", "rej |= {\"INSTS_VALU\"}"),
    # K-c
    ("J K-c: doubling off", "((\"REQ does not double with the bytes\", e > t),",
     "((\"REQ does not double with the bytes\", False),"),
    ("J K-c: FMA off", "(\"the FMA kernel's REQ moves with iters (must not move)\", ef > tf)) if f]",
     "(\"the FMA kernel's REQ moves with iters (must not move)\", False)) if f]"),
    ("J K-c: tolerance 0", "            t = dev(r1) + dev(r2)\n", "            t = 0\n"),
    ("J K-c: FMA tolerance 0", "            tf = dev(f4) + dev(f8)\n", "            tf = 0\n"),
    ("J K-c: 3 dispatches -> 1", "if len(v) < 3]", "if len(v) < 1]"),
    ("J K-c: the ratio not halved", "e = abs(med(r2) / (2 * med(r1)) - 1)", "e = abs(med(r2) / med(r1) - 1)"),
    ("J K-c': rejection off", "    if kc2[\"result\"].startswith(\"FAIL\") or (kc[\"result\"].startswith(\"FAIL\") and kc2[\"result\"] != \"PASS\"):", "    if False:"),
    ("J K-c': rejection: K-c' FAIL alone ignored", "    if kc2[\"result\"].startswith(\"FAIL\") or (kc[\"result\"].startswith(\"FAIL\") and kc2[\"result\"] != \"PASS\"):",
     "    if kc[\"result\"].startswith(\"FAIL\") and kc2[\"result\"] != \"PASS\":"),
    ("J K-c': rejection: K-c failed and K-c' not judged kept", "    if kc2[\"result\"].startswith(\"FAIL\") or (kc[\"result\"].startswith(\"FAIL\") and kc2[\"result\"] != \"PASS\"):", "    if kc2[\"result\"].startswith(\"FAIL\"):"),
    ("J K-c': rejection: K-c' PASS does not restore", "    if kc2[\"result\"].startswith(\"FAIL\") or (kc[\"result\"].startswith(\"FAIL\") and kc2[\"result\"] != \"PASS\"):",
     "    if kc2[\"result\"].startswith(\"FAIL\") or kc[\"result\"].startswith(\"FAIL\"):"),
    ("J K-c: from MISS", "for r in reps], \"REQ\") if x is not None]", "for r in reps], \"MISS\") if x is not None]"),
    # W_q
    ("J W_q: one ref enough", "    if len(qs) < 2:\n        return None\n    return max(abs(a / b - 1)",
     "    if len(qs) < 1:\n        return None\n    return max(abs(a / b - 1)"),
    ("J W_q: the states mixed", "and r.get(\"state\") == st and r.get(\"br\") == br", "and r.get(\"br\") == br"),
    ("J W_q: the runs mixed", "if r[\"kind\"] == \"ref\" and r.get(\"run\") == run and", "if r[\"kind\"] == \"ref\" and"),
    ("J W_q: the clocks mixed", "and not case_state(c) and r[\"P\"] == P:", "and not case_state(c):"),
    ("J W_q: a failed ref counted", "and not case_state(c) and r[\"P\"] == P:", "and r[\"P\"] == P:"),
    # a sensor point
    ("J sensor: the ref's other client ignored (A)",
     "\n    o = [oc.get(n) for n in lds + ([refn] if br == \"A\" else []) if oc.get(n)]",
     "\n    o = [oc.get(n) for n in lds if oc.get(n)]"),
    ("J sensor: other client off", "\n    o = [oc.get(n) for n in lds + ([refn] if br == \"A\" else []) if oc.get(n)]",
     "\n    o = []"),
    ("J soak: other client off", "\n        o = [oc.get(n) for n in lds + ([refn] if br == \"A\" else []) if oc.get(n)]",
     "\n        o = []"),
    ("J sensor: 7.2 A window check off", "            if not windows(lc[0][\"pcs\"], r[\"w0\"], r[\"w1\"]):\n",
     "            if False:\n"),
    ("J sensor: 7.2 B slope failure ignored",
     "            if not sl[\"ok\"]:\n                fails.append(\"7.2 B: \" + sl[\"why\"])\n",
     "            if not sl[\"ok\"]:\n"),
    ("J sensor: 7.2 B launch/tail ignored", "        if lt:\n            fails.append", "        if False:\n            fails.append"),
    ("J sensor: 7.5 ignored", "        if nb:\n            fails.append(nb)", "        if False:\n            fails.append(nb)"),
    ("J sensor: W_q missing judged", "        if row[\"W_q\"] is None:\n            row[\"data\"] = \"not judged: W_q: "
     "fewer than two ref cases of this clock and state passed\"\n            return row, None",
     "        if False:\n            return row, None"),
    ("J sensor: the states not checked", "        sw = cold_check(cases, states, wname)\n", "        sw = None\n"),
    ("J sensor: the offset after its matrix point's wait",
     "\"offset\": f\"r{run}-wait-off\"", "\"offset\": f\"r{run}-wait-L1\""),
    ("J sensor: C_COUNT against q_L", "row[\"C_COUNT\"] = row[\"c_COUNT\"] / row[\"q_H\"]",
     "row[\"C_COUNT\"] = row[\"c_COUNT\"] / row[\"q_L\"]"),
    ("J sensor: q_H over the first grid only", "    qh = [r[\"q\"] for r in reps]\n",
     "    qh = [r[\"q\"] for r in lc[0][\"load\"][\"reps\"]]\n"),
    ("J sensor: the COUNT series not in 7.5 (A)", "                if X == \"COUNT\" and any(rr):", "                if False:"),
    ("J sensor: dev_q_L 0", "dev_q_L=dev(ref[\"q\"]), GfxTemperature=ps[\"T\"]", "dev_q_L=0.0, GfxTemperature=ps[\"T\"]"),
    # 7.3
    ("J 7.3 cold: at T_cold not judged", "    if T > states[\"T_cold\"]:\n", "    if T >= states[\"T_cold\"]:\n"),
    ("J 7.3 cold off", "    if T > states[\"T_cold\"]:\n", "    if False:\n"),
    ("J 7.3 against T_hot", "    if T > states[\"T_cold\"]:\n", "    if T > states[\"T_hot\"]:\n"),
    ("J 7.3: the wait's first read", "    T = c[\"temps\"][-1][1]\n", "    T = c[\"temps\"][0][1]\n"),
    ("J 7.3: the wait case's state ignored",
     "    s = case_state(c)\n    if s:\n        return s if s.startswith(\"FAIL\")",
     "    s = case_state(c)\n    if s and c is None:\n        return s if s.startswith(\"FAIL\")"),
    ("J 7.3: a failed wait case not judged", "        return s if s.startswith(\"FAIL\") else f\"not judged: 7.3",
     "        return f\"not judged: 7.3: {s}\" if s.startswith(\"FAIL\") else f\"not judged: 7.3"),
    # L0 / L4
    ("J L4: frames from the first to the last", "lo, hi = fr[10][0] * khz / 1e6, fr[-11][1] * khz / 1e6",
     "lo, hi = fr[0][0] * khz / 1e6, fr[-1][1] * khz / 1e6"),
    ("J L4: 21 frames -> 1", "        if len(fr) < 21:\n", "        if len(fr) < 1:\n"),
    ("J L0/L4: the pairs not cut to the window",
     "    pairs = [p for p in c[\"pairs\"] if lo <= cp_of(fit, p[\"t0\"]) and cp_of(fit, p[\"t1\"]) <= hi]\n",
     "    pairs = c[\"pairs\"]\n"),
    ("J L0/L4: 7.5 off", "        if nb:\n            row[\"data\"] = \"FAIL: \" + nb\n            return row\n    o = oc.get(nm)",
     "        if False:\n            return row\n    o = oc.get(nm)"),
    ("J L0/L4: P1 the median (D3)", "row.update(P1=mean(p1), dev_P1=dev(p1)", "row.update(P1=med(p1), dev_P1=dev(p1)"),
    ("J L0/L4: the states not checked",
     "    row[\"data\"] = \"ok\" if obs else (cold_check(cases, states, f\"r{run}-wait-{L}\") or \"ok\")",
     "    row[\"data\"] = \"ok\""),
    ("J L0/L4: other client off", "    o = oc.get(nm)\n    if o:\n        row[\"data\"] = \"not judged: 7.2: \" + o\n"
     "        return row\n    row[\"data\"] = \"ok\" if obs", "    o = None\n    if o:\n        return row\n"
     "    row[\"data\"] = \"ok\" if obs"),
    ("J L0/L4: W_q missing judged", "    if row[\"W_q\"] is None:\n        row[\"data\"] = \"not judged: W_q: fewer "
     "than two ref cases of this clock and state passed\"\n        return row\n    for X in TC:",
     "    if False:\n        return row\n    for X in TC:"),
    # the workloads (runs 5, 6)
    ("J workload: W_q 0", "W_q=abs(med(qa) / med(qb) - 1))", "W_q=0.0)"),
    ("J workload: q_L before only", "row.update(q_L=med(qa + qb), dev_q_L", "row.update(q_L=med(qa), dev_q_L"),
    ("J workload: dev_q_L before only", "dev_q_L=dev(qa + qb), W_q", "dev_q_L=dev(qa), W_q"),
    ("J workload: 7.5 off", "    if nb:\n        row[\"data\"] = \"FAIL: \" + nb\n        return row\n    S = c[\"pcs\"]",
     "    if False:\n        return row\n    S = c[\"pcs\"]"),
    ("J workload: B19 off", "    if fit[2] > WL_FIT_NS:\n", "    if False:\n"),
    ("J workload: B19 bound 50 -> 150 ms", "WL_FIT_NS = 50e6 ", "WL_FIT_NS = 150e6 "),
    ("J workload: B19 bound 50 -> 5 ms", "WL_FIT_NS = 50e6 ", "WL_FIT_NS = 5e6 "),
    ("J workload: 10 s windows", "    W = S[\"khz\"] * 1000 ", "    W = S[\"khz\"] * 10000 "),
    ("J workload: 0.1 s windows", "    W = S[\"khz\"] * 1000 ", "    W = S[\"khz\"] * 100 "),
    ("J workload: c_COUNT 0 windows kept", "        if w[\"c_COUNT\"] <= 0:\n            continue",
     "        if False:\n            continue"),
    ("J workload: one window enough", "    if len(wins) < 2:\n", "    if len(wins) < 1:\n"),
    ("J workload: other client off", "    o = oc.get(nm)\n    if o:\n        row[\"data\"] = \"not judged: 7.2: \" + o\n"
     "    return row", "    o = None\n    if o:\n        pass\n    return row"),
    ("J workload: pairs by t0 only",
     "pp = [p for p in c[\"pairs\"] if lo <= cp_of(fit, p[\"t0\"]) and cp_of(fit, p[\"t1\"]) < hi]",
     "pp = [p for p in c[\"pairs\"] if lo <= cp_of(fit, p[\"t0\"]) < hi]"),
    ("J workload: rates over the nominal second",
     "w[\"c_\" + X] = (b[\"v\"].get(X, 0) - a[\"v\"].get(X, 0)) / (b[\"cp_s\"] - a[\"cp_s\"])",
     "w[\"c_\" + X] = (b[\"v\"].get(X, 0) - a[\"v\"].get(X, 0)) / W"),
    # H-cnt (8.3)
    ("J H-cnt: COUNT rejected ignored", "    if \"COUNT\" in rep[\"rejected\"]:\n", "    if False:\n"),
    ("J H-cnt: one point enough", "    if len(pts) < 2:\n        h[\"class\"]", "    if len(pts) < 1:\n        h[\"class\"]"),
    ("J H-cnt tol: COUNT's dev dropped", "t = rep[\"extra\"][r[\"id\"]][\"tol_c\"][\"COUNT\"] + r[dk] + (r[\"W_q\"] or 0)",
     "t = r[dk] + (r[\"W_q\"] or 0)"),
    ("J H-cnt tol: q's dev dropped", "t = rep[\"extra\"][r[\"id\"]][\"tol_c\"][\"COUNT\"] + r[dk] + (r[\"W_q\"] or 0)",
     "t = rep[\"extra\"][r[\"id\"]][\"tol_c\"][\"COUNT\"] + (r[\"W_q\"] or 0)"),
    ("J H-cnt tol: W_q dropped", "t = rep[\"extra\"][r[\"id\"]][\"tol_c\"][\"COUNT\"] + r[dk] + (r[\"W_q\"] or 0)",
     "t = rep[\"extra\"][r[\"id\"]][\"tol_c\"][\"COUNT\"] + r[dk]"),
    ("J H-cnt: the mean C", "        M = med(list(C.values()))\n", "        M = statistics.mean(list(C.values()))\n"),
    ("J H-cnt: the control at L1-1000-cold", "c = ctl.get(\"L1-2000-cold\")", "c = ctl.get(\"L1-1000-cold\")"),
    ("J H-cnt: the control always failing", "h[\"control\"] = None if c is None else c[0] > c[1]",
     "h[\"control\"] = None if c is None else True"),
    ("J H-cnt: the control not required", "    elif not h[\"control\"]:\n", "    elif False:\n"),
    ("J H-cnt: the control's point missing accepted", "    elif h[\"control\"] is None:\n", "    elif False:\n"),
    ("J H-cnt: rule off", "    bad = {k: v for k, v in main.items() if v[0] > v[1]}", "    bad = {}"),
    ("J H-cnt: the rule with q_L", "main, ctl = rule(\"q_H\", \"dev_q_H\"), rule(\"q_L\", \"dev_q_L\")",
     "main, ctl = rule(\"q_L\", \"dev_q_L\"), rule(\"q_L\", \"dev_q_L\")"),
    # judge()
    ("J states: run 0c's mismatch accepted",
     "if states and (abs(states[\"T_cold\"] - s0c[\"T_cold\"]) > 1e-9 or abs(states[\"T_hot\"] - s0c[\"T_hot\"]) > 1e-9):",
     "if False:"),
    ("J states: run 0c not read", "    if \"idle-120s\" in cases and \"soak-2000-600s\" in cases and",
     "    if False and \"idle-120s\" in cases and \"soak-2000-600s\" in cases and"),
    ("J branch: --branch against run 0b accepted", "        elif branch and branch != br:\n", "        elif False:\n"),
    ("J branch: --branch overrides run 0b", "        if br is None:\n            br = branch\n",
     "        if branch:\n            br = branch\n"),
    ("J exit: the data fails not counted", "bad = rep[\"stops\"] or rep[\"fails\"] or any(", "bad = rep[\"stops\"] or any("),
    ("J exit: the stops not counted", "bad = rep[\"stops\"] or rep[\"fails\"] or any(", "bad = rep[\"fails\"] or any("),
    ("J exit: FAIL rows not counted",
     "bad = rep[\"stops\"] or rep[\"fails\"] or any(r[\"data\"].startswith(\"FAIL\") for r in rep[\"rows\"])",
     "bad = rep[\"stops\"] or rep[\"fails\"]"),
    ("J the other branch's cases accepted", "        if wrong:\n            raise InputError", "        if False:\n            raise InputError"),
    ("J run 6: the launcher not named", "LAUNCHER_COMM if c[\"role\"].get(\"load\") == \"launcher\" else None", "None"),
    ("J the launcher named in every case", "LAUNCHER_COMM if c[\"role\"].get(\"load\") == \"launcher\" else None",
     "LAUNCHER_COMM"),
    ("J table: dT not given (print only)", "\"dT\": states[\"dT\"] if states else None,", "\"dT\": None,"),
    # amendment 2: the kernel's stack-depth line, a note (2026-11-30)
    ("J STACK_DEPTH: a 16-character comm", r'.{1,15} \(\d+\) used greatest', r'.{1,16} \(\d+\) used greatest'),
    ("J STACK_DEPTH: any prefix", r'STACK_DEPTH = re.compile(r"^(\[\s*[0-9.]+\] )?.{1,15}', r'STACK_DEPTH = re.compile(r"^.*?(\[\s*[0-9.]+\] )?.{1,15}'),
    ("J STACK_DEPTH: any suffix", r'\d+ bytes left$")', r'\d+ bytes left")'),
    ("J STACK_DEPTH: the count not a number", r'used greatest stack depth: \d+ bytes', r'used greatest stack depth: .+ bytes'),
    ("J kernel log: the stack-depth line a STOP", "        if sd:\n            L = [x for x in L", "        if False:\n            L = [x for x in L"),
    ("J kernel log: every line set aside", "            L = [x for x in L if not STACK_DEPTH.match(x)]\n", "            L = []\n"),
    # 2026-11-30: exit 7 not judged in an L4 case only
    ("J 7.6: exit 7 a FAIL in L4", "        if ex in NOT_JUDGED_EXITS or (ex == L4_CUTOFF_EXIT and c[\"role\"][\"kind\"] == \"L4\"):\n",
     "        if ex in NOT_JUDGED_EXITS:\n"),
    ("J 7.6: exit 7 not judged in every case", "(ex == L4_CUTOFF_EXIT and c[\"role\"][\"kind\"] == \"L4\")", "(ex == L4_CUTOFF_EXIT)"),
    ("J 7.6: L4's cutoff exit 6", "L4_CUTOFF_EXIT = 7 ", "L4_CUTOFF_EXIT = 6 "),
    # the K-b report (amendment 3 section 3.5)
    ("J K-b report: the first dispatch only", "    a, e = sum(x for x, _ in m), sum(y for _, y in m)\n", "    a, e = m[0]\n"),
    ("J K-b report: the excess not per dispatch", "    ex = [x - y for x, y in m]\n", "    ex = [x for x, y in m]\n"),
    # --count-brackets' records (amendment 3 D1)
    ("J load: --count-brackets' kind 9 not read", "    cb = bool(role.get(\"cb\"))", "    cb = False"),
    ("J load: the bracket's kind 9 seq not checked", " or recs[i][\"seq\"] != which or recs[i][\"arg\"] != k:", " or recs[i][\"arg\"] != k:"),
    ("J load: the brackets' windows swapped", "\"bpc\": tuple(x[\"val\"] for x in bp) if cb else None",
     "\"bpc\": tuple(x[\"val\"] for x in bp[::-1]) if cb else None"),
    # K-b' (amendment 3 D1, section 3.1)
    ("J K-b': precondition off", "    why = usable(\"0b2-pc-idle\", *KB2_CASES)\n", "    why = None\n"),
    ("J K-b': the idle case not a precondition", "    why = usable(\"0b2-pc-idle\", *KB2_CASES)\n", "    why = usable(*KB2_CASES)\n"),
    ("J K-b' slope: n = 2 not allowed", "ns = [x for x in (1, 2) if dN == x * 4096 * V65]", "ns = [x for x in (1,) if dN == x * 4096 * V65]"),
    ("J K-b' slope: tolerance 1", "ns = [x for x in (1, 2) if dN == x * 4096 * V65]",
     "ns = [x for x in (1, 2) if abs(dN - x * 4096 * V65) <= 1]"),
    ("J K-b' slope: against 8192 V(65536)", "ns = [x for x in (1, 2) if dN == x * 4096 * V65]",
     "ns = [x for x in (1, 2) if dN == x * 8192 * V65]"),
    ("J K-b' slope: the means", "    dN = med(N[\"kb-1000-g8192\"]) - med(N[\"kb-1000-g4096\"])\n",
     "    dN = mean(N[\"kb-1000-g8192\"]) - mean(N[\"kb-1000-g4096\"])\n"),
    ("J K-b' slope: failure ignored", "        fl.append(\"the slope is not n (8192 - 4096) V(65536) for n 1 or 2\")\n", "        pass\n"),
    ("J K-b' control: n = 1 assumed", "        ex = [x - n * G[nm] * V65 for x in N[nm]]\n        bw = [",
     "        ex = [x - G[nm] * V65 for x in N[nm]]\n        bw = ["),
    ("J K-b' control: the load excess off", "        if any(ex):\n            fl.append(f\"control:", "        if False:\n            fl.append(f\"control:"),
    ("J K-b' control: the bracket windows off", "        if badb:\n", "        if False:\n"),
    ("J K-b' control: repetition 0's opening bracket judged", "if (k, j) != (0, 0) and v != n * V1]", "if v != n * V1]"),
    ("J K-b' control: every opening bracket excepted", "if (k, j) != (0, 0) and v != n * V1]", "if j != 0 and v != n * V1]"),
    ("J K-b' control: a bracket window at V(1) for n 2", "if (k, j) != (0, 0) and v != n * V1]", "if (k, j) != (0, 0) and v != V1]"),
    ("J K-b' mechanism off", "        if any(x != 2 * n * V1 for x in ex[1:]):\n", "        if False:\n"),
    ("J K-b' mechanism: repetition 0 judged", "        if any(x != 2 * n * V1 for x in ex[1:]):\n", "        if any(x != 2 * n * V1 for x in ex):\n"),
    ("J K-b' mechanism: one bracket wave", "        if any(x != 2 * n * V1 for x in ex[1:]):\n", "        if any(x != n * V1 for x in ex[1:]):\n"),
    ("J K-b' mechanism: n = 1 assumed", "        ex = [x - n * G[nm] * V65 for x in N[nm]]\n        info.append(f\"mechanism",
     "        ex = [x - G[nm] * V65 for x in N[nm]]\n        info.append(f\"mechanism"),
    ("J K-b' LDS off", "    if lds:\n        fl.append(f\"INSTS_LDS not 0 in the FMA kernel ({lds})\")", "    if False:\n        fl.append(f\"INSTS_LDS not 0 in the FMA kernel ({lds})\")"),
    ("J K-b' LDS: the bracket windows not read",
     "any(r[\"pc\"][\"v\"].get(\"INSTS_LDS\", 0) for r in reps[nm]) or\n           any((b or {}).get(\"v\", {}).get(\"INSTS_LDS\", 0) for r in reps[nm] for b in (r.get(\"bpc\") or ()))]",
     "any(r[\"pc\"][\"v\"].get(\"INSTS_LDS\", 0) for r in reps[nm])]"),
    ("J K-b' LDS: the dispatches not read",
     "any(r[\"pc\"][\"v\"].get(\"INSTS_LDS\", 0) for r in reps[nm]) or\n           any((b or {})",
     "False or\n           any((b or {})"),
    ("J K-b' idle off", "    if iv:\n", "    if False:\n"),
    # K-c' (amendment 3 section 3.6)
    ("J K-c': precondition off", "    why = usable(*names)\n", "    why = None\n"),
    ("J K-c': the medians -> means", "        N[it], D[it], M[it] = med(v), dev(v),", "        N[it], D[it], M[it] = mean(v), dev(v),"),
    ("J K-c' rule: the linear form 1, -2, 1", "    E, tol = c - 3 * b + 2 * a,", "    E, tol = c - 2 * b + a,"),
    ("J K-c' rule off", "    if abs(E) > tol:\n", "    if False:\n"),
    ("J K-c' rule: >= tol", "    if abs(E) > tol:\n", "    if abs(E) >= tol:\n"),
    ("J K-c' tol 0", "tol = c - 3 * b + 2 * a, D[131072] * c + 3 * D[65536] * b + 2 * D[32768] * a",
     "tol = c - 3 * b + 2 * a, 0"),
    ("J K-c' tol: the 131072 term dropped", "D[131072] * c + 3 * D[65536] * b + 2 * D[32768] * a", "3 * D[65536] * b + 2 * D[32768] * a"),
    ("J K-c' tol: the 65536 term once", "D[131072] * c + 3 * D[65536] * b + 2 * D[32768] * a", "D[131072] * c + D[65536] * b + 2 * D[32768] * a"),
    ("J K-c' tol: the 32768 term dropped", "D[131072] * c + 3 * D[65536] * b + 2 * D[32768] * a", "D[131072] * c + 3 * D[65536] * b"),
    ("J K-c' control off", "    if abs(Ec) <= tolc:\n", "    if False:\n"),
    ("J K-c' control: < tol", "    if abs(Ec) <= tolc:\n", "    if abs(Ec) < tolc:\n"),
    ("J K-c' control: the 2x form against N(32768)", "    Ec, tolc = c - 2 * b,", "    Ec, tolc = b - 2 * a,"),
    ("J K-c' control tol: the 65536 term dropped", "tolc = c - 2 * b, D[131072] * c + 2 * D[65536] * b", "tolc = c - 2 * b, D[131072] * c"),
    ("J K-c' control tol: the 131072 term dropped", "tolc = c - 2 * b, D[131072] * c + 2 * D[65536] * b", "tolc = c - 2 * b, 2 * D[65536] * b"),
    ("J K-c' growth off", "    if not a < b < c:\n", "    if False:\n"),
    ("J K-c' growth: the ends only", "    if not a < b < c:\n", "    if not a < c:\n"),
    # D2: the soaked point
    ("J soak: r2-soak not required", "    pre = [f\"r{run}-soak\"] if rowkind == \"soak\" else []\n", "    pre = []\n"),
    # D3: P1 the mean
    ("J P1 the median (D3)", "    return {\"P1\": mean([p[\"P1\"] for p in allp]),", "    return {\"P1\": med([p[\"P1\"] for p in allp]),"),
    ("J dev_P1 over the repetitions' medians", "    per = [mean([p[\"P1\"] for p in ps]) for ps in pairs_by_rep if ps]\n",
     "    per = [med([p[\"P1\"] for p in ps]) for ps in pairs_by_rep if ps]\n"),
    ("J 7.5's P1 series the repetitions' medians", "    ser[\"P1\"] = [mean([p[\"P1\"] for p in r[\"under\"]]) for r in lc[0]",
     "    ser[\"P1\"] = [med([p[\"P1\"] for p in r[\"under\"]]) for r in lc[0]"),
    ("J workload: a window's P1 the median (D3)", "        w = {\"P1\": mean([p[\"P1\"] for p in pp])}\n",
     "        w = {\"P1\": med([p[\"P1\"] for p in pp])}\n"),
    # D4: L3's tail
    ("J L3: the tail judged (D4 off)", "tail_in_tol=L == \"L3\")", "tail_in_tol=False)"),
    ("J D4 for every load", "tail_in_tol=L == \"L3\")", "tail_in_tol=True)"),
    ("J D4: the launch not judged either", "        if nm == \"tail\" and tail_in_tol:\n", "        if tail_in_tol:\n"),
    ("J D4: t_add relative to the tail", "            add = abs(med(b) - med(a)) / (y8 - y4)\n", "            add = abs(med(b) / med(a) - 1)\n"),
    ("J D4: t_add over Y_8192", "            add = abs(med(b) - med(a)) / (y8 - y4)\n", "            add = abs(med(b) - med(a)) / y8\n"),
    ("J D4: t_add 0", "            add = abs(med(b) - med(a)) / (y8 - y4)\n", "            add = 0.0\n"),
    ("J D4: t_add not in tol_s", "sl[\"s\"], sl[\"tol\"] + (tadd or 0.0)", "sl[\"s\"], sl[\"tol\"]"),
    # the readers
    ("J records: magic off", "    if any(x != CLK_MAGIC for x in a[0::16]):\n", "    if False:\n"),
    ("J records: workgroup order off", "    if list(a[1::16]) != list(range(n)):\n", "    if False:\n"),
    ("J records: iters off", "    if any(x != iters for x in a[2::16]):\n", "    if False:\n"),
    ("J records: pads off", "    if any(a[3::16]) or any(x for j in range(12, 16) for x in a[j::16]):\n", "    if False:\n"),
    ("J records: dword 3 the only pad", "    if any(a[3::16]) or any(x for j in range(12, 16) for x in a[j::16]):\n",
     "    if any(a[3::16]):\n"),
    ("J records: m1 > m0 off", "if any(y <= x for x, y in zip(m0, m1)) or any(y <= x for x, y in zip(r0, r1)):",
     "if any(y <= x for x, y in zip(r0, r1)):"),
    ("J records: r1 > r0 off", "if any(y <= x for x, y in zip(m0, m1)) or any(y <= x for x, y in zip(r0, r1)):",
     "if any(y <= x for x, y in zip(m0, m1)):"),
    ("J records: the size off", "    if len(d) != off + n * REC:\n", "    if False:\n"),
    ("J records: c0 >= c1 off", "            if not d[\"val\"][\"c0\"] < d[\"val\"][\"c1\"]:\n", "            if False:\n"),
    ("J kind 9: the marker off", "    if marker or not cp_s < cp_e:\n", "    if not cp_s < cp_e:\n"),
    ("J kind 9: cp_s < cp_e off", "    if marker or not cp_s < cp_e:\n", "    if marker:\n"),
    ("J kind 9: instances not summed", "        v[nm] = v.get(nm, 0) + x\n    return {\"n_se\"",
     "        v[nm] = x\n    return {\"n_se\""),
    ("J PCS1: cp_s order off", "            if not cs > prev[0]:\n", "            if False:\n"),
    ("J PCS1: a counter decreasing off", "            if any(x < y for x, y in zip(raw, prev[1])):\n", "            if False:\n"),
    ("J PCS1: the value count off", "    if nv != want:\n", "    if False:\n"),
    ("J PCS1: stop 2 off", "    if stop == 2:\n", "    if False:\n"),
    ("J PCS1: instances not summed", "            v[nm] = v.get(nm, 0) + x\n        samples.append",
     "            v[nm] = x\n        samples.append"),
    ("J PMS1: version 2 refused", "if magic != PMS_MAGIC or ver not in (1, 2):", "if magic != PMS_MAGIC or ver not in (1,):"),
    ("J PMS1: version 1's limits off", "    if ver == 1 and (cnt or G != 4096 or it != 65536):\n", "    if False:\n"),
    ("J load: a kind-9 record without --counters accepted", "        elif i < len(recs) and recs[i][\"kind\"] == K_PC:\n",
     "        elif False:\n"),
    ("J load: the window from r0 to r1", "\"w0\": min(v[\"r1\"]), \"w1\": max(v[\"r0\"])",
     "\"w0\": min(v[\"r0\"]), \"w1\": max(v[\"r1\"])"),
    # fdinfo (7.2)
    ("J fdinfo: compute time not read", "        if g > g0 or c > c0:\n", "        if g > g0:\n"),
    ("J fdinfo: gfx time not read", "        if g > g0 or c > c0:\n", "        if c > c0:\n"),
    ("J fdinfo: unreadable off", "    if unread:\n", "    if False:\n"),
    ("J fdinfo: gone off", "    if gone:\n", "    if False:\n"),
    ("J fdinfo: the named client's pid change accepted", "        if len(pids[0]) != 1 or pids[0] != pids[1]:\n",
     "        if len(pids[0]) != 1:\n"),
    ("J fdinfo: the named client idle accepted", "        if not any(s1[\"clients\"]", "        if False and not any(s1[\"clients\"]"),
    ("J fdinfo: no snapshots proven", "        return \"not proven: no fdinfo snapshots\"", "        return None"),
    ("J fdinfo: '-' read as 1", "num = lambda x: 0 if x == \"-\" else int(x)", "num = lambda x: 1 if x == \"-\" else int(x)"),
    # run 0c's states (4.4 A)
    ("J states: the last 30 s", "LAST_S = 60 ", "LAST_S = 30 "),
    ("J states: the last 90 s", "LAST_S = 60 ", "LAST_S = 90 "),
    ("J states: T_cold rounded", "tc = math.floor((ti + dT / 4) * 100) / 100", "tc = round((ti + dT / 4) * 100) / 100"),
    ("J states: T_hot rounded", "th = math.ceil((tm - dT / 4) * 100) / 100", "th = round((tm - dT / 4) * 100) / 100"),
    ("J states: dT / 3", "tc = math.floor((ti + dT / 4)", "tc = math.floor((ti + dT / 3)"),
    ("J states: the 84.99 bound off", "    if th > 84.99:\n", "    if False:\n"),
    ("J states: no axis accepted", "    if dT <= 0:\n", "    if False:\n"),
    # V(i) (K-b)
    ("J V(i): other branches walked", "        if m.startswith(BRANCH_OTHER):\n", "        if False:\n"),
    ("J V(i): an unmodelled SGPR read as 0",
     "        raise NotCountable(f\"the compare reads s{s}, whose value is not modelled\")", "        return 0"),
    ("J V(i): linearity not checked", "    if any(v[i] != a * i + b for i in v):\n", "    if False:\n"),
    ("J V(i): SCC kept across any SALU", "            if m.startswith(\"s_\") and not m.startswith(SCC_KEEP):\n"
     "                scc = None", "            if False:\n                scc = None"),
    ("J V(i): scc0 and scc1 swapped", "if m == \"s_branch\" or scc == (m == \"s_cbranch_scc1\"):",
     "if m == \"s_branch\" or scc == (m == \"s_cbranch_scc0\"):"),
    ("J V(i): a written SGPR kept", "                    if acs.writes((off, m, ops, size), r):\n"
     "                        del regs[r]", "                    if False:\n                        del regs[r]"),
]

# ---------------------------------------------------------------- char_fit.py
MF = [
    # read_table
    ("F f_rt missing accepted", "    if isinstance(f_rt, bool) or not isinstance(f_rt, (int, float)) or f_rt <= 0:\n",
     "    if False:\n"),
    ("F hcnt class any", "    if doc.get(\"hcnt_class\") not in HCNT:\n", "    if False:\n"),
    ("F rejected any", "    if not isinstance(rej, list) or any(c not in COUNTERS for c in rej):\n", "    if False:\n"),
    ("F COUNTER CLOCK with COUNT rejected accepted",
     "    if doc[\"hcnt_class\"] == \"COUNTER CLOCK\" and \"COUNT\" in rej:\n", "    if False:\n"),
    ("F dT any", "    if dT is not None and (isinstance(dT, bool) or not isinstance(dT, (int, float))):\n", "    if False:\n"),
    ("F no points accepted", "    if not isinstance(rows, list) or not rows:\n", "    if False:\n"),
    ("F fields missing accepted", "        if miss:\n", "        if False:\n"),
    ("F ids not unique", "        if not isinstance(r[\"id\"], str) or r[\"id\"] in ids:\n", "        if False:\n"),
    ("F P any", "        if P not in CLOCKS:\n", "        if False:\n"),
    ("F data any string",
     "if not isinstance(d, str) or not (d == \"ok\" or d.startswith(\"FAIL\") or d.startswith(\"not judged\")):",
     "if not isinstance(d, str):"),
    ("F workload constraints off", "            if load not in WORKLOADS or st is not None or P not in TRAIN:\n",
     "            if False:\n"),
    ("F load / state off", "            if load not in LOADS or st not in STATES:\n", "            if False:\n"),
    ("F offset L1 cold off", "                if load != \"L1\" or st != \"cold\":\n", "                if False:\n"),
    ("F repeat constraints off", "                if load not in WP_LOADS or P != 1000 or st != \"cold\":\n",
     "                if False:\n"),
    ("F kind any", "                raise InputError(f\"{r['id']}: kind {kind!r}\")", "                continue"),
    ("F P_req off", "        if r[\"P_req\"] != want_req:\n", "        if False:\n"),
    ("F held_out off", "        if r[\"held_out\"] is not want_ho:\n", "        if False:\n"),
    ("F held_out: the workloads not held out", "want_ho = (kind == \"matrix\" and P == HELD) or kind == \"workload\"",
     "want_ho = kind == \"matrix\" and P == HELD"),
    ("F a second row accepted", "        if key in table:\n", "        if False:\n"),
    ("F _num: zero accepted as positive", "or (pos and v <= 0) or (not pos and v < 0):",
     "or (pos and v < 0) or (not pos and v < 0):"),
    ("F _num: negative accepted as non-negative", "or (pos and v <= 0) or (not pos and v < 0):", "or (pos and v <= 0):"),
    ("F _num: not finite accepted", "or not math.isfinite(v) \\\n", "\\\n"),
    ("F P1 not checked", "        if kind in (\"matrix\", \"repeat\"):\n            _num(r, \"P1\")",
     "        if False:\n            _num(r, \"P1\")"),
    ("F the counters not checked", "            for c in COUNTERS:\n                _num(r, \"c_\" + c, pos=False)",
     "            for c in ():\n                _num(r, \"c_\" + c, pos=False)"),
    ("F the sensor's q_H not checked", "            for k in (\"q_H\", \"q_L\"):\n                _num(r, k)",
     "            for k in (\"q_L\",):\n                _num(r, k)"),
    ("F C_COUNT not checked", "        if kind == \"matrix\" and load in SENSOR:\n            _num(r, \"C_COUNT\")",
     "        if False:\n            _num(r, \"C_COUNT\")"),
    ("F windows: one enough", "if not isinstance(w, list) or len(w) < 2:", "if not isinstance(w, list) or len(w) < 1:"),
    ("F window fields not checked", "                for k in WIN_FIELDS:\n", "                for k in ():\n"),
    ("F a window's P1 may be 0", "_num(dict(x, id=r[\"id\"]), k, pos=k in (\"P1\", \"c_COUNT\"))",
     "_num(dict(x, id=r[\"id\"]), k, pos=False)"),
    ("F W_q per (P, state) not checked", "            if len(v) > 1:\n                raise InputError(f\"W_q",
     "            if False:\n                raise InputError(f\"W_q"),
    # the fit
    ("F RANK_TOL 0", "RANK_TOL = 1e-9 ", "RANK_TOL = 0.0 "),
    ("F RANK_TOL 1e-3", "RANK_TOL = 1e-9 ", "RANK_TOL = 1e-3 "),
    ("F fit: zero columns kept", "    keep = [n for n in names if any(f[n] != 0 for f in feats)]\n", "    keep = list(names)\n"),
    ("F lstsq: too few points accepted", "    if m < n:\n        raise NotIdentified", "    if False:\n        raise NotIdentified"),
    # Q1 reported (amendment 3 D2: q1_report)
    ("F Q1 (a) tol: 2 W_q -> 1", "tol_a = c[\"dev_q_L\"] + o[\"dev_q_L\"] + 2 * wc", "tol_a = c[\"dev_q_L\"] + o[\"dev_q_L\"] + wc"),
    ("F Q1 (a) tol: the offset's dev dropped", "tol_a = c[\"dev_q_L\"] + o[\"dev_q_L\"] + 2 * wc", "tol_a = c[\"dev_q_L\"] + 2 * wc"),
    ("F Q1 (b) tol: q_H's devs dropped", "tol_b = 2 * c[\"dev_q_L\"] + 2 * wc + c[\"dev_q_H\"] + o[\"dev_q_H\"]",
     "tol_b = 2 * c[\"dev_q_L\"] + 2 * wc"),
    ("F Q1 (a) with q_H", "ea = abs(o[\"q_L\"] / c[\"q_L\"] - 1)", "ea = abs(o[\"q_H\"] / c[\"q_H\"] - 1)"),
    ("F Q1: resolving with one control failing", "\"disc\": not a_pass and not b_pass", "\"disc\": not a_pass or not b_pass"),
    ("F Q1 soak: a soak row not ok compared", "    if S is None or not ok(S):\n", "    if S is None:\n"),
    ("F Q1 soak: tol_L without the soak's dev", "tol_L = c[\"dev_q_L\"] + S[\"dev_q_L\"] + 2 * wc", "tol_L = c[\"dev_q_L\"] + 2 * wc"),
    ("F Q1 soak: R_S without the light ratio", "R_S = (S[\"q_H\"] / c[\"q_H\"]) / (S[\"q_L\"] / c[\"q_L\"]) - 1",
     "R_S = S[\"q_H\"] / c[\"q_H\"] - 1"),
    ("F Q1 soak: tol_S = tol_L", "tol_S = tol_L + c[\"dev_q_H\"] + S[\"dev_q_H\"]", "tol_S = tol_L"),
    ("F Q1 soak: the temperature not a difference", "\"dT\": S[\"GfxTemperature\"] - c[\"GfxTemperature\"]",
     "\"dT\": S[\"GfxTemperature\"]"),
    ("F Q1 soak: 1000's resolution", "\"disc\": out[\"P\"].get(2000, {}).get(\"disc\", False)}",
     "\"disc\": out[\"P\"].get(1000, {}).get(\"disc\", False)}"),
    # the T term (amendment 3 D2: t_term, reported)
    ("F T term: T itself, not u", "    u = [t - (a + b * p) for t, p in zip(T, P1)]\n", "    u = list(T)\n"),
    ("F T term: u without the P1 slope", "    u = [t - (a + b * p) for t, p in zip(T, P1)]\n", "    u = [t - a for t in T]\n"),
    ("F T term: rho over n", "rho = sum(x * x for x in u) / sst if sst > 0 else 0.0",
     "rho = sum(x * x for x in u) / n if sst > 0 else 0.0"),
    ("F T term: rho's bound off", "    if rho <= RANK_TOL:             # lstsq's own bound", "    if rho < 0:             # lstsq's own bound"),
    ("F T term: two points enough", "    if n < 3:\n        return {\"why\": f\"{n} training points\"}",
     "    if n < 2:\n        return {\"why\": f\"{n} training points\"}"),
    ("F T term: r_max without the term", "r_max = max(abs(resid(predict(m, dict(f, t_T=x)), yy)) for f, x, yy in zip(feats, u, y))",
     "r_max = max(abs(resid(predict(m, dict(f, t_T=0.0)), yy)) for f, x, yy in zip(feats, u, y))"),
    ("F T term (M-P): the line on P1_hat", "[p[\"r\"][\"GfxTemperature\"] for p in train], [p[\"r\"][\"P1\"] for p in train],\n                    lambda yh, y: yh / y - 1)",
     "[p[\"r\"][\"GfxTemperature\"] for p in train], [p[\"hat\"] for p in train],\n                    lambda yh, y: yh / y - 1)"),
    ("F T term (M-D): the D-pow form always", "    kind = \"pow\" if judged is X[\"pow\"] else \"act\"\n", "    kind = \"pow\"\n"),
    # the soak row (amendment 3 D2)
    ("F soak row: any load / clock / state", "            if load != \"L1\" or P != 2000 or st != SOAK:\n", "            if False:\n"),
    ("F soak row: q_H not checked", "            for k in (\"P1\", \"q_H\", \"q_L\"):\n                _num(r, k)",
     "            for k in (\"P1\", \"q_L\"):\n                _num(r, k)"),
    ("F the matrix's GfxTemperature not checked", "            _num(r, \"GfxTemperature\", pos=False)\n        if kind == \"offset\"",
     "            pass\n        if kind == \"offset\""),
    ("F a hot row accepted (amendment 3 D2)", "STATES = (\"cold\",) ", "STATES = (\"cold\", \"hot\") "),
    # amendment 1 A11 / A15 (2026-11-30)
    ("F c3: judged at one clock enough", "    X[\"c3_judged\"] = len(c3) == len(TRAIN)\n", "    X[\"c3_judged\"] = bool(c3)\n"),
    ("F M-D: the windows on the measured P1 always (A15)",
     "p1 = predict(MP[\"model\"], mp_feats(ctx, f, w)) if use_hat else w[\"P1\"]", "p1 = w[\"P1\"]"),
    ("F M-D: the sensor points on the measured P1 always (A15)",
     "p1 = predict(MP[\"model\"], x) if use_hat else r[\"P1\"]", "p1 = r[\"P1\"]"),
    # the clocks
    ("F C_COUNT the mean", "    return statistics.median(v) if v else None", "    return statistics.mean(v) if v else None"),
    ("F clock: sensor rows on q_L", "        return ctx[\"f_rt\"] * r[\"q_H\"], \"sensor\"", "        return ctx[\"f_rt\"] * r[\"q_L\"], \"sensor\""),
    ("F clock: COUNT not divided by C_COUNT", "        return ctx[\"f_rt\"] * r[\"c_COUNT\"] / ctx[\"CC\"], \"counter\"",
     "        return ctx[\"f_rt\"] * r[\"c_COUNT\"], \"counter\""),
    ("F clock: the light clock under COUNTER CLOCK",
     "    if ctx[\"hcnt\"] == \"COUNTER CLOCK\":\n        return ctx[\"f_rt\"] * r[\"c_COUNT\"]",
     "    if False:\n        return ctx[\"f_rt\"] * r[\"c_COUNT\"]"),
    ("F window clock: COUNT not divided by C_COUNT", "        return ctx[\"f_rt\"] * w[\"c_COUNT\"] / ctx[\"CC\"], \"counter\"",
     "        return ctx[\"f_rt\"] * w[\"c_COUNT\"], \"counter\""),
    ("F window clock: the light clock under COUNTER CLOCK",
     "    if ctx[\"hcnt\"] == \"COUNTER CLOCK\":\n        return ctx[\"f_rt\"] * w[\"c_COUNT\"]",
     "    if False:\n        return ctx[\"f_rt\"] * w[\"c_COUNT\"]"),
    ("F M-P features: counts not per cycle",
     "        x[name] = f * (cnt[\"c_\" + c] / (f / ctx[\"f_rt\"]))\n    return x\n\n\ndef md_feats",
     "        x[name] = f * cnt[\"c_\" + c]\n    return x\n\n\ndef md_feats"),
    ("F D-act features: counts not per cycle",
     "        x[name] = f * (cnt[\"c_\" + c] / (f / ctx[\"f_rt\"]))\n    return x\n\n\n# ----",
     "        x[name] = f * cnt[\"c_\" + c]\n    return x\n\n\n# ----"),
    # M-P
    ("F W_P the smallest", "W_P = X[\"W_P\"] = max(wp)", "W_P = X[\"W_P\"] = min(wp)"),
    ("F W_P missing accepted", "    if len(wp) < len(WP_LOADS):\n", "    if False:\n"),
    ("F M-P tol: W_P dropped", "\"tol\": r[\"dev_P1\"] + W_P}", "\"tol\": r[\"dev_P1\"]}"),
    ("F M-P tol: dev_P1 dropped", "\"tol\": r[\"dev_P1\"] + W_P}", "\"tol\": W_P}"),
    ("F V1: r_max dropped",
     "v1 = [(p[\"r\"][\"id\"], p[\"e\"], p[\"tol\"] + r_max, abs(p[\"e\"]) <= p[\"tol\"] + r_max) for p in held]",
     "v1 = [(p[\"r\"][\"id\"], p[\"e\"], p[\"tol\"], abs(p[\"e\"]) <= p[\"tol\"]) for p in held]"),
    ("F V1: any point", "X[\"V1\"] = all(v[3] for v in v1)", "X[\"V1\"] = any(v[3] for v in v1)"),
    ("F r_max over every point", "r_max = X[\"r_max\"] = max(abs(p[\"e\"]) for p in train)",
     "r_max = X[\"r_max\"] = max(abs(p[\"e\"]) for p in pts.values())"),
    ("F r_max 0", "r_max = X[\"r_max\"] = max(abs(p[\"e\"]) for p in train)", "r_max = X[\"r_max\"] = 0.0"),
    ("F M-P fitted on every clock", "    train = [p for (l, P, s), p in pts.items() if P in TRAIN]\n"
     "    held = [p for (l, P, s), p in pts.items() if P == HELD]\n    if not held:\n        raise InputError(\"M-P",
     "    train = list(pts.values())\n"
     "    held = [p for (l, P, s), p in pts.items() if P == HELD]\n    if not held:\n        raise InputError(\"M-P"),
    ("F c1 off", "    if not c1 or all(c1):\n        X[\"flags\"].add(\"c1\")", "    if False:\n        X[\"flags\"].add(\"c1\")"),
    ("F c1: any", "    if not c1 or all(c1):\n        X[\"flags\"].add(\"c1\")", "    if not c1 or any(c1):\n        X[\"flags\"].add(\"c1\")"),
    ("F c1: without r_max", "            c1.append(abs(e) <= p[\"tol\"] + r_max)", "            c1.append(abs(e) <= p[\"tol\"])"),
    ("F c1: the 2000 prediction", "        q = pts.get((l, 1000, s))\n", "        q = pts.get((l, 2000, s))\n"),
    ("F c2: every training point must miss", "        if not any(c2):\n", "        if not all(c2):\n"),
    ("F c2 off", "        if not any(c2):\n            X[\"flags\"].add(\"c2\")", "        if False:\n            X[\"flags\"].add(\"c2\")"),
    ("F c2: a miss at 2 tol", "c2 = [abs(predict(m2, p[\"x\"]) / p[\"r\"][\"P1\"] - 1) > p[\"tol\"] for p in train]",
     "c2 = [abs(predict(m2, p[\"x\"]) / p[\"r\"][\"P1\"] - 1) > 2 * p[\"tol\"] for p in train]"),
    ("F c3 off", "    if X[\"c3_judged\"] and all(c3):\n", "    if False:\n"),
    ("F c3: any", "    if X[\"c3_judged\"] and all(c3):\n", "    if X[\"c3_judged\"] and any(c3):\n"),
    ("F c3: L1 hot's counts", "r, l1 = W.get((\"titleD\", P)), M.get((\"L1\", P, \"cold\"))",
     "r, l1 = W.get((\"titleD\", P)), M.get((\"L1\", P, \"hot\"))"),
    ("F c3: the window's own counts", "        cnt = swap if swap is not None else w\n", "        cnt = w\n"),
    ("F M-P class: fails ignored", "    if X[\"fails\"]:\n        cls = \"FAIL (instruments)\"\n    elif not X[\"V1\"]:",
     "    if False:\n        cls = \"FAIL (instruments)\"\n    elif not X[\"V1\"]:"),
    ("F M-P class: NO FIT off", "    elif not X[\"V1\"]:\n        cls = \"NO FIT\"", "    elif False:\n        cls = \"NO FIT\""),
    ("F M-P class: FITS on V2 only", "elif X[\"V2\"] == \"pass\" and X[\"V3\"] == \"pass\":", "elif X[\"V2\"] == \"pass\":"),
    ("F M-P class: FITS on V3 only", "elif X[\"V2\"] == \"pass\" and X[\"V3\"] == \"pass\":", "elif X[\"V3\"] == \"pass\":"),
    ("F M-P: a workload not judged counted", "        if not res or any(j is None for _, j, _ in res):\n",
     "        if not res:\n"),
    ("F M-P qual off", "    if \"c2\" in X[\"flags\"]:\n        X[\"qual\"]", "    if False:\n        X[\"qual\"]"),
    ("F V2/V3 tol: dev dropped", "    tol = dev(P1s) + W_P + r_max\n", "    tol = W_P + r_max\n"),
    ("F V2/V3 tol: W_P dropped", "    tol = dev(P1s) + W_P + r_max\n", "    tol = dev(P1s) + r_max\n"),
    ("F V2/V3 tol: r_max dropped", "    tol = dev(P1s) + W_P + r_max\n", "    tol = dev(P1s) + W_P\n"),
    ("F V2/V3: the mean", "    e = statistics.median(es) - 1\n", "    e = statistics.mean(es) - 1\n"),
    # M-D
    ("F M-D: d = q_L / q_H - 1", "            d = 1 - r[\"q_H\"] / r[\"q_L\"]\n", "            d = r[\"q_L\"] / r[\"q_H\"] - 1\n"),
    ("F M-D tol: W_q dropped", "\"tol\": r[\"dev_q_H\"] + r[\"dev_q_L\"] + r[\"W_q\"]", "\"tol\": r[\"dev_q_H\"] + r[\"dev_q_L\"]"),
    ("F M-D tol: dev_q_H dropped", "\"tol\": r[\"dev_q_H\"] + r[\"dev_q_L\"] + r[\"W_q\"]", "\"tol\": r[\"dev_q_L\"] + r[\"W_q\"]"),
    ("F M-D: P1_hat under M-P NO FIT", "use_hat = MP[\"cls\"] in (\"FITS\", \"FITS MICRO\")",
     "use_hat = MP[\"cls\"] != \"FAIL (instruments)\""),
    ("F M-D: measured P1 always", "use_hat = MP[\"cls\"] in (\"FITS\", \"FITS MICRO\")", "use_hat = False"),
    ("F M-D: P1_hat always", "use_hat = MP[\"cls\"] in (\"FITS\", \"FITS MICRO\")", "use_hat = True"),
    ("F M-D: workloads judged under NOT A CLOCK", "    if ctx[\"hcnt\"] != \"COUNTER CLOCK\":\n        X[\"notes\"].append(\"V2",
     "    if False:\n        X[\"notes\"].append(\"V2"),
    ("F M-D: the workload's tol: q_H's dev dropped", "\"tol\": dev([w[\"qh\"] for w in ws]) + r[\"dev_q_L\"] + r[\"W_q\"]",
     "\"tol\": r[\"dev_q_L\"] + r[\"W_q\"]"),
    ("F M-D: the residual absolute", "        return (1 - d_hat) / (1 - d) - 1\n", "        return d_hat - d\n"),
    ("F M-D: r_max 0", "        r_max = max(abs(rel(p[\"hat_\" + kind], p[\"d\"])) for p in train)\n", "        r_max = 0.0\n"),
    ("F M-D: the launcher judged (B2)", "(desc if wv[\"desc\"] else res)", "res"),
    ("F M-D: title D described", "\"desc\": r[\"load\"] == \"launcher\"", "\"desc\": True"),
    ("F M-D: the workload's mean", "e = statistics.median(rel(predict(model, w[kind]), w[\"d\"]) for w in wv[\"ws\"])",
     "e = statistics.mean(rel(predict(model, w[kind]), w[\"d\"]) for w in wv[\"ws\"])"),
    ("F c4: the same load", "o = pts.get((SENSOR[(SENSOR.index(l) + 1) % len(SENSOR)], P, s))", "o = pts.get((l, P, s))"),
    ("F c4 off", "    if not judged[\"c4\"] or all(judged[\"c4\"]):\n", "    if False:\n"),
    ("F c4: any", "    if not judged[\"c4\"] or all(judged[\"c4\"]):\n", "    if not judged[\"c4\"] or any(judged[\"c4\"]):\n"),
    ("F c5 off", "    if not judged[\"c5\"] or all(judged[\"c5\"]):\n", "    if False:\n"),
    ("F c5: any", "    if not judged[\"c5\"] or all(judged[\"c5\"]):\n", "    if not judged[\"c5\"] or any(judged[\"c5\"]):\n"),
    ("F c5: the 2000 prediction", "            o = pts.get((l, 1000, s))\n", "            o = pts.get((l, 2000, s))\n"),
    ("F D-act always", "        if not X[\"pow\"][\"pass\"]:\n            X[\"act\"] = form(\"act\")",
     "        if True:\n            X[\"act\"] = form(\"act\")"),
    ("F the judged form D-act when fitted",
     "judged = X[\"pow\"] if X[\"pow\"][\"pass\"] or X[\"act\"] is None else X[\"act\"]",
     "judged = X[\"act\"] if X[\"act\"] is not None else X[\"pow\"]"),
    ("F M-D class: fails ignored", "    if X[\"fails\"]:\n        cls = \"FAIL (instruments)\"\n    elif X[\"pow\"][\"pass\"]:",
     "    if False:\n        cls = \"FAIL (instruments)\"\n    elif X[\"pow\"][\"pass\"]:"),
    ("F M-D class: D-ACT off", "    elif X[\"act\"][\"pass\"]:\n        cls = \"D-ACT\"", "    elif False:\n        cls = \"D-ACT\""),
    ("F M-D qual off", "    if \"c4\" in X[\"flags\"]:\n        X[\"qual\"]", "    if False:\n        X[\"qual\"]"),
    # T-FIT (amendment 1 section 9, approved 2026-11-30)
    ("F T-FIT off", "if abs(rel(p[\"hat_\" + kind], p[\"d\"])) > p[\"tol\"]]", "if False]"),
    ("F T-FIT with r_max", "if abs(rel(p[\"hat_\" + kind], p[\"d\"])) > p[\"tol\"]]",
     "if abs(rel(p[\"hat_\" + kind], p[\"d\"])) > p[\"tol\"] + r_max]"),
    ("F T-FIT at 2 tol_d", "if abs(rel(p[\"hat_\" + kind], p[\"d\"])) > p[\"tol\"]]",
     "if abs(rel(p[\"hat_\" + kind], p[\"d\"])) > 2 * p[\"tol\"]]"),
    ("F T-FIT not in the pass", "\"pass\": not tmiss and all(v[3] for v in res)", "\"pass\": all(v[3] for v in res)"),
    # the terms
    ("F M-P terms: the rejected kept", "ctx[\"mp_terms\"] = [(n, c) for n, c in MP_TERMS if c not in ctx[\"rejected\"]]",
     "ctx[\"mp_terms\"] = list(MP_TERMS)"),
    ("F D-act terms: the rejected kept", "ctx[\"md_terms\"] = [(n, c) for n, c in MD_TERMS if c not in ctx[\"rejected\"]]",
     "ctx[\"md_terms\"] = list(MD_TERMS)"),
]

# ---------------------------------------------------------------- the word tests' check logic
MPC = [
    ("PC compare: always equal", "    i = 0\n    for k, (what, words) in enumerate(items):",
     "    return None\n    for k, (what, words) in enumerate(items):"),
    ("PC compare: the length not checked", "    if i != len(got):\n", "    if False:\n"),
    ("PC compare: a short dump accepted", "                return \"%s: ends at dword %d, inside item %d (%s)\" % (name, i, k, what)",
     "                return None"),
    ("PC compare: values not compared", "            if got[i] != w:\n", "            if False:\n"),
    ("PC compare: the first word only", "            if got[i] != w:\n", "            if got[i] != w and j == 0:\n"),
    ("PC lint off", "    return [p for p in FORBIDDEN if re.search(p, text)]", "    return []"),
    ("PC lint: comments kept", "    src = re.sub(r\"/\\*.*?\\*/\", \" \", src, flags=re.S)\n", ""),
    ("PC run_dump: the word count not checked", "            if len(words) != int(f[2]):\n", "            if False:\n"),
    ("PC run_dump: an IB missing accepted", "    if set(ibs) != {\"begin\", \"sample\", \"end\"} or res is None:\n",
     "    if res is None:\n"),
    ("PC padding: to 4", "def pad(items, n_pad=8):", "def pad(items, n_pad=4):"),
]
MPM = [
    ("PM structure: a fill's value not checked",
     "if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d writes",
     "if b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d writes"),
    ("PM structure: a fill's address not checked",
     "if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d writes",
     "if b[2] != val or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d writes"),
    ("PM structure: a fill's size not checked",
     "if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d writes",
     "if b[2] != val or b[4] | (b[5] << 32) != at or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d writes"),
    ("PM structure: CP_SYNC not checked",
     "if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d writes",
     "if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n:\n                return \"fill of 0x%x: packet %d writes"),
    ("PM structure: a RELEASE_MEM's address not checked",
     "if i >= len(P) or P[i][1] != OP_RELEASE or P[i][2][3] | (P[i][2][4] << 32) != addr:",
     "if i >= len(P) or P[i][1] != OP_RELEASE:"),
    ("PM structure: the begin span not checked", "        d = span(\"the begin span\", pw.expected_begin(True, True))\n",
     "        d = span(\"the begin span\", pw.expected_begin(True, True)) and None\n"),
    ("PM structure: the user data not checked", "    if user != want_user:\n        return \"COMPUTE_USER", "    if False:\n        return \"COMPUTE_USER"),
    ("PM structure: iters not checked", "want_user = [va[\"dst\"] & 0xFFFFFFFF, va[\"dst\"] >> 32, iters,",
     "want_user = [va[\"dst\"] & 0xFFFFFFFF, va[\"dst\"] >> 32, user[2],"),
    ("PM structure: COMPUTE_PERFCOUNT_ENABLE not checked", "return \"COMPUTE_USER_DATA_0..7 %s, expected %s\" % (user, want_user)\n    if 0xB82C in regs:\n",
     "return \"COMPUTE_USER_DATA_0..7 %s, expected %s\" % (user, want_user)\n    if False:\n"),
    ("PM structure: the grid not checked", "P[i][2][1:4] != [groups, 1, 1]", "P[i][2][2:4] != [1, 1]"),
    ("PM structure: CS_PARTIAL_FLUSH not checked",
     "    if i >= len(P) or P[i][2] != [pw.pkt3(OP_EVENT, 0), CS_PARTIAL_FLUSH]:\n        return \"EVENT_WRITE CS_PARTIAL_FLUSH expected at packet %d\" % i\n    i += 1\n    d = release",
     "    if i >= len(P):\n        return \"EVENT_WRITE CS_PARTIAL_FLUSH expected at packet %d\" % i\n    i += 1\n    d = release"),
    ("PM structure: the sample span not checked",
     "        d = span(\"the sample span\", pw.expected_sample(True, se, gl2c, va[\"pcres\"], va[\"pcres\"] + 16)) or \\\n"
     "            span(\"the end span\", pw.expected_end())\n",
     "        d = span(\"the sample span\", pw.expected_sample(True, se, gl2c, va[\"pcres\"], va[\"pcres\"] + 16)) and None or \\\n"
     "            span(\"the end span\", pw.expected_end())\n"),
    ("PM structure: the end span not checked", "            span(\"the end span\", pw.expected_end())\n",
     "            span(\"the end span\", pw.expected_end()) and None\n"),
    ("PM structure: packets after the last accepted",
     "span(\"the end span\", pw.expected_end())\n        if d:\n            return d\n    if i != len(P):\n",
     "span(\"the end span\", pw.expected_end())\n        if d:\n            return d\n    if False:\n"),
    ("PM structure: the guard not filled", "    want = [(va[\"dst\"], dst_bytes + GUARD, MARK),",
     "    want = [(va[\"dst\"], dst_bytes, MARK),"),
    # the bracket IB (amendment 3 D1: --count-brackets) and --iters 32768 (amendment 3 section 3.6)
    ("PM bracket: a fill's value not checked", "if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d not",
     "if b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d not"),
    ("PM bracket: a fill's address not checked", "if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d not",
     "if b[2] != val or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:\n                return \"fill of 0x%x: packet %d not"),
    ("PM bracket: the guard not filled", "for base, size, val in ((va[\"bdst\"], BR_DST + GUARD, MARK),",
     "for base, size, val in ((va[\"bdst\"], BR_DST, MARK),"),
    ("PM bracket: the record's guard not filled", "(va[\"brec\"] + REC_BYTES, GUARD, MARK)):", "):"),
    ("PM bracket: the begin span not checked", "        d = span(\"the bracket's begin span\", pw.expected_begin(True, True))\n",
     "        d = span(\"the bracket's begin span\", pw.expected_begin(True, True)) and None\n"),
    ("PM bracket: iters not checked", "va[\"bdst\"] >> 32, 1, SEED0,", "va[\"bdst\"] >> 32, user[2], SEED0,"),
    ("PM bracket: the user data not checked", "    if user != want_user:\n        return \"the bracket's",
     "    if False:\n        return \"the bracket's"),
    ("PM bracket: the grid not checked", "P[i][2][1:4] != [1, 1, 1]", "P[i][2][2:4] != [1, 1]"),
    ("PM bracket: CS_PARTIAL_FLUSH not checked",
     "    if i >= len(P) or P[i][2] != [pw.pkt3(OP_EVENT, 0), CS_PARTIAL_FLUSH]:\n        return \"EVENT_WRITE CS_PARTIAL_FLUSH expected at packet %d\" % i\n    i += 1\n    if counted:",
     "    if i >= len(P):\n        return \"EVENT_WRITE CS_PARTIAL_FLUSH expected at packet %d\" % i\n    i += 1\n    if counted:"),
    ("PM bracket: the sample span not checked",
     "        d = span(\"the bracket's sample span\", pw.expected_sample(True, se, gl2c, va[\"bpcres\"], va[\"bpcres\"] + 16)) or \\\n",
     "        d = span(\"the bracket's sample span\", pw.expected_sample(True, se, gl2c, va[\"bpcres\"], va[\"bpcres\"] + 16)) and None or \\\n"),
    ("PM bracket: the sample span into the load's slot", "pw.expected_sample(True, se, gl2c, va[\"bpcres\"], va[\"bpcres\"] + 16)",
     "pw.expected_sample(True, se, gl2c, va[\"pcres\"], va[\"pcres\"] + 16)"),
    ("PM bracket: the end span not checked", "            span(\"the bracket's end span\", pw.expected_end())\n",
     "            span(\"the bracket's end span\", pw.expected_end()) and None\n"),
    ("PM bracket: packets after the last accepted",
     "span(\"the bracket's end span\", pw.expected_end())\n        if d:\n            return d\n    if i != len(P):\n",
     "span(\"the bracket's end span\", pw.expected_end())\n        if d:\n            return d\n    if False:\n"),
    ("PM bracket: the counted spans never required", "    if counted:\n        d = span(\"the bracket's begin span\"",
     "    if False:\n        d = span(\"the bracket's begin span\""),
    ("PM 5b: the iters-32768 IB judged at 65536", "d = structure(ibs[\"load\"], va, 4096, db, pc, se, gl2c, iters=IH)",
     "d = structure(ibs[\"load\"], va, 4096, db, pc, se, gl2c, iters=ITERS)"),
    ("PM 5b: the control judged at 32768", "d = structure(ibs[\"load\"], va, 4096, db, pc, se, gl2c, iters=ITERS)",
     "d = structure(ibs[\"load\"], va, 4096, db, pc, se, gl2c, iters=IH)"),
    ("PM fills: chunks of 2 MiB", "MARK, GUARD, CHUNK = 0x6A6A6A6A, 64 << 10, 1 << 20", "MARK, GUARD, CHUNK = 0x6A6A6A6A, 64 << 10, 2 << 20"),
]

ALL = [(JUDGE,) + m for m in MJ] + [(FIT,) + m for m in MF] + [(PCW,) + m for m in MPC] + [(PMW,) + m for m in MPM]


def write_copy(d, fname, text):
    os.makedirs(d, exist_ok=True)
    if fname in (JUDGE, PMW):
        if text.count(HERE_LINE) != 1:
            return False
        text = text.replace(HERE_LINE, f"HERE = {HERE!r}\n")
    with open(os.path.join(d, fname), "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return True


def run_copy(d, fname):
    """The copy's own test: (exit code, stdout, stderr); exit None on a timeout."""
    if fname in (JUDGE, FIT):
        mod = fname[:-3]
        cmd = [sys.executable, "-I", "-c",
               "import sys; d, h, t, m = sys.argv[1:5]; sys.path[:0] = [d, h, t]; import importlib; "
               "sys.exit(importlib.import_module(m).main(['--selftest']))", d, HERE, TOOLS, mod]
    else:
        cmd = [sys.executable, "-I", os.path.join(d, fname), "./pc_sample" if fname == PCW else "./pm_sample"]
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, cwd=HERE, timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        return None, "", "timeout"
    return p.returncode, p.stdout, p.stderr


def run(n, fname, name, old, new, srcs, out):
    src = srcs[fname]
    head, mark, tail = src.partition(MARKS[fname])
    c = head.count(old)
    if not mark or c != 1:
        return n, name, f"BAD MUTANT ({c} matches)"
    d = os.path.join(out, f"m{n:03d}")
    if not write_copy(d, fname, head.replace(old, new) + mark + tail):
        return n, name, "BAD MUTANT (HERE line)"
    rc, so, se = run_copy(d, fname)
    if rc == 0:
        return n, name, "SURVIVED"
    if rc is None:
        return n, name, f"killed (timeout {TIMEOUT} s)"
    fl = [ln for ln in so.splitlines() if ln.startswith("FAIL")]
    why = fl[0][:100] if fl else (se.strip().splitlines() or ["?"])[-1][:100]
    return n, name, f"killed ({len(fl)} fails; {why})"


def main(argv):
    jobs, only, pick = os.cpu_count() or 4, {"judge", "fit", "words"}, None
    a = list(argv)
    while a:
        if a[0] == "--jobs" and len(a) > 1 and a[1].isdigit() and int(a[1]) > 0:
            jobs, a = int(a[1]), a[2:]
        elif a[0] == "--only" and len(a) > 1 and set(a[1].split(",")) <= {"judge", "fit", "words"}:
            only, a = set(a[1].split(",")), a[2:]
        elif a[0] == "--names" and len(a) > 1 and os.path.isfile(a[1]):
            with open(a[1], encoding="utf-8") as f:
                pick = {ln.strip() for ln in f if ln.strip()}
            a = a[2:]
        else:
            print(__doc__.split("\n\n")[1], file=sys.stderr)
            return 3
    names = [m[1] for m in ALL]
    if pick is not None and not pick <= set(names):
        print(f"--names: not mutants: {', '.join(sorted(pick - set(names)))}", file=sys.stderr)
        return 3
    sel = [m for m in ALL if GROUP[m[0]] in only and (pick is None or m[1] in pick)]
    pairs = [(m[0], m[2], m[3]) for m in ALL]
    if (len(set(names)) != len(names) or len(set(pairs)) != len(pairs)
            or not set(EXPECTED_SURVIVORS) <= set(names)):
        print("the mutant names or changes are not unique, or a listed survivor is not a mutant")
        return 1
    srcs = {}
    for fname in MARKS:
        with open(os.path.join(HERE, fname), encoding="utf-8") as f:
            srcs[fname] = f.read()
    bad_all = [m[1] for m in ALL if srcs[m[0]].partition(MARKS[m[0]])[0].count(m[2]) != 1]
    if bad_all:
        print(f"FAIL: mutants that do not match their source exactly once: {', '.join(bad_all)}")
        return 1
    with tempfile.TemporaryDirectory(prefix="char_mutate_") as out:
        for fname in sorted({m[0] for m in sel}):
            d = os.path.join(out, "base_" + fname[:-3])
            write_copy(d, fname, srcs[fname])
            rc, so, se = run_copy(d, fname)
            if rc != 0:
                print(f"FAIL: the unmutated {fname} fails its own test (exit {rc}): "
                      f"{(se.strip().splitlines() or so.strip().splitlines() or ['?'])[-1][:200]}")
                return 2
            print(f"control: the unmutated {fname} passes its own test")
        with cf.ThreadPoolExecutor(jobs) as ex:
            res = sorted(ex.map(lambda x: run(*x, srcs, out), [(i, *m) for i, m in enumerate(ALL) if m in sel]))
    for n, name, r in res:
        print(f"{n:3d} {name}: {r}", flush=True)
    bad = [name for _, name, r in res if r.startswith("BAD")]
    surv = [name for _, name, r in res if r == "SURVIVED"]
    ran = {name for _, name, _ in res}
    unexpected = [s for s in surv if s not in EXPECTED_SURVIVORS]
    gone = [s for s in EXPECTED_SURVIVORS if s in ran and s not in surv]
    per = {g: sum(1 for m in sel if GROUP[m[0]] == g) for g in ("judge", "fit", "words")}
    print(f"{len(res) - len(surv) - len(bad)} killed, {len(surv)} survived, of {len(res)} "
          f"({per['judge']} char_judge, {per['fit']} char_fit, {per['words']} word tests)")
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
