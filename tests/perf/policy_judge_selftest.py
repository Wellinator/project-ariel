#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S9 step 1: policy_judge.py's selftest (python3 -I policy_judge.py --selftest).

Synthetic captures of runs P and M (tests/plans/perf-policy.tests) are written as files in 0004's
formats (csp_mode_show(), csp_samples_show(), pm_sample's PMS1, char_fdinfo.sh) and read with the
judge's own readers; then each world changes one thing in the read cases and must get its class:
every probe class, the read-back classes, GFXOFF, the gate's verdicts, J1-J4 failing alone, each
control C1-C3 blind alone, each data check alone (NOT JUDGED or a STOP), the readers' refusals, the
plan's case list and J1's constant against char_vcount.json. The board model (invented, no board
value): COUNT advances P / 1000 per ns; each load repetition emits its counts uniformly over its
dispatch; the references' in-IB counts are the same rates times COUNT, with a 1e-6 wander per
repetition; the probe is LATCHED in every block; CP_PERFMON_CNTL reads back 0x001 (RB OUTSIDE).
Run P2 (step1-amendment-1.md section 5) is the same world under p2-* names, every status block of
P2 and M carrying `ib 0 <ns>`; run P's status blocks carry none (0004 before amendment 1). Then
amendment 1's controls: STALE (3.1), GRBM_GFX_INDEX under 0xC0FFFFFF (3.2), the kernel-log rule
(3.3), ENTRY IB FAILED and the `ib` line's data check (5). Run P3 (step1-amendment-2.md section 2)
is the same world under p3-* names in amendment 2's shape (every status block with `kiq`, the flags
line with ` kiq <n>`, each sample line with the raw GRBM_GFX_INDEX word), judged with run M in the
same shape (M3); then amendment 2's controls: KIQ SAMPLES, KIQ BLOCKED against a STOP, CPU CANNOT
SAMPLE only after good submissions, PROBE UNCLASSIFIED (late latch, STALE), the idle control, the
`kiq` line's data checks, the KIQ kernel-log rules and the readers of both shapes. Run P4
(step1-amendment-3.md section 2) is the CP's probe (`probe cp` lines, R5's read set, variant `sr`);
run P5 (step1-amendment-4.md section 2) is run P4 under p5-* names with every "sr" an "sre": a pass,
each image's kind refused in the other run, the -110 exemption in p5-probe-L3 only, and a run whose
captures stop after p5-probe-idle.
"""
import contextlib
import copy
import io
import os
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import policy_judge as J            # noqa: E402
import char_judge as cj             # noqa: E402
import char_judge_selftest as CS    # noqa: E402  (pm_sample's pair sequences, kind 9, PMS1 writer)

PERIOD = 10_000_000                 # ns, the work's period
REPS = 3                            # pm_sample repetitions (the board's 20; J1 scales with n)
D4, D8 = 30_000_000, 60_000_000     # dispatch length in CP ticks at 4096 / 8192 groups
LAUNCH = TAIL = 7_500_000           # CP ticks from c0 to min r1, from max r0 to c1
GAPT = 1_000_000                    # CP ticks between a closing bracket and the next one
TSEQ_MAX = 30_000                   # ns
EMIT = {"L1": {"valu": J.J1_PER_REP}, "L2": {"valu": 2_000_000_000, "lds": 500_000_000},
        "L3": {"valu": 1_000_000_000, "req": 400_000_000}}     # per repetition, over D4
LEFT = 122                          # VALU before the load's start (S7's leftover)
PAT = [1, -1, .5]
# The words 0004 writes, as the design states them (lines 73-77; S7's pc_regs.h), written here by
# hand so the judge's own table is checked, not reused.
WORDS = [("grbm0", 0x0), ("grbm1", 0x2), ("sq0", 0xF003), ("sq1", 0xF004), ("sq2", 0xF040), ("sq3", 0xF03C),
         ("sq4", 0xF03D), ("sq5", 0xF03B), ("sq6", 0xF044), ("sq7", 0xF038), ("gl2c0", 0x2), ("gl2c1", 0x3),
         ("gl2c2", 0x22), ("gl2c3", 0x23), ("gl2c0_1", 0x0), ("gl2c1_1", 0x0)]
RB = ([(n, 0, 0, w) for n, w in WORDS] + [("cntl", 0, 0, 0x401), ("sq_ctrl", 0, 0, 0x7F), ("rlc_clk", 0, 0, 1),
      ("idx", 0, 0, 0x20000000)] + [(n, 1, 0, w) for n, w in WORDS if n in ("sq2", "sq5", "sq7")]
      + [("gl2c1", 0, i, 0x3) for i in range(1, 16)])
LATCHED = {"GRBM": [1000, 1000, 5000, 5000, 9000], "SQ": [100, 100, 700, 700, 1300], "GL2C": [50, 50, 90, 90, 130]}
SAMPLE_D = ("valu", "lds", "exp", "req", "count")


# ---------------------------------------------------------------- 0004's text
def probe_lines(R, rb_read=None, cp=None, set5=None, rb=True):
    """cp: run P4's CP submissions (name, kind, rc, ns, left, {block: value}) printed after the read-backs;
    set5: R5's read set (71 words) printed last (am3 1); rb False: no read-back (a probe refused)."""
    rb_read = rb_read or {}
    out = ["probe ret 0 t_ns 1234567"]
    for k in range(5):
        v = [R[b][k] for b in ("GRBM", "SQ", "GL2C")]
        out.append(f"probe R{k + 1} count_lo 0x{v[0] & 0xFFFFFFFF:08x} count_hi 0x{v[0] >> 32:08x} "
                   f"sq2_lo 0x{v[1] & 0xFFFFFFFF:08x} sq2_hi 0x{v[1] >> 32:08x} "
                   f"gl2c1_lo 0x{v[2] & 0xFFFFFFFF:08x} gl2c1_hi 0x{v[2] >> 32:08x}")
    for n, se, i, w in (RB if rb else ()):
        r = rb_read.get((n, se, i), 0x001 if n == "cntl" else w)
        out.append(f"probe rb {n} se {se} inst {i} wrote 0x{w:08x} read 0x{r:08x}")
    for name, kind, rc, ns, left, v, *cpse in cp or ():
        out.append(f"probe cp {name} kind {kind} rc {rc} ns {ns}" + (f" cp_s {cpse[0]} cp_e {cpse[1]}" if cpse else "")
                   + f" left {left}"
                   + "".join(f" {b}_lo 0x{v[B] & 0xFFFFFFFF:08x} {b}_hi 0x{v[B] >> 32:08x}"
                             for b, B in (("count", "GRBM"), ("sq2", "SQ"), ("gl2c1", "GL2C"))))
    if set5 is not None:
        out.append("probe cp set R5" + "".join(f" 0x{x:08x}" for x in set5))
    return out


# Run P4 (am3): the CP's words. The CPU's MMIO words see GRBM only (as run P3 found): SQ and GL2C read 0
# by MMIO, LATCHED in the CP's copies. R5's read set in the layout of 0004 after the review of the 64-bit
# COPY_DATA alignment (0 CNTL, 1 GRBM select, 2-3 COUNT, 4-9 SQ selects, 10-25 GL2C SELECT1, 26 + 6s SQ
# counters 2/5/7 of SE s, 38 + 2i GL2C REQ of instance i, 70 the CP's GRBM_GFX_INDEX), written here by
# hand, not with the judge's helpers.
CPU_P4 = {"GRBM": LATCHED["GRBM"], "SQ": [0] * 5, "GL2C": [0] * 5}
IDLE_CP = {"GRBM": LATCHED["GRBM"], "SQ": [0] * 5, "GL2C": [0] * 5}
REQ16 = [130, 977, 412, 2051, 88, 1500, 640, 1201, 300, 1777, 999, 45, 1300, 702, 1650, 210]   # unordered, distinct
CP_KINDS = (("entry", "sr"), ("R1", "r"), ("R2", "r"), ("R3", "sr"), ("R4", "r"), ("R5", "sr"))
CP_NS = (61_000, 31_000, 33_000, 64_000, 32_000, 92_000)     # invented submit-to-fence times
SET_IDX = 0x2000000F                                           # SE 0 / instance 15 (invented reading)


def lohi(v):
    return [v & 0xFFFFFFFF, v >> 32]


def make_set(R5, req):
    w = [0x001, 0x0] + lohi(R5["GRBM"]) + [0xF040, 0xF03B, 0xF038] * 2 + [0x3] * 16
    w += lohi(R5["SQ"]) + lohi(7000) + lohi(9000) + lohi(R5["SQ"] + 11) + lohi(7100) + lohi(9100)
    for v in req:
        w += lohi(v)
    w.append(SET_IDX)
    assert len(w) == 71
    return w


def cp_subs(R, sr="sr"):
    """sr: the sample submissions' kind, "sr" (am3, run P4) or "sre" (am4, run P5)."""
    entry = {b: R[b][0] // 2 for b in R}
    return [(nm, sr if k == "sr" else k, 0, ns, 0, entry if nm == "entry" else {b: R[b][int(nm[1]) - 1] for b in R})
            for (nm, k), ns in zip(CP_KINDS, CP_NS)]


def p4_probe(R_cp, req=REQ16, sr="sr"):
    return probe_lines(CPU_P4, cp=cp_subs(R_cp, sr), set5=make_set({b: R_cp[b][4] for b in R_cp}, req))


def status_text(S, mode="fixed", flags=None, entry=0, exit_=0, probe=None, mask=None, ib=None, kiq=None, cp=False,
                gfx=None, gib=None):
    """kiq None: run P / P2's 0004 (no kiq line, no kiq flag); "none" or (variant, n, errors, ns_min,
    ns_max, last_rc): amendment 2's; cp True: amendment 3's flags line (` kiq <n> cp <n>`). gfx "none" or
    (variant, n, errors, ns_min, ns_max, last_rc): amendment 5's (the flags line ` gfx <n> cp <n> wait <n>`,
    then `gfx ib` with gib: "none" or the template's words)."""
    fl = dict.fromkeys(("sel", "cntl", "idx", "reset", "stall", "late", "skip", "gfx", "cp", "wait") if gfx is not None
                       else J.FLAGS_CP if cp else J.FLAGS_KIQ if kiq else J.FLAGS, 0)
    fl.update(flags or {})
    tot = {d: sum(x["d"][d] for x in S if x["d"]) for d in SAMPLE_D}
    n = len(S)
    L = [f"mode {mode}", f"periods {n} skips {fl['skip']}", "flags" + "".join(f" {f} {fl[f]}" for f in fl),
         f"t_seq_ns count {n} sum {n * 20000} min 15000 max {TSEQ_MAX if n else 0}",
         f"t_work_ns count {n} sum {n * 25000} min 20000 max 40000", f"entry_ns {entry} exit_ns {exit_}",
         "mask" + "".join(f" {c} 0x{(mask or {}).get(c, 0xFFFFFFFF):08x}" for c in J.COMPARED),
         "total" + "".join(f" {d} {tot[d]}" for d in SAMPLE_D)]
    for s in (0, 1):
        L.append(f"se{s}" + "".join(f" {d} {tot[d] // 2 if s == 0 else tot[d] - tot[d] // 2}" for d in ("valu", "lds", "exp")))
    L.append("req" + "".join(f" {tot['req'] // 16 + (tot['req'] % 16 if i == 0 else 0)}" for i in range(16)))
    L += [f"ring size 16384 written {n} lost 0", "stops 0 exit_pending 0"]
    if ib is not None:
        L.append("ib none" if ib == "none" else f"ib {ib[0]} {ib[1]}")   # 0004, 2026-12-10: right after `stops`
    if kiq is not None:
        L.append("kiq none" if kiq == "none" else "kiq " + " ".join(map(str, kiq)))  # am2 1: after `ib`
    if gfx is not None:     # am5 1.2: in the kiq line's place, then the template
        L.append("gfx none" if gfx == "none" else "gfx " + " ".join(map(str, gfx)))
        L.append("gfx ib none" if gib in (None, "none") else f"gfx ib {len(gib)}" + "".join(f" {x:08x}" for x in gib))
    L += probe if probe else ["probe none"]
    return "\n".join(L) + "\n"


def samples_text(S, idx=None, cp=False):
    """cp: amendment 5's ` cp_s cp_e` after the index word (each sample's own, 0 0 when none)."""
    return "".join(f"{x['seq']} {x['t0']} {x['t_seq']} 0x{x['flags']:02x}"
                   + (" " + " ".join(str(x["d"][d]) for d in SAMPLE_D) if x["d"] else " - - - - -")
                   + ("" if idx is None else f" 0x{idx:08x}")
                   + (f" {x.get('cp_s', 0)} {x.get('cp_e', 0)}" if cp else "") + "\n" for x in S)


# ---------------------------------------------------------------- the board model
def layout(t_start, D):
    out, R = [], t_start // 10 + 100_000
    for _ in range(REPS):
        c0 = R + 5000
        c1 = c0 + D
        out.append((R, c0, c1, c1 + 5000))
        R = c1 + 5000 + GAPT
    return out


def clk(wg, iters, P, r0, r1):
    m0, m1 = r0 * P // 100, r1 * P // 100
    return struct.pack("<16I", cj.CLK_MAGIC, wg, iters, 0, m0 & 0xFFFFFFFF, m0 >> 32, r0 & 0xFFFFFFFF, r0 >> 32,
                       m1 & 0xFFFFFFFF, m1 >> 32, r1 & 0xFFFFFFFF, r1 >> 32, 0, 0, 0, 0)


def dispatch(G, c0, c1, P):
    span = (c1 - TAIL) - c0
    return b"".join(clk(wg, 65536, P, c0 + wg * span // (G - 1), c0 + wg * span // (G - 1) + LAUNCH) for wg in range(G))


def rate(L, x, P):
    return EMIT[L].get(x, 0) / (D4 * P / 100)


def pms(path, P, G, L, t_start, counters):
    D, recs = (D4 if G == 4096 else D8), []
    for k, (R, c0, c1, R1) in enumerate(layout(t_start, D)):
        recs.append((cj.K_BRACKET, 0, k, 10 * R - 2000, 10 * (R + 50) + 2000, clk(0, 1, P, R, R + 50)))
        recs += CS.pair_recs(k, k, 10 * (c0 + c1) // 2)
        recs.append((cj.K_LOAD, P, k, 10 * c0 - 100000, 10 * c1 + 100000, struct.pack("<2Q", c0, c1) + dispatch(G, c0, c1, P)))
        if counters:
            nc = int(D * P // 100 * (1 + 1e-6 * PAT[k]))
            vals = {"COUNT": nc, "REQ": 16384}
            for x in EMIT[L]:
                vals[J.PC_NAME[x]] = 4 * round(rate(L, x, P) * nc / 4)
            recs.append((cj.K_PC, P, k, 10 * c0 - 100000, 10 * c1 + 100000, CS.pc_rec(G, P, c1 + 10, vals)))
        recs.append((cj.K_BRACKET, 1, k, 10 * R1 - 2000, 10 * (R1 + 50) + 2000, clk(0, 1, P, R1, R1 + 50)))
    CS.write_pms(path, 2 if counters or G != 4096 else 1, 5, recs)
    return [(10 * c0, 10 * c1) for _, c0, c1, _ in layout(t_start, D)]


def session(E, P, emits, steps=(), flags=0, salu=False):
    """Samples every 10 ms from E to the end of the last emission + 0.5 s; emits: (ts, te, {x: n})."""
    end = max([te for _, te, _ in emits] + [E + 1_000_000_000]) + 500_000_000

    def cum(t):
        v = {d: 0 for d in SAMPLE_D}
        v["count"] = (t - E) * P // 1000
        for ts, te, n in emits:
            f = min(max((t - ts) / (te - ts), 0.0), 1.0)
            for x, y in n.items():
                v[x] += int(y * f)
        for ts, n in steps:
            if ts < t:
                for x, y in n.items():
                    v[x] += y
        return v
    S, prev, k = [], cum(E), 1
    while E + k * PERIOD <= end:
        t = E + k * PERIOD
        v = cum(t)
        S.append({"seq": k, "t0": t, "t_seq": 20000, "flags": flags, "d": {d: v[d] - prev[d] for d in SAMPLE_D}})
        prev, k = v, k + 1
    if salu:
        for x in S:
            x["d"]["valu"] = int(x["d"]["valu"] * J.C1_SALU_RATIO)
    return S, end + 1_000_000


def write_case(d, name, files):
    for ext, data in files.items():
        mode = "wb" if isinstance(data, bytes) else "w"
        with open(os.path.join(d, "tests", f"{name}.{ext}"), mode, **({} if mode == "wb" else {"newline": "\n"})) as f:
            f.write(data)


FD = "P 1 init ok\nP 2 kthreadd kthread\n"
SET9 = "".join(f"[  1.{i}] amdgpu 0000:01:00.0: {J.UNSUPPORTED}\n" for i in range(9))


IB_NS = 412_345                        # the entry IB's submit-to-signal time (invented)
KIQ = ("wreg", 3, 0, 31_000, 92_000, 0)  # a probe's KIQ samples: 3 sent, none failed, 31-92 us (invented)
IDX_RAW = 0xE0000000                   # the raw GRBM_GFX_INDEX word of each sample line (invented)
BOOT = "391.27 3010.88\n6c1f5a3e-0d7b-4e43-9a1c-2f7d8e9b0a11\n"   # p3-safe.boot (invented)
KIQ_SR = ("sr", 6, 0, 31_000, 92_000, 0)  # am3: a probe's six KIQ submissions, none failed (invented)
KIQ_SRE = ("sre",) + KIQ_SR[1:]           # am4: the same with the sample event (the variant sre)
RUNS = (("P", J.RUN_P), ("P2", J.RUN_P2), ("P3", J.RUN_P3), ("P4", J.RUN_P4), ("P5", J.RUN_P5), ("M", J.RUN_M),
        ("M3", J.RUN_M), ("M4", J.RUN_M))


def build(root):
    dirs = {}
    for run, names in RUNS:
        d = os.path.join(root, run)
        os.makedirs(os.path.join(d, "tests"))
        dirs[run] = d
        with open(os.path.join(d, "results.tsv"), "w", newline="") as f:
            f.writelines(f"{n}\tgfx-ok\tPASS\t0\t1.0\t\t\tcmd\n" for n in names)
    E = 5_000_000_000
    probe = probe_lines(LATCHED)
    for i, (run, n) in enumerate([(r, n) for r, N in RUNS for n in N]):
        d = dirs[run]
        p4 = run in ("P4", "M4", "P5")
        sr = "sre" if run == "P5" else "sr"
        ib = None if n.startswith("p1-") else "none" if n.endswith("-fixed-first") else (0, IB_NS)
        kq = (None if run not in ("P3", "M3", "P4", "M4", "P5") else "none" if n.endswith("-fixed-first")
              else KIQ_SRE if run == "P5" else KIQ_SR if p4 else KIQ)
        st = lambda *a, **k: status_text(*a, ib=ib, kiq=kq, cp=p4, **k)
        sm = lambda S: samples_text(S, None if kq is None else IDX_RAW)
        b = n[3:] if n[0] == "p" else None     # the probe run's case, run P or P2
        f = {"dmesg": SET9 if "-set-" in n else ""}
        if n in ("p3-safe", "p4-safe", "p5-safe"):
            f["boot"] = BOOT
        E += 20_000_000_000
        start = E + 500_000_000
        m = J.LOAD_RE.match(n)
        if n in J.FIXED:
            f["status"] = st([])
        elif "gfxoff" in n:
            f["gfxoff"] = b"\0\0\0\0"
        elif b == "probe-idle":
            f["status"] = st([], probe=p4_probe(IDLE_CP, [0] * 16, sr) if p4 else
                             probe_lines({"GRBM": LATCHED["GRBM"], "SQ": [0] * 5, "GL2C": [0] * 5}))
        elif b == "probe-L3":
            f["status"] = st([], probe=p4_probe(LATCHED, sr=sr) if p4 else probe)
        elif b == "idle-obs":
            S, ex = session(E, 1000, [])
            f.update(status=st(S, entry=E, exit_=ex, probe=p4_probe(LATCHED, sr=sr) if p4 else probe), samples=sm(S),
                     start=f"{start}\n", fd0=FD, fd1=FD)
        elif n == "m1-foreign-pc":
            S, ex = session(E, 1000, [], flags=0)
            S[3]["flags"], S[3]["d"] = 0x0a, None          # cntl | reset
            f.update(status=st(S, entry=E, exit_=ex, flags={"cntl": 1, "reset": 1}), samples=sm(S),
                     start=f"{start}\n", dmesg="[ 9.1] amdgpu 0000:01:00.0: clock policy: cntl\n"
                     "[ 9.1] amdgpu 0000:01:00.0: clock policy: reset\n")
        elif m:
            kind, P, L, G = m.group(1), int(m.group(2)), m.group(3), int(m.group(4) or 4096)
            f.update(fd0=FD, fd1=FD)
            if kind == "ref":
                pms(os.path.join(d, "tests", n + ".pms"), P, G, L, start, True)
            elif L == "L4":
                S, ex = session(E, P, [(start + 100_000_000, start + 900_000_000, {"exp": 50_000_000})])
                f.update(status=st(S, mode="fixed", entry=E, exit_=ex), samples=sm(S), start=f"{start}\n")
            else:
                spans = pms(os.path.join(d, "tests", n + ".pms"), P, 4096, L, start, False)
                steps = [(E + 200_000_000, {"valu": LEFT})] if L == "L1" else []
                ctl = kind == "ctl"
                S, ex = session(E, P, [(a, b, EMIT[L]) for a, b in spans], steps, flags=1 if ctl else 0, salu=ctl)
                f.update(status=st(S, entry=E, exit_=ex, flags={"sel": len(S)} if ctl else None),
                         samples=sm(S), start=f"{start}\n")
                if ctl:
                    f["dmesg"] = "[ 7.7] amdgpu 0000:01:00.0: clock policy: sel\n"
        write_case(d, n, f)
    dirs["P6"] = build_p6(root)
    return dirs


# ---------------------------------------------------------------- mutations
def retotal(c):
    """The status totals again from the samples (a world that changes deltas keeps the files coherent)."""
    s, S = c["status"], c["samples"]
    for d in SAMPLE_D:
        s["total"][d] = sum(x["d"][d] for x in S if x["d"])
    for d in ("valu", "lds", "exp"):
        s["se0"][d] = s["total"][d] // 2
        s["se1"][d] = s["total"][d] - s["total"][d] // 2
    s["req"] = [s["total"]["req"] // 16 + (s["total"]["req"] % 16 if i == 0 else 0) for i in range(16)]


def scale(c, x, f):
    for s in c["samples"]:
        s["d"][x] = int(s["d"][x] * f)
    retotal(c)


def setR(block, R, case="p1-probe-L3"):
    def fn(w):
        for k, r in enumerate(w[case]["status"]["probe"]["R"]):
            r[block] = R[k]
    return fn


def setrb(name, se, inst, xor, also_obs=False, case="p1-probe-L3"):
    def fn(w):
        rb = w[case]["status"]["probe"]["rb"]
        for k, (n, s, i, wr, rd) in enumerate(rb):
            if (n, s, i) == (name, se, inst):
                rb[k] = (n, s, i, wr, wr ^ xor)
        if also_obs:
            m = J.probe_mask(rb)
            for c in w.values():
                if c.get("status") and c.get("samples") is not None:
                    c["status"]["mask"] = dict(m)
    return fn


def add_one_after_start(w):
    c = w["m1-obs-2000-L1"]
    next(x for x in c["samples"] if x["t0"] > c["start"] and x["d"]["valu"])["d"]["valu"] += 1
    retotal(c)


def c2_blind(w):
    for n in ("m1-obs-1000-L1",):
        s = w[n]["status"]
        s["se0"]["valu"], s["se1"]["valu"] = s["total"]["valu"], 0


def c2_blind_left(w):
    """Every VALU after the start on SE 0, the leftover before it on SE 1."""
    c = w["m1-obs-1000-L1"]
    s = c["status"]
    s["se1"]["valu"] = LEFT
    s["se0"]["valu"] = s["total"]["valu"] - LEFT


def idle_stall(w):
    c = w["p1-idle-obs"]
    c["samples"][4].update(flags=J.F_STALL, d=None)
    c["status"]["flags"]["stall"] = 1
    retotal(c)


def j3_exp(w):
    c = w["m1-obs-2000-L1"]
    c["samples"][2]["d"]["exp"] = 1
    retotal(c)


def tol_parts(w, P=1000, L="L1", X="valu"):
    """The design's tol_J2 terms computed here (design 271-273), not by the judge: a_ref, the obs
    rates per repetition, tau_X, tau_COUNT."""
    c4, c8 = w[f"m1-ref-{P}-{L}-g4096"], w[f"m1-ref-{P}-{L}-g8192"]
    N = lambda c, y: [r["pc"]["v"].get(J.PC_NAME[y], 0) for r in c["load"]["reps"]]

    def tau(y):
        a, b = cj.med(N(c8, y)), cj.med(N(c4, y))
        return (cj.dev(N(c8, y)) * a + cj.dev(N(c4, y)) * b) / (a - b)
    a_ref = (cj.med(N(c8, X)) - cj.med(N(c4, X))) / (cj.med(N(c8, "count")) - cj.med(N(c4, "count")))
    rs, _ = J.obs_rates(w[f"m1-obs-{P}-{L}"], (X,))
    return a_ref, [r["a"][X] for r in rs], tau(X), tau("count")


def place(w, e, P=1000, L="L1", X="valu"):
    """Scale the obs case's X so that |a_k / a_ref - 1| = e."""
    a_ref, ak, _, _ = tol_parts(w, P, L, X)
    scale(w[f"m1-obs-{P}-{L}"], X, (1 + e) * a_ref / cj.med(ak))


def devk_world(w):
    c = w["m1-obs-1000-L1"]
    D = 1e-3
    for (r, (o_lo, o_hi)), f in zip(zip(c["load"]["reps"], c["tl"]["hull"]), (1 + D, 1, 1 - D)):
        lo, hi = c["tl"]["kt"] * r["w0"] + o_hi, c["tl"]["kt"] * r["w1"] + o_lo
        for x in c["samples"]:
            if lo <= x["t0"] <= hi:
                x["d"]["valu"] = int(x["d"]["valu"] * f)
    retotal(c)
    _, ak, tx, tc = tol_parts(w)
    dk = cj.dev(ak)
    place(w, dk + tx + tc + 0.5 * dk)           # above tol, below tol + dev_k


def tauc_world(w):
    r0 = w["m1-ref-1000-L1-g8192"]["load"]["reps"][0]["pc"]["v"]
    r0["COUNT"] = int(r0["COUNT"] * (1 + 2e-3))  # the largest repetition: the median stays
    _, ak, tx, tc = tol_parts(w)
    place(w, cj.dev(ak) + tx + 0.5 * tc)         # inside tol, outside tol - tau_COUNT


def c1_sel_gap(w):
    c = w["m1-ctl-1000-L1"]
    c["samples"][5]["flags"] = 0
    c["status"]["flags"]["sel"] -= 1


def c3_blind(w):
    c = w["m1-foreign-pc"]
    c["status"]["flags"].update(cntl=0, reset=0)
    c["dmesg"] = []


def short_windows(w):
    tl = w["m1-obs-1000-L2"]["tl"]
    tl["hull"] = [(lo, hi + 110_000_000) for lo, hi in tl["hull"]]


def launch_differs(w):
    for r in w["m1-ref-1000-L1-g8192"]["load"]["reps"]:
        r["w0"] += 1000


def j3_lds(w):
    c = w["m1-obs-1000-L1"]
    c["samples"][2]["d"]["lds"] = 1
    retotal(c)


def idle_valu(w):
    c = w["p1-idle-obs"]
    c["samples"][2]["d"]["valu"] = 1
    retotal(c)


def idle_count0(w):
    c = w["p1-idle-obs"]
    c["samples"][4]["d"]["count"] = 0
    retotal(c)


def another_client(w):
    w["m1-obs-1000-L3"]["fd"][1]["clients"][("700", "5")] = (12345, 0, "steam")


def sums_differ(w):
    w["m1-obs-2000-L3"]["status"]["total"]["req"] += 1


def set_field(case, path, v):
    def fn(w):
        o = w[case]
        for k in path[:-1]:
            o = o[k]
        o[path[-1]] = v
    return fn


def mods(*fns):
    def fn(w):
        for f in fns:
            f(w)
    return fn


# ---------------------------------------------------------------- the worlds
# (name, mutation, expected verdict prefix, expected rc, {item: expected class prefix})
WORLDS = [
    ("probe: SQ never counts", setR("SQ", [0] * 5), "CPU CANNOT SAMPLE", 0, {"5.1 p1-probe-L3": "GRBM LATCHED, SQ NOT STARTED"}),
    ("probe: SQ stuck", setR("SQ", [5] * 5), "CPU CANNOT SAMPLE", 0, {"5.1 p1-probe-L3": "GRBM LATCHED, SQ STUCK"}),
    ("probe: GL2C 0 0 0 7 7", setR("GL2C", [0, 0, 0, 7, 7]), "PROBE UNCLASSIFIED", 0, {"gate for run M": "FAILED"}),
    ("probe: GL2C goes down", setR("GL2C", [5, 5, 9, 9, 3]), "PROBE UNCLASSIFIED", 0, {}),
    ("probe: GL2C moves once", setR("GL2C", [5, 6, 6, 6, 6]), "PROBE UNCLASSIFIED", 0, {}),
    ("probe: GRBM stuck at idle", setR("GRBM", [9] * 5, "p1-probe-idle"), "CPU CANNOT SAMPLE", 0,
     {"5.1 p1-probe-idle": "GRBM STUCK"}),
    ("probe: SQ PERF_SEL read back wrong on SE 1", setrb("sq2", 1, 0, 0x1), "RB FIELD DIFF", 0,
     {"5.1 read-backs": "RB FIELD DIFF"}),
    ("probe: GRBM_GFX_INDEX's INSTANCE_INDEX read back wrong", setrb("idx", 0, 0, 0x1), "RB FIELD DIFF", 0, {}),
    ("probe: CP_PERFMON_CNTL's PERFMON_STATE read back 0", setrb("cntl", 0, 0, 0x401), "RB FIELD DIFF", 0, {}),
    ("probe: GRBM_GFX_INDEX bit 24 (no field) differs: RB OUTSIDE", setrb("idx", 0, 0, 1 << 24), "CPU COUNTERS MATCH", 0,
     {"5.1 read-backs": "no RB FIELD DIFF"}),
    ("probe: GRBM_GFX_INDEX as run P read it (wrote 0x20000000, read 0): RB OUTSIDE (am1 3.2)",
     setrb("idx", 0, 0, 1 << 29), "CPU COUNTERS MATCH", 0,
     {"5.1 read-backs": "no RB FIELD DIFF: RB OUTSIDE: cntl se 0 inst 0 bits 0x00000400; idx se 0 inst 0 bits 0x20000000"}),
    ("probe: GRBM_GFX_INDEX's SE_INDEX read back wrong: RB FIELD DIFF (am1 3.2)", setrb("idx", 0, 0, 1 << 16),
     "RB FIELD DIFF", 0, {"5.1 read-backs": "RB FIELD DIFF: RB FIELD DIFF: idx se 0 inst 0 (bits 0x00010000)"}),
    ("probe: GRBM_GFX_INDEX bits 29 and 16 differ: RB FIELD DIFF", setrb("idx", 0, 0, 1 << 29 | 1 << 16),
     "RB FIELD DIFF", 0, {}),
    # am1 3.1: the stale latch. p1-probe-idle's R5 is GRBM 9000, SQ 0, GL2C 0
    ("STALE: the entry sample missing, R1 = R2 = the previous probe's non-zero R5: UNCLASSIFIED + STALE",
     setR("GRBM", [9000, 9000, 5000, 5000, 9500]), "NOT JUDGED", 1,
     {"5.1 p1-probe-L3": "GRBM UNCLASSIFIED STALE, SQ LATCHED, GL2C LATCHED$", "5.1 p1-probe-L3 STALE": "NOT JUDGED",
      "gate for run M": "NOT JUDGED"}),
    ("STALE: as run P (GRBM stale, SQ and GL2C all 0): CPU CANNOT SAMPLE, the STALE named",
     mods(setR("GRBM", [9000, 9000, 5000, 5000, 9500]), setR("SQ", [0] * 5), setR("GL2C", [0] * 5)), "CPU CANNOT SAMPLE$", 1,
     {"5.1 p1-probe-L3": "GRBM UNCLASSIFIED STALE, SQ NOT STARTED, GL2C NOT STARTED$", "gate for run M": "FAILED: CPU CANNOT SAMPLE$",
      "5.1 p1-probe-L3 STALE": "NOT JUDGED"}),
    ("STALE: every R 0 with the previous R5 0: NOT STARTED, not STALE", setR("SQ", [0] * 5), "CPU CANNOT SAMPLE", 0,
     {"5.1 p1-probe-L3": "GRBM LATCHED, SQ NOT STARTED, GL2C LATCHED$"}),
    ("STALE: constant non-zero R equal to the previous R5: STUCK, not STALE", setR("GRBM", [9000] * 5), "CPU CANNOT SAMPLE", 0,
     {"5.1 p1-probe-L3": "GRBM STUCK, SQ LATCHED, GL2C LATCHED$"}),
    ("STALE: R1 equal to the previous R5 but that R5 is 0: PROBE UNCLASSIFIED, not STALE", setR("GL2C", [0, 0, 5, 3, 9]),
     "PROBE UNCLASSIFIED", 0, {"5.1 p1-probe-L3": "GRBM LATCHED, SQ LATCHED, GL2C UNCLASSIFIED$"}),
    ("STALE: R1 not the previous R5: PROBE UNCLASSIFIED, not STALE", setR("GRBM", [8000, 8000, 5000, 5000, 9500]),
     "PROBE UNCLASSIFIED", 0, {"5.1 p1-probe-L3": "GRBM UNCLASSIFIED, SQ LATCHED, GL2C LATCHED$"}),
    ("STALE: the first probe of a run is never STALE", setR("GRBM", [9000, 9000, 5000, 5000, 9500], "p1-probe-idle"),
     "PROBE UNCLASSIFIED", 0, {"5.1 p1-probe-idle": "GRBM UNCLASSIFIED$"}),
    ("probe: SQ PERF_MODE bit differs, the obs masks not the probe's", setrb("sq2", 1, 0, 1 << 28), "NOT JUDGED", 1,
     {"5.3 GFXOFF": "NOT JUDGED", "gate for run M": "NOT JUDGED"}),
    ("data: one obs entry's mask not the probe's", set_field("m1-obs-1000-L2", ("status", "mask", "sq5"), 0xFFFFFFFE),
     "CPU COUNTERS MATCH on the judged points", 1, {"J2 1000 L2 INSTS_LDS": "NOT JUDGED", "J2 2000 L2 INSTS_LDS": "PASS"}),
    ("probe: SQ PERF_MODE bit differs, the obs masks the probe's", setrb("sq2", 1, 0, 1 << 28, True),
     "CPU COUNTERS MATCH", 0, {}),
    ("probe: a word written that is not S7's", lambda w: w["p1-probe-L3"]["status"]["probe"]["rb"].__setitem__(
        7, ("sq5", 0, 0, 0xF03C, 0xF03C)), "NOT JUDGED", 1, {"5.1 p1-probe-L3": "NOT JUDGED"}),
    ("probe: refused (ret -16)", set_field("p1-probe-L3", ("status", "probe", "ret"), -16), "NOT JUDGED", 1, {}),
    ("gfxoff read 1 before run P", set_field("p1-gfxoff-pre", ("gfxoff",), 1), "GFXOFF SEEN", 0, {"5.3 GFXOFF": "GFXOFF SEEN"}),
    ("idle: one stalled period (flag 0x10, no delta, as 0004 records it)", idle_stall, "GFXOFF SEEN", 0,
     {"5.3 GFXOFF": "GFXOFF SEEN"}),
    ("idle: a period whose COUNT did not move", idle_count0, "GFXOFF SEEN", 0, {}),
    ("idle: another flag (late) is a data check", set_field("p1-idle-obs", ("status", "flags", "late"), 1), "NOT JUDGED", 1,
     {"5.3 GFXOFF": "NOT JUDGED"}),
    ("J1: one VALU more after the start (2000)", add_one_after_start, "CPU COUNTERS DIFFER: J1 2000", 0,
     {"J1 2000": "FAIL", "J1 1000": "PASS"}),
    ("J1: the start before the leftover", lambda w: w["m1-obs-1000-L1"].__setitem__("start", w["m1-obs-1000-L1"]["start"]
                                                                                       - 400_000_000),
     "CPU COUNTERS DIFFER: J1 1000", 0, {"J1 1000": "FAIL"}),
    ("J2: L2's LDS 1 % high", lambda w: scale(w["m1-obs-1000-L2"], "lds", 1.01), "CPU COUNTERS DIFFER: J2 1000 L2 INSTS_LDS",
     0, {"J2 1000 L2 INSTS_LDS": "FAIL", "J2 1000 L2 INSTS_VALU": "PASS"}),
    ("J2: L3's VALU 0.1 % low", lambda w: scale(w["m1-obs-2000-L3"], "valu", 0.999), "CPU COUNTERS DIFFER", 0,
     {"J2 2000 L3 INSTS_VALU": "FAIL"}),
    ("J3: an LDS instruction in L1", j3_lds, "CPU COUNTERS DIFFER: J3 1000 L1", 0, {"J3 1000 L1": "FAIL"}),
    ("J3: a VALU instruction at idle", idle_valu, "CPU COUNTERS DIFFER: J3 idle", 0, {"J3 idle": "FAIL"}),
    ("J4: no export in L4", lambda w: scale(w["m1-obs-1000-L4"], "exp", 0), "CPU COUNTERS DIFFER: J4 L4", 0, {}),
    ("J4: no REQ in L3 (J2 fails too)", lambda w: scale(w["m1-obs-2000-L3"], "req", 0), "CPU COUNTERS DIFFER", 0,
     {"J4 2000 L3 REQ": "FAIL", "J2 2000 L3 REQ": "FAIL"}),
    ("gfxoff read 1 after run M", set_field("m1-gfxoff-post", ("gfxoff",), 1), "GFXOFF SEEN: m1-gfxoff-post", 0, {}),
    ("C1: the right select in observe-control", lambda w: scale(w["m1-ctl-1000-L1"], "valu", 1 / J.C1_SALU_RATIO),
     "CONTROL BLIND: C1", 1, {"C1": "CONTROL BLIND"}),
    ("C1: sel missing in one period", c1_sel_gap, "CONTROL BLIND: C1", 1, {}),
    ("C2: the load's VALU on SE 0, the leftover on SE 1", c2_blind_left, "CONTROL BLIND: C2 1000", 1,
     {"C2 1000": "CONTROL BLIND"}),
    ("C2: every instruction on SE 0", c2_blind, "CONTROL BLIND: C2 1000", 1, {"C2 1000": "CONTROL BLIND", "C2 2000": "FAILS"}),
    ("C3: no reset or cntl counted", c3_blind, "CONTROL BLIND: C3", 1, {"C3": "CONTROL BLIND"}),
    ("data: an idx flag in L2 (2000)", set_field("m1-obs-2000-L2", ("status", "flags", "idx"), 1),
     "CPU COUNTERS MATCH on the judged points", 1, {"J2 2000 L2 INSTS_VALU": "NOT JUDGED", "J4 2000 L2 INSTS_LDS": "NOT JUDGED"}),
    ("data: another GPU client in L3", another_client, "CPU COUNTERS MATCH on the judged points", 1,
     {"J2 1000 L3 REQ": "NOT JUDGED"}),
    ("data: the ring lost records", set_field("m1-obs-1000-L1", ("status", "ring", "lost"), 3), "NOT JUDGED", 1,
     {"J1 1000": "NOT JUDGED"}),
    ("data: the samples do not sum to the status", sums_differ, "CPU COUNTERS MATCH on the judged points", 1,
     {"J2 2000 L3 REQ": "NOT JUDGED"}),
    ("data: the start outside the session", set_field("m1-obs-1000-L2", ("start", ), 1), "CPU COUNTERS MATCH on the judged", 1,
     {"J2 1000 L2 INSTS_LDS": "NOT JUDGED"}),
    ("data: fewer than 3 windows", short_windows, "CPU COUNTERS MATCH on the judged points", 1,
     {"J2 1000 L2 INSTS_VALU": "NOT JUDGED"}),
    ("data: the references' launch differs", launch_differs, "NOT JUDGED", 1, {"J2 1000 L1 INSTS_VALU": "NOT JUDGED",
                                                                             "C1": "NOT JUDGED"}),
    ("data: a reference failed (exit 2)", mods(set_field("m1-ref-2000-L2-g4096", ("passed",), False),
                                               set_field("m1-ref-2000-L2-g4096", ("exit",), "2")),
     "CPU COUNTERS MATCH on the judged points", 1, {"J2 2000 L2 INSTS_LDS": "NOT JUDGED"}),
    ("kernel log: a line in an obs case is a STOP", set_field("m1-obs-2000-L2", ("dmesg",), ["amdgpu: ring gfx timeout"]),
     "STOP: the kernel log of m1-obs-2000-L2", 1, {"J2 2000 L2 INSTS_VALU": "NOT JUDGED"}),
    ("kernel log: a set case with 8 lines", set_field("m1-set-2000", ("dmesg",), [J.UNSUPPORTED] * 8),
     "STOP: the kernel log of m1-set-2000", 1, {}),
    ("kernel log: a STOP in run P alone ends it", None, None, None, None),
    ("kernel log: two sel lines in C1: UNEXPECTED FLAG, not STOP (am1 3.3)",
     set_field("m1-ctl-1000-L1", ("dmesg",), ["clock policy: sel"] * 2), "NOT JUDGED: C1$", 1, {"C1": "NOT JUDGED"}),
    ("kernel log: C3 without its reset line: UNEXPECTED FLAG, not STOP (am1 3.3)",
     set_field("m1-foreign-pc", ("dmesg",), ["x: clock policy: cntl"]), "NOT JUDGED: C3$", 1, {"C3": "NOT JUDGED"}),
    ("kernel log: a 'clock policy: idx' line in an observe case: UNEXPECTED FLAG, not STOP (am1 3.3)",
     set_field("m1-obs-2000-L2", ("dmesg",), ["[ 9.9] amdgpu 0000:01:00.0: amdgpu: clock policy: idx"]),
     "CPU COUNTERS MATCH on the judged points", 1, {"J2 2000 L2 INSTS_VALU": "NOT JUDGED", "J2 1000 L2 INSTS_VALU": "PASS"}),
    ("kernel log: run P's 'clock policy: idx' in p1-idle-obs: UNEXPECTED FLAG, 5.3 NOT JUDGED, not STOP",
     set_field("p1-idle-obs", ("dmesg",), ["[   71.032425] amdgpu 0000:01:00.0: amdgpu: clock policy: idx"]),
     "NOT JUDGED: 5.3", 1, {"5.3 GFXOFF": "NOT JUDGED: p1-idle-obs: the kernel log: UNEXPECTED FLAG idx"}),
    ("kernel log: a ring timeout in run P is still a STOP",
     set_field("p1-idle-obs", ("dmesg",), ["[  80.1] amdgpu 0000:01:00.0: amdgpu: ring gfx_0.0.0 timeout, signaled seq=5, "
                                           "emitted seq=6"]), "STOP: the kernel log of p1-idle-obs", 1, {}),
    ("kernel log: 'clock policy: ib -110' is a STOP (am1 5)",
     set_field("m1-obs-1000-L3", ("dmesg",), ["[ 9.9] amdgpu 0000:01:00.0: amdgpu: clock policy: ib -110"]),
     "STOP: the kernel log of m1-obs-1000-L3", 1, {"J2 1000 L3 REQ": "NOT JUDGED"}),
    ("kernel log: a 'clock policy:' line of another form is a STOP",
     set_field("m1-obs-1000-L3", ("dmesg",), ["amdgpu: clock policy: idx and more"]), "STOP: the kernel log of m1-obs-1000-L3", 1, {}),
    ("probe: SQ_PERFCOUNTER_CTRL reads back another bit: RB OUTSIDE", setrb("sq_ctrl", 0, 0, 0x80), "CPU COUNTERS MATCH", 0,
     {"5.1 read-backs": "no RB FIELD DIFF"}),
    ("probe: RLC_PERFMON_CLK_CNTL reads back 0: RB OUTSIDE", setrb("rlc_clk", 0, 0, 0x1), "CPU COUNTERS MATCH", 0,
     {"5.1 read-backs": "no RB FIELD DIFF"}),
    ("J2: dev_k counted once (the error between tol and tol + dev_k)", devk_world, "CPU COUNTERS DIFFER", 0,
     {"J2 1000 L1 INSTS_VALU": "FAIL"}),
    ("J2: tau_COUNT counted (the error between tol - tau_COUNT and tol)", tauc_world, "CPU COUNTERS DIFFER", 0,
     {"J2 1000 L1 INSTS_VALU": "PASS"}),
    ("J3: an export in L1", j3_exp, "CPU COUNTERS DIFFER: J3 2000 L1", 0, {"J3 2000 L1": "FAIL"}),
    ("data: an obs session left in observe", set_field("m1-obs-1000-L3", ("status", "mode"), "observe"),
     "CPU COUNTERS MATCH on the judged points", 1, {"J2 1000 L3 REQ": "NOT JUDGED"}),
    ("data: an obs session with its exit pending", set_field("m1-obs-2000-L3", ("status", "exit_pending"), 1),
     "CPU COUNTERS MATCH on the judged points", 1, {"J2 2000 L3 REQ": "NOT JUDGED"}),
    ("data: an obs session stopped by suspend", set_field("m1-obs-2000-L2", ("status", "stops"), 1),
     "CPU COUNTERS MATCH on the judged points", 1, {"J2 2000 L2 INSTS_LDS": "NOT JUDGED"}),
    ("J1: not the plan's repetition count", lambda w: w["m1-obs-1000-L1"]["load"]["reps"].pop(), "NOT JUDGED", 1,
     {"J1 1000": "NOT JUDGED", "J1 2000": "PASS"}),
    ("verdict: a J failure and a blind control both named", mods(j3_lds, c3_blind),
     "CPU COUNTERS DIFFER: J3 1000 L1; CONTROL BLIND: C3", 1, {}),
]


def p2_ib(case, rc):
    def fn(w):
        w[case]["status"]["ib"] = (None if rc is None else {"rc": None, "ns": None} if rc == "none"
                                   else {"rc": rc, "ns": IB_NS})
    return fn


def p2_worlds(P2, base2, check, judge):
    """Run P2 (am1 5): the same rules on p2-* names; the entry IB's result; the `ib` line required."""
    rc, rep, lines = judge(copy.deepcopy(P2))
    check("run P2 alone: GATE PASSED, exit 0", rc == 0 and rep["verdict"].startswith("GATE PASSED")
          and "every entry IB 0" in item(rep, "gate for run M"), f"{rc} {rep['verdict']}")
    check("run P2: every status block read its 'ib' line (p2-fixed-first 'ib none', as from boot)",
          all(c["status"]["ib"] == ({"rc": None, "ns": None} if n == "p2-fixed-first" else {"rc": 0, "ns": IB_NS})
              for n, c in P2.items() if c.get("status")) and P2["p2-fixed-first"]["fails"] == [])
    rc, rep, lines = judge(copy.deepcopy(base2))
    check("run P2 + run M: CPU COUNTERS MATCH, exit 0, J3 idle on p2-idle-obs",
          rc == 0 and rep["verdict"] == "CPU COUNTERS MATCH" and item(rep, "J3 idle").startswith("PASS")
          and any(x.startswith("reported: p2-fixed-last: mode after fixed") for x in lines), f"{rc} {rep['verdict']}")
    worlds = [
        ("P2: the probe's entry IB timed out (ib -110)", p2_ib("p2-probe-L3", -110), "ENTRY IB FAILED$", 0,
         {"am1 5 entry IB": "ENTRY IB FAILED: p2-probe-L3: ib -110 (ETIMEDOUT), 412345 ns",
          "gate for run M": "FAILED: ENTRY IB FAILED$"}),
        ("P2: the idle observe entry's IB failed (ib -5), run M given: not judged", p2_ib("p2-idle-obs", -5),
         "ENTRY IB FAILED$", 0, {"am1 5 entry IB": "ENTRY IB FAILED: p2-idle-obs: ib -5 (EIO)"}),
        ("P2: an errno not in the table is named by its number", p2_ib("p2-probe-idle", -71), "ENTRY IB FAILED", 0,
         {"am1 5 entry IB": "ENTRY IB FAILED: p2-probe-idle: ib -71, 412345 ns"}),
        ("P2: the entry IB 0 in a fixed case's block is not an entry", p2_ib("p2-fixed-last", -110), "CPU COUNTERS MATCH$", 0, {}),
        ("P2: STALE judged on p2's probes", setR("GRBM", [9000, 9000, 5000, 5000, 9500], "p2-probe-L3"), "NOT JUDGED", 1,
         {"5.1 p2-probe-L3": "GRBM UNCLASSIFIED STALE, SQ LATCHED, GL2C LATCHED$", "5.1 p2-probe-L3 STALE": "NOT JUDGED"}),
        ("P2: an m1 observe entry's IB failed: its points NOT JUDGED, named", p2_ib("m1-obs-1000-L2", -16),
         "CPU COUNTERS MATCH on the judged points", 1,
         {"J2 1000 L2 INSTS_LDS": "NOT JUDGED: m1-obs-1000-L2: ENTRY IB FAILED: ib -16 (EBUSY)"}),
        ("P2: no 'ib' line in p2-probe-L3's status: NOT JUDGED, named", p2_ib("p2-probe-L3", None), "NOT JUDGED", 1,
         {"5.1 p2-probe-L3": "NOT JUDGED: p2-probe-L3: no 'ib' line in the status block"}),
        ("P2: a passed p2-probe-L3 with 'ib none': NOT JUDGED, named", p2_ib("p2-probe-L3", "none"), "NOT JUDGED", 1,
         {"5.1 p2-probe-L3": "NOT JUDGED: p2-probe-L3: 'ib none' after a passed entry"}),
        ("P2: 'ib none' in p2-fixed-last (no entry judged there): MATCH", p2_ib("p2-fixed-last", "none"),
         "CPU COUNTERS MATCH$", 0, {}),
        ("P2: no 'ib' line in an m1 obs status: its points NOT JUDGED", p2_ib("m1-obs-2000-L1", None),
         "NOT JUDGED", 1, {"J1 2000": "NOT JUDGED: m1-obs-2000-L1: no 'ib' line"}),
        ("P2: 'clock policy: idx' in p2-idle-obs: UNEXPECTED FLAG, not STOP",
         set_field("p2-idle-obs", ("dmesg",), ["amdgpu 0000:01:00.0: amdgpu: clock policy: idx"]), "NOT JUDGED: 5.3", 1,
         {"5.3 GFXOFF": "NOT JUDGED: p2-idle-obs: the kernel log: UNEXPECTED FLAG idx"}),
        ("P2: 'clock policy: ib -110' in p2-probe-L3 is a STOP",
         set_field("p2-probe-L3", ("dmesg",), ["amdgpu 0000:01:00.0: amdgpu: clock policy: ib -110"]),
         "STOP: the kernel log of p2-probe-L3", 1, {"5.1 p2-probe-L3": "NOT JUDGED"}),
    ]
    for name, fn, vpre, rcw, want in worlds:
        w = copy.deepcopy(base2)
        fn(w)
        J.ib_checks(w)                  # the load's `ib` checks again, on the changed world
        rc, rep, lines = judge(w)
        bad = [f"{k}: {item(rep, k)}" for k, v in want.items() if not match(item(rep, k), v)]
        nostop = "not STOP" not in name or not rep["stops"]
        mj = "run M given" not in name or not any(k.startswith("J") for k in rep["items"])
        check(f"world: {name}: {vpre}, exit {rcw}", rc == rcw and match(rep["verdict"], vpre) and not bad and nostop and mj,
              f"rc {rc}, {rep['verdict']}; {bad}; stops {rep['stops']}")


def p2_files(dirs, check, judge):
    """The `ib` line on files: read tolerantly, a malformed one refused; an entry refused by its IB
    (the case failed, exit 31, its status saved by policy_case.sh) gives ENTRY IB FAILED and the
    kernel line's STOP; a P2 status without `ib` is a data check."""
    p = os.path.join(dirs["P2"], "tests", "p2-probe-L3.status")
    keep = open(p, encoding="ascii").read()
    for what, new, ok in (("'ib rc -110 ns 5' (keywords) read", keep.replace(f"ib 0 {IB_NS}", "ib rc -110 ns 5"), -110),
                          ("the ib line first in the block read", f"ib -5 7\n" + keep.replace(f"ib 0 {IB_NS}\n", ""), -5),
                          ("'ib x 5' refused", keep.replace(f"ib 0 {IB_NS}", "ib x 5"), None),
                          ("two ib lines refused", keep.replace(f"ib 0 {IB_NS}", f"ib 0 {IB_NS}\nib 0 1"), None)):
        open(p, "w", newline="\n").write(new)
        try:
            c = J.read_case(dirs["P2"], "p2-probe-L3", "PASS", "0")
            check(f"reader: {what}", ok is not None and c["status"]["ib"]["rc"] == ok, str(c["status"]["ib"]))
        except J.InputError as e:
            check(f"reader: {what}", ok is None, str(e))
    open(p, "w", newline="\n").write(keep.replace(f"ib 0 {IB_NS}\n", ""))
    lines = []
    with contextlib.redirect_stdout(io.StringIO()):
        cs = J.load([dirs["P2"]])
    rc, rep = J.judge(cs, out=lines.append)
    check("files: P2 status without 'ib': p2-probe-L3 NOT JUDGED (named), exit 1",
          rc == 1 and "no 'ib' line" in item(rep, "5.1 p2-probe-L3"), f"{rc} {rep['verdict']}")
    open(p, "w", newline="\n").write(keep)
    # the idle observe entry refused by its IB: exit 31, the status saved, the kernel line
    t = os.path.join(dirs["P2"], "results.tsv")
    rows = open(t).read()
    open(t, "w", newline="").write(rows.replace("p2-idle-obs\tgfx-ok\tPASS\t0", "p2-idle-obs\tgfx-ok\tFAIL\t31"))
    q = os.path.join(dirs["P2"], "tests", "p2-idle-obs")
    st, dm = open(q + ".status").read(), open(q + ".dmesg").read()
    open(q + ".status", "w", newline="\n").write(st.replace(f"ib 0 {IB_NS}", "ib -110 1000000000"))
    open(q + ".dmesg", "w", newline="\n").write("[ 70.1] amdgpu 0000:01:00.0: amdgpu: clock policy: ib -110\n")
    cs = J.load([dirs["P2"]])
    rc, rep = J.judge(cs, out=lines.append)
    check("files: an observe entry refused by its IB (exit 31): ENTRY IB FAILED and STOP, exit 1",
          rc == 1 and rep["verdict"] == "ENTRY IB FAILED; STOP: the kernel log of p2-idle-obs"
          and "ib -110 (ETIMEDOUT)" in item(rep, "am1 5 entry IB"), f"{rc} {rep['verdict']}")
    open(t, "w", newline="").write(rows)
    open(q + ".status", "w", newline="\n").write(st)
    open(q + ".dmesg", "w", newline="\n").write(dm)
    # a probe refused before its IB (exit 31), its saved status reading `ib none`: no crash, NOT JUDGED
    open(t, "w", newline="").write(rows.replace("p2-probe-L3\tgfx-ok\tPASS\t0", "p2-probe-L3\tgfx-ok\tFAIL\t31"))
    open(p, "w", newline="\n").write(keep.replace(f"ib 0 {IB_NS}", "ib none"))
    try:
        cs = J.load([dirs["P2"]])
        rc, rep = J.judge(cs, out=lines.append)
        check("files: a probe refused before its IB (exit 31, 'ib none'): read, the probe NOT JUDGED, no ENTRY IB FAILED",
              cs["p2-probe-L3"]["status"]["ib"] == {"rc": None, "ns": None} and item(rep, "5.1 p2-probe-L3").startswith(
                  "NOT JUDGED: p2-probe-L3 FAIL exit 31") and "am1 5 entry IB" not in rep["items"], f"{rc} {rep['verdict']}")
    except Exception as e:              # noqa: BLE001  (a crash is this check's failure)
        check("files: a probe refused before its IB (exit 31, 'ib none'): no crash", False, repr(e))
    open(t, "w", newline="").write(rows)
    open(p, "w", newline="\n").write(keep)


def setkiq(case, **kw):
    def fn(w):
        w[case]["status"]["kiq"].update(kw)
    return fn


def refuse(case, ret, **kiq):
    """The probe refused by the kernel (exit 31, the status saved by policy_case.sh)."""
    def fn(w):
        c = w[case]
        c.update(passed=False, st="FAIL", exit="31")
        c["status"]["probe"]["ret"] = ret
        c["status"]["kiq"].update(kiq)
    return fn


KL = "[ 61.2] amdgpu 0000:01:00.0: amdgpu: "


def p3_worlds(P3, base3, base2, check, judge):
    """Run P3 (am2 2): KIQ SAMPLES, KIQ BLOCKED, CPU CANNOT SAMPLE, PROBE UNCLASSIFIED, the idle
    control, the `kiq` line's data checks and the KIQ kernel-log rules, each failing alone."""
    rc, rep, lines = judge(copy.deepcopy(P3))
    check("run P3 alone: GATE PASSED with KIQ SAMPLES, the idle control PASS, exit 0",
          rc == 0 and rep["verdict"].startswith("GATE PASSED") and item(rep, "gate for run M").startswith(
              "PASSED: KIQ SAMPLES, no RB FIELD DIFF, NO GFXOFF SEEN, every entry IB 0")
          and match(item(rep, "am2 KIQ SAMPLES"), "KIQ SAMPLES$") and match(item(rep, "am2 idle control"), "PASS$")
          and item(rep, "5.1 p3-probe-idle").startswith("GRBM LATCHED: SQ NOT STARTED, GL2C NOT STARTED reported, not used")
          and not any(x.startswith("H-cp") for x in lines), f"{rc} {rep['verdict']}")
    check("run P3: reported, never judged: the uptime and boot id, the ib and KIQ times, the raw index words",
          "reported: p3-safe: uptime 391.27 s, boot_id 6c1f5a3e-0d7b-4e43-9a1c-2f7d8e9b0a11" in lines
          and any(x.startswith("reported: p3-probe-L3: ib 0, 412345 ns; kiq wreg: 3 sent, 0 failed, "
                               "submit-to-fence 31000-92000 ns, last rc 0") for x in lines)
          and any(x.startswith("reported: p3-idle-obs: raw GRBM_GFX_INDEX words: 0xe0000000 x ") for x in lines),
          "; ".join(x for x in lines if x.startswith("reported: p3")))
    check("run P3: every status read its 'kiq' line (p3-fixed-first 'kiq none'), every sample its index word",
          all(c["status"]["kiq"] == ({"variant": None} if n == "p3-fixed-first" else
                                     dict(zip(("variant", "n", "errors", "ns_min", "ns_max", "last_rc"), KIQ)))
              and "kiq" in c["status"]["flags"] for n, c in P3.items() if c.get("status"))
          and all(x["idx"] == IDX_RAW for x in P3["p3-idle-obs"]["samples"]) and P3["p3-fixed-first"]["fails"] == [])
    rc, rep, lines = judge(copy.deepcopy(base3))
    check("run P3 + run M (amendment 2's shape): CPU COUNTERS MATCH, exit 0", rc == 0 and rep["verdict"] == "CPU COUNTERS MATCH",
          f"{rc} {rep['verdict']}")
    PL, PI, IO = "p3-probe-L3", "p3-probe-idle", "p3-idle-obs"
    blocked_l3 = {"am2 KIQ BLOCKED": "KIQ BLOCKED: p3-probe-L3: slowest submission 1500000 ns > 1000000 ns "
                  "(kiq wreg: 3 sent, 0 failed, submit-to-fence 31000-1500000 ns, last rc 0)",
                  "5.1 p3-probe-L3": "REPORTED, NOT JUDGED: GRBM LATCHED, SQ LATCHED, GL2C LATCHED (KIQ BLOCKED)",
                  "am2 KIQ SAMPLES": "NOT GIVEN: KIQ BLOCKED", "gate for run M": "FAILED: KIQ BLOCKED$"}
    worlds = [
        # (name, mutation, verdict, rc, items, H-cp line expected)
        ("P3: a submission under L3 took 1.5 ms: KIQ BLOCKED, the classes reported, not judged, run M not judged",
         setkiq(PL, ns_max=1_500_000), "KIQ BLOCKED$", 0, blocked_l3, True),
        ("P3: the slowest submission exactly 1 ms: KIQ SAMPLES (at or under)", setkiq(PL, ns_max=1_000_000),
         "CPU COUNTERS MATCH$", 0, {"am2 KIQ SAMPLES": "KIQ SAMPLES"}, False),
        ("P3: the slowest submission 1 ms + 1 ns: KIQ BLOCKED", setkiq(PL, ns_max=1_000_001), "KIQ BLOCKED$", 0,
         {"am2 KIQ BLOCKED": "KIQ BLOCKED"}, True),
        ("P3: a submission under L3 timed out (last rc -110, its time counted): KIQ BLOCKED",
         setkiq(PL, errors=1, last_rc=-110, ns_max=5_000_400), "KIQ BLOCKED$", 0,
         {"am2 KIQ BLOCKED": "KIQ BLOCKED: p3-probe-L3: slowest submission 5000400 ns > 1000000 ns; a submission timed out"},
         True),
        ("P3: the L3 probe refused with -110 and its 'clock policy: kiq -110' line: KIQ BLOCKED, no classes, not STOP",
         mods(refuse(PL, -110, errors=1, last_rc=-110, ns_max=5_000_400),
              set_field(PL, ("dmesg",), [KL + "clock policy: kiq -110"])), "KIQ BLOCKED$", 1,
         {"5.1 p3-probe-L3": "NO CLASSES: KIQ BLOCKED: p3-probe-L3 FAIL exit 31",
          "5.3 GFXOFF": "NOT JUDGED: p3-idle-obs: no probe mask to compare",
          "am2 KIQ BLOCKED": "KIQ BLOCKED: p3-probe-L3: slowest submission 5000400 ns > 1000000 ns; a submission timed out "
          "(last rc -110); the probe refused with -110; 1 'clock policy: kiq -110' line(s)"}, True),
        ("P3: a 'clock policy: kiq -110' line alone in p3-probe-L3: KIQ BLOCKED, not STOP",
         set_field(PL, ("dmesg",), [KL + "clock policy: kiq -110"]), "KIQ BLOCKED$", 0,
         {"am2 KIQ BLOCKED": "KIQ BLOCKED: p3-probe-L3: 1 'clock policy: kiq -110' line(s)"}, True),
        ("P3: 'clock policy: kiq -110' in p3-idle-obs is a STOP", set_field(IO, ("dmesg",), [KL + "clock policy: kiq -110"]),
         "STOP: the kernel log of p3-idle-obs", 1, {"5.3 GFXOFF": "NOT JUDGED: p3-idle-obs: the kernel log (a KIQ sample failed"},
         False),
        ("P3: 'clock policy: kiq -110' in p3-probe-idle is a STOP (only the L3 probe's is KIQ BLOCKED)",
         set_field(PI, ("dmesg",), [KL + "clock policy: kiq -110"]), "STOP: the kernel log of p3-probe-idle", 1,
         {"5.1 p3-probe-idle": "NOT JUDGED"}, False),
        ("P3: 'clock policy: kiq -5' in p3-probe-L3 is a STOP, not KIQ BLOCKED",
         set_field(PL, ("dmesg",), [KL + "clock policy: kiq -5"]), "STOP: the kernel log of p3-probe-L3", 1,
         {"5.1 p3-probe-L3": "NOT JUDGED"}, False),
        ("P3: a flag-form 'clock policy: kiq' line is a STOP, not UNEXPECTED FLAG",
         set_field(IO, ("dmesg",), [KL + "clock policy: kiq"]), "STOP: the kernel log of p3-idle-obs", 1, {}, False),
        ("P3: amdgpu's 'failed to write reg:3808' in p3-probe-L3 is a STOP",
         set_field(PL, ("dmesg",), [KL + "failed to write reg:3808"]), "STOP: the kernel log of p3-probe-L3", 1, {}, False),
        ("P3: amdgpu's 'failed to read reg:3808' in p3-idle-obs is a STOP",
         set_field(IO, ("dmesg",), [KL + "failed to read reg:3808"]), "STOP: the kernel log of p3-idle-obs", 1, {}, False),
        ("P3: a TLB flush failure ('failed to write reg 1a wait reg 1b') in p3-gfxoff-post is a STOP",
         set_field("p3-gfxoff-post", ("dmesg",), [KL + "failed to write reg 1a wait reg 1b"]),
         "STOP: the kernel log of p3-gfxoff-post", 1, {}, False),
        ("P3: 'TLB flush failed for PASID 3.' in p3-fixed-last is a STOP",
         set_field("p3-fixed-last", ("dmesg",), [KL + "TLB flush failed for PASID 3."]),
         "STOP: the kernel log of p3-fixed-last", 1, {}, False),
        ("P3: KIQ BLOCKED with a KIQ failure line in p3-probe-L3: both named, the STOP kept",
         mods(setkiq(PL, ns_max=1_500_000), set_field(PL, ("dmesg",), [KL + "clock policy: kiq -110",
                                                                         KL + "failed to write reg:3808"])),
         "KIQ BLOCKED; STOP: the kernel log of p3-probe-L3", 1, {"am2 KIQ BLOCKED": "KIQ BLOCKED"}, True),
        ("P3: SQ STUCK under L3 after good submissions: CPU CANNOT SAMPLE", setR("SQ", [5] * 5, PL), "CPU CANNOT SAMPLE$", 0,
         {"5.1 p3-probe-L3": "GRBM LATCHED, SQ STUCK, GL2C LATCHED$", "am2 KIQ SAMPLES": "NOT GIVEN: p3-probe-L3 SQ STUCK"},
         True),
        ("P3: GL2C NOT STARTED under L3: CPU CANNOT SAMPLE", setR("GL2C", [0] * 5, PL), "CPU CANNOT SAMPLE$", 0, {}, True),
        ("P3: GRBM STUCK in the idle probe: CPU CANNOT SAMPLE", setR("GRBM", [9] * 5, PI), "CPU CANNOT SAMPLE$", 0,
         {"5.1 p3-probe-idle": "GRBM STUCK"}, True),
        ("P3: SQ STUCK under L3 but a submission failed: not CPU CANNOT SAMPLE (KIQ SAMPLES NOT GIVEN)",
         mods(setR("SQ", [5] * 5, PL), setkiq(PL, errors=1, last_rc=-5)), "KIQ SAMPLES NOT GIVEN$", 0,
         {"am2 KIQ SAMPLES": "NOT GIVEN: p3-probe-L3: kiq wreg: 3 sent, 1 failed"}, True),
        ("P3: a latch later than the 100 us wait (d23 = 0, d34 > 0): PROBE UNCLASSIFIED, never LATCHED",
         setR("SQ", [100, 100, 100, 700, 700], PL), "PROBE UNCLASSIFIED$", 0,
         {"5.1 p3-probe-L3": "GRBM LATCHED, SQ UNCLASSIFIED, GL2C LATCHED$"}, True),
        ("P3: STALE (R1 = R2 = the idle probe's R5): PROBE UNCLASSIFIED, not NOT JUDGED (am2 2)",
         setR("GRBM", [9000, 9000, 5000, 5000, 9500], PL), "PROBE UNCLASSIFIED$", 0,
         {"5.1 p3-probe-L3": "GRBM UNCLASSIFIED STALE, SQ LATCHED, GL2C LATCHED$", "5.1 p3-probe-L3 STALE": "PROBE UNCLASSIFIED",
          "gate for run M": "FAILED: PROBE UNCLASSIFIED$"}, True),
        ("P3: the idle control: SQ moves at idle across a sample (d23 5): IDLE INCREMENT, KIQ SAMPLES not given",
         setR("SQ", [0, 0, 5, 5, 5], PI), "IDLE INCREMENT$", 0,
         {"am2 idle control": "IDLE INCREMENT: p3-probe-idle SQ: d23 5, d45 0 (0 required)",
          "am2 KIQ SAMPLES": "NOT GIVEN: IDLE INCREMENT"}, True),
        ("P3: the idle control: GL2C d45 3 at idle: IDLE INCREMENT", setR("GL2C", [0, 0, 0, 0, 3], PI), "IDLE INCREMENT$", 0,
         {"am2 idle control": "IDLE INCREMENT: p3-probe-idle GL2C: d23 0, d45 3"}, True),
        ("P3: SQ constant (STUCK) at idle: no increment, the idle SQ class not used: MATCH", setR("SQ", [7] * 5, PI),
         "CPU COUNTERS MATCH$", 0, {"5.1 p3-probe-idle": "GRBM LATCHED: SQ STUCK", "am2 idle control": "PASS"}, False),
        ("P3: the idle probe's slowest submission 2 ms: KIQ SAMPLES NOT GIVEN, not KIQ BLOCKED",
         setkiq(PI, ns_max=2_000_000), "KIQ SAMPLES NOT GIVEN$", 0,
         {"am2 KIQ SAMPLES": "NOT GIVEN: p3-probe-idle: kiq wreg: 3 sent, 0 failed, submit-to-fence 31000-2000000 ns",
          "am2 KIQ BLOCKED": ""}, True),
        ("P3: GRBM LIVE in the idle probe: KIQ SAMPLES, MATCH", setR("GRBM", [1000, 2000, 3000, 4000, 5000], PI),
         "CPU COUNTERS MATCH$", 0, {"am2 KIQ SAMPLES": "KIQ SAMPLES"}, False),
        ("P3: a passed p3-probe-L3 with 'kiq none': NOT JUDGED, named", setkiq(PL, variant=None), "NOT JUDGED", 1,
         {"5.1 p3-probe-L3": "NOT JUDGED: p3-probe-L3: 'kiq none' after a passed entry", "am2 KIQ SAMPLES": "NOT JUDGED"},
         False),
        ("P3: no 'kiq' line in p3-probe-L3's status: NOT JUDGED, named",
         set_field(PL, ("status", "kiq"), None), "NOT JUDGED", 1,
         {"5.1 p3-probe-L3": "NOT JUDGED: p3-probe-L3: no 'kiq' line in the status block (am2 1)"}, False),
        ("P3: no 'kiq' line in p3-idle-obs's status: 5.3 NOT JUDGED, named",
         set_field(IO, ("status", "kiq"), None), "NOT JUDGED: 5.3", 1,
         {"5.3 GFXOFF": "NOT JUDGED: p3-idle-obs: no 'kiq' line"}, False),
        ("P3: a V2 sample (kiq variant event) in p3-probe-L3: NOT JUDGED, named", setkiq(PL, variant="event"),
         "NOT JUDGED", 1, {"5.1 p3-probe-L3": "NOT JUDGED: p3-probe-L3: kiq variant event: V2 is not run in P3"}, False),
        ("P3: no ' kiq <n>' in p3-idle-obs's flags line: NOT JUDGED, named",
         lambda w: w[IO]["status"]["flags"].pop("kiq"), "NOT JUDGED: 5.3", 1,
         {"5.3 GFXOFF": "NOT JUDGED: p3-idle-obs: no 'kiq' count in the flags line"}, False),
        ("P3: p3-idle-obs's sample lines without the index word: NOT JUDGED, named",
         lambda w: [x.update(idx=None) for x in w[IO]["samples"]], "NOT JUDGED: 5.3", 1,
         {"5.3 GFXOFF": "NOT JUDGED: p3-idle-obs: sample lines without the raw GRBM_GFX_INDEX word"}, False),
        ("P3: a period's KIQ sample failed in p3-idle-obs (flag kiq 1): 5.3 NOT JUDGED",
         set_field(IO, ("status", "flags", "kiq"), 1), "NOT JUDGED: 5.3", 1,
         {"5.3 GFXOFF": "NOT JUDGED: p3-idle-obs: flags in the session: kiq 1"}, False),
        ("P3: amdgpu_gfxoff 1 before: GFXOFF SEEN, KIQ SAMPLES given: no H-cp line",
         set_field("p3-gfxoff-pre", ("gfxoff",), 1), "GFXOFF SEEN$", 0, {"am2 KIQ SAMPLES": "KIQ SAMPLES"}, False),
        ("P3: SQ PERF_SEL read back wrong on SE 1: RB FIELD DIFF", setrb("sq2", 1, 0, 0x1, case=PL), "RB FIELD DIFF$", 0,
         {"5.1 read-backs": "RB FIELD DIFF"}, False),
        ("P3: the L3 probe's entry IB timed out: ENTRY IB FAILED", p2_ib(PL, -110), "ENTRY IB FAILED$", 0,
         {"am1 5 entry IB": "ENTRY IB FAILED: p3-probe-L3: ib -110"}, False),
        ("P3: no 'ib' line in p3-probe-idle: NOT JUDGED, named", p2_ib(PI, None), "NOT JUDGED", 1,
         {"5.1 p3-probe-idle": "NOT JUDGED: p3-probe-idle: no 'ib' line"}, False),
        ("P3 + run M: an m1 obs status without 'kiq': its points NOT JUDGED, named",
         set_field("m1-obs-2000-L1", ("status", "kiq"), None), "NOT JUDGED", 1,
         {"J1 2000": "NOT JUDGED: m1-obs-2000-L1: no 'kiq' line"}, False),
        ("P3 + run M: a 'clock policy: kiq -110' line in an m1 obs case is a STOP",
         set_field("m1-obs-1000-L2", ("dmesg",), [KL + "clock policy: kiq -110"]), "STOP: the kernel log of m1-obs-1000-L2", 1,
         {"J2 1000 L2 INSTS_LDS": "NOT JUDGED"}, False),
    ]
    for name, fn, vpre, rcw, want, hcp in worlds:
        w = copy.deepcopy(base3)
        fn(w)
        J.ib_checks(w)
        J.kiq_checks(w)
        rc, rep, lines = judge(w)
        bad = [f"{k}: {item(rep, k)}" for k, v in want.items() if not (match(item(rep, k), v) if v else item(rep, k) == "")]
        nostop = "not STOP" not in name or not rep["stops"]
        mj = rep["items"].get("gate for run M", {}).get("cls") == "PASSED" or not any(k[0] in "JC" for k in rep["items"])
        h = any(x.startswith("H-cp: not shown with MMIO reads") for x in lines) == hcp
        check(f"world: {name}: {vpre}, exit {rcw}", rc == rcw and match(rep["verdict"], vpre) and not bad and nostop and mj and h,
              f"rc {rc}, {rep['verdict']}; {bad}; stops {rep['stops']}; H-cp {not h ^ hcp}")
    # each KIQ failure line form (K amdgpu_gfx.c:1145, :1212; amdgpu_gmc.c:806, :868; amdgpu_vm_tlb_fence.c:64;
    # gmc_v10_0.c:302, :332) is a STOP named as amdgpu's KIQ failure line
    for ln in ("failed to read reg:3808", "failed to write reg:3808", "failed to write reg 1a wait reg 1b",
               "timeout waiting for kiq fence", "TLB flush failed for PASID 3.", "Timeout waiting for sem acquire in VM flush!",
               "Timeout waiting for VM flush hub: 0!"):
        w = copy.deepcopy(base3)
        w["p3-gfxoff-post"]["dmesg"] = [KL + ln]
        rc, rep, _ = judge(w)
        check(f"kernel log: {ln!r} is a STOP named as amdgpu's KIQ failure line",
              rc == 1 and any("amdgpu's KIQ failure line" in x for x in rep["stops"]), f"{rc} {rep['stops']}")
    # the other shape in a P2 world: a `kiq` line there is not run P2's 0004
    w = copy.deepcopy(base2)
    w["p2-probe-L3"]["status"]["kiq"] = {"variant": "wreg", "n": 3, "errors": 0, "ns_min": 1, "ns_max": 2, "last_rc": 0}
    J.kiq_checks(w)
    rc, rep, _ = judge(w)
    check("P2: a 'kiq' line in p2-probe-L3 (amendment 2's shape): NOT JUDGED, named, exit 1",
          rc == 1 and item(rep, "5.1 p2-probe-L3").startswith("NOT JUDGED: p2-probe-L3: a 'kiq' line, flag or index word: "
                                                               "not run P2's 0004"), f"{rc} {item(rep, '5.1 p2-probe-L3')}")


def p3_files(dirs, check):
    """Amendment 2's shape on files: the `kiq` line read tolerantly, a malformed one refused; the
    sample line's index word; a P3 probe refused by a KIQ timeout (exit 31, the status saved)."""
    p = os.path.join(dirs["P3"], "tests", "p3-probe-L3.status")
    keep = open(p, encoding="ascii").read()
    k0 = "kiq " + " ".join(map(str, KIQ))
    for what, new, ok in (("'kiq wreg 5 1 10 6000000 -110' read, its rc signed", keep.replace(k0, "kiq wreg 5 1 10 6000000 -110"),
                           {"variant": "wreg", "n": 5, "errors": 1, "ns_min": 10, "ns_max": 6000000, "last_rc": -110}),
                          ("'kiq none' read as its own value", keep.replace(k0, "kiq none"), {"variant": None}),
                          ("the kiq line first in the block read", k0 + "\n" + keep.replace(k0 + "\n", ""),
                           dict(zip(("variant", "n", "errors", "ns_min", "ns_max", "last_rc"), KIQ))),
                          ("'kiq foo 1 2 3 4 5' refused", keep.replace(k0, "kiq foo 1 2 3 4 5"), None),
                          ("a kiq line without last_rc refused", keep.replace(k0, "kiq wreg 3 0 1 2"), None),
                          ("two kiq lines refused", keep.replace(k0, k0 + "\nkiq none"), None)):
        open(p, "w", newline="\n").write(new)
        try:
            c = J.read_case(dirs["P3"], "p3-probe-L3", "PASS", "0")
            check(f"reader: {what}", ok is not None and c["status"]["kiq"] == ok, str(c["status"]["kiq"]))
        except J.InputError as e:
            check(f"reader: {what}", ok is None, str(e))
    open(p, "w", newline="\n").write(keep)
    S = J.parse_samples("1 10 20 0x00 1 2 3 4 5 0x2000000f\n2 30 20 0x10 - - - - - 0xe0000000\n", "x")
    check("reader: the sample line's index word read, after deltas and after '- - - - -'",
          [x["idx"] for x in S] == [0x2000000F, 0xE0000000] and S[0]["d"]["count"] == 5 and S[1]["d"] is None, str(S))
    S = J.parse_samples("1 10 20 0x00 1 2 3 4 5\n", "x")
    check("reader: a run P / P2 sample line (no index word) read, idx None", S[0]["idx"] is None and S[0]["d"]["count"] == 5)
    try:
        J.parse_samples("1 10 20 0x00 1 2 3 4 5 0x2000000f\n2 30 20 0x00 1 2 3 4 5\n", "x")
        check("reader: sample lines with and without the index word refused", False, "accepted")
    except J.InputError:
        check("reader: sample lines with and without the index word refused", True)
    try:
        J.parse_samples("1 10 20 0x00 1 2 3 4 5 0x2000f\n", "x")
        check("reader: an index word not 8 hex digits refused", False, "accepted")
    except J.InputError:
        check("reader: an index word not 8 hex digits refused", True)
    # the L3 probe refused by a KIQ timeout, on files: exit 31, the status saved, the kernel line
    t = os.path.join(dirs["P3"], "results.tsv")
    rows = open(t).read()
    open(t, "w", newline="").write(rows.replace("p3-probe-L3\tgfx-ok\tPASS\t0", "p3-probe-L3\tgfx-ok\tFAIL\t31"))
    q = os.path.join(dirs["P3"], "tests", "p3-probe-L3")
    dm = open(q + ".dmesg").read()
    open(p, "w", newline="\n").write(keep.replace(k0, "kiq wreg 2 1 31000 5000213 -110").replace("probe ret 0 ", "probe ret -110 "))
    open(q + ".dmesg", "w", newline="\n").write(KL + "clock policy: kiq -110\n")
    lines = []
    with contextlib.redirect_stdout(io.StringIO()):
        cs = J.load([dirs["P3"]])
    rc, rep = J.judge(cs, out=lines.append)
    check("files: p3-probe-L3 refused by a KIQ timeout (exit 31): KIQ BLOCKED, not STOP, exit 1 (5.3 has no probe mask), "
          "the H-cp line", rc == 1 and rep["verdict"] == "KIQ BLOCKED" and not rep["stops"]
          and "slowest submission 5000213 ns" in item(rep, "am2 KIQ BLOCKED")
          and any(x.startswith("H-cp: not shown with MMIO reads") for x in lines), f"{rc} {rep['verdict']} {rep['stops']}")
    open(t, "w", newline="").write(rows)
    open(p, "w", newline="\n").write(keep)
    open(q + ".dmesg", "w", newline="\n").write(dm)
    # p3-safe.boot missing: reported as such, nothing judged on it
    b = os.path.join(dirs["P3"], "tests", "p3-safe.boot")
    os.rename(b, b + ".x")
    lines = []
    cs = J.load([dirs["P3"]])
    rc, rep = J.judge(cs, out=lines.append)
    check("files: p3-safe.boot missing: reported, the verdict unchanged (GATE PASSED, exit 0)",
          rc == 0 and rep["verdict"].startswith("GATE PASSED")
          and "reported: p3-safe: uptime and boot id not recorded as expected (None)" in lines, f"{rc} {rep['verdict']}")
    os.rename(b + ".x", b)


# ---------------------------------------------------------------- run P4 (am3 2)
SETW = {"GRBM": 2, "SQ": 26, "GL2C": 38}       # where R5's word of each block lies in the read set (by hand)


def p4cp(case, name, **kw):
    """Change one `probe cp` submission of a probe."""
    def fn(w):
        next(x for x in w[case]["status"]["probe"]["cp"] if x["name"] == name).update(kw)
    return fn


def p4R(block, R, case="p4-probe-L3", cpu=False):
    """The CP's (or the CPU's) R1-R5 of one block; R5's read set kept coherent with the CP's R5."""
    def fn(w):
        p = w[case]["status"]["probe"]
        if cpu:
            for k, r in enumerate(p["R"]):
                r[block] = R[k]
            return
        for k, x in enumerate([x for x in p["cp"] if x["name"].startswith("R")]):
            x[block] = R[k]
        if p["set5"] is not None:
            p["set5"][SETW[block]:SETW[block] + 2] = [R[4] & 0xFFFFFFFF, R[4] >> 32]
    return fn


def p4req(vals):
    """R5's 16 GL2C REQ counts in p4-probe-L3's read set (dwords 38 + 2i), its R5 line's GL2C kept as
    instance 0's."""
    def fn(w):
        p = w["p4-probe-L3"]["status"]["probe"]
        for i, v in enumerate(vals):
            p["set5"][38 + 2 * i:40 + 2 * i] = [v & 0xFFFFFFFF, v >> 32]
        p["cp"][-1]["GL2C"] = vals[0]
    return fn


def p4refuse(case, at, rc, ns, left=71):
    """The probe refused by submission `at` (R1..R5): the cp lines up to it, no read-back, no set, the
    case failed (exit 31, the status saved)."""
    def fn(w):
        c = w[case]
        p = c["status"]["probe"]
        k = [x["name"] for x in p["cp"]].index(at)
        p["cp"] = p["cp"][:k + 1]
        p["cp"][-1].update(rc=rc, ns=ns, left=left)
        p.update(ret=rc, rb=[], set5=None)
        c.update(passed=False, st="FAIL", exit="31")
    return fn


def p4_worlds(P4, base4, base3, check, judge):
    """Run P4 (am3 2): CP SAMPLES, KIQ BLOCKED, CP CANNOT SAMPLE, SUBMISSION FAULT, PROBE UNCLASSIFIED,
    the idle control and the index control on the CP's words, the CPU's words never judged, the
    idle-obs flags, the data checks and the kernel-log rules (a STOP leading), each failing alone."""
    rc, rep, lines = judge(copy.deepcopy(P4))
    check("run P4 alone: GATE PASSED with CP SAMPLES, the index and idle controls PASS, exit 0",
          rc == 0 and rep["verdict"].startswith("GATE PASSED") and item(rep, "gate for run M").startswith(
              "PASSED: CP SAMPLES, the index control PASS, the idle control PASS, no kiq or cp flag in p4-idle-obs, "
              "no RB FIELD DIFF, NO GFXOFF SEEN, every entry IB 0")
          and match(item(rep, "am3 CP SAMPLES"), "CP SAMPLES$") and match(item(rep, "am3 idle control"), "PASS$")
          and match(item(rep, "am3 index control"), "PASS$") and match(item(rep, "am3 p4-idle-obs flags"), "PASS$")
          and item(rep, "5.1 p4-probe-L3").startswith("GRBM LATCHED, SQ LATCHED, GL2C LATCHED: the CP's words")
          and item(rep, "5.1 p4-probe-idle").startswith("GRBM LATCHED: SQ NOT STARTED, GL2C NOT STARTED reported")
          and not any(x.startswith(("H-cp", "am3: the gate")) for x in lines), f"{rc} {rep['verdict']}")
    check("run P4: the index control prints the 16 REQ counts in instance order",
          item(rep, "am3 index control").endswith("instance 0 to 15: " + " ".join(map(str, REQ16))),
          item(rep, "am3 index control"))
    check("run P4: reported, never judged: the CPU's words beside the CP's, the KIQ times, R5's SQ counts and the CP's "
          "index word, p4-idle-obs's t_seq and index words, the boot",
          "reported: p4-probe-L3: the CPU's MMIO words (never judged): GRBM LATCHED [1000 1000 5000 5000 9000]; "
          "SQ NOT STARTED [0 0 0 0 0]; GL2C NOT STARTED [0 0 0 0 0]" in lines
          and "reported: p4-probe-L3: the CP's copies: GRBM LATCHED [1000 1000 5000 5000 9000]; SQ LATCHED "
          "[100 100 700 700 1300]; GL2C LATCHED [50 50 90 90 130]" in lines
          and any(x.startswith("reported: p4-probe-L3: KIQ submissions: entry sr rc 0 61000 ns left 0, R1 r rc 0")
                  for x in lines)
          and "reported: p4-probe-L3: R5's read set: SQ counters 2, 5, 7 SE 0 [1300, 7000, 9000], SE 1 [1311, 7100, "
          "9100]; the CP's GRBM_GFX_INDEX 0x2000000f; CP_PERFMON_CNTL 0x00000001" in lines
          and any(x.startswith("reported: p4-idle-obs: t_seq (submit-to-fence) count ") for x in lines)
          and any(x.startswith("reported: p4-idle-obs: raw GRBM_GFX_INDEX words: 0xe0000000 x ") for x in lines)
          and any(x.startswith("reported: p4-probe-L3: ib 0, 412345 ns; kiq sr: 6 sent, 0 failed") for x in lines)
          and "reported: p4-safe: uptime 391.27 s, boot_id 6c1f5a3e-0d7b-4e43-9a1c-2f7d8e9b0a11" in lines,
          "; ".join(x for x in lines if x.startswith("reported: p4")))
    check("run P4: every probe status read its six cp lines and R5's 71-word set; the flags line its 'cp' count",
          all(len(P4[n]["status"]["probe"]["cp"]) == 6 and len(P4[n]["status"]["probe"]["set5"]) == 71
              for n in ("p4-probe-idle", "p4-probe-L3"))
          and J.set_req(P4["p4-probe-L3"]["status"]["probe"]["set5"]) == REQ16
          and all("cp" in c["status"]["flags"] for c in P4.values() if c.get("status"))
          and all(not c["fails"] for c in P4.values()))
    rc, rep, lines = judge(copy.deepcopy(base4))
    check("run P4 + run M (amendment 3's shape): CPU COUNTERS MATCH, exit 0", rc == 0 and rep["verdict"] == "CPU COUNTERS MATCH",
          f"{rc} {rep['verdict']}")
    PL, PI, IO = "p4-probe-L3", "p4-probe-idle", "p4-idle-obs"
    KL4 = KL + "clock policy: kiq "
    worlds = [
        # (name, mutation, verdict, rc, items); every one also: no H-cp line, the am3 gate line iff FAILED
        ("P4: SQ NOT STARTED on the CP's words, LATCHED on the CPU's: CP CANNOT SAMPLE (the CP's words judged)",
         mods(p4R("SQ", [0] * 5), p4R("SQ", LATCHED["SQ"], PL, cpu=True)), "CP CANNOT SAMPLE$", 0,
         {"5.1 p4-probe-L3": "GRBM LATCHED, SQ NOT STARTED, GL2C LATCHED$", "am3 CP SAMPLES": "NOT GIVEN: p4-probe-L3 SQ NOT STARTED"}),
        ("P4: GL2C STUCK on the CP's words: CP CANNOT SAMPLE", p4R("GL2C", [5] * 5), "CP CANNOT SAMPLE$", 0, {}),
        ("P4: GRBM STUCK in the idle probe (CP's words): CP CANNOT SAMPLE", p4R("GRBM", [9] * 5, PI), "CP CANNOT SAMPLE$", 0,
         {"5.1 p4-probe-idle": "GRBM STUCK"}),
        ("P4: GRBM LIVE in the idle probe: CP SAMPLES, MATCH", p4R("GRBM", [1000, 2000, 3000, 4000, 5000], PI),
         "CPU COUNTERS MATCH$", 0, {"am3 CP SAMPLES": "CP SAMPLES"}),
        ("P4: a latch later than the wait on the CP's words (d23 = 0, d34 > 0): PROBE UNCLASSIFIED, never LATCHED",
         p4R("SQ", [100, 100, 100, 700, 700]), "PROBE UNCLASSIFIED$", 0, {"5.1 p4-probe-L3": "GRBM LATCHED, SQ UNCLASSIFIED"}),
        ("P4: STALE on the CP's words (R1 = R2 = the idle probe's R5): PROBE UNCLASSIFIED",
         p4R("GRBM", [9000, 9000, 5000, 5000, 9500]), "PROBE UNCLASSIFIED$", 0,
         {"5.1 p4-probe-L3 STALE": "PROBE UNCLASSIFIED"}),
        ("P4: the idle control: SQ d23 5 at idle on the CP's words: IDLE INCREMENT", p4R("SQ", [0, 0, 5, 5, 5], PI),
         "IDLE INCREMENT$", 0, {"am3 idle control": "IDLE INCREMENT: p4-probe-idle SQ: d23 5, d45 0",
                                "am3 CP SAMPLES": "CP SAMPLES"}),
        ("P4: the idle control: GL2C d45 3 at idle on the CP's words: IDLE INCREMENT", p4R("GL2C", [0, 0, 0, 0, 3], PI),
         "IDLE INCREMENT$", 0, {"am3 idle control": "IDLE INCREMENT: p4-probe-idle GL2C: d23 0, d45 3"}),
        ("P4: SQ moving at idle on the CPU's words only: not judged, the idle control PASS, MATCH",
         p4R("SQ", [0, 0, 5, 5, 9], PI, cpu=True), "CPU COUNTERS MATCH$", 0, {"am3 idle control": "PASS"}),
        ("P4: the index control: 16 equal REQ counts (a latched counter, the index not taken): INDEX CONTROL FAILED",
         p4req([130] * 16), "INDEX CONTROL FAILED$", 0,
         {"am3 index control": "INDEX CONTROL FAILED: all 16 equal", "5.1 p4-probe-L3": "GRBM LATCHED, SQ LATCHED, GL2C LATCHED"}),
        ("P4: the index control: REQ increasing in copy order (one live counter): INDEX CONTROL FAILED",
         p4req([130 + 7 * i for i in range(16)]), "INDEX CONTROL FAILED$", 0,
         {"am3 index control": "INDEX CONTROL FAILED: non-decreasing"}),
        ("P4: the index control: sorted with equal runs: INDEX CONTROL FAILED",
         p4req([130 + 10 * (i // 2) for i in range(16)]), "INDEX CONTROL FAILED$", 0,
         {"am3 index control": "INDEX CONTROL FAILED: non-decreasing"}),
        ("P4: the index control: non-decreasing in 64 bits, the low words decreasing: INDEX CONTROL FAILED",
         p4req([i << 32 | (1000 - i) for i in range(16)]), "INDEX CONTROL FAILED$", 0,
         {"am3 index control": "INDEX CONTROL FAILED: non-decreasing"}),
        ("P4: the index control: one pair out of order in an increasing set: PASS",
         p4req([130 + 7 * i for i in range(14)] + [300, 250]), "CPU COUNTERS MATCH$", 0, {"am3 index control": "PASS"}),
        ("P4: the index control: R5's read set absent from a passed probe: NOT GIVEN, named, NOT JUDGED, exit 1",
         set_field(PL, ("status", "probe", "set5"), None), "NOT JUDGED", 1,
         {"am3 index control": "NOT GIVEN: p4-probe-L3: no 'probe cp set R5' line",
          "gate for run M": "NOT JUDGED: the index control (R5's read set absent)"}),
        ("P4: R5's read set not holding its R5 line's words: the L3 probe NOT JUDGED, named",
         lambda w: w[PL]["status"]["probe"]["set5"].__setitem__(26, 1), "NOT JUDGED", 1,
         {"5.1 p4-probe-L3": "NOT JUDGED: p4-probe-L3: R5's read set does not hold its 'probe cp R5' words"}),
        ("P4: a sentinel left (left 3) in an L3 submission that succeeded: SUBMISSION FAULT",
         p4cp(PL, "R2", left=3), "SUBMISSION FAULT$", 0,
         {"am3 SUBMISSION FAULT": "SUBMISSION FAULT: p4-probe-L3 R2 (r): rc 0, 33000 ns, left 3",
          "5.1 p4-probe-L3": "REPORTED, NOT JUDGED: GRBM LATCHED, SQ LATCHED, GL2C LATCHED (SUBMISSION FAULT)",
          "am3 KIQ BLOCKED": "", "am3 CP SAMPLES": "NOT GIVEN: SUBMISSION FAULT"}),
        ("P4: a sentinel left in the idle probe's entry: SUBMISSION FAULT", p4cp(PI, "entry", left=1),
         "SUBMISSION FAULT$", 0, {"am3 SUBMISSION FAULT": "SUBMISSION FAULT: p4-probe-idle entry (sr)",
                                  "am3 idle control": "NOT JUDGED: p4-probe-idle: SUBMISSION FAULT"}),
        ("P4: an L3 submission of 2 ms: KIQ BLOCKED, not SUBMISSION FAULT", p4cp(PL, "R3", ns=2_000_000),
         "KIQ BLOCKED$", 0, {"am3 KIQ BLOCKED": "KIQ BLOCKED: p4-probe-L3 R3 (sr): rc 0, 2000000 ns",
                             "am3 SUBMISSION FAULT": "", "am3 CP SAMPLES": "NOT GIVEN: KIQ BLOCKED",
                             "5.1 p4-probe-L3": "REPORTED, NOT JUDGED: GRBM LATCHED, SQ LATCHED, GL2C LATCHED (KIQ BLOCKED)"}),
        ("P4: an L3 submission of exactly 1 ms: CP SAMPLES (at or under)", p4cp(PL, "entry", ns=1_000_000),
         "CPU COUNTERS MATCH$", 0, {"am3 CP SAMPLES": "CP SAMPLES"}),
        ("P4: an L3 submission of 1 ms + 1 ns: KIQ BLOCKED", p4cp(PL, "R5", ns=1_000_001), "KIQ BLOCKED$", 0, {}),
        ("P4: an idle-probe submission of 2 ms: SUBMISSION FAULT, not KIQ BLOCKED", p4cp(PI, "R4", ns=2_000_000),
         "SUBMISSION FAULT$", 0, {"am3 SUBMISSION FAULT": "SUBMISSION FAULT: p4-probe-idle R4 (r): rc 0, 2000000 ns",
                                  "am3 KIQ BLOCKED": ""}),
        ("P4: the L3 probe refused by a timeout at R3 with its 'clock policy: kiq -110' line: KIQ BLOCKED, not STOP, "
         "its left not a fault", mods(p4refuse(PL, "R3", -110, 5_000_400), set_field(PL, ("dmesg",), [KL4 + "-110"])),
         "KIQ BLOCKED$", 1,
         {"am3 KIQ BLOCKED": "KIQ BLOCKED: p4-probe-L3 R3 (sr): rc -110 (ETIMEDOUT), 5000400 ns, left 71; the probe refused "
          "with -110; 1 'clock policy: kiq -110' line(s)", "am3 SUBMISSION FAULT": "",
          "5.1 p4-probe-L3": "NO CLASSES: KIQ BLOCKED: p4-probe-L3 FAIL exit 31", "am3 index control": "NOT GIVEN"}),
        ("P4: a 'clock policy: kiq -110' line alone in p4-probe-L3: KIQ BLOCKED, not STOP",
         set_field(PL, ("dmesg",), [KL4 + "-110"]), "KIQ BLOCKED$", 0,
         {"am3 KIQ BLOCKED": "KIQ BLOCKED: 1 'clock policy: kiq -110' line(s)"}),
        ("P4: the L3 probe refused by rc -5 at R2, no kernel line: SUBMISSION FAULT, no classes",
         p4refuse(PL, "R2", -5, 40_000, 0), "SUBMISSION FAULT$", 1,
         {"am3 SUBMISSION FAULT": "SUBMISSION FAULT: p4-probe-L3 R2 (r): rc -5 (EIO), 40000 ns, left 0",
          "am3 KIQ BLOCKED": "", "5.1 p4-probe-L3": "NO CLASSES: SUBMISSION FAULT"}),
        ("P4: the L3 probe refused by rc -5 with its 'clock policy: kiq -5' line: the STOP leads the verdict",
         mods(p4refuse(PL, "R2", -5, 40_000, 0), set_field(PL, ("dmesg",), [KL4 + "-5"])),
         "STOP: the kernel log of p4-probe-L3; SUBMISSION FAULT", 1, {"am3 SUBMISSION FAULT": "SUBMISSION FAULT"}),
        ("P4: the idle probe refused by a timeout (rc -110 at R1): SUBMISSION FAULT, its kernel line a STOP that leads",
         mods(p4refuse(PI, "R1", -110, 5_000_300), set_field(PI, ("dmesg",), [KL4 + "-110"])),
         "STOP: the kernel log of p4-probe-idle; SUBMISSION FAULT", 1,
         {"am3 SUBMISSION FAULT": "SUBMISSION FAULT: p4-probe-idle R1 (r): rc -110", "am3 KIQ BLOCKED": ""}),
        ("P4: KIQ BLOCKED with amdgpu's KIQ failure line in p4-probe-L3: the STOP leads, KIQ BLOCKED named",
         mods(p4cp(PL, "R3", ns=1_500_000), set_field(PL, ("dmesg",), [KL4 + "-110", KL + "failed to write reg:3808"])),
         "STOP: the kernel log of p4-probe-L3; KIQ BLOCKED", 1, {"am3 KIQ BLOCKED": "KIQ BLOCKED"}),
        ("P4: 'clock policy: kiq -110' in p4-idle-obs is a STOP", set_field(IO, ("dmesg",), [KL4 + "-110"]),
         "STOP: the kernel log of p4-idle-obs", 1, {}),
        ("P4: 'clock policy: kiq -5' in p4-probe-L3 is a STOP, not KIQ BLOCKED", set_field(PL, ("dmesg",), [KL4 + "-5"]),
         "STOP: the kernel log of p4-probe-L3", 1, {"am3 KIQ BLOCKED": ""}),
        ("P4: 'clock policy: kiq -110' in p3-probe-L3's place does not excuse p4-probe-idle: STOP",
         set_field(PI, ("dmesg",), [KL4 + "-110"]), "STOP: the kernel log of p4-probe-idle", 1, {}),
        ("P4: a cp flag in p4-idle-obs with its 'clock policy: cp' line: IDLE-OBS FLAG named, 5.3 NOT JUDGED",
         mods(set_field(IO, ("status", "flags", "cp"), 1), set_field(IO, ("dmesg",), [KL + "clock policy: cp"])),
         "IDLE-OBS FLAG$", 1, {"am3 p4-idle-obs flags": "IDLE-OBS FLAG: kiq 0, cp 1", "5.3 GFXOFF": "NOT JUDGED"}),
        ("P4: a kiq flag in p4-idle-obs: IDLE-OBS FLAG", set_field(IO, ("status", "flags", "kiq"), 2), "IDLE-OBS FLAG$", 1,
         {"am3 p4-idle-obs flags": "IDLE-OBS FLAG: kiq 2, cp 0"}),
        ("P4: no 'probe cp' lines in a passed p4-probe-L3: NOT JUDGED, named",
         set_field(PL, ("status", "probe", "cp"), []), "NOT JUDGED", 1,
         {"5.1 p4-probe-L3": "NOT JUDGED: p4-probe-L3: the CP's probe lines are not probe-cp's"}),
        ("P4: R3 sent as 'r' (no 0x401): NOT JUDGED, named", p4cp(PL, "R3", kind="r"), "NOT JUDGED", 1,
         {"5.1 p4-probe-L3": "NOT JUDGED: p4-probe-L3: the CP's probe lines are not probe-cp's"}),
        ("P4: kiq variant wreg in p4-probe-L3: NOT JUDGED, named", setkiq(PL, variant="wreg"), "NOT JUDGED", 1,
         {"5.1 p4-probe-L3": "NOT JUDGED: p4-probe-L3: kiq variant wreg: not amendment 3's 'sr'"}),
        ("P4: no ' cp <n>' in p4-idle-obs's flags line: 5.3 NOT JUDGED, named",
         lambda w: w[IO]["status"]["flags"].pop("cp"), "NOT JUDGED", 1,
         {"5.3 GFXOFF": "NOT JUDGED: p4-idle-obs: no 'cp' count in the flags line"}),
        ("P4: SQ PERF_SEL read back wrong on SE 1: RB FIELD DIFF", setrb("sq2", 1, 0, 0x1, case=PL), "RB FIELD DIFF$", 0,
         {"5.1 read-backs": "RB FIELD DIFF"}),
        ("P4: amdgpu_gfxoff 1 after: GFXOFF SEEN", set_field("p4-gfxoff-post", ("gfxoff",), 1), "GFXOFF SEEN$", 0, {}),
        ("P4: the L3 probe's entry IB timed out: ENTRY IB FAILED", p2_ib(PL, -110), "ENTRY IB FAILED$", 0, {}),
        ("P4 + run M: an m1 obs status with kiq variant wreg: its points NOT JUDGED, named",
         set_field("m1-obs-2000-L1", ("status", "kiq", "variant"), "wreg"), "NOT JUDGED", 1,
         {"J1 2000": "NOT JUDGED: m1-obs-2000-L1: kiq variant wreg"}),
        ("P4 + run M: a cp flag in an m1 obs session: its points NOT JUDGED",
         set_field("m1-obs-1000-L2", ("status", "flags", "cp"), 1), "CPU COUNTERS MATCH on the judged points", 1,
         {"J2 1000 L2 INSTS_LDS": "NOT JUDGED: m1-obs-1000-L2: flags in the session: cp 1"}),
    ]
    for name, fn, vpre, rcw, want in worlds:
        w = copy.deepcopy(base4)
        fn(w)
        J.ib_checks(w)
        J.kiq_checks(w)
        J.cp_checks(w)
        rc, rep, lines = judge(w)
        bad = [f"{k}: {item(rep, k)}" for k, v in want.items() if not (match(item(rep, k), v) if v else item(rep, k) == "")]
        nostop = "not STOP" not in name or not rep["stops"]
        failed = rep["items"].get("gate for run M", {}).get("cls") == "FAILED"
        mj = not failed or not any(k[0] in "JC" for k in rep["items"])
        g = any(x.startswith("am3: the gate for run M failed") for x in lines) == failed
        h = not any(x.startswith("H-cp") for x in lines)
        check(f"world: {name}: {vpre}, exit {rcw}", rc == rcw and match(rep["verdict"], vpre) and not bad and nostop
              and mj and g and h, f"rc {rc}, {rep['verdict']}; {bad}; stops {rep['stops']}; gate line {g}, H-cp {not h}")
    # the other shape in a P3 world: `probe cp` lines or a cp count there are not run P3's 0004
    for what, fn in (("'probe cp' lines", lambda w: w["p3-probe-L3"]["status"]["probe"].update(
                          cp=[{"name": "entry", "kind": "sr", "rc": 0, "ns": 1, "left": 0, "GRBM": 0, "SQ": 0, "GL2C": 0}])),
                     ("a 'cp' count in the flags line", lambda w: w["p3-probe-L3"]["status"]["flags"].update(cp=0))):
        w = copy.deepcopy(base3)
        fn(w)
        J.kiq_checks(w)
        J.cp_checks(w)
        rc, rep, _ = judge(w)
        check(f"P3: {what} in p3-probe-L3 (amendment 3's shape): NOT JUDGED, named, exit 1",
              rc == 1 and item(rep, "5.1 p3-probe-L3").startswith("NOT JUDGED: p3-probe-L3: ")
              and "not run P3's 0004 (am3 1)" in item(rep, "5.1 p3-probe-L3"), item(rep, "5.1 p3-probe-L3"))


def to_kind(sr, cases):
    """Every sample submission's kind and every `kiq` variant of the given cases made sr ("sr" / "sre")."""
    def fn(w):
        for n in cases:
            s = w[n].get("status") or {}
            if s.get("kiq") and s["kiq"]["variant"] in ("sr", "sre"):
                s["kiq"]["variant"] = sr
            for x in (s.get("probe") or {}).get("cp", []):
                if x["kind"] != "r":
                    x["kind"] = sr
    return fn


def p5_worlds(P5, P4, check, judge):
    """Run P5 (am4 2): run P4's judgement with every "sr" an "sre": a pass; P5 with P4's kind and P4 with
    P5's refused as the wrong image; the -110 exemption in p5-probe-L3 only; a run stopped early."""
    rc, rep, lines = judge(copy.deepcopy(P5))
    check("run P5 alone: GATE PASSED with CP SAMPLES, the index and idle controls PASS, exit 0",
          rc == 0 and rep["verdict"].startswith("GATE PASSED") and item(rep, "gate for run M").startswith(
              "PASSED: CP SAMPLES, the index control PASS, the idle control PASS, no kiq or cp flag in p5-idle-obs, "
              "no RB FIELD DIFF, NO GFXOFF SEEN, every entry IB 0")
          and match(item(rep, "am3 CP SAMPLES"), "CP SAMPLES$") and match(item(rep, "am3 idle control"), "PASS$")
          and match(item(rep, "am3 index control"), "PASS$") and match(item(rep, "am3 p5-idle-obs flags"), "PASS$")
          and item(rep, "5.1 p5-probe-L3").startswith("GRBM LATCHED, SQ LATCHED, GL2C LATCHED: the CP's words")
          and item(rep, "am4 run P5 cases") == "" and all(not c["fails"] for c in P5.values())
          and any(x.startswith("reported: p5-probe-L3: KIQ submissions: entry sre rc 0 61000 ns left 0, R1 r rc 0")
                  for x in lines)
          and any(x.startswith("reported: p5-probe-L3: ib 0, 412345 ns; kiq sre: 6 sent") for x in lines)
          and "reported: p5-safe: uptime 391.27 s, boot_id 6c1f5a3e-0d7b-4e43-9a1c-2f7d8e9b0a11" in lines,
          f"{rc} {rep['verdict']}; " + "; ".join(f"{k}: {v['cls']}" for k, v in rep["items"].items()))
    check("run P5: the probes read 'sre' for entry, R3, R5 and 'r' for R1, R2, R4; the kiq line 'sre'",
          all([(x["name"], x["kind"]) for x in P5[n]["status"]["probe"]["cp"]] == list(J.cp_seq("p5"))
              and P5[n]["status"]["kiq"]["variant"] == "sre" for n in ("p5-probe-idle", "p5-probe-L3"))
          and J.cp_seq("p5") == (("entry", "sre"), ("R1", "r"), ("R2", "r"), ("R3", "sre"), ("R4", "r"), ("R5", "sre"))
          and J.cp_seq("p4") == J.CP_SEQ)
    PL, PI, IO = "p5-probe-L3", "p5-probe-idle", "p5-idle-obs"
    KL5 = KL + "clock policy: kiq "

    def run_world(base, fn):
        w = copy.deepcopy(base)
        fn(w)
        J.ib_checks(w)
        J.kiq_checks(w)
        J.cp_checks(w)
        return judge(w) + (w,)
    # the wrong image: P5 with amendment 3's 'sr', P4 with amendment 4's 'sre'
    for what, base, fn, pl, want in (
            ("P5 captures with 'sr' (amendment 3's image)", P5, to_kind("sr", J.RUN_P5), PL,
             ("the CP's probe lines are not probe-cp's (entry sre, R1 r, R2 r, R3 sre, R4 r, R5 sre)", "not amendment 4's 'sre'")),
            ("P4 captures with 'sre' (amendment 4's image)", P4, to_kind("sre", J.RUN_P4), "p4-probe-L3",
             ("the CP's probe lines are not probe-cp's (entry sr, R1 r, R2 r, R3 sr, R4 r, R5 sr)", "not amendment 3's 'sr'"))):
        rc, rep, lines, w = run_world(base, fn)
        io_ = pl.replace("probe-L3", "idle-obs")
        pi = pl.replace("probe-L3", "probe-idle")
        check(f"{what}: refused as the wrong image: the probes NOT JUDGED, named, no pass, exit 1",
              rc == 1 and rep["verdict"].startswith("NOT JUDGED") and item(rep, f"5.1 {pl}").startswith(
                  f"NOT JUDGED: {pl}: kiq variant ") and want[1] in item(rep, f"5.1 {pl}")
              and all(any(x.startswith(want[0]) for x in w[n]["fails"]) for n in (pi, pl))
              and want[1] in item(rep, "5.3 GFXOFF") and "PASSED" not in item(rep, "gate for run M"),
              f"{rc} {rep['verdict']}; {w[pl]['fails']}; {item(rep, '5.3 GFXOFF')}")
        # the cp lines alone (the kiq line right): also refused
        rc, rep, _, w = run_world(base, lambda w: [x.update(kind="sr" if base is P5 else "sre")
                                                   for x in w[pl]["status"]["probe"]["cp"] if x["kind"] != "r"])
        check(f"{what}, the cp lines' kind alone in {pl}: the L3 probe NOT JUDGED, named, exit 1",
              rc == 1 and item(rep, f"5.1 {pl}").startswith(f"NOT JUDGED: {pl}: {want[0]}"), item(rep, f"5.1 {pl}"))
        # the kiq variant alone (the cp lines right): also refused
        rc, rep, _, _ = run_world(base, lambda w: w[io_]["status"]["kiq"].update(
            variant="sr" if base is P5 else "sre"))
        check(f"{what}, the kiq line's variant alone in {io_}: 5.3 NOT JUDGED, named, exit 1",
              rc == 1 and item(rep, "5.3 GFXOFF").startswith(f"NOT JUDGED: {io_}: kiq variant ")
              and want[1] in item(rep, "5.3 GFXOFF"), item(rep, "5.3 GFXOFF"))
    worlds = [
        ("P5: 'clock policy: kiq -110' in p5-probe-L3: KIQ BLOCKED, not STOP",
         set_field(PL, ("dmesg",), [KL5 + "-110"]), "KIQ BLOCKED$", 0,
         {"am3 KIQ BLOCKED": "KIQ BLOCKED: 1 'clock policy: kiq -110' line(s)"}),
        ("P5: the L3 probe refused by a timeout at R3 (sre) with its kernel line: KIQ BLOCKED, not STOP",
         mods(p4refuse(PL, "R3", -110, 5_000_400), set_field(PL, ("dmesg",), [KL5 + "-110"])), "KIQ BLOCKED$", 1,
         {"am3 KIQ BLOCKED": "KIQ BLOCKED: p5-probe-L3 R3 (sre): rc -110 (ETIMEDOUT), 5000400 ns, left 71; the probe "
          "refused with -110; 1 'clock policy: kiq -110' line(s)", "am3 SUBMISSION FAULT": ""}),
        ("P5: 'clock policy: kiq -110' in p5-probe-idle is a STOP (the exemption is p5-probe-L3's only)",
         set_field(PI, ("dmesg",), [KL5 + "-110"]), "STOP: the kernel log of p5-probe-idle", 1, {}),
        ("P5: 'clock policy: kiq -110' in p5-idle-obs is a STOP", set_field(IO, ("dmesg",), [KL5 + "-110"]),
         "STOP: the kernel log of p5-idle-obs", 1, {}),
        ("P5: the idle probe's entry sample (sre) refused by -110 with its kernel line: SUBMISSION FAULT, the STOP leads",
         mods(p4refuse(PI, "entry", -110, 5_000_300), set_field(PI, ("dmesg",), [KL5 + "-110"])),
         "STOP: the kernel log of p5-probe-idle; SUBMISSION FAULT", 1,
         {"am3 SUBMISSION FAULT": "SUBMISSION FAULT: p5-probe-idle entry (sre): rc -110", "am3 KIQ BLOCKED": ""}),
        ("P5: an L3 submission of 2 ms: KIQ BLOCKED", p4cp(PL, "R5", ns=2_000_000), "KIQ BLOCKED$", 0,
         {"am3 KIQ BLOCKED": "KIQ BLOCKED: p5-probe-L3 R5 (sre): rc 0, 2000000 ns"}),
        ("P5: a cp flag in p5-idle-obs: IDLE-OBS FLAG (5.3 NOT JUDGED)", set_field(IO, ("status", "flags", "cp"), 1),
         "IDLE-OBS FLAG$", 1,
         {"am3 p5-idle-obs flags": "IDLE-OBS FLAG: kiq 0, cp 1"}),
        ("P5: the index control: 16 equal REQ counts: INDEX CONTROL FAILED",
         lambda w: [w[PL]["status"]["probe"]["set5"].__setitem__(38 + 2 * i, 130) for i in range(16)]
         + [w[PL]["status"]["probe"]["set5"].__setitem__(39 + 2 * i, 0) for i in range(16)]
         + [w[PL]["status"]["probe"]["cp"][-1].__setitem__("GL2C", 130)], "INDEX CONTROL FAILED$", 0, {}),
    ]
    for name, fn, vpre, rcw, want in worlds:
        rc, rep, lines, _ = run_world(P5, fn)
        bad = [f"{k}: {item(rep, k)}" for k, v in want.items() if not (match(item(rep, k), v) if v else item(rep, k) == "")]
        nostop = "not STOP" not in name or not rep["stops"]
        g = any(x.startswith("am3: the gate for run M failed") for x in lines) == (
            rep["items"].get("gate for run M", {}).get("cls") == "FAILED")
        check(f"world: {name}: {vpre}, exit {rcw}", rc == rcw and match(rep["verdict"], vpre) and not bad and nostop and g,
              f"rc {rc}, {rep['verdict']}; {bad}; stops {rep['stops']}")


def p5_files(dirs, check):
    """Run P5 on files: the 'sre' kind and variant read; a run whose captures stop after p5-probe-idle
    (results.tsv cut there, p5-probe-idle failed by -110 or passed) gives no pass and no crash, its
    absent cases named NOT JUDGED; run P4 and run P5 in one judgement refused."""
    p = os.path.join(dirs["P5"], "tests", "p5-probe-L3.status")
    keep = open(p, encoding="ascii").read()
    c = J.read_case(dirs["P5"], "p5-probe-L3", "PASS", "0")
    check("reader: P5's 'probe cp' lines of kind 'sre' and its 'kiq sre' line read",
          [x["kind"] for x in c["status"]["probe"]["cp"]] == ["sre", "r", "r", "sre", "r", "sre"]
          and c["status"]["kiq"]["variant"] == "sre" and "kind sre " in keep and "\nkiq sre " in keep)
    t = os.path.join(dirs["P5"], "results.tsv")
    rows = open(t).read()
    cut = rows.split("p5-probe-L3\t", 1)[0]
    gone = J.RUN_P5[J.RUN_P5.index("p5-probe-L3"):]
    for what, new in (("p5-probe-idle passed", cut),
                      ("p5-probe-idle failed (exit 31)", cut.replace("p5-probe-idle\tgfx-ok\tPASS\t0",
                                                                    "p5-probe-idle\tgfx-ok\tFAIL\t31"))):
        open(t, "w", newline="").write(new)
        lines = []
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                cs = J.load([dirs["P5"]])
            rc, rep = J.judge(cs, out=lines.append)
            it = item(rep, "am4 run P5 cases")
            check(f"files: run P5 stopped after p5-probe-idle ({what}): no pass, exit 1, the absent cases NOT JUDGED",
                  rc == 1 and "PASSED" not in item(rep, "gate for run M") and not rep["verdict"].startswith("GATE PASSED")
                  and it.startswith("NOT JUDGED: absent: " + ", ".join(gone))
                  and item(rep, "5.1 p5-probe-L3").startswith("NOT JUDGED: p5-probe-L3 absent")
                  and item(rep, "am3 index control").startswith("NOT GIVEN"),
                  f"{rc} {rep['verdict']}; {it}; {item(rep, '5.1 p5-probe-L3')}")
        except Exception as e:      # noqa: BLE001  (the control: no crash)
            check(f"files: run P5 stopped after p5-probe-idle ({what}): no crash", False, f"{type(e).__name__}: {e}")
    open(t, "w", newline="").write(rows)
    with contextlib.redirect_stdout(io.StringIO()):
        rc = J.main([dirs["P4"], dirs["P5"]])
    check("reader: run P4 and run P5 in one judgement: exit 3", rc == 3, str(rc))


def p4_files(dirs, check):
    """Amendment 3's shape on files: the `probe cp` lines and R5's set read and refused when malformed;
    the flags line's cp count; the L3 probe refused by a KIQ timeout (exit 31, the status saved)."""
    p = os.path.join(dirs["P4"], "tests", "p4-probe-L3.status")
    keep = open(p, encoding="ascii").read()
    L = keep.splitlines()
    r1 = next(x for x in L if x.startswith("probe cp R1 "))
    r2 = next(x for x in L if x.startswith("probe cp R2 "))
    st = next(x for x in L if x.startswith("probe cp set R5"))
    rb = next(x for x in L if x.startswith("probe rb "))
    for what, new, ok in (("the cp lines and the set read", keep, True),
                          ("a set of 70 words refused", keep.replace(st, st.rsplit(" ", 1)[0]), False),
                          ("a set of 72 words refused", keep.replace(st, st + " 0x00000000"), False),
                          ("R2's cp line before R1's refused", keep.replace(r1 + "\n" + r2, r2 + "\n" + r1), False),
                          ("a cp line of kind 'x' refused", keep.replace(r1, r1.replace("kind r ", "kind x ")), False),
                          ("a read-back after the cp lines refused", keep.replace(st, rb + "\n" + st), False),
                          ("a line after the set refused", keep.replace(st, st + "\n" + r1), False),
                          ("a cp line without its left field refused", keep.replace(r1, r1.replace(" left 0", "")), False)):
        open(p, "w", newline="\n").write(new)
        try:
            c = J.read_case(dirs["P4"], "p4-probe-L3", "PASS", "0")
            pr = c["status"]["probe"]
            check(f"reader: {what}", ok and [x["name"] for x in pr["cp"]] == [n for n, _ in CP_KINDS]
                  and J.set_req(pr["set5"]) == REQ16 and pr["cp"][3]["kind"] == "sr" and pr["cp"][5]["ns"] == CP_NS[5]
                  and c["status"]["flags"]["cp"] == 0 and c["status"]["kiq"]["variant"] == "sr", str(pr["cp"][:1]))
        except J.InputError as e:
            check(f"reader: {what}", not ok, str(e))
    open(p, "w", newline="\n").write(keep)
    # the L3 probe refused by a KIQ timeout at R3, on files: exit 31, the status saved, the kernel line
    t = os.path.join(dirs["P4"], "results.tsv")
    rows = open(t).read()
    open(t, "w", newline="").write(rows.replace("p4-probe-L3\tgfx-ok\tPASS\t0", "p4-probe-L3\tgfx-ok\tFAIL\t31"))
    q = os.path.join(dirs["P4"], "tests", "p4-probe-L3")
    dm = open(q + ".dmesg").read()
    r3 = next(x for x in L if x.startswith("probe cp R3 "))
    cut = [x for x in L if not x.startswith(("probe rb ", "probe cp R4", "probe cp R5", "probe cp set"))]
    new = "\n".join(cut).replace(r3, r3.replace("rc 0 ns 64000 left 0", "rc -110 ns 5000213 left 71")).replace(
        "probe ret 0 ", "probe ret -110 ") + "\n"
    open(p, "w", newline="\n").write(new)
    open(q + ".dmesg", "w", newline="\n").write(KL + "clock policy: kiq -110\n")
    lines = []
    with contextlib.redirect_stdout(io.StringIO()):
        cs = J.load([dirs["P4"]])
    rc, rep = J.judge(cs, out=lines.append)
    check("files: p4-probe-L3 refused by a KIQ timeout at R3 (exit 31): KIQ BLOCKED, not STOP, exit 1, the am3 gate line",
          rc == 1 and rep["verdict"] == "KIQ BLOCKED" and not rep["stops"] and "rc -110 (ETIMEDOUT), 5000213 ns"
          in item(rep, "am3 KIQ BLOCKED") and any(x.startswith("am3: the gate for run M failed") for x in lines),
          f"{rc} {rep['verdict']} {rep['stops']}")
    open(t, "w", newline="").write(rows)
    open(p, "w", newline="\n").write(keep)
    open(q + ".dmesg", "w", newline="\n").write(dm)
    with contextlib.redirect_stdout(io.StringIO()):
        rc = J.main([dirs["P3"], dirs["P4"]])
    check("reader: run P3 and run P4 in one judgement: exit 3", rc == 3, str(rc))


# ---------------------------------------------------------------- run P6 (am5 4)
# The GFX ring's IBs (0004 after amendment 5): the probe's six IBs entry gs, R1 gr, R2 gr, R3 gs, R4 gr,
# R5 gs, each with cp_s cp_e (CP ticks); invented times: about 41 us at idle (P2's entry IB took 41-42
# us), up to a dispatch (about 135 ms) under L3; S7's span about 2632 ticks (S7's median).
P6_KINDS = (("entry", "gs"), ("R1", "gr"), ("R2", "gr"), ("R3", "gs"), ("R4", "gr"), ("R5", "gs"))
P6_NS_IDLE = (41_000, 39_000, 40_000, 42_000, 39_500, 41_500)
P6_NS_L3 = (135_000_000, 61_000, 120_000_000, 58_000, 133_000_000, 62_000)
P6_CP = ((1_000_000, 2632), (3_000_000, 2400), (5_000_000, 2410), (5_100_000, 2640), (7_100_000, 2405),
         (7_200_000, 2650))     # (cp_s, cp_e - cp_s): 20 ms sleeps (2 000 000 ticks) before R1, R2 and R4
# p6-probe-L3's dispatch windows [c0, c1] (CP ticks): one before the probe, one between the entry's cp_e and
# R3's cp_s, one between R3's cp_e and R5's cp_s, one after
P6_WIN = ((100_000, 900_000), (2_000_000, 4_000_000), (5_500_000, 7_000_000), (7_500_000, 9_000_000))
SPAN_OBS = 2632
FAKE_TS = 0x0000800000100000    # pc_sample.c FAKE_RES_VA: the dump's ts (cp_s), cp_e at + 8, value v at + 16 + 8v
SLOT = 0x0000000102340000 + 5 * 194 * 4     # an invented GTT address of 0004's period slot (slot 5 of 194 dwords)
GX_IDLE = ("gs", 6, 0, 39_000, 42_000, 0)
GX_L3 = ("gs", 6, 0, 58_000, 135_000_000, 0)
SQ_EV_H = (0x3, 0x4, 0x40, 0x3C, 0x3D, 0x3B, 0x44, 0x38)    # BUSY_CYCLES .. INSTS_EXP (navi10_enum.h, by hand)
GL2C_EV_H = (0x2, 0x3, 0x22, 0x23)                          # BUSY REQ HIT MISS


def dump_words():
    t = open(os.path.join(HERE, "pc_sample_se2_gl2c16.dump"), encoding="ascii").read().split()
    return [int(x, 16) for x in t[3:]]


def hand_template(base=SLOT):
    """The `gfx ib` template as amendment 5 1.1 states it, written here by hand: pc_sample's sample IB's
    569 words with its COPY_DATA destinations moved from pc_sample's fake ts to the slot; step 1b's reads
    (registers as byte addresses of gc_10_1_0_offset.h, pc_words_test.py's table: CP_PERFMON_CNTL 0x36020,
    GRBM_PERFCOUNTER0_SELECT 0x36100, SQ_PERFCOUNTER2/5/7_SELECT 0x36708 / 0x36714 / 0x3671C,
    GL2C_PERFCOUNTER1_SELECT 0x36E08, GRBM_GFX_INDEX 0x30800); five NOPs 0xFFFF1000."""
    w = dump_words()[:569]
    i = 0
    while i < len(w):
        if (w[i] >> 8) & 0xFF == 0x40:
            a = (w[i + 4] | w[i + 5] << 32) - FAKE_TS + base
            w[i + 4], w[i + 5] = a & 0xFFFFFFFF, a >> 32
        i += 2 + ((w[i] >> 16) & 0x3FFF)

    def u(v):
        return [0xC0017900, (0x30800 - 0x30000) >> 2, v]

    def r(reg, dw):
        a = base + 4 * dw
        return [0xC0044000, 0x00100500, reg >> 2, 0, a & 0xFFFFFFFF, a >> 32]
    rd = r(0x36020, 168) + u(0x20000000) + r(0x36100, 169)
    for se in range(2):
        rd += u(0x20000000 | se << 16) + r(0x36708, 170 + 3 * se) + r(0x36714, 171 + 3 * se) + r(0x3671C, 172 + 3 * se)
    for i in range(16):
        rd += u(0x20000000 | i) + r(0x36E08, 176 + i)
    rd += r(0x30800, 192) + u(0xE0000000)
    assert len(rd) == 210
    return w + rd + [0xFFFF1000] * 5


def p6_subs(R, ns):
    entry = {b: R[b][0] // 2 for b in R}
    return [(nm, k, 0, n, 0, entry if nm == "entry" else {b: R[b][int(nm[1]) - 1] for b in R}, cs, cs + sp)
            for (nm, k), n, (cs, sp) in zip(P6_KINDS, ns, P6_CP)]


def p6_probe(R_cp, ns, req=REQ16):
    return probe_lines(CPU_P4, cp=p6_subs(R_cp, ns), set5=make_set({b: R_cp[b][4] for b in R_cp}, req))


def s7_pcs(path, n=40, valu=(1000, 1000), req=(40, 40), flags=3, n_gl2c=16):
    """A PCS1 file of S7's full sampler (pc_sample.c's header): GRBM, 2 SEs x 8 SQ, n_gl2c x 4 GL2C, the
    descriptors' GRBM_GFX_INDEX words SA broadcast | SE << 16 | instance. valu: the per-sample step of
    INSTS_VALU on SE 0 and SE 1; req: of REQ on instance 0 and the others; every other counter + 7."""
    desc = [(0, 0x0, 0x20000000, 0x34100), (0, 0x2, 0x20000000, 0x3410C)]
    for se in range(2):
        desc += [(1, e, 0x20000000 | se << 16, 0x34700 + 8 * k) for k, e in enumerate(SQ_EV_H)]
    for i in range(n_gl2c):
        desc += [(2, e, 0x20000000 | i, 0x34E00 + 8 * k) for k, e in enumerate(GL2C_EV_H)]
    nv = len(desc)

    def step(blk, sel, idx):
        if (blk, sel) == (1, 0x40):
            return valu[(idx >> 16) & 0xFF]
        if (blk, sel) == (2, 0x3):
            return req[0 if idx & 0xFF == 0 else 1]
        return 7
    with open(path, "wb") as f:
        f.write(struct.pack("<12I6Q", cj.PCS_MAGIC, 1, flags, 10000, 2, n_gl2c, nv, n, 100000, 40 + 8 * nv, 0, 1,
                            0, 0, 0, 0, 0, 0))
        for d in desc:
            f.write(struct.pack("<4I", *d))
        for k in range(n):
            cp = 50_000_000 + 1_000_000 * k
            vals = [500 + j + k * step(b, s, x) for j, (b, s, x, _) in enumerate(desc)]
            f.write(struct.pack("<2I4Q", k, 0, 10 * cp, 10 * cp + 5000, cp, cp + 2632) + struct.pack(f"<{nv}Q", *vals))


def build_p6(root):
    d = os.path.join(root, "P6")
    os.makedirs(os.path.join(d, "tests"))
    with open(os.path.join(d, "results.tsv"), "w", newline="") as f:
        f.writelines(f"{n}\tgfx-ok\tPASS\t0\t1.0\t\t\tcmd\n" for n in J.RUN_P6)
    tpl = hand_template()
    E = 900_000_000_000
    for n in J.RUN_P6:
        f = {"dmesg": SET9 if "-set-" in n else ""}
        E += 20_000_000_000
        start = E + 500_000_000
        first = n == "p6-fixed-first"
        st = lambda *a, gx=GX_L3, **k: status_text(*a, ib="none" if first else (0, IB_NS), gfx="none" if first else gx,
                                                    gib="none" if first else tpl, **k)
        if n == "p6-safe":
            f["boot"] = BOOT
        if n in J.FIXED:
            f["status"] = st([])
        elif "gfxoff" in n:
            f["gfxoff"] = b"\0\0\0\0"
        elif n in J.S7_CASES:
            s7_pcs(os.path.join(d, "tests", n + ".pcs"))
        elif n == "p6-probe-idle":
            f["status"] = st([], gx=GX_IDLE, probe=p6_probe(IDLE_CP, P6_NS_IDLE, [0] * 16))
        elif n == "p6-probe-L3":
            f["status"] = st([], probe=p6_probe(LATCHED, P6_NS_L3))
            CS.write_pms(os.path.join(d, "tests", n + ".pms"), 2, 5,
                         [(cj.K_LOAD, 1000, k, 10 * c0, 10 * c1, struct.pack("<2Q", c0, c1)) for k, (c0, c1) in enumerate(P6_WIN)])
        elif n == "p6-idle-obs":
            S, ex = session(E, 1000, [])
            for x in S:
                x["cp_s"] = x["t0"] // 10
                x["cp_e"] = x["cp_s"] + SPAN_OBS
            f.update(status=st(S, entry=E, exit_=ex, gx=("gs", len(S), 0, 38_000, 45_000, 0),
                               probe=p6_probe(LATCHED, P6_NS_L3)),
                     samples=samples_text(S, IDX_RAW, cp=True), start=f"{start}\n", fd0=FD, fd1=FD)
        write_case(d, n, f)
    return d


def p6_worlds(P6, P5, base6m, check, judge):
    """Run P6 (am5 4): a pass with run M deferred; S7 CONTROL failing (a STOP outranking every CP verdict) or
    not judged; LOAD BETWEEN as p6-probe-L3's precondition (never CP CANNOT SAMPLE); CP CANNOT SAMPLE only
    with the S7 control passed and SQ / GL2C judged in p6-probe-L3 only; SUBMISSION FAULT for each cost
    limit and failure, at and past each bound; the idle control (SQ judged, GL2C reported); the index
    control; the idle-obs flags; the IB word check and its control; the kernel-log rules; the shape."""
    PL, PI, IO, A, B = "p6-probe-L3", "p6-probe-idle", "p6-idle-obs", "p6-s7-L3a", "p6-s7-L3b"
    KG = KL + "clock policy: gfx"

    def run_world(base, fn, recheck=True):
        w = copy.deepcopy(base)
        fn(w)
        if recheck:
            J.ib_checks(w)
            J.kiq_checks(w)
            J.cp_checks(w)
            J.gfx_checks(w)
        return judge(w) + (w,)
    rc, rep, lines, _ = run_world(P6, lambda w: None, False)
    check("run P6 alone: GATE PASSED (run M deferred to amendment 6), exit 0, every item as required",
          rc == 0 and rep["verdict"] == "GATE PASSED (run M deferred to amendment 6; step 1 not finished)"
          and item(rep, "gate for run M").startswith("PASSED: CP SAMPLES, LOAD BETWEEN, the S7, index and idle controls PASS, "
                                                     "no gfx, cp or wait flag in p6-idle-obs")
          and match(item(rep, f"am5 S7 CONTROL {A}"), "PASS$") and match(item(rep, f"am5 S7 CONTROL {B}"), "PASS$")
          and item(rep, "am5 LOAD BETWEEN").startswith("MET: 4 dispatch windows; between the entry's cp_e 1002632 and "
                                                       "R3's cp_s 5100000: 1; between R3's cp_e 5102640 and R5's cp_s 7200000: 1")
          and item(rep, "am5 CP SAMPLES").startswith("CP SAMPLES: SQ LATCHED, GL2C LATCHED under L3; GRBM LATCHED / LATCHED; "
                                                     "every IB of both probes rc 0, left 0, S7's span 2400-2650 CP ticks")
          and match(item(rep, "am5 idle control"), "PASS$") and match(item(rep, "am5 index control"), "PASS$")
          and item(rep, f"am5 {IO} flags") == "PASS: gfx 0, cp 0, wait 0" and item(rep, "am5 SUBMISSION FAULT") == ""
          and item(rep, "5.1 p6-probe-idle").startswith("GRBM LATCHED: SQ NOT STARTED, GL2C NOT STARTED reported, not used")
          and item(rep, "5.1 p6-probe-L3").startswith("GRBM LATCHED, SQ LATCHED, GL2C LATCHED: the CP's words")
          and item(rep, "am5 run P6 cases") == "" and not rep["stops"] and all(not c["fails"] for c in P6.values())
          and any(x.startswith("am5 4: run M does not follow in this batch") for x in lines)
          and not any(x.startswith(("am3", "H-cp")) for x in lines),
          f"{rc} {rep['verdict']}; " + "; ".join(f"{k}: {v['cls']}" for k, v in rep["items"].items()))
    check("run P6: reported, never judged: the IBs with their spans, the L3 latencies, the CPU's words, GL2C at idle, "
          "the gfx line, the uptime and boot id",
          any(x.startswith("reported: p6-probe-L3: GFX-ring IBs: entry gs rc 0 135000000 ns span 2632 left 0, R1 gr rc 0 "
                           "61000 ns span 2400") for x in lines)
          and "reported: p6-probe-L3: L3 latencies (reported, judged only against 1000000000 ns): min 58000, median "
              "60031000, max 135000000 ns over 6 IBs" in lines
          and any(x.startswith("reported: p6-probe-L3: the CPU's MMIO words (never judged): GRBM LATCHED") for x in lines)
          and "reported: p6-probe-idle: GL2C at idle (reported, not judged, am5 4): d23 0, d45 0 (the CP's words)" in lines
          and any(x.startswith("reported: p6-probe-L3: ib 0, 412345 ns; gfx gs: 6 IBs, 0 failed") for x in lines)
          and any(x.startswith("reported: p6-idle-obs: t_seq (submit to signal) count") and "wait 0; S7's span 2632-2632"
                  in x for x in lines)
          and "reported: p6-safe: uptime 391.27 s, boot_id 6c1f5a3e-0d7b-4e43-9a1c-2f7d8e9b0a11" in lines,
          "\n".join(x for x in lines if x.startswith("reported: p6-")))
    check("run P6: the reader: six IB lines gs / gr with cp_s cp_e, the gfx and gfx ib lines, the flags with gfx cp "
          "wait, the samples' cp_s cp_e, the S7 PCS1 first / last values, the .pms windows",
          [(x["name"], x["kind"]) for x in P6[PL]["status"]["probe"]["cp"]] == list(P6_KINDS)
          and [(x["cp_s"], x["cp_e"] - x["cp_s"]) for x in P6[PL]["status"]["probe"]["cp"]] == list(P6_CP)
          and P6[PL]["status"]["gfx"] == dict(zip(("variant", "n", "errors", "ns_min", "ns_max", "last_rc"), GX_L3))
          and P6[PL]["status"]["gfx_ib"]["words"] == hand_template() and P6[PL]["status"]["gfx_ib"]["n"] == 784
          and tuple(P6[IO]["status"]["flags"]) == ("sel", "cntl", "idx", "reset", "stall", "late", "skip", "gfx", "cp", "wait")
          and P6[IO]["samples"][0]["cp_e"] - P6[IO]["samples"][0]["cp_s"] == SPAN_OBS
          and P6[A]["s7"]["valu"] == (504, 504 + 39 * 1000) and P6[A]["s7"]["req"][1] - P6[A]["s7"]["req"][0] == 39 * 40
          and P6[PL]["windows"] == list(P6_WIN) and P6["p6-fixed-first"]["status"]["gfx_ib"] == {"n": None, "words": None},
          f"{P6[A]['s7']}")
    # the IB word check, its control and its neighbours, on the judge's function alone
    ref = J.read_s7_dump()
    t = hand_template()
    cam = list(t)
    cam[8] &= ~4                # row 3's RESET_FILTER_CAM (CP_PERFMON_CNTL = 0x401)
    moved = hand_template(SLOT + 0x10000)
    off = list(t)
    off[45] += 8                # SE 0's INSTS_VALU copy (packet at 29 + 6 x 2) 8 bytes off: none of the 168 words is compared exactly
    reg = list(t)
    reg[569 + 2] = 0xD809       # step 1b's first read from the register after CP_PERFMON_CNTL
    pad = list(t)
    pad[783] = 0xC0001000
    for what, words, want in (("the hand-built template", t, None), ("the template at another slot address", moved, None),
                              ("CONTROL: row 3's RESET_FILTER_CAM bit cleared", cam, "word 8: 0xc0017900, pc_sample's 0xc0017904"),
                              ("one destination 8 bytes off", off, "words 45-46: the destination at +"),
                              ("step 1b's first read off its register", reg, "word 571 (step 1b's read word 2): 0x0000d809, rebuilt 0x0000d808"),
                              ("a padding word not ring->funcs->nop", pad, "word 783 (the padding)"),
                              ("776 words (gr's length)", t[:776], "776 words, 784 expected")):
        got = J.ib_word_check(words, ref)
        check(f"IB word check: {what}: " + ("passes" if want is None else "fails on that word"),
              got is None if want is None else bool(got) and got.startswith(want), str(got))
    check("IB word check: the reference is pc_sample's 569 words with 168 address dwords (84 COPY_DATA)",
          len(ref) == 569 and len(J.copy_dst_dwords(ref)) == 168 and J.p6_reads(SLOT) == t[569:779])
    # (name, mutation, verdict, rc, {item: class prefix or "" for absent})
    worlds = [
        # ---- S7 CONTROL
        ("S7 CONTROL: p6-s7-L3a's SE 0 VALU flat: a STOP, every CP verdict NOT JUDGED",
         set_field(A, ("s7", "valu"), (900, 900)), "STOP: S7 CONTROL FAILED in p6-s7-L3a", 1,
         {f"am5 S7 CONTROL {A}": "FAILED: p6-s7-L3a: SE 0 INSTS_VALU 900 -> 900", "am5 CP SAMPLES": "NOT JUDGED: S7 CONTROL FAILED"}),
        ("S7 CONTROL: p6-s7-L3b's GL2C instance 0 REQ flat: a STOP (0004 left damage)",
         set_field(B, ("s7", "req"), (77, 77)), "STOP: S7 CONTROL FAILED in p6-s7-L3b", 1,
         {f"am5 S7 CONTROL {B}": "FAILED", f"am5 S7 CONTROL {A}": "PASS", "am5 CP SAMPLES": "NOT JUDGED"}),
        ("S7 CONTROL: p6-s7-L3a failed with SQ NOT STARTED under L3: the STOP leads, no CP CANNOT SAMPLE",
         mods(set_field(A, ("s7", "valu"), (900, 900)), p4R("SQ", [0] * 5, PL)), "STOP: S7 CONTROL FAILED in p6-s7-L3a; NOT JUDGED", 1,
         {"5.1 p6-probe-L3": "REPORTED, NOT JUDGED: GRBM LATCHED, SQ NOT STARTED, GL2C LATCHED (S7 CONTROL not passed)"}),
        ("S7 CONTROL: p6-s7-L3a failed with a sentinel left: no SUBMISSION FAULT named (NOT JUDGED, reported)",
         mods(set_field(A, ("s7", "valu"), (900, 900)), p4cp(PL, "R2", left=3)), "STOP: S7 CONTROL FAILED in p6-s7-L3a; NOT JUDGED", 1,
         {"am5 SUBMISSION FAULT": "NOT JUDGED: S7 CONTROL not passed; reported: p6-probe-L3 R2 (gr): 3 dword(s) left"}),
        ("S7 CONTROL: p6-s7-L3b absent (the run stopped): FAILED, a STOP, no pass",
         lambda w: w.pop(B), "STOP: S7 CONTROL FAILED in p6-s7-L3b", 1,
         {f"am5 S7 CONTROL {B}": "FAILED: p6-s7-L3b absent", "am5 run P6 cases": "NOT JUDGED: absent: p6-s7-L3b",
          "am5 CP SAMPLES": "NOT JUDGED: S7 CONTROL FAILED"}),
        ("S7 CONTROL: p6-s7-L3a failed (exit 22, pc_sample's 2): FAILED, a STOP",
         lambda w: w[A].update(passed=False, st="FAIL", exit="22"), "STOP: S7 CONTROL FAILED in p6-s7-L3a", 1,
         {f"am5 S7 CONTROL {A}": "FAILED: p6-s7-L3a FAIL exit 22", "am5 CP SAMPLES": "NOT JUDGED: S7 CONTROL FAILED"}),
        ("S7 CONTROL: p6-s7-L3a's file from the GRBM-only sampler: FAILED, a STOP",
         set_field(A, ("s7", "flags"), 2), "STOP: S7 CONTROL FAILED in p6-s7-L3a", 1,
         {f"am5 S7 CONTROL {A}": "FAILED: p6-s7-L3a: the PCS1 file is not"}),
        ("S7 CONTROL: p6-s7-L3a with one sample: FAILED, a STOP", set_field(A, ("s7", "n"), 1),
         "STOP: S7 CONTROL FAILED in p6-s7-L3a", 1, {f"am5 S7 CONTROL {A}": "FAILED: p6-s7-L3a: 1 sample(s)"}),
        ("S7 CONTROL: a GPU reset line in p6-s7-L3b's kernel log: STOP", set_field(B, ("dmesg",), ["amdgpu: GPU reset begin"]),
         "STOP: the kernel log of p6-s7-L3b", 1, {f"am5 S7 CONTROL {B}": "NOT JUDGED: p6-s7-L3b: the kernel log"}),
        # ---- LOAD BETWEEN
        ("LOAD BETWEEN: no window between the entry and R3: p6-probe-L3 NOT JUDGED (LOAD NOT BETWEEN)",
         set_field(PL, ("windows",), [P6_WIN[0], P6_WIN[2], P6_WIN[3]]), "NOT JUDGED", 1,
         {"am5 LOAD BETWEEN": "LOAD NOT BETWEEN", "5.1 p6-probe-L3": "REPORTED, NOT JUDGED: GRBM LATCHED, SQ LATCHED, GL2C "
          "LATCHED (LOAD NOT BETWEEN)", "am5 index control": "NOT JUDGED", "gate for run M": "NOT JUDGED: p6-probe-L3 (LOAD NOT BETWEEN)"}),
        ("LOAD BETWEEN: no window between R3 and R5: LOAD NOT BETWEEN",
         set_field(PL, ("windows",), [P6_WIN[1]]), "NOT JUDGED", 1, {"am5 LOAD BETWEEN": "LOAD NOT BETWEEN"}),
        ("LOAD BETWEEN: SQ NOT STARTED with the load not between: NOT JUDGED, never CP CANNOT SAMPLE",
         mods(set_field(PL, ("windows",), [P6_WIN[0]]), p4R("SQ", [0] * 5, PL)), "NOT JUDGED", 1,
         {"am5 LOAD BETWEEN": "LOAD NOT BETWEEN", "am5 CP SAMPLES": "NOT JUDGED"}),
        ("LOAD BETWEEN: a window from the entry's cp_e exactly to R3's cp_s exactly: MET",
         set_field(PL, ("windows",), [(1_002_632, 5_100_000), P6_WIN[2]]), "GATE PASSED", 0, {"am5 LOAD BETWEEN": "MET"}),
        ("LOAD BETWEEN: a window ending one tick after R3's cp_s: not between", set_field(PL, ("windows",),
         [(1_002_632, 5_100_001), P6_WIN[2]]), "NOT JUDGED", 1, {"am5 LOAD BETWEEN": "LOAD NOT BETWEEN"}),
        # ---- CP CANNOT SAMPLE, the classes
        ("SQ NOT STARTED under L3 on the CP's words: CP CANNOT SAMPLE", p4R("SQ", [0] * 5, PL), "CP CANNOT SAMPLE$", 0,
         {"am5 CP SAMPLES": "NOT GIVEN: p6-probe-L3 SQ NOT STARTED"}),
        ("GL2C STUCK under L3: CP CANNOT SAMPLE", p4R("GL2C", [5] * 5, PL), "CP CANNOT SAMPLE$", 0, {}),
        ("GRBM STUCK in the idle probe: CP CANNOT SAMPLE (GRBM judged in both)", p4R("GRBM", [9] * 5, PI), "CP CANNOT SAMPLE$", 0, {}),
        ("GRBM LIVE in the idle probe: GATE PASSED", p4R("GRBM", [1000, 2000, 3000, 4000, 5000], PI), "GATE PASSED", 0, {}),
        ("GL2C moving at idle (d23 5, d45 3): reported, not judged, GATE PASSED", p4R("GL2C", [0, 0, 5, 5, 8], PI),
         "GATE PASSED", 0, {"am5 idle control": "PASS: p6-probe-idle: SQ d23 = d45 = 0 (the CP's words); GL2C d23 5, d45 3"}),
        ("SQ d23 5 at idle: IDLE INCREMENT", p4R("SQ", [0, 0, 5, 5, 5], PI), "IDLE INCREMENT$", 0,
         {"am5 idle control": "IDLE INCREMENT: p6-probe-idle SQ: d23 5, d45 0"}),
        ("SQ d45 5 at idle alone (d23 0): IDLE INCREMENT", p4R("SQ", [0, 0, 0, 0, 5], PI), "IDLE INCREMENT$", 0,
         {"am5 idle control": "IDLE INCREMENT: p6-probe-idle SQ: d23 0, d45 5"}),
        ("a late latch under L3 (d23 0, d34 > 0): PROBE UNCLASSIFIED", p4R("SQ", [100, 100, 100, 700, 1300], PL),
         "PROBE UNCLASSIFIED$", 0, {}),
        ("SQ moving on the CPU's words only: never judged, GATE PASSED", p4R("SQ", [0, 0, 5, 5, 9], PI, cpu=True),
         "GATE PASSED", 0, {}),
        # ---- SUBMISSION FAULT and the cost limits
        ("S7's span 4000 ticks in R3 (at the limit): GATE PASSED", p4cp(PL, "R3", cp_e=5_104_000), "GATE PASSED", 0, {}),
        ("S7's span 4001 ticks in R3: SUBMISSION FAULT", p4cp(PL, "R3", cp_e=5_104_001), "SUBMISSION FAULT$", 0,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-probe-L3 R3 (gs): S7's span 4001 CP ticks > 4000",
          "5.1 p6-probe-L3": "REPORTED, NOT JUDGED", "am5 CP SAMPLES": "NOT GIVEN: SUBMISSION FAULT"}),
        ("S7's span 4001 ticks in the idle probe's R4 (gr): SUBMISSION FAULT", p4cp(PI, "R4", cp_e=7_104_001),
         "SUBMISSION FAULT$", 0, {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-probe-idle R4 (gr): S7's span 4001"}),
        ("cp_e before cp_s: SUBMISSION FAULT", p4cp(PL, "entry", cp_e=999_999), "SUBMISSION FAULT$", 0,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-probe-L3 entry (gs): cp_s 1000000 not before cp_e 999999"}),
        ("an idle IB of exactly 1 ms: GATE PASSED", p4cp(PI, "R2", ns=1_000_000), "GATE PASSED", 0, {}),
        ("an idle IB of 1 ms + 1 ns: SUBMISSION FAULT", p4cp(PI, "R2", ns=1_000_001), "SUBMISSION FAULT$", 0,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-probe-idle R2 (gr): submit to signal 1000001 ns > 1000000 ns at idle"}),
        ("an L3 IB of 900 ms: reported, GATE PASSED", p4cp(PL, "R4", ns=900_000_000), "GATE PASSED", 0, {}),
        ("an L3 IB of 1000 ms + 1 ns: SUBMISSION FAULT", p4cp(PL, "R4", ns=1_000_000_001), "SUBMISSION FAULT$", 0,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-probe-L3 R4 (gr): submit to signal 1000000001 ns > 1000000000 ns"}),
        ("a sentinel left (left 3) in R2 under L3: SUBMISSION FAULT", p4cp(PL, "R2", left=3), "SUBMISSION FAULT$", 0,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-probe-L3 R2 (gr): 3 dword(s) left at the sentinel"}),
        ("'clock policy: gfx -110' in p6-probe-L3: SUBMISSION FAULT, not STOP",
         set_field(PL, ("dmesg",), [KG + " -110"]), "SUBMISSION FAULT$", 0,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-probe-L3: 1 'clock policy: gfx -110' line(s)"}),
        ("the L3 probe refused by -110 at R3 with its kernel line: SUBMISSION FAULT, not STOP, no classes",
         mods(p4refuse(PL, "R3", -110, 1_000_000_400, left=193), set_field(PL, ("dmesg",), [KG + " -110"])), "SUBMISSION FAULT$", 1,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-probe-L3 R3 (gs): rc -110 (ETIMEDOUT)", "5.1 p6-probe-L3": "NO CLASSES"}),
        ("'clock policy: gfx -110' in p6-probe-idle: STOP", set_field(PI, ("dmesg",), [KG + " -110"]),
         "STOP: the kernel log of p6-probe-idle", 1, {}),
        ("'clock policy: gfx -5' in p6-probe-L3: STOP", set_field(PL, ("dmesg",), [KG + " -5"]), "STOP: the kernel log of p6-probe-L3", 1, {}),
        ("'clock policy: gfx -22 (<reason>)' (the template check refused) in p6-probe-idle: STOP",
         set_field(PI, ("dmesg",), [KG + " -22 (GRBM_GFX_INDEX not left at broadcast)"]), "STOP: the kernel log of p6-probe-idle", 1, {}),
        ("the bare 'clock policy: gfx' flag line in p6-idle-obs: STOP", set_field(IO, ("dmesg",), [KG]),
         "STOP: the kernel log of p6-idle-obs", 1, {}),
        ("'clock policy: ib -110' in p6-probe-L3: STOP", set_field(PL, ("dmesg",), [KL + "clock policy: ib -110"]),
         "STOP: the kernel log of p6-probe-L3", 1, {}),
        ("amdgpu's ring timeout in p6-probe-L3: STOP", set_field(PL, ("dmesg",), ["amdgpu: ring gfx_0.0.0 timeout"]),
         "STOP: the kernel log of p6-probe-L3", 1, {}),
        # ---- p6-idle-obs
        ("a wait flag in p6-idle-obs with its 'clock policy: wait' line: IDLE-OBS FLAG (5.3 NOT JUDGED)",
         mods(set_field(IO, ("status", "flags", "wait"), 1), set_field(IO, ("dmesg",), [KL + "clock policy: wait"])),
         "IDLE-OBS FLAG$", 1, {f"am5 {IO} flags": "IDLE-OBS FLAG: gfx 0, cp 0, wait 1", "5.3 GFXOFF": "NOT JUDGED"}),
        ("a gfx flag in p6-idle-obs: IDLE-OBS FLAG", set_field(IO, ("status", "flags", "gfx"), 2), "IDLE-OBS FLAG$", 1,
         {f"am5 {IO} flags": "IDLE-OBS FLAG: gfx 2, cp 0, wait 0"}),
        ("a cp flag in p6-idle-obs: IDLE-OBS FLAG", set_field(IO, ("status", "flags", "cp"), 1), "IDLE-OBS FLAG$", 1, {}),
        ("an idle-obs sample's span 4001 ticks: SUBMISSION FAULT",
         lambda w: w[IO]["samples"][7].update(cp_e=w[IO]["samples"][7]["cp_s"] + 4001), "SUBMISSION FAULT$", 0,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-idle-obs seq 8: S7's span 4001 CP ticks > 4000"}),
        ("an idle-obs sample 1 ms + 1 ns from submit to signal: SUBMISSION FAULT",
         lambda w: w[IO]["samples"][3].update(t_seq=1_000_001), "SUBMISSION FAULT$", 0,
         {"am5 SUBMISSION FAULT": "SUBMISSION FAULT: p6-idle-obs seq 4: submit to signal 1000001 ns"}),
        # ---- the index control, the read-backs, GFXOFF, the entry IB
        ("the index control: 16 equal REQ counts: INDEX CONTROL FAILED",
         lambda w: [w[PL]["status"]["probe"]["set5"].__setitem__(38 + 2 * i, 130) for i in range(16)]
         + [w[PL]["status"]["probe"]["set5"].__setitem__(39 + 2 * i, 0) for i in range(16)]
         + [w[PL]["status"]["probe"]["cp"][-1].__setitem__("GL2C", 130)], "INDEX CONTROL FAILED$", 0, {}),
        ("the index control: REQ increasing in copy order: INDEX CONTROL FAILED",
         lambda w: [w[PL]["status"]["probe"]["set5"].__setitem__(38 + 2 * i, 130 + i) for i in range(16)]
         + [w[PL]["status"]["probe"]["set5"].__setitem__(39 + 2 * i, 0) for i in range(16)]
         + [w[PL]["status"]["probe"]["cp"][-1].__setitem__("GL2C", 130)], "INDEX CONTROL FAILED$", 0, {}),
        ("the index control: R5's set absent: NOT GIVEN, NOT JUDGED", set_field(PL, ("status", "probe", "set5"), None),
         "NOT JUDGED", 1, {"am5 index control": "NOT GIVEN"}),
        ("SQ PERF_SEL read back wrong on SE 1: RB FIELD DIFF", setrb("sq2", 1, 0, 0x1, case=PL), "RB FIELD DIFF$", 0, {}),
        ("amdgpu_gfxoff 1 after: GFXOFF SEEN", set_field("p6-gfxoff-post", ("gfxoff",), 1), "GFXOFF SEEN$", 0, {}),
        ("the L3 probe's entry IB timed out: ENTRY IB FAILED", p2_ib(PL, -110), "ENTRY IB FAILED$", 0, {}),
        # ---- the IB word check and the shape (data checks: the case NOT JUDGED, named)
        ("CONTROL: the template's RESET_FILTER_CAM cleared on row 3 in p6-probe-L3: IB WORDS DIFFER, NOT JUDGED",
         lambda w: w[PL]["status"]["gfx_ib"]["words"].__setitem__(8, 0xC0017900), "NOT JUDGED", 1,
         {"5.1 p6-probe-L3": "NOT JUDGED: p6-probe-L3: IB WORDS DIFFER: word 8: 0xc0017900, pc_sample's 0xc0017904"}),
        ("the template's 0x401 value (word 10) 0x400 in p6-probe-L3: IB WORDS DIFFER, NOT JUDGED",
         lambda w: w[PL]["status"]["gfx_ib"]["words"].__setitem__(10, 0x400), "NOT JUDGED", 1,
         {"5.1 p6-probe-L3": "NOT JUDGED: p6-probe-L3: IB WORDS DIFFER: word 10: 0x00000400, pc_sample's 0x00000401"}),
        ("'gfx ib none' in a passed probe: NOT JUDGED", set_field(PL, ("status", "gfx_ib"), {"n": None, "words": None}),
         "NOT JUDGED", 1, {"5.1 p6-probe-L3": "NOT JUDGED: p6-probe-L3: 'gfx ib none' after a passed entry"}),
        ("R3 sent as 'gr' (no event, no 0x401): NOT JUDGED", p4cp(PL, "R3", kind="gr"), "NOT JUDGED", 1,
         {"5.1 p6-probe-L3": "NOT JUDGED: p6-probe-L3: the probe's IB lines are not probe-gfx's"}),
        ("a 'probe cp' line without cp_s cp_e: NOT JUDGED", p4cp(PL, "R1", cp_s=None, cp_e=None), "NOT JUDGED", 1,
         {"5.1 p6-probe-L3": "NOT JUDGED: p6-probe-L3: a 'probe cp' line without cp_s cp_e"}),
        ("the probe's gfx line counting 5 IBs: NOT JUDGED", lambda w: w[PL]["status"]["gfx"].update(n=5), "NOT JUDGED", 1,
         {"5.1 p6-probe-L3": "NOT JUDGED: p6-probe-L3: the 'gfx' line counts 5 IBs"}),
        ("a 'kiq' line in p6-idle-obs: 5.3 NOT JUDGED", set_field(IO, ("status", "kiq"), {"variant": None}), "NOT JUDGED", 1,
         {"5.3 GFXOFF": "NOT JUDGED: p6-idle-obs: a 'kiq' line"}),
        ("P5's flags line (no wait) in p6-idle-obs: 5.3 NOT JUDGED",
         lambda w: w[IO]["status"]["flags"].pop("wait"), "NOT JUDGED", 1,
         {"5.3 GFXOFF": "NOT JUDGED: p6-idle-obs: the flags line does not end with ' gfx <n> cp <n> wait <n>'"}),
    ]
    for name, fn, vpre, rcw, want in worlds:
        rc, rep, lines, _ = run_world(P6, fn)
        bad = [f"{k}: {item(rep, k)}" for k, v in want.items() if not (match(item(rep, k), v) if v else item(rep, k) == "")]
        nostop = "not STOP" not in name or not rep["stops"]
        failed = rep["items"].get("gate for run M", {}).get("cls") == "FAILED"
        g = any(x.startswith("am5: the gate for run M failed") for x in lines) == failed
        h = not any(x.startswith(("am3", "H-cp")) for x in lines)
        check(f"world P6: {name}: {vpre}, exit {rcw}", rc == rcw and match(rep["verdict"], vpre) and not bad and nostop
              and g and h, f"rc {rc}, {rep['verdict']}; {bad}; stops {rep['stops']}")
    # run M given with run P6: deferred, never judged
    rc, rep, lines = judge(copy.deepcopy(base6m))
    check("run P6 + run M: GATE PASSED, run M not judged (deferred to amendment 6), exit 0",
          rc == 0 and rep["verdict"].startswith("GATE PASSED (run M deferred") and not any(k[0] in "JC" for k in rep["items"])
          and "note: run M given with run P6: not judged (deferred to amendment 6, am5 4)" in lines, f"{rc} {rep['verdict']}")
    # the other shape in a P5 world: a gfx line or a gs IB there is not run P5's 0004
    for what, fn in (("a 'gfx' line", lambda w: w["p5-probe-L3"]["status"].update(gfx={"variant": None})),
                     ("a probe IB of kind gs", lambda w: w["p5-probe-L3"]["status"]["probe"]["cp"][0].update(kind="gs"))):
        w = copy.deepcopy(P5)
        fn(w)
        J.kiq_checks(w)
        J.cp_checks(w)
        J.gfx_checks(w)
        rc, rep, _ = judge(w)
        check(f"P5: {what} in p5-probe-L3 (amendment 5's shape): NOT JUDGED, named, exit 1",
              rc == 1 and item(rep, "5.1 p5-probe-L3").startswith("NOT JUDGED: p5-probe-L3: "), item(rep, "5.1 p5-probe-L3"))


def p6_files(dirs, check):
    """Run P6 on files: the readers' refusals of amendment 5's malformed lines; the S7 reader picking SE 0
    and instance 0; a run whose captures stop after p6-probe-idle; run P5 and run P6 in one judgement."""
    d = dirs["P6"]
    for what, case, ext, old, new in (
            ("a 'gfx ib' line one word short of its count", "p6-probe-L3", "status", "\ngfx ib 784 ", "\ngfx ib 785 "),
            ("two 'gfx' lines", "p6-probe-L3", "status", "\ngfx gs ", "\ngfx none\ngfx gs "),
            ("a flags line ' kiq <n> cp <n> wait <n>'", "p6-idle-obs", "status", " gfx 0 cp 0 wait 0", " kiq 0 cp 0 wait 0"),
            ("a 'probe cp' line with cp_s but no cp_e", "p6-probe-L3", "status", " cp_s 3000000 cp_e 3002400 ", " cp_s 3000000 "),
            ("a sample line with cp_s alone", "p6-idle-obs", "samples", None, None)):
        p = os.path.join(d, "tests", f"{case}.{ext}")
        keep = open(p, encoding="ascii").read()
        if old is None:
            L = keep.splitlines()
            L[2] = L[2].rsplit(" ", 1)[0]
            txt = "\n".join(L) + "\n"
        else:
            assert old in keep, old
            txt = keep.replace(old, new, 1)
        open(p, "w", newline="\n").write(txt)
        try:
            J.read_case(d, case, "PASS", "0")
            check(f"reader P6: {what} refused", False, "accepted")
        except J.InputError:
            check(f"reader P6: {what} refused", True)
        open(p, "w", newline="\n").write(keep)
    # the S7 reader: SE 0 and instance 0, not SE 1 nor another instance
    p = os.path.join(d, "tests", "p6-s7-L3a.pcs")
    keep = open(p, "rb").read()
    for what, kw, want in (("SE 0 VALU flat, SE 1 moving", {"valu": (0, 1000)}, "FAILED"),
                           ("instance 0 REQ flat, the others moving", {"req": (0, 40)}, "FAILED"),
                           ("SE 1 VALU flat, instance 0 moving", {"valu": (1000, 0)}, "PASS")):
        s7_pcs(p, **kw)
        cs = J.load([d])
        rc, rep = J.judge(cs, out=lambda x: None)
        check(f"files P6: S7 CONTROL with {what}: {want}", match(item(rep, "am5 S7 CONTROL p6-s7-L3a"), want + "$")
              and (want == "PASS" or rep["verdict"].startswith("STOP: S7 CONTROL FAILED in p6-s7-L3a")),
              f"{item(rep, 'am5 S7 CONTROL p6-s7-L3a')}; {rep['verdict']}")
    s7_pcs(p, n=3, valu=(5, 5))
    with open(p, "r+b") as f:       # sample 2's SE 0 VALU (descriptor 4) below sample 1's: read_pcs's data check
        f.seek(cj.PCS_HDR + cj.PCS_DESC * 82 + 2 * (40 + 8 * 82) + 40 + 8 * 4)
        f.write(struct.pack("<Q", 0))
    cs = J.load([d])
    rc, rep = J.judge(cs, out=lambda x: None)
    check("files P6: a counter decreasing in p6-s7-L3a's PCS1: S7 CONTROL FAILED (no data), a STOP",
          item(rep, "am5 S7 CONTROL p6-s7-L3a").startswith("FAILED: p6-s7-L3a: counters: ") and rc == 1
          and rep["verdict"].startswith("STOP: S7 CONTROL FAILED in p6-s7-L3a"), item(rep, "am5 S7 CONTROL p6-s7-L3a"))
    open(p, "wb").write(keep)
    # a .pms dispatch with c0 >= c1: LOAD BETWEEN NOT JUDGED
    q = os.path.join(d, "tests", "p6-probe-L3.pms")
    keepq = open(q, "rb").read()
    CS.write_pms(q, 2, 5, [(cj.K_LOAD, 1000, k, 10, 20, struct.pack("<2Q", c1, c0)) for k, (c0, c1) in enumerate(P6_WIN)])
    cs = J.load([d])
    rc, rep = J.judge(cs, out=lambda x: None)
    check("files P6: dispatch windows with c0 >= c1: LOAD BETWEEN NOT JUDGED, no pass, exit 1",
          rc == 1 and item(rep, "am5 LOAD BETWEEN").startswith("NOT JUDGED: p6-probe-L3: LOAD BETWEEN: ")
          and "PASSED" not in item(rep, "gate for run M"), f"{rc} {item(rep, 'am5 LOAD BETWEEN')}")
    open(q, "wb").write(keepq)
    os.rename(q, q + ".x")
    with contextlib.redirect_stdout(io.StringIO()):
        rc = J.main([d])
    check("files P6: a passed p6-probe-L3 without its .pms: exit 3", rc == 3, str(rc))
    os.rename(q + ".x", q)
    # stopped after p6-probe-idle (a GPU WEDGED recorded by the operator)
    t = os.path.join(d, "results.tsv")
    rows = open(t).read()
    open(t, "w", newline="").write(rows.split("p6-probe-L3\t", 1)[0])
    try:
        cs = J.load([d])
        rc, rep = J.judge(cs, out=lambda x: None)
        gone = J.RUN_P6[J.RUN_P6.index("p6-probe-L3"):]
        check("files P6: stopped after p6-probe-idle: no pass, exit 1, the absent cases NOT JUDGED (GPU WEDGED the operator's)",
              rc == 1 and not rep["verdict"].startswith("GATE PASSED")
              and item(rep, "am5 run P6 cases").startswith("NOT JUDGED: absent: " + ", ".join(gone))
              and "GPU WEDGED" in item(rep, "am5 run P6 cases"), f"{rc} {rep['verdict']}; {item(rep, 'am5 run P6 cases')}")
    except Exception as e:      # noqa: BLE001  (the control: no crash)
        check("files P6: stopped after p6-probe-idle: no crash", False, f"{type(e).__name__}: {e}")
    open(t, "w", newline="").write(rows)
    with contextlib.redirect_stdout(io.StringIO()):
        rc = J.main([dirs["P5"], d])
    check("reader: run P5 and run P6 in one judgement: exit 3", rc == 3, str(rc))


def item(rep, k):
    """An item's class with its text, as the judge prints it."""
    i = rep["items"].get(k)
    return "" if i is None else i["cls"] + (f": {i['text']}" if i["text"] else "")


def match(got, want):
    """A prefix; a trailing '$' asks for the whole class (an item's class alone, or the verdict)."""
    if want.endswith("$"):
        return got.split(": ", 1)[0] == want[:-1] or got == want[:-1]
    return got.startswith(want)


def run():
    res = []
    plan = open(J.PLAN, encoding="utf-8").read().splitlines()
    l1 = [ln for ln in plan if ln.startswith("m1-obs-") and "-L1 |" in ln]
    reps_ok = J.J1_REPS == 20 and len(l1) == 2 and all("--reps 20 " in ln for ln in l1)
    J.J1_REPS = REPS                    # the synthetic runs have REPS repetitions (file size)

    def check(name, good, info=""):
        res.append(good)
        print(f"{'ok' if good else 'FAIL'}: {name}" + (f" ({info})" if info and not good else ""))

    def judge(w):
        lines = []
        rc, rep = J.judge(w, out=lines.append)
        return rc, rep, lines

    with tempfile.TemporaryDirectory() as root:
        dirs = build(root)
        P = J.load([dirs["P"]])
        base = J.load([dirs["P"], dirs["M"]])
        P2 = J.load([dirs["P2"]])
        base2 = J.load([dirs["P2"], dirs["M"]])
        P3 = J.load([dirs["P3"]])
        base3 = J.load([dirs["P3"], dirs["M3"]])
        P4 = J.load([dirs["P4"]])
        base4 = J.load([dirs["P4"], dirs["M4"]])
        P5 = J.load([dirs["P5"]])
        P6 = J.load([dirs["P6"]])
        base6m = J.load([dirs["P6"], dirs["M"]])
        # the readers' refusals, on files
        for what, case, ext, text in (("a status line not 0004's", "p1-idle-obs", "status", "mode fixed\nperiods x\n"),
                                      ("a sample line not 0004's", "m1-obs-1000-L2", "samples", "1 2 3 0x00 1 2 3\n"),
                                      ("a probe line not 0004's", "p1-probe-L3", "status", None)):
            p = os.path.join(dirs["P" if case.startswith("p1") else "M"], "tests", f"{case}.{ext}")
            keep = open(p, encoding="ascii").read()
            new = text if text is not None else keep.replace("probe R3 count_lo", "probe R3 count_low")
            open(p, "w", newline="\n").write(new)
            try:
                J.read_case(os.path.dirname(os.path.dirname(p)), case, "PASS", "0")
                check(f"reader: {what} refused", False, "accepted")
            except J.InputError:
                check(f"reader: {what} refused", True)
            open(p, "w", newline="\n").write(keep)
        p = os.path.join(dirs["M"], "tests", "m1-obs-1000-L3.samples")
        os.rename(p, p + ".x")
        with contextlib.redirect_stdout(io.StringIO()):
            rc = J.main([dirs["P"], dirs["M"]])
        check("reader: a passed case's .samples missing: exit 3", rc == 3, str(rc))
        os.rename(p + ".x", p)
        with open(os.path.join(dirs["P"], "results.tsv"), "a") as f:
            f.write("p1-extra\tgfx-ok\tPASS\t0\t1.0\t\t\tcmd\n")
        with contextlib.redirect_stdout(io.StringIO()):
            rc = J.main([dirs["P"]])
        check("reader: a case not in the plan: exit 3", rc == 3, str(rc))
        with contextlib.redirect_stdout(io.StringIO()):
            rc = J.main([dirs["M"], dirs["M"]])
        check("reader: a case in two runs: exit 3", rc == 3, str(rc))
        with contextlib.redirect_stdout(io.StringIO()):
            rc = J.main([dirs["P2"], dirs["P"], dirs["M"]])
        check("reader: run P and run P2 in one judgement: exit 3", rc == 3, str(rc))
        with contextlib.redirect_stdout(io.StringIO()):
            rc = J.main([dirs["P2"], dirs["P3"]])
        check("reader: run P2 and run P3 in one judgement: exit 3", rc == 3, str(rc))
        p2_files(dirs, check, judge)
        p3_files(dirs, check)
        p4_files(dirs, check)
        p5_files(dirs, check)
        p6_files(dirs, check)

    check("reader: the obs status after a probe carries its probe lines", base["p1-idle-obs"]["status"]["probe"] is not None)
    check("reader: run M's status: probe none", base["m1-obs-1000-L1"]["status"]["probe"] is None)
    # ---------------- the base worlds
    rc, rep, lines = judge(copy.deepcopy(P))
    check("run P alone: GATE PASSED, exit 0", rc == 0 and rep["verdict"].startswith("GATE PASSED"), f"{rc} {rep['verdict']}")
    check("run P alone: every block LATCHED", rep["items"]["5.1 p1-probe-L3"]["cls"] == "GRBM LATCHED, SQ LATCHED, GL2C LATCHED",
          rep["items"]["5.1 p1-probe-L3"]["cls"])
    rc, rep, lines = judge(copy.deepcopy(base))
    it = rep["items"]
    check("base: CPU COUNTERS MATCH, exit 0", rc == 0 and rep["verdict"] == "CPU COUNTERS MATCH",
          f"{rc} {rep['verdict']} " + "; ".join(f"{k} {v}" for k, v in it.items() if v["cls"] not in
                                                ("PASS", "FAILS AS REQUIRED"))[:600])
    check("base: every J PASS, every control FAILS AS REQUIRED",
          all(v["cls"] == "PASS" for k, v in it.items() if k[0] == "J")
          and all(it[k]["cls"] == "FAILS AS REQUIRED" for k in ("C1", "C2 1000", "C2 2000", "C3")))
    check("base: 10 J2 judgements, 2 J1, 3 J3, 5 J4", sum(k.startswith("J2") for k in it) == 10 and
          sum(k.startswith("J1") for k in it) == 2 and sum(k.startswith("J3") for k in it) == 3
          and sum(k.startswith("J4") for k in it) == 5, str(sorted(it)))
    check("base: CP_PERFMON_CNTL 0x001 after 0x401 reported RB OUTSIDE (bits 0x400)",
          any("cntl se 0 inst 0 bits 0x00000400" in x for x in rep["rb_outside"]), str(rep["rb_outside"]))
    check("base: J1 reports the leftover before the start", f"before the start {LEFT}" in it["J1 1000"]["text"],
          it["J1 1000"]["text"])
    check("base: LATCHED gives e_skew 0", "e_skew 0 " in it["J2 1000 L1 INSTS_VALU"]["text"] or
          it["J2 1000 L1 INSTS_VALU"]["text"].endswith("e_skew 0)"), it["J2 1000 L1 INSTS_VALU"]["text"])
    check("base: C1's error near 1 - K-d's ratio", "|a/a_ref - 1| = 0.9" in it["C1"]["text"], it["C1"]["text"])
    check("base: the fixed-* cases reported (mode after fixed)",
          sum(x.startswith("reported: ") and "fixed-" in x and x.endswith("mode after fixed") for x in lines) == 4)
    check("base: the cost reported", any(x.startswith("reported: m1-obs-1000-L1: t_seq mean") for x in lines))
    # LIVE: e_skew = 2 t_seq,max / T
    w = copy.deepcopy(base)
    setR("GRBM", [1000, 2000, 3000, 4000, 5000])(w)
    rc, rep, _ = judge(w)
    r, why = J.j2(w, "m1-obs-1000-L1", 1000, "L1", "valu", {"GRBM": "LIVE", "SQ": "LATCHED", "GL2C": "LATCHED"},
                  J.ref_pair(w, 1000, "L1"))
    rs, _ = J.obs_rates(w["m1-obs-1000-L1"], ("valu",))
    want = 2 * TSEQ_MAX / min(x["T"] for x in rs)
    check("probe: GRBM LIVE: classed LIVE, MATCH, e_skew = 2 t_seq,max / T",
          rep["items"]["5.1 p1-probe-L3"]["cls"].startswith("GRBM LIVE") and rep["verdict"] == "CPU COUNTERS MATCH"
          and r is not None and abs(r["e_skew"] - want) < 1e-15 and want > 0, f"{rep['verdict']} {r and r['e_skew']} {want}")
    w = copy.deepcopy(base)
    setR("SQ", [0] * 5)(w)
    rc, rep, lines = judge(w)
    check("gate failed with run M given: run M not judged", not any(k.startswith("J") for k in rep["items"])
          and any("run M given although the gate failed" in x for x in lines))
    for name, fn, vpre, rcw, want in WORLDS:
        if fn is None:                          # run P alone with a STOP
            w = copy.deepcopy(P)
            w["p1-probe-idle"]["dmesg"] = ["amdgpu: GPU reset begin"]
            rc, rep, _ = judge(w)
            check(f"world: {name}: STOP, exit 1", rc == 1 and rep["verdict"].startswith("STOP: the kernel log of p1-probe-idle")
                  and "p1-probe-idle" in rep["verdict"], f"{rc} {rep['verdict']}")
            continue
        w = copy.deepcopy(base)
        fn(w)
        rc, rep, _ = judge(w)
        bad = [f"{k}: {item(rep, k)}" for k, v in want.items() if not match(item(rep, k), v)]
        nostop = "not STOP" not in name or not rep["stops"]
        check(f"world: {name}: {vpre}, exit {rcw}", rc == rcw and match(rep["verdict"], vpre) and not bad and nostop,
              f"rc {rc}, {rep['verdict']}; {bad}; stops {rep['stops']}")
    p2_worlds(P2, base2, check, judge)
    p3_worlds(P3, base3, base2, check, judge)
    p4_worlds(P4, base4, base3, check, judge)
    p5_worlds(P5, P4, check, judge)
    p6_worlds(P6, P5, base6m, check, judge)
    # ---------------- the plan and J1's constant
    check("the plan's cases are the judge's (names and order: P, P2, P3, P4, P5, P6, M)",
          J.plan_cases() == list(J.RUN_P + J.RUN_P2 + J.RUN_P3 + J.RUN_P4 + J.RUN_P5 + J.RUN_P6 + J.RUN_M))
    plan = {ln.split("|", 1)[0].strip(): ln.split("|", 1)[1] for ln in open(J.PLAN, encoding="utf-8").read().splitlines()
            if ln[:3] in ("p1-", "p2-", "p3-", "p4-", "p5-", "p6-")}
    check("each p2-* case is its p1-* case's line, the name changed",
          all(plan[n2] == plan["p1-" + n2[3:]].replace("p1-", "p2-") for n2 in J.RUN_P2))
    boot = (' && cat /proc/uptime /proc/sys/kernel/random/boot_id > "$ARIEL_TESTS_DIR/p3-safe.boot" && cat '
            '"$ARIEL_TESTS_DIR/p3-safe.boot" ')

    def p3_line(n3):
        x = plan["p2-" + n3[3:]].replace("p2-", "p3-").replace(" probe probe p3-", " probe probe-kiq p3-")
        return x if n3 != "p3-safe" else x.replace("/comm |", "/comm" + boot[:-1] + " |")
    check("each p3-* case is its p2-* line, the name changed, the probes 'probe-kiq', p3-safe recording the boot",
          all(plan[n3] == p3_line(n3) for n3 in J.RUN_P3), "; ".join(n for n in J.RUN_P3 if plan[n] != p3_line(n)))
    check("run P3 has no V2 case (no probe-kiq-event, no observe-event: am2 2)",
          not any("-event" in plan[n] for n in J.RUN_P3) and "probe-kiq p3-probe-idle" in plan["p3-probe-idle"]
          and "probe-kiq p3-probe-L3 --" in plan["p3-probe-L3"] and " obs observe p3-idle-obs -- sleep 5" in plan["p3-idle-obs"])
    check("each p4-* case is its p3-* line, the name changed, the probes 'probe-cp' (am3 2)",
          all(plan[n4] == plan["p3-" + n4[3:]].replace("p3-", "p4-").replace(" probe probe-kiq p4-", " probe probe-cp p4-")
              for n4 in J.RUN_P4), "; ".join(n for n in J.RUN_P4 if "p4-" not in plan[n] and "-set-" not in n))
    check("run P4's probes write 'probe-cp', its idle session 'observe', p4-safe records p4-safe.boot",
          "probe probe-cp p4-probe-idle |" in plan["p4-probe-idle"] and "probe probe-cp p4-probe-L3 --" in plan["p4-probe-L3"]
          and " obs observe p4-idle-obs -- sleep 5" in plan["p4-idle-obs"] and '"$ARIEL_TESTS_DIR/p4-safe.boot"'
          in plan["p4-safe"] and not any("probe-kiq" in plan[n] or "-event" in plan[n] for n in J.RUN_P4))
    check("each p5-* case is its p4-* line, only the name changed (am4 2)",
          all(plan[n5] == plan["p4-" + n5[3:]].replace("p4-", "p5-") and "p4-" not in plan[n5] for n5 in J.RUN_P5),
          "; ".join(n for n in J.RUN_P5 if plan[n] != plan["p4-" + n[3:]].replace("p4-", "p5-")))
    # am5 4: run P5's cases renamed p6-*, same order and commands, except: the probes write probe-gfx, the L3
    # load runs --reps 40; p6-s7-L3a / -L3b are perf-char's pc-mem-1x command (S7's own pc_sample with L3)
    def p6_line(n6):
        x = plan["p5-" + n6[3:]].replace("p5-", "p6-").replace(" probe probe-cp p6-", " probe probe-gfx p6-")
        return x.replace(" --reps 20 ", " --reps 40 ") if n6 == "p6-probe-L3" else x
    char = {ln.split("|", 1)[0].strip(): ln.split("|", 1)[1] for ln in
            open(os.path.join(os.path.dirname(J.PLAN), "perf-char.tests"), encoding="utf-8").read().splitlines()
            if ln.startswith("pc-mem-1x |")}
    check("each p6-* case is its p5-* line, the name changed, the probes 'probe-gfx', p6-probe-L3 at --reps 40 (am5 4)",
          all(plan[n6] == p6_line(n6) for n6 in J.RUN_P6 if n6 not in J.S7_CASES)
          and "--reps 40 " in plan["p6-probe-L3"] and "probe probe-gfx p6-probe-idle |" in plan["p6-probe-idle"]
          and not any("probe-cp" in plan[n] or "--reps 20 " in plan[n] for n in ("p6-probe-idle", "p6-probe-L3")),
          "; ".join(n for n in J.RUN_P6 if n not in J.S7_CASES and plan[n] != p6_line(n)))
    check("p6-s7-L3a and p6-s7-L3b are perf-char's pc-mem-1x line, the name changed, in their places (am5 4)",
          all(plan[n] == char["pc-mem-1x"].replace("pc-mem-1x", n) for n in J.S7_CASES)
          and J.RUN_P6.index("p6-s7-L3a") < J.RUN_P6.index("p6-probe-idle")
          and J.RUN_P6.index("p6-s7-L3b") == J.RUN_P6.index("p6-idle-obs") + 1, str(char))
    try:
        vt = cj.vtable_load()
        V = lambda i: cj.V(vt, "alu_aco_clock", i)
        check("J1's constant is 4096 V(65536) + 2 V(1) of char_vcount.json, 20 repetitions 118114797960",
              J.J1_PER_REP == 4096 * V(65536) + 2 * V(1) and 20 * J.J1_PER_REP == 118_114_797_960)
    except cj.InputError as e:
        check("J1's constant against char_vcount.json", False, str(e))
    check("J1_REPS is 20, the plan's --reps of both m1-obs-*-L1", reps_ok)
    for n, L in (("p1-set-1000", [J.UNSUPPORTED] * 8), ("p1-fixed-last", ["amdgpu: GPU reset begin"])):
        w = copy.deepcopy(P)
        w[n]["dmesg"] = L
        rc, rep, _ = judge(w)
        check(f"run P alone: a STOP in {n} (a case the gate does not use): STOP, exit 1",
              rc == 1 and rep["verdict"].startswith(f"STOP: the kernel log of {n}"), f"{rc} {rep['verdict']}")
    w = copy.deepcopy(base)
    setR("GRBM", [1000, 2000, 3000, 4000, 5000], "p1-probe-idle")(w)
    rc, rep, _ = judge(w)
    t = rep["items"]["J2 1000 L1 INSTS_VALU"]["text"]
    check("probe: GRBM LIVE at idle only: e_skew taken (the conservative class), MATCH",
          rep["verdict"] == "CPU COUNTERS MATCH" and "e_skew 0)" not in t, f"{rep['verdict']} {t}")
    n = len(res)
    bad = res.count(False)
    print(f"policy_judge selftest: {n - bad} of {n} ok" + (f", {bad} FAILED" if bad else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(run())
