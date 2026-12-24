#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S7: the characterization's data checks and judged checks, on the PC.

    char_judge.py RUN_DIR [RUN_DIR ...] [--observe RUN_DIR ...] [--branch A|B] [--states-file FILE]
                  [--out TABLE.json]
                                    sections 7 and 8 on fetched runs (captures/<run>); the point
                                    table for char_fit.py ("ariel-charfit-2") with --out; each
                                    --observe RUN_DIR is a run of amendment 2's plan seen before
                                    amendment 3 (run 1-B, captures/20261130-170008-perf-char): read
                                    with that plan's cases, reported as an observation, never judged
                                    and never in the table
    char_judge.py --states RUN_0C_DIR [--write FILE]
                                    run 0c's heat curve: T_idle, T_max, dT, T_cold, T_hot (4.4 A);
                                    --write puts them in the env file the plan's cases source
    char_judge.py --plan            prints tests/plans/perf-char.tests (the plan is generated here,
                                    so the judge and the plan name the same cases)
    char_judge.py --plan-check PLAN exit 0 only if PLAN is --plan's text, byte for byte
    char_judge.py --vcount-write TABLE  /  --vcount-check TABLE
                                    V(i) of each clocked kernel counted from its disassembly
                                    (llvm-mc, the build container); --vcount-check recounts and
                                    compares (make check)
    char_judge.py --selftest        synthetic worlds: every class, each control failing alone, the
                                    data checks, the readers on written files, the V count

The design is research/bc250-power-characterization.md (approved 2026-11-29): sections 4.2.1, 5,
6, 7, 8 and 11. char_fit.py (S8) reads the table this writes; Q1's T-check is char_fit.t_check(),
imported, not reimplemented.

THE INPUTS (each RUN_DIR: results.tsv, tests/<case>.dmesg and the case's files; every case name
must be one of --plan's):
  <case>.pms  pm_sample's PMS1 (pm_sample.c header): versions 1 and 2; --load (mode 5: per
              repetition a bracket, the pair sequences, the kind-7 dispatch, with --counters a
              kind-9 record, a bracket), --pairs (mode 2), --soak (6), --wait-temp (7), --record (8).
              The load's iters is read from every kind-7 record's dword 2 (the kernel's echo; the
              header has no field for it), its grid from the kind-7 length (16 + 64 groups).
  <case>.pcs  pc_sample's PCS1 (pc_sample.c header): the 96-byte header, V descriptors, samples.
  <case>.rec.csv  alu_test --clock-csv (clkload_judge.read_rec); <case>.csv clk_test's (clk_judge
              read_clk) or overdraw's frame CSV (frame,cpu_begin_ns,...,gpu_begin_ns,gpu_end_ns,...).
  <case>.fd0 / .fd1  char_fdinfo.sh's snapshots before and after the case (char_case.sh).
The counters are named by (block, select) from the descriptors (pc_regs.h; navi10_enum.h) and
summed over SEs and GL2C instances. Every CP time (cp_s, cp_e, c0, c1) and every s_memrealtime (r0,
r1) is read on one time line (section 1: s_memrealtime is the CP's counter or locked to it).

THE BRANCH (4.2.1): from pc-load-2000: A if every repetition has at least 3 samples whose cp_s and
cp_e both lie inside its [min r1, max r0], else B. --branch overrides it only when run 0b is not
among the inputs; runs 1-4 must be the branch's variant (the plan holds both: <n>-A, <n>-B).

Amendment 1 (research/bc250-power-characterization/amendment-1.md) rules where the design's text
is ambiguous; its items are cited as A1-A20 / B1-B20. Amendment 3 (amendment-3.md, after runs 0b, 0c
and 1-B) is cited as D1-D4: K-b' and its control (run 0b'), the cold-only matrix with the die
temperature a covariate and one soaked description point, P1 the mean, L3's tail in its tolerance.

WORKLOADS (runs 5, 6): q_L, dev_q_L and W_q from the refs before and after the case (A17).

DATA CHECKS (section 7; a fail is FAIL for the point, before any class):
  7.1 pm_judge's load_check() (imported): records, brackets with the fitted rate, at least one pair
      under load per repetition, the clock point nearest P; the record checks here (magic, the
      workgroup, iters as the case states, pads, m1 > m0, r1 > r0) for any grid and iters;
  7.2 every sample's cp_s after the previous sample's, every counter value non-decreasing per
      descriptor, the SE / GL2C counts and V the same in every file; branch A: at least one sample
      window (two consecutive samples, both inside) in each repetition's [min r1, max r0], or in
      overdraw's frames 10 .. F-10; branch B: every in-IB copy written (no 0x6A6A6A6A6A6A6A6A),
      N_8192 > N_4096 for every counter not 0 at both grids, Y_8192 > Y_4096, the launch (min r1 -
      c0) and the tail (c1 - max r0) equal at 4096 and 8192 within the sum of their dev;
      no other GPU client: the fdinfo snapshots (char_fdinfo.sh) before and after; a process not
      readable leaves it NOT PROVEN, an engine time that moved (or a client that appeared with a
      time) is ANOTHER CLIENT, a client gone by the second snapshot is NOT PROVEN; either way the
      point's counters are not judged ("not judged: ..."). A missing drm-engine-* key reads 0.
      Run 6 (amendment 1 B2): the launcher's process (comm ariel_launcher) is the case's named
      workload client: one process, the same pid in both snapshots, its engine time moved; any
      other client is judged as in every case. Runs 0a-5 start with a case that refuses a boot
      with the launcher (the safe mode), run 6 with one that refuses a boot without it.
  7.3 (amendment 3 D2: cold only) the point's wait case (rN-wait-L, rN-wait-off, r4-wait-L) passed
      and its last read at or below T_cold, else "not judged: 7.3 ..."; the point's median
      GfxTemperature over the pairs under load is recorded as a covariate, not judged; the soaked
      description point (L1 2000 after run 2's 600 s soak) needs its soak case passed;
  7.4 ThrottlerStatus reported (the largest value), not judged;
  7.5 amendment 1 B1, rank-based: every series whose dev is a tolerance of sections 8-9 (q_L, q_H,
      P1 per repetition (the mean of its pairs, D3), the COUNT rate (A) or N_COUNT and Y per dispatch
      (B), q_H and P1 at each grid (B), P1 over the pairs of L0 / L4, the workloads' two refs; not the
      soaked description point) fails only if every element
      whose |deviation| from the median of the n is at least the m-th largest lies in the second
      half; m the smallest with C(n - n // 2, m) / C(n, m) <= 0.05 / nb_series(branch), so the
      chance of any false FAIL over the matrix is at most 0.05 on exchangeable noise;
  7.6 a case's exit 8 or 9 (48 or 49 from the beside pm_sample): "not judged" for its point; any
      other non-zero exit: FAIL;
  the kernel log (section 6): set-* exactly 9 lines ending "amdgpu: Unsupported clock type", every
      other case none; anything else is a STOP (exit 1) and FAILs that case's point.

JUDGED (section 8): K-a, K-b (tolerance 0, n in {1, 2} one for every case; run 0b, on record), K-b'
(amendment 3 D1, run 0b': the in-IB slope exact, its control and the mechanism), K-c, K-d (reported),
H-cnt (8.3, both branches); Q1 reported through char_fit.q1_report (D2: no hot state, nothing judged).
K-c' (amendment 3 section 7, run 0b': in-IB REQ of the memory kernel at three byte points).
Rejected counters: K-a failing rejects COUNT and GUI_ACTIVE; REQ is rejected when K-c' fails, or
when K-c fails and K-c' does not pass; INSTS_VALU and INSTS_LDS are rejected when K-b' fails, or when
K-b fails and K-b' does not pass (D1); COUNT rejected forces NOT A CLOCK.

P1 (amendment 3 D3): a point's P1 is the mean of Current.Power[1] over its pairs under load (both
grids pooled under B); dev_P1 is S3's dev of the repetitions' means (L0 / L4: of the pairs). A
workload window's P1 is the mean of its pairs. L3 (D4): 7.2 B's launch must match; the measured
|tail(8192) - tail(4096)| / (Y_8192 - Y_4096) (medians) is added to tol_s of every counter instead of
the tail's FAIL.

Exit: 0 judged (any class); 1 a STOP or a data check FAIL somewhere (the table is still written);
3 an input error (a file missing for a case that passed, a malformed file, an unknown case).
"""
import csv
import hashlib
import io
import json
import math
import os
import re
import statistics
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
import pm_judge as pj           # noqa: E402  (bracket, window and clock-point code; pair decoding)
import pm_metrics_read as pmr   # noqa: E402
import clk_judge as cj          # noqa: E402  (clk_test's CSV, q per repetition)
import clkload_judge as clj     # noqa: E402  (alu_test --clock-csv)
import char_fit as cf           # noqa: E402  (the table's format; t_check)
import smuclk_judge as sj       # noqa: E402  (results.tsv)

PLAN = "perf-char"
F_RT = 100                          # 4.6 / 9.1: f = f_rt q, nominal MHz
PCS_MAGIC, PCS_HDR, PCS_DESC, PCS_HEAD = 0x31534350, 96, 16, 40       # pc_sample.c
PMS_MAGIC = 0x31534D50
K_PM, K_LOAD, K_BRACKET, K_PC = 0, 7, 8, 9
MARK64 = 0x6A6A6A6A6A6A6A6A          # pc_sample.c / pm_sample.c: a copy not written
REC = 64                            # S3b's record
CLK_MAGIC = 0xC1C70A1C
# (block, select) -> name: pc_regs.h pc_grbm_events / pc_sq_events / pc_gl2c_events (navi10_enum.h)
CNAME = {(0, 0x0): "COUNT", (0, 0x2): "GUI_ACTIVE",
         (1, 0x3): "BUSY_CYCLES", (1, 0x4): "WAVES", (1, 0x40): "INSTS_VALU", (1, 0x3C): "INSTS_SALU",
         (1, 0x3D): "INSTS_SMEM", (1, 0x3B): "INSTS_LDS", (1, 0x44): "INSTS_TEX", (1, 0x38): "INSTS_EXP",
         (2, 0x2): "BUSY", (2, 0x3): "REQ", (2, 0x22): "HIT", (2, 0x23): "MISS"}
TC = cf.COUNTERS                    # the table's counters
SENSOR = ("L1", "L2", "L3")
BLOB = {"L1": "alu_aco_clock", "L2": "lds_aco_clock", "L3": "mem_aco_clock"}
OFFSET_K = cf.OFFSET_K              # 8.2: 1003, 1504, 1995
SET_LINES = 9
UNSUPPORTED = "amdgpu: Unsupported clock type"
# Amendment 2: the image's kernel has CONFIG_DEBUG_STACK_USAGE=y (its .config, line 5301), so
# kernel/exit.c:868 check_stack_usage() prints, at a process's exit, "<comm> (<pid>) used greatest
# stack depth: <n> bytes left" whenever that exit is a new low-water mark of free kernel stack since
# boot. It is not a GPU or SMU line: it is set aside as a note, never a STOP. Exactly this form only
# (<comm> at most 15 characters: TASK_COMM_LEN 16 with its NUL).
STACK_DEPTH = re.compile(r"^(\[\s*[0-9.]+\] )?.{1,15} \(\d+\) used greatest stack depth: \d+ bytes left$")
# Amendment 4: drivers/gpu/drm/amd/display/modules/hdcp/hdcp_psp.c:131 / :178 (DRM_INFO, 6.18.62)
# prints this line when mod_hdcp_add_display() re-adds the display path (a monitor hotplug, wake or
# input switch: the author switched the shared monitor during run 6's r6-set-2000). A display event,
# not a GPU or SMU line: a note, never a STOP. Exactly this form only.
DTM_TOPOLOGY = re.compile(r"^(\[\s*[0-9.]+\] )?\[drm\] Failed to add display topology, DTM TA is not initialized\.$")
NOT_JUDGED_EXITS = {8, 9, 48, 49}   # 7.6: pm_sample's state cap / cutoff, and the beside pairs'
L4_CUTOFF_EXIT = 7                  # 7.6: overdraw's 85 C cutoff (telemetry.h TELE_EXIT_THERMAL); an L4
                                    # case only: pm_sample's 7 is a failed mid read, a FAIL
VCOUNT = os.path.join(HERE, "char_vcount.json")
STATES_ENV = os.path.join(HERE, "char_states.env")
LAST_S = 60                         # 4.4: the last 60 s of a plateau
WL_RUN = {"titleD": 5, "launcher": 6}
WL_FIT_NS = 50e6                    # amendment 1 B19: half the workloads' pair gap (--gap-ms 100)
# amendment 1 B2: the system launcher's process, PID 1's child (os/init/init.c L_PROG
# "./shell/ariel_launcher", argv[0] "ariel_launcher"); its pid in /run/ariel/launcher.pid
LAUNCHER_COMM = "ariel_launcher"


class InputError(Exception):
    pass


def med(x):
    return statistics.median(x)


def dev(x):
    """S3's dev: the largest relative deviation from the median (0 for all zeros)."""
    m = med(x)
    if m == 0:
        return 0.0 if all(v == 0 for v in x) else float("inf")
    return max(abs(v / m - 1) for v in x)


NB_FAMILY = 0.05                    # amendment 1 B1: P(any false 7.5 FAIL) over one branch's matrix


def nb_series(br):
    """Amendment 1 B1's family, recounted by amendment 3 D2 (cold only): the most series 7.5 judges in
    one branch's matrix. Sensor rows: 9 matrix (L1-L3 x 3 clocks, cold), 3 offsets, 2 repeats; per
    row A: q_L, q_H, P1, the COUNT rate; B: q_L, q_H and P1 at each grid, N_COUNT at each grid, Y at
    each grid. L0 / L4: 6 rows, q_L and P1 over the pairs. Workloads: 4 rows, the two refs' q_L. The
    soaked description point is not judged by 7.5 (no tolerance of sections 8-9 is its dev)."""
    return 14 * (4 if br == "A" else 9) + 6 * 2 + 4 * 2


def nb_m(n, alpha):
    """The smallest m whose chance C(n2, m) / C(n, m) (n2 = n - n // 2, the second half) is at most
    alpha: (m, chance), or (None, None) when even m = n2 is above alpha."""
    n2 = n - n // 2
    for m in range(1, n2 + 1):
        p = math.comb(n2, m) / math.comb(n, m)
        if p <= alpha:
            return m, p
    return None, None


def noise_rule(x, alpha):
    """7.5 as amendment 1 B1: the series fails only if every element whose |deviation| from the
    median of all n is at least the m-th largest lies in the second half (indices n // 2 .. n - 1),
    m = nb_m(n, alpha). Under exchangeable noise the chance of a failure is at most
    C(n2, m) / C(n, m) (exactly that with no ties). (ok, m, chance); ok None: n too small."""
    m, p = nb_m(len(x), alpha)
    if m is None:
        return None, None, None
    return noise_rule_m(x, m), m, p


def noise_rule_m(x, m):
    c = med(x)
    a = [abs(v - c) for v in x]
    th = sorted(a, reverse=True)[m - 1]
    return not all(i >= len(x) // 2 for i, v in enumerate(a) if v >= th)


def nb_judge(rep, pid, ser, alpha):
    """7.5 on a row's series: the first failure's text, or None. Every series judged is counted in
    rep['nb'] (the selftest checks the count against nb_series)."""
    for nm, x in ser.items():
        ok, m, p = noise_rule(x, alpha)
        rep.setdefault("nb", []).append((pid, nm, ok))
        if ok is None:
            rep["notes"].append(f"{pid}: 7.5 {nm}: {len(x)} values, too few for the rule at {alpha:.2g} (not judged)")
        elif not ok:
            n = len(x)
            return (f"7.5: {nm}: the {m} largest deviations from the median all in repetitions {n // 2}-{n - 1} "
                    f"(chance {p:.2g} on exchangeable noise)")
    return None


# ================================================================ the plan (section 6)
SETC = ("ARIEL_GPU_CEIL=2000 sh os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/"
        "gpu-clock-set tests/perf/clk_pairs/{}.pair")
# amendment 1 B2: the boot's mode, read where PID 1 and the bring-up leave it (os/init/init.c L_NONE,
# L_PID; os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/bringup)
SAFE = "[ -f /run/ariel/no-launcher ] && ! grep -qsx ariel_launcher /proc/[0-9]*/comm"
LAUNCHER_ON = '[ ! -f /run/ariel/no-launcher ] && kill -0 "$(cat /run/ariel/launcher.pid)"'
# sourced by a path with a slash, not ./: POSIX `.` reads such a path as it is (no PATH search),
# and ariel.py's os_build_targets would take ./tests/perf/char_states.env for a program to build
TEMPS = "[ -f tests/perf/char_states.env ] && . tests/perf/char_states.env && "
SS = 120                            # the sampler's cap (s) beside a load or a ref; char_case stops it


def o(name, ext):
    return f'"$ARIEL_TESTS_DIR/{name}.{ext}"'


# what char_case.sh runs, named on the case's command line: ArielOS builds and ships only what a
# case names (tools/ariel.py os_build_targets / os_data_files; tests/perf/char_deploy.py checks it)
CASE_HELPERS = "tests/perf/char_fdinfo.sh ./tests/perf/pc_sample ./tests/perf/pm_sample"


def wrap(name, secs, cmd, extra=""):
    return f"sh tests/perf/char_case.sh {CASE_HELPERS} {name} {secs}{extra} -- {cmd}"


def pmload(name, P, blob, groups=4096, iters=None, counters=False, cb=False):
    c = f"./tests/perf/pm_sample --load {P} --reps 20 --gap-ms 10 --blob tests/perf/{blob}.asb"
    if groups != 4096:
        c += f" --groups {groups}"
    if iters:
        c += f" --iters {iters}"
    if counters:
        c += " --counters"
    if cb:
        c += " --count-brackets"
    return c + f" --out {o(name, 'pms')}"


def refcmd(name):
    return (f"./tests/perf/clk_test --blob tests/perf/clk_w1.asb --groups 96 --loops 2000000 --reps 20 "
            f"--csv {o(name, 'csv')}")


def alucmd(name, it):
    return (f"./tests/perf/alu_test --blob tests/perf/alu_aco_clock.asb --arith split --clock --groups 4096 "
            f"--iters {it} --reps 20 --clock-csv {o(name, 'rec.csv')}")


def model(legacy=False):
    """The plan's cases, in file order: [(name, mode, timeout, command, question, role)], and the
    runs: {run id: [case, ...]} in their stated order. role["runs"] lists the runs a case is in.
    legacy: amendment 2's plan (runs 1-3 cold and hot, no run 0b', no wait before the offset, no
    soaked point), the plan run 1-B ran under (read only with --observe)."""
    cases, idx, runs = [], {}, {}

    def add(name, mode, tmo, cmd, rs, q="", **role):
        if isinstance(rs, str):
            rs = (rs,)
        if name in idx:
            raise ValueError(f"case {name} twice")
        role["runs"] = tuple(rs)
        idx[name] = len(cases)
        cases.append((name, mode, tmo, cmd, q, role))
        for r in rs:
            runs.setdefault(r, []).append(name)

    def setc(name, P, rs):
        add(name, "gfx-ok", 30, SETC.format(P), rs, kind="set", P=P)

    def safe(name, rs):
        # amendment 1 B2: runs 0a-5 in ArielOS's safe mode (ARIEL/no-launcher: the launcher draws
        # every frame on the GPU, another client in every case); exit 1 before anything else runs
        add(name, "gfx-ok", 10, SAFE, rs, kind="pre")

    # ---- run 0a: the first counter write, GRBM only, GPU idle (author present)
    safe("0a-safe", "0a")
    setc("0a-set-1000", 1000, "0a")
    add("pc-once-grbm", "gfx-ok", 30, wrap("pc-once-grbm", 0,
        f"./tests/perf/pc_sample --once --out {o('pc-once-grbm', 'pcs')}"), "0a", kind="once")
    add("0a-post-clk", "gfx-ok", 60, "./tests/perf/clk_test --blob tests/perf/clk_w1.asb --groups 96 "
        "--loops 2000000 --reps 5 --csv " + o("0a-post-clk", "csv"), "0a", kind="light")
    # ---- run 0b: the branch, K-a .. K-d (author present)
    safe("0b-safe", "0b")
    setc("0b-set-1000", 1000, "0b")
    add("pc-idle", "gfx-ok", 30, wrap("pc-idle", 0,
        f"./tests/perf/pc_sample --period-ms 10 --seconds 2 --out {o('pc-idle', 'pcs')}"), "0b", kind="idle")

    def alu(P, it, noclk=False):
        n = f"pc-alu-{it}-noclk" if noclk else f"pc-alu-{it}-{P}"
        add(n, "gfx-ok", 180, wrap(n, SS, alucmd(n, it), " --noclk" if noclk else ""), "0b",
            kind="alu", P=P, iters=it, noclk=noclk)

    def ld(n, P, inst, blob="alu_aco_clock", groups=4096, iters=65536, tag=None, rs="0b", point=None,
           br=None, tmo=180, cb=False):
        if inst == "pc":
            cmd = wrap(n, SS, pmload(n, P, blob, groups, iters if iters != 65536 else None))
        else:
            cmd = wrap(n, 0, pmload(n, P, blob, groups, iters if iters != 65536 else None, inst == "ib", cb))
        add(n, "gfx-ok", tmo, cmd, rs, kind="load", P=P, inst=inst, blob=blob, groups=groups,
            iters=iters, tag=tag, point=point, br=br, cb=cb)

    alu(1000, 4096)
    alu(1000, 8192)
    alu(1000, 4096, noclk=True)
    ld("pc-mem-1x", 1000, "pc", "mem_aco_clock", tag="kc1")
    ld("pc-mem-2x", 1000, "pc", "mem_aco_clock", iters=131072, tag="kc2", tmo=240)
    for P in (1000, 2000):
        if P == 2000:
            setc("0b-set-2000", 2000, "0b")
            alu(2000, 4096)
            alu(2000, 8192)
        ld(f"pc-load-{P}", P, "pc", tag="ka")
        ld(f"ib-load-{P}-g4096", P, "ib", tag="ka")
        ld(f"ib-load-{P}-g8192", P, "ib", groups=8192, tag="ka")
        ld(f"pm-load-{P}", P, "none", tag="cost")
    setc("0b-set-1000-end", 1000, "0b")
    if not legacy:
        # ---- run 0b' (amendment 3 D1): K-b' on the in-IB slope at 1000, both grids; its control,
        # the brackets counted in their own window (--count-brackets); the idle window K-b's must
        # not move needs (the sampler, as pc-idle); safe mode; 1000 MHz throughout
        safe("0b2-safe", "0b'")
        setc("0b2-set-1000", 1000, "0b'")
        add("0b2-pc-idle", "gfx-ok", 30, wrap("0b2-pc-idle", 0, "./tests/perf/pc_sample --period-ms 10 --seconds 2 "
            f"--out {o('0b2-pc-idle', 'pcs')}"), "0b'", kind="idle")
        for cb in (False, True):
            for g in (4096, 8192):
                ld(f"kb-1000-g{g}" + ("-cb" if cb else ""), 1000, "ib", groups=g, tag="kb2", rs="0b'", cb=cb)
        # K-c' (amendment 3 section 7, decided 2026-11-30): the memory kernel in-IB at three byte
        # points on one grid
        for it in KC2_ITERS:
            ld(f"kc-1000-i{it}", 1000, "ib", "mem_aco_clock", iters=it, tag="kc2p", rs="0b'",
               tmo=240 if it == 131072 else 180)
    # ---- run 0c: the heat curve, no counters
    safe("0c-safe", "0c")
    setc("0c-set-2000", 2000, "0c")
    add("idle-120s", "gfx-ok", 180, f"./tests/perf/pm_sample --record 120 --out {o('idle-120s', 'pms')}",
        "0c", kind="record")
    add("soak-2000-600s", "gfx-ok", 660, "./tests/perf/pm_sample --soak 2000 --seconds 600 --blob "
        f"tests/perf/alu_aco_clock.asb --out {o('soak-2000-600s', 'pms')}", "0c", kind="soak")
    add("cool-600s", "gfx-ok", 660, f"./tests/perf/pm_sample --record 600 --out {o('cool-600s', 'pms')}",
        "0c", kind="record")
    setc("0c-set-1000", 1000, "0c")

    # ---- runs 1, 2, 3 (P = 1000, 2000, 1500) and 4 (1000b), each in its branch A and B variant
    def block(n, P, L, st, key, reqP=None, off=False, ref_after=False):
        A, B, both = f"{n}-A", f"{n}-B", (f"{n}-A", f"{n}-B")
        reqP = reqP or P
        tag = "off" if off else st
        for br, rs in (("A", A), ("B", B)):
            rn = f"r{n}-ref-{L}-{tag}-{br}"

            def ref():
                add(rn, "gfx-ok", 180, wrap(rn, SS if br == "A" else 0, refcmd(rn)), rs, kind="ref",
                    P=reqP, point=key, br=br, run=n, state=st if not off else "off")
            if not ref_after:
                ref()
            if L in SENSOR:
                if br == "A":
                    ld(f"r{n}-{L}-{tag}-A", reqP, "pc", BLOB[L], rs=rs, point=key, br="A")
                else:
                    for g in (4096, 8192):
                        ld(f"r{n}-{L}-{tag}-g{g}", reqP, "ib", BLOB[L], groups=g, rs=rs, point=key, br="B")
            if ref_after:
                ref()
        if L == "L4":
            nm = f"r{n}-L4-{tag}"
            add(nm, "gfx-ok", 180, wrap(nm, SS, "./tests/perf/overdraw --mode max --layers 64 --frames 600 "
                "--vs tests/perf/tri_vs.asb --ps tests/perf/tri_fs.asb "
                f"--csv {o(nm, 'csv')}", " --pairs 20 50 1"), both, kind="L4", P=P, point=key)
        elif L == "L0":
            nm = f"r{n}-L0-{tag}"
            add(nm, "gfx-ok", 120, wrap(nm, 60, f"./tests/perf/pm_sample --pairs 50 --gap-ms 50 "
                f"--out {o(nm, 'pms')}"), both, kind="L0", P=P, point=key)

    def wait(n, nm, both):
        add(nm, "gfx-ok", 330, TEMPS + f'./tests/perf/pm_sample --wait-temp below "$T_COLD" --cap 300 '
            f"--out {o(nm, 'pms')}", both, kind="wait")

    def soak(n, nm, secs, both):
        add(nm, "gfx-ok", secs + 60, TEMPS + f"./tests/perf/pm_sample --soak 2000 --seconds {secs} "
            f'--until-above "$T_HOT" --blob tests/perf/alu_aco_clock.asb --out {o(nm, "pms")}', both,
            kind="soak")

    for n, P in ((1, 1000), (2, 2000), (3, 1500)):
        both = (f"{n}-A", f"{n}-B")
        safe(f"r{n}-safe", both)
        setc(f"r{n}-set-{P}", P, both)
        for L in ("L1", "L2", "L3", "L4", "L0"):
            wait(n, f"r{n}-wait-{L}", both)
            block(n, P, L, "cold", ("M", L, P, "cold"))
        Pk = P + OFFSET_K[P]
        setc(f"r{n}-set-{Pk}", Pk, both)
        if not legacy:          # amendment 3 D2: the offset point also from an idle heatsink
            wait(n, f"r{n}-wait-off", both)
        block(n, P, "L1", "cold", ("O", P), reqP=Pk, off=True)
        setc(f"r{n}-set-{P}-off", P, both)
        if legacy:
            if P != 2000:
                setc(f"r{n}-set-2000-soak", 2000, both)
            soak(n, f"r{n}-soak", 600, both)
            for L in ("L1", "L2", "L3", "L4", "L0"):
                if P != 2000:
                    setc(f"r{n}-set-2000-{L}", 2000, both)
                soak(n, f"r{n}-topup-{L}", 120, both)
                if P != 2000:
                    setc(f"r{n}-set-{P}-{L}", P, both)
                block(n, P, L, "hot", ("M", L, P, "hot"))
        elif P == 2000:
            # amendment 3 D2: the stored heat described at one point, L1 at 2000 right after a 600 s
            # soak at 2000 (run 0c's soak, no --until-above), its ref after the load (a ref first
            # would let the stored heat go: run 0c's cooling, about 30 s)
            add("r2-soak", "gfx-ok", 660, "./tests/perf/pm_sample --soak 2000 --seconds 600 --blob "
                f"tests/perf/alu_aco_clock.asb --out {o('r2-soak', 'pms')}", both, kind="soak")
            block(n, P, "L1", "soak", ("S", P), ref_after=True)
        setc(f"r{n}-set-1000-end", 1000, both)
    both = ("4-A", "4-B")
    safe("r4-safe", both)
    setc("r4-set-1000", 1000, both)
    for L in ("L1", "L3"):
        wait(4, f"r4-wait-{L}", both)
        block(4, 1000, L, "cold", ("R", L))
    # ---- run 5: title D's menu, headless (released by the author), safe mode; run 6: the launcher
    # PID 1 started at boot (normal boot), measured where it runs, gfx-ok (amendment 1 B2); a ref
    # before and after each workload case (amendment 1 A17)
    for n, wl, secs, tmo, cmd, extra, q in (
            (5, "titleD", 260, 330,
             # the image's own ariel-run and NID table (os/br2-external/package/ariel-run/ariel-run.mk,
             # ARIEL_RUN_INSTALL_TARGET_CMDS): not on PATH, the launcher runs it from /system/ariel
             '/system/ariel/system/ariel-run --until-trap --run-for 240 '
             '--names /system/ariel/system/libs/nid_names.tsv '
             '"$HOME/ariel-lab/private/gameD/title"', " --pairs 1000 100 110", ""),
            (6, "launcher", 90, 150, "sleep 70", " --pairs 500 100 5",
             "For the whole case: the launcher's home screen, untouched (no button pressed, no title "
             "open), with no blank of the monitor and no frozen picture?")):
        r = str(n)
        if n == 5:
            safe("r5-safe", r)
        else:
            add("r6-launcher-on", "gfx-ok", 10, LAUNCHER_ON, r, kind="pre")
        setc(f"r{n}-set-1000", 1000, r)
        for P in (1000, 2000):
            if P == 2000:
                setc(f"r{n}-set-2000", 2000, r)
            nm = f"{wl}-{P}"
            for x in ("a", "b"):
                rn = f"r{n}-ref-{P}-{x}"
                if x == "b":
                    add(nm, "gfx-ok", tmo, wrap(nm, secs, cmd, extra), r, q, kind="workload", load=wl, P=P,
                        point=("W", wl, P))
                add(rn, "gfx-ok", 180, wrap(rn, 0, refcmd(rn)), r, kind="ref", P=P, point=("W", wl, P), run=n)
        setc(f"r{n}-set-1000-end", 1000, r)
    return cases, runs


KC2_ITERS = (32768, 65536, 131072)     # amendment 3 section 7: K-c' on run 0b'
RUN_ORDER = ("0a", "0b", "0c", "0b'", "1-A", "1-B", "2-A", "2-B", "3-A", "3-B", "4-A", "4-B", "5", "6")
RUN_NOTE = {
    "0a": "the first perf-counter write (GRBM only, GPU idle); THE AUTHOR PRESENT (section 11); ran "
          "2026-11-30, passed (amendment 2)",
    "0b": "only after 0a's kernel log is clean; the branch (pc-load-2000), K-a .. K-d; THE AUTHOR "
          "PRESENT; judged by char_judge.py captures/<0b>; ran 2026-11-30: branch B, K-b FAIL on record "
          "(amendment 3 F1)",
    "0c": "the heat curve; then python -I tests/perf/char_judge.py --states captures/<0c> --write "
          "tests/perf/char_states.env, committed before run 1 (the wait-cold cases read T_COLD from it "
          "and exit 1 without it); ran 2026-11-30, its states committed",
    "0b'": "amendment 3 D1: K-b' on the in-IB slope at 1000 (4096 and 8192) and its control, the "
           "brackets counted in their own window (--count-brackets); K-c' (section 7): the memory kernel "
           "in-IB at iters 32768 / 65536 / 131072; safe mode; THE AUTHOR PRESENT, as runs 0a and 0b "
           "(decided 2026-11-30)",
    "1-A": "P = 1000 under branch A, cold only (amendment 3 D2; the sampler beside every load and ref)",
    "1-B": "P = 1000 under branch B, cold only (amendment 3 D2; in-IB counting at 4096 and 8192, the "
           "sampler beside L0 and L4 only); re-run: run 1-B of 2026-11-30 was seen before amendment 3 "
           "and is an observation (char_judge.py --observe)",
    "2-A": "P = 2000, branch A, cold; then L1 after a 600 s soak at 2000 (described, D2)",
    "2-B": "P = 2000, branch B, cold; then L1 after a 600 s soak at 2000 (described, D2)",
    "3-A": "P = 1500 (the held-out clock), branch A", "3-B": "P = 1500, branch B",
    "4-A": "the session repeat at 1000 (L1, L3 cold), branch A", "4-B": "the same, branch B",
    "5": "title D's menu, headless, released by the author (one run); a ref before and after each case",
    "6": "the launcher PID 1 started, on its home screen, measured where it runs (gfx-ok); a NORMAL "
         "boot: bash os/board-plan.sh safe-off, then a reboot; a ref before and after each case",
}


def render_plan():
    cases, runs = model()
    L = ["# Power track, S7: the characterization matrix (research/bc250-power-characterization.md, the",
         "# design and its pre-registered verdict, sections 5-8 and 11). GENERATED by",
         "# `python3 -I tests/perf/char_judge.py --plan`; `make -C tests/perf check` requires this file to",
         "# be its output byte for byte, so the judge and the plan name the same cases.",
         "#",
         "# Every case is gfx-ok (render node, no screen). Amendment 1 B2: runs 0a-5 (0b' included) in ArielOS's SAFE MODE",
         "# (bash os/board-plan.sh safe-on, then a reboot: no launcher, whose every frame is GPU work, another",
         "# client in every case); run 6 on a normal boot (safe-off, a reboot): the launcher PID 1 started is",
         "# its workload. Each run's first case checks the boot's mode and exits 1 when it is not the run's.",
         "# The clock is set only by gpu-clock-set with clk_pairs/*.pair, always 1000 mV, 1000-2000 MHz",
         "# (the offset points 1003 / 1504 / 1995 included). A run that passes ends at 1000 MHz: 0a and 4",
         "# hold 1000 throughout (one set-1000 first), the others end with a set-1000 case; a failed case",
         "# ends its run early, at the clock last set. char_case.sh wraps each counter case and runs only",
         "# what its first three arguments name (ArielOS ships only what a case names; char_deploy.py):",
         "# char_fdinfo.sh before and after (data check 7.2, no other GPU client), the sampler pc_sample",
         "# beside it when its SECONDS argument is not 0, pm_sample --pairs beside it with --pairs.",
         "# pc_sample and pm_sample --counters both leave the counters at DISABLE_AND_RESET and",
         "# GRBM_GFX_INDEX at broadcast (section 11). Run 5 runs the image's own ariel-run",
         "# (/system/ariel/system, os/br2-external/package/ariel-run/ariel-run.mk).",
         "#",
         "# ONE RUN AT A TIME, in this order; the kernel log of every case read after each run. Runs 1-4",
         "# exist twice: run only the variant of the branch that run 0b chose (char_judge.py prints it).",
         "# Amendment 3 (research/bc250-power-characterization/amendment-3.md): run 0b' before run 1; the",
         "# matrix cold only, every point from an idle heatsink (a wait case first), run 2 ends with one",
         "# soaked description point; runs 0a, 0b, 0c stand and are not run again. Run 0b' (K-b', K-c')",
         "# is run with THE AUTHOR PRESENT, as runs 0a and 0b (amendment 3 section 7, decided).",
         "# Judge: python -I tests/perf/char_judge.py captures/<run> [...] --out <table.json>; then",
         "# python -I tests/perf/char_fit.py <table.json> (S8)."]
    for r in RUN_ORDER:
        L.append(f"#   run {r}: python tools/ariel.py test {PLAN} {' '.join(runs[r])}")
        L.append(f"#           ({RUN_NOTE[r]})")
    L += ["#",
          "# The kernel log (tests/<case>.dmesg, section 6): every set-* case exactly its 9 lines ending",
          "# `amdgpu: Unsupported clock type` (gpu-clock-set reads pp_od_clk_voltage three times, 3 lines",
          "# each); every other case none, apart from the kernel's \"<comm> (<pid>) used greatest stack depth:",
          "# <n> bytes left\" (CONFIG_DEBUG_STACK_USAGE, a note: amendment 2) and \"[drm] Failed to add display",
          "# topology, DTM TA is not initialized.\" (a monitor hotplug, a note: amendment 4). \"Illegal register",
          "# access\", a ring timeout, a GPU reset or an SMU",
          "# line is a STOP: no further run until the cause is understood (docs/SESSION-CONTROL.md section 7).",
          "# A failed case ends its run (the runner skips the rest): exit 8 (a temperature state not reached",
          "# by its cap), 9 (the 85 C cutoff), or 7 in an L4 case (overdraw's 85 C cutoff) leaves that",
          "# point not judged (7.6).",
          "#",
          "# Format: name | mode | timeout_s | command | visual question (optional)",
          "#",
          "#!exit 0 = ok",
          "#!exit 1 = setup error, a refused blob or option, a clock point refused, char_states.env missing, the boot's mode not the run's",
          "#!exit 2 = fence did not signal: likely GPU hang",
          "#!exit 3 = records or counter copies missing or wrong",
          "#!exit 4 = a sysfs file check refused",
          "#!exit 5 = guard corrupted: the shader wrote out of bounds",
          "#!exit 6 = a pm_metrics read not 260 bytes, or a malformed hwmon line",
          "#!exit 7 = overdraw (the L4 cases): the 85 C cutoff (the run ends; its point not judged); pm_sample: an SMU read's status not 0 (a FAIL)",
          "#!exit 8 = the temperature state not reached by the cap (the run ends; its point not judged)",
          "#!exit 9 = the 85 C cutoff (the run ends; its point not judged)",
          "#!exit 10 = the load's destination not allocated in VRAM",
          "#!exit 11 = pm_sample --counters: the end IB not done (the counters may be left counting: tell the author)",
          "#!exit 12 = an IB refused by pm_sample's safety check",
          "#!exit 13 = pm_sample --counters: stopped by SIGINT / SIGTERM",
          "#!exit 21 = the sampler: setup error (20 + pc_sample's exit code)",
          "#!exit 22 = the sampler: a fence not seen (likely GPU hang)",
          "#!exit 23 = the sampler: a counter copy not written or cp_s >= cp_e",
          "#!exit 24 = the sampler: an IB refused by pc_ib_check()",
          "#!exit 25 = the sampler: the end IB not done (the counters may be left counting: tell the author)",
          "#!exit 41 = the beside pm_sample --pairs failed (40 + its exit code)",
          "#!exit 49 = the beside pm_sample --pairs: the 85 C cutoff",
          "#!exit 124 = runner timeout",
          ""]
    for name, mode, tmo, cmd, q, _ in cases:
        L.append(f"{name} | {mode} | {tmo} | {cmd} | {q}".rstrip())
    return "\n".join(L) + "\n"


_ROLES = {}


def roles(legacy=False):
    """{case: role} of the plan (legacy: amendment 2's, for --observe). Built once per process; a
    caller never changes a role."""
    if legacy not in _ROLES:
        _ROLES[legacy] = {c[0]: c[5] for c in model(legacy)[0]}
    return _ROLES[legacy]


# ================================================================ V(iters) (K-b)
class NotCountable(Exception):
    pass


CMP = {"eq": lambda a, b: a == b, "lg": lambda a, b: a != b, "gt": lambda a, b: a > b,
       "ge": lambda a, b: a >= b, "lt": lambda a, b: a < b, "le": lambda a, b: a <= b}
SCC_KEEP = ("s_mov_b32", "s_mov_b64", "s_waitcnt", "s_nop", "s_memtime", "s_memrealtime", "s_branch",
            "s_cbranch", "s_endpgm", "s_load", "s_buffer_load", "s_dcache", "s_inst_prefetch", "s_clause",
            "s_sleep", "s_setprio", "s_barrier")
BRANCH_OTHER = ("s_cbranch_execz", "s_cbranch_execnz", "s_cbranch_vccz", "s_cbranch_vccnz", "s_setpc",
                "s_swappc", "s_call", "s_cbranch_cdbg")
ITERS_SGPR = 2                      # the block's dword 2 in s2 (alu_clock_static.ITERS_SGPR)


def _sgpr(tok):
    m = re.fullmatch(r"s(\d+)", tok)
    return int(m.group(1)) if m else None


def _val(tok, regs, i):
    s = _sgpr(tok)
    if s is not None:
        if s == ITERS_SGPR:
            return i
        if s in regs:
            return regs[s]
        raise NotCountable(f"the compare reads s{s}, whose value is not modelled")
    try:
        return int(tok, 0)
    except ValueError:
        raise NotCountable(f"operand {tok!r} not modelled")


def vcount_run(ins, i, limit=1 << 22):
    """The VALU instructions one wave issues at iters = i: the code walked from its entry, the only
    branches modelled s_branch and s_cbranch_scc0 / scc1 on an s_cmp_* of modelled values (iters in
    s2, SGPRs set by s_mov_b32 / s_add_*32 / s_addk_i32 of modelled values); any other branch, or an
    SCC not from such a compare, is NotCountable. ins: (offset, mnemonic, operands, size) to the
    first s_endpgm (alu_clock_static.disasm's form)."""
    at = {x[0]: k for k, x in enumerate(ins)}
    regs, scc, pc, v, steps = {}, None, 0, 0, 0
    while True:
        steps += 1
        if steps > limit or pc >= len(ins):
            raise NotCountable("the walk did not reach s_endpgm")
        off, m, ops, size = ins[pc]
        toks = [t.strip() for t in ops.split(",")] if ops else []
        if m == "s_endpgm":
            return v
        if m.startswith("v_"):
            v += 1
        if m.startswith(BRANCH_OTHER):
            raise NotCountable(f"{m} at byte {off}: a branch V(i) cannot follow")
        if m in ("s_branch", "s_cbranch_scc0", "s_cbranch_scc1"):
            imm = int(toks[-1], 0)
            tgt = off + size + 4 * (imm - 0x10000 if imm >= 0x8000 else imm)
            if m != "s_branch" and scc is None:
                raise NotCountable(f"{m} at byte {off}: SCC not from a modelled compare")
            if m == "s_branch" or scc == (m == "s_cbranch_scc1"):
                if tgt not in at:
                    raise NotCountable(f"{m} at byte {off}: target {tgt} not an instruction")
                pc = at[tgt]
                continue
        elif m.startswith("s_cbranch"):
            raise NotCountable(f"{m} at byte {off}: not modelled")
        elif m.startswith("s_cmp_"):
            mm = re.fullmatch(r"s_cmp_(eq|lg|gt|ge|lt|le)_(u32|i32)", m)
            if not mm or len(toks) != 2:
                raise NotCountable(f"{m} {ops}: compare not modelled")
            a, b = (_val(t, regs, i) for t in toks)
            if mm.group(2) == "i32":
                a, b = [x - (1 << 32) if x >= 1 << 31 else x for x in (a & 0xFFFFFFFF, b & 0xFFFFFFFF)]
            scc = CMP[mm.group(1)](a, b)
        else:
            if m.startswith("s_") and not m.startswith(SCC_KEEP):
                scc = None
            d = _sgpr(toks[0]) if toks and m.startswith(("s_mov_b32", "s_add_u32", "s_add_i32", "s_addk_i32")) else None
            done = False
            if d is not None:
                try:
                    if m == "s_mov_b32" and len(toks) == 2:
                        regs[d], done = _val(toks[1], regs, i) & 0xFFFFFFFF, True
                    elif m in ("s_add_u32", "s_add_i32") and len(toks) == 3:
                        regs[d], done = (_val(toks[1], regs, i) + _val(toks[2], regs, i)) & 0xFFFFFFFF, True
                    elif m == "s_addk_i32" and len(toks) == 2:
                        regs[d], done = (regs[d] + int(toks[1], 0)) & 0xFFFFFFFF, True
                except (NotCountable, KeyError):
                    regs.pop(d, None)
                    done = True
            if not done:
                import alu_clock_static as acs
                for r in list(regs):
                    if acs.writes((off, m, ops, size), r):
                        del regs[r]
        pc += 1


def vcount_linear(ins):
    """(a, b) with V(i) = a i + b, from the walk at i = 1, 2, 3, 7 (exactly linear, else NotCountable)."""
    v = {i: vcount_run(ins, i) for i in (1, 2, 3, 7)}
    a = v[2] - v[1]
    b = v[1] - a
    if any(v[i] != a * i + b for i in v):
        raise NotCountable(f"V(i) not linear in i: {v}")
    return a, b


def vcount_blob(name):
    """From tests/perf/aco/<name>.bin, the code as the .asb carries it: llvm-mc's listing to the first
    s_endpgm (alu_clock_static.disasm, gfx1013 wave64), the loop's precondition (unroll_bad), the walk."""
    import alu_clock_static as acs
    path = os.path.join(HERE, "aco", name + ".bin")
    code = open(path, "rb").read()
    ins, loop, why = acs.loop_of(path, code)
    if why:
        raise NotCountable(why)
    why = acs.unroll_bad(ins, loop)
    if why:
        raise NotCountable(f"{name}: {why}")
    a, b = vcount_linear(ins)
    return {"sha256": hashlib.sha256(code).hexdigest(), "valu_per_iter": a, "valu_fixed": b}


VBLOBS = ("alu_aco_clock", "lds_aco_clock", "mem_aco_clock")


def vtable_load(path=VCOUNT):
    try:
        with open(path, encoding="utf-8") as f:
            t = json.load(f)
    except (OSError, ValueError) as e:
        raise InputError(f"{path}: {e}")
    if t.get("format") != "ariel-vcount-1":
        raise InputError(f"{path}: not ariel-vcount-1")
    for n in VBLOBS:
        e = t.get("blobs", {}).get(n)
        if not e:
            raise InputError(f"{path}: no row for {n}")
        code = open(os.path.join(HERE, "aco", n + ".bin"), "rb").read()
        if hashlib.sha256(code).hexdigest() != e["sha256"]:
            raise InputError(f"{path}: {n}'s row is for another build of aco/{n}.bin (sha256)")
    return t["blobs"]


def V(vt, blob, i):
    e = vt[blob]
    return e["valu_per_iter"] * i + e["valu_fixed"]


# ================================================================ readers
def read_pms_any(path):
    """(version, mode, records) of a PMS1 file, version 1 or 2, kinds 0-9 (pm_sample.c header)."""
    with open(path, "rb") as f:
        b = f.read()
    if len(b) < 16:
        raise InputError(f"{path}: shorter than the PMS1 header")
    magic, ver, mode, n = struct.unpack_from("<4I", b, 0)
    if magic != PMS_MAGIC or ver not in (1, 2):
        raise InputError(f"{path}: magic 0x{magic:08x} version {ver}: not PMS1 version 1 or 2")
    off, recs = 16, []
    for i in range(n):
        if off + 32 > len(b):
            raise InputError(f"{path}: record {i}: the file ends in its head")
        kind, ln, seq, arg, t0, t1 = struct.unpack_from("<4I2Q", b, off)
        off += 32
        pad = (-ln) % 8
        if off + ln + pad > len(b) or any(b[off + ln:off + ln + pad]) or kind > K_PC or t1 < t0:
            raise InputError(f"{path}: record {i}: content, padding, kind {kind} or times malformed")
        recs.append({"i": i, "kind": kind, "seq": seq, "arg": arg, "t0": t0, "t1": t1,
                     "data": b[off:off + ln], "val": None})
        off += ln + pad
    if off != len(b):
        raise InputError(f"{path}: {len(b) - off} bytes past the records")
    return ver, mode, recs


def pair_of(seq):
    m = seq[0]["val"]
    c = m["Current"]
    return {"t0": seq[0]["t0"], "t1": seq[5]["t1"], "P1": c["Power"][1] / 1000.0,
            "T": c["GfxTemperature"] / 100.0, "thr": c["ThrottlerStatus"]}


def pair_seqs(recs, path):
    """Mode 2: sequences of six (pm_judge's PAIR_KINDS), decoded with pm_judge.decode()."""
    if len(recs) % 6 or any(r["kind"] != pj.PAIR_KINDS[i % 6] for i, r in enumerate(recs)):
        raise InputError(f"{path}: not pm_sample --pairs' sequences")
    return [recs[i:i + 6] for i in range(0, len(recs), 6)]


def clk_check(d, off, n, iters, where, fails):
    """S3b's record checks (pm_judge.clk_records', for any grid and iters): (m0, r0, m1, r1, iters
    seen) lists, or None."""
    if len(d) != off + n * REC:
        fails.append(f"records: {where}: {len(d)} bytes, not {off} + {n} x 64")
        return None
    a = struct.unpack_from(f"<{16 * n}I", d, off)
    q = lambda lo: [x | y << 32 for x, y in zip(a[lo::16], a[lo + 1::16])]
    m0, r0, m1, r1 = q(4), q(6), q(8), q(10)
    bad = []
    if any(x != CLK_MAGIC for x in a[0::16]):
        bad.append("magic")
    if list(a[1::16]) != list(range(n)):
        bad.append("a record not its workgroup's")
    if any(x != iters for x in a[2::16]):
        bad.append(f"iters (dword 2) not {iters}: {sorted(set(a[2::16]))[:3]}")
    if any(a[3::16]) or any(x for j in range(12, 16) for x in a[j::16]):
        bad.append("pads not zero")
    if any(y <= x for x, y in zip(m0, m1)) or any(y <= x for x, y in zip(r0, r1)):
        bad.append("m1 <= m0 or r1 <= r0")
    if bad:
        fails.append(f"records: {where}: " + ", ".join(bad))
        return None
    return {"m0": m0, "r0": r0, "m1": m1, "r1": r1}


def decode_pc(d, groups, where, fails):
    """A kind-9 record: (n_se, n_gl2c, {name: sum}, cp_s, cp_e, marker seen)."""
    if len(d) < 16:
        raise InputError(f"{where}: kind 9 shorter than its head")
    n_se, n_gl2c, nv, g = struct.unpack_from("<4I", d, 0)
    if len(d) != 16 + 16 * nv + 16 + 8 * nv or g != groups:
        raise InputError(f"{where}: kind 9 length {len(d)} / groups {g} not as its head says")
    desc = [struct.unpack_from("<4I", d, 16 + 16 * k) for k in range(nv)]
    o = 16 + 16 * nv
    cp_s, cp_e = struct.unpack_from("<2Q", d, o)
    vals = struct.unpack_from(f"<{nv}Q", d, o + 16)
    marker = any(v == MARK64 for v in vals)
    if marker or not cp_s < cp_e:
        fails.append(f"counters: {where}: " + ("a copy not written (the marker)" if marker else "cp_s >= cp_e"))
    v = {}
    for (blk, sel, _, _), x in zip(desc, vals):
        nm = CNAME.get((blk, sel))
        if nm is None:
            raise InputError(f"{where}: descriptor block {blk} select 0x{sel:x} not a known counter")
        v[nm] = v.get(nm, 0) + x
    return {"n_se": n_se, "n_gl2c": n_gl2c, "V": nv, "v": v, "cp_s": cp_s, "cp_e": cp_e, "marker": marker}


def load_summary(name, role, path, fails):
    """pm_sample --load's file -> the per-repetition summary the judgement reads."""
    ver, mode, recs = read_pms_any(path)
    P, G, it, cnt = role["P"], role["groups"], role["iters"], role["inst"] == "ib"
    cb = bool(role.get("cb"))           # amendment 3 D1: a kind 9 (seq 0 / 1, groups 1) after each bracket

    def bracket_pc(i, which, k):
        if not cb:
            return None, i
        if i >= len(recs) or recs[i]["kind"] != K_PC or recs[i]["seq"] != which or recs[i]["arg"] != k:
            raise InputError(f"{path}: repetition {k}: no kind-9 record after bracket {which} (--count-brackets)")
        return recs[i], i + 1
    if mode != 5:
        raise InputError(f"{path}: mode {mode}, not 5 (--load)")
    if ver == 1 and (cnt or G != 4096 or it != 65536):
        raise InputError(f"{path}: version 1, but the case counts in-IB, runs 8192 groups or iters {it}")
    i, k, nseq, reps = 0, 0, 0, []
    while i < len(recs):
        r = recs[i]
        if not (r["kind"] == K_BRACKET and r["seq"] == 0 and r["arg"] == k):
            raise InputError(f"{path}: record {i}: not repetition {k}'s opening bracket")
        b0, i, seqs = r, i + 1, []
        bp0, i = bracket_pc(i, 0, k)
        while i < len(recs) and recs[i]["kind"] != K_LOAD:
            s = recs[i:i + 6]
            if len(s) != 6 or any(x["kind"] != pj.PAIR_KINDS[j] or x["seq"] != nseq or x["arg"] != k
                                  for j, x in enumerate(s)):
                raise InputError(f"{path}: repetition {k}: a pair sequence malformed")
            seqs.append(s)
            i, nseq = i + 6, nseq + 1
        if i >= len(recs) or recs[i]["seq"] != P or recs[i]["arg"] != k:
            raise InputError(f"{path}: repetition {k}: no dispatch record of P {P}")
        d, i = recs[i], i + 1
        pc = None
        if cnt:
            if i >= len(recs) or recs[i]["kind"] != K_PC or recs[i]["arg"] != k:
                raise InputError(f"{path}: repetition {k}: no kind-9 record after the dispatch")
            pc, i = recs[i], i + 1
        elif i < len(recs) and recs[i]["kind"] == K_PC:
            raise InputError(f"{path}: a kind-9 record in a case without --counters")
        if i >= len(recs) or not (recs[i]["kind"] == K_BRACKET and recs[i]["seq"] == 1 and recs[i]["arg"] == k):
            raise InputError(f"{path}: repetition {k}: no closing bracket")
        b1, i = recs[i], i + 1
        bp1, i = bracket_pc(i, 1, k)
        reps.append((b0, seqs, d, b1, pc, (bp0, bp1)))
        k += 1
    if not reps:
        raise InputError(f"{path}: no repetition")
    for b0, seqs, d, b1, pc, bp in reps:
        w = f"{name} repetition {b0['arg']}"
        for b in (b0, b1):
            b["val"] = clk_check(b["data"], 0, 1, 1, w + " bracket", fails)
        for j, x in enumerate(bp):
            if x is not None:
                x["val"] = decode_pc(x["data"], 1, f"{w} bracket {j}", fails)
        d["val"] = clk_check(d["data"], 16, G, it, w, fails)
        if d["val"] is not None:
            d["val"]["c0"], d["val"]["c1"] = struct.unpack_from("<2Q", d["data"], 0)
            if not d["val"]["c0"] < d["val"]["c1"]:
                fails.append(f"records: {w}: c0 >= c1")
        pj.decode(name, [x for s in seqs for x in s], fails)
        if pc is not None:
            pc["val"] = decode_pc(pc["data"], G, w, fails)
    label = name if name.endswith(f"-{P}") else f"{name}, point-{P}"
    under, info = pj.load_check(label, [(b0, s, d, b1) for b0, s, d, b1, _, _ in reps], fails)
    by_rep = {}
    for s in under:
        if all(x["val"] is not None for x in s if x["kind"] == K_PM):
            by_rep.setdefault(s[0]["arg"], []).append(pair_of(s))
    out = []
    for b0, seqs, d, b1, pc, bp in reps:
        v = d["val"]
        if v is None or b0["val"] is None or b1["val"] is None:
            out.append(None)
            continue
        q = med([(m1 - m0) / (r1 - r0) for m0, r0, m1, r1 in zip(v["m0"], v["r0"], v["m1"], v["r1"])])
        out.append({"c0": v["c0"], "c1": v["c1"], "w0": min(v["r1"]), "w1": max(v["r0"]), "q": q,
                    "g0": b0["val"]["r0"][0], "g1": b1["val"]["r1"][0],
                    "under": by_rep.get(b0["arg"], []), "pc": pc["val"] if pc else None,
                    "bpc": tuple(x["val"] for x in bp) if cb else None})
    return {"type": "load", "reps": out, "clock": info.get("clock")}


def read_pcs(path, fails):
    with open(path, "rb") as f:
        b = f.read()
    if len(b) < PCS_HDR:
        raise InputError(f"{path}: shorter than the PCS1 header")
    h = struct.unpack_from("<12I6Q", b, 0)
    magic, ver, flags, per, n_se, n_gl2c, nv, ns, khz, sb, late, stop = h[:12]
    if magic != PCS_MAGIC or ver != 1 or sb != PCS_HEAD + 8 * nv:
        raise InputError(f"{path}: not PCS1 version 1 (magic 0x{magic:08x}, sample_bytes {sb})")
    if len(b) != PCS_HDR + PCS_DESC * nv + sb * ns:
        raise InputError(f"{path}: {len(b)} bytes, the header says {ns} samples of {sb}")
    desc = [struct.unpack_from("<4I", b, PCS_HDR + PCS_DESC * k) for k in range(nv)]
    names = []
    for blk, sel, _, _ in desc:
        if (blk, sel) not in CNAME:
            raise InputError(f"{path}: descriptor block {blk} select 0x{sel:x} not a known counter")
        names.append(CNAME[(blk, sel)])
    want = 2 if not flags & 1 else 2 + 8 * n_se + 4 * n_gl2c
    if nv != want:
        fails.append(f"counters: {path}: {nv} values, the counts give {want}")
    o, samples, prev = PCS_HDR + PCS_DESC * nv, [], None
    for k in range(ns):
        idx, lus, t0, t1, cs, ce = struct.unpack_from("<2I4Q", b, o + sb * k)
        raw = struct.unpack_from(f"<{nv}Q", b, o + sb * k + PCS_HEAD)
        if prev is not None:
            if not cs > prev[0]:
                fails.append(f"counters: {path}: sample {k}'s cp_s not after the previous one's")
            if any(x < y for x, y in zip(raw, prev[1])):
                fails.append(f"counters: {path}: sample {k}: a counter decreased")
        prev = (cs, raw)
        v = {}
        for nm, x in zip(names, raw):
            v[nm] = v.get(nm, 0) + x
        samples.append({"cp_s": cs, "cp_e": ce, "t0": t0, "t1": t1, "v": v})
    if stop == 2:
        fails.append(f"counters: {path}: the sampler stopped on a failure")
    return {"type": "pcs", "n_se": n_se, "n_gl2c": n_gl2c, "V": nv, "khz": khz, "flags": flags,
            "stop": stop, "samples": samples}


def read_fd(path):
    procs, clients = {}, {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for ln in f:
            t = ln.split()
            if not t:
                continue
            if t[0] == "P" and len(t) == 4 and t[3] in ("ok", "unreadable", "kthread"):
                procs[t[1]] = (t[2], t[3])
            elif t[0] == "U" and len(t) == 3:
                procs[t[1]] = (procs.get(t[1], ("?",))[0], "unreadable")
            elif t[0] == "F" and len(t) == 7:
                num = lambda x: 0 if x == "-" else int(x)
                key = (t[1], t[4] if t[4] != "-" else "fd" + t[2])
                clients[key] = (num(t[5]), num(t[6]), procs.get(t[1], ("?",))[0])
            else:
                raise InputError(f"{path}: line {ln.strip()!r} not char_fdinfo.sh's")
    return {"procs": procs, "clients": clients}


def other_client(fd, named=None):
    """7.2: None (proven: no other client), or 'not proven: ...' / 'another client: ...'. named: the
    comm of the case's named workload client (run 6, amendment 1 B2): exactly one process of that
    comm, the same pid in both snapshots, its engine time moved (it drew); its clients are not
    another client. Any other client is judged as in every case."""
    if fd is None:
        return "not proven: no fdinfo snapshots"
    s0, s1 = fd
    own = set()
    if named:
        pids = [{p for p, (cm, _) in s["procs"].items() if cm == named} for s in (s0, s1)]
        if len(pids[0]) != 1 or pids[0] != pids[1]:
            return (f"not proven: the workload {named} is not one process with the same pid in both snapshots "
                    f"({sorted(pids[0])} / {sorted(pids[1])})")
        pid = next(iter(pids[0]))
        own = {k for s in (s0, s1) for k in s["clients"] if k[0] == pid}
        if not any(s1["clients"].get(k, (0, 0))[0] + s1["clients"].get(k, (0, 0))[1] >
                   s0["clients"].get(k, (0, 0))[0] + s0["clients"].get(k, (0, 0))[1] for k in own):
            return f"not proven: the workload {named} (pid {pid}) used no engine time during the case"
    moved = []
    for k, (g, c, comm) in s1["clients"].items():
        if k in own:
            continue
        g0, c0 = s0["clients"].get(k, (0, 0, None))[:2]
        if g > g0 or c > c0:
            moved.append(f"{comm} (pid {k[0]}, client {k[1]}: gfx +{g - g0} ns, compute +{c - c0} ns"
                         + ("" if k in s0["clients"] else ", appeared during the case") + ")")
    if moved:
        return "another client: " + "; ".join(moved)
    unread = sorted({f"{s['procs'][p][0]} (pid {p})" for s in (s0, s1) for p in s["procs"]
                     if s["procs"][p][1] == "unreadable"})
    if unread:
        return "not proven: fdinfo not readable for " + ", ".join(unread[:5]) + (" ..." if len(unread) > 5 else "")
    gone = [k for k in s0["clients"] if k not in s1["clients"] and k not in own]
    if gone:
        return "not proven: client(s) gone by the second snapshot: " + ", ".join(f"pid {p} client {c}" for p, c in gone)
    return None


def read_frames(path):
    with open(path, newline="", encoding="ascii", errors="strict") as f:
        rows = list(csv.reader(f))
    if not rows or rows[0][:5] != cj.CALIB_HEADER[:5]:
        raise InputError(f"{path}: not a frame CSV")
    out = []
    for r in rows[1:]:
        if r:
            out.append((int(r[3]), int(r[4])))
    return out


def read_case(run, name, role, st, ex):
    """One case's summary: {'st', 'exit', 'dmesg', 'fails', 'data': {...}, 'fd'}."""
    c = {"name": name, "role": role, "st": st, "exit": ex, "fails": [], "fd": None, "run_dir": run}
    t = os.path.join(run, "tests", name)
    passed = (st, ex) == ("PASS", "0") or (role["kind"] == "workload" and st in ("PASS", "UNVERIFIED") and ex == "0")
    if os.path.isfile(t + ".dmesg"):
        with open(t + ".dmesg", encoding="utf-8", errors="replace") as f:
            c["dmesg"] = [ln.rstrip() for ln in f.read().splitlines() if ln.strip()]
    elif passed:
        raise InputError(f"{t}.dmesg: missing (the case passed)")
    else:
        c["dmesg"] = None
    c["passed"] = passed
    if not passed:
        return c
    k = role["kind"]

    def need(ext):
        p = f"{t}.{ext}"
        if not os.path.isfile(p):
            raise InputError(f"{p}: missing (the case passed)")
        return p
    fails = c["fails"]
    if k in ("once", "idle", "alu", "load", "ref", "L0", "L4", "workload"):
        if os.path.isfile(t + ".fd0") or os.path.isfile(t + ".fd1"):
            c["fd"] = (read_fd(need("fd0")), read_fd(need("fd1")))
    sampler = k in ("once", "idle", "alu", "L0", "L4", "workload") or \
        (k == "load" and role["inst"] == "pc") or (k == "ref" and role.get("br") == "A")
    if sampler:
        c["pcs"] = read_pcs(need("pcs"), fails)
    if k == "load":
        c["load"] = load_summary(name, role, need("pms"), fails)
    elif k == "alu":
        try:
            meta, reps = clj.read_rec(need("rec.csv"), role["iters"])
        except (clj.DataError, cj.InputError) as e:
            raise InputError(str(e))
        c["alu"] = {"groups": meta["groups"], "reps": [
            {"c0": w[0]["c0"], "c1": w[0]["c1"], "w0": min(x["r1"] for x in w), "w1": max(x["r0"] for x in w),
             "q": clj.q_rec(w)} for _, w in sorted(reps.items())]}
    elif k in ("ref", "light"):
        try:
            _, reps = cj.read_clk(need("csv"))
        except cj.InputError as e:
            raise InputError(str(e))
        c["q"] = cj.q_reps(reps)
    elif k in ("L0", "L4", "workload"):
        ver, mode, recs = read_pms_any(need("pms"))
        if mode != 2:
            raise InputError(f"{t}.pms: mode {mode}, not 2 (--pairs)")
        seqs = pair_seqs(recs, t + ".pms")
        pj.decode(name, recs, fails)
        c["pairs"] = [pair_of(s) for s in seqs if s[0]["val"] is not None]
        if k == "L4":
            c["frames"] = read_frames(need("csv"))
    elif k in ("record", "soak", "wait"):
        ver, mode, recs = read_pms_any(need("pms"))
        pj.decode(name, recs, fails)
        c["temps"] = [(r["t0"], r["val"]["Current"]["GfxTemperature"] / 100.0) for r in recs
                      if r["kind"] == K_PM and r["val"] is not None]
    return c


def load_runs(dirs, legacy=False):
    """legacy: the runs are amendment 2's plan's (--observe)."""
    R = roles(legacy)
    cases = {}
    for d in dirs:
        try:
            rows = sj.read_results(d)
        except sj.InputError as e:
            raise InputError(str(e))
        for name, (st, ex) in rows.items():
            if name not in R:
                raise InputError(f"{d}: case {name} is not one of {PLAN}'s (char_judge.py --plan"
                                 + (", amendment 2's plan for --observe)" if legacy else ")"))
            if name in cases:
                raise InputError(f"case {name} in two runs")
            if st == "SKIP":
                continue
            cases[name] = read_case(d, name, R[name], st, ex)
    return cases


# ================================================================ run 0c: the states (4.4 A)
def states_of(idle, soak):
    """T_idle, T_max (the medians of the last 60 s of each), dT, T_cold, T_hot (floor / ceil to 0.01)."""
    def last(ts):
        if not ts:
            raise InputError("a heat-curve case has no temperature")
        end = ts[-1][0]
        return med([T for t, T in ts if t >= end - LAST_S * 10 ** 9])
    ti, tm = last(idle), last(soak)
    dT = tm - ti
    if dT <= 0:
        raise InputError(f"T_max {tm:.2f} C not above T_idle {ti:.2f} C: no axis")
    tc = math.floor((ti + dT / 4) * 100) / 100
    th = math.ceil((tm - dT / 4) * 100) / 100
    if th > 84.99:
        raise InputError(f"T_hot {th:.2f} C above pm_sample's 84.99 C bound")
    return {"T_idle": ti, "T_max": tm, "dT": dT, "T_cold": tc, "T_hot": th}


def states_env(s):
    return ("# research/bc250-power-characterization.md 4.4 A, from run 0c (char_judge.py --states):\n"
            f"# T_idle {s['T_idle']:.2f} C, T_max {s['T_max']:.2f} C, dT {s['dT']:.2f} C\n"
            f"T_COLD={s['T_cold']:.2f}\nT_HOT={s['T_hot']:.2f}\nDT={s['dT']:.2f}\n")


def read_states_env(path):
    v = {}
    with open(path, encoding="utf-8") as f:
        for ln in f:
            m = re.fullmatch(r"(T_COLD|T_HOT|DT)=([0-9.]+)\s*", ln)
            if m:
                v[m.group(1)] = float(m.group(2))
    if set(v) != {"T_COLD", "T_HOT", "DT"}:
        raise InputError(f"{path}: T_COLD, T_HOT and DT not all set")
    return {"T_cold": v["T_COLD"], "T_hot": v["T_HOT"], "dT": v["DT"]}


# ================================================================ the time line
def windows(S, lo, hi):
    """Two consecutive samples, both (cp_s and cp_e) inside [lo, hi]."""
    s = S["samples"]
    return [(a, b) for a, b in zip(s, s[1:]) if a["cp_s"] >= lo and b["cp_e"] <= hi]


def wrate(ws, X):
    dt = sum(b["cp_s"] - a["cp_s"] for a, b in ws)
    return sum(b["v"].get(X, 0) - a["v"].get(X, 0) for a, b in ws) / dt


def inside(S, lo, hi):
    return sum(1 for s in S["samples"] if lo <= s["cp_s"] and s["cp_e"] <= hi)


def fit_line(S):
    """CLOCK_MONOTONIC on the CP line (amendment 5's least squares, here through each sample's
    (cp_s, (t0 + t1) / 2)): (a, k) with t = a + k cp, and the largest residual (ns)."""
    pts = [(s["cp_s"], (s["t0"] + s["t1"]) / 2) for s in S["samples"]]
    if len(pts) < 2:
        return None
    x0, y0 = pts[0]
    xs = [x - x0 for x, _ in pts]
    ys = [y - y0 for _, y in pts]
    xm, ym = sum(xs) / len(xs), sum(ys) / len(ys)
    sxx = sum((x - xm) ** 2 for x in xs)
    if sxx == 0:
        return None
    k = sum((x - xm) * (y - ym) for x, y in zip(xs, ys)) / sxx
    a = y0 + ym - k * (x0 + xm)
    res = max(abs(y - (a + k * x)) for x, y in pts)
    return a, k, res


def bracket_counts(S, spans, X):
    """Per dispatch k with CP span spans[k] = (c0, c1): the samples s_lo (the last with cp_e <= c0)
    and s_hi (the first with cp_s >= c1), kept only when neither reaches into a neighbour's span:
    v(s_hi) - v(s_lo), or None (not attributable)."""
    s = S["samples"]
    out = []
    for k, (c0, c1) in enumerate(spans):
        lo = [x for x in s if x["cp_e"] <= c0]
        hi = [x for x in s if x["cp_s"] >= c1]
        if not lo or not hi:
            out.append(None)
            continue
        a, b = lo[-1], hi[0]
        if (k > 0 and a["cp_s"] < spans[k - 1][1]) or (k + 1 < len(spans) and b["cp_e"] > spans[k + 1][0]):
            out.append(None)
            continue
        out.append(b["v"].get(X, 0) - a["v"].get(X, 0))
    return out


# ================================================================ the judgement
def case_state(c):
    """None (usable), or the reason a point using it is 'not judged: ...' / 'FAIL: ...'."""
    if c is None:
        return "not judged: a case absent (its run not given, or skipped)"
    if c.get("klog"):
        return f"FAIL: the kernel log of {c['name']} ({c['klog']})"
    if not c["passed"]:
        try:
            ex = int(c["exit"])
        except ValueError:
            ex = None
        if ex in NOT_JUDGED_EXITS or (ex == L4_CUTOFF_EXIT and c["role"]["kind"] == "L4"):
            return f"not judged: {c['name']} exit {ex} (7.6: a state cap or the cutoff)"
        return f"FAIL: {c['name']} {c['st']} exit {c['exit']}"
    if c["fails"]:
        return f"FAIL: {c['name']}: {c['fails'][0]}" + (f" (+{len(c['fails']) - 1} more)" if len(c["fails"]) > 1 else "")
    return None


def kernel_log(cases, stops, notes=None):
    for n, c in cases.items():
        L = c["dmesg"]
        if L is None:
            continue
        sd = [x for x in L if STACK_DEPTH.match(x)]
        if sd:
            L = [x for x in L if not STACK_DEPTH.match(x)]
            if notes is not None:
                notes.append(f"kernel log: {n}: {len(sd)} stack-depth line(s) set aside (amendment 2): {sd[0]!r}")
        dt = [x for x in L if DTM_TOPOLOGY.match(x)]
        if dt:
            L = [x for x in L if not DTM_TOPOLOGY.match(x)]
            if notes is not None:
                notes.append(f"kernel log: {n}: {len(dt)} display-topology line(s) set aside (amendment 4): {dt[0]!r}")
        want = SET_LINES if c["role"]["kind"] == "set" else 0
        odd = [x for x in L if not x.endswith(UNSUPPORTED)] if want else L
        if len(L) != want or odd:
            c["klog"] = f"{len(L)} line(s), expected {want}; first: {(odd or L or [''])[0]!r}"
            stops.append(f"kernel log: {n}: {c['klog']}")


def sampler_meta(cases, fails):
    """7.2: the SE / GL2C counts and V the same in every PCS1 file and kind-9 record."""
    seen = {}
    for n, c in cases.items():
        if "pcs" in c and c["pcs"]["flags"] & 1:
            seen.setdefault((c["pcs"]["n_se"], c["pcs"]["n_gl2c"], c["pcs"]["V"]), []).append(n)
        for r in (c.get("load") or {}).get("reps", []) or []:
            if r and r["pc"]:
                seen.setdefault((r["pc"]["n_se"], r["pc"]["n_gl2c"], r["pc"]["V"]), []).append(n)
                break
    if len(seen) > 1:
        fails.append(f"counters: the SE / GL2C counts differ between files: {sorted(seen)}")
    return sorted(seen)


def decide_branch(c, notes):
    if case_state(c):
        return None, f"pc-load-2000 not usable ({case_state(c)})"
    S, reps = c["pcs"], c["load"]["reps"]
    n = [inside(S, r["w0"], r["w1"]) for r in reps]
    br = "A" if n and min(n) >= 3 else "B"
    return br, f"samples inside each repetition's [min r1, max r0]: min {min(n)}, max {max(n)} -> branch {br}"


def per_rep_rates(c, X):
    S = c["pcs"]
    out = []
    for r in c["load"]["reps"]:
        ws = windows(S, r["w0"], r["w1"])
        out.append(wrate(ws, X) if ws else None)
    return out


def slope(c4, c8, X):
    """4.2.1 B: s_X, tol_s and the medians, from two grid cases."""
    N4 = [r["pc"]["v"].get(X, 0) for r in c4["load"]["reps"]]
    N8 = [r["pc"]["v"].get(X, 0) for r in c8["load"]["reps"]]
    Y4 = [r["c1"] - r["c0"] for r in c4["load"]["reps"]]
    Y8 = [r["c1"] - r["c0"] for r in c8["load"]["reps"]]
    n4, n8, y4, y8 = med(N4), med(N8), med(Y4), med(Y8)
    if n4 == n8 == 0:
        return {"s": 0.0, "tol": 0.0, "N4": N4, "N8": N8, "Y4": Y4, "Y8": Y8, "ok": True}
    ok = n8 > n4 and y8 > y4
    if not ok:
        return {"s": None, "tol": None, "N4": N4, "N8": N8, "Y4": Y4, "Y8": Y8, "ok": False,
                "why": f"{X}: N_8192 {n8} vs N_4096 {n4}, Y_8192 {y8} vs Y_4096 {y4}"}
    tol = (dev(N8) * n8 + dev(N4) * n4) / (n8 - n4) + (dev(Y8) * y8 + dev(Y4) * y4) / (y8 - y4)
    return {"s": (n8 - n4) / (y8 - y4), "tol": tol, "N4": N4, "N8": N8, "Y4": Y4, "Y8": Y8, "ok": True}


def launch_tail(c4, c8, tail_in_tol=False):
    """4.2.1's premise (7.2 B): (None, 0.0), or (why it fails, None). tail_in_tol (amendment 3 D4, L3):
    the tail is not required equal; its measured difference, |med tail(8192) - med tail(4096)| /
    (med Y_8192 - med Y_4096), is returned to be added to every slope's tolerance."""
    add = 0.0
    for nm, f in (("launch", lambda r: r["w0"] - r["c0"]), ("tail", lambda r: r["c1"] - r["w1"])):
        a = [f(r) for r in c4["load"]["reps"]]
        b = [f(r) for r in c8["load"]["reps"]]
        if med(a) <= 0 or med(b) <= 0:
            return f"the {nm} not positive (4096 median {med(a)}, 8192 {med(b)})", None
        if nm == "tail" and tail_in_tol:
            y4 = med([r["c1"] - r["c0"] for r in c4["load"]["reps"]])
            y8 = med([r["c1"] - r["c0"] for r in c8["load"]["reps"]])
            if y8 <= y4:
                return f"Y_8192 {y8} not above Y_4096 {y4}", None
            add = abs(med(b) - med(a)) / (y8 - y4)
            continue
        e, t = abs(med(b) / med(a) - 1), dev(a) + dev(b)
        if e > t:
            return f"the {nm} differs: 8192 / 4096 - 1 = {e:.3g}, tolerance dev + dev {t:.3g}", None
    return None, add


def mean(x):
    return statistics.fmean(x)


def pairs_stats(pairs_by_rep):
    """Amendment 3 D3: P1 the mean over every pair under load; dev_P1 S3's dev of the repetitions'
    means; T (the covariate, D2) the median."""
    allp = [p for ps in pairs_by_rep for p in ps]
    per = [mean([p["P1"] for p in ps]) for ps in pairs_by_rep if ps]
    return {"P1": mean([p["P1"] for p in allp]), "dev_P1": dev(per) if len(per) > 1 else 0.0, "per": per,
            "T": med([p["T"] for p in allp]), "thr": max(p["thr"] for p in allp)}


def empty_row(pid, kind, load, P, P_req, state):
    r = {k: None for k in cf.ROW_KEYS}
    r.update(id=pid, kind=kind, load=load, P=P, P_req=P_req, state=state,
             held_out=(kind == "matrix" and P == cf.HELD) or kind == "workload", data="ok")
    return r


def client_map(cases):
    """7.2's other-client verdict per counter or sensor case (None: proven)."""
    return {n: other_client(c["fd"], LAUNCHER_COMM if c["role"].get("load") == "launcher" else None)
            for n, c in cases.items() if c["role"]["kind"] in
            ("idle", "alu", "load", "ref", "L0", "L4", "workload") and c["passed"] and
            (c["role"]["kind"] != "load" or c["role"]["inst"] != "none") and
            (c["role"]["kind"] != "ref" or c["role"].get("br") == "A")}


def judge(cases, branch=None, states=None, vt=None, out=print, observed=None):
    """Returns (exit code, report dict with 'table'). observed: the cases of --observe runs
    (amendment 2's plan; reported, never judged, never in the table)."""
    rep = {"stops": [], "fails": [], "notes": [], "K": {}, "rows": [], "points": {}}
    kernel_log(cases, rep["stops"], rep["notes"])
    rep["counts"] = sampler_meta(cases, rep["fails"])
    # ---- the branch
    pcl = cases.get("pc-load-2000")
    if pcl is not None:
        br, why = decide_branch(pcl, rep["notes"])
        rep["notes"].append("branch (4.2.1): " + why)
        if br is None:
            br = branch
        elif branch and branch != br:
            raise InputError(f"--branch {branch}, but pc-load-2000 gives {br}")
    else:
        br = branch
    rep["branch"] = br
    rep["nb_alpha"] = NB_FAMILY / nb_series(br or "B")
    m20, p20 = nb_m(20, rep["nb_alpha"])
    rep["notes"].append(f"7.5 (amendment 1 B1, the family recounted by amendment 3 D2): at most "
                        f"{nb_series(br or 'B')} series, each at chance <= {rep['nb_alpha']:.3g}; a series of 20 "
                        f"fails when its {m20} largest deviations all lie in repetitions 10-19 (chance {p20:.3g})")
    if br:
        other = "B" if br == "A" else "A"
        wrong = [n for n, c in cases.items() if c["role"].get("br") == other]
        if wrong:
            raise InputError(f"branch {br}, but the runs hold branch {other}'s cases: {wrong[:3]}")
    oc = client_map(cases)
    rep["fdinfo"] = oc
    if vt is None:
        vt = vtable_load()
    run0b(cases, rep, br, oc, vt)
    # ---- the states
    if "idle-120s" in cases and "soak-2000-600s" in cases and not case_state(cases["idle-120s"]) \
            and not case_state(cases["soak-2000-600s"]):
        s0c = states_of(cases["idle-120s"]["temps"], cases["soak-2000-600s"]["temps"])
        rep["notes"].append("run 0c: T_idle {T_idle:.2f} C, T_max {T_max:.2f} C, dT {dT:.2f} C, "
                            "T_cold {T_cold:.2f}, T_hot {T_hot:.2f}".format(**s0c))
        if states and (abs(states["T_cold"] - s0c["T_cold"]) > 1e-9 or abs(states["T_hot"] - s0c["T_hot"]) > 1e-9):
            raise InputError(f"the states file ({states}) is not run 0c's ({s0c})")
        states = s0c
    rep["states"] = states
    points(cases, rep, br, oc, states)
    hcnt(rep)
    if observed:
        observe(observed, rep, br, states)
    table = {"format": cf.FORMAT, "f_rt_mhz": F_RT, "hcnt_class": rep["hcnt"]["class"],
             "rejected_counters": sorted(rep["rejected"]), "dT": states["dT"] if states else None,
             "points": rep["rows"]}
    rep["table"] = table
    try:
        ctx = cf.read_table(json.loads(json.dumps(table)))
        rep["q1"] = cf.q1_report(ctx)
    except cf.InputError as e:
        rep["q1"] = None
        rep["notes"].append(f"Q1 (amendment 3 D2, reported) not computed: char_fit refuses the table: {e}")
    report(rep, out)
    bad = rep["stops"] or rep["fails"] or any(r["data"].startswith("FAIL") for r in rep["rows"])
    return (1 if bad else 0), rep


KB2_CASES = ("kb-1000-g4096", "kb-1000-g8192", "kb-1000-g4096-cb", "kb-1000-g8192-cb")


def run0b(cases, rep, br, oc, vt):
    K, rej = rep["K"], set()
    rep["rejected"] = rej

    def usable(*names):
        for n in names:
            s = case_state(cases.get(n))
            if s:
                return s
            if oc.get(n):
                return f"{n}: {oc[n]}"
        return None
    # ---------------- K-a
    ka = {"name": "K-a"}
    need = ["pc-idle"] + ([f"pc-load-{P}" for P in (1000, 2000)] if br == "A" else
                          [f"ib-load-{P}-g{g}" for P in (1000, 2000) for g in (4096, 8192)])
    why = usable(*need) if br else "no branch"
    if why:
        ka["result"] = f"not judged: {why}"
    else:
        g, tg, q, dq, loaded = {}, {}, {}, {}, {}
        for P in (1000, 2000):
            if br == "A":
                c = cases[f"pc-load-{P}"]
                rr = [x for x in per_rep_rates(c, "GUI_ACTIVE") if x is not None]
                g[P], tg[P] = med(rr), dev(rr)
                qs = [r["q"] for r in c["load"]["reps"]]
                loaded[P] = {X: [x for x in per_rep_rates(c, X) if x is not None] for X in ("GUI_ACTIVE", "COUNT")}
            else:
                c4, c8 = cases[f"ib-load-{P}-g4096"], cases[f"ib-load-{P}-g8192"]
                sl = slope(c4, c8, "GUI_ACTIVE")
                g[P], tg[P] = sl["s"], sl["tol"]
                qs = [r["q"] for r in c4["load"]["reps"] + c8["load"]["reps"]]
                loaded[P] = {X: [r["pc"]["v"].get(X, 0) / (r["c1"] - r["c0"])
                                 for r in c4["load"]["reps"] + c8["load"]["reps"]] for X in ("GUI_ACTIVE", "COUNT")}
            q[P], dq[P] = med(qs), dev(qs)
        S = cases["pc-idle"]["pcs"]["samples"]
        if len(S) < 2:
            raise InputError("pc-idle: fewer than two samples")
        idle = {X: [(b["v"].get(X, 0) - a["v"].get(X, 0)) / (b["cp_s"] - a["cp_s"]) for a, b in zip(S, S[1:])]
                for X in ("GUI_ACTIVE", "COUNT")}
        if None in g.values():
            ka["result"] = "FAIL: the GUI_ACTIVE slope not defined (N or Y not growing)"
        else:
            e = abs((g[2000] / g[1000]) / (q[2000] / q[1000]) - 1)
            t = tg[2000] + tg[1000] + dq[2000] + dq[1000]
            below = all(max(idle["GUI_ACTIVE"]) < min(loaded[P]["GUI_ACTIVE"]) for P in (1000, 2000))
            ka.update(err=e, tol=t, rule=e <= t, idle_below=below,
                      info=(f"g(2000)/g(1000) {g[2000] / g[1000]:.6f} against q_H {q[2000] / q[1000]:.6f}: "
                            f"|R - 1| {e:.3g}, tolerance {t:.3g}; GUI_ACTIVE idle per-window max "
                            f"{max(idle['GUI_ACTIVE']):.4g}, loaded per-repetition min "
                            f"{min(min(loaded[P]['GUI_ACTIVE']) for P in (1000, 2000)):.4g}; COUNT idle "
                            f"{min(idle['COUNT']):.4g}..{max(idle['COUNT']):.4g} per CP tick (ticks at idle: "
                            f"{'yes' if max(idle['COUNT']) > 0 else 'no'}), loaded "
                            f"{min(min(loaded[P]['COUNT']) for P in (1000, 2000)):.4g}.."
                            f"{max(max(loaded[P]['COUNT']) for P in (1000, 2000)):.4g}"))
            if e <= t and below:
                ka["result"] = "PASS"
            else:
                ka["result"] = "FAIL: " + ", ".join(x for x, f in (("the rule", e > t), (
                    "the idle range not below the loaded one (must not move)", not below)) if f)
    if ka["result"].startswith("FAIL"):
        rej |= {"COUNT", "GUI_ACTIVE"}
    K["K-a"] = ka
    # ---------------- K-b (run 0b; its FAIL stays on record, amendment 3 D1)
    kb = {"name": "K-b", "cases": {}}
    meas = {}           # case -> [(measured, expected at n = 1)], or None
    lds_bad, judged_any = [], False
    for n, c in cases.items():
        r = c["role"]
        if not (r["kind"] == "alu" and not r["noclk"]) and not (r["kind"] == "load" and r["tag"] in ("ka", "kc1", "kc2") and r["inst"] != "none"):
            continue
        why = usable(n)
        if why:
            kb["cases"][n] = f"not judged: {why}"
            continue
        fma = r["kind"] == "alu" or r["blob"] == "alu_aco_clock"
        if r["kind"] == "load" and r["inst"] == "ib":
            ms = [(x["pc"]["v"].get("INSTS_VALU", 0), r["groups"] * V(vt, r["blob"], r["iters"]))
                  for x in c["load"]["reps"]]
            lds = sum(x["pc"]["v"].get("INSTS_LDS", 0) for x in c["load"]["reps"])
        else:
            S = c["pcs"]["samples"]
            if r["kind"] == "alu":
                reps = c["alu"]["reps"]
                lo, hi = reps[0]["c0"], reps[-1]["c1"]
                e1 = len(reps) * c["alu"]["groups"] * V(vt, "alu_aco_clock", r["iters"])
            else:
                reps = c["load"]["reps"]
                lo, hi = reps[0]["g0"], reps[-1]["g1"]
                e1 = len(reps) * (r["groups"] * V(vt, r["blob"], r["iters"]) + 2 * V(vt, r["blob"], 1))
            if not (S and S[0]["cp_e"] < lo and S[-1]["cp_s"] > hi):
                kb["cases"][n] = "FAIL: the sampler did not cover the case (first sample after the first " \
                                 "dispatch, or the last before the last)"
                meas[n] = None
                continue
            ms = [(S[-1]["v"].get("INSTS_VALU", 0) - S[0]["v"].get("INSTS_VALU", 0), e1)]
            lds = S[-1]["v"].get("INSTS_LDS", 0) - S[0]["v"].get("INSTS_LDS", 0)
        meas[n] = ms
        judged_any = True
        if fma and lds != 0:
            lds_bad.append(f"{n}: INSTS_LDS {lds}")
    ci = cases.get("pc-idle")
    why = usable("pc-idle")
    idle_valu = None
    if not why:
        S = ci["pcs"]["samples"]
        idle_valu = S[-1]["v"].get("INSTS_VALU", 0) - S[0]["v"].get("INSTS_VALU", 0)
    ns = [nn for nn in (1, 2) if all(m is not None and all(a == nn * e for a, e in m) for m in meas.values())]
    for n, m in meas.items():
        if m is not None:
            kb["cases"][n] = kb_case_text(m)
    kb["n"] = ns[0] if len(ns) == 1 else None
    kb["idle_valu"] = idle_valu
    kb["lds"] = lds_bad
    if not judged_any:
        kb["result"] = "not judged: no case with its precondition shown"
    else:
        fl = []
        if any(m is None for m in meas.values()):
            fl.append("a case's sampler coverage")
        if len(ns) != 1:
            fl.append("no single n in {1, 2} gives every count exactly")
        if lds_bad:
            fl.append("INSTS_LDS not 0 in the FMA kernel")
        if idle_valu is None:
            fl.append(f"the idle control not judged ({why})")
        elif idle_valu != 0:
            fl.append(f"INSTS_VALU {idle_valu} in the idle window")
        kb["result"] = "PASS" if not fl else "FAIL: " + "; ".join(fl)
    K["K-b"] = kb
    # ---------------- K-b' (run 0b', amendment 3 D1)
    K["K-b'"] = kb2 = kb_prime(cases, vt, usable)
    if kb2["result"].startswith("FAIL") or (kb["result"].startswith("FAIL") and kb2["result"] != "PASS"):
        rej |= {"INSTS_VALU", "INSTS_LDS"}
    # ---------------- K-c
    kc = {"name": "K-c"}

    def per_dispatch(n, kind):
        c = cases[n]
        reps = c["alu"]["reps"] if kind == "alu" else c["load"]["reps"]
        v = [x for x in bracket_counts(c["pcs"], [(r["c0"], r["c1"]) for r in reps], "REQ") if x is not None]
        m = [x for x in bracket_counts(c["pcs"], [(r["c0"], r["c1"]) for r in reps], "MISS") if x is not None]
        return v, m
    why = usable("pc-mem-1x", "pc-mem-2x", "pc-alu-4096-1000", "pc-alu-8192-1000")
    if why:
        kc["result"] = f"not judged: {why}"
    else:
        r1, m1 = per_dispatch("pc-mem-1x", "load")
        r2, m2 = per_dispatch("pc-mem-2x", "load")
        f4, _ = per_dispatch("pc-alu-4096-1000", "alu")
        f8, _ = per_dispatch("pc-alu-8192-1000", "alu")
        few = [n for n, v in (("pc-mem-1x", r1), ("pc-mem-2x", r2), ("pc-alu-4096-1000", f4),
                              ("pc-alu-8192-1000", f8)) if len(v) < 3]
        if few:
            kc["result"] = f"not judged: fewer than 3 dispatches attributable to bracketing samples in {few}"
        else:
            e = abs(med(r2) / (2 * med(r1)) - 1)
            t = dev(r1) + dev(r2)
            ef = abs(med(f8) / med(f4) - 1) if med(f4) else float("inf")
            tf = dev(f4) + dev(f8)
            # amendment 3: the signed difference is reported (a constant per dispatch does not double)
            kc.update(info=(f"REQ per dispatch 1x {med(r1):.6g}, 2x {med(r2):.6g}: |2x / (2 x 1x) - 1| {e:.3g}, "
                            f"tolerance {t:.3g}; 2x - 2 x 1x {med(r2) - 2 * med(r1):+.0f} and 2x - 1x "
                            f"{med(r2) - med(r1):.0f} per dispatch (medians); MISS / REQ 1x "
                            f"{sum(m1) / max(sum(r1), 1):.4g}, 2x {sum(m2) / max(sum(r2), 1):.4g}; FMA REQ iters 4096 "
                            f"{med(f4):.6g}, 8192 {med(f8):.6g}: |R - 1| {ef:.3g}, tolerance {tf:.3g}"))
            fl = [x for x, f in (("REQ does not double with the bytes", e > t),
                                 ("the FMA kernel's REQ moves with iters (must not move)", ef > tf)) if f]
            kc["result"] = "PASS" if not fl else "FAIL: " + "; ".join(fl)
    K["K-c"] = kc
    # ---------------- K-c' (amendment 3 section 7, decided 2026-11-30)
    K["K-c'"] = kc2 = kc_prime(cases, usable)
    if kc2["result"].startswith("FAIL") or (kc["result"].startswith("FAIL") and kc2["result"] != "PASS"):
        rej.add("REQ")
    # ---------------- K-d (reported)
    kd = {"name": "K-d"}
    why = usable("pc-alu-4096-1000", "pc-alu-4096-noclk")
    if why:
        kd["result"] = f"not reported: {why}"
    else:
        tot = {}
        for n in ("pc-alu-4096-1000", "pc-alu-4096-noclk"):
            S = cases[n]["pcs"]["samples"]
            tot[n] = {X: S[-1]["v"][X] - S[0]["v"][X] for X in sorted(S[0]["v"])}
        kd["result"] = "reported: " + "; ".join(
            f"{X} {tot['pc-alu-4096-1000'][X]} / {tot['pc-alu-4096-noclk'].get(X)}" for X in tot["pc-alu-4096-1000"])
    K["K-d"] = kd


def kb_case_text(m):
    """K-b's line for one case (amendment 3: the in-IB cases' counts summed over every dispatch, with
    the excess over n = 1 per dispatch; run 0b's report printed the first dispatch only)."""
    a, e = sum(x for x, _ in m), sum(y for _, y in m)
    bad = [1 for x, y in m if x not in (y, 2 * y)]
    if len(m) == 1:
        return f"measured {a}, V-expected {e} (n = 1)" + ("; neither n = 1 nor 2" if bad else "")
    ex = [x - y for x, y in m]
    return (f"summed over {len(m)} dispatches: measured {a}, V-expected {e} (n = 1); per dispatch excess over n = 1 "
            f"min {min(ex)}, median {med(ex):g}, max {max(ex)}" + (f"; {len(bad)} of {len(m)} dispatches neither "
                                                                    f"n = 1 nor 2" if bad else ""))


def kb_prime(cases, vt, usable):
    """K-b' (amendment 3 D1), on run 0b' (FMA kernel, iters 65536, 1000 MHz, in-IB counting):
      slope:     med N(8192) - med N(4096) = n (8192 - 4096) V(65536) exactly, n the one of {1, 2}
                 (the leftover of the brackets is a constant per dispatch and cancels);
      control:   with --count-brackets every load dispatch's N = n G V(65536) exactly, at both grids,
                 and every bracket window holds n V(1), repetition 0's opening bracket excepted
                 (reported: it holds what ran uncounted before the case);
      mechanism: without it, every load dispatch of repetitions 1-19 holds exactly 2 n V(1) beyond
                 n G V(65536) (the two bracket waves since the previous window); repetition 0 reported;
      must not move: INSTS_LDS 0 in every dispatch and bracket window of the four cases, and
                 INSTS_VALU 0 over 0b2-pc-idle.
    Tolerance 0 throughout; the precondition (no other client, 7.2) as K-b's."""
    kb2 = {"name": "K-b'"}
    why = usable("0b2-pc-idle", *KB2_CASES)
    if why:
        kb2["result"] = "not judged: " + (why[len("not judged: "):] if why.startswith("not judged: ") else why)
        return kb2
    V65, V1 = V(vt, "alu_aco_clock", 65536), V(vt, "alu_aco_clock", 1)
    reps = {n: cases[n]["load"]["reps"] for n in KB2_CASES}
    G = {n: cases[n]["role"]["groups"] for n in KB2_CASES}
    N = {n: [r["pc"]["v"].get("INSTS_VALU", 0) for r in reps[n]] for n in KB2_CASES}
    dN = med(N["kb-1000-g8192"]) - med(N["kb-1000-g4096"])
    ns = [x for x in (1, 2) if dN == x * 4096 * V65]
    n = ns[0] if ns else None
    fl, info = [], [f"slope: med N(8192) - med N(4096) = {dN:.0f}, n (8192 - 4096) V(65536) = "
                    f"{4096 * V65} (n = 1) / {2 * 4096 * V65} (n = 2)"]
    if n is None:
        fl.append("the slope is not n (8192 - 4096) V(65536) for n 1 or 2")
        n = 1                                   # the rest is reported against n = 1
    kb2["n"] = n if ns else None
    for nm in ("kb-1000-g4096-cb", "kb-1000-g8192-cb"):
        ex = [x - n * G[nm] * V65 for x in N[nm]]
        bw = [(k, j, (r["bpc"][j] or {}).get("v", {}).get("INSTS_VALU")) for k, r in enumerate(reps[nm])
              for j in (0, 1)] if all(r.get("bpc") for r in reps[nm]) else None
        if bw is None:
            fl.append(f"{nm}: the bracket windows not recorded (--count-brackets' kind 9)")
            continue
        badb = [(k, j, v) for k, j, v in bw if (k, j) != (0, 0) and v != n * V1]
        info.append(f"control {nm}: load excess over n G V(65536) per dispatch {sorted(set(ex))}; bracket windows "
                    f"{len(bw) - 1 - len(badb)} of {len(bw) - 1} at n V(1) = {n * V1}, repetition 0's opening "
                    f"{bw[0][2]}")
        if any(ex):
            fl.append(f"control: {nm}: a load dispatch's INSTS_VALU not n G V(65536) ({sum(1 for x in ex if x)} of "
                      f"{len(ex)})")
        if badb:
            fl.append(f"control: {nm}: a bracket window not n V(1) (first: repetition {badb[0][0]} bracket "
                      f"{badb[0][1]}: {badb[0][2]})")
    for nm in ("kb-1000-g4096", "kb-1000-g8192"):
        ex = [x - n * G[nm] * V65 for x in N[nm]]
        info.append(f"mechanism {nm}: excess per dispatch repetition 0 {ex[0]}, repetitions 1-{len(ex) - 1} "
                    f"{sorted(set(ex[1:]))} (2 n V(1) = {2 * n * V1})")
        if any(x != 2 * n * V1 for x in ex[1:]):
            fl.append(f"mechanism: {nm}: a repetition 1-19 excess not 2 n V(1)")
    lds = [nm for nm in KB2_CASES if any(r["pc"]["v"].get("INSTS_LDS", 0) for r in reps[nm]) or
           any((b or {}).get("v", {}).get("INSTS_LDS", 0) for r in reps[nm] for b in (r.get("bpc") or ()))]
    if lds:
        fl.append(f"INSTS_LDS not 0 in the FMA kernel ({lds})")
    S = cases["0b2-pc-idle"]["pcs"]["samples"]
    iv = S[-1]["v"].get("INSTS_VALU", 0) - S[0]["v"].get("INSTS_VALU", 0)
    info.append(f"idle INSTS_VALU {iv}")
    if iv:
        fl.append(f"INSTS_VALU {iv} in the idle window")
    kb2["info"] = "; ".join(info)
    kb2["result"] = "PASS" if not fl else "FAIL: " + "; ".join(fl)
    return kb2


def kc_prime(cases, usable):
    """K-c' (amendment 3 section 7): the memory kernel in-IB at 4096 groups, iters 32768 / 65536 /
    131072 (run 0b'), N(i) the median REQ per dispatch over the 20 dispatches:
      rule:    |N(131072) - 3 N(65536) + 2 N(32768)| <= dev(131072) N(131072) + 3 dev(65536) N(65536)
               + 2 dev(32768) N(32768), i.e. N(131072) - N(65536) = 2 [N(65536) - N(32768)] within the
               sum of the three medians' own spreads weighted by their coefficients (1, -3, 2): a
               constant per wave or per dispatch cancels; 0 when the counts are deterministic;
      control: K-c's doubling on the same cases, |N(131072) - 2 N(65536)| <= dev(131072) N(131072) +
               2 dev(65536) N(65536), must fail (the constant K-c could not see is seen);
      growth:  N(32768) < N(65536) < N(131072).
    MISS / REQ reported. K-b's precondition (7.2) for every case, else not judged."""
    kc2 = {"name": "K-c'"}
    names = [f"kc-1000-i{it}" for it in KC2_ITERS]
    why = usable(*names)
    if why:
        kc2["result"] = "not judged: " + (why[len("not judged: "):] if why.startswith("not judged: ") else why)
        return kc2
    N, D, M = {}, {}, {}
    for it, nm in zip(KC2_ITERS, names):
        v = [r["pc"]["v"].get("REQ", 0) for r in cases[nm]["load"]["reps"]]
        m = [r["pc"]["v"].get("MISS", 0) for r in cases[nm]["load"]["reps"]]
        N[it], D[it], M[it] = med(v), dev(v), sum(m) / max(sum(v), 1)
    a, b, c = N[32768], N[65536], N[131072]
    E, tol = c - 3 * b + 2 * a, D[131072] * c + 3 * D[65536] * b + 2 * D[32768] * a
    Ec, tolc = c - 2 * b, D[131072] * c + 2 * D[65536] * b
    kc2["info"] = (f"REQ per dispatch {a:.0f} / {b:.0f} / {c:.0f}; N(131072) - 3 N(65536) + 2 N(32768) = {E:+.0f}, "
                   f"tolerance {tol:.3g}; control |N(131072) - 2 N(65536)| = {abs(Ec):.0f} against {tolc:.3g}; "
                   f"MISS / REQ {M[32768]:.4g} / {M[65536]:.4g} / {M[131072]:.4g}")
    fl = []
    if not a < b < c:
        fl.append("REQ not growing with iters")
    if abs(E) > tol:
        fl.append("N(131072) - N(65536) is not 2 [N(65536) - N(32768)]")
    if abs(Ec) <= tolc:
        fl.append("the control (K-c's doubling) passes: not discriminating")
    kc2["result"] = "PASS" if not fl else "FAIL: " + "; ".join(fl)
    return kc2


def wq_of(cases, run, P, st, br):
    """W_q(P, state): the largest |q_L(i) / q_L(j) - 1| over the run's ref cases of that clock and state."""
    qs = []
    for n, c in cases.items():
        r = c["role"]
        if r["kind"] == "ref" and r.get("run") == run and r.get("state") == st and r.get("br") == br \
                and not case_state(c) and r["P"] == P:
            qs.append(med(c["q"]))
    if len(qs) < 2:
        return None
    return max(abs(a / b - 1) for a in qs for b in qs)


def cold_check(cases, states, wname):
    """7.3 (amendment 3 D2): the point's wait case passed and its last read at or below T_cold; None
    or the reason the point is not judged."""
    if states is None:
        return "not judged: no temperature states (run 0c or char_states.env missing)"
    c = cases.get(wname)
    s = case_state(c)
    if s:
        return s if s.startswith("FAIL") else f"not judged: 7.3: {wname}: {s[len('not judged: '):]}"
    if not c.get("temps"):
        return f"not judged: 7.3: {wname} read no temperature"
    T = c["temps"][-1][1]
    if T > states["T_cold"]:
        return f"not judged: 7.3: {wname} ended at {T:.2f} C, above T_cold {states['T_cold']:.2f} C"
    return None


def sensor(cases, rep, br, oc, states, key, run, P, L, st, rowkind, obs=False):
    """One sensor point (L1-L3, or the offset / repeat / soaked rows): its row, its extra. obs: an
    observation of amendment 2's plan (7.3 and 7.5 not applied, nothing counted)."""
    off = rowkind == "offset"
    Preq = P + OFFSET_K[P] if off else P
    tag = "off" if off else st
    pid = {"matrix": f"{L}-{P}-{st}", "offset": f"L1-{Preq}-cold", "repeat": f"{L}-1000b-cold",
           "soak": f"L1-{P}-soak"}[rowkind]
    row = empty_row(pid, rowkind, L, P, Preq, "soaked" if rowkind == "soak" else "cold" if off else st)
    refn = f"r{run}-ref-{L}-{tag}-{br}"
    lds = [f"r{run}-{L}-{tag}-A"] if br == "A" else [f"r{run}-{L}-{tag}-g4096", f"r{run}-{L}-{tag}-g8192"]
    pre = [f"r{run}-soak"] if rowkind == "soak" else []
    why = next((s for s in (case_state(cases.get(n)) for n in pre + [refn] + lds) if s), None)
    if why:
        row["data"] = why
        return row, None
    ref = cases[refn]
    lc = [cases[n] for n in lds]
    reps = [r for c in lc for r in c["load"]["reps"]]
    ser = {"q_L": ref["q"], "q_H": [r["q"] for r in lc[0]["load"]["reps"]]}
    if len(lc) > 1:
        ser["q_H 8192"] = [r["q"] for r in lc[1]["load"]["reps"]]
    ps = pairs_stats([r["under"] for c in lc for r in c["load"]["reps"]])
    ser["P1"] = [mean([p["P1"] for p in r["under"]]) for r in lc[0]["load"]["reps"]]
    if len(lc) > 1:
        ser["P1 8192"] = [mean([p["P1"] for p in r["under"]]) for r in lc[1]["load"]["reps"]]
    qh = [r["q"] for r in reps]
    row.update(P1=ps["P1"], dev_P1=ps["dev_P1"], q_H=med(qh), dev_q_H=dev(qh), q_L=med(ref["q"]),
               dev_q_L=dev(ref["q"]), GfxTemperature=ps["T"], ThrottlerStatus=ps["thr"])
    if rowkind == "soak":
        # amendment 3 D2: a description, not a training point: no counters, no 7.5, no 7.3; W_q the run's
        # cold refs at P (reported beside it)
        row["W_q"] = wq_of(cases, run, P, "cold", br)
        s = cases[f"r{run}-soak"].get("temps") or []
        rep["notes"].append(f"{pid}: the soak's last read {s[-1][1]:.2f} C" if s else f"{pid}: the soak read no "
                            "temperature")
        o = [oc.get(n) for n in lds + ([refn] if br == "A" else []) if oc.get(n)]
        if o:
            row["data"] = "not judged: 7.2: " + o[0]
        return row, None
    if rowkind == "matrix":
        row["W_q"] = wq_of(cases, run, P, st, br)
        if row["W_q"] is None:
            row["data"] = "not judged: W_q: fewer than two ref cases of this clock and state passed"
            return row, None
    tolc = {}
    fails = []
    if br == "A":
        for r in reps:
            if not windows(lc[0]["pcs"], r["w0"], r["w1"]):
                fails.append("7.2 A: a repetition without a sample window under load")
                break
        if not fails:
            for X in TC:
                rr = per_rep_rates(lc[0], X)
                row["c_" + X], tolc[X] = med(rr), dev(rr)
                if X == "COUNT" and any(rr):        # amendment 1 B1: the rates whose dev is a tolerance
                    ser["rate " + X] = rr
    else:
        lt, tadd = launch_tail(lc[0], lc[1], tail_in_tol=L == "L3")
        if lt:
            fails.append("7.2 B: " + lt)
        elif L == "L3":
            rep["notes"].append(f"{pid}: amendment 3 D4: the tail's difference adds {tadd:.3g} to every slope's tolerance")
        for X in TC:
            sl = slope(lc[0], lc[1], X)
            if not sl["ok"]:
                fails.append("7.2 B: " + sl["why"])
                continue
            row["c_" + X], tolc[X] = sl["s"], sl["tol"] + (tadd or 0.0)
            if X == "COUNT" and (any(sl["N4"]) or any(sl["N8"])):     # amendment 1 B1
                ser["N4 " + X], ser["N8 " + X] = sl["N4"], sl["N8"]
        ser["Y4"] = [r["c1"] - r["c0"] for r in lc[0]["load"]["reps"]]
        ser["Y8"] = [r["c1"] - r["c0"] for r in lc[1]["load"]["reps"]]
    if not obs:
        nb = nb_judge(rep, pid, ser, rep["nb_alpha"])
        if nb:
            fails.append(nb)
    if row.get("c_COUNT") and row["q_H"]:
        row["C_COUNT"] = row["c_COUNT"] / row["q_H"]
        row["C_GUI_ACTIVE"] = (row["c_GUI_ACTIVE"] or 0) / row["q_H"]
    if fails:
        row["data"] = "FAIL: " + fails[0]
        return row, None
    o = [oc.get(n) for n in lds + ([refn] if br == "A" else []) if oc.get(n)]
    if o:
        row["data"] = "not judged: 7.2: " + o[0]
        return row, None
    if not obs:
        wname = {"matrix": f"r{run}-wait-{L}", "offset": f"r{run}-wait-off", "repeat": f"r{run}-wait-{L}"}[rowkind]
        sw = cold_check(cases, states, wname)
        if sw:
            row["data"] = sw
            return row, None
    return row, {"tol_c": tolc}


def cp_of(fit, t):
    a, k, _ = fit
    return (t - a) / k


def plain(cases, rep, br, oc, states, run, P, L, st, obs=False):
    """L0 / L4 at (P, state): the sampler's windows and the pairs."""
    row = empty_row(f"{L}-{P}-{st}", "matrix", L, P, P, st)
    nm, refn = f"r{run}-{L}-{st}", f"r{run}-ref-{L}-{st}-{br}"
    why = next((s for s in (case_state(cases.get(n)) for n in (refn, nm)) if s), None)
    if why:
        row["data"] = why
        return row
    c, ref = cases[nm], cases[refn]
    S = c["pcs"]
    fit = fit_line(S)
    if fit is None or not c["pairs"]:
        row["data"] = "FAIL: 7.2: too few samples or no pair"
        return row
    if L == "L4":
        fr = c["frames"]
        if len(fr) < 21:
            row["data"] = "FAIL: overdraw wrote fewer than 21 frames"
            return row
        khz = S["khz"]
        lo, hi = fr[10][0] * khz / 1e6, fr[-11][1] * khz / 1e6      # frames 10 .. F-10, ns -> CP ticks
    else:
        lo, hi = cp_of(fit, c["pairs"][0]["t0"]), cp_of(fit, c["pairs"][-1]["t1"])
    ws = windows(S, lo, hi)
    pairs = [p for p in c["pairs"] if lo <= cp_of(fit, p["t0"]) and cp_of(fit, p["t1"]) <= hi]
    if not ws:
        row["data"] = f"FAIL: 7.2: no sample window inside the {'frames 10 .. F-10' if L == 'L4' else 'pairs'}"
        return row
    if not pairs:
        row["data"] = "FAIL: no pair inside the frames 10 .. F-10"
        return row
    p1 = [p["P1"] for p in pairs]
    # amendment 3 D3: P1 the mean of the pairs; dev_P1 over the pairs (amendment 1 B18)
    row.update(P1=mean(p1), dev_P1=dev(p1), q_L=med(ref["q"]), dev_q_L=dev(ref["q"]),
               W_q=wq_of(cases, run, P, st, br), GfxTemperature=med([p["T"] for p in pairs]),
               ThrottlerStatus=max(p["thr"] for p in pairs))
    if row["W_q"] is None:
        row["data"] = "not judged: W_q: fewer than two ref cases of this clock and state passed"
        return row
    for X in TC:
        row["c_" + X] = wrate(ws, X)
    if not obs:
        nb = nb_judge(rep, row["id"], {"q_L": ref["q"], "P1 (pairs)": p1}, rep["nb_alpha"])
        if nb:
            row["data"] = "FAIL: " + nb
            return row
    o = oc.get(nm)
    if o:
        row["data"] = "not judged: 7.2: " + o
        return row
    row["data"] = "ok" if obs else (cold_check(cases, states, f"r{run}-wait-{L}") or "ok")
    return row


def workload(cases, rep, oc, wl, P):
    """A workload row (runs 5, 6): the sampler's 1 s windows and the pairs; q_L from the two refs
    around the case (amendment 1 A17): q_L the median of their 40 repetitions, dev_q_L their dev,
    W_q = |q_L(before) / q_L(after) - 1|. A window's P1 is the mean of its pairs (amendment 3 D3)."""
    row = empty_row(f"{wl}-{P}", "workload", wl, P, P, None)
    nm = f"{wl}-{P}"
    c = cases.get(nm)
    refs = [f"r{WL_RUN[wl]}-ref-{P}-{x}" for x in ("a", "b")]
    why = next((s for s in (case_state(cases.get(n)) for n in [nm] + refs) if s), None)
    if why:
        row["data"] = why
        return row
    qa, qb = cases[refs[0]]["q"], cases[refs[1]]["q"]
    row.update(q_L=med(qa + qb), dev_q_L=dev(qa + qb), W_q=abs(med(qa) / med(qb) - 1))
    nb = nb_judge(rep, row["id"], {"q_L before": qa, "q_L after": qb}, rep["nb_alpha"])
    if nb:
        row["data"] = "FAIL: " + nb
        return row
    S = c["pcs"]
    fit = fit_line(S)
    if fit is None:
        row["data"] = "FAIL: too few samples"
        return row
    rep["notes"].append(f"{nm}: CLOCK_MONOTONIC on the CP line, {1e3 / fit[1]:.4f} MHz, largest residual "
                        f"{fit[2] / 1e3:.1f} us")
    if fit[2] > WL_FIT_NS:
        row["data"] = (f"FAIL: CLOCK_MONOTONIC's fit on the CP line misses by {fit[2] / 1e6:.1f} ms, more than half "
                       f"the pairs' gap (amendment 1 B19)")
        return row
    W = S["khz"] * 1000                                 # 1 s in CP ticks
    s = S["samples"]
    t0 = s[0]["cp_s"]
    wins = []
    for j in range(int((s[-1]["cp_s"] - t0) // W) + 1):
        lo, hi = t0 + j * W, t0 + (j + 1) * W
        ss = [x for x in s if lo <= x["cp_s"] < hi]
        pp = [p for p in c["pairs"] if lo <= cp_of(fit, p["t0"]) and cp_of(fit, p["t1"]) < hi]
        if len(ss) < 2 or not pp:
            continue
        a, b = ss[0], ss[-1]
        w = {"P1": mean([p["P1"] for p in pp])}
        for X in ("INSTS_VALU", "INSTS_LDS", "INSTS_EXP", "REQ", "COUNT"):
            w["c_" + X] = (b["v"].get(X, 0) - a["v"].get(X, 0)) / (b["cp_s"] - a["cp_s"])
        if w["c_COUNT"] <= 0:
            continue                    # char_fit's window needs c_COUNT > 0
        wins.append(w)
    row["windows"] = wins
    if len(wins) < 2:
        row["data"] = "FAIL: fewer than two 1 s windows with samples and pairs"
        return row
    o = oc.get(nm)
    if o:
        row["data"] = "not judged: 7.2: " + o
    return row


def points(cases, rep, br, oc, states):
    rows, extra = rep["rows"], {}
    if br is None:
        rep["notes"].append("no branch (run 0b absent and no --branch): runs 1-4 not read")
    for run, P in ((1, 1000), (2, 2000), (3, 1500)):
        for L in ("L0", "L1", "L2", "L3", "L4"):
            if br is None:
                r, x = empty_row(f"{L}-{P}-cold", "matrix", L, P, P, "cold"), None
                r["data"] = "not judged: no branch"
            elif L in SENSOR:
                r, x = sensor(cases, rep, br, oc, states, None, run, P, L, "cold", "matrix")
            else:
                r, x = plain(cases, rep, br, oc, states, run, P, L, "cold"), None
            rows.append(r)
            if x:
                extra[r["id"]] = x
        if br:
            r, _ = sensor(cases, rep, br, oc, states, None, run, P, "L1", "cold", "offset")
        else:
            r = empty_row(f"L1-{P + OFFSET_K[P]}-cold", "offset", "L1", P, P + OFFSET_K[P], "cold")
            r["data"] = "not judged: no branch"
        rows.append(r)
        if P == 2000:           # amendment 3 D2: the soaked description point
            if br:
                r, _ = sensor(cases, rep, br, oc, states, None, run, P, "L1", "soak", "soak")
            else:
                r = empty_row("L1-2000-soak", "soak", "L1", P, P, "soaked")
                r["data"] = "not judged: no branch"
            rows.append(r)
    for L in ("L1", "L3"):
        if br:
            r, _ = sensor(cases, rep, br, oc, states, None, 4, 1000, L, "cold", "repeat")
        else:
            r = empty_row(f"{L}-1000b-cold", "repeat", L, 1000, 1000, "cold")
            r["data"] = "not judged: no branch"
        rows.append(r)
    for wl in ("titleD", "launcher"):
        for P in (1000, 2000):
            rows.append(workload(cases, rep, oc, wl, P))
    rep["extra"] = extra


def observe(cases, rep, br, states):
    """Amendment 3: a run of amendment 2's plan seen before amendment 3 (run 1-B) read and reported:
    its points with the same functions, 7.3 and 7.5 not applied, never in the table or the classes."""
    obs = {"rows": [], "notes": [], "stops": []}
    kernel_log(cases, obs["stops"], obs["notes"])
    oc = client_map(cases)
    tmp = {"notes": obs["notes"], "nb_alpha": rep["nb_alpha"]}
    brs = {c["role"].get("br") for c in cases.values()} - {None}
    b = br or (brs.pop() if len(brs) == 1 else None)
    if b is None:
        obs["notes"].append("no branch: the observed runs not read")
    else:
        for run, P in ((1, 1000), (2, 2000), (3, 1500)):
            if not any(c["role"].get("run") == run for c in cases.values()):
                continue
            for st in ("cold", "hot"):
                for L in ("L0", "L1", "L2", "L3", "L4"):
                    if L in SENSOR:
                        r, _ = sensor(cases, tmp, b, oc, states, None, run, P, L, st, "matrix", obs=True)
                    else:
                        r = plain(cases, tmp, b, oc, states, run, P, L, st, obs=True)
                    obs["rows"].append(r)
            r, _ = sensor(cases, tmp, b, oc, states, None, run, P, "L1", "cold", "offset", obs=True)
            obs["rows"].append(r)
    rep["observed"] = obs


def hcnt(rep):
    """8.3: C_COUNT one constant over the sensor points; the control with q_L must fail at L1 2000."""
    pts = [r for r in rep["rows"] if r["kind"] == "matrix" and r["load"] in SENSOR and r["data"] == "ok"]
    h = {"points": len(pts)}
    rep["hcnt"] = h
    if "COUNT" in rep["rejected"]:
        h["class"], h["why"] = "NOT A CLOCK", "COUNT rejected by K-a (not used)"
        return
    if len(pts) < 2:
        h["class"], h["why"] = "NOT A CLOCK", f"not shown: {len(pts)} sensor point(s) judged"
        return

    def rule(qk, dk):
        C = {r["id"]: r["c_COUNT"] / r[qk] for r in pts}
        M = med(list(C.values()))
        res = {}
        for r in pts:
            t = rep["extra"][r["id"]]["tol_c"]["COUNT"] + r[dk] + (r["W_q"] or 0)
            res[r["id"]] = (abs(C[r["id"]] / M - 1), t)
        return res
    main, ctl = rule("q_H", "dev_q_H"), rule("q_L", "dev_q_L")
    bad = {k: v for k, v in main.items() if v[0] > v[1]}
    h["rule"] = not bad
    c = ctl.get("L1-2000-cold")
    h["control"] = None if c is None else c[0] > c[1]
    h["info"] = (f"worst |C/med - 1| against its tolerance: "
                 + ", ".join(f"{k} {e:.3g}/{t:.3g}" for k, (e, t) in sorted(main.items(), key=lambda kv: -kv[1][0] / max(kv[1][1], 1e-300))[:3])
                 + (f"; control at L1-2000-cold {c[0]:.3g} against {c[1]:.3g}" if c else "; control point not judged"))
    if bad:
        h["class"], h["why"] = "NOT A CLOCK", f"the rule fails at {sorted(bad)}"
    elif h["control"] is None:
        h["class"], h["why"] = "NOT A CLOCK", "not shown: the control's point L1-2000-cold not judged"
    elif not h["control"]:
        h["class"], h["why"] = "NOT A CLOCK", "not shown: the control (q_L in place of q_H) passes: not discriminating"
    else:
        h["class"], h["why"] = "COUNTER CLOCK", "the rule passes and its control fails"


def row_text(r):
    return f"{r['id']}: {r['data']}" + (f" (P1 {r['P1']:.3f} W mean, T {r['GfxTemperature']:.2f} C, "
                                         f"ThrottlerStatus {r['ThrottlerStatus']})"
                                         if r["P1"] is not None and r["GfxTemperature"] is not None else "")


def report(rep, out):
    for s in rep["stops"]:
        out(f"STOP {s}")
    for f in rep["fails"]:
        out(f"FAIL {f}")
    for n in rep["notes"]:
        out(f"note: {n}")
    out(f"branch: {rep['branch'] or 'not decided'}")
    for n, w in sorted(rep["fdinfo"].items()):
        if w:
            out(f"7.2 {n}: {w}")
    for k in ("K-a", "K-b", "K-b'", "K-c", "K-c'", "K-d"):
        x = rep["K"][k]
        out(f"{k}: {x['result']}" + (f" ({x['info']})" if x.get("info") else ""))
        if k == "K-b":
            out(f"  n = {x.get('n')}; idle INSTS_VALU {x.get('idle_valu')}; " + "; ".join(f"{c}: {v}" for c, v in sorted(x["cases"].items())))
    out(f"rejected counters: {sorted(rep['rejected']) or 'none'}")
    for r in rep["rows"]:
        out("point " + row_text(r))
    h = rep["hcnt"]
    out(f"H-cnt: {h['class']} ({h['why']})" + (f"; {h['info']}" if h.get("info") else ""))
    q = rep.get("q1")
    if q:
        out(f"Q1 (char_fit.q1_report): {q['cls']}")
        for s in q["lines"]:
            out("  " + s)
    ob = rep.get("observed")
    if ob:
        out("observation (amendment 3: a run of amendment 2's plan seen before amendment 3's rules; not judged, "
            "not in the table):")
        for s in ob["stops"]:
            out(f"  kernel log: {s}")
        for n in ob["notes"]:
            out(f"  note: {n}")
        for r in ob["rows"]:
            out("  " + row_text(r))


# ================================================================ CLI
def main(argv):
    if argv == ["--selftest"]:
        return selftest()
    if argv == ["--plan"]:
        sys.stdout.flush()
        sys.stdout.buffer.write(render_plan().encode("utf-8"))   # LF on every platform
        return 0
    if len(argv) == 2 and argv[0] == "--plan-check":
        got = open(argv[1], encoding="utf-8", newline="").read()
        if got != render_plan():
            want = render_plan().splitlines()
            have = got.splitlines()
            i = next((k for k in range(min(len(want), len(have))) if want[k] != have[k]), min(len(want), len(have)))
            print(f"FAIL: {argv[1]} is not char_judge.py --plan's output (first difference at line {i + 1})")
            return 1
        cases, runs = model()
        print(f"ok: {argv[1]} is char_judge.py --plan's output: {len(cases)} cases, {len(runs)} stated runs")
        return 0
    if len(argv) == 2 and argv[0] in ("--vcount-write", "--vcount-check"):
        try:
            got = {n: vcount_blob(n) for n in VBLOBS}
        except NotCountable as e:
            print(f"FAIL: V(i) not countable: {e}")
            return 1
        for n, e in got.items():
            print(f"[info] {n}: V(i) = {e['valu_per_iter']} i + {e['valu_fixed']} (sha256 {e['sha256'][:16]}...)")
        doc = {"format": "ariel-vcount-1", "source": "tests/perf/aco/<name>.bin, llvm-mc gfx1013 wave64 "
               "(char_judge.py --vcount-write)", "blobs": got}
        if argv[0] == "--vcount-write":
            with open(argv[1], "w", encoding="utf-8", newline="\n") as f:
                json.dump(doc, f, indent=2, sort_keys=True)
                f.write("\n")
            print(f"written: {argv[1]}")
            return 0
        try:
            have = json.load(open(argv[1], encoding="utf-8"))
        except (OSError, ValueError) as e:
            print(f"FAIL: {argv[1]}: {e}")
            return 1
        if have.get("blobs") != got:
            print(f"FAIL: {argv[1]} differs from the count of the blobs in the tree")
            return 1
        print(f"ok: {argv[1]} is the V count of {', '.join(VBLOBS)}")
        return 0
    if argv and argv[0] == "--states":
        if len(argv) not in (2, 4) or (len(argv) == 4 and argv[2] != "--write"):
            print("usage: char_judge.py --states RUN_0C_DIR [--write FILE]", file=sys.stderr)
            return 3
        try:
            cs = load_runs([argv[1]])
            for n in ("idle-120s", "soak-2000-600s"):
                if case_state(cs.get(n)):
                    raise InputError(f"{n}: {case_state(cs.get(n))}")
            s = states_of(cs["idle-120s"]["temps"], cs["soak-2000-600s"]["temps"])
        except InputError as e:
            print(f"input error: {e}")
            return 3
        sys.stdout.write(states_env(s))
        if len(argv) == 4:
            with open(argv[3], "w", encoding="utf-8", newline="\n") as f:
                f.write(states_env(s))
        return 0
    dirs, odirs, branch, sfile, outp = [], [], None, None, None
    it = iter(argv)
    for a in it:
        if a == "--branch":
            branch = next(it, None)
        elif a == "--states-file":
            sfile = next(it, None)
        elif a == "--out":
            outp = next(it, None)
        elif a == "--observe":
            o_ = next(it, None)
            if o_ is None:
                print(__doc__.split("\n\n")[1], file=sys.stderr)
                return 3
            odirs.append(o_)
        elif a.startswith("-"):
            print(__doc__.split("\n\n")[1], file=sys.stderr)
            return 3
        else:
            dirs.append(a)
    if not dirs or branch not in (None, "A", "B"):
        print(__doc__.split("\n\n")[1], file=sys.stderr)
        return 3
    try:
        states = read_states_env(sfile or STATES_ENV) if (sfile or os.path.isfile(STATES_ENV)) else None
        observed = load_runs(odirs, legacy=True) if odirs else None
        rc, rep = judge(load_runs(dirs), branch, states, observed=observed)
    except InputError as e:
        print(f"input error: {e}")
        return 3
    if outp:
        with open(outp, "w", encoding="utf-8", newline="\n") as f:
            json.dump(rep["table"], f, indent=1)
            f.write("\n")
        print(f"table: {outp}")
    return rc


# ================================================================ selftest
def selftest():
    """The synthetic worlds live in char_judge_selftest.py (this file's size); it imports this one."""
    import char_judge_selftest
    return char_judge_selftest.run()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
