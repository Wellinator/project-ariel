#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: the reading's checks, on the PC (no GPU).

    smuclk_judge.py --run0 RUN_DIR [--ctl CTL_DIR ...]
                                      run 0's checks 1-3 on one fetched run (captures/<run>); with
                                      --ctl, check 3 as amendment 4 C4 amends it
    smuclk_judge.py --run0-ctl CTL_DIR ...
                                      run 0x, the no-send controls (amendment 4 C3): E
    smuclk_judge.py --run1 RUN_DIR    run 1's checks and report (the reads' cost, GPU idle)
    smuclk_judge.py --selftest        both on synthetic runs, with controls

The design is research/bc250-power-telemetry-reading.md; this file holds section 3 so far (run 0,
the first sends; run 1, the cost). The verdict of sections 4-7 is added here before the judged runs.

Run 1 (section 3): the cases rd-idle-1000, set-2000, rd-idle-2000, set-1000 (and dbg-mount /
dbg-umount); each rd-idle-P leaves tests/rd-idle-P-freq.bin and -query.bin, smuclk_test --idle's
SMC1 files (tests/perf/smuclk_test.c). Judged: every case passed, every read ret 0 and of its file,
256 + 64 reads at 20 ms, stamps in order, the kernel log clean (set-*: exactly 9 `Unsupported
clock type`, the rest none); a fail is the stop rule's. Reported: tb - ta per file, point and part
(min / median / max), the distinct answers, and the two inputs section 4 and K1 decide before run
8 (the shortest read against 24.4 us; the median read plus 2 w against 0.5 ms).

Run 0 (section 3): exactly one of the cases once-freq (0a), once-query (0b), pm-once (0c) is in the
run. Input, from RUN_DIR: results.tsv (name, mode, status, exit, ...), tests/<case>.log,
tests/<case>.dmesg, tests/pre-clk.csv and tests/post-clk.csv (clk_test's CSV, S3's format,
tests/perf/clk_judge.py read_clk()), and for 0c tests/pm-once.bin.

  1. once-freq / once-query: the case passed (exit 0) and its log holds exactly one line of its
     file's format, `GetGfxFrequency 0x%08x ret %d` / `QueryGfxclk 0x%08x ret %d`
     (os/br2-external/patches/linux/0002-*.patch, cyan_skillfish_msg_show()), and no line of the
     other file's format; ret is 0. pm-once: the case passed and pm-once.bin is accepted by
     tools/pm_metrics_read.py parse() (structure_size 260, MP1 11.0.8, nothing past it).
  2. The kernel log of every case: set-1000 exactly 9 lines, each `Unsupported clock type`
     (gpu-clock-set reads pp_od_clk_voltage three times, 3 lines each; S3); every other case none.
     Every case of the run passed.
  3. The send moved nothing: abs(q_post / q_pre - 1) <= dev(q_pre) + dev(q_post), q = the median
     over repetitions of the median over waves of (m1 - m0) / (r1 - r0) and dev = the largest
     |q_rep / q - 1| (S3's q and dev, clk_judge.py q_reps(), med(), dev()).
  4. (not here) `python tools/ariel.py status` answers after the run.

Amendment 4 (research/bc250-power-telemetry-reading/amendment-4.md, after run 0b's check 3 failed):
check 3's bound dev + dev covers the spread inside one case, not the sensor's wander between two
cases. Run 0x (set-1000, pre-clk, ctl-wait, post-clk: no send) is judged by --run0-ctl: each run
accepted when every case passed, the kernel log is check 2's and no send case is in it; per run
x = q_post / q_pre - 1, tol = dev + dev, e = |x| - tol; E = max(0, max e) over exactly 10
distinct runs; exit 0 when every run is accepted and E < 1e-3. --run0 RUN --ctl CTL... then
judges check 3 as abs(x) <= dev + dev + E (C4); a refused control set, or E >= 1e-3 (check 3 not
judgeable), fails the run. Without --ctl, section 3's original bound.

Printed, not judged: the raw answer (hex and decimal), the read's TSC span if the log gives it,
pm_metrics' header (pmfw_version, against 0x00580600: a difference is section 8's FAIL, judged by
pm_judge.py, not here).

A case that did not pass may have left no file (the runner writes none for the SKIP rows after a
failure, tools/remote/ariel-run-os.sh): its missing files are that case's failure, judged by
checks 1-3 (no answer to check, a missing kernel log of a FAIL row, check 3 not evaluable), never
an input error. Only a case that passed must have all its files.

Exit: 0 every check passed; 1 a check failed (the stop rule: no further send); 3 input error (a
file of a passing case missing or malformed, or not exactly one run-0 case).
"""
import csv
import os
import re
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import clk_judge            # noqa: E402  (S3's CSV reader, q and dev)
import clksw_judge          # noqa: E402  (S4's CSW1 parser: SMC1 mode 3's CSW1 part)
import pm_metrics_read      # noqa: E402  (pm_metrics' parser)

FORMATS = {
    "once-freq": "GetGfxFrequency",
    "once-query": "QueryGfxclk",
}
RUN0_CASES = ("once-freq", "once-query", "pm-once")
CTL_CASE = "ctl-wait"           # amendment 4 C3: run 0x's case between the sensors, no send
N_CTL = 10                      # C3: ten control runs
E_MAX = 1e-3                    # C4: 1 MHz at the 1000 MHz request; at or above, not judgeable
UNSUPPORTED = "amdgpu: Unsupported clock type"
SET_LINES = 9
PMFW_SEEN = 0x00580600
LINE_RE = re.compile(r"(GetGfxFrequency|QueryGfxclk) 0x([0-9a-f]{8}) ret (-?[0-9]+)")


class InputError(Exception):
    pass


def read_results(run):
    path = os.path.join(run, "results.tsv")
    if not os.path.isfile(path):
        raise InputError(f"{path}: missing")
    rows = {}
    with open(path, newline="", encoding="utf-8") as f:
        for row in csv.reader(f, delimiter="\t"):
            if not row:
                continue
            if len(row) < 4:
                raise InputError(f"{path}: a row has fewer than 4 fields: {row}")
            if row[0] in rows:
                raise InputError(f"{path}: case {row[0]} twice")
            rows[row[0]] = (row[2], row[3])
    return rows


def read_text(run, case, ext):
    path = os.path.join(run, "tests", f"{case}.{ext}")
    if not os.path.isfile(path):
        raise InputError(f"{path}: missing")
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def answer_lines(log):
    """smuclk_test prints the file's whole content once, `[read] <n> bytes: '<content>'`
    (tests/perf/smuclk_test.c). Returns every (name, value, ret) whose content is exactly one line
    of the patch's format, and how many [read] lines are anything else."""
    good, bad = [], 0
    for line in log.splitlines():
        r = re.fullmatch(r"\[read\] ([0-9]+) bytes: '(.*)'", line.rstrip())
        if not r:
            continue
        m = LINE_RE.fullmatch(r.group(2))
        if m and int(r.group(1)) == len(r.group(2)) + 1:      # + the line's newline
            good.append((m.group(1), int(m.group(2), 16), int(m.group(3))))
        else:
            bad += 1
    return good, bad


def q_of(run, case):
    path = os.path.join(run, "tests", f"{case}.csv")
    if not os.path.isfile(path):
        raise InputError(f"{path}: missing")
    try:
        _, reps = clk_judge.read_clk(path)
    except clk_judge.InputError as e:
        raise InputError(str(e))
    qr = clk_judge.q_reps(reps)
    return clk_judge.med(qr), clk_judge.dev(qr)


def spacing_s(run):
    """Amendment 4 C3, printed only: pre-clk's first repetition to post-clk's, from c0 (the
    100 MHz s_memrealtime domain, clk_test's CSV). None when a CSV cannot be read."""
    t = []
    for case in ("pre-clk", "post-clk"):
        try:
            _, reps = clk_judge.read_clk(os.path.join(run, "tests", f"{case}.csv"))
        except (clk_judge.InputError, OSError):
            return None
        t.append(min(w["c0"] for w in reps[min(reps)]))
    return (t[1] - t[0]) / 1e8


def kernel_log_ok(c, text):
    """Check 2's rule for one case's kernel log: (ok, its lines, what was expected)."""
    lines = [l for l in text.splitlines() if l.strip()]
    if c == "set-1000":
        return (len(lines) == SET_LINES and all(l.rstrip().endswith(UNSUPPORTED) for l in lines),
                lines, f"exactly {SET_LINES} '{UNSUPPORTED}'")
    return not lines, lines, "none"


def ctl_one(run):
    """One run 0x (amendment 4 C3). Returns (refusal or None, x, tol)."""
    res = read_results(run)
    sends = [c for c in RUN0_CASES if c in res]
    if sends:
        return f"a send case in a control run: {', '.join(sends)}", None, None
    for need in ("set-1000", "pre-clk", CTL_CASE, "post-clk"):
        if need not in res:
            return f"case {need} not in the run", None, None
    for c, (st, ex) in res.items():
        if (st, ex) != ("PASS", "0"):
            return f"case {c} {st} exit {ex}", None, None
        ok, lines, want = kernel_log_ok(c, read_text(run, c, "dmesg"))
        if not ok:
            return f"{c}'s kernel log: {len(lines)} line(s), {want} expected", None, None
    (q_pre, d_pre), (q_post, d_post) = q_of(run, "pre-clk"), q_of(run, "post-clk")
    return None, q_post / q_pre - 1, d_pre + d_post


def run0_ctl(runs, out=sys.stdout):
    """Run 0x's controls (amendment 4 C3). Returns (exit code, E or None)."""
    pr = lambda *a: print(*a, file=out)
    keys = [os.path.normcase(os.path.abspath(r)) for r in runs]
    if len(set(keys)) != len(keys):
        pr("CONTROLS REFUSED: a run named twice (C3: distinct runs)")
        return 1, None
    if len(runs) != N_CTL:
        pr(f"CONTROLS REFUSED: {len(runs)} run(s), exactly {N_CTL} needed (C3: the first ten run)")
        return 1, None
    es, refused = [], 0
    for r in runs:
        name = os.path.basename(os.path.normpath(r))
        try:
            why, x, tol = ctl_one(r)
        except (InputError, OSError) as e:
            why = f"input error: {e}"
        if why:
            pr(f"  control {name}: REFUSED: {why}")
            refused += 1
            continue
        e = abs(x) - tol
        es.append(e)
        sp = spacing_s(r)
        pr(f"  control {name}: x {x:+.2e}, dev + dev {tol:.2e}, excess {e:+.2e}, spacing "
           + (f"{sp:.3f} s" if sp is not None else "n/a"))
    if refused:
        pr(f"CONTROLS REFUSED: {refused} run(s) refused (C3: the series stops, the cause is written first)")
        return 1, None
    E = max(0.0, max(es))
    pr(f"  E = {E:.2e} over {len(es)} runs ({sum(e > 0 for e in es)} beyond dev + dev)")
    if E >= E_MAX:
        pr(f"CONTROLS: E {E:.2e} >= {E_MAX:.0e}: check 3 NOT JUDGEABLE (C4; the author decides)")
        return 1, E
    pr("CONTROLS: accepted")
    return 0, E


def run0(run, out=sys.stdout, ctl=None):
    """Returns (exit code, list of failed checks). ctl: run 0x's dirs (amendment 4 C4) or None."""
    pr = lambda *a: print(*a, file=out)
    E = 0.0
    if ctl is not None:
        rc, E = run0_ctl(ctl, out)
        if rc:
            pr("RUN 0: FAIL (the controls are refused or check 3 is not judgeable: amendment 4 C4)")
            return 1, ["3: the controls refused or E too large"]
    try:
        res = read_results(run)
        sends = [c for c in RUN0_CASES if c in res]
        if len(sends) != 1:
            raise InputError(f"{len(sends)} run-0 cases ({', '.join(sends) or 'none'}): exactly one "
                             f"of {', '.join(RUN0_CASES)} per run (R0-A)")
        send = sends[0]
        for need in ("set-1000", "pre-clk", "post-clk"):
            if need not in res:
                raise InputError(f"case {need} not in the run")
        # A case that did not pass may have left no file: the runner writes none for a SKIP row
        # (every case after a failure, tools/remote/ariel-run-os.sh), and a failed case may stop
        # before its own output. Its missing files are then that failure's (checks 1-3), not an
        # input error; a case that passed must have them all.
        passed = lambda c: res[c] == ("PASS", "0")

        def opt(c, fn):
            try:
                return fn()
            except InputError:
                if passed(c):
                    raise
                return None
        logs = {c: opt(c, lambda c=c: read_text(run, c, "log")) for c in res}
        dmesg = {c: opt(c, lambda c=c: read_text(run, c, "dmesg")) for c in res}
        qs = {c: opt(c, lambda c=c: q_of(run, c)) for c in ("pre-clk", "post-clk")}
        blob = None
        if send == "pm-once":
            p = os.path.join(run, "tests", "pm-once.bin")
            if os.path.isfile(p):
                with open(p, "rb") as f:
                    blob = f.read()
            elif passed(send):
                raise InputError(f"{p}: missing")
    except (InputError, OSError) as e:
        pr(f"INPUT ERROR: {e}")
        return 3, [str(e)]

    failed = []
    pr(f"run 0: {os.path.basename(os.path.normpath(run))}, the send case {send}")

    # 1. the answer
    st, ex = res[send]
    if (st, ex) != ("PASS", "0"):
        failed.append(f"1: {send} {st} exit {ex}")
    if (send in FORMATS and logs[send] is None) or (send == "pm-once" and blob is None):
        failed.append(f"1: {send} left no {'log' if send in FORMATS else 'pm-once.bin'}: no answer to check")
    elif send in FORMATS:
        good, bad = answer_lines(logs[send])
        want = FORMATS[send]
        mine = [g for g in good if g[0] == want]
        other = [g for g in good if g[0] != want]
        if len(mine) != 1 or other or bad:
            failed.append(f"1: {send}'s log: {len(mine)} line(s) of {want}'s format, {len(other)} of "
                          f"the other file's, {bad} malformed (exactly one of its own expected)")
        else:
            _, v, ret = mine[0]
            pr(f"  answer: {want} 0x{v:08x} ({v}) ret {ret}")
            if ret != 0:
                failed.append(f"1: ret {ret}, not 0")
        span = re.search(r"tb - ta ([0-9.]+) us", logs[send])
        pr(f"  the read's TSC span: {span.group(1) + ' us' if span else 'not in the log'}")
    else:
        try:
            m = pm_metrics_read.parse(blob)
            h = m["header"]
            pr(f"  pm_metrics: {len(blob)} bytes accepted; pmfw_version 0x{h['pmfw_version']:08x} "
               f"({'as seen before' if h['pmfw_version'] == PMFW_SEEN else 'NOT 0x%08x: section 8 FAIL, pm_judge' % PMFW_SEEN})"
               f", pmmetrics_version {h['pmmetrics_version']}, pad {h['pad']}")
        except pm_metrics_read.Refused as e:
            failed.append(f"1: pm-once.bin refused: {e}")

    # 2. the kernel log, every case
    for c in res:
        st, ex = res[c]
        if (st, ex) != ("PASS", "0"):
            if c != send:
                failed.append(f"2: case {c} {st} exit {ex}")
        if dmesg[c] is None:
            pr(f"  kernel log {c}: none ({st}: the case left no kernel log)")
            if st != "SKIP":
                failed.append(f"2: {c} ({st}) left no kernel log")
            continue
        ok, lines, want = kernel_log_ok(c, dmesg[c])
        pr(f"  kernel log {c}: {len(lines)} line(s) ({'ok' if ok else 'NOT ' + want})")
        if not ok:
            failed.append(f"2: {c}'s kernel log: {len(lines)} line(s), {want} expected"
                          + (f"; first: {lines[0].strip()}" if lines else ""))

    # 3. the send moved nothing
    sp = spacing_s(run)
    if sp is not None:
        pr(f"  spacing pre-clk -> post-clk: {sp:.3f} s (printed, not judged; amendment 4 C3)")
    if None in qs.values():
        miss = [c for c, v in qs.items() if v is None]
        pr(f"  sensor: {', '.join(miss)} left no CSV")
        failed.append(f"3: not evaluable: {', '.join(f'{c} {res[c][0]}' for c in miss)}, no sensor data")
    else:
        (q_pre, d_pre), (q_post, d_post) = qs["pre-clk"], qs["post-clk"]
        x = q_post / q_pre - 1
        tol = d_pre + d_post + E
        pr(f"  sensor: q_pre {q_pre:.6f} (dev {d_pre:.2e}), q_post {q_post:.6f} (dev {d_post:.2e}); "
           f"q_post / q_pre - 1 = {x:+.2e}, tolerance {tol:.2e}"
           + (f" (dev + dev {d_pre + d_post:.2e} + E {E:.2e}, amendment 4 C4)" if ctl is not None
              else " (section 3's bound)"))
        if abs(x) > tol:
            failed.append(f"3: the clock moved: q_post / q_pre - 1 = {x:+.2e}, beyond {tol:.2e}")

    pr("  check 4 (not here): `python tools/ariel.py status` must answer")
    if failed:
        pr("RUN 0: FAIL (stop rule: no further send until the cause is understood and written)")
        for f in failed:
            pr(f"  - {f}")
        return 1, failed
    pr("RUN 0: checks 1-3 PASS")
    return 0, []


# ---------------------------------------------------------------- run 1 (the reads' cost, GPU idle)

SMC1_MAGIC = 0x31434D53         # "SMC1": smuclk_test's raw file (tests/perf/smuclk_test.c)
SMC1_HDR = struct.Struct("<8I")     # magic, version, mode, file, n_reads, csw_bytes, burst, gap_ms
SMC1_REC = struct.Struct("<QQIIiI")  # ta, tb, file, v, ret, pad
MODE_IDLE = 2
FILE_IDS = {"freq": 0, "query": 1}
# mode 3, smuclk_test --sampler (research/bc250-power-telemetry-reading/amendment-3.md B1, B3)
MODE_SAMPLER = 3
FILE_NONE = 2                            # --no-reads
SAMPLER_FILES = {"freq": 0, "query": 1, "none": FILE_NONE}
WIN_NO_READS = 1 << 16                   # the window word: bits 0-7 window 1's end, 8-15 window 2's
WIN_KNOWN = 0x1FFFF
END_PAST, END_CAP, END_FENCE, END_FAILED = 1, 2, 3, 4   # 0: not run
CAP_STEADY, CAP_SWITCH = 8192, 4096      # B1: one steady window's reads, each switch window's
GAP_US_MAX = 10000
RUN1_POINTS = ("1000", "2000")
RUN1_SETS = ("set-2000", "set-1000")
BURST, SPACED, GAP_MS = 256, 64, 20      # the design's section 3, run 1
TSC_MHZ = 100.0                          # AMDGPU_INFO_TIMESTAMP, 100 MHz (clksw_common.h tsc())
WINDOW_US = 100000.0 / 4096              # section 4: a window holds 4096 reads only if a read >= 24.4 us
W_MAX_US = 25.8                          # S4's epoch uncertainty w, largest seen (runs-and-amendments.md)


def sampler_case(A, B, flags, E):
    """The S4 case name a CSW1 header's A, B, flags and E stand for (clksw_judge's names)."""
    if flags == 1:
        return f"ctl-{A}"
    if flags == 3:
        return f"stall-{A}" + {400: "", 800: "-e800", 1200: "-e1200"}.get(E, f"-e{E}")
    if flags == 0:
        return f"same-{A}" if A == B else f"sw-{A}-{B}"
    return f"flags-{flags}"


def read_smc1_sampler(path, b, want_file, case=None):
    """SMC1 mode 3 (smuclk_test --sampler, research/bc250-power-telemetry-reading/amendment-3.md
    B3): the header, the window word, the CSW1 part (its length against its own header's counts,
    then clksw_judge.parse_rep's checks), the records and their windows. A malformed layout raises
    InputError; parse_rep's DataError (S4's record checks: the records wrong, e.g. the sampler
    ended before t_sub + F) is returned as "csw_error" with "csw" None, the rest still read."""
    magic, ver, mode, fid, n, csw, gap_us, word = SMC1_HDR.unpack_from(b, 0)
    if fid not in SAMPLER_FILES.values():
        raise InputError(f"{path}: file {fid}, not 0 freq, 1 query or 2 none")
    if fid != SAMPLER_FILES[want_file]:
        raise InputError(f"{path}: file {fid}, not {want_file} ({SAMPLER_FILES[want_file]})")
    if word & ~WIN_KNOWN:
        raise InputError(f"{path}: window word 0x{word:08x}: reserved bits set (only bits 0-16 are defined)")
    end1, end2, no_reads = word & 0xFF, (word >> 8) & 0xFF, bool(word & WIN_NO_READS)
    if end1 > END_FAILED or end2 > END_FAILED:
        raise InputError(f"{path}: window word 0x{word:08x}: an end code above {END_FAILED}")
    if no_reads != (fid == FILE_NONE):
        raise InputError(f"{path}: file {fid} with the no-reads bit {'set' if no_reads else 'clear'}")
    if no_reads and (n or end1 or end2):
        raise InputError(f"{path}: --no-reads with {n} records or a window end ({end1} / {end2})")
    if not no_reads and not end1:
        raise InputError(f"{path}: reads on but window 1 not run (end 0)")
    if gap_us > GAP_US_MAX:
        raise InputError(f"{path}: gap_us {gap_us}, above {GAP_US_MAX}")
    if n > CAP_STEADY:
        raise InputError(f"{path}: {n} records, above {CAP_STEADY}")
    if len(b) != SMC1_HDR.size + csw + n * SMC1_REC.size:
        raise InputError(f"{path}: {len(b)} bytes, the header says 32 + {csw} (CSW1) + {n} x 32")
    if csw < clksw_judge.HDR_SIZE:
        raise InputError(f"{path}: csw_bytes {csw}, shorter than the CSW1 header ({clksw_judge.HDR_SIZE})")
    cb = b[SMC1_HDR.size:SMC1_HDR.size + csw]
    h = struct.unpack_from(clksw_judge.HDR_FMT, cb, 0)
    A, B, flags, N, waves, E, nb, npl = h[2], h[3], h[4], h[5], h[7], h[9], h[12], h[13]
    t0 = h[21]
    size = (clksw_judge.HDR_SIZE + clksw_judge.BR_SIZE * nb + clksw_judge.POLL_SIZE * npl
            + waves * (clksw_judge.WAVE_HDR + clksw_judge.SAMPLE * N))
    if csw != size:
        raise InputError(f"{path}: csw_bytes {csw}, the CSW1 header's counts give {size}")
    if case is None:
        case = sampler_case(A, B, flags, E)
    if clksw_judge.case_kind(case) is None:
        raise InputError(f"{path}: the CSW1 part is case '{case}', not one clksw_judge knows")
    try:
        rep, csw_error = clksw_judge.parse_rep(cb, case, os.path.basename(path) + " (CSW1 part)"), None
    except clksw_judge.DataError as e:
        rep, csw_error = None, str(e)
    steady = bool(flags & 1)
    if steady and (end2 or end1 == END_PAST):
        raise InputError(f"{path}: a steady (no-write) file with window ends {end1} / {end2} (one window, "
                         f"ended by the cap, the fence or a failed read)")
    if end2 and (end1 not in (END_PAST, END_CAP) or not t0):
        raise InputError(f"{path}: window 2 ended ({end2}) without window 1 ending by its time or cap and a write")
    recs = [SMC1_REC.unpack_from(b, SMC1_HDR.size + csw + i * SMC1_REC.size) for i in range(n)]
    win = [1 if steady or not t0 or r[1] <= t0 else 2 for r in recs]
    for i, r in enumerate(recs):
        if r[2] != fid or r[5] != 0:
            raise InputError(f"{path}: record {i}: file {r[2]}, pad {r[5]} (file {fid}, pad 0 expected)")
        if r[1] < r[0]:
            raise InputError(f"{path}: record {i}: tb {r[1]} before ta {r[0]}")
        if i and win[i] < win[i - 1]:
            raise InputError(f"{path}: record {i}: window 1 after window 2")
        if r[4] != 0 and i != n - 1:
            raise InputError(f"{path}: record {i}: ret {r[4]} not the last record (the stop rule)")
    n1, n2 = win.count(1), win.count(2)
    cap = CAP_STEADY if steady else CAP_SWITCH
    for w, (e, c) in enumerate(((end1, n1), (end2, n2)), 1):
        # a window at its cap ended by the cap, or by a failed last read that was recorded (B2)
        if c > cap or (e == END_CAP and c != cap) or (c == cap and e not in (END_CAP, END_FAILED)):
            raise InputError(f"{path}: window {w}: {c} records with end {e} (the cap is {cap})")
    if n2 and not end2:
        raise InputError(f"{path}: {n2} records in window 2, which did not run")
    if n and recs[-1][4] != 0 and END_FAILED not in (end1, end2):
        raise InputError(f"{path}: the last record's ret {recs[-1][4]} without a window ended by it (4)")
    return {"mode": mode, "file": fid, "n": n, "csw_bytes": csw, "gap_us": gap_us, "window": word,
            "end1": end1, "end2": end2, "no_reads": no_reads, "case": case, "csw": rep,
            "csw_error": csw_error, "t0": t0, "recs": recs, "win": win, "n1": n1, "n2": n2}


# mode 4, smuclk_test --load (research/bc250-power-telemetry-reading/amendment-7.md G8; the layout:
# tests/perf/smc1_compose.h smc1_compose_load())
MODE_LOAD = 4
LOAD_MAGIC = 0x31444C41                  # "ALD1"
LOAD_HEAD = struct.Struct("<4I4Q")       # magic, groups, iters, brackets, t_sub, t_f, c0, c1
LOAD_GROUPS, LOAD_ITERS, LOAD_BRACKETS = 4096, 65536, 16
LOAD_BR = struct.Struct("<4Q")           # S4's bracket: t_a, r_e (the record's r0), m_e (its m0), t_b
LOAD_REC = struct.Struct("<4I4Q4I")      # alu.comp -DARIEL_CLOCK: magic, wg, iters, pad, m0, r0, m1, r1, 4 pads
CLK_MAGIC = 0xC1C70A1C                   # dword 0 of every record (pm_sample.c CLK_MAGIC)
LOAD_CAP = 8192                          # G8: the one window's reads
LOAD_PART = LOAD_HEAD.size + LOAD_BRACKETS * LOAD_BR.size + LOAD_GROUPS * LOAD_REC.size


def load_record_bad(r, wg, iters):
    """One record as alu_test --clock / smuclk_test --load check it: None when right, else why."""
    magic, w, it, pad, m0, r0, m1, r1 = r[:8]
    return ("not written (magic)" if magic != CLK_MAGIC else
            "wrong workgroup" if w != wg else
            "iters not echoed" if it != iters else
            "pad not zero" if pad or any(r[8:]) else
            "m1 <= m0" if m1 <= m0 else
            "r1 <= r0" if r1 <= r0 else None)


def read_smc1_load(path, b, want_file):
    """SMC1 mode 4 (smuclk_test --load, amendment 7 G8): the header (P, the window word), the load
    part (its own header, 16 brackets, 4096 records), the reads. A malformed layout raises
    InputError (magic, version, mode, file, the window word, P, the load part's magic and counts,
    the sizes, the reads' file / pad / order / ret / cap rules as mode 3's). The data checks
    (each record's magic, workgroup, iters, pads, m1 > m0, r1 > r0; c0 and c1 written, c1 > c0;
    each bracket's t_a <= t_b, r_e and m_e not zero) are smuclk_test's own: a file that fails one
    was still written (exit 3), so it is returned with "load_error" the first failure (None when
    all hold), as mode 3's "csw_error"."""
    magic, ver, mode, fid, n, csw, mhz, word = SMC1_HDR.unpack_from(b, 0)
    if fid not in SAMPLER_FILES.values():
        raise InputError(f"{path}: file {fid}, not 0 freq, 1 query or 2 none")
    if fid != SAMPLER_FILES[want_file]:
        raise InputError(f"{path}: file {fid}, not {want_file} ({SAMPLER_FILES[want_file]})")
    if word & ~(WIN_NO_READS | 0xFF):
        raise InputError(f"{path}: window word 0x{word:08x}: bits other than 0-7 and 16 set (mode 4 has one window)")
    end, no_reads = word & 0xFF, bool(word & WIN_NO_READS)
    if no_reads != (fid == FILE_NONE):
        raise InputError(f"{path}: file {fid} with the no-reads bit {'set' if no_reads else 'clear'}")
    if no_reads and (n or end):
        raise InputError(f"{path}: --no-reads with {n} records or a window end ({end})")
    if not no_reads and end not in (END_CAP, END_FENCE, END_FAILED):
        raise InputError(f"{path}: reads on with window end {end} (2 cap, 3 fence or 4 failed)")
    if not 1000 <= mhz <= 2000:
        raise InputError(f"{path}: P {mhz} MHz, not in 1000-2000")
    if n > LOAD_CAP:
        raise InputError(f"{path}: {n} records, above {LOAD_CAP}")
    if csw != LOAD_PART:
        raise InputError(f"{path}: csw_bytes {csw}, not the load part's {LOAD_PART}")
    if len(b) != SMC1_HDR.size + csw + n * SMC1_REC.size:
        raise InputError(f"{path}: {len(b)} bytes, the header says 32 + {csw} (load part) + {n} x 32")
    o = SMC1_HDR.size
    lm, groups, iters, nbr, t_sub, t_f, c0, c1 = LOAD_HEAD.unpack_from(b, o)
    if (lm, groups, iters, nbr) != (LOAD_MAGIC, LOAD_GROUPS, LOAD_ITERS, LOAD_BRACKETS):
        raise InputError(f"{path}: load part magic 0x{lm:08x} groups {groups} iters {iters} brackets {nbr}, not "
                         f"ALD1 / {LOAD_GROUPS} / {LOAD_ITERS} / {LOAD_BRACKETS}")
    o += LOAD_HEAD.size
    br = [LOAD_BR.unpack_from(b, o + i * LOAD_BR.size) for i in range(nbr)]
    o += nbr * LOAD_BR.size
    lrecs = [LOAD_REC.unpack_from(b, o + i * LOAD_REC.size) for i in range(groups)]
    o += groups * LOAD_REC.size
    recs = [SMC1_REC.unpack_from(b, o + i * SMC1_REC.size) for i in range(n)]
    for i, r in enumerate(recs):
        if r[2] != fid or r[5] != 0:
            raise InputError(f"{path}: record {i}: file {r[2]}, pad {r[5]} (file {fid}, pad 0 expected)")
        if r[1] < r[0]:
            raise InputError(f"{path}: record {i}: tb {r[1]} before ta {r[0]}")
        if r[4] != 0 and i != n - 1:
            raise InputError(f"{path}: record {i}: ret {r[4]} not the last record (the stop rule)")
    # the cap ends the window, or a failed last read that was recorded (B2), as mode 3's rule
    if (end == END_CAP and n != LOAD_CAP) or (n == LOAD_CAP and end not in (END_CAP, END_FAILED)):
        raise InputError(f"{path}: {n} records with end {end} (the cap is {LOAD_CAP})")
    if n and recs[-1][4] != 0 and end != END_FAILED:
        raise InputError(f"{path}: the last record's ret {recs[-1][4]} without the window ended by it (4)")
    load_error = None
    if not c0 or not c1 or c1 <= c0:
        load_error = f"timestamps c0 {c0} c1 {c1} not written or not in order"
    for wg, r in enumerate(lrecs):
        why = load_record_bad(r, wg, LOAD_ITERS)
        if why and load_error is None:
            load_error = f"record {wg}: {why}"
    for i, (t_a, r_e, m_e, t_b) in enumerate(br):
        if load_error is None and (t_b < t_a or not r_e or not m_e):
            load_error = f"bracket {i}: t_a {t_a} t_b {t_b} r_e {r_e} m_e {m_e} (t_a <= t_b, r_e and m_e not zero)"
    return {"mode": mode, "file": fid, "n": n, "csw_bytes": csw, "P": mhz, "window": word, "end": end,
            "no_reads": no_reads, "groups": groups, "iters": iters, "t_sub": t_sub, "t_f": t_f, "c0": c0,
            "c1": c1, "brackets": br, "load_recs": lrecs, "recs": recs, "load_error": load_error}


def read_smc1(path, want_file, case=None):
    """An SMC1 file. Mode 2 (--idle): want_file freq or query. Mode 3 (--sampler): want_file freq,
    query or none (--no-reads), case the CSW1 part's S4 case name (default: from its header);
    read_smc1_sampler() has its checks. Mode 4 (--load): want_file freq, query or none;
    read_smc1_load() has its checks (case unused)."""
    with open(path, "rb") as f:
        b = f.read()
    if len(b) < SMC1_HDR.size:
        raise InputError(f"{path}: {len(b)} bytes, shorter than the 32-byte header")
    magic, ver, mode, fid, n, csw, burst, gap = SMC1_HDR.unpack_from(b, 0)
    if (magic, ver, mode) == (SMC1_MAGIC, 1, MODE_SAMPLER):
        return read_smc1_sampler(path, b, want_file, case)
    if (magic, ver, mode) == (SMC1_MAGIC, 1, MODE_LOAD):
        return read_smc1_load(path, b, want_file)
    if (magic, ver, mode, csw) != (SMC1_MAGIC, 1, MODE_IDLE, 0):
        raise InputError(f"{path}: header magic 0x{magic:08x} version {ver} mode {mode} csw_bytes {csw}, "
                         f"not SMC1 / 1 / idle (2) / 0")
    if fid != FILE_IDS[want_file]:
        raise InputError(f"{path}: file {fid}, not {want_file} ({FILE_IDS[want_file]})")
    if len(b) != SMC1_HDR.size + n * SMC1_REC.size:
        raise InputError(f"{path}: {len(b)} bytes, the header says {n} records")
    recs = [SMC1_REC.unpack_from(b, SMC1_HDR.size + i * SMC1_REC.size) for i in range(n)]
    return {"n": n, "burst": burst, "gap_ms": gap, "recs": recs}


def stats(x):
    s = sorted(x)
    return s[0], clk_judge.med(s), s[-1]


def run1(run, out=sys.stdout):
    """Run 1 (section 3): judged, ret 0 at every read and the kernel log clean (the stop rule);
    reported, each read's length tb - ta (min / median / max) per file and part, the raw answers.
    Returns (exit code, list of failed checks)."""
    pr = lambda *a: print(*a, file=out)
    failed = []
    try:
        res = read_results(run)
        for c in [f"rd-idle-{p}" for p in RUN1_POINTS] + list(RUN1_SETS):
            if c not in res:
                raise InputError(f"case {c} not in the run")
    except (InputError, OSError) as e:
        pr(f"INPUT ERROR: {e}")
        return 3, [str(e)]
    pr(f"run 1: {os.path.basename(os.path.normpath(run))}")
    for c in res:
        st, ex = res[c]
        if (st, ex) != ("PASS", "0"):
            failed.append(f"case {c} {st} exit {ex}")
        p = os.path.join(run, "tests", f"{c}.dmesg")
        if not os.path.isfile(p):
            pr(f"  kernel log {c}: none ({st})")
            if st != "SKIP":
                failed.append(f"{c} ({st}) left no kernel log")
            continue
        with open(p, encoding="utf-8", errors="replace") as f:
            lines = [l for l in f.read().splitlines() if l.strip()]
        if c.startswith("set-"):
            ok = len(lines) == SET_LINES and all(l.rstrip().endswith(UNSUPPORTED) for l in lines)
            want = f"exactly {SET_LINES} '{UNSUPPORTED}'"
        else:
            ok, want = not lines, "none"
        pr(f"  kernel log {c}: {len(lines)} line(s) ({'ok' if ok else 'NOT ' + want})")
        if not ok:
            failed.append(f"{c}'s kernel log: {len(lines)} line(s), {want} expected"
                          + (f"; first: {lines[0].strip()}" if lines else ""))
    lens_all = []
    for pt in RUN1_POINTS:
        c = f"rd-idle-{pt}"
        for name in FILE_IDS:
            path = os.path.join(run, "tests", f"{c}-{name}.bin")
            if not os.path.isfile(path):
                pr(f"  {c} {name}: no raw file")
                if res[c][0] != "SKIP":
                    failed.append(f"{c}: no {c}-{name}.bin")
                continue
            try:
                d = read_smc1(path, name)
            except (InputError, OSError) as e:
                pr(f"INPUT ERROR: {e}")
                return 3, [str(e)]
            recs = d["recs"]
            bad = [i for i, r in enumerate(recs) if r[4] != 0 or r[2] != FILE_IDS[name]]
            order = [i for i in range(1, len(recs)) if recs[i][0] < recs[i - 1][1]]
            span = [i for i, r in enumerate(recs) if r[1] <= r[0]]
            if d["n"] != BURST + SPACED or (d["burst"], d["gap_ms"]) != (BURST, GAP_MS):
                failed.append(f"{c} {name}: {d['n']} reads (burst {d['burst']}, gap {d['gap_ms']} ms), "
                              f"not {BURST} + {SPACED} at {GAP_MS} ms")
            if bad:
                failed.append(f"{c} {name}: read {bad[0]} ret {recs[bad[0]][4]} (ret 0 at every read)")
            if order or span:
                failed.append(f"{c} {name}: stamps out of order (read {(order + span)[0]})")
            vals = sorted({r[3] for r in recs})
            for part, rr in (("burst", recs[:d["burst"]]), ("spaced", recs[d["burst"]:])):
                if not rr:
                    continue
                L = [(r[1] - r[0]) / TSC_MHZ for r in rr]
                lens_all += L
                lo, mi, hi = stats(L)
                pr(f"  {c} {name} {part}: {len(rr)} reads, tb - ta min {lo:.2f} / median {mi:.2f} / "
                   f"max {hi:.2f} us")
            pr(f"  {c} {name}: {len(vals)} distinct value(s): "
               + ", ".join(f"0x{v:08x} ({v})" for v in vals[:8]) + (" ..." if len(vals) > 8 else ""))
    if lens_all:
        lo, mi, _ = stats(lens_all)
        pr(f"  reported for section 4 (written there before run 8, not decided here): the shortest read "
           f"{lo:.2f} us against {WINDOW_US:.1f} us ({'below: the ramp cases need the 25 us gap' if lo < WINDOW_US else 'not below'}); "
           f"the median read {mi:.2f} us, with 2 w ({2 * W_MAX_US:.1f} us, S4's largest w) "
           f"{mi + 2 * W_MAX_US:.1f} us against K1's 500 us")
    if failed:
        pr("RUN 1: FAIL (stop rule: no further send until the cause is understood and written)")
        for f in failed:
            pr(f"  - {f}")
        return 1, failed
    pr("RUN 1: every read ret 0, kernel log clean: PASS")
    return 0, []


# ---------------------------------------------------------------- selftest

def write_clk(path, q, spread=0.0, reps=5, waves=4):
    """A clk_test CSV whose repetition medians are q * (1 + spread * k), k = -2 .. 2."""
    lines = [f"# clk_test loops=2000000 groups={waves} waves_per_wg=1 counter_khz=100000 reps={reps}",
             ",".join(clk_judge.CLK_HEADER)]
    for rep in range(reps):
        qq = q * (1 + spread * (rep - reps // 2))
        dr = 4_000_000
        for wg in range(waves):
            m0, r0 = 10**9 + rep * 10**8, 5 * 10**8 + rep * 10**7
            lines.append(f"{rep},{wg},0,{wg % 2},0,0,0,{r0 - 10},{r0 + dr + 10},{m0},{r0},"
                         f"{m0 + round(qq * dr)},{r0 + dr}")
    with open(path, "w", newline="") as f:
        f.write("\n".join(lines) + "\n")


def make_run(d, send="once-freq", line=None, log_extra="", set_lines=SET_LINES, extra_dmesg=None,
             q_post_factor=1.0, statuses=None, blob=None, other_send=None, drop_read=False,
             fail_at=None, drop_files=None):
    """fail_at = (case, exit, its own files written): the runner's shape without --keep-going
    (tools/remote/ariel-run-os.sh): that case FAIL, every later case SKIP with exit '-' and no file."""
    t = os.path.join(d, "tests")
    os.makedirs(t)
    dbg = send not in ("pm-once", CTL_CASE)
    cases = (["dbg-mount"] if dbg else []) + ["set-1000", "pre-clk", send] + \
        ([other_send] if other_send else []) + ["post-clk"] + (["dbg-umount"] if dbg else [])
    statuses = dict(statuses or {})
    gone = set()
    if fail_at:
        k = cases.index(fail_at[0])
        statuses[fail_at[0]] = ("FAIL", fail_at[1])
        for c in cases[k + 1:]:
            statuses[c] = ("SKIP", "-")
            gone.add(c)
        if not fail_at[2]:
            gone.add(fail_at[0])
    if drop_files:
        gone.add(drop_files)
    with open(os.path.join(d, "results.tsv"), "w", newline="") as f:
        for c in cases:
            st, ex = statuses.get(c, ("PASS", "0"))
            f.write(f"{c}\tgfx-ok\t{st}\t{ex}\t1.0\t\t\tcmd\n")
    for c in cases:
        if c in gone:
            continue
        log = ""
        if c in FORMATS:
            content = line if line is not None else f"{FORMATS[c]} 0x000003e8 ret 0"
            log = (f"[read] {len(content) + 1} bytes: '{content}'\n"
                   "[time] ta 100 tb 51330 (TSC), tb - ta 512.30 us\n"
                   f"[value] {FORMATS[c]}: value 0x000003e8 (1000) ret 0\n" + log_extra)
            if drop_read:
                log = "\n".join(l for l in log.splitlines() if not l.startswith("[read]")) + "\n"
        with open(os.path.join(t, f"{c}.log"), "w") as f:
            f.write(log)
        dm = ""
        if c == "set-1000":
            dm = "".join(f"[1.{i:06d}] amdgpu 0000:01:00.0: {UNSUPPORTED}\n" for i in range(set_lines))
        if extra_dmesg and extra_dmesg[0] == c:
            dm += extra_dmesg[1] + "\n"
        with open(os.path.join(t, f"{c}.dmesg"), "w") as f:
            f.write(dm)
    if "pre-clk" not in gone:
        write_clk(os.path.join(t, "pre-clk.csv"), 10.153535, 1e-5)
    if "post-clk" not in gone:
        write_clk(os.path.join(t, "post-clk.csv"), 10.153535 * q_post_factor, 1e-5)
    if send == "pm-once" and send not in gone:
        with open(os.path.join(t, "pm-once.bin"), "wb") as f:
            f.write(blob if blob is not None else pm_metrics_read.synth())


def selftest():
    import io
    cases = [
        # (name, make_run kwargs, expected exit, a word the failure must name or None)
        ("0a good", {}, 0, None),
        ("0b good", {"send": "once-query"}, 0, None),
        ("0c good", {"send": "pm-once"}, 0, None),
        ("ret -5", {"line": "GetGfxFrequency 0x00000000 ret -5"}, 1, "ret -5"),
        ("no answer line", {"line": "nothing"}, 1, "1 malformed"),
        ("the other file's format", {"line": "QueryGfxclk 0x000003e8 ret 0"}, 1, "1 of the other"),
        ("two answers", {"log_extra": "[read] 33 bytes: 'GetGfxFrequency 0x000003e9 ret 0'\n"}, 1, "2 line(s)"),
        ("malformed hex", {"line": "GetGfxFrequency 0x3e8 ret 0"}, 1, "1 malformed"),
        ("trailing junk", {"line": "GetGfxFrequency 0x000003e8 ret 0 x"}, 1, "1 malformed"),
        ("byte count off", {"log_extra": "[read] 99 bytes: 'GetGfxFrequency 0x000003e8 ret 0'\n"}, 1,
         "1 malformed"),
        ("no [read] line", {"line": None, "log_extra": "", "drop_read": True}, 1, "0 line(s)"),
        ("send case failed", {"statuses": {"once-freq": ("FAIL", "7")}}, 1, "once-freq FAIL exit 7"),
        ("SMU hanged", {"extra_dmesg": ("once-freq", "[2.0] amdgpu 0000:01:00.0: amdgpu: SMU is in hanged state")},
         1, "once-freq's kernel log"),
        ("ring timeout in post-clk", {"extra_dmesg": ("post-clk", "[3.0] amdgpu: ring gfx timeout")}, 1,
         "post-clk's kernel log"),
        ("set-1000: 10 lines", {"set_lines": 10}, 1, "set-1000's kernel log"),
        ("set-1000: 8 lines", {"set_lines": 8}, 1, "set-1000's kernel log"),
        ("set-1000: another line", {"set_lines": 8,
                                    "extra_dmesg": ("set-1000", "[1.9] amdgpu: Set sclk failed")}, 1,
         "set-1000's kernel log"),
        ("another case failed", {"statuses": {"dbg-umount": ("FAIL", "1")}}, 1, "dbg-umount FAIL"),
        ("clock moved 0.1 %", {"q_post_factor": 1.001}, 1, "the clock moved"),
        ("clock moved -0.1 %", {"q_post_factor": 0.999}, 1, "the clock moved"),
        ("pm-once short", {"send": "pm-once", "blob": pm_metrics_read.synth()[:200]}, 1, "refused"),
        ("pm-once other chip", {"send": "pm-once", "blob": pm_metrics_read.synth(ip=0x0B000500)}, 1, "refused"),
        # the runner's real failure shape: the later cases SKIP and leave no file (review, 2026-11-28)
        ("runner: ret -5, then SKIP", {"line": "GetGfxFrequency 0x00000000 ret -5",
                                       "fail_at": ("once-freq", "7", True)}, 1, "RUN 0: FAIL"),
        ("runner: ret -5, then SKIP, check 3", {"line": "GetGfxFrequency 0x00000000 ret -5",
                                                "fail_at": ("once-freq", "7", True)}, 1, "3: not evaluable"),
        ("runner: send timed out, no log", {"fail_at": ("once-freq", "124", False)}, 1, "left no log"),
        ("runner: pm-once refused, no blob", {"send": "pm-once", "fail_at": ("pm-once", "4", False)}, 1,
         "left no pm-once.bin"),
        ("runner: post-clk failed, its CSV gone", {"fail_at": ("post-clk", "2", False)}, 1, "3: not evaluable"),
        ("runner: pre-clk failed, the send skipped", {"fail_at": ("pre-clk", "2", True)}, 1, "1: once-freq SKIP"),
        ("a passing case without its log", {"drop_files": "post-clk"}, 3, "post-clk.log: missing"),
        ("two sends in one run", {"other_send": "once-query"}, 3, "2 run-0 cases"),
    ]
    bad = 0
    for name, kw, want, word in cases:
        with tempfile.TemporaryDirectory() as d:
            make_run(d, **kw)
            buf = io.StringIO()
            rc, failed = run0(d, buf)
            text = buf.getvalue()
            ok = rc == want and (word is None or word in text)
            print(f"{'ok' if ok else 'BAD'}: {name}: exit {rc} (expected {want})"
                  + (f", names '{word}'" if word and ok else ""))
            if not ok:
                bad += 1
                print(text)
    # the tolerance's edge: a shift just inside the bound passes, just outside fails (the bound is
    # dev(pre) + dev(post) = 2e-5 + 2e-5 with write_clk's spread 1e-5 over 5 repetitions)
    for f, want in ((1 + 3.9e-5, 0), (1 + 4.1e-5, 1), (1 - 3.9e-5, 0), (1 - 4.1e-5, 1)):
        with tempfile.TemporaryDirectory() as d:
            make_run(d, q_post_factor=f)
            rc, _ = run0(d, io.StringIO())
            ok = rc == want
            print(f"{'ok' if ok else 'BAD'}: tolerance edge, q_post / q_pre = {f:.7f}: exit {rc} (expected {want})")
            bad += not ok
    bad_c, n_c = selftest_ctl()
    bad += bad_c
    print(f"smuclk_judge --selftest (run 0): {len(cases) + 4 + n_c} cases, {bad} bad")
    bad1 = selftest_run1()
    return 1 if bad or bad1 else 0


def selftest_ctl():
    """Amendment 4 C3 / C4: run 0x's controls and the amended check 3. write_clk's spread 1e-5
    gives dev 2e-5 per sensor, so tol = 4e-5; one control moved by 1e-4 gives E = 6e-5.
    Returns (bad, cases)."""
    import io
    bad = n = 0

    def ctls(root, k=N_CTL, moved=1 + 1e-4, **kw_last):
        ds = []
        for i in range(k):
            d = os.path.join(root, f"ctl{i}")
            os.makedirs(d)
            make_run(d, send=CTL_CASE, q_post_factor=moved if i == 0 else 1.0,
                     **(kw_last if i == k - 1 else {}))
            ds.append(d)
        return ds

    def check(name, got, want, text):
        nonlocal bad, n
        n += 1
        ok = got == want
        print(f"{'ok' if ok else 'BAD'}: {name}: exit {got} (expected {want})")
        if not ok:
            bad += 1
            print(text)

    with tempfile.TemporaryDirectory() as root:
        ds = ctls(root)
        buf = io.StringIO()
        rc, E = run0_ctl(ds, buf)
        check("controls: ten clean runs", rc, 0, buf.getvalue())
        n += 1
        if E is None or abs(E - 6e-5) > 1e-7:
            bad += 1
            print(f"BAD: controls: E {E}, expected 6.00e-05")
        else:
            print(f"ok: controls: E {E:.2e} (expected 6.00e-05)")
        for f, want in ((1 + 9.9e-5, 0), (1 + 1.01e-4, 1), (1 - 9.9e-5, 0), (1 - 1.01e-4, 1), (1.001, 1)):
            with tempfile.TemporaryDirectory() as d:
                make_run(d, send="once-query", q_post_factor=f)
                buf = io.StringIO()
                rc, _ = run0(d, buf, ctl=ds)
                check(f"C4 edge with E 6e-5, q_post / q_pre = {f:.7f}", rc, want, buf.getvalue())
                if want == 0:       # the amendment's control: section 3's bound alone fails it
                    rc0, _ = run0(d, io.StringIO())
                    check(f"section 3's bound at {f:.7f} (no --ctl)", rc0, 1, "")
        buf = io.StringIO()
        rc, _ = run0_ctl(ds[:-1], buf)
        check("controls: nine runs", rc, 1, buf.getvalue())
        extra = os.path.join(root, "ctl-extra")
        os.makedirs(extra)
        make_run(extra, send=CTL_CASE)
        buf = io.StringIO()
        rc, _ = run0_ctl(ds + [extra], buf)
        check("controls: eleven runs (none added after a send)", rc, 1, buf.getvalue())
        buf = io.StringIO()
        rc, _ = run0_ctl(ds[:-1] + [ds[0]], buf)
        check("controls: a run named twice", rc, 1, buf.getvalue())
    for name, kw in (("a kernel line in ctl-wait", {"extra_dmesg": (CTL_CASE, "[2.0] amdgpu: ring gfx timeout")}),
                     ("set-1000: 8 lines", {"set_lines": 8}),
                     ("a failed case", {"statuses": {CTL_CASE: ("FAIL", "1")}}),
                     ("a send case in a control", {"other_send": "once-freq"}),
                     ("post-clk's CSV missing", {"drop_files": "post-clk"})):
        with tempfile.TemporaryDirectory() as root:
            ds = ctls(root, **kw)
            buf = io.StringIO()
            rc, _ = run0_ctl(ds, buf)
            check(f"controls refused: {name}", rc, 1, buf.getvalue())
            with tempfile.TemporaryDirectory() as d:
                make_run(d, send="once-query")
                buf = io.StringIO()
                rc, _ = run0(d, buf, ctl=ds)
                check(f"run 0 with refused controls ({name})", rc, 1, buf.getvalue())
    with tempfile.TemporaryDirectory() as root:
        ds = ctls(root, moved=1 + 1.05e-3)
        buf = io.StringIO()
        rc, E = run0_ctl(ds, buf)
        check("controls: E >= 1e-3, not judgeable", rc, 1, buf.getvalue())
        with tempfile.TemporaryDirectory() as d:
            make_run(d, send="once-query")
            buf = io.StringIO()
            rc, _ = run0(d, buf, ctl=ds)
            check("run 0 with E >= 1e-3", rc, 1, buf.getvalue())
    return bad, n


def make_run1(d, ret_at=None, set_lines=SET_LINES, extra_dmesg=None, n_spaced=SPACED, truncate=False,
              swap_stamps=False, read_us=50.0, fail_at=None):
    """A synthetic run 1: the plan's six cases, two SMC1 files per rd-idle case. fail_at = a case
    that FAILs, every later case SKIP with no file (the runner's shape)."""
    t = os.path.join(d, "tests")
    os.makedirs(t)
    cases = ["dbg-mount", "rd-idle-1000", "set-2000", "rd-idle-2000", "set-1000", "dbg-umount"]
    gone, st = set(), {}
    if fail_at:
        k = cases.index(fail_at)
        st[fail_at] = ("FAIL", "7")
        for c in cases[k + 1:]:
            st[c] = ("SKIP", "-")
            gone.add(c)
    with open(os.path.join(d, "results.tsv"), "w", newline="") as f:
        for c in cases:
            s, e = st.get(c, ("PASS", "0"))
            f.write(f"{c}\tgfx-ok\t{s}\t{e}\t1.0\t\t\tcmd\n")
    for c in cases:
        if c in gone:
            continue
        open(os.path.join(t, f"{c}.log"), "w").close()
        dm = "".join(f"[1.{i:06d}] amdgpu 0000:01:00.0: {UNSUPPORTED}\n" for i in range(set_lines)) \
            if c.startswith("set-") else ""
        if extra_dmesg and extra_dmesg[0] == c:
            dm += extra_dmesg[1] + "\n"
        with open(os.path.join(t, f"{c}.dmesg"), "w") as f:
            f.write(dm)
        if not c.startswith("rd-idle-"):
            continue
        for name, fid in FILE_IDS.items():
            ta, recs = 10**9, []
            n = BURST + n_spaced
            for i in range(n):
                if ret_at is not None and i > ret_at:
                    break
                tb = ta + int(read_us * TSC_MHZ)
                ret = -5 if i == ret_at else 0
                a, b = (tb, ta) if swap_stamps and i == 3 else (ta, tb)
                recs.append(SMC1_REC.pack(a, b, fid, 2000 if c.endswith("2000") else 1000, ret, 0))
                ta = tb + (int(GAP_MS * 1000 * TSC_MHZ) if i >= BURST else 1)
            blob = SMC1_HDR.pack(SMC1_MAGIC, 1, MODE_IDLE, fid, len(recs), 0, BURST, GAP_MS) + b"".join(recs)
            if truncate:
                blob = blob[:-5]
            with open(os.path.join(t, f"{c}-{name}.bin"), "wb") as f:
                f.write(blob)


def selftest_run1():
    import io
    cases = [
        ("run 1 good", {}, 0, "PASS"),
        ("run 1: ret -5 at read 10 (the program stops there)", {"ret_at": 10}, 1, "read 10 ret -5"),
        ("run 1: set-2000 with 10 lines", {"set_lines": 10}, 1, "set-2000's kernel log"),
        ("run 1: an SMU line in rd-idle-1000", {"extra_dmesg": ("rd-idle-1000", "[2.0] amdgpu: SMU is in hanged state")},
         1, "rd-idle-1000's kernel log"),
        ("run 1: 63 spaced reads", {"n_spaced": 63}, 1, "319 reads"),
        ("run 1: stamps out of order", {"swap_stamps": True}, 1, "out of order"),
        ("run 1: a truncated file", {"truncate": True}, 3, "INPUT ERROR"),
        ("run 1: rd-idle-2000 failed, the rest SKIP", {"fail_at": "rd-idle-2000", "ret_at": 3}, 1, "set-1000 SKIP"),
        ("run 1: reads of 20 us reported below the window", {"read_us": 20.0}, 0, "below: the ramp cases need"),
        ("run 1: reads of 50 us reported not below", {}, 0, "not below"),
    ]
    bad = 0
    for name, kw, want, word in cases:
        with tempfile.TemporaryDirectory() as d:
            make_run1(d, **kw)
            buf = io.StringIO()
            rc, _ = run1(d, buf)
            text = buf.getvalue()
            ok = rc == want and word in text
            print(f"{'ok' if ok else 'BAD'}: {name}: exit {rc} (expected {want}), names '{word}'")
            if not ok:
                bad += 1
                print(text)
    print(f"smuclk_judge --selftest (run 1): {len(cases)} cases, {bad} bad")
    return bad


def main(argv):
    if argv == ["--selftest"]:
        return selftest()
    if len(argv) == 2 and argv[0] == "--run0":
        return run0(argv[1])[0]
    if len(argv) >= 3 and argv[0] == "--run0" and argv[2] == "--ctl":
        return run0(argv[1], ctl=argv[3:])[0]
    if len(argv) >= 2 and argv[0] == "--run0-ctl":
        return run0_ctl(argv[1:])[0]
    if len(argv) == 2 and argv[0] == "--run1":
        return run1(argv[1])[0]
    print(__doc__.split("\n\n")[0], file=sys.stderr)
    print("usage: smuclk_judge.py --run0 RUN_DIR [--ctl CTL_DIR ...] | --run0-ctl CTL_DIR ... | "
          "--run1 RUN_DIR | --selftest", file=sys.stderr)
    return 3


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
