#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S9 step 1: the judgement of the counters read from the CPU (kernel
patch 0004, observe only), on the PC.

    policy_judge.py RUN_DIR [RUN_DIR ...]   run P (p1-*), P2 (p2-*), P3 (p3-*), P4 (p4-*), P5 (p5-*) or P6 (p6-*),
                                            and,
                                            once its gate passed, run M (m1-*)
    policy_judge.py --selftest              synthetic captures: every class, each rule failing
                                            alone, each control failing to fail (policy_judge_selftest.py)

The design and its pre-registered verdict: research/bc250-power-policy/step1-design.md, sections 5
and 6 (cited below as "design <line>"), with step1-amendment-1.md sections 3 and 5 (cited as "am1
<section>": the STALE latch, GRBM_GFX_INDEX under 0xC0FFFFFF, the kernel-log rule, the entry IB's
`ib` line, run P2), and step1-amendment-2.md sections 1-2 (cited as "am2 <section>": the samples
sent through the KIQ, run P3). Run P2 is run P with the entry IB (cases p2-*, run P's order); both
are judged by the same rules, P2 also requires every status to carry the `ib` line. Run P3 is run P2
with each sample a KIQ submission (V1, `probe-kiq` / `observe`; cases p3-*, run P's order, p3-safe
also recording the uptime and the boot id): its own probe judgement (am2 2, judge_p3()), every status
carrying `ib` and `kiq`, every sample line the raw GRBM_GFX_INDEX word. Run P's and P2's status
blocks have no `kiq` line and no `kiq` flag, their sample lines no index word: the readers take both
shapes, and the run's kind decides which one is required (kiq_checks()). Run P4
(step1-amendment-3.md section 2, cited as "am3 <section>") is run P3 with every sample and every read
done by the CP in one KIQ submission (`probe-cp` / `observe`; cases p4-*, run P3's order): its own
probe judgement on the CP's words (am3 2, judge_p4()), the `kiq` line of variant `sr`, the flags line
ending ` kiq <n> cp <n>`, the probe's `probe cp` lines and R5's read set (cp_checks()). Run P5
(step1-amendment-4.md section 2, cited as "am4 <section>") is run P4 with the PERFCOUNTER_SAMPLE event
first in each sample submission: cases p5-*, run P4's order, judged exactly as P4 (judge_p4()) with
every "sr" read as "sre" (the `kiq` line's variant, the sample submissions' kind in the `probe cp`
lines; the reads stay `r`). A P5 capture of kind `sr`, or a P4 capture of kind `sre`, is the wrong
image (its cases NOT JUDGED, named). A P5 run whose captures stop early names its absent cases NOT
JUDGED (am4 2: a KIQ WEDGED is the operator's, recorded from the run's output, not this judge's).
Run P6 (step1-amendment-5.md section 4, cited as "am5 <section>") is run P5 with every sample a
kernel IB on the GFX ring carrying S7's span (`probe-gfx` / `observe`; cases p6-*, P5's order with
p6-s7-L3a before the probes and p6-s7-L3b after p6-idle-obs): its own judgement (judge_p6()): S7
CONTROL from the two S7 cases' PCS1 files (either failing: a STOP, every CP verdict NOT JUDGED),
LOAD BETWEEN (p6-probe-L3's precondition, on the CP's time line against its .pms dispatch windows),
CP SAMPLES / CP CANNOT SAMPLE / SUBMISSION FAULT with SQ and GL2C judged in p6-probe-L3 only and
GRBM in both probes, the cost limits per IB (S7's span cp_e - cp_s at most 4000 CP ticks in every
IB, submit to signal at most 1 ms at idle), the idle control (SQ only; GL2C at idle reported), the
index control, no gfx, cp or wait flag in p6-idle-obs, and the IB word check (the `gfx ib` template
against pc_sample's sample IB, pc_sample_se2_gl2c16.dump; gfx_checks()). The gate's run M does not
follow: am5 4 defers it to amendment 6, and the judge says so; run M given with run P6 is not judged.
Each RUN_DIR is captures/<run> as `ariel test` writes it:
results.tsv and tests/<case>.<ext> (tests/plans/perf-policy.tests; tests/perf/policy_case.sh):
  <case>.status   amdgpu_smu_clock_policy as read (patch 0004 csp_mode_show(): mode, periods, flags,
                  t_seq_ns / t_work_ns, entry_ns / exit_ns, mask, total, se0 / se1, req, ring,
                  stops, probe none | probe ret + R1-R5 + rb lines; under 8A also
                  `ib <rc> <ns>`, the last entry IB's result, anywhere in the block, am1 5; under
                  am2 also `kiq <variant> <n> <errors> <ns_min> <ns_max> <last_rc>` or `kiq none`,
                  and the flags line ends with ` kiq <n>`; under am3 ` kiq <n> cp <n>`, and a
                  probe adds `probe cp <entry|R1..R5> kind <sr|r> rc ns left` + the CP's six words
                  (under am4 kind <sre|r>)
                  after the rb lines, then `probe cp set R5` + 71 words: R5's read set; under am5
                  `gfx gs <n> <errors> <ns_min> <ns_max> <last_rc>` or `gfx none` in the `kiq`
                  line's place, then `gfx ib <n> <hex words>` or `gfx ib none`, the flags line
                  ending ` gfx <n> cp <n> wait <n>`, each `probe cp` line of kind <gs|gr> with
                  `cp_s <ticks> cp_e <ticks>` before `left`)
  <case>.samples  amdgpu_smu_clock_policy_samples (csp_samples_show(): "seq t0 t_seq 0xFLAGS" and
                  five deltas VALU LDS EXP REQ COUNT, or "- - - - -"; under am2 then the raw
                  GRBM_GFX_INDEX word the period read, 0x%08x; under am5 then `cp_s cp_e`, the
                  CP's timestamps in ticks, 0 0 when the record has no sample)
  <case>.boot     p3-safe to p6-safe only: /proc/uptime and /proc/sys/kernel/random/boot_id (reported)
  <case>.pcs      p6-s7-L3a / -L3b: pc_sample's PCS1 (char_judge.read_pcs; S7 CONTROL, am5 4)
  <case>.pms      also p6-probe-L3's load: its dispatch windows [c0, c1] (LOAD BETWEEN, am5 4)
  <case>.start    the load's start, CLOCK_MONOTONIC ns (/proc/timer_list "now at")
  <case>.gfxoff   4 raw bytes of amdgpu_gfxoff (a u32, little-endian)
  <case>.pms      pm_sample --load (char_judge.load_summary: records, brackets, pairs under load,
                  the clock point; with --counters the kind-9 in-IB counts)
  <case>.fd0/.fd1 char_fdinfo.sh snapshots (char_judge.other_client)
  <case>.dmesg    the case's kernel log (design section 6)

Rules (design 5.1-5.4): the probe classes NOT STARTED / LIVE / LATCHED / STUCK / UNCLASSIFIED per
block (GRBM COUNT, SQ slot 2 of SE 0, GL2C slot 1 of instance 0), the read-backs RB EXACT / RB
OUTSIDE / RB FIELD DIFF, STALE (am1 3.1), ENTRY IB FAILED (am1 5), NO GFXOFF SEEN / GFXOFF
SEEN, the gate for run M (run P3: am2 2's KIQ SAMPLES / KIQ BLOCKED / CPU CANNOT SAMPLE / PROBE
UNCLASSIFIED, the idle control, judge_p3(); run P4: am3 2's CP SAMPLES / KIQ BLOCKED / CP CANNOT
SAMPLE / SUBMISSION FAULT / PROBE UNCLASSIFIED, the idle control and the index control on the CP's
words, no kiq or cp flag in p4-idle-obs, judge_p4()); J1 (exact INSTS_VALU total,
L1), J2 (each rate against the in-IB slope of the reference pair), J3 (must not move), J4 (moves);
the controls C1 (a wrong select), C2 (SE 0 alone), C3 (a foreign programmer). A point whose data
checks fail is NOT JUDGED (named); the verdict covers the rest. The kernel log (am1 3.3): an
amdgpu failure or a `clock policy: ib` line is a STOP; a `clock policy: <flag>` line not in section
6's expected count is UNEXPECTED FLAG (the case's points NOT JUDGED, no STOP). Am2 2: a
`clock policy: kiq -110` line in p3-probe-L3 is KIQ BLOCKED, not a STOP; any other `clock policy:
kiq` line, and amdgpu's own KIQ failure lines (a register access or a TLB flush), are a STOP. Am3 2:
the same with p4-probe-L3; a STOP outranks every verdict of run P4 (it leads the verdict line). Am4 2:
the same for run P5 with p5-probe-L3.

Exit: 0 a verdict reached with every judgement judged (CPU COUNTERS MATCH / DIFFER, a gate verdict,
or GATE PASSED with run P alone); 1 a STOP (kernel log), a NOT JUDGED item or a control blind;
3 an input error (results.tsv missing, an unknown or duplicated case, a file of a passed case
missing or malformed).
"""
import os
import re
import statistics
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import char_judge as cj         # noqa: E402  (S7: med, dev, PMS1 / kind-9 readers, fdinfo, launch_tail)
import pm_judge as pj           # noqa: E402  (amendment 5's bracket fit)
import smuclk_judge as sj       # noqa: E402  (results.tsv)

InputError = cj.InputError
med, dev = cj.med, cj.dev       # design 201: dev is S3's (char_judge.dev)

PLAN = os.path.join(HERE, "..", "plans", "perf-policy.tests")

# ---------------------------------------------------------------- the design's numbers
J1_PER_REP = 5_905_739_898      # design 263-264: n x (4096 V(65536) + 2 V(1)), n = 1, V(i) = 22 i + 39
J1_TOL = 0                      # design 259: tolerance 0
J1_LOADS_P = (1000, 2000)       # design 259: L1 at 1000 and 2000
J1_REPS = 20                    # design 264: "118 114 797 960 for 20" (the plan's --reps 20)
F_STALL = 1 << 4                # 0004 csp_flag_name: bit 4 'stall' (a stalled period keeps no delta)
WIN_DROP = 1                    # design 254-255: the first and the last window of each repetition dropped
WIN_MIN = 3                     # design 256: at least 3 windows left per repetition
SKEW_K = 2                      # design 235: LIVE e_skew = 2 t_seq,max / T
C1_SALU_RATIO = 673054720 / 7385169920   # design 314: S7's K-d SALU / VALU (reported beside C1)
IDLE_COUNT_PER_TICK = 10.158    # design 326-327: S7's idle COUNT per CP tick (reported, not judged)
L4_EXP_PER_TICK = 1.2965        # design 305-306: S7's L4-1000 EXP per CP tick (reported, not judged)
CP_TICK_NS = 10                 # pm_judge.RT_NS: the CP's s_memrealtime tick (100 MHz)
PERIOD_NS = 10_000_000          # design 78-79: the work's 10 ms period (reported shares)
SET_LINES = cj.SET_LINES        # design 358: each set-* case exactly 9 "Unsupported clock type" lines
UNSUPPORTED = cj.UNSUPPORTED
                                # design 360-361: any other line (an Illegal register access, a ring
                                # timeout, a GPU reset, an SMU line) is a STOP (char_judge.kernel_log's rule)

# Patch 0004's words (design 25, 73-77; pc_regs.h's begin span; char_judge.CNAME's events)
EV = {v: k[1] for k, v in cj.CNAME.items()}
SQ_BANK = 0xF000                # design 25: SQ select word event | 0xF000 (SQC_BANK_MASK 15)
GRBM_EV = ("COUNT", "GUI_ACTIVE")
SQ_EV = ("BUSY_CYCLES", "WAVES", "INSTS_VALU", "INSTS_SALU", "INSTS_SMEM", "INSTS_LDS", "INSTS_TEX", "INSTS_EXP")
GL2C_EV = ("BUSY", "REQ", "HIT", "MISS")
SEL_WORD = {**{f"grbm{i}": EV[e] for i, e in enumerate(GRBM_EV)},
            **{f"sq{i}": EV[e] | SQ_BANK for i, e in enumerate(SQ_EV)},
            **{f"gl2c{i}": EV[e] for i, e in enumerate(GL2C_EV)}, "gl2c0_1": 0, "gl2c1_1": 0}
CNTL_SAMPLE = 0x401             # design 51: START_COUNTING | SAMPLE_ENABLE (bit 10)
SQ_CTRL_WORD = 0x7F             # design 73: SQ_PERFCOUNTER_CTRL = 0x7f
RLC_CLK_WORD = 0x1              # design 74: RLC_PERFMON_CLK_CNTL = 1
IDX_SA_BCAST = 1 << 29          # design 27: (se, 0xffffffff, inst) sets SA_BROADCAST_WRITES (sh_mask 27814-27819)
KIQ_MAX_NS = 1_000_000          # am2 2: KIQ SAMPLES needs the slowest submit-to-fence at or under 1 ms
ETIMEDOUT = 110                 # am2 1: a KIQ sample whose fence did not come in 5000 us (errno-base.h: 110)
IDX_MASK = 0xC0FFFFFF           # am1 3.2: GRBM_GFX_INDEX's field union 0xE0FFFFFF (design 106) without bit 29
                                # (it reads 0 after a write of 1, run P); reserved bits 24-28 stay uncompared


def idx_word(se, inst):
    return IDX_SA_BCAST | se << 16 | inst


# The compared field of each register (design 104-111, 223-227): CP_PERFMON_CNTL's PERFMON_STATE,
# GRBM_GFX_INDEX under am1 3.2's mask (its fields but bit 29: bit 29 alone is RB OUTSIDE), each select's
# PERF_SEL (GRBM 0x3F, SQ 0x1FF, GL2C 0x3FF). SELECT1 (written
# 0) has none in 0004 (perf_sel 0); SQ_PERFCOUNTER_CTRL and RLC_PERFMON_CLK_CNTL are compared by no
# period (design section 3), so they have none either: a difference there is RB OUTSIDE.
def field_of(name):
    if name == "cntl":
        return 0xF
    if name == "idx":
        return IDX_MASK
    if name in ("sq_ctrl", "rlc_clk") or name.endswith("_1"):
        return 0
    for pre, f in (("grbm", 0x3F), ("sq", 0x1FF), ("gl2c", 0x3FF)):
        if name.startswith(pre):
            return f
    raise InputError(f"probe read-back of an unknown register {name!r}")


COMPARED = ("grbm0", "sq2", "sq5", "sq7", "gl2c1")    # design 87-93: the five selects each period reads


def probe_rb_expected():
    """(name, se, inst, wrote) of every read-back csp_run_probe() makes, in its order."""
    out = [(n, 0, 0, w) for n, w in SEL_WORD.items()]
    out += [("cntl", 0, 0, CNTL_SAMPLE), ("sq_ctrl", 0, 0, SQ_CTRL_WORD), ("rlc_clk", 0, 0, RLC_CLK_WORD),
            ("idx", 0, 0, idx_word(0, 0))]
    out += [(n, 1, 0, SEL_WORD[n]) for n in ("sq2", "sq5", "sq7")]
    out += [("gl2c1", 0, i, SEL_WORD["gl2c1"]) for i in range(1, 16)]
    return out


# ---------------------------------------------------------------- the plan's cases
RUN_P = ("p1-safe", "p1-dbg-mount", "p1-boot", "p1-fixed-first", "p1-set-1000", "p1-gfxoff-pre", "p1-probe-idle",
         "p1-probe-L3", "p1-idle-obs", "p1-gfxoff-post", "p1-fixed-last")
RUN_P2 = tuple("p2-" + n[3:] for n in RUN_P)    # am1 5: run P with the entry IB, run P's order
RUN_P3 = tuple("p3-" + n[3:] for n in RUN_P)    # am2 2: run P2 with KIQ samples (V1), run P's order
RUN_P4 = tuple("p4-" + n[3:] for n in RUN_P)    # am3 2: run P3 with the CP sampling and reading (probe-cp)
RUN_P5 = tuple("p5-" + n[3:] for n in RUN_P)    # am4 2: run P4 with the sample event (sre), run P4's order
# am5 4: run P5's cases renamed p6-*, same order, with the S7 control before the probes (p6-s7-L3a) and
# again after p6-idle-obs (p6-s7-L3b)
RUN_P6 = ("p6-safe", "p6-dbg-mount", "p6-boot", "p6-fixed-first", "p6-set-1000", "p6-gfxoff-pre", "p6-s7-L3a",
          "p6-probe-idle", "p6-probe-L3", "p6-idle-obs", "p6-s7-L3b", "p6-gfxoff-post", "p6-fixed-last")
S7_CASES = ("p6-s7-L3a", "p6-s7-L3b")
PROBE_RUNS = {"p1": RUN_P, "p2": RUN_P2, "p3": RUN_P3, "p4": RUN_P4, "p5": RUN_P5, "p6": RUN_P6}
FIXED = ("p1-fixed-first", "p1-fixed-last", "p2-fixed-first", "p2-fixed-last", "p3-fixed-first", "p3-fixed-last",
         "p4-fixed-first", "p4-fixed-last", "p5-fixed-first", "p5-fixed-last", "p6-fixed-first", "p6-fixed-last",
         "m1-fixed-first", "m1-fixed-last")       # reported only: the mode after
SAFE_BOOT = ("p3-safe", "p4-safe", "p5-safe", "p6-safe")    # am2 2 to am5 4: the uptime and boot id recorded


def run_m_cases():
    def block(P):
        out = []
        for L in ("L1", "L2", "L3"):
            out += [f"m1-ref-{P}-{L}-g4096", f"m1-ref-{P}-{L}-g8192", f"m1-obs-{P}-{L}"]
        return out
    return tuple(["m1-safe", "m1-dbg-mount", "m1-fixed-first", "m1-gfxoff-pre", "m1-set-1000"] + block(1000)
                 + ["m1-obs-1000-L4", "m1-ctl-1000-L1", "m1-set-2000"] + block(2000)
                 + ["m1-set-1000-end", "m1-gfxoff-post", "m1-foreign-pc", "m1-fixed-last"])


RUN_M = run_m_cases()
J2_X = {"L1": ("valu",), "L2": ("valu", "lds"), "L3": ("valu", "req")}   # design 268-269
BLOCK = {"valu": "SQ", "lds": "SQ", "exp": "SQ", "req": "GL2C", "count": "GRBM"}
PC_NAME = {"valu": "INSTS_VALU", "lds": "INSTS_LDS", "exp": "INSTS_EXP", "req": "REQ", "count": "COUNT"}
D5 = ("valu", "lds", "exp", "req", "count")
FLAGS = ("sel", "cntl", "idx", "reset", "stall", "late", "skip")    # 0004 csp_flag_name, bit k
FLAGS_KIQ = FLAGS + ("kiq",)    # am2 1: the flags line ends with ` kiq <n>` (its bit is not used here)
FLAGS_CP = FLAGS_KIQ + ("cp",)  # am3 1: then ` cp <n>` (bit 8, the sentinel left in a period's read set)
# am3 1-2: the probe's KIQ submissions in order, (name, kind): the entry sample, then R1-R5
CP_SEQ = (("entry", "sr"), ("R1", "r"), ("R2", "r"), ("R3", "sr"), ("R4", "r"), ("R5", "sr"))
# The runs whose probe is the CP's (judge_p4) and their sample submissions' kind, also the `kiq` line's
# variant: run P4 "sr" (am3 1), run P5 "sre" (am4 1: the PERFCOUNTER_SAMPLE event first; "r" unchanged)
CP_RUNS = {"p4": ("sr", "amendment 3's 'sr' (am3 1)"), "p5": ("sre", "amendment 4's 'sre' (am4 1)")}


def cp_seq(pr):
    """The probe's submissions of the CP run pr, (name, kind), in order (run P6: its GFX-ring IBs)."""
    if pr == "p6":
        return P6_SEQ
    k = CP_RUNS[pr][0]
    return tuple((n, k if c == "sr" else c) for n, c in CP_SEQ)


# ---- run P6 (am5): the GFX ring's IBs
FLAGS_GFX = FLAGS + ("gfx", "cp", "wait")   # am5 1.2: bit 7 `gfx` (kiq renamed), 8 `cp`, 9 `wait` (0004 csp_flag_name)
F_LATE, F_GFX, F_CP, F_WAIT = 1 << 5, 1 << 7, 1 << 8, 1 << 9
# am5 1.4 (0004 csp_run_probe(): gs[] = {false, false, true, false, true}): the entry sample "gs", then
# R1 "gr", R2 "gr", R3 "gs", R4 "gr", R5 "gs"
P6_SEQ = (("entry", "gs"), ("R1", "gr"), ("R2", "gr"), ("R3", "gs"), ("R4", "gr"), ("R5", "gs"))
SPAN_MAX_TICKS = 4000           # am5 4: S7's span cp_e - cp_s at most 4000 CP ticks in every IB (1.5 x S7's 2660)
IDLE_IB_MAX_NS = 1_000_000      # am5 4: submit to signal at most 1 ms at idle (amendment 3's bound)
IB_BOUND_NS = 1_000_000_000     # am5 2 / 4: under L3 judged only against 1000 ms (0004:320's wait bound)
S7_DW, GS_DW, GS_ALLOC_DW = 569, 779, 784   # am5 1.1: S7's span, the span + step 1b's reads, padded to 8
# ring->funcs->nop of gfx_ring[0], PACKET3(PACKET3_NOP, 0x3FFF) (K gfx_v10_0.c gfx_v10_0_ring_funcs_gfx;
# 0004 csp_pad()): the padding after the 779 dwords
NOP_GFX = (3 << 30) | (0x3FFF << 16) | (0x10 << 8)
# pc_sample --check-only --se 2 --gl2c 16 --period-ms 10 --samples 1 --dump's `ib sample` line (am5 1.1's
# command needs --period-ms and --samples: pc_sample.c refuses --check-only without them, exit 1); kept
# equal to the built pc_sample's output by `make -C tests/perf check`
S7_DUMP = os.path.join(HERE, "pc_sample_se2_gl2c16.dump")
# Step 1b's reads (am5 1.1, 0004 csp_build_sample() after cp_e), rebuilt here from the sources:
# packets M sid.h (PKT3 header, SET_UCONFIG_REG 0x79, COPY_DATA 0x40); COPY_DATA's control word K nvd.h
# (SRC_SEL [3:0] 0 = a memory-mapped register, DST_SEL [11:8] 5 = memory, COUNT_SEL bit 16 = 0 for 32
# bits, WR_CONFIRM bit 20); the registers' dword offsets K gc_10_1_0_offset.h (mm + the GC base 0xA000,
# BASE_IDX 1; as pc_words_test.py's byte addresses / 4); GRBM_GFX_INDEX's words as design 27 (SA
# broadcast bit 29, SE bits 23:16, instance bits 7:0; broadcast 0xE0000000).
PKT3_UCFG, PKT3_COPY = 0x79, 0x40
UCONFIG_DW = 0xC000             # PACKET3_SET_UCONFIG_REG_START (K nvd.h)
COPY_REG32 = 0 | (5 << 8) | (1 << 20)
REG_DW = {"CP_PERFMON_CNTL": 0xD808, "GRBM_PERFCOUNTER0_SELECT": 0xD840, "SQ_PERFCOUNTER2_SELECT": 0xD9C2,
          "SQ_PERFCOUNTER5_SELECT": 0xD9C5, "SQ_PERFCOUNTER7_SELECT": 0xD9C7,
          "GL2C_PERFCOUNTER1_SELECT": 0xDB82, "GRBM_GFX_INDEX": 0xC200}
IDX_BCAST = 0xE0000000


def pkt3(op, count):
    return (3 << 30) | ((count & 0x3FFF) << 16) | ((op & 0xFF) << 8)


def p6_reads(base):
    """Step 1b's 210 dwords after cp_e (am5 1.1), the slot at GPU address base (0004's slot layout:
    168 CP_PERFMON_CNTL, 169 the GRBM select, 170 + 3s + k SE s's SQ selects 2, 5, 7, 176 + i GL2C
    instance i's SELECT1, 192 the CP's GRBM_GFX_INDEX)."""
    w = []

    def idx(v):
        w.extend([pkt3(PKT3_UCFG, 1), REG_DW["GRBM_GFX_INDEX"] - UCONFIG_DW, v])

    def rd(reg, slot_dw):
        a = base + 4 * slot_dw
        w.extend([pkt3(PKT3_COPY, 4), COPY_REG32, REG_DW[reg], 0, a & 0xFFFFFFFF, a >> 32])
    rd("CP_PERFMON_CNTL", 168)
    idx(idx_word(0, 0))
    rd("GRBM_PERFCOUNTER0_SELECT", 169)
    for s in range(2):
        idx(idx_word(s, 0))
        for k, n in enumerate((2, 5, 7)):
            rd(f"SQ_PERFCOUNTER{n}_SELECT", 170 + 3 * s + k)
    for i in range(N_GL2C):
        idx(idx_word(0, i))
        rd("GL2C_PERFCOUNTER1_SELECT", 176 + i)
    rd("GRBM_GFX_INDEX", 192)
    idx(IDX_BCAST)
    return w



def read_s7_dump(path=S7_DUMP):
    """The first 569 words of pc_sample's sample IB (its `ib sample <n> <words>` line)."""
    try:
        with open(path, encoding="ascii") as f:
            t = f.read().split()
    except OSError as e:
        raise InputError(f"{path}: {e}")
    if len(t) < 3 or t[:2] != ["ib", "sample"] or not t[2].isdigit() or len(t) != 3 + int(t[2]) or int(t[2]) < S7_DW:
        raise InputError(f"{path}: not one 'ib sample <n> <words>' line of pc_sample --dump")
    return [int(x, 16) for x in t[3:3 + S7_DW]]


def copy_dst_dwords(w):
    """The indices of every COPY_DATA's destination address dwords (+4, +5) in w, walking its type-3
    packets (M sid.h: count [29:16] + 2 dwords each); None when w is not whole packets."""
    i, out = 0, []
    while i < len(w):
        if w[i] >> 30 != 3:
            return None
        if (w[i] >> 8) & 0xFF == PKT3_COPY:
            out += [i + 4, i + 5]
        i += 2 + ((w[i] >> 16) & 0x3FFF)
    return out if i == len(w) else None


def ib_word_check(words, ref):
    """Am5 1.1's word check of the `gfx ib` template: None, or the first difference. Its first 569 words
    are pc_sample's sample IB word for word, the 168 COPY_DATA address dwords apart (compared as offsets
    from each IB's first destination: S7's ts, ts + 8, dst + 8v with dst = ts + 16, is the slot's 0, 2,
    4 + 2v); the next 210 are step 1b's reads rebuilt here (p6_reads) on the template's slot; then the
    padding to 784 with ring->funcs->nop."""
    if len(words) != GS_ALLOC_DW:
        return f"{len(words)} words, {GS_ALLOC_DW} expected (am5 1.1)"
    addr = copy_dst_dwords(ref)
    if addr is None or len(addr) != 168:
        return f"the reference is not S7's span ({'not whole packets' if addr is None else len(addr)} address dwords)"
    rb = ref[addr[0]] | ref[addr[1]] << 32
    tb = words[addr[0]] | words[addr[1]] << 32
    A = set(addr)
    for j in range(S7_DW):
        if j not in A and words[j] != ref[j]:
            return f"word {j}: 0x{words[j]:08x}, pc_sample's 0x{ref[j]:08x}"
    for lo in addr[::2]:
        t, r = (words[lo] | words[lo + 1] << 32) - tb, (ref[lo] | ref[lo + 1] << 32) - rb
        if t != r:
            return f"words {lo}-{lo + 1}: the destination at +{t} from the IB's first, pc_sample's at +{r}"
    want = p6_reads(tb)
    for j, x in enumerate(want):
        if words[S7_DW + j] != x:
            return f"word {S7_DW + j} (step 1b's read word {j}): 0x{words[S7_DW + j]:08x}, rebuilt 0x{x:08x}"
    for j in range(GS_DW, GS_ALLOC_DW):
        if words[j] != NOP_GFX:
            return f"word {j} (the padding): 0x{words[j]:08x}, ring->funcs->nop 0x{NOP_GFX:08x}"
    return None
SET_DW = 71                     # am3 1: one read set, 71 dwords (0004 CSP_SET_DW)
SET_CP_WORDS = (2, 3, 26, 27, 38, 39)   # the set's dwords a `probe cp` line shows: COUNT, SE 0 SQ2, GL2C 0 REQ
SET_IDX = 70                    # the CP's copy of GRBM_GFX_INDEX
N_GL2C = 16                     # am3 1: GL2C instances in the read set


def set_req(w):
    """The 16 GL2C REQ counts (64 bits) of R5's read set, instance 0 to 15 (the order the copies were
    taken in): dwords 38 + 2i (lo), 39 + 2i (hi). The set's layout (0004 after the review of the 64-bit
    COPY_DATA alignment): 0 CNTL, 1 GRBM select, 2-3 COUNT, 4-9 SQ selects (SE 0 sel2 sel5 sel7, then
    SE 1), 10-25 GL2C SELECT1 of instances 0-15, 26 + 6s SE s's SQ counters 2, 5, 7 (lo / hi each),
    38 + 2i GL2C REQ of instance i (lo / hi), 70 the CP's GRBM_GFX_INDEX."""
    return [w[39 + 2 * i] << 32 | w[38 + 2 * i] for i in range(N_GL2C)]


def set_sq(w, se):
    """SQ counters 2, 5, 7 of SE se (64 bits) of a read set: dwords 26 + 6 se .. + 5 (lo / hi pairs)."""
    b = 26 + 6 * se
    return [w[b + 2 * k + 1] << 32 | w[b + 2 * k] for k in range(3)]


# Linux errno names of the entry IB's result (include/uapi/asm-generic/errno-base.h, errno.h), named
# beside the number only; an errno not listed is printed as the number alone
ERRNO = {1: "EPERM", 2: "ENOENT", 4: "EINTR", 5: "EIO", 11: "EAGAIN", 12: "ENOMEM", 16: "EBUSY", 19: "ENODEV",
         22: "EINVAL", 28: "ENOSPC", 62: "ETIME", 110: "ETIMEDOUT", 125: "ECANCELED"}
LOAD_RE = re.compile(r"m1-(ref|obs|ctl)-(1000|2000)-(L[1-4])(?:-g(4096|8192))?$")


def plan_cases(path=PLAN):
    out = []
    with open(path, encoding="utf-8") as f:
        for ln in f:
            if ln.strip() and not ln.startswith("#") and "|" in ln:
                out.append(ln.split("|", 1)[0].strip())
    return out


# ---------------------------------------------------------------- readers
_N = r"(\d+)"
_H = r"0x([0-9a-f]{8})"
STATUS_RES = [
    ("mode", re.compile(r"mode (fixed|observe|observe-event|observe-control)")),
    ("periods", re.compile(rf"periods {_N} skips {_N}")),
    # am2 1 ` kiq <n>`, am3 1 ` cp <n>` after it; am5 1.2 ` gfx <n> cp <n> wait <n>` (kiq renamed gfx)
    ("flags", re.compile("flags" + "".join(rf" {f} {_N}" for f in FLAGS) + rf"(?: (kiq|gfx) {_N}(?: cp {_N}(?: wait {_N})?)?)?")),
    ("t_seq", re.compile(rf"t_seq_ns count {_N} sum {_N} min {_N} max {_N}")),
    ("t_work", re.compile(rf"t_work_ns count {_N} sum {_N} min {_N} max {_N}")),
    ("entry", re.compile(rf"entry_ns {_N} exit_ns {_N}")),
    ("mask", re.compile("mask" + "".join(rf" {c} {_H}" for c in COMPARED))),
    ("total", re.compile("total" + "".join(rf" {d} {_N}" for d in D5))),
    ("se0", re.compile(rf"se0 valu {_N} lds {_N} exp {_N}")),
    ("se1", re.compile(rf"se1 valu {_N} lds {_N} exp {_N}")),
    ("req", re.compile("req" + rf" {_N}" * 16)),
    ("ring", re.compile(rf"ring size {_N} written {_N} lost {_N}")),
    ("stops", re.compile(rf"stops {_N} exit_pending (-?\d+)")),
]
# am1 5: `ib <rc> <ns>`, the last entry IB's result (0 or a negative errno, %d) and its
# submit-to-signal time (%llu), after the `stops` line (0004, 2026-12-10); `ib none` before any entry
# (from boot) or when an entry was refused before its IB: read as rc None, ns None, never as absent.
# Read tolerantly: anywhere in the block, a keyword before either number allowed ("ib rc -110 ns 123")
IB_RE = re.compile(r"ib(?: [a-z_]+)? (-?\d+)(?: [a-z_]+)? (\d+)")
# am2 1: `kiq <variant> <n> <errors> <ns_min> <ns_max> <last_rc>` after the `ib` line, read anywhere in
# the block as `ib` is; `kiq none` before any KIQ sample: read as its own value (variant None)
KIQ_RE = re.compile(r"kiq (wreg|event|sre|sr) (\d+) (\d+) (\d+) (\d+) (-?\d+)")  # am3 1: variant sr; am4 1: sre
# am5 1.2: `gfx gs <n> <errors> <ns_min> <ns_max> <last_rc>` (0004 prints the name of "gs"; n counts every
# "gs" and "gr" since the entry, not the entry IB) or `gfx none`; then `gfx ib <n> <hex words>` (%08x, no
# 0x, pc_sample --dump's form) or `gfx ib none`
GFX_RE = re.compile(r"gfx (gs|gr) (\d+) (\d+) (\d+) (\d+) (-?\d+)")
GFX_IB_RE = re.compile(r"gfx ib (\d+)((?: [0-9a-f]{8})*)")
PROBE_RET = re.compile(rf"probe ret (-?\d+) t_ns {_N}")
PROBE_R = re.compile(r"probe R([1-5])" + "".join(rf" {n} {_H}" for n in
                                                  ("count_lo", "count_hi", "sq2_lo", "sq2_hi", "gl2c1_lo", "gl2c1_hi")))
PROBE_RB = re.compile(rf"probe rb ([a-z0-9_]+) se {_N} inst {_N} wrote {_H} read {_H}")
# am3 1: the CP's words of each probe submission (0004 csp_show_probe_cp()), after the read-backs
# am5 1.4: kind gs | gr and `cp_s <ticks> cp_e <ticks>` before `left` (decimal)
PROBE_CP = re.compile(r"probe cp (entry|R[1-5]) kind (sre|sr|r|gs|gr) rc (-?\d+) ns (\d+)(?: cp_s (\d+) cp_e (\d+))? "
                      r"left (\d+)" + "".join(
    rf" {n} {_H}" for n in ("count_lo", "count_hi", "sq2_lo", "sq2_hi", "gl2c1_lo", "gl2c1_hi")))
PROBE_SET = re.compile(r"probe cp set R5((?: 0x[0-9a-f]{8})*)")      # am3 1: R5's read set, 71 words
SAMPLE_RE = re.compile(r"(\d+) (\d+) (\d+) 0x([0-9a-f]+) (?:(\d+) (\d+) (\d+) (\d+) (\d+)|- - - - -)"
                       r"(?: 0x([0-9a-f]{8})(?: (\d+) (\d+))?)?")  # am2 1: the raw GRBM_GFX_INDEX word; am5 1.2: cp_s cp_e


def parse_status(text, where):
    L, ib, kiq, gfx, gib = [], None, None, None, None
    for ln in text.splitlines():
        if ln.startswith("gfx ib"):
            m = GFX_IB_RE.fullmatch(ln.strip())
            if ln.strip() == "gfx ib none" and gib is None:
                gib = {"n": None, "words": None}
                continue
            if not m or gib is not None or len(m.group(2).split()) != int(m.group(1)):
                raise InputError(f"{where}: line {ln[:60]!r}... is not one 'gfx ib <n> <n hex words>' line (am5 1.1)")
            gib = {"n": int(m.group(1)), "words": [int(x, 16) for x in m.group(2).split()]}
        elif ln == "gfx" or ln.startswith("gfx "):
            m = GFX_RE.fullmatch(ln.strip())
            if ln.strip() == "gfx none" and gfx is None:
                gfx = {"variant": None}
                continue
            if not m or gfx is not None:
                raise InputError(f"{where}: line {ln!r} is not one 'gfx <gs|gr> <n> <errors> <ns_min> <ns_max> "
                                 f"<last_rc>' line (am5 1.2)")
            g = m.groups()
            gfx = {"variant": g[0], **dict(zip(("n", "errors", "ns_min", "ns_max", "last_rc"), map(int, g[1:])))}
        elif ln == "kiq" or ln.startswith("kiq "):
            m = KIQ_RE.fullmatch(ln.strip())
            if ln.strip() == "kiq none" and kiq is None:
                kiq = {"variant": None}
                continue
            if not m or kiq is not None:
                raise InputError(f"{where}: line {ln!r} is not one 'kiq <variant> <n> <errors> <ns_min> <ns_max> "
                                 f"<last_rc>' line (am2 1)")
            g = m.groups()
            kiq = {"variant": g[0], **dict(zip(("n", "errors", "ns_min", "ns_max", "last_rc"), map(int, g[1:])))}
        elif ln == "ib" or ln.startswith("ib "):
            m = IB_RE.fullmatch(ln.strip())
            if ln.strip() == "ib none" and ib is None:
                ib = {"rc": None, "ns": None}
                continue
            if not m or ib is not None:
                raise InputError(f"{where}: line {ln!r} is not one 'ib <rc> <ns>' line (am1 5)")
            ib = {"rc": int(m.group(1)), "ns": int(m.group(2))}
        else:
            L.append(ln)
    if len(L) < len(STATUS_RES) + 1:
        raise InputError(f"{where}: {len(L)} lines, not 0004's status block")
    s = {"ib": ib, "kiq": kiq, "gfx": gfx, "gfx_ib": gib}
    for (key, rx), ln in zip(STATUS_RES, L):
        m = rx.fullmatch(ln)
        if not m:
            raise InputError(f"{where}: line {ln!r} is not 0004's '{key}' line")
        g = m.groups()
        if key == "mode":
            s["mode"] = g[0]
        elif key == "periods":
            s["periods"], s["skips"] = int(g[0]), int(g[1])
        elif key == "flags":
            v = [int(x) for x in g[:len(FLAGS)]]
            tail = [int(x) for x in g[len(FLAGS) + 1:] if x is not None]
            if g[len(FLAGS)] == "kiq" and len(tail) > 2:
                raise InputError(f"{where}: flags line {ln!r}: ' wait <n>' after ' kiq <n>' (am5 1.2 renamed kiq gfx)")
            names = FLAGS + ((("kiq", "cp") if g[len(FLAGS)] == "kiq" else ("gfx", "cp", "wait")) if tail else ())
            s["flags"] = dict(zip(names, v + tail))
        elif key in ("t_seq", "t_work"):
            s[key] = dict(zip(("count", "sum", "min", "max"), map(int, g)))
        elif key == "entry":
            s["entry_ns"], s["exit_ns"] = int(g[0]), int(g[1])
        elif key == "mask":
            s["mask"] = {c: int(x, 16) for c, x in zip(COMPARED, g)}
        elif key == "total":
            s["total"] = dict(zip(D5, map(int, g)))
        elif key in ("se0", "se1"):
            s[key] = dict(zip(("valu", "lds", "exp"), map(int, g)))
        elif key == "req":
            s["req"] = list(map(int, g))
        elif key == "ring":
            s["ring"] = dict(zip(("size", "written", "lost"), map(int, g)))
        else:
            s["stops"], s["exit_pending"] = int(g[0]), int(g[1])
    rest = L[len(STATUS_RES):]
    if rest == ["probe none"]:
        s["probe"] = None
        return s
    m = PROBE_RET.fullmatch(rest[0])
    if not m:
        raise InputError(f"{where}: line {rest[0]!r} is not 'probe none' nor 'probe ret'")
    p = {"ret": int(m.group(1)), "t_ns": int(m.group(2)), "R": [], "rb": [], "cp": [], "set5": None}
    for ln in rest[1:]:
        if p["set5"] is not None:
            raise InputError(f"{where}: line {ln!r} after 'probe cp set R5' (am3 1: the set is the last line)")
        m = PROBE_R.fullmatch(ln)
        if m:
            if int(m.group(1)) != len(p["R"]) + 1 or p["rb"] or p["cp"]:
                raise InputError(f"{where}: probe R lines out of order at {ln!r}")
            w = [int(x, 16) for x in m.groups()[1:]]
            p["R"].append({"GRBM": w[1] << 32 | w[0], "SQ": w[3] << 32 | w[2], "GL2C": w[5] << 32 | w[4]})
            continue
        m = PROBE_CP.fullmatch(ln)
        if m:
            g = m.groups()
            if len(p["cp"]) >= len(CP_SEQ) or g[0] != CP_SEQ[len(p["cp"])][0]:     # the names: every CP run's
                raise InputError(f"{where}: probe cp lines out of order at {ln!r} (entry, then R1..R5)")
            w = [int(x, 16) for x in g[7:]]
            p["cp"].append({"name": g[0], "kind": g[1], "rc": int(g[2]), "ns": int(g[3]), "left": int(g[6]),
                            "cp_s": None if g[4] is None else int(g[4]), "cp_e": None if g[5] is None else int(g[5]),
                            "GRBM": w[1] << 32 | w[0], "SQ": w[3] << 32 | w[2], "GL2C": w[5] << 32 | w[4]})
            continue
        m = PROBE_SET.fullmatch(ln)
        if m:
            w = [int(x, 16) for x in m.group(1).split()]
            if len(w) != SET_DW:
                raise InputError(f"{where}: 'probe cp set R5' with {len(w)} words, {SET_DW} expected (am3 1)")
            p["set5"] = w
            continue
        m = PROBE_RB.fullmatch(ln)
        if not m or p["cp"]:
            raise InputError(f"{where}: line {ln!r} is not a probe line" + (" (a read-back after the cp lines)"
                                                                            if m else ""))
        p["rb"].append((m.group(1), int(m.group(2)), int(m.group(3)), int(m.group(4), 16), int(m.group(5), 16)))
    s["probe"] = p
    return s


def parse_samples(text, where):
    out = []
    for ln in text.splitlines():
        m = SAMPLE_RE.fullmatch(ln)
        if not m:
            raise InputError(f"{where}: line {ln!r} is not 0004's sample line")
        g = m.groups()
        out.append({"seq": int(g[0]), "t0": int(g[1]), "t_seq": int(g[2]), "flags": int(g[3], 16),
                    "d": None if g[4] is None else dict(zip(D5, map(int, g[4:9]))),
                    "idx": None if g[9] is None else int(g[9], 16),
                    "cp_s": None if g[10] is None else int(g[10]), "cp_e": None if g[11] is None else int(g[11])})
    if len({x["idx"] is None for x in out}) > 1:
        raise InputError(f"{where}: some sample lines carry the GRBM_GFX_INDEX word and some do not")
    if len({x["cp_s"] is None for x in out}) > 1:
        raise InputError(f"{where}: some sample lines carry cp_s cp_e and some do not (am5 1.2)")
    return out


def time_line(name, path):
    """Amendment 5's bracket fit (pm_judge.fit_rate) of an obs case's pm_sample file: k (ns a CP tick)
    and per repetition the hull [o_lo, o_hi] of its two brackets' offsets (pm_judge.load_check), so a
    CLOCK_MONOTONIC t lies under the load of repetition r when kt w0 + o_hi <= t <= kt w1 + o_lo."""
    _, _, recs = cj.read_pms_any(path)
    br = {}
    for r in recs:
        if r["kind"] == cj.K_BRACKET:
            r["val"] = cj.clk_check(r["data"], 0, 1, 1, f"{name} bracket", [])
            br.setdefault(r["arg"], {})[r["seq"]] = r
    if any(set(b) != {0, 1} or any(x["val"] is None for x in b.values()) for b in br.values()):
        return None                     # load_summary has recorded the failure
    reps = [(br[k][0], None, None, None) for k in sorted(br)]
    info = {}
    kt = pj.fit_rate(name, reps, info, [])
    if kt is None:
        return None
    hull = []
    for k in sorted(br):
        iv = [(b["t0"] - kt * b["val"]["r0"][0], b["t1"] - kt * b["val"]["r0"][0]) for b in (br[k][0], br[k][1])]
        hull.append((float(min(iv[0][0], iv[1][0])), float(max(iv[0][1], iv[1][1]))))
    return {"kt": float(kt), "hull": hull}


def read_case(run, name, st, ex):
    c = {"name": name, "st": st, "exit": ex, "passed": (st, ex) == ("PASS", "0"), "fails": [], "run": run}
    t = os.path.join(run, "tests", name)
    if os.path.isfile(t + ".dmesg"):
        with open(t + ".dmesg", encoding="utf-8", errors="replace") as f:
            c["dmesg"] = [ln.rstrip() for ln in f.read().splitlines() if ln.strip()]
    elif c["passed"]:
        raise InputError(f"{t}.dmesg: missing (the case passed)")
    else:
        c["dmesg"] = None
    if not c["passed"]:
        # am1 5: an entry refused by its IB leaves the case failed (exit 31); its status block, when
        # the wrapper saved it, still carries the `ib` line ENTRY IB FAILED is read from
        p = t + ".status"
        if ("probe" in name or "obs" in name) and os.path.isfile(p):
            with open(p, encoding="ascii", errors="replace") as f:
                try:
                    c["status"] = parse_status(f.read(), p)
                except InputError:
                    pass
        return c

    def need(ext):
        p = f"{t}.{ext}"
        if not os.path.isfile(p):
            raise InputError(f"{p}: missing (the case passed)")
        return p

    def text(ext):
        with open(need(ext), encoding="ascii", errors="strict") as f:
            return f.read()
    if "gfxoff" in name:
        with open(need("gfxoff"), "rb") as f:
            b = f.read()
        if len(b) != 4:
            raise InputError(f"{t}.gfxoff: {len(b)} bytes, not 4")
        c["gfxoff"] = struct.unpack("<I", b)[0]
    if name in SAFE_BOOT:
        # am2 2: the uptime and the boot id, reported only (never judged): read raw, absent named
        p = t + ".boot"
        c["boot"] = open(p, encoding="ascii", errors="replace").read().split() if os.path.isfile(p) else None
    if "probe" in name or "obs" in name or "ctl" in name or "foreign" in name or name in FIXED:
        c["status"] = parse_status(text("status"), t + ".status")
    if "obs" in name or "ctl" in name or "foreign" in name:
        c["samples"] = parse_samples(text("samples"), t + ".samples")
        s = text("start").strip()
        if not s.isdigit():
            raise InputError(f"{t}.start: {s!r} is not a CLOCK_MONOTONIC ns count")
        c["start"] = int(s)
    if "obs" in name or "ctl" in name or "-ref-" in name:
        c["fd"] = (cj.read_fd(need("fd0")), cj.read_fd(need("fd1")))
    if name in S7_CASES:
        c["s7"] = read_s7_pcs(need("pcs"), c["fails"])      # am5 4: S7 CONTROL
    if name == "p6-probe-L3":
        c["windows"] = load_windows(need("pms"), c["fails"])   # am5 4: LOAD BETWEEN
    m = LOAD_RE.match(name)
    if m and m.group(3) != "L4":
        P = int(m.group(2))
        G = int(m.group(4) or 4096)
        role = {"P": P, "groups": G, "iters": 65536, "inst": "ib" if m.group(1) == "ref" else "none"}
        try:
            c["load"] = cj.load_summary(name, role, need("pms"), c["fails"])
            if m.group(1) != "ref":
                c["tl"] = time_line(name, need("pms"))
        except (pj.InputError, sj.InputError) as e:
            raise InputError(str(e))
    return c


def read_s7_pcs(path, fails):
    """Am5 4's S7 CONTROL input: a PCS1 file read by char_judge.read_pcs (its data checks into fails),
    then SE 0's INSTS_VALU and GL2C instance 0's REQ of its first and last sample, from the descriptors'
    GRBM_GFX_INDEX words (SE bits 23:16, instance bits 7:0, pc_sample.c's PCS1 header)."""
    P = cj.read_pcs(path, fails)
    with open(path, "rb") as f:
        b = f.read()
    nv, ns, sb = struct.unpack_from("<12I", b, 0)[6], struct.unpack_from("<12I", b, 0)[7], cj.PCS_HEAD + 8 * P["V"]
    desc = [struct.unpack_from("<4I", b, cj.PCS_HDR + cj.PCS_DESC * k) for k in range(nv)]

    def pick(name, ok):
        js = [k for k, (blk, sel, idx, _) in enumerate(desc) if cj.CNAME.get((blk, sel)) == name and ok(idx)]
        return js[0] if len(js) == 1 else None
    jv = pick("INSTS_VALU", lambda idx: (idx >> 16) & 0xFF == 0)
    jr = pick("REQ", lambda idx: idx & 0xFF == 0)
    out = {"n_se": P["n_se"], "n_gl2c": P["n_gl2c"], "flags": P["flags"], "n": ns, "valu": None, "req": None,
           "stop": P["stop"]}
    if jv is None or jr is None:
        fails.append(f"S7 control: {path}: not one SE 0 INSTS_VALU and one GL2C instance 0 REQ descriptor")
        return out
    o = cj.PCS_HDR + cj.PCS_DESC * nv
    if ns:
        first = struct.unpack_from(f"<{nv}Q", b, o + cj.PCS_HEAD)
        last = struct.unpack_from(f"<{nv}Q", b, o + sb * (ns - 1) + cj.PCS_HEAD)
        out["valu"], out["req"] = (first[jv], last[jv]), (first[jr], last[jr])
    return out


def load_windows(path, fails):
    """Am5 4's LOAD BETWEEN input: every dispatch record's [c0, c1] (kind 7's first two u64, the
    RELEASE_MEM timestamps around the dispatch, raw GPU counter: pm_sample.c's PMS1 header) of
    pm_sample --load's file (mode 5), in file order."""
    _, mode, recs = cj.read_pms_any(path)
    if mode != 5:
        raise InputError(f"{path}: mode {mode}, not 5 (--load)")
    out = []
    for r in recs:
        if r["kind"] == cj.K_LOAD:
            if len(r["data"]) < 16:
                raise InputError(f"{path}: record {r['i']}: a dispatch record shorter than c0, c1")
            c0, c1 = struct.unpack_from("<2Q", r["data"], 0)
            if not 0 < c0 < c1:
                fails.append(f"LOAD BETWEEN: {path}: dispatch {r['arg']}: c0 {c0} c1 {c1} not written or not in order")
            out.append((c0, c1))
    if not out:
        fails.append(f"LOAD BETWEEN: {path}: no dispatch record")
    return out


def load(dirs):
    cases, known = {}, set(RUN_P) | set(RUN_P2) | set(RUN_P3) | set(RUN_P4) | set(RUN_P5) | set(RUN_P6) | set(RUN_M)
    for d in dirs:
        try:
            rows = sj.read_results(d)
        except sj.InputError as e:
            raise InputError(str(e))
        for name, (st, ex) in rows.items():
            if name not in known:
                raise InputError(f"{d}: case {name} is not one of perf-policy's")
            if name in cases:
                raise InputError(f"case {name} in two runs")
            if st != "SKIP":
                cases[name] = read_case(d, name, st, ex)
    if sum(any(n.startswith(k + "-") for n in cases) for k in PROBE_RUNS) > 1:
        raise InputError("two probe runs (p1-* to p6-*) in one judgement: give one probe run")
    ib_checks(cases)
    kiq_checks(cases)
    cp_checks(cases)
    gfx_checks(cases)
    return cases


def ib_checks(cases):
    """Am1 5's data checks of the `ib` line (each recorded once in the case's fails): with run P2
    given, every passed case's status block must carry it (one without it is not 0004 as patched);
    a run M observe entry whose IB failed has its points NOT JUDGED, named. (The probe run's own
    entries give ENTRY IB FAILED in judge().)"""
    p2 = probe_run(cases) in ("p2", "p3", "p6") + tuple(CP_RUNS)    # am2 1 to am5: P3's to P6's entry stays P2's
    for n, c in cases.items():
        if not c["passed"] or not c.get("status"):
            continue
        ib = c["status"]["ib"]
        why = None
        entry = "probe" in n or "obs" in n or "ctl" in n or "foreign" in n
        if ib is None and p2:
            why = "no 'ib' line in the status block (am1 5)"
        elif ib and ib["rc"] is None and entry:
            why = "'ib none' after a passed entry: no entry IB recorded (am1 5)"
        elif ib and ib["rc"] and n.startswith("m1-") and entry:
            why = f"ENTRY IB FAILED: {ib_text(ib)}"
        if why and why not in c["fails"]:
            c["fails"].append(why)


def entry_case(n):
    return "probe" in n or "obs" in n or "ctl" in n or "foreign" in n


def kiq_checks(cases):
    """Am2 1's data checks of the KIQ shape (each recorded once in the case's fails). With run P3
    given (its cases and run M's): every passed case's status carries the `kiq` line and the flags
    line its ` kiq <n>` (and no ` cp <n>`); a passed entry has a KIQ sample recorded (not `kiq none`)
    of variant `wreg` (V1: V2 is not run in P3, am2 2); every sample line carries the GRBM_GFX_INDEX
    word. With run P4 (am3 1): the same with variant `sr` and the flags line's ` cp <n>` required;
    with run P5 (am4 1) variant `sre` (`sr` there, or `sre` in P4, is the other image). With run P or P2: none of these (0004 before amendment 2): one present is not that run's image.
    Run P6's shape is gfx_checks()'s."""
    pr = probe_run(cases)
    if pr == "p6":
        return
    for n, c in cases.items():
        s = c.get("status")
        if not c["passed"] or not s:
            continue
        why = []
        S = c.get("samples") or []
        if pr in ("p3",) + tuple(CP_RUNS):
            if s["kiq"] is None:
                why.append("no 'kiq' line in the status block (am2 1)")
            elif s["kiq"]["variant"] is None and entry_case(n):
                why.append("'kiq none' after a passed entry: no KIQ sample recorded (am2 1)")
            elif pr == "p3" and s["kiq"]["variant"] not in (None, "wreg") and entry_case(n):
                why.append(f"kiq variant {s['kiq']['variant']}: V2 is not run in P3 (am2 2)")
            elif pr in CP_RUNS and s["kiq"]["variant"] not in (None, CP_RUNS[pr][0]) and entry_case(n):
                why.append(f"kiq variant {s['kiq']['variant']}: not {CP_RUNS[pr][1]}")
            if "kiq" not in s["flags"]:
                why.append("no 'kiq' count in the flags line (am2 1)")
            if pr in CP_RUNS and "cp" not in s["flags"]:
                why.append("no 'cp' count in the flags line (am3 1)")
            elif pr == "p3" and "cp" in s["flags"]:
                why.append("a 'cp' count in the flags line: not run P3's 0004 (am3 1)")
            if S and S[0]["idx"] is None:
                why.append("sample lines without the raw GRBM_GFX_INDEX word (am2 1)")
        elif s["kiq"] is not None or "kiq" in s["flags"] or (S and S[0]["idx"] is not None):
            why.append(f"a 'kiq' line, flag or index word: not run {'P2' if probe_run(cases) == 'p2' else 'P'}'s 0004 (am2 1)")
        for w in why:
            if w not in c["fails"]:
                c["fails"].append(w)


def cp_checks(cases):
    """Am3 1's data checks of the probe's CP lines (each recorded once in the case's fails). With run
    P4 given, a passed probe case carries the `probe cp` lines entry (sr), R1 (r), R2 (r), R3 (sr),
    R4 (r), R5 (sr) (run P5, am4 1: each "sr" an "sre"), each of rc 0 (a passed probe had every submission succeed); its `probe cp set
    R5`, when present, holds R5's line's six words at their offsets (SET_CP_WORDS). An absent set is
    not a data check here: the index control names it (judge_p4). With any other probe run, a `probe
    cp` line or set is not that run's image. Run P6's probe lines are gfx_checks()'s."""
    pr = probe_run(cases)
    if pr == "p6":
        return
    for n, c in cases.items():
        p = (c.get("status") or {}).get("probe")
        if not c["passed"] or not p:
            continue
        why = []
        if pr in CP_RUNS and "probe" in n:
            got = [(x["name"], x["kind"]) for x in p["cp"]]
            if got != list(cp_seq(pr)):
                why.append("the CP's probe lines are not probe-cp's (" + ", ".join(f"{a} {b}" for a, b in cp_seq(pr))
                           + "): " + (" ".join(f"{a} {b}" for a, b in got) or "none")
                           + (" (am3 2)" if pr == "p4" else " (am4 2)"))
            elif any(x["rc"] for x in p["cp"]):
                why.append("a passed probe with a failed submission (rc not 0) (am3 1)")
            elif p["set5"] is not None:
                r5 = p["cp"][-1]
                six = [r5["GRBM"] & 0xFFFFFFFF, r5["GRBM"] >> 32, r5["SQ"] & 0xFFFFFFFF, r5["SQ"] >> 32,
                       r5["GL2C"] & 0xFFFFFFFF, r5["GL2C"] >> 32]
                if [p["set5"][k] for k in SET_CP_WORDS] != six:
                    why.append(f"R5's read set does not hold its 'probe cp R5' words at {SET_CP_WORDS} (am3 1)")
        elif pr not in CP_RUNS and (p["cp"] or p["set5"] is not None):
            why.append(f"'probe cp' lines: not run {'P' if pr == 'p1' else 'P' + pr[1:]}'s 0004 (am3 1)")
        for w in why:
            if w not in c["fails"]:
                c["fails"].append(w)


def gfx_checks(cases):
    """Am5 1's data checks of run P6's shape (each recorded once in the case's fails). With run P6 given
    (its cases and any run M's): every passed status carries the `gfx` and `gfx ib` lines and no `kiq`
    line, its flags line ` gfx <n> cp <n> wait <n>`; a passed entry has a `gfx` line not `gfx none`
    and a template (`gfx ib <n> ...`, not none) passing the IB word check (ib_word_check(), against
    pc_sample's sample IB: IB WORDS DIFFER); every sample line carries the index word and cp_s cp_e; a
    passed probe case carries the `probe cp` lines entry gs, R1 gr, R2 gr, R3 gs, R4 gr, R5 gs, each
    with cp_s cp_e and rc 0, its `gfx` line counting those six IBs (n 6, errors 0, last rc 0), and its
    R5 set, when present, holding R5's six words (SET_CP_WORDS). With any other run: a `gfx` line, a
    `gfx` or `wait` flag, cp_s cp_e in a sample or a `probe cp` line of kind gs / gr is not that run's
    image."""
    pr = probe_run(cases)
    ref = read_s7_dump() if pr == "p6" else None
    for n, c in cases.items():
        s = c.get("status")
        if not c["passed"] or not s:
            continue
        why = []
        S = c.get("samples") or []
        p = s.get("probe")
        if pr != "p6":
            if (s.get("gfx") is not None or s.get("gfx_ib") is not None or "gfx" in s["flags"] or "wait" in s["flags"]
                    or (S and S[0]["cp_s"] is not None)
                    or any(x["kind"] in ("gs", "gr") or x["cp_s"] is not None for x in (p or {}).get("cp", []))):
                why.append(f"a 'gfx' line, flag, cp_s cp_e or a gs / gr IB: not run P{pr[1:] if pr != 'p1' else ''}'s "
                           f"0004 (am5 1.2)")
        else:
            g, gi = s.get("gfx"), s.get("gfx_ib")
            if s.get("kiq") is not None:
                why.append("a 'kiq' line: not run P6's 0004 (am5 1.2: renamed gfx)")
            if g is None:
                why.append("no 'gfx' line in the status block (am5 1.2)")
            elif g["variant"] is None and entry_case(n):
                why.append("'gfx none' after a passed entry: no GFX-ring IB recorded (am5 1.2)")
            if gi is None:
                why.append("no 'gfx ib' line in the status block (am5 1.1)")
            elif gi["words"] is None and entry_case(n):
                why.append("'gfx ib none' after a passed entry: no template recorded (am5 1.1)")
            elif gi["words"] is not None:
                d = ib_word_check(gi["words"], ref)
                if d:
                    why.append(f"IB WORDS DIFFER: {d} (am5 1.1)")
            if tuple(s["flags"]) != FLAGS_GFX:
                why.append("the flags line does not end with ' gfx <n> cp <n> wait <n>' (am5 1.2)")
            if S and (S[0]["idx"] is None or S[0]["cp_s"] is None):
                why.append("sample lines without the index word and cp_s cp_e (am5 1.2)")
            if p and "probe" in n:
                got = [(x["name"], x["kind"]) for x in p["cp"]]
                if got != list(P6_SEQ):
                    why.append("the probe's IB lines are not probe-gfx's (" + ", ".join(f"{a} {b}" for a, b in P6_SEQ)
                               + "): " + (" ".join(f"{a} {b}" for a, b in got) or "none") + " (am5 1.4)")
                elif any(x["cp_s"] is None for x in p["cp"]):
                    why.append("a 'probe cp' line without cp_s cp_e (am5 1.4)")
                elif any(x["rc"] for x in p["cp"]):
                    why.append("a passed probe with a failed IB (rc not 0) (am5 1.4)")
                elif g and g["variant"] is not None and (g["n"], g["errors"], g["last_rc"]) != (len(P6_SEQ), 0, 0):
                    why.append(f"the 'gfx' line counts {g['n']} IBs, {g['errors']} errors, last rc {g['last_rc']}: "
                               f"not the probe's {len(P6_SEQ)} IBs, none failed (am5 1.2)")
                elif p["set5"] is not None:
                    r5 = p["cp"][-1]
                    six = [r5["GRBM"] & 0xFFFFFFFF, r5["GRBM"] >> 32, r5["SQ"] & 0xFFFFFFFF, r5["SQ"] >> 32,
                           r5["GL2C"] & 0xFFFFFFFF, r5["GL2C"] >> 32]
                    if [p["set5"][k] for k in SET_CP_WORDS] != six:
                        why.append(f"R5's read set does not hold its 'probe cp R5' words at {SET_CP_WORDS} (am3 1)")
        for w in why:
            if w not in c["fails"]:
                c["fails"].append(w)


def gfx_text(g):
    if not g or g["variant"] is None:
        return "gfx none" if g else "no gfx line"
    return (f"gfx {g['variant']}: {g['n']} IBs, {g['errors']} failed, submit-to-signal {g['ns_min']}-{g['ns_max']} ns, "
            f"last rc {errno_text(g['last_rc'])}")


def kiq_text(k):
    if not k or k["variant"] is None:
        return "kiq none" if k else "no kiq line"
    e = -k["last_rc"]
    return (f"kiq {k['variant']}: {k['n']} sent, {k['errors']} failed, submit-to-fence {k['ns_min']}-{k['ns_max']} ns, "
            f"last rc {k['last_rc']}" + (f" ({ERRNO[e]})" if e in ERRNO else ""))


def ib_text(ib):
    e = -ib["rc"]
    return f"ib {ib['rc']}" + (f" ({ERRNO[e]})" if e in ERRNO else "") + f", {ib['ns']} ns"


def probe_run(cases):
    """The probe run given: "p6", "p5", "p4", "p3" or "p2" when its cases are, else "p1"."""
    return next((k for k in ("p6", "p5", "p4", "p3", "p2") if any(n.startswith(k + "-") for n in cases)), "p1")


# ---------------------------------------------------------------- data checks
POLICY_LINE = re.compile(r".*clock policy: (\S+)(?: (.*))?$")
# am2 2: amdgpu's own KIQ failure lines, a STOP (as every line not expected; named): the KIQ register
# access (K amdgpu_gfx.c:1145 "failed to read reg:%x", :1212 "failed to write reg:%x") and gmc v10's
# TLB flush through the KIQ (K gmc_v10_0.c:273-277 -> amdgpu_gmc.c:868 "failed to write reg %x wait
# reg %x"; amdgpu_gmc.c:806 "timeout waiting for kiq fence"; amdgpu_vm_tlb_fence.c:64 "TLB flush
# failed for PASID"; gmc_v10_0.c:302 / :332 "Timeout waiting for sem acquire in VM flush" / "for VM
# flush hub")
KIQ_FAIL = re.compile(r".*(failed to write reg|failed to read reg|timeout waiting for kiq fence|TLB flush failed"
                      r"|Timeout waiting for (sem acquire in )?VM flush)")
KIQ_BLOCKED_CASES = ("p3-probe-L3", "p4-probe-L3", "p5-probe-L3")  # am2 2, am3 2, am4 2: `clock policy: kiq
                                                                   # -110` there is KIQ BLOCKED, not a STOP
GFX_FAULT_CASE = "p6-probe-L3"  # am5 4: `clock policy: gfx -110` there is a SUBMISSION FAULT, not a STOP; any
                                # other `clock policy: gfx` line (a failed IB, a check refusal `gfx -22 (<reason>)`,
                                # the flag's own line) is a STOP


def kernel_log(cases, stops, notes, kflags=None):
    """Design 357-361 with am1 3.3: set-* exactly 9 'Unsupported clock type' lines; m1-ctl-1000-L1
    exactly one 'clock policy: sel'; m1-foreign-pc one 'clock policy: <flag>' per flag kind its
    status counts; every other case none. 0004's own `clock policy: <flag>` lines are compared per
    flag with that count: a difference is UNEXPECTED FLAG (c["kflag"]: the case's points NOT JUDGED,
    no STOP). A `clock policy: ib ...` line (am1 5) and every other line not expected (an amdgpu
    failure: Illegal register access, a ring timeout, a GPU reset, an SMU line; or a line this judge
    cannot place) are a STOP. Stack-depth and display-topology lines are set aside as S7's amendments
    2 and 4 did (char_judge)."""
    kflags = [] if kflags is None else kflags
    for n, c in cases.items():
        L = c.get("dmesg")
        if L is None:
            continue
        for rx, what in ((cj.STACK_DEPTH, "stack-depth"), (cj.DTM_TOPOLOGY, "display-topology")):
            aside = [x for x in L if rx.match(x)]
            if aside:
                notes.append(f"kernel log: {n}: {len(aside)} {what} line(s) set aside: {aside[0]!r}")
                L = [x for x in L if not rx.match(x)]
        want = [UNSUPPORTED] * SET_LINES if "-set-" in n else []
        if n == "m1-ctl-1000-L1":
            wflag = {"sel": 1}
        elif n == "m1-foreign-pc" and c.get("status"):
            wflag = {f: 1 for f in FLAGS if c["status"]["flags"][f]}     # `kiq`'s line is a STOP (am2 2)
        else:
            wflag = {}
        kq = [x for x in L if (POLICY_LINE.match(x) or [None, None])[1] in ("kiq", "gfx")]

        def only(kind):
            return kq and all(POLICY_LINE.match(x).groups() == (kind, f"-{ETIMEDOUT}") for x in kq)
        if n in KIQ_BLOCKED_CASES and only("kiq"):
            c["kiq_timeout_lines"] = len(kq)        # am2 2: KIQ BLOCKED (judge_p3), not a STOP
            L = [x for x in L if x not in kq]
            kq = []
        elif n == GFX_FAULT_CASE and only("gfx"):
            c["gfx_timeout_lines"] = len(kq)        # am5 4: SUBMISSION FAULT (judge_p6), not a STOP
            L = [x for x in L if x not in kq]
            kq = []
        ib = [x for x in L if (POLICY_LINE.match(x) or [None, None])[1] == "ib"]
        kf = [x for x in L if KIQ_FAIL.match(x)]
        if ib:
            c["klog"] = f"the entry IB failed: {ib[0]!r} (am1 5)"
            stops.append(f"kernel log: {n}: {c['klog']}")
        elif kq and POLICY_LINE.match(kq[0]).group(1) == "gfx":
            c["klog"] = f"a 'clock policy: gfx' line: {kq[0]!r} (am5 4)"
            stops.append(f"kernel log: {n}: {c['klog']}")
        elif kq:
            c["klog"] = f"a KIQ sample failed: {kq[0]!r} (am2 2)"
            stops.append(f"kernel log: {n}: {c['klog']}")
        elif kf:
            c["klog"] = f"amdgpu's KIQ failure line: {kf[0]!r} (am2 2)"
            stops.append(f"kernel log: {n}: {c['klog']}")
        ib = ib + kq + kf
        got, rest = {}, []
        for x in L:
            pm = POLICY_LINE.match(x)
            if pm and pm.group(1) not in ("ib", "kiq", "gfx") and pm.group(2) is None:
                got[pm.group(1)] = got.get(pm.group(1), 0) + 1
            elif x not in ib:
                rest.append(x)      # a `clock policy:` line of another form stays: not expected, a STOP
        L = rest
        odd = sorted(f for f in set(got) | set(wflag) if got.get(f, 0) != wflag.get(f, 0))
        if odd:
            c["kflag"] = "; ".join(f"UNEXPECTED FLAG {f} ({got.get(f, 0)} line(s), {wflag.get(f, 0)} expected)"
                                   for f in odd)
            kflags.append(f"kernel log: {n}: {c['kflag']}")
        if ib:
            continue
        m = [next((w for w in want if x.endswith(w)), "") for x in L]
        if "" in m or sorted(m) != sorted(want):
            odd = [x for x, w in zip(L, m) if not w]
            c["klog"] = (f"{len(L)} line(s), expected {len(want)}" + (f" ({want[0]!r} ...)" if want else "")
                         + f"; first: {(odd or L or [''])[0]!r}")
            stops.append(f"kernel log: {n}: {c['klog']}")


def usable(cases, name):
    """None, or why a judgement using the case is not judged."""
    c = cases.get(name)
    if c is None:
        return f"{name} absent (its run not given, or skipped)"
    if c.get("klog"):
        return f"{name}: the kernel log ({c['klog']})"
    if c.get("kflag"):
        return f"{name}: the kernel log: {c['kflag']}"
    if not c["passed"]:
        return f"{name} {c['st']} exit {c['exit']}"
    if c["fails"]:
        return f"{name}: {c['fails'][0]}" + (f" (+{len(c['fails']) - 1} more)" if len(c["fails"]) > 1 else "")
    return None


def fd_check(c):
    w = cj.other_client(c.get("fd"))
    return f"{c['name']}: {w}" if w else None


def obs_checks(cases, name, probe_mask, allow=()):
    """5.2's data checks of an observe session: (reason or None)."""
    why = usable(cases, name)
    if why:
        return why
    c = cases[name]
    s, S = c["status"], c["samples"]
    w = fd_check(c)
    if w:
        return w
    if (s["mode"], s["exit_pending"], s["stops"]) != ("fixed", 0, 0):
        return f"{name}: the session not closed (mode {s['mode']}, exit_pending {s['exit_pending']}, stops {s['stops']})"
    fl = [f"{f} {v}" for f, v in s["flags"].items() if v and f not in allow]
    if fl:
        return f"{name}: flags in the session: {', '.join(fl)}"
    r = s["ring"]
    if r["lost"] or r["written"] != len(S) or r["written"] != s["periods"] or not S:
        return f"{name}: the ring (written {r['written']}, lost {r['lost']}, {len(S)} lines, periods {s['periods']})"
    if [x["seq"] for x in S] != list(range(1, len(S) + 1)):
        return f"{name}: the sample lines' seq not 1..{len(S)}"
    if any(x["d"] is None for x in S):
        return f"{name}: a period without its deltas"
    if probe_mask is None:
        return f"{name}: no probe mask to compare (the L3 probe's read-backs not usable)"
    if s["mask"] != probe_mask:
        return (f"{name}: the entry's mask {fmt_mask(s['mask'])} is not the probe's {fmt_mask(probe_mask)} "
                f"(design 112-113)")
    for d in D5:
        tot = sum(x["d"][d] for x in S)
        if tot != s["total"][d]:
            return f"{name}: the samples' {d} sum {tot} is not the status total {s['total'][d]}"
    for d in ("valu", "lds", "exp"):
        if s["se0"][d] + s["se1"][d] != s["total"][d]:
            return f"{name}: se0 + se1 {d} is not the total"
    if sum(s["req"]) != s["total"]["req"]:
        return f"{name}: the instances' REQ do not sum to the total"
    if not s["entry_ns"] <= c["start"] <= s["exit_ns"]:
        return f"{name}: the load's start {c['start']} outside the session [{s['entry_ns']}, {s['exit_ns']}]"
    return None


def fmt_mask(m):
    return " ".join(f"{k} 0x{v:08x}" for k, v in m.items())


# ---------------------------------------------------------------- 5.1: the probe
def classify(R):
    """Design 214-221, on the five 64-bit reads of one block."""
    d = [b - a for a, b in zip(R, R[1:])]
    if all(x == 0 for x in R):
        return "NOT STARTED"
    if any(x < 0 for x in d):
        return "UNCLASSIFIED"
    if d[0] > 0 and d[2] > 0:
        return "LIVE"
    if d[0] == 0 and d[1] > 0 and d[2] == 0 and d[3] > 0:
        return "LATCHED"
    if all(x == 0 for x in d) and R[0] > 0:
        return "STUCK"
    return "UNCLASSIFIED"


def rb_class(name, wrote, read):
    if wrote == read:
        return "RB EXACT"
    return "RB FIELD DIFF" if (wrote ^ read) & field_of(name) else "RB OUTSIDE"


def probe_words(p, src):
    """The five reads R1-R5 of a probe ({block: 64-bit value} each): the CPU's MMIO words (`probe R<k>`)
    or, src "cp", the CP's copies (`probe cp R<k>`, am3 2); None when not all five are there."""
    if not p:
        return None
    R = p["R"] if src == "cpu" else [x for x in p.get("cp", []) if x["name"].startswith("R")]
    return R if len(R) == 5 else None


def probe_judge(cases, name, blocks, src="cpu"):
    """(classes {block: class}, rb [(name, se, inst, class, bits)], None) or (None, None, reason).
    src "cp": the classes from the CP's words (run P4, am3 2)."""
    why = usable(cases, name)
    if why:
        return None, None, why
    p = cases[name]["status"]["probe"]
    if cases[name]["status"]["mode"] != "fixed":
        return None, None, f"{name}: the mode after the probe is {cases[name]['status']['mode']}, not fixed"
    if p is None or p["ret"] != 0 or len(p["R"]) != 5:
        return None, None, f"{name}: no probe result (ret {p and p['ret']})"
    if p["R"] and len(p["R"]) != 5:
        return None, None, f"{name}: {len(p['R'])} probe R lines, 5 expected"
    exp = probe_rb_expected()
    got = [(n, se, i, w) for n, se, i, w, _ in p["rb"]]
    if got != exp:
        k = next((j for j in range(min(len(got), len(exp))) if got[j] != exp[j]), min(len(got), len(exp)))
        return None, None, (f"{name}: the probe's read-backs are not 0004's words (entry {k}: "
                            f"{got[k] if k < len(got) else None} vs {exp[k] if k < len(exp) else None})")
    R = probe_words(p, src)
    if R is None:
        return None, None, f"{name}: not five 'probe cp R<k>' lines (am3 2)"
    cls = {b: classify([r[b] for r in R]) for b in blocks}
    rb = [(n, se, i, rb_class(n, w, r), w ^ r) for n, se, i, w, r in p["rb"]]
    return cls, rb, None


def stale(cases, name, prev, cls, src="cpu"):
    """Am1 3.1: the blocks of probe NAME that are UNCLASSIFIED with R1 equal to the previous probe's R5
    of the same run, that R5 not 0 ({block: R1}). Only a run's second probe has a previous one: the
    first is never passed here, so it is never STALE. NOT STARTED and STUCK are not UNCLASSIFIED, so
    they keep their class. The previous probe's R5 is its raw read, whatever its own judgement."""
    if not cls:
        return {}
    PR = probe_words(((cases.get(prev) or {}).get("status") or {}).get("probe"), src)
    if not PR:
        return {}
    R = probe_words(cases[name]["status"]["probe"], src)
    return {b: R[0][b] for b, k in cls.items() if k == "UNCLASSIFIED" and PR[4][b] and R[0][b] == PR[4][b]}


def rb_items(rep, put, rbs):
    """Design 223-227 over the probes' read-backs: the RB FIELD DIFF list (the gate's), RB OUTSIDE
    reported; one item."""
    gate_fail = []
    for rb in rbs:
        for n, se, i, k, bits in rb or ():
            if k == "RB FIELD DIFF":
                gate_fail.append(f"RB FIELD DIFF: {n} se {se} inst {i} (bits 0x{bits:08x})")
            elif k == "RB OUTSIDE":
                rep["rb_outside"].append(f"{n} se {se} inst {i} bits 0x{bits:08x}")
    if any(rb is not None for rb in rbs):
        put("5.1 read-backs", "RB FIELD DIFF" if gate_fail else "no RB FIELD DIFF",
            "; ".join(gate_fail) or ("RB OUTSIDE: " + "; ".join(sorted(set(rep["rb_outside"])))
                                    if rep["rb_outside"] else "every read-back RB EXACT"))
    return gate_fail


def probe_mask(rb_raw):
    """Design 109-113: each compared select's mask, 0xFFFFFFFF minus the read-back's differing bits
    outside PERF_SEL over every index the period reads it under."""
    out = {}
    for c in COMPARED:
        diff = 0
        for n, _, _, w, r in rb_raw:
            if n == c:
                diff |= (w ^ r) & ~field_of(c)
        out[c] = ~diff & 0xFFFFFFFF
    return out


# ---------------------------------------------------------------- 5.2: windows and rates
def obs_rates(c, X):
    """Per repetition a_X = sum dX / sum dCOUNT over its windows under load (design 251-257), and T
    (ns, the summed length of the windows used), or a reason."""
    tl, reps, S = c.get("tl"), c["load"]["reps"], c["samples"]
    if tl is None or any(r is None for r in reps) or len(tl["hull"]) != len(reps):
        return None, f"{c['name']}: the bracket fit not available"
    out = []
    for k, (r, (o_lo, o_hi)) in enumerate(zip(reps, tl["hull"])):
        lo, hi = tl["kt"] * r["w0"] + o_hi, tl["kt"] * r["w1"] + o_lo
        ws = [(a, b) for a, b in zip(S, S[1:]) if lo <= a["t0"] and b["t0"] <= hi]
        ws = ws[WIN_DROP:len(ws) - WIN_DROP]
        if len(ws) < WIN_MIN:
            return None, f"{c['name']}: repetition {k}: {len(ws)} window(s) under load after the guard, {WIN_MIN} needed"
        dc = sum(b["d"]["count"] for _, b in ws)
        if dc <= 0:
            return None, f"{c['name']}: repetition {k}: COUNT did not move under load"
        out.append({"a": {x: sum(b["d"][x] for _, b in ws) / dc for x in X},
                    "T": sum(b["t0"] - a["t0"] for a, b in ws)})
    return out, None


def ref_pair(cases, P, L):
    """The reference pair's data checks (7.2 B; L3's tail as amendment 3 D4): (c4, c8, t_add) or reason."""
    n4, n8 = f"m1-ref-{P}-{L}-g4096", f"m1-ref-{P}-{L}-g8192"
    for n in (n4, n8):
        why = usable(cases, n) or fd_check(cases[n])
        if why:
            return None, None, None, why
        if any(r is None or r["pc"] is None for r in cases[n]["load"]["reps"]):
            return None, None, None, f"{n}: a repetition without its in-IB counts"
    c4, c8 = cases[n4], cases[n8]
    why, add = cj.launch_tail(c4, c8, tail_in_tol=(L == "L3"))
    if why:
        return None, None, None, f"{n4} / {n8}: 7.2 B: {why}"
    return c4, c8, add, None


def ref_slope(c4, c8, X):
    """Design 271-273: a_X,ref, tau_X, tau_COUNT (or a reason)."""
    N = {g: {y: [r["pc"]["v"].get(PC_NAME[y], 0) for r in c["load"]["reps"]] for y in (X, "count")}
         for g, c in ((4, c4), (8, c8))}

    def tau(y):
        a, b = med(N[8][y]), med(N[4][y])
        return (dev(N[8][y]) * a + dev(N[4][y]) * b) / (a - b)
    for y in (X, "count"):
        if not med(N[8][y]) > med(N[4][y]):
            return None, f"7.2 B: {PC_NAME[y]} N_8192 {med(N[8][y])} not above N_4096 {med(N[4][y])}"
    a = (med(N[8][X]) - med(N[4][X])) / (med(N[8]["count"]) - med(N[4]["count"]))
    return {"a_ref": a, "tau_X": tau(X), "tau_C": tau("count")}, None


def e_skew(classes, X, tseq_max, T):
    """Design 234-236: 0 when the block of X and GRBM are LATCHED; else 2 t_seq,max / T, T the smallest
    of the repetitions' summed window lengths (this judge's reading: the largest skew a rate takes)."""
    if classes[BLOCK[X]] == "LATCHED" and classes["GRBM"] == "LATCHED":
        return 0.0
    return SKEW_K * tseq_max / T


def j2(cases, obs, P, L, X, classes, refs):
    """One J2 judgement: (dict with cls PASS / FAIL and the numbers) or (None, reason)."""
    c4, c8, add, why = refs
    if why:
        return None, why
    rs, why = obs_rates(cases[obs], (X,))
    if why:
        return None, why
    ref, why = ref_slope(c4, c8, X)
    if why:
        return None, why
    a = [r["a"][X] for r in rs]
    ak, dk = med(a), dev(a)
    sk = e_skew(classes, X, cases[obs]["status"]["t_seq"]["max"], min(r["T"] for r in rs))
    tol = dk + ref["tau_X"] + ref["tau_C"] + add + sk
    if ref["a_ref"] == 0:
        return None, f"{PC_NAME[X]}: a_ref 0"
    e = abs(ak / ref["a_ref"] - 1)
    return {"cls": "PASS" if e <= tol else "FAIL", "e": e, "tol": tol, "a": ak, "a_ref": ref["a_ref"], "dev_k": dk,
            "tau_X": ref["tau_X"], "tau_C": ref["tau_C"], "t_add": add, "e_skew": sk}, None


def j2_text(r):
    return (f"|a/a_ref - 1| = {r['e']:.3g} {'<=' if r['cls'] == 'PASS' else '>'} tol {r['tol']:.3g} "
            f"(a {r['a']:.6g}, a_ref {r['a_ref']:.6g}; dev_k {r['dev_k']:.2g}, tau_X {r['tau_X']:.2g}, "
            f"tau_COUNT {r['tau_C']:.2g}, t_add {r['t_add']:.2g}, e_skew {r['e_skew']:.2g})")


def after_start(c):
    return [x for x in c["samples"] if x["t0"] > c["start"]]


# ---------------------------------------------------------------- the judgement
def judge(cases, out=print):
    rep = {"items": {}, "notes": [], "stops": [], "rb_outside": [], "verdict": None}
    items = rep["items"]

    def put(key, cls, text=""):
        items[key] = {"cls": cls, "text": text}
        out(f"{key}: {cls}" + (f": {text}" if text else ""))

    pr = probe_run(cases)
    kf = []
    kernel_log(cases, rep["stops"], rep["notes"], kf)
    for s in rep["stops"]:
        out(f"STOP: {s}")
    for s in kf:
        out(s)
    for n in rep["notes"]:
        out(f"note: {n}")
    for n in RUN_P + RUN_P2 + RUN_P3 + RUN_P4 + RUN_P5 + RUN_P6 + RUN_M:
        c = cases.get(n)
        if c is not None and not c["passed"]:
            out(f"case: {n}: {c['st']} exit {c['exit']}")
        elif c is not None and n in FIXED:
            out(f"reported: {n}: mode after {c['status']['mode']}" + ("" if c["status"]["mode"] == "fixed" else
                                                                      " (not fixed: the next run must not start)"))

    # ---- 5.1 the probe
    gate_fail, gate_nj, named = [], [], []
    PI, PL, IO = f"{pr}-probe-idle", f"{pr}-probe-L3", f"{pr}-idle-obs"
    # ---- am1 5: the entry IB of each probe and observe entry of the probe run
    eib = []
    for n in (PI, PL, IO):
        ib = ((cases.get(n) or {}).get("status") or {}).get("ib")
        if ib and ib["rc"] is not None and ib["rc"] != 0:
            eib.append(f"{n}: {ib_text(ib)}")
    if eib:
        put("am1 5 entry IB", "ENTRY IB FAILED", "; ".join(eib))
        named.append("ENTRY IB FAILED")
    kiq_ok = None
    if pr == "p3":
        named_p3, gate_nj, gate_fail, classes, pmask, kiq_ok = judge_p3(cases, rep, put)
        named += named_p3
    elif pr in CP_RUNS:
        named_p4, gate_nj, gate_fail, classes, pmask = judge_p4(cases, rep, put, pr)
        named += named_p4
    elif pr == "p6":
        named_p6, gate_nj, gate_fail, classes, pmask = judge_p6(cases, rep, put)
        named += named_p6
    else:
        cls_i, rb_i, why_i = probe_judge(cases, PI, ("GRBM",))
        cls_l, rb_l, why_l = probe_judge(cases, PL, ("GRBM", "SQ", "GL2C"))
        st_l = {} if why_l else stale(cases, PL, PI, cls_l)
        for nm, cls, why, st in ((PI, cls_i, why_i, {}), (PL, cls_l, why_l, st_l)):
            if why:
                put(f"5.1 {nm}", "NOT JUDGED", why)
                gate_nj.append(nm)
            else:
                put(f"5.1 {nm}", ", ".join(f"{b} {k}" + (" STALE" if b in st else "") for b, k in cls.items()))
            if st:
                put(f"5.1 {nm} STALE", "NOT JUDGED", "; ".join(f"{b}: R1 0x{v:x} = {PI}'s R5" for b, v in st.items())
                    + " (am1 3.1: a latch left by the previous probe)")
                gate_nj.append(f"{nm} STALE ({', '.join(st)})")
        gate_fail = rb_items(rep, put, (rb_i, rb_l))
        classes = dict(cls_l) if cls_l else None
        if classes and cls_i and cls_i["GRBM"] == "LIVE":
            classes["GRBM"] = "LIVE"        # either probe LIVE: the conservative skew
        pmask = probe_mask(cases[PL]["status"]["probe"]["rb"]) if rb_l is not None else None
        # a STALE block is NOT JUDGED (am1 3.1): its UNCLASSIFIED does not name PROBE UNCLASSIFIED
        all_cls = [k for b, k in (cls_l or {}).items() if b not in st_l] + list((cls_i or {}).values())
        if any(k in ("STUCK", "NOT STARTED") for k in all_cls):
            named.append("CPU CANNOT SAMPLE")
        if "UNCLASSIFIED" in all_cls:
            named.append("PROBE UNCLASSIFIED")
        if gate_fail:
            named.append("RB FIELD DIFF")

    # ---- 5.3 GFXOFF
    gx = []
    for n in (f"{pr}-gfxoff-pre", f"{pr}-gfxoff-post"):
        why = usable(cases, n)
        if why:
            gx.append(("nj", why))
        elif cases[n]["gfxoff"] != 0:
            gx.append(("seen", f"{n}: amdgpu_gfxoff {cases[n]['gfxoff']}"))
    # 5.3 is read from the stall flags first: a stalled period has no delta (0004 csp_account), so
    # the delta data checks below would otherwise hide it
    idle = cases.get(IO)
    why = usable(cases, IO)
    st, z = 0, []
    if not why:
        st = idle["status"]["flags"]["stall"]
        z = [x["seq"] for x in idle["samples"] if x["flags"] & F_STALL or (x["d"] and x["d"]["count"] <= 0)]
    if st or z:
        gx.append(("seen", f"{IO}: stall {st}, stalled periods or dCOUNT 0: {z[:5]}"))
    elif why or obs_checks(cases, IO, pmask):
        gx.append(("nj", why or obs_checks(cases, IO, pmask)))
    else:
        S = idle["samples"]
        dt = sum(b["t0"] - a["t0"] for a, b in zip(S, S[1:]))
        if dt > 0:
            rate = sum(b["d"]["count"] for b in S[1:]) / (dt / CP_TICK_NS)
            rep["notes"].append(f"{IO}: COUNT {rate:.4g} per CP tick (S7's idle {IDLE_COUNT_PER_TICK})")
    if any(k == "seen" for k, _ in gx):
        put("5.3 GFXOFF", "GFXOFF SEEN", "; ".join(t for k, t in gx if k == "seen"))
        named.append("GFXOFF SEEN")
    elif gx:
        put("5.3 GFXOFF", "NOT JUDGED", "; ".join(t for _, t in gx))
        gate_nj.append("5.3")
    else:
        put("5.3 GFXOFF", "NO GFXOFF SEEN", "stall 0, every period's dCOUNT > 0, amdgpu_gfxoff 0 before and after")

    has_m = any(n.startswith("m1-") for n in cases)
    if pr in ("p3",) + tuple(CP_RUNS):
        report_p3(cases, rep, pr)
    if pr in CP_RUNS:
        report_p4(cases, rep, pr)
    if pr == "p6":
        report_p6(cases, rep)
    if named:
        put("gate for run M", "FAILED", ", ".join(named))
        if pr == "p3" and not kiq_ok:
            # am2 2: P3 cannot tell "no latch" from "a latch MMIO does not see"
            out("H-cp: not shown with MMIO reads (run P3 cannot tell 'no latch' from 'a latch MMIO does not see'); "
                "step 1 goes back to the author with: V2 (kiq-event), step 1b (KIQ reads, emit_rreg), or the "
                "research note's A (RLC SPM)")
        if pr in CP_RUNS:
            out("am3: the gate for run M failed: step 1 goes back to the author with the data: V2, or the research "
                "note's A (RLC SPM)")
        if pr == "p6":
            out("am5: the gate for run M failed: " + p6_next(named, rep))
        if has_m:
            out("note: run M given although the gate failed: not judged (design 230)")
        # am3 1 (am4 2): a kernel-log STOP outranks every verdict of run P4 (P5): it leads
        v = (stop_part(cases, rep) + [named[0]] if pr in tuple(CP_RUNS) + ("p6",) else [named[0]] + stop_part(cases, rep))
        return finish(rep, out, "; ".join(v), 1 if rep["stops"] or gate_nj else 0)
    if gate_nj:
        put("gate for run M", "NOT JUDGED", ", ".join(gate_nj))
        if pr == "p6" and any("LOAD NOT BETWEEN" in x for x in gate_nj):
            out("am5 5: LOAD NOT BETWEEN: an amendment lengthens the load or the sleeps; no verdict")
        return finish(rep, out, "; ".join(stop_part(cases, rep) + ["NOT JUDGED: " + ", ".join(gate_nj)]), 1)
    cp_pass = f"CP SAMPLES, the index control PASS, the idle control PASS, no kiq or cp flag in {pr}-idle-obs"
    if pr == "p6":
        put("gate for run M", "PASSED", "CP SAMPLES, LOAD BETWEEN, the S7, index and idle controls PASS, no gfx, cp or "
            "wait flag in p6-idle-obs, no RB FIELD DIFF, NO GFXOFF SEEN, every entry IB 0")
        out("am5 4: run M does not follow in this batch: amendment 6 first rewrites J2's windows as the samples "
            "bracketing each repetition, with P6's measured latencies")
        if has_m:
            out("note: run M given with run P6: not judged (deferred to amendment 6, am5 4)")
        if rep["stops"]:
            return finish(rep, out, "; ".join(stop_part(cases, rep)), 1)
        return finish(rep, out, "GATE PASSED (run M deferred to amendment 6; step 1 not finished)", 0)
    put("gate for run M", "PASSED", {"p3": "KIQ SAMPLES", "p4": cp_pass, "p5": cp_pass}.get(
        pr, "every block LIVE or LATCHED")
        + ", no RB FIELD DIFF, NO GFXOFF SEEN" + (", every entry IB 0" if pr in ("p2", "p3", "p4", "p5") else ""))
    if not has_m:
        if rep["stops"]:
            return finish(rep, out, "; ".join(stop_part(cases, rep)), 1)
        return finish(rep, out, "GATE PASSED (run M may run; step 1 not finished)", 0)
    return judge_m(cases, rep, put, out, classes, pmask, IO)


LIVE_OR_LATCHED = ("LIVE", "LATCHED")


def judge_p3(cases, rep, put):
    """Am2 2, run P3's probe judgement (V1: each sample a KIQ submission, the reads CPU MMIO):
    (named, not judged, RB FIELD DIFF list, classes for run M, the probe mask, KIQ SAMPLES given).
    - The classes are run P's per block (design 214-221); a STALE (am1 3.1) or UNCLASSIFIED block
      gives PROBE UNCLASSIFIED (am2 2: STALE is named here, not NOT JUDGED as in P and P2).
      p3-probe-idle's SQ and GL2C classes are reported, not used (design 207-208: at idle they count
      nothing by construction); the idle control judges them.
    - KIQ BLOCKED, p3-probe-L3 only: a submission slower than 1 ms (ns_max), one timed out (last rc
      -110), the probe refused with -110, or a `clock policy: kiq -110` line there. Named with the
      slowest time and the errors; that probe's classes are then reported, not judged (or none: refused).
    - CPU CANNOT SAMPLE: a used block NOT STARTED or STUCK in a probe whose submissions all succeeded
      (its kiq line: errors 0, last rc 0).
    - The idle control: p3-probe-idle's SQ and GL2C d23 = d45 = 0; an increment is IDLE INCREMENT.
    - KIQ SAMPLES: p3-probe-L3's SQ and GL2C LIVE or LATCHED; GRBM LIVE or LATCHED in both probes;
      every submission of both probes succeeded, the slowest at or under 1 ms; the idle control
      passed. Not given with none of the names above to say why: KIQ SAMPLES NOT GIVEN (e.g. a slow
      or failed submission in the idle probe, which is not KIQ BLOCKED)."""
    named, gate_nj = [], []
    PI, PL = "p3-probe-idle", "p3-probe-L3"

    def kiq(n):
        return ((cases.get(n) or {}).get("status") or {}).get("kiq")

    def subs_ok(n):
        k = kiq(n)
        return bool(k and k["variant"] is not None and k["n"] > 0 and k["errors"] == 0 and k["last_rc"] == 0)
    # ---- KIQ BLOCKED (p3-probe-L3)
    kl = kiq(PL)
    pret = ((((cases.get(PL) or {}).get("status") or {}).get("probe")) or {}).get("ret")
    wb = []
    if kl and kl["variant"] is not None:
        if kl["ns_max"] > KIQ_MAX_NS:
            wb.append(f"slowest submission {kl['ns_max']} ns > {KIQ_MAX_NS} ns")
        if kl["last_rc"] == -ETIMEDOUT:
            wb.append(f"a submission timed out (last rc -{ETIMEDOUT})")
    if pret == -ETIMEDOUT:
        wb.append(f"the probe refused with -{ETIMEDOUT}")
    if (cases.get(PL) or {}).get("kiq_timeout_lines"):
        wb.append(f"{cases[PL]['kiq_timeout_lines']} 'clock policy: kiq -{ETIMEDOUT}' line(s)")
    blocked = bool(wb)
    if blocked:
        put("am2 KIQ BLOCKED", "KIQ BLOCKED", f"{PL}: " + "; ".join(wb) + f" ({kiq_text(kl)})")
        named.append("KIQ BLOCKED")
    # ---- the classes
    cls_i, rb_i, why_i = probe_judge(cases, PI, ("GRBM", "SQ", "GL2C"))
    cls_l, rb_l, why_l = probe_judge(cases, PL, ("GRBM", "SQ", "GL2C"))
    st_l = {} if (why_l or blocked) else stale(cases, PL, PI, cls_l)
    used = {}
    if why_i:
        put(f"5.1 {PI}", "NOT JUDGED", why_i)
        gate_nj.append(PI)
    else:
        used[PI] = {"GRBM": cls_i["GRBM"]}
        put(f"5.1 {PI}", f"GRBM {cls_i['GRBM']}", f"SQ {cls_i['SQ']}, GL2C {cls_i['GL2C']} reported, not used "
            "(design 207-208; the idle control judges them)")
    txt = None if why_l else ", ".join(f"{b} {k}" + (" STALE" if b in st_l else "") for b, k in cls_l.items())
    if why_l and blocked:
        put(f"5.1 {PL}", "NO CLASSES", f"KIQ BLOCKED: {why_l}")
    elif why_l:
        put(f"5.1 {PL}", "NOT JUDGED", why_l)
        gate_nj.append(PL)
    elif blocked:
        put(f"5.1 {PL}", "REPORTED, NOT JUDGED", txt + " (KIQ BLOCKED)")
    else:
        used[PL] = dict(cls_l)
        put(f"5.1 {PL}", txt)
    if st_l:
        put(f"5.1 {PL} STALE", "PROBE UNCLASSIFIED", "; ".join(f"{b}: R1 0x{v:x} = {PI}'s R5" for b, v in st_l.items())
            + " (am1 3.1: a latch left by the previous probe; am2 2: PROBE UNCLASSIFIED)")
    gate_fail = rb_items(rep, put, (rb_i, rb_l))
    cannot = [f"{n} {b}" for n, cl in used.items() if subs_ok(n) for b, k in cl.items() if k in ("STUCK", "NOT STARTED")]
    unc = [f"{n} {b}" for n, cl in used.items() for b, k in cl.items() if k == "UNCLASSIFIED"]
    if cannot:
        named.append("CPU CANNOT SAMPLE")
    if unc:
        named.append("PROBE UNCLASSIFIED")
    # ---- the idle control
    idle_bad = None
    if why_i:
        put("am2 idle control", "NOT JUDGED", why_i)
    else:
        R = cases[PI]["status"]["probe"]["R"]
        inc = {b: (R[2][b] - R[1][b], R[4][b] - R[3][b]) for b in ("SQ", "GL2C")}
        idle_bad = {b: v for b, v in inc.items() if v != (0, 0)}
        if idle_bad:
            put("am2 idle control", "IDLE INCREMENT", "; ".join(f"{PI} {b}: d23 {v[0]}, d45 {v[1]}" for b, v in
                                                                 idle_bad.items()) + " (0 required)")
            named.append("IDLE INCREMENT")
        else:
            put("am2 idle control", "PASS", f"{PI}: SQ and GL2C d23 = d45 = 0")
    # ---- KIQ SAMPLES
    why = (["KIQ BLOCKED"] if blocked else []) + (["IDLE INCREMENT"] if idle_bad else [])
    for n in (PI, PL):
        k = kiq(n)              # absent or `kiq none`: that probe is NOT JUDGED (kiq_checks), not a reason
        if k and k["variant"] is not None and (not subs_ok(n) or k["ns_max"] > KIQ_MAX_NS):
            why.append(f"{n}: {kiq_text(k)}")
    need = [(PL, b) for b in ("SQ", "GL2C", "GRBM")] + [(PI, "GRBM")]
    why += [f"{n} {b} {used[n][b]}" + (" STALE" if n == PL and b in st_l else "")
            for n, b in need if n in used and used[n][b] not in LIVE_OR_LATCHED]
    kiq_ok = False
    if why:
        put("am2 KIQ SAMPLES", "NOT GIVEN", "; ".join(why))
        if not named:
            named.append("KIQ SAMPLES NOT GIVEN")
    elif PI not in used or PL not in used:
        put("am2 KIQ SAMPLES", "NOT JUDGED", "a probe not judged")
    else:
        kiq_ok = True
        put("am2 KIQ SAMPLES", "KIQ SAMPLES", f"SQ {used[PL]['SQ']}, GL2C {used[PL]['GL2C']} under L3; GRBM "
            f"{used[PI]['GRBM']} / {used[PL]['GRBM']}; " + "; ".join(f"{n}: {kiq_text(kiq(n))}" for n in (PI, PL)))
    if gate_fail:
        named.append("RB FIELD DIFF")
    classes = dict(cls_l) if (cls_l and not blocked) else None
    if classes and cls_i and cls_i["GRBM"] == "LIVE":
        classes["GRBM"] = "LIVE"        # either probe LIVE: the conservative skew
    pmask = probe_mask(cases[PL]["status"]["probe"]["rb"]) if rb_l is not None else None
    return named, gate_nj, gate_fail, classes, pmask, kiq_ok


def report_p3(cases, rep, pr="p3"):
    """Am2 2 (and am3 2 for run P4, pr "p4"), reported and never judged: the uptime and the boot id
    (<pr>-safe), each entry's `ib` line and KIQ times, the raw GRBM_GFX_INDEX words of <pr>-idle-obs
    (their distinct values, counted; under am3 the CP's copies)."""
    c = cases.get(f"{pr}-safe")
    if c is not None and c["passed"]:
        b = c.get("boot")
        rep["notes"].append(f"{pr}-safe: " + (f"uptime {b[0]} s, boot_id {b[-1]}" if b and len(b) == 3 else
                                              f"uptime and boot id not recorded as expected ({b!r})"))
    for n in (f"{pr}-probe-idle", f"{pr}-probe-L3", f"{pr}-idle-obs"):
        s = (cases.get(n) or {}).get("status")
        if s:
            rep["notes"].append(f"{n}: " + (ib_text(s["ib"]) if s["ib"] and s["ib"]["rc"] is not None else
                                             "ib none" if s["ib"] else "no ib line") + f"; {kiq_text(s['kiq'])}")
    S = (cases.get(f"{pr}-idle-obs") or {}).get("samples")
    if S:
        cnt = {}
        for x in S:
            cnt[x["idx"]] = cnt.get(x["idx"], 0) + 1
        rep["notes"].append(f"{pr}-idle-obs: raw GRBM_GFX_INDEX words: " + ", ".join(
            ("none" if v is None else f"0x{v:08x}") + f" x {k}" for v, k in sorted(cnt.items(), key=lambda t: -t[1])))


def errno_text(rc):
    return f"{rc}" + (f" ({ERRNO[-rc]})" if -rc in ERRNO else "")


def judge_p4(cases, rep, put, pr="p4"):
    """Am3 2, run P4's probe judgement (every sample and every read a KIQ submission, the CP's copies;
    am4 2: run P5's too, pr "p5", the same on its p5-* cases, and its absent cases named NOT JUDGED):
    (named, not judged, RB FIELD DIFF list, classes for run M, the probe mask).
    - Per submission (each `probe cp` line of both probes): KIQ BLOCKED, p4-probe-L3 only, a
      submission slower than 1 ms or timed out (rc -110); also the L3 probe refused with -110, or a
      `clock policy: kiq -110` line there (am2 2's naming). SUBMISSION FAULT, either probe: any other
      failed submission (rc not 0), a slow one in the idle probe, or a sentinel left (left > 0) in one
      that succeeded (a failed submission's read set is not expected to be whole: its left is reported).
      Named with the case, the submission and the error.
    - The classes are run P's per block (design 214-221) on the CP's words R1-R5; a probe with a
      KIQ BLOCKED or SUBMISSION FAULT submission has its classes reported, not judged (none when it
      was refused). STALE (am1 3.1, on the CP's words) or UNCLASSIFIED gives PROBE UNCLASSIFIED.
      p4-probe-idle's SQ and GL2C classes are reported, not used; the idle control judges them.
    - CP CANNOT SAMPLE: a used block NOT STARTED or STUCK (only probes whose submissions all succeeded
      are used).
    - CP SAMPLES: p4-probe-L3's SQ and GL2C, both probes' GRBM LIVE or LATCHED; every submission of
      both probes rc 0, left 0, at or under 1 ms.
    - The idle control: p4-probe-idle's SQ and GL2C d23 = d45 = 0 on the CP's words (IDLE INCREMENT).
    - The index control: R5's read set in p4-probe-L3, its 16 GL2C REQ counts (64 bits, instance 0 to
      15) neither all equal nor non-decreasing (INDEX CONTROL FAILED); judged whatever GL2C's class is.
      R5's set absent from a passed probe: NOT GIVEN, named, not judged.
    - p4-idle-obs: a kiq or a cp flag fails the gate (IDLE-OBS FLAG), read from its status whatever
      its kernel log.
    The CPU's MMIO words are reported beside the CP's (report_p4), never judged."""
    named, gate_nj = [], []
    PI, PL, IO = f"{pr}-probe-idle", f"{pr}-probe-L3", f"{pr}-idle-obs"
    if pr == "p5":
        # am4 2: a run whose captures stop early (a refusal, a hang the operator records as KIQ WEDGED):
        # its absent cases named, NOT JUDGED (a SKIP row reads as absent too)
        gone = [n for n in RUN_P5 if n not in cases]
        if gone:
            put("am4 run P5 cases", "NOT JUDGED", "absent: " + ", ".join(gone)
                + " (the run stopped early or the cases were skipped; a hang is the operator's KIQ WEDGED, am4 2)")
            gate_nj.append(f"run P5's cases absent ({len(gone)})")

    def probe(n):
        return (((cases.get(n) or {}).get("status") or {}).get("probe")) or {}

    # ---- per submission
    blocked, fault = [], []
    bad = {PI: False, PL: False}
    for n in (PI, PL):
        for x in probe(n).get("cp", []):
            what = f"{n} {x['name']} ({x['kind']}): rc {errno_text(x['rc'])}, {x['ns']} ns, left {x['left']}"
            slow = x["ns"] > KIQ_MAX_NS
            if n == PL and (slow or x["rc"] == -ETIMEDOUT):
                blocked.append(what)
                bad[n] = True
            if ((x["rc"] and not (n == PL and x["rc"] == -ETIMEDOUT)) or (n == PI and slow)
                    or (x["rc"] == 0 and x["left"])):
                fault.append(what)
                bad[n] = True
    wb = list(blocked)
    if probe(PL).get("ret") == -ETIMEDOUT:
        wb.append(f"the probe refused with -{ETIMEDOUT}")
    if (cases.get(PL) or {}).get("kiq_timeout_lines"):
        wb.append(f"{cases[PL]['kiq_timeout_lines']} 'clock policy: kiq -{ETIMEDOUT}' line(s)")
        bad[PL] = True
    if wb:
        bad[PL] = True
        put("am3 KIQ BLOCKED", "KIQ BLOCKED", "; ".join(wb) + f" (slower than {KIQ_MAX_NS} ns or timed out)")
        named.append("KIQ BLOCKED")
    if fault:
        put("am3 SUBMISSION FAULT", "SUBMISSION FAULT", "; ".join(fault))
        named.append("SUBMISSION FAULT")
    # ---- the classes, on the CP's words
    cls_i, rb_i, why_i = probe_judge(cases, PI, ("GRBM", "SQ", "GL2C"), "cp")
    cls_l, rb_l, why_l = probe_judge(cases, PL, ("GRBM", "SQ", "GL2C"), "cp")
    st_l = {} if (why_l or bad[PL] or bad[PI]) else stale(cases, PL, PI, cls_l, "cp")
    used = {}
    for n, cls, why in ((PI, cls_i, why_i), (PL, cls_l, why_l)):
        sub = "KIQ BLOCKED" if n == PL and wb else "SUBMISSION FAULT" if bad[n] else None
        if n == PI:
            txt = None if why else f"GRBM {cls['GRBM']}"
            more = None if why else (f"SQ {cls['SQ']}, GL2C {cls['GL2C']} reported, not used (design 207-208; the "
                                     "idle control judges them); the CP's words")
        else:
            txt = None if why else ", ".join(f"{b} {k}" + (" STALE" if b in st_l else "") for b, k in cls.items())
            more = None if why else "the CP's words"
        if why and sub:
            put(f"5.1 {n}", "NO CLASSES", f"{sub}: {why}")
        elif why:
            put(f"5.1 {n}", "NOT JUDGED", why)
            gate_nj.append(n)
        elif sub:
            put(f"5.1 {n}", "REPORTED, NOT JUDGED", f"{txt} ({sub}); {more}")
        else:
            used[n] = {"GRBM": cls["GRBM"]} if n == PI else dict(cls)
            put(f"5.1 {n}", txt, more)
    if st_l:
        put(f"5.1 {PL} STALE", "PROBE UNCLASSIFIED", "; ".join(f"{b}: R1 0x{v:x} = {PI}'s R5" for b, v in st_l.items())
            + " (am1 3.1 on the CP's words: a latch left by the previous probe)")
    gate_fail = rb_items(rep, put, (rb_i, rb_l))
    if any(k in ("STUCK", "NOT STARTED") for cl in used.values() for k in cl.values()):
        named.append("CP CANNOT SAMPLE")
    if any(k == "UNCLASSIFIED" for cl in used.values() for k in cl.values()):
        named.append("PROBE UNCLASSIFIED")
    # ---- CP SAMPLES
    why = (["KIQ BLOCKED"] if wb else []) + (["SUBMISSION FAULT"] if fault else [])
    need = [(PL, b) for b in ("SQ", "GL2C", "GRBM")] + [(PI, "GRBM")]
    why += [f"{n} {b} {used[n][b]}" + (" STALE" if n == PL and b in st_l else "")
            for n, b in need if n in used and used[n][b] not in LIVE_OR_LATCHED]
    if why:
        put("am3 CP SAMPLES", "NOT GIVEN", "; ".join(why))
        cp_ok = False
    elif PI not in used or PL not in used:
        put("am3 CP SAMPLES", "NOT JUDGED", "a probe not judged")
        cp_ok = None
    else:
        cp_ok = True
        ns = max(x["ns"] for n in (PI, PL) for x in probe(n)["cp"])
        put("am3 CP SAMPLES", "CP SAMPLES", f"SQ {used[PL]['SQ']}, GL2C {used[PL]['GL2C']} under L3; GRBM "
            f"{used[PI]['GRBM']} / {used[PL]['GRBM']}; every submission of both probes rc 0, left 0, the slowest "
            f"{ns} ns (<= {KIQ_MAX_NS})")
    # ---- the idle control (CP's words)
    idle_bad = None
    if why_i:
        put("am3 idle control", "NOT JUDGED", why_i)        # the idle probe's own item names it
    elif bad[PI]:
        put("am3 idle control", "NOT JUDGED", f"{PI}: SUBMISSION FAULT")
    else:
        R = probe_words(probe(PI), "cp")
        inc = {b: (R[2][b] - R[1][b], R[4][b] - R[3][b]) for b in ("SQ", "GL2C")}
        idle_bad = {b: v for b, v in inc.items() if v != (0, 0)}
        if idle_bad:
            put("am3 idle control", "IDLE INCREMENT", "; ".join(f"{PI} {b}: d23 {v[0]}, d45 {v[1]}" for b, v in
                                                                 idle_bad.items()) + " (0 required, the CP's words)")
            named.append("IDLE INCREMENT")
        else:
            put("am3 idle control", "PASS", f"{PI}: SQ and GL2C d23 = d45 = 0 (the CP's words)")
    # ---- the index control (R5's read set of the L3 probe)
    p5 = probe(PL).get("set5")
    if why_l:
        put("am3 index control", "NOT GIVEN", why_l)       # the L3 probe's own item names it
    elif not p5:
        put("am3 index control", "NOT GIVEN", f"{PL}: no 'probe cp set R5' line: R5's read set absent (am3 2)")
        gate_nj.append("the index control (R5's read set absent)")
    else:
        Q = set_req(p5)
        txt = "GL2C REQ, instance 0 to 15: " + " ".join(str(v) for v in Q)
        if len(set(Q)) == 1:
            put("am3 index control", "INDEX CONTROL FAILED", "all 16 equal (one instance's latched counter: the "
                "index writes did not take); " + txt)
            named.append("INDEX CONTROL FAILED")
        elif all(a <= b for a, b in zip(Q, Q[1:])):
            put("am3 index control", "INDEX CONTROL FAILED", "non-decreasing in copy order (one live counter read "
                "16 times: the index writes did not take); " + txt)
            named.append("INDEX CONTROL FAILED")
        else:
            put("am3 index control", "PASS", "neither all equal nor non-decreasing; " + txt)
    # ---- <pr>-idle-obs: no kiq and no cp flag (the gate)
    s = (cases.get(IO) or {}).get("status")
    if s and cases[IO]["passed"]:
        fl = {f: s["flags"].get(f, 0) for f in ("kiq", "cp")}
        if any(fl.values()):
            put(f"am3 {IO} flags", "IDLE-OBS FLAG", f"kiq {fl['kiq']}, cp {fl['cp']} (0 required)")
            named.append("IDLE-OBS FLAG")
        else:
            put(f"am3 {IO} flags", "PASS", "kiq 0, cp 0")
    if gate_fail:
        named.append("RB FIELD DIFF")
    if cp_ok is False and not named:
        named.append("CP SAMPLES NOT GIVEN")
    classes = dict(used[PL]) if PL in used else None
    if classes and PI in used and used[PI]["GRBM"] == "LIVE":
        classes["GRBM"] = "LIVE"        # either probe LIVE: the conservative skew
    pmask = probe_mask(probe(PL)["rb"]) if rb_l is not None else None
    return named, gate_nj, gate_fail, classes, pmask


def report_p4(cases, rep, pr="p4"):
    """Am3 2, reported and never judged: each probe submission's time; the CPU's MMIO words beside the
    CP's (their classes and R1-R5); from R5's read set the two SEs' SQ counts and the CP's
    GRBM_GFX_INDEX word; p4-idle-obs's t_seq (the submit-to-fence time of each period)."""
    for n in (f"{pr}-probe-idle", f"{pr}-probe-L3"):
        p = (((cases.get(n) or {}).get("status") or {}).get("probe")) or {}
        if p.get("cp"):
            rep["notes"].append(f"{n}: KIQ submissions: " + ", ".join(
                f"{x['name']} {x['kind']} rc {x['rc']} {x['ns']} ns left {x['left']}" for x in p["cp"]))
        for src, who in (("cp", "the CP's copies"), ("cpu", "the CPU's MMIO words (never judged)")):
            R = probe_words(p, src)
            if R:
                rep["notes"].append(f"{n}: {who}: " + "; ".join(
                    f"{b} {classify([r[b] for r in R])} [" + " ".join(str(r[b]) for r in R) + "]"
                    for b in ("GRBM", "SQ", "GL2C")))
        if p.get("set5"):
            w = p["set5"]
            rep["notes"].append(f"{n}: R5's read set: SQ counters 2, 5, 7 SE 0 {set_sq(w, 0)}, SE 1 {set_sq(w, 1)}; "
                                f"the CP's GRBM_GFX_INDEX 0x{w[SET_IDX]:08x}; CP_PERFMON_CNTL 0x{w[0]:08x}")
    s = (cases.get(f"{pr}-idle-obs") or {}).get("status")
    if s and s["t_seq"]["count"]:
        t = s["t_seq"]
        rep["notes"].append(f"{pr}-idle-obs: t_seq (submit-to-fence) count {t['count']}, mean "
                            f"{t['sum'] / t['count']:.0f} ns, min {t['min']}, max {t['max']} ns")


# ---------------------------------------------------------------- run P6 (am5 4)
def s7_control(cases, n):
    """Am5 4's S7 CONTROL of one S7 case: (class PASS / FAILED / NOT JUDGED, text). SE 0's INSTS_VALU and
    GL2C instance 0's REQ must increase from its PCS1's first sample to its last; the file must be S7's
    full sampler (SQ and GL2C sampled, 2 SEs, 16 GL2C instances) with at least two samples. Am5 4
    ("-L3a failing ... a STOP"): the S7 case itself failing (absent, its exit not 0 such as pc_sample's
    21-25, its PCS1 failing a data check, not the full sampler, fewer than two samples) is FAILED too;
    only a case whose kernel log is already a STOP (or UNEXPECTED FLAG) is NOT JUDGED here."""
    c = cases.get(n)
    if c is not None and (c.get("klog") or c.get("kflag")):
        return "NOT JUDGED", usable(cases, n)
    why = usable(cases, n)
    if why:
        return "FAILED", why + " (the S7 case did not give its data)"
    x = cases[n]["s7"]
    if not x["flags"] & 1 or (x["n_se"], x["n_gl2c"]) != (2, N_GL2C):
        return "FAILED", (f"{n}: the PCS1 file is not S7's full sampler (flags 0x{x['flags']:x}, {x['n_se']} SEs, "
                              f"{x['n_gl2c']} GL2C instances)")
    if x["n"] < 2:
        return "FAILED", f"{n}: {x['n']} sample(s) in its PCS1 file, 2 needed"
    (v0, v1), (q0, q1) = x["valu"], x["req"]
    txt = f"{n}: SE 0 INSTS_VALU {v0} -> {v1}, GL2C instance 0 REQ {q0} -> {q1} over {x['n']} samples"
    if v1 > v0 and q1 > q0:
        return "PASS", txt
    return "FAILED", txt + " (both must increase)"


def load_between(cases):
    """Am5 4's LOAD BETWEEN, p6-probe-L3's precondition: (True / False / None, text). One dispatch window
    [c0, c1] of its .pms lies between the entry sample's cp_e and R3's cp_s, and another between R3's
    cp_e and R5's cp_s, all on the CP's time line (S7's B9: a window inside only if both ends are)."""
    n = "p6-probe-L3"
    why = usable(cases, n)
    if why:
        return None, why
    cp = {x["name"]: x for x in cases[n]["status"]["probe"]["cp"]}
    W = cases[n]["windows"]

    def inside(a, b):
        return [k for k, (c0, c1) in enumerate(W) if a <= c0 and c1 <= b]
    e, r3, r5 = cp["entry"], cp["R3"], cp["R5"]
    w1, w2 = inside(e["cp_e"], r3["cp_s"]), inside(r3["cp_e"], r5["cp_s"])
    txt = (f"{len(W)} dispatch windows; between the entry's cp_e {e['cp_e']} and R3's cp_s {r3['cp_s']}: "
           f"{len(w1)}; between R3's cp_e {r3['cp_e']} and R5's cp_s {r5['cp_s']}: {len(w2)}")
    return (bool(w1) and bool(w2)), txt


def p6_ib_faults(n, x, idle):
    """Am5 4's per-IB rules of one probe IB: the reasons it is a SUBMISSION FAULT (empty: none)."""
    why = []
    if x["rc"]:
        why.append(f"rc {errno_text(x['rc'])}")
    elif x["left"]:
        why.append(f"{x['left']} dword(s) left at the sentinel")
    else:
        if x["cp_s"] is None or x["cp_e"] is None:
            pass                # not 0004's line: the data check (gfx_checks) names it
        elif not x["cp_s"] < x["cp_e"]:
            why.append(f"cp_s {x['cp_s']} not before cp_e {x['cp_e']}")
        elif x["cp_e"] - x["cp_s"] > SPAN_MAX_TICKS:
            why.append(f"S7's span {x['cp_e'] - x['cp_s']} CP ticks > {SPAN_MAX_TICKS}")
        if idle and x["ns"] > IDLE_IB_MAX_NS:
            why.append(f"submit to signal {x['ns']} ns > {IDLE_IB_MAX_NS} ns at idle")
        elif x["ns"] > IB_BOUND_NS:
            why.append(f"submit to signal {x['ns']} ns > {IB_BOUND_NS} ns")
    return why


def p6_obs_faults(c):
    """Am5 4's cost limits on p6-idle-obs's IBs (every record with a sample: cp_s cp_e not 0 0) and its
    failed IBs (a record with the gfx or cp flag): [reason]."""
    out = []
    for x in c.get("samples") or []:
        why = []
        if x["flags"] & F_GFX:
            why.append("flag gfx (an IB failed)")
        if x["flags"] & F_CP:
            why.append("flag cp (a dword left at the sentinel)")
        if x["cp_s"] or x["cp_e"]:
            if not x["cp_s"] < x["cp_e"]:
                why.append(f"cp_s {x['cp_s']} not before cp_e {x['cp_e']}")
            elif x["cp_e"] - x["cp_s"] > SPAN_MAX_TICKS:
                why.append(f"S7's span {x['cp_e'] - x['cp_s']} CP ticks > {SPAN_MAX_TICKS}")
            if x["t_seq"] > IDLE_IB_MAX_NS:
                why.append(f"submit to signal {x['t_seq']} ns > {IDLE_IB_MAX_NS} ns at idle")
        if why:
            out.append(f"{c['name']} seq {x['seq']}: " + "; ".join(why))
    return out


def judge_p6(cases, rep, put):
    """Am5 4, run P6's judgement (every sample S7's span in a kernel IB on the GFX ring, the CP's copies):
    (named, not judged, RB FIELD DIFF list, classes, the probe mask).
    - S7 CONTROL (p6-s7-L3a before the probes, p6-s7-L3b after p6-idle-obs, s7_control()): either
      FAILED is a STOP and every CP verdict NOT JUDGED; either NOT JUDGED leaves them NOT JUDGED.
    - LOAD BETWEEN (load_between()), p6-probe-L3's precondition alone: not met, that probe NOT JUDGED
      (LOAD NOT BETWEEN), never CP CANNOT SAMPLE.
    - SUBMISSION FAULT, either probe and p6-idle-obs: a failed or timed-out IB (rc not 0, the
      `clock policy: gfx -110` line in p6-probe-L3), a sentinel left, cp_s not before cp_e, S7's span
      over 4000 CP ticks, submit to signal over 1 ms at idle (over 1000 ms under L3). Named with the
      case, the IB and the error; that probe's classes reported, not judged.
    - The classes are run P's per block on the CP's words R1-R5: SQ and GL2C judged in p6-probe-L3
      only, GRBM in both probes; STALE (on the CP's words) or UNCLASSIFIED gives PROBE UNCLASSIFIED.
    - CP CANNOT SAMPLE: a used block NOT STARTED or STUCK (only probes whose IBs all passed are used,
      only with S7 CONTROL passed). CP SAMPLES: p6-probe-L3's SQ and GL2C, both probes' GRBM LIVE or
      LATCHED, no SUBMISSION FAULT, S7 CONTROL passed, LOAD BETWEEN met.
    - The idle control: p6-probe-idle's SQ d23 = d45 = 0 on the CP's words (IDLE INCREMENT); GL2C at
      idle reported, not judged. The index control: as am3 on p6-probe-L3's R5 read set (with LOAD
      BETWEEN met). p6-idle-obs: a gfx, cp or wait flag fails the gate (IDLE-OBS FLAG).
    The CPU's MMIO words, GL2C at idle and the L3 latencies are reported (report_p6), never judged."""
    named, gate_nj = [], []
    PI, PL, IO = "p6-probe-idle", "p6-probe-L3", "p6-idle-obs"
    gone = [n for n in RUN_P6 if n not in cases]
    if gone:
        put("am5 run P6 cases", "NOT JUDGED", "absent: " + ", ".join(gone)
            + " (the run stopped early or the cases were skipped; a hang is the operator's GPU WEDGED, am5 4)")
        gate_nj.append(f"run P6's cases absent ({len(gone)})")

    def probe(n):
        return (((cases.get(n) or {}).get("status") or {}).get("probe")) or {}
    # ---- S7 CONTROL
    s7 = {n: s7_control(cases, n) for n in S7_CASES}
    for n, (k, t) in s7.items():
        put(f"am5 S7 CONTROL {n}", k, t)
    s7_bad = [n for n, (k, _) in s7.items() if k == "FAILED"]
    s7_ok = all(k == "PASS" for k, _ in s7.values())
    if s7_bad:
        rep["s7_stop"] = s7_bad
        rep["stops"].append("S7 CONTROL FAILED in " + ", ".join(s7_bad) + (" (the image or boot does not count what "
                            "S7 counted)" if "p6-s7-L3a" in s7_bad else " (0004 left damage)"))
    if not s7_ok:
        gate_nj.append("every CP verdict (S7 CONTROL " + ("FAILED" if s7_bad else "NOT JUDGED") + ")")
    # ---- LOAD BETWEEN
    lb, lb_txt = load_between(cases)
    put("am5 LOAD BETWEEN", "MET" if lb else "LOAD NOT BETWEEN" if lb is False else "NOT JUDGED", lb_txt)
    if lb is False:
        gate_nj.append(f"{PL} (LOAD NOT BETWEEN)")
    # ---- SUBMISSION FAULT
    fault = []
    bad = {PI: False, PL: False}
    for n in (PI, PL):
        for x in probe(n).get("cp", []):
            why = p6_ib_faults(n, x, n == PI)
            if why:
                span = "-" if x["cp_s"] is None else x["cp_e"] - x["cp_s"]
                fault.append(f"{n} {x['name']} ({x['kind']}): " + "; ".join(why) + f" (rc {errno_text(x['rc'])}, "
                             f"{x['ns']} ns, span {span}, left {x['left']})")
                bad[n] = True
    if (cases.get(PL) or {}).get("gfx_timeout_lines"):
        fault.append(f"{PL}: {cases[PL]['gfx_timeout_lines']} 'clock policy: gfx -{ETIMEDOUT}' line(s)")
        bad[PL] = True
    if cases.get(IO) and cases[IO]["passed"]:
        fault += p6_obs_faults(cases[IO])
    if fault:
        if s7_ok:
            put("am5 SUBMISSION FAULT", "SUBMISSION FAULT", "; ".join(fault))
            named.append("SUBMISSION FAULT")
        else:
            put("am5 SUBMISSION FAULT", "NOT JUDGED", "S7 CONTROL not passed; reported: " + "; ".join(fault))
    # ---- the classes, on the CP's words
    cls_i, rb_i, why_i = probe_judge(cases, PI, ("GRBM", "SQ", "GL2C"), "cp")
    cls_l, rb_l, why_l = probe_judge(cases, PL, ("GRBM", "SQ", "GL2C"), "cp")
    st_l = {} if (why_l or bad[PL] or bad[PI] or not lb) else stale(cases, PL, PI, cls_l, "cp")
    used = {}
    for n, cls, why in ((PI, cls_i, why_i), (PL, cls_l, why_l)):
        sub = ("SUBMISSION FAULT" if bad[n] else "S7 CONTROL not passed" if not s7_ok
               else "LOAD NOT BETWEEN" if n == PL and lb is False else "LOAD BETWEEN NOT JUDGED" if n == PL and lb is None
               else None)
        if n == PI:
            txt = None if why else f"GRBM {cls['GRBM']}"
            more = None if why else (f"SQ {cls['SQ']}, GL2C {cls['GL2C']} reported, not used (the idle control judges "
                                     "SQ; GL2C at idle reported, am5 4); the CP's words")
        else:
            txt = None if why else ", ".join(f"{b} {k}" + (" STALE" if b in st_l else "") for b, k in cls.items())
            more = None if why else "the CP's words"
        if why and bad[n]:
            put(f"5.1 {n}", "NO CLASSES", f"SUBMISSION FAULT: {why}")
        elif why:
            put(f"5.1 {n}", "NOT JUDGED", why)
            gate_nj.append(n)
        elif sub:
            put(f"5.1 {n}", "REPORTED, NOT JUDGED", f"{txt} ({sub}); {more}")
        else:
            used[n] = {"GRBM": cls["GRBM"]} if n == PI else dict(cls)
            put(f"5.1 {n}", txt, more)
    if st_l and s7_ok:
        put(f"5.1 {PL} STALE", "PROBE UNCLASSIFIED", "; ".join(f"{b}: R1 0x{v:x} = {PI}'s R5" for b, v in st_l.items())
            + " (am1 3.1 on the CP's words: a latch left by the previous probe)")
    gate_fail = rb_items(rep, put, (rb_i, rb_l))
    if any(k in ("STUCK", "NOT STARTED") for cl in used.values() for k in cl.values()):
        named.append("CP CANNOT SAMPLE")
    if any(k == "UNCLASSIFIED" for cl in used.values() for k in cl.values()):
        named.append("PROBE UNCLASSIFIED")
    # ---- CP SAMPLES
    cp_ok = None
    if not s7_ok:
        put("am5 CP SAMPLES", "NOT JUDGED", "S7 CONTROL " + ("FAILED: " + ", ".join(s7_bad) if s7_bad else "not judged"))
    else:
        why = ["SUBMISSION FAULT"] if fault else []
        need = [(PL, b) for b in ("SQ", "GL2C", "GRBM")] + [(PI, "GRBM")]
        why += [f"{n} {b} {used[n][b]}" + (" STALE" if n == PL and b in st_l else "")
                for n, b in need if n in used and used[n][b] not in LIVE_OR_LATCHED]
        if why:
            put("am5 CP SAMPLES", "NOT GIVEN", "; ".join(why))
            cp_ok = False
        elif PI not in used or PL not in used:
            put("am5 CP SAMPLES", "NOT JUDGED", "a probe not judged" + ("" if lb else f" ({PL}: LOAD BETWEEN not met)"))
        else:
            cp_ok = True
            X = [x for n in (PI, PL) for x in probe(n)["cp"]]
            put("am5 CP SAMPLES", "CP SAMPLES", f"SQ {used[PL]['SQ']}, GL2C {used[PL]['GL2C']} under L3; GRBM "
                f"{used[PI]['GRBM']} / {used[PL]['GRBM']}; every IB of both probes rc 0, left 0, S7's span "
                f"{min(x['cp_e'] - x['cp_s'] for x in X)}-{max(x['cp_e'] - x['cp_s'] for x in X)} CP ticks "
                f"(<= {SPAN_MAX_TICKS}), the idle probe's slowest {max(x['ns'] for x in probe(PI)['cp'])} ns "
                f"(<= {IDLE_IB_MAX_NS})")
    # ---- the idle control (SQ on the CP's words; GL2C reported)
    idle_bad = None
    if why_i:
        put("am5 idle control", "NOT JUDGED", why_i)
    elif bad[PI]:
        put("am5 idle control", "NOT JUDGED", f"{PI}: SUBMISSION FAULT")
    else:
        R = probe_words(probe(PI), "cp")
        d = (R[2]["SQ"] - R[1]["SQ"], R[4]["SQ"] - R[3]["SQ"])
        g = (R[2]["GL2C"] - R[1]["GL2C"], R[4]["GL2C"] - R[3]["GL2C"])
        rep["notes"].append(f"{PI}: GL2C at idle (reported, not judged, am5 4): d23 {g[0]}, d45 {g[1]} (the CP's words)")
        if d != (0, 0):
            idle_bad = d
            put("am5 idle control", "IDLE INCREMENT", f"{PI} SQ: d23 {d[0]}, d45 {d[1]} (0 required, the CP's words)")
            named.append("IDLE INCREMENT")
        else:
            put("am5 idle control", "PASS", f"{PI}: SQ d23 = d45 = 0 (the CP's words); GL2C d23 {g[0]}, d45 {g[1]} "
                "reported")
    # ---- the index control (R5's read set of the L3 probe)
    p5 = probe(PL).get("set5")
    if why_l:
        put("am5 index control", "NOT GIVEN", why_l)
    elif not lb:
        put("am5 index control", "NOT JUDGED", f"{PL}: LOAD BETWEEN " + ("not met" if lb is False else "not judged"))
    elif not p5:
        put("am5 index control", "NOT GIVEN", f"{PL}: no 'probe cp set R5' line: R5's read set absent (am3 2)")
        gate_nj.append("the index control (R5's read set absent)")
    else:
        Q = set_req(p5)
        txt = "GL2C REQ, instance 0 to 15: " + " ".join(str(v) for v in Q)
        if len(set(Q)) == 1:
            put("am5 index control", "INDEX CONTROL FAILED", "all 16 equal (one instance's latched counter: the "
                "index writes did not take); " + txt)
            named.append("INDEX CONTROL FAILED")
        elif all(a <= b for a, b in zip(Q, Q[1:])):
            put("am5 index control", "INDEX CONTROL FAILED", "non-decreasing in copy order (one live counter read "
                "16 times: the index writes did not take); " + txt)
            named.append("INDEX CONTROL FAILED")
        else:
            put("am5 index control", "PASS", "neither all equal nor non-decreasing; " + txt)
    # ---- p6-idle-obs: no gfx, cp or wait flag (the gate)
    s = (cases.get(IO) or {}).get("status")
    if s and cases[IO]["passed"]:
        fl = {f: s["flags"].get(f, 0) for f in ("gfx", "cp", "wait")}
        if any(fl.values()):
            put(f"am5 {IO} flags", "IDLE-OBS FLAG", ", ".join(f"{k} {v}" for k, v in fl.items()) + " (0 required)")
            named.append("IDLE-OBS FLAG")
        else:
            put(f"am5 {IO} flags", "PASS", "gfx 0, cp 0, wait 0")
    if gate_fail:
        named.append("RB FIELD DIFF")
    if cp_ok is False and not named:
        named.append("CP SAMPLES NOT GIVEN")
    classes = dict(used[PL]) if PL in used else None
    if classes and PI in used and used[PI]["GRBM"] == "LIVE":
        classes["GRBM"] = "LIVE"
    pmask = probe_mask(probe(PL)["rb"]) if rb_l is not None else None
    return named, gate_nj, gate_fail, classes, pmask


def p6_next(named, rep):
    """Am5 5: what follows a failed gate, by its first name."""
    if "CP CANNOT SAMPLE" in named:
        return ("CP CANNOT SAMPLE with S7 CONTROL passed: next is the research note's A, RLC SPM "
                "(counter-paths-research.md, fact 3), am5 5")
    if "SUBMISSION FAULT" in named:
        return "SUBMISSION FAULT: named, fixed in an amendment before any rerun (am5 5)"
    return "back to the author with the data (am5 5)"


def report_p6(cases, rep):
    """Am5 4, reported and never judged: the uptime and boot id (p6-safe); each entry's `ib` and `gfx`
    lines; each probe IB (kind, rc, submit to signal, S7's span in CP ticks, left); the CPU's MMIO words
    beside the CP's; R5's read set's SQ counts and the CP's GRBM_GFX_INDEX; the L3 latencies (min,
    median, max of p6-probe-L3's IBs); p6-idle-obs's t_seq, spans and wait count."""
    c = cases.get("p6-safe")
    if c is not None and c["passed"]:
        b = c.get("boot")
        rep["notes"].append("p6-safe: " + (f"uptime {b[0]} s, boot_id {b[-1]}" if b and len(b) == 3 else
                                           f"uptime and boot id not recorded as expected ({b!r})"))
    for n in ("p6-probe-idle", "p6-probe-L3", "p6-idle-obs"):
        s = (cases.get(n) or {}).get("status")
        if s:
            rep["notes"].append(f"{n}: " + (ib_text(s["ib"]) if s["ib"] and s["ib"]["rc"] is not None else
                                             "ib none" if s["ib"] else "no ib line") + f"; {gfx_text(s.get('gfx'))}")
    for n in ("p6-probe-idle", "p6-probe-L3"):
        p = (((cases.get(n) or {}).get("status") or {}).get("probe")) or {}
        X = p.get("cp") or []
        if X:
            rep["notes"].append(f"{n}: GFX-ring IBs: " + ", ".join(
                f"{x['name']} {x['kind']} rc {x['rc']} {x['ns']} ns span "
                f"{'-' if x['cp_s'] is None else x['cp_e'] - x['cp_s']} left {x['left']}" for x in X))
        if n == "p6-probe-L3" and X:
            ns = sorted(x["ns"] for x in X)
            rep["notes"].append(f"{n}: L3 latencies (reported, judged only against {IB_BOUND_NS} ns): min {ns[0]}, "
                                f"median {statistics.median(ns):.0f}, max {ns[-1]} ns over {len(ns)} IBs")
        for src, who in (("cp", "the CP's copies"), ("cpu", "the CPU's MMIO words (never judged)")):
            R = probe_words(p, src)
            if R:
                rep["notes"].append(f"{n}: {who}: " + "; ".join(
                    f"{b} {classify([r[b] for r in R])} [" + " ".join(str(r[b]) for r in R) + "]"
                    for b in ("GRBM", "SQ", "GL2C")))
        if p.get("set5"):
            w = p["set5"]
            rep["notes"].append(f"{n}: R5's read set: SQ counters 2, 5, 7 SE 0 {set_sq(w, 0)}, SE 1 {set_sq(w, 1)}; "
                                f"the CP's GRBM_GFX_INDEX 0x{w[SET_IDX]:08x}; CP_PERFMON_CNTL 0x{w[0]:08x}")
    c = cases.get("p6-idle-obs")
    if c and c.get("status") and c["status"]["t_seq"]["count"]:
        t = c["status"]["t_seq"]
        S = [x for x in c.get("samples") or [] if x["cp_s"] or x["cp_e"]]
        sp = sorted(x["cp_e"] - x["cp_s"] for x in S)
        rep["notes"].append(f"p6-idle-obs: t_seq (submit to signal) count {t['count']}, mean {t['sum'] / t['count']:.0f} ns, "
                            f"min {t['min']}, max {t['max']} ns; wait {c['status']['flags'].get('wait', 0)}"
                            + (f"; S7's span {sp[0]}-{sp[-1]} CP ticks, median {statistics.median(sp):.0f}" if sp else ""))


def judge_m(cases, rep, put, out, classes, pmask, IO):
    diff, blind, nj, core_nj, gfx = [], [], [], [], []
    obs_why = {}

    def ow(n, allow=()):
        if (n, allow) not in obs_why:
            obs_why[(n, allow)] = obs_checks(cases, n, pmask, allow)
        return obs_why[(n, allow)]

    refs = {(P, L): ref_pair(cases, P, L) for P in (1000, 2000) for L in ("L1", "L2", "L3")}
    j2res = {}
    for P in (1000, 2000):
        for L in ("L1", "L2", "L3"):
            obs = f"m1-obs-{P}-{L}"
            for X in J2_X[L]:
                key = f"J2 {P} {L} {PC_NAME[X]}"
                why = ow(obs)
                r, why = (None, why) if why else j2(cases, obs, P, L, X, classes, refs[(P, L)])
                j2res[(P, L, X)] = r
                if r is None:
                    put(key, "NOT JUDGED", why)
                    nj.append(key)
                else:
                    put(key, r["cls"], j2_text(r))
                    if r["cls"] == "FAIL":
                        diff.append(key)
    # ---- J1 and C2 (design 259-266, 317-318)
    for P in J1_LOADS_P:
        obs = f"m1-obs-{P}-L1"
        why = ow(obs) or (None if cases[obs]["load"]["reps"] else f"{obs}: no repetition")
        if why:
            put(f"J1 {P}", "NOT JUDGED", why)
            put(f"C2 {P}", "NOT JUDGED", why)
            core_nj += [f"J1 {P}", f"C2 {P}"]
            continue
        c = cases[obs]
        n = len(c["load"]["reps"])
        if n != J1_REPS:
            why = f"{obs}: {n} repetitions, {J1_REPS} required (design 264)"
            put(f"J1 {P}", "NOT JUDGED", why)
            put(f"C2 {P}", "NOT JUDGED", why)
            core_nj += [f"J1 {P}", f"C2 {P}"]
            continue
        want = J1_PER_REP * n
        got = sum(x["d"]["valu"] for x in after_start(c))
        left = c["status"]["total"]["valu"] - got
        ok = abs(got - want) <= J1_TOL
        put(f"J1 {P}", "PASS" if ok else "FAIL",
            f"INSTS_VALU after the start {got} {'=' if ok else '!='} {want} ({n} x {J1_PER_REP}); "
            f"before the start {left} (reported)")
        if not ok:
            diff.append(f"J1 {P}")
        # SE 0's total is session-wide: the leftover before the start may lie on either SE, so SE 0
        # alone could meet J1 for any value in [se0 - leftover, se0]
        se0 = c["status"]["se0"]["valu"]
        if se0 - left <= want <= se0:
            put(f"C2 {P}", "CONTROL BLIND", f"SE 0 alone [{se0 - left}, {se0}] can meet J1's {want}")
            blind.append(f"C2 {P}")
        else:
            put(f"C2 {P}", "FAILS AS REQUIRED", f"SE 0 alone [{se0 - left}, {se0}] excludes {want}")
    # ---- J3 (design 300-302)
    for P in (1000, 2000):
        obs = f"m1-obs-{P}-L1"
        why = ow(obs)
        if why:
            put(f"J3 {P} L1", "NOT JUDGED", why)
            nj.append(f"J3 {P} L1")
            continue
        t = cases[obs]["status"]["total"]
        ok = t["lds"] == 0 and t["exp"] == 0
        put(f"J3 {P} L1", "PASS" if ok else "FAIL", f"INSTS_LDS {t['lds']}, INSTS_EXP {t['exp']} (0 required)")
        if not ok:
            diff.append(f"J3 {P} L1")
    why = ow(IO)
    if why:
        put("J3 idle", "NOT JUDGED", why)
        nj.append("J3 idle")
    else:
        t = cases[IO]["status"]["total"]
        ok = all(t[x] == 0 for x in ("valu", "lds", "exp", "req"))
        put("J3 idle", "PASS" if ok else "FAIL", ", ".join(f"{PC_NAME[x]} {t[x]}" for x in ("valu", "lds", "exp", "req"))
            + " (0 required)")
        if not ok:
            diff.append("J3 idle")
    # ---- J4 (design 304-306)
    for P in (1000, 2000):
        for L, X in (("L2", "lds"), ("L3", "req")):
            r = j2res[(P, L, X)]
            key = f"J4 {P} {L} {PC_NAME[X]}"
            if r is None:
                put(key, "NOT JUDGED", "its J2 not judged")
                nj.append(key)
            else:
                put(key, "PASS" if r["a"] > 0 else "FAIL", f"rate {r['a']:.6g} per COUNT tick")
                if not r["a"] > 0:
                    diff.append(key)
    l4 = "m1-obs-1000-L4"
    why = ow(l4)
    if why:
        put("J4 1000 L4 INSTS_EXP", "NOT JUDGED", why)
        nj.append("J4 L4")
    else:
        c = cases[l4]
        S = after_start(c)
        e = c["status"]["total"]["exp"]
        put("J4 1000 L4 INSTS_EXP", "PASS" if e > 0 else "FAIL", f"total {e}")
        if not e > 0:
            diff.append("J4 L4")
        if len(S) > 1 and S[-1]["t0"] > S[0]["t0"]:
            rate = sum(x["d"]["exp"] for x in S[1:]) / ((S[-1]["t0"] - S[0]["t0"]) / CP_TICK_NS)
            rep["notes"].append(f"L4 INSTS_EXP {rate:.4g} per CP tick over the session after the start "
                                f"(S7's {L4_EXP_PER_TICK}, pc_sample windows: not comparable)")
    # ---- C1 (design 310-316)
    ctl = "m1-ctl-1000-L1"
    why = ow(ctl, ("sel",))
    s = cases[ctl]["status"] if not why else None
    if why:
        put("C1", "NOT JUDGED", why)
        core_nj.append("C1")
    elif s["flags"]["sel"] != s["periods"] or any(x["flags"] != 1 for x in cases[ctl]["samples"]):
        put("C1", "CONTROL BLIND", f"sel in {s['flags']['sel']} of {s['periods']} periods (every one required)")
        blind.append("C1")
    else:
        r, why = j2(cases, ctl, 1000, "L1", "valu", classes, refs[(1000, "L1")])
        if r is None:
            put("C1", "NOT JUDGED", why)
            core_nj.append("C1")
        elif r["cls"] == "PASS":
            put("C1", "CONTROL BLIND", "J2 passes with INSTS_SALU in slot 2: " + j2_text(r))
            blind.append("C1")
        else:
            put("C1", "FAILS AS REQUIRED", j2_text(r) + f"; sel in every period (S7's K-d ratio {C1_SALU_RATIO:.3f})")
    # ---- C3 (design 319-321)
    why = usable(cases, "m1-foreign-pc")
    if why:
        put("C3", "NOT JUDGED", why)
        core_nj.append("C3")
    else:
        f = cases["m1-foreign-pc"]["status"]["flags"]
        if f["reset"] or f["cntl"]:
            put("C3", "FAILS AS REQUIRED", f"reset {f['reset']}, cntl {f['cntl']}")
        else:
            put("C3", "CONTROL BLIND", "neither reset nor cntl counted")
            blind.append("C3")
    # ---- run M's GFXOFF reads (design 179)
    for n in ("m1-gfxoff-pre", "m1-gfxoff-post"):
        why = usable(cases, n)
        if why:
            put(f"5.3 {n}", "NOT JUDGED", why)
            nj.append(n)
        elif cases[n]["gfxoff"] != 0:
            put(f"5.3 {n}", "GFXOFF SEEN", f"amdgpu_gfxoff {cases[n]['gfxoff']}")
            gfx.append(n)
    report_cost(cases, rep)
    parts = ([f"CPU COUNTERS DIFFER: {', '.join(diff)}"] if diff else [])         + ([f"GFXOFF SEEN: {', '.join(gfx)}"] if gfx else [])         + ([f"CONTROL BLIND: {', '.join(blind)}"] if blind else []) + stop_part(cases, rep)
    if parts:
        v = "; ".join(parts + ([f"NOT JUDGED: {', '.join(core_nj + nj)}"] if core_nj or nj else []))
    elif core_nj:
        v = "NOT JUDGED: " + ", ".join(core_nj + nj)
    elif nj:
        v = "CPU COUNTERS MATCH on the judged points; NOT JUDGED: " + ", ".join(nj)
    else:
        v = "CPU COUNTERS MATCH"
    rc = 1 if (rep["stops"] or blind or core_nj or nj) else 0
    return finish(rep, out, v, rc)


def stop_part(cases, rep):
    """Design 5.4 / 361: a kernel log not as section 6 says ends the sequence: no MATCH, no GATE PASSED.
    Am5 4: so does a failed S7 CONTROL (rep["s7_stop"])."""
    if not rep["stops"]:
        return []
    out = []
    k = [n for n in cases if cases[n].get("klog")]
    if k:
        out.append("STOP: the kernel log of " + ", ".join(k))
    if rep.get("s7_stop"):
        out.append("STOP: S7 CONTROL FAILED in " + ", ".join(rep["s7_stop"]))
    return out


def report_cost(cases, rep):
    """Design 4d, 342: t_seq and the work's time, the period's jitter (reported, never judged)."""
    for n in sorted(cases):
        c = cases[n]
        s = c.get("status")
        if not s or not c.get("samples") or not s["t_seq"]["count"]:
            continue
        ts, tw = s["t_seq"], s["t_work"]
        d = [b["t0"] - a["t0"] for a, b in zip(c["samples"], c["samples"][1:])]
        rep["notes"].append(
            f"{n}: t_seq mean {ts['sum'] / ts['count'] / 1e3:.1f} us (max {ts['max'] / 1e3:.1f}), "
            f"{ts['sum'] / ts['count'] / PERIOD_NS:.2%} of 10 ms; work mean "
            f"{tw['sum'] / max(tw['count'], 1) / 1e3:.1f} us; period "
            + (f"{min(d) / 1e6:.3f} / {statistics.median(d) / 1e6:.3f} / {max(d) / 1e6:.3f} ms" if d else "-"))


def finish(rep, out, verdict, rc):
    for n in rep["notes"]:
        if n.startswith(("p1-", "p2-", "p3-", "p4-", "p5-", "p6-", "m1-", "L4")):
            out(f"reported: {n}")
    if rep["rb_outside"]:
        out("reported: RB OUTSIDE (fails nothing): " + "; ".join(sorted(set(rep["rb_outside"]))))
    rep["verdict"] = verdict
    out(f"step 1 verdict: {verdict}")
    return rc, rep


def main(argv):
    if argv == ["--selftest"]:
        import policy_judge_selftest
        return policy_judge_selftest.run()
    if not argv or any(a.startswith("-") for a in argv):
        print(__doc__.split("\n\n")[1], file=sys.stderr)
        return 3
    try:
        cases = load(argv)
    except InputError as e:
        print(f"input error: {e}")
        return 3
    rc, _ = judge(cases)
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
