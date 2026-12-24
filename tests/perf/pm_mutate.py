#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: the mutation run of pm_judge.py's own rules.

    pm_mutate.py [--jobs N]

The pattern of tests/perf/clksw_mutate.py (research/bc250-power-telemetry-reading.md section 9,
the pm_judge.py row: "mutants as above"). Each mutant changes the judge's part of pm_judge.py
(above the selftest marker) at exactly one place: a rule's comparison, a threshold, a term, a
control; it is killed when the mutated copy's --selftest exits non-zero. Copies are written to a
temporary directory. One line per mutant, then the survivors.

Exit: 0 when the survivors are exactly the EXPECTED_SURVIVORS table below (each with its reason);
1 when a mutant survives that is not in the table, or a listed one is killed (the table is kept
honest both ways), or a mutant does not match its source text exactly once; 3 usage. Not part of
`make check` (`make mutate-pm`).
"""
import concurrent.futures as cf
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "pm_judge.py")
MARK = "# ---------------------------------------------------------------- selftest"

# name: why the selftest cannot see it (equivalent, or below what the synthetic data resolves)
EXPECTED_SURVIVORS = {
    "W above: k = 1 only (classify dropped)": "equivalent: a k = 1 match excludes a k = 0 match "
                                              "(hwmon_from_mw is increasing, v < 65536 <= v + 65536), "
                                              "so classify() says wrap whenever k1 holds",
    "stop check: gap -> G": "equivalent at the gaps used: G = gap + the read's length (0.3 ms "
                            "synthetic), and no gap lies within a read's length below 5 ms "
                            "(the gaps are 0, 2, 5, ... ms)",
    "FIXED: h != g dropped": "equivalent: a group's median always lies in its own range",
    "kernel log: other cases may hold Unsupported lines": "equivalent: for a case other than set-* "
                                                          "any line already fails the count (0 "
                                                          "expected)",
    "case passed: exit not compared": "equivalent for the runner: a PASS row always has exit 0 "
                                      "(tools/remote/ariel-run-os.sh lines 292-298: rc != 0 is "
                                      "FAIL or TIMEOUT)",
    "window: empty not tested": "equivalent: every bracket has t_a < t_b (a data check), so o_lo < o_hi; "
                                "when max r0 <= min r1, k max r0 + o_lo < k min r1 + o_hi (for k > 0: the opening "
                                "stamps rising with r0 give a positive slope) and no "
                                "pair (t0 <= t1) meets both ends",
}

M = [
    # the PMS1 reader and the shapes (input errors)
    ("magic", "if magic != PMS_MAGIC or ver != PMS_VERSION:", "if ver != PMS_VERSION:"),
    ("version", "if magic != PMS_MAGIC or ver != PMS_VERSION:", "if magic != PMS_MAGIC:"),
    ("padding", "if any(b[off + ln:off + ln + pad]):", "if False:"),
    ("kind range", "if kind > K_BRACKET or t1 < t0:", "if t1 < t0:"),
    ("t1 < t0", "if kind > K_BRACKET or t1 < t0:", "if kind > K_BRACKET:"),
    ("bytes past the records", "if off != len(b):", "if False:"),
    ("pairs kinds", "kinds[i] == PAIR_KINDS[i % 6] and", "True and"),
    ("pairs seq", "recs[i][\"seq\"] == recs[i - i % 6][\"seq\"]", "True"),
    ("pairs mode", "ok = mode == MODE_PAIRS and recs", "ok = recs"),
    ("mid kinds", "all(k == (K_PM if i % 2 == 0 else MIDS[case]) for i, k in enumerate(kinds))",
     "all(k in (K_PM, K_FREQ, K_QUERY) for k in kinds)"),
    # header and size, the reads' formats (data checks)
    ("parse() refusal ignored", "            except pmr.Refused as e:\n                fails.append(",
     "            except pmr.Refused as e:\n                0 and fails.append("),
    ("pad", "if h[\"pad\"] != 0:", "if False:"),
    ("pmmetrics_version", "if h[\"pmmetrics_version\"] != 0:", "if False:"),
    ("pmfw_version", "if h[\"pmfw_version\"] != PMFW:", "if False:"),
    ("pmfw_version 0x00580601", "PMFW = 0x00580600 ", "PMFW = 0x00580601 "),
    ("gpu_metrics header", "struct.unpack_from(\"<HBB\", d, 0) != (smc.GM_SIZE, 2, 2):", "False:"),
    ("gpu_metrics offset 42", "struct.unpack_from(\"<H\", d, smc.OFF_SOCKET)[0]",
     "struct.unpack_from(\"<H\", d, smc.OFF_SOCKET + 2)[0]"),
    ("hwmon format", "if not HWMON_RE.fullmatch(t):", "if False:"),
    ("mid-read ret", "if not mm or int(mm.group(2)) != 0:", "if not mm:"),
    ("mid-read format", "if not mm or int(mm.group(2)) != 0:", "if mm and int(mm.group(2)) != 0:"),
    # identities
    ("within: < -> <=", "if hw[\"t1\"] - pm[\"t0\"] < WITHIN_NS:", "if hw[\"t1\"] - pm[\"t0\"] <= WITHIN_NS:"),
    ("within: hwmon t0", "if hw[\"t1\"] - pm[\"t0\"] < WITHIN_NS:", "if hw[\"t0\"] - pm[\"t0\"] < WITHIN_NS:"),
    ("within: pm t1", "if hw[\"t1\"] - pm[\"t0\"] < WITHIN_NS:", "if hw[\"t1\"] - pm[\"t1\"] < WITHIN_NS:"),
    ("within 2 ms", "WITHIN_NS = 1000000 ", "WITHIN_NS = 2000000 "),
    ("within 0.5 ms", "WITHIN_NS = 1000000 ", "WITHIN_NS = 500000 "),
    ("kernel 7.2", "KERNEL = \"6.18\"", "KERNEL = \"7.2\""),
    ("I1 with Average", "(\"I1\", s[1], smc.hwmon_from_mw(cur[\"CurrentSocketPower\"], KERNEL),",
     "(\"I1\", s[1], smc.hwmon_from_mw(m[\"Average\"][\"CurrentSocketPower\"], KERNEL),"),
    ("I1 control = I1", "smc.hwmon_from_mw(m[\"Average\"][\"CurrentSocketPower\"], KERNEL), \"power1_input\")",
     "smc.hwmon_from_mw(cur[\"CurrentSocketPower\"], KERNEL), \"power1_input\")"),
    ("I2 in0 with Voltage[0]", "(\"I2\", s[2], cur[\"Voltage\"][1], cur[\"Voltage\"][0], \"in0_input\")",
     "(\"I2\", s[2], cur[\"Voltage\"][0], cur[\"Voltage\"][0], \"in0_input\")"),
    ("I2 in1 with Voltage[1]", "(\"I2\", s[3], cur[\"Voltage\"][0], cur[\"Voltage\"][1], \"in1_input\")",
     "(\"I2\", s[3], cur[\"Voltage\"][1], cur[\"Voltage\"][1], \"in1_input\")"),
    ("I2 in0 control = I2", "(\"I2\", s[2], cur[\"Voltage\"][1], cur[\"Voltage\"][0], \"in0_input\")",
     "(\"I2\", s[2], cur[\"Voltage\"][1], cur[\"Voltage\"][1], \"in0_input\")"),
    ("I2 in1 control = I2", "(\"I2\", s[3], cur[\"Voltage\"][0], cur[\"Voltage\"][1], \"in1_input\")",
     "(\"I2\", s[3], cur[\"Voltage\"][0], cur[\"Voltage\"][0], \"in1_input\")"),
    ("I2 in1 not read", "                 (\"I2\", s[3], cur[\"Voltage\"][0], cur[\"Voltage\"][1], \"in1_input\"))",
     "                 )"),
    ("identity mismatch ignored", "                if hw[\"val\"] != want:\n                    x[\"bad\"]",
     "                if False:\n                    x[\"bad\"]"),
    ("control never fails", "                if hw[\"val\"] != ctrl:\n                    x[\"ctrl\"] += 1",
     "                if False:\n                    x[\"ctrl\"] += 1"),
    ("control counts pairs past 1 ms", "            x = I[name]\n",
     "            x = I[name]\n            x[\"ctrl\"] += hw[\"val\"] != ctrl\n"),
    ("identity FAIL not a data fail", "            cls[name] = \"FAIL\"\n            fails.append(",
     "            cls[name] = \"FAIL\"\n            0 and fails.append("),
    ("identity NOT JUDGED dropped", "        elif not x[\"judged\"]:", "        elif False:"),
    ("identity unproven dropped", "        elif not x[\"ctrl\"]:", "        elif False:"),
    # the wrap
    ("W within dropped", "if not p1[\"t1\"] - gm[\"t0\"] < WITHIN_NS:", "if False:"),
    ("W within: < -> <=", "if not p1[\"t1\"] - gm[\"t0\"] < WITHIN_NS:", "if not p1[\"t1\"] - gm[\"t0\"] <= WITHIN_NS:"),
    ("W above: >= -> >", "if hw >= W_ABOVE_UW:", "if hw > W_ABOVE_UW:"),
    ("W above 65.000 W", "W_ABOVE_UW = 66000000 ", "W_ABOVE_UW = 65000000 "),
    ("W above 67.000 W", "W_ABOVE_UW = 66000000 ", "W_ABOVE_UW = 67000000 "),
    ("W below: <= -> <", "elif hw <= W_BELOW_UW:", "elif hw < W_BELOW_UW:"),
    ("W below 65.255 W", "W_BELOW_UW = 64255000 ", "W_BELOW_UW = 65255000 "),
    ("W below 63.255 W", "W_BELOW_UW = 64255000 ", "W_BELOW_UW = 63255000 "),
    ("W above: k = 1 not required", "if not (k == \"wrap\" and k1):", "if not k == \"wrap\":"),
    ("W above: k = 1 only (classify dropped)", "if not (k == \"wrap\" and k1):", "if not k1:"),
    ("W above not judged", "if not (k == \"wrap\" and k1):", "if False:"),
    ("W below not judged", "            if k != \"same\":", "            if False:"),
    ("W REFUTED dropped", "    if bad:\n        cls = \"REFUTED\"", "    if False:\n        cls = \"REFUTED\""),
    ("W NOT JUDGED dropped", "    elif not n[\"above\"]:\n        cls = \"NOT JUDGED\"",
     "    elif False:\n        cls = \"NOT JUDGED\""),
    # the rails
    ("rails: Power[0] for Power[1]", "p1 = {c: [m[\"Current\"][\"Power\"][1] for m in ms]",
     "p1 = {c: [m[\"Current\"][\"Power\"][0] for m in ms]"),
    ("rails: Average half", "p1 = {c: [m[\"Current\"][\"Power\"][1] for m in ms]",
     "p1 = {c: [m[\"Average\"][\"Power\"][1] for m in ms]"),
    ("R-a/R-b: > -> >=", "ok = min(p1[hi]) > max(p1[lo])", "ok = min(p1[hi]) >= max(p1[lo])"),
    ("R-a/R-b: overlap allowed (max > max)", "ok = min(p1[hi]) > max(p1[lo])", "ok = max(p1[hi]) > max(p1[lo])"),
    ("R-a/R-b: medians", "ok = min(p1[hi]) > max(p1[lo])",
     "ok = statistics.median(p1[hi]) > statistics.median(p1[lo])"),
    ("R-a against idle", "above(L2000, L1000, \"R-a\")", "above(L2000, IDLE, \"R-a\")"),
    ("R-b at 2000", "above(L1000, IDLE, \"R-b\")", "above(L2000, IDLE, \"R-b\")"),
    ("R-a/R-b: lo presence not tested", "if hi not in p1 or lo not in p1 or not p1[hi] or not p1[lo]:",
     "if hi not in p1 or not p1[hi]:"),
    ("R-c: > -> >=", "if m[\"Current\"][\"Power\"][0] + m[\"Current\"][\"Power\"][1] > m[\"Current\"][\"CurrentSocketPower\"]]",
     "if m[\"Current\"][\"Power\"][0] + m[\"Current\"][\"Power\"][1] >= m[\"Current\"][\"CurrentSocketPower\"]]"),
    ("R-c: Power[1] alone", "if m[\"Current\"][\"Power\"][0] + m[\"Current\"][\"Power\"][1] > m[\"Current\"][\"CurrentSocketPower\"]]",
     "if m[\"Current\"][\"Power\"][1] > m[\"Current\"][\"CurrentSocketPower\"]]"),
    ("R-c: against the Average socket", "> m[\"Current\"][\"CurrentSocketPower\"]]",
     "> m[\"Average\"][\"CurrentSocketPower\"]]"),
    ("R-c: pairs cases only", "for c, ms in pms.items() for m in ms\n",
     "for c, ms in pms.items() if c.startswith(\"pm-pairs-\") for m in ms\n"),
    ("rails: NOT SANE dropped", "    if failed:\n        cls = \"NOT SANE", "    if False:\n        cls = \"NOT SANE"),
    ("rails: SANE without R-a/R-b", "    elif all(out[r] == \"pass\" for r in (\"R-a\", \"R-b\", \"R-c\")):",
     "    elif out[\"R-c\"] == \"pass\":"),
    # the window: data checks
    ("group count off", "if any(n != GROUP_READS for n in cnt.values()):", "if False:"),
    ("group count 15", "GROUP_READS = 16 ", "GROUP_READS = 15 "),
    ("group count read 0 counted", "cnt = {g: sum(r[\"arg\"] == g for r in recs[WIN][1:]) for g in GAPS_MS}",
     "cnt = {g: sum(r[\"arg\"] == g for r in recs[WIN]) for g in GAPS_MS}"),
    ("stop check off", "        if stale:\n            fails.append(", "        if False:\n            fails.append("),
    ("stop check: >= -> >", "if r[\"gap\"] >= STOP_GAP_NS and", "if r[\"gap\"] > STOP_GAP_NS and"),
    ("stop check: every read", "if r[\"gap\"] >= STOP_GAP_NS and", "if True and"),
    ("stop check: 10 ms", "STOP_GAP_NS = 5000000 ", "STOP_GAP_NS = 10000000 "),
    ("stop check: gap -> G", "if r[\"gap\"] >= STOP_GAP_NS and", "if r[\"G\"] >= STOP_GAP_NS and"),
    ("stop check: zero allowed", "not 0 < r[\"dstop\"] < HALF32]", "not 0 <= r[\"dstop\"] < HALF32]"),
    ("stop check: backwards allowed", "not 0 < r[\"dstop\"] < HALF32]", "not 0 < r[\"dstop\"]]"),
    ("stop check: < 2^31 -> <=", "not 0 < r[\"dstop\"] < HALF32]", "not 0 < r[\"dstop\"] <= HALF32]"),
    ("dstop without mod 2^32", "\"dstop\": (mb[\"SampleStopTime\"] - ma[\"SampleStopTime\"]) % WRAP32,",
     "\"dstop\": (mb[\"SampleStopTime\"] - ma[\"SampleStopTime\"]),"),
    # the window: the classes
    ("dur without mod 2^32", "\"dur\": (mb[\"SampleStopTime\"] - mb[\"SampleStartTime\"]) % WRAP32,",
     "\"dur\": (mb[\"SampleStopTime\"] - mb[\"SampleStartTime\"]),"),
    ("dur against the previous stop", "\"dur\": (mb[\"SampleStopTime\"] - mb[\"SampleStartTime\"]) % WRAP32,",
     "\"dur\": (mb[\"SampleStopTime\"] - ma[\"SampleStartTime\"]) % WRAP32,"),
    ("G end to start", "\"G\": b[\"t0\"] - a[\"t0\"],", "\"G\": b[\"t0\"] - a[\"t1\"] + 1,"),
    ("GROWS: > -> >=", "grows = rng[GROW_HI][0] > rng[GROW_LO][1]", "grows = rng[GROW_HI][0] >= rng[GROW_LO][1]"),
    ("GROWS: medians", "grows = rng[GROW_HI][0] > rng[GROW_LO][1]", "grows = med[GROW_HI] > med[GROW_LO]"),
    ("GROWS: max over max", "grows = rng[GROW_HI][0] > rng[GROW_LO][1]", "grows = rng[GROW_HI][1] > rng[GROW_LO][1]"),
    ("proportionality: tol_g alone", "rel(rg[g][0], m50) > rg[g][1] + t50]", "rel(rg[g][0], m50) > rg[g][1]]"),
    ("proportionality: tol_50 alone", "rel(rg[g][0], m50) > rg[g][1] + t50]", "rel(rg[g][0], m50) > t50]"),
    ("proportionality: 2 (tol_g + tol_50)", "rel(rg[g][0], m50) > rg[g][1] + t50]",
     "rel(rg[g][0], m50) > 2 * (rg[g][1] + t50)]"),
    ("proportionality: every gap", "if g >= PROP_MIN_GAP and", "if g >= 0 and"),
    ("proportionality: from 10 ms", "PROP_MIN_GAP = 5 ", "PROP_MIN_GAP = 10 "),
    ("proportionality: against the 20 ms group", "REF_GAP = 50 ", "REF_GAP = 20 "),
    ("proportionality: against the 100 ms group", "REF_GAP = 50 ", "REF_GAP = 100 "),
    ("ratio center: mean", "        m = statistics.median(rs)\n", "        m = statistics.mean(rs)\n"),
    ("tol_g: 0", "out[g] = (m, max(rel(r, m) for r in rs))", "out[g] = (m, 0.0)"),
    ("tol_g: half", "out[g] = (m, max(rel(r, m) for r in rs))", "out[g] = (m, 0.5 * max(rel(r, m) for r in rs))"),
    ("H2 without GROWS", "    if grows and not prop_fail:", "    if not prop_fail:"),
    ("control off", "cls = \"H2\" if ctrl_fail else", "cls = \"H2\" if True else"),
    ("control unshifted", "ratio_groups((a[\"g\"], a[\"dur\"] / b[\"G\"]) for a, b in zip(rows, rows[1:]))",
     "ratio_groups((a[\"g\"], a[\"dur\"] / a[\"G\"]) for a, b in zip(rows, rows[1:]))"),
    ("control grouped by the next read", "ratio_groups((a[\"g\"], a[\"dur\"] / b[\"G\"]) for a, b in zip(rows, rows[1:]))",
     "ratio_groups((b[\"g\"], a[\"dur\"] / b[\"G\"]) for a, b in zip(rows, rows[1:]))"),
    ("OTHER (grows) dropped", "    elif grows:\n", "    elif False:\n"),
    ("FIXED dropped", "    elif fixed:\n", "    elif False:\n"),
    ("FIXED: inside strictly", "rng[h][0] <= med[g] <= rng[h][1]", "rng[h][0] < med[g] < rng[h][1]"),
    ("FIXED: against the 100 ms group only", "for g in med for h in rng if h != g)",
     "for g in med for h in rng if h != g and h == GROW_HI)"),
    ("FIXED: h != g dropped", "for g in med for h in rng if h != g)", "for g in med for h in rng)"),
    ("FIXED: medians, mean", "    med = {g: statistics.median(v) for g, v in dur.items()}",
     "    med = {g: statistics.mean(v) for g, v in dur.items()}"),
    # the kernel log (section 7)
    ("kernel log off", "            if len(lines) != want or odd:", "            if False:"),
    ("kernel log: count not compared", "            if len(lines) != want or odd:", "            if odd:"),
    ("kernel log: line text not compared", "            if len(lines) != want or odd:",
     "            if len(lines) != want:"),
    ("kernel log: 10 set lines", "SET_LINES = 9 ", "SET_LINES = 10 "),
    ("kernel log: 8 set lines", "SET_LINES = 9 ", "SET_LINES = 8 "),
    ("kernel log: set-2000 not a set case", "SET_CASES = (\"set-1000\", \"set-2000\")",
     "SET_CASES = (\"set-1000\",)"),
    ("kernel log: set-1000 not a set case", "SET_CASES = (\"set-1000\", \"set-2000\")",
     "SET_CASES = (\"set-2000\",)"),
    ("kernel log: other cases may hold Unsupported lines",
     "odd = [ln for ln in lines if not ln.endswith(UNSUPPORTED)] if want else lines",
     "odd = [ln for ln in lines if not ln.endswith(UNSUPPORTED)]"),
    ("kernel log: other cases any count", "want = SET_LINES if c in SET_CASES else 0",
     "want = SET_LINES if c in SET_CASES else len(lines)"),
    ("kernel log: blank lines counted", "for ln in f.read().splitlines() if ln.strip()]",
     "for ln in f.read().splitlines()]"),
    ("kernel log: a FAIL row without .dmesg passes", "                if st == \"FAIL\":\n                    fails.append(",
     "                if st == \"FAIL\":\n                    0 and fails.append("),
    ("kernel log: a passing case's .dmesg may be missing",
     "                if passed:\n                    raise InputError(f\"{path}: missing (the case passed)\")\n                if st",
     "                if False:\n                    raise InputError(f\"{path}: missing (the case passed)\")\n                if st"),
    ("other rows not passed ignored", "            if not passed and c not in RUN10 + LOADS:", "            if False:"),
    # data checks first; the runs
    ("classes despite a data fail", "    if fails:\n        S[\"verdict\"] = \"FAIL\"",
     "    if False:\n        S[\"verdict\"] = \"FAIL\""),
    ("case not passed ignored", "            if (st, ex) != (\"PASS\", \"0\"):", "            if False:"),
    ("case passed: exit not compared", "            if (st, ex) != (\"PASS\", \"0\"):", "            if st != \"PASS\":"),
    ("a case in two runs", "                if c in res:\n", "                if False:\n"),
    ("a run-10 case absent", "            if c not in res:\n                raise", "            if False:\n                raise"),
    # amendment 2: the load cases' shape (B5; input errors)
    ("load shape: mode not compared", "    if mode != MODE_LOAD or not recs:", "    if not recs:"),
    ("load shape: dispatch seq not P", "        if not (d[\"seq\"] == P and", "        if not (True and"),
    ("load shape: dispatch arg not compared", "and d[\"arg\"] == k and len(d[\"data\"])", "and len(d[\"data\"])"),
    ("load shape: pairs seq not counted", "x[\"seq\"] != nseq or", "False or"),
    ("load shape: pairs arg not compared", "or x[\"arg\"] != k\n", "or False\n"),
    ("load shape: bracket seq not compared", "r[\"kind\"] == K_BRACKET and r[\"seq\"] == s and", "r[\"kind\"] == K_BRACKET and"),
    ("load shape: closing bracket not tested", "\n                and br(recs[i + 1], 1)):", "):"),
    ("load shape: load cases read as pairs", "    if case in LOADS:\n        reps", "    if False:\n        reps"),
    # B1: the records
    ("records: magic", "if any(x != CLK_MAGIC for x in a[0::16]):", "if False:"),
    ("records: workgroup", "if list(a[1::16]) != list(range(n)):", "if False:"),
    ("records: iters", "if any(x != iters for x in a[2::16]):", "if False:"),
    ("records: bracket iters 65536", "else (1, 0, 1)", "else (1, 0, LOAD_ITERS)"),
    ("records: pad 3", "if any(a[3::16]) or any(", "if any("),
    ("records: pads 12..14 only", "for j in range(12, 16)", "for j in range(12, 15)"),
    ("records: m1 = m0 allowed", "if any(y <= x for x, y in zip(m0, m1)):", "if any(y < x for x, y in zip(m0, m1)):"),
    ("records: r1 = r0 allowed", "if any(y <= x for x, y in zip(r0, r1)):", "if any(y < x for x, y in zip(r0, r1)):"),
    ("records: a failed record kept", "        return None\n    c = struct", "        pass\n    c = struct"),
    # B3: the brackets, the offsets
    ("bracket: t_a = t_b allowed", "if not b[\"t0\"] < b[\"t1\"]:", "if not b[\"t0\"] <= b[\"t1\"]:"),
    ("bracket: r1 for r0", "r0 = b[\"val\"][\"r0\"][0]", "r0 = b[\"val\"][\"r1\"][0]"),
    ("B3 control: 1 ns a tick", "RT_NS = 10 ", "RT_NS = 1 "),
    # amendment 5: the rate fitted from the opening brackets
    ("rate: not fitted (10 ns a tick)", "kt = rate if rate is not None else fit_rate(case, reps, info, fails)",
     "kt = Fraction(RT_NS)"),
    ("rate: the window's ends at 10 ns a tick", "lo, hi = kt * w0 + o_hi, kt * w1 + o_lo",
     "lo, hi = RT_NS * w0 + o_hi, RT_NS * w1 + o_lo"),
    ("rate: one opening bracket allowed", "if len(pts) < 2:", "if len(pts) < 1:"),
    ("rate: equal opening r0 allowed", "if any(y[0] <= x[0] for x, y in zip(pts, pts[1:])):",
     "if any(y[0] < x[0] for x, y in zip(pts, pts[1:])):"),
    ("rate: increasing not checked", "if any(y[0] <= x[0] for x, y in zip(pts, pts[1:])):", "if False:"),
    ("rate: t_a for the midpoint", "Fraction(b0[\"t0\"] + b0[\"t1\"], 2)", "Fraction(b0[\"t0\"])"),
    ("rate: the closing brackets in the fit", "for b0, _, _, _ in reps if b0[\"val\"] is not None]",
     "for bb in reps for b0 in (bb[0], bb[3]) if b0[\"val\"] is not None]"),
    ("overlap: touching refused", "if not max(iv[0][0], iv[1][0]) <= min(iv[0][1], iv[1][1]):",
     "if not max(iv[0][0], iv[1][0]) < min(iv[0][1], iv[1][1]):"),
    ("overlap: not checked", "if not max(iv[0][0], iv[1][0]) <= min(iv[0][1], iv[1][1]):", "if False:"),
    ("overlap: one side (first below second)", "if not max(iv[0][0], iv[1][0]) <= min(iv[0][1], iv[1][1]):",
     "if not iv[0][0] <= iv[1][1]:"),
    ("overlap: one side (second below first)", "if not max(iv[0][0], iv[1][0]) <= min(iv[0][1], iv[1][1]):",
     "if not iv[1][0] <= iv[0][1]:"),
    ("hull: the intersection", "o_lo, o_hi = min(iv[0][0], iv[1][0]), max(iv[0][1], iv[1][1])",
     "o_lo, o_hi = max(iv[0][0], iv[1][0]), min(iv[0][1], iv[1][1])"),
    ("hull: the first bracket only", "o_lo, o_hi = min(iv[0][0], iv[1][0]), max(iv[0][1], iv[1][1])",
     "o_lo, o_hi = iv[0]"),
    ("hull: the second bracket only", "o_lo, o_hi = min(iv[0][0], iv[1][0]), max(iv[0][1], iv[1][1])",
     "o_lo, o_hi = iv[1]"),
    ("hull: o_hi / o_lo swapped", "lo, hi = kt * w0 + o_hi, kt * w1 + o_lo",
     "lo, hi = kt * w0 + o_lo, kt * w1 + o_hi"),
    # B2: the window; B3: under load
    ("window: starts at min r0", "w0, w1 = min(disp[\"val\"][\"r1\"]), max(disp[\"val\"][\"r0\"])",
     "w0, w1 = min(disp[\"val\"][\"r0\"]), max(disp[\"val\"][\"r0\"])"),
    ("window: ends at max r1", "w0, w1 = min(disp[\"val\"][\"r1\"]), max(disp[\"val\"][\"r0\"])",
     "w0, w1 = min(disp[\"val\"][\"r1\"]), max(disp[\"val\"][\"r1\"])"),
    ("window: empty not tested", "if w1 > w0 and s[0]", "if s[0]"),
    ("under load: start > lo", "s[0][\"t0\"] >= lo and", "s[0][\"t0\"] > lo and"),
    ("under load: end < hi", "s[5][\"t1\"] <= hi:", "s[5][\"t1\"] < hi:"),
    ("under load: first read's t1", "s[0][\"t0\"] >= lo and", "s[0][\"t1\"] >= lo and"),
    ("under load: last read's t0", "s[5][\"t1\"] <= hi:", "s[5][\"t0\"] <= hi:"),
    ("under load: the gpu_metrics read last", "s[5][\"t1\"] <= hi:", "s[4][\"t1\"] <= hi:"),
    ("under load: start not tested", "s[0][\"t0\"] >= lo and", ""),
    ("under load: end not tested", " and s[5][\"t1\"] <= hi:", ":"),
    # B4: at least one pair, the clock point
    ("one pair: not required", "        if not n:\n", "        if False:\n"),
    ("one pair: per case, not per repetition", "        if not n:\n", "        if not info[\"under\"]:\n"),
    ("clock: the mean", "f = RT_MHZ * statistics.median(q)", "f = RT_MHZ * statistics.mean(q)"),
    ("clock: the first dispatch only", "for v in ds\n", "for v in ds[:1]\n"),
    ("clock: r / m", "q = [(m1 - m0) / (r1 - r0) for v in ds", "q = [(r1 - r0) / (m1 - m0) for v in ds"),
    ("clock: 10 MHz", "RT_MHZ = 100 ", "RT_MHZ = 10 "),
    ("clock: a tie accepted", "if not all(abs(f - Pn) < abs(f - p) for p in STEP_POINTS if p != Pn):",
     "if not all(abs(f - Pn) <= abs(f - p) for p in STEP_POINTS if p != Pn):"),
    ("clock: not checked", "if not all(abs(f - Pn) < abs(f - p) for p in STEP_POINTS if p != Pn):", "if False:"),
    ("clock: 1250 not a point", "STEP_POINTS = (1000, 1250, 1500, 1750, 2000)", "STEP_POINTS = (1000, 1500, 1750, 2000)"),
    ("clock: 1750 not a point", "STEP_POINTS = (1000, 1250, 1500, 1750, 2000)", "STEP_POINTS = (1000, 1250, 1500, 2000)"),
    # S7 (research/bc250-power-characterization.md 5.1): the offset points P + k, checked against P
    ("offset: judged against P + k", "Pn = OFFSET_POINTS.get(P, P)", "Pn = P"),
    ("offset: among every clock point", "for p in STEP_POINTS if p != Pn):", "for p in CLOCK_POINTS if p != Pn):"),
    ("offset: 1504 against 1250", "1504: 1500", "1504: 1250"),
    ("offset: 1995 not a point", "OFFSET_POINTS = {1003: 1000, 1504: 1500, 1995: 2000}",
     "OFFSET_POINTS = {1003: 1000, 1504: 1500}"),
    ("offset: no offset point accepted", "CLOCK_POINTS = STEP_POINTS + tuple(OFFSET_POINTS)", "CLOCK_POINTS = STEP_POINTS"),
    ("load point: any P accepted", "    if P not in CLOCK_POINTS:\n", "    if False:\n"),
    # B4: which pairs each part reads
    ("R-a/R-b: every load pair", "for c, ms in dict(pms, **under).items()}", "for c, ms in pms.items()}"),
    ("R-c: pairs under load only", "for c, ms in pms.items() for m in ms\n",
     "for c, ms in dict(pms, **under).items() for m in ms\n"),
    ("I1/I2: idle pairs only", "        if c.startswith(\"pm-pairs-\"):\n            ps", "        if c == IDLE:\n            ps"),
    ("I1/I2: pairs under load only", "    S.update(identities(seqs, pr, fails))",
     "    S.update(identities([x for x in seqs if x[0] not in reps or any(x[1] == u for u in "
     "load_check(x[0], reps[x[0]], [])[0])], pr, fails))"),
    ("W: pairs under load only", "    S[\"W\"] = wrap(seqs, pr)",
     "    S[\"W\"] = wrap([x for x in seqs if x[0] not in reps or any(x[1] == u for u in "
     "load_check(x[0], reps[x[0]], [])[0])], pr)"),
]


def run(n, name, old, new, src, out):
    head, mark, tail = src.partition(MARK)
    c = head.count(old)
    if not mark or c != 1:
        return n, name, f"BAD MUTANT ({c} matches)"
    path = os.path.join(out, f"m{n:03d}.py")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(head.replace(old, new) + mark + tail)
    # the copy imports pm_metrics_read / smu_metrics_check / smuclk_judge through HERE: point it home
    p = subprocess.run([sys.executable, "-I", "-c",
                        "import sys, runpy; p, h, t = sys.argv[1:4]; sys.argv = [p, '--selftest']; "
                        "sys.path[:0] = [h, t]; "
                        "runpy.run_path(p, run_name='__main__')",
                        path, HERE, os.path.join(HERE, "..", "..", "tools")],
                       capture_output=True, text=True)
    if p.returncode == 0:
        return n, name, "SURVIVED"
    fl = [ln for ln in p.stdout.splitlines() if ln.startswith("BAD ")]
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
    with tempfile.TemporaryDirectory(prefix="pm_mutate_") as out:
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
