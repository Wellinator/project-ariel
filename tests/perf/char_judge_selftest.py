#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S7: char_judge.py's selftest (python3 -I char_judge.py --selftest).

Synthetic worlds of the characterization's runs (0b, 0b', 0c, 1-4 in one branch, 5, 6; amendment 3:
cold only, a wait case before each point, run 2's soaked point), built as the summaries
char_judge.read_case() makes from the files, judged by char_judge.judge(): every class (the branch,
K-a .. K-c, K-b', H-cnt; Q1 reported through char_fit), each control failing alone in its own world,
each data check of section 7 seen alone, and for each rule of amendment 3 a world the rule before it
judged otherwise. Then the readers on written files (PMS1 versions 1
and 2, with and without kind 9, PCS1, the fdinfo snapshots, the frame CSV, results.tsv), the V(i)
walk on synthetic listings with its refusals, the heat curve's states, and the plan against
plan_order.py. The board model (all invented, no board value):
  q_L(P) = P / 100 (+ a per-case wander below 2e-5), q_H = q_L (1 - d), d = 0.00585 P / 2000 (L1),
  0.004 P / 2000 (L2), 0.003 P / 2000 (L3); COUNT and GUI_ACTIVE count q_H per CP tick under a load
  (the counter clock); INSTS_VALU exactly n G V(iters) per dispatch (run 0b' plain: plus 2 n V(1), the
  bracket leftover of amendment 3 F1, n V(1) in repetition 0; --count-brackets: exact, each bracket's
  window n V(1), repetition 0's opening 2 n V(1)); REQ per dispatch proportional
  to iters for the memory kernel, constant for the FMA kernel; the noise of each repetition series
  larger in repetitions 0-9 than in 10-19 (so 7.5 holds unless a world breaks it).
"""
import copy
import itertools
import json
import math
import random
import os
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import char_judge as J      # noqa: E402
import char_fit as cf       # noqa: E402
import pm_judge as pj       # noqa: E402
import pm_metrics_read as pmr   # noqa: E402
import plan_order           # noqa: E402

KHZ = 100000                         # the synthetic CP counter: 100 MHz
PER = 6000                           # the sampler's period in CP ticks
GAP = 20000                          # CP ticks between a repetition's closing bracket and the next one
VT = {"alu_aco_clock": {"valu_per_iter": 22, "valu_fixed": 30},
      "lds_aco_clock": {"valu_per_iter": 13, "valu_fixed": 25},
      "mem_aco_clock": {"valu_per_iter": 6, "valu_fixed": 24}}
PAT = [1, -1, .5, -.5, .8, -.8, .2, -.2, .6, -.6] + [.4, -.4, .2, -.2, .3, -.3, .1, -.1, .25, -.25]
DROP = {"L1": 0.00585, "L2": 0.004, "L3": 0.003}
STATES = {"T_cold": 55.0, "T_hot": 65.0, "dT": 20.0}
TEMP = {"cold": 50.0, "hot": 70.0, "soak": 66.0}


def temp(P, st):
    """The die temperature under load: 50 C at 1000 rising to 62 C at 2000 (above T_cold 55: amendment
    3 D2, the point's own heat), 66 C for the soaked point."""
    return TEMP["soak"] if st == "soak" else TEMP["cold"] + 12.0 * (P - 1000) / 1000
REQ_PER_ITER = 8                     # the memory kernel's REQ per workgroup per iteration (invented)
REQ_FMA = 4096 * 4                   # the FMA kernel's REQ per dispatch (its results, invented)
KC2_EXTRA = 4096 * 4 + 108           # K-c' worlds: REQ per dispatch outside the loop (amendment 3's form)


def mono(cp):
    return 5_000_000_000 + 10 * cp


def snap(clients=(), unread=(), comm=None):
    procs = {"1": ("init", "ok"), "2": ("kthreadd", "kthread")}
    for p in unread:
        procs[p] = ("daemon", "unreadable")
    cl = {}
    for pid, cid, g, c in clients:
        procs.setdefault(pid, ((comm or {}).get(pid, "client"), "ok"))
        cl[(pid, cid)] = (g, c, procs[pid][0])
    return {"procs": procs, "clients": cl}


LPID = "480"                        # the launcher's pid in the synthetic run 6


def lsnap(g, more=()):
    """A run-6 snapshot: the launcher (comm ariel_launcher) with gfx time g, and more clients."""
    return snap([(LPID, "3", g, 0)] + list(more), comm={LPID: J.LAUNCHER_COMM})


class World:
    def __init__(self, branch="A", n=1, count_clock=True, drop_scale=1.0, legacy=False):
        self.br, self.n, self.cc, self.ds, self.legacy = branch, n, count_clock, drop_scale, legacy
        self.cases, self.cp = {}, 1_000_000
        self.wander = 0

    # ---- the clocks
    def qL(self, P, st="cold"):
        return P / 100.0

    def qH(self, P, L, st):
        d = DROP.get(L, 0.0) * self.ds * P / 2000
        return self.qL(P, st) * (1 - d)

    # ---- a case
    def case(self, name, **data):
        role = J.roles(self.legacy)[name]
        c = {"name": name, "role": role, "st": "PASS", "exit": "0", "fails": [], "passed": True,
             "fd": (snap(), snap()), "run_dir": "synthetic",
             "dmesg": [f"[{i}] amdgpu 0000:01:00.0: {J.UNSUPPORTED}" for i in range(J.SET_LINES)]
             if role["kind"] == "set" else []}
        c.update(data)
        self.cases[name] = c
        return c

    def sampler(self, lo, hi, rate, between=()):
        """Samples every PER ticks over [lo, hi]; rate(cp) -> {X: cumulative}. With between (the
        dispatches' spans, branch B), a sample due inside a span runs just after it."""
        out, cp, queued = [], lo, 0
        while cp <= hi:
            s = cp
            for c0, c1 in between:
                if c0 - 40 <= s <= c1 + 40:
                    s = c1 + 60 + 50 * queued
                    queued += 1
                    break
            else:
                queued = 0
            if not out or s > out[-1]["cp_s"] + 40:
                out.append({"cp_s": s, "cp_e": s + 30, "t0": mono(s) - 30000, "t1": mono(s) - 20000,
                            "v": {X: int(v) for X, v in rate(s).items()}})
            cp += PER
        return {"type": "pcs", "n_se": 2, "n_gl2c": 4, "V": 34, "khz": KHZ, "flags": 3, "stop": 1,
                "samples": out}

    def dispatches(self, P, L, st, groups, iters, blob, reps=20, noise=1e-4, tail_x=1.0, launch_x=1.0):
        q = self.qH(P, L if L in DROP else "L1", st) if L else self.qH(P, "L1", st)
        Y0 = int(300000 * groups / 4096 * iters / 65536 * 1000 / P)
        out = []
        for k in range(reps):
            g0 = self.cp + 10000
            c0 = g0 + 2000
            Y = int(Y0 * (1 + 0.3 * noise * PAT[k]))
            c1 = c0 + Y
            tail = int(500 * tail_x)
            out.append({"g0": g0, "c0": c0, "c1": c1, "w0": c0 + int(500 * launch_x), "w1": c1 - tail, "g1": c1 + 2000,
                        "q": q * (1 + noise * PAT[k]), "Y": Y})
            self.cp = c1 + 2000 + GAP
        self.cp += 10000
        return out

    def counts(self, r, P, L, st, groups, iters, blob):
        """One dispatch's counts (in-IB, or what the sampler integrates)."""
        Y = r["c1"] - r["c0"]
        qc = r["q"] if self.cc else self.qL(P, st)
        v = {"COUNT": int(qc * Y), "GUI_ACTIVE": int(r["q"] * Y * 0.999),
             "INSTS_VALU": self.n * groups * J.V(VT, blob, iters), "INSTS_LDS": groups * 50 * iters // 65536 if blob == "lds_aco_clock" else 0,
             "INSTS_EXP": 0, "REQ": groups * REQ_PER_ITER * iters // 65536 if blob == "mem_aco_clock" else REQ_FMA * groups // 4096,
             "MISS": groups * iters // 65536 if blob == "mem_aco_clock" else 0}
        return v

    def cumulative(self, reps, P, L, st, groups, iters, blob, brackets=True, idle=None):
        tot = [(r, self.counts(r, P, L, st, groups, iters, blob)) for r in reps]
        bv = 2 * self.n * J.V(VT, blob, 1) if brackets else 0
        idle = idle or {}

        def f(cp):
            v = {X: idle.get(X, 0.0) * cp for X in J.CNAME.values()}
            for r, n in tot:
                fr = min(max((cp - r["c0"]) / (r["c1"] - r["c0"]), 0.0), 1.0)
                for X, x in n.items():
                    v[X] += x * fr
                if brackets:
                    v["INSTS_VALU"] += (bv // 2) * ((cp >= r["g0"]) + (cp >= r["g1"]))
            return v
        return f, tot

    def load(self, name, P, L, st, blob, groups=4096, iters=65536, inst="pc", noise=1e-4, tail_x=1.0,
             p1=50.0, T=None, launch_x=1.0, cb=False, leftover=0, leftover0=0, req_extra=0):
        """leftover / leftover0 (in-IB): INSTS_VALU beyond n G V(iters) in repetitions 1-19 / 0 (the
        bracket leftover, amendment 3 F1); cb: --count-brackets' windows, n V(1) each, repetition 0's
        opening 2 n V(1) (what ran uncounted before the case)."""
        reps = self.dispatches(P, L, st, groups, iters, blob, noise=noise, tail_x=tail_x, launch_x=launch_x)
        f, tot = self.cumulative(reps, P, L, st, groups, iters, blob)
        T = temp(P, st) if T is None else T
        v1 = self.n * J.V(VT, blob, 1)
        out = []
        for k, (r, n) in enumerate(tot):
            t = mono((r["c0"] + r["c1"]) // 2)
            pr = {"t0": t, "t1": t + 1_000_000, "P1": p1 * (1 + 2 * noise * PAT[k]), "T": T, "thr": 0}
            v = dict(n, INSTS_VALU=n["INSTS_VALU"] + (leftover0 if k == 0 else leftover), REQ=n["REQ"] + req_extra)
            pcw = lambda vv: {"n_se": 2, "n_gl2c": 4, "V": 34, "v": vv, "cp_s": r["c1"] + 10,   # noqa: E731
                              "cp_e": r["c1"] + 40, "marker": False}
            out.append({**{x: r[x] for x in ("c0", "c1", "w0", "w1", "q", "g0", "g1")}, "under": [pr],
                        "pc": pcw(v) if inst == "ib" else None,
                        "bpc": (pcw({"INSTS_VALU": v1 * (2 if k == 0 else 1), "WAVES": 1}),
                                pcw({"INSTS_VALU": v1, "WAVES": 1})) if cb else None})
        data = {"load": {"type": "load", "reps": out, "clock": P}}
        if inst == "pc":
            data["pcs"] = self.sampler(reps[0]["g0"] - 10000, reps[-1]["g1"] + 10000, f,
                                       between=[(r["c0"], r["c1"]) for r in reps] if self.br == "B" else ())
        return self.case(name, **data)

    def ref(self, name, P, st="cold"):
        self.wander += 1
        q = [self.qL(P, st) * (1 + 1e-5 * (self.wander % 3) + 5e-5 * PAT[k]) for k in range(20)]
        data = {"q": q}
        if J.roles(self.legacy)[name].get("br") == "A":
            lo = self.cp
            self.cp += 100000
            data["pcs"] = self.sampler(lo, self.cp, lambda cp: {X: 0 for X in J.CNAME.values()})
        return self.case(name, **data)

    def alu(self, name, P, iters, noise=1e-4):
        reps = self.dispatches(P, "L1", "cold", 4096, iters, "alu_aco_clock", noise=noise)
        f, tot = self.cumulative(reps, P, "L1", "cold", 4096, iters, "alu_aco_clock", brackets=False)
        S = self.sampler(reps[0]["g0"] - 10000, reps[-1]["g1"] + 10000, f,
                         between=[(r["c0"], r["c1"]) for r in reps] if self.br == "B" else ())
        return self.case(name, alu={"groups": 4096, "reps": [{x: r[x] for x in ("c0", "c1", "w0", "w1", "q")}
                                                            for r in reps]}, pcs=S)

    def wait(self, name, T_end=54.0):
        """A wait-below-T_cold case (amendment 3 D2): its reads fall to T_end."""
        return self.case(name, temps=[(k * 10 ** 9, T_end + 4.0 - k) for k in range(5)])

    def plain(self, name, P, st, L):
        lo = self.cp
        span = 3 * KHZ * 1000 // 10                     # 0.3 s
        self.cp += span
        busy = L == "L4"
        q = self.qH(P, "L1", st) if busy else 0
        rate = {"COUNT": (q if busy else 0.01), "GUI_ACTIVE": q * 0.9, "INSTS_VALU": 0.05 * busy,
                "REQ": 0.2 * busy, "INSTS_EXP": 0.01 * busy}
        S = self.sampler(lo, lo + span, lambda cp: {X: rate.get(X, 0) * (cp - lo) for X in J.CNAME.values()})
        pairs = [{"t0": mono(lo + span * (k + 3) // 30), "t1": mono(lo + span * (k + 3) // 30) + 500000,
                  "P1": (80.0 if busy else 30.0) * (1 + 1e-3 * PAT[k]), "T": temp(P, st), "thr": 0} for k in range(20)]
        data = {"pcs": S, "pairs": pairs}
        if busy:
            data["frames"] = [(10 * (lo + span * f // 40) * 1, 10 * (lo + span * (f + 1) // 40)) for f in range(40)]
        return self.case(name, **data)

    def workload(self, name, P):
        lo = self.cp
        span = 3 * KHZ * 1000                           # 3 s
        self.cp += span
        q = self.qH(P, "L1", "cold")
        per = PER
        out, cp = [], lo
        while cp <= lo + span:
            out.append({"cp_s": cp, "cp_e": cp + 30, "t0": mono(cp) - 30000, "t1": mono(cp) - 20000,
                        "v": {"COUNT": int(q * 0.6 * (cp - lo)), "INSTS_VALU": int(0.03 * (cp - lo)),
                              "REQ": int(0.1 * (cp - lo)), "GUI_ACTIVE": int(q * 0.5 * (cp - lo))}})
            cp += per * 100
        S = {"type": "pcs", "n_se": 2, "n_gl2c": 4, "V": 34, "khz": KHZ, "flags": 3, "stop": 1, "samples": out}
        pairs = [{"t0": mono(lo + span * k // 30), "t1": mono(lo + span * k // 30) + 500000, "P1": 60.0,
                  "T": 55.0, "thr": 0} for k in range(1, 29)]
        return self.case(name, pcs=S, pairs=pairs)

    # ---- the runs
    def build(self):
        br = self.br
        want = {"0b", "0b'", "1-" + br, "2-" + br, "3-" + br, "4-" + br, "5", "6"}
        for n, r in J.roles().items():
            if r["kind"] == "set" and want & set(r["runs"]):
                self.case(n)
        lo = self.cp
        self.cp += 200000
        self.case("pc-idle", pcs=self.sampler(lo, self.cp, lambda cp: {X: (0.01 * (cp - lo) if X == "COUNT" else 0)
                                                                       for X in J.CNAME.values()}))
        for P in (1000, 2000):
            for it in (4096, 8192):
                self.alu(f"pc-alu-{it}-{P}", P, it)
            self.load(f"pc-load-{P}", P, "L1", "cold", "alu_aco_clock", inst="pc")
            for g in (4096, 8192):
                self.load(f"ib-load-{P}-g{g}", P, "L1", "cold", "alu_aco_clock", groups=g, inst="ib")
            self.load(f"pm-load-{P}", P, "L1", "cold", "alu_aco_clock", inst="none")
        self.alu("pc-alu-4096-noclk", 1000, 4096)
        self.load("pc-mem-1x", 1000, "L3", "cold", "mem_aco_clock", inst="pc")
        self.load("pc-mem-2x", 1000, "L3", "cold", "mem_aco_clock", iters=131072, inst="pc")
        # run 0b' (amendment 3 D1): the plain cases with the bracket leftover, the counted ones exact
        lo = self.cp
        self.cp += 200000
        self.case("0b2-pc-idle", pcs=self.sampler(lo, self.cp, lambda cp: {X: (0.01 * (cp - lo) if X == "COUNT" else 0)
                                                                           for X in J.CNAME.values()}))
        v1 = self.n * J.V(VT, "alu_aco_clock", 1)
        for cb in (False, True):
            for g in (4096, 8192):
                self.load(f"kb-1000-g{g}" + ("-cb" if cb else ""), 1000, "L1", "cold", "alu_aco_clock", groups=g,
                          inst="ib", cb=cb, leftover=0 if cb else 2 * v1, leftover0=0 if cb else v1)
        for it in J.KC2_ITERS:          # K-c': a constant per dispatch (4 a wave and 108, run 1-B's form)
            self.load(f"kc-1000-i{it}", 1000, "L3", "cold", "mem_aco_clock", iters=it, inst="ib",
                      req_extra=KC2_EXTRA)
        for run, P in ((1, 1000), (2, 2000), (3, 1500)):
            for L in ("L1", "L2", "L3", "L4", "L0"):
                self.wait(f"r{run}-wait-{L}")
                self.ref(f"r{run}-ref-{L}-cold-{br}", P, "cold")
                if L in J.SENSOR:
                    self.sensor(f"r{run}-{L}-cold", P, L, "cold")
                else:
                    self.plain(f"r{run}-{L}-cold", P, "cold", L)
            Pk = P + J.OFFSET_K[P]
            self.wait(f"r{run}-wait-off")
            self.ref(f"r{run}-ref-L1-off-{br}", Pk, "cold")
            self.sensor(f"r{run}-L1-off", Pk, "L1", "cold")
            if P == 2000:
                self.case("r2-soak", temps=[(k * 10 ** 9, 70.0 + min(k, 300) / 60) for k in range(601)])
                self.sensor("r2-L1-soak", 2000, "L1", "soak")
                self.ref(f"r2-ref-L1-soak-{br}", 2000, "soak")
        for L in ("L1", "L3"):
            self.wait(f"r4-wait-{L}")
            self.ref(f"r4-ref-{L}-cold-{br}", 1000, "cold")
            self.sensor(f"r4-{L}-cold", 1000, L, "cold")
        for wl in ("titleD", "launcher"):
            for P in (1000, 2000):
                self.ref(f"r{J.WL_RUN[wl]}-ref-{P}-a", P)
                c = self.workload(f"{wl}-{P}", P)
                if wl == "launcher":
                    c["fd"] = (lsnap(10 ** 9), lsnap(10 ** 9 + 7 * 10 ** 8))
                self.ref(f"r{J.WL_RUN[wl]}-ref-{P}-b", P)
        return self

    def sensor(self, base, P, L, st):
        blob = J.BLOB[L]
        if self.br == "A":
            self.load(base + "-A", P, L, st, blob, inst="pc", p1=40 + P / 50)
        else:
            for g in (4096, 8192):
                self.load(f"{base}-g{g}", P, L, st, blob, groups=g, inst="ib", p1=40 + P / 50)


def judge(w, states=STATES, branch=None, observed=None):
    out = []
    try:
        rc, rep = J.judge(w.cases if isinstance(w, World) else w, branch, dict(states) if states else None,
                          VT, out=out.append, observed=observed)
    except J.InputError as e:
        return 3, {"error": str(e)}, out
    return rc, rep, out


def row(rep, pid):
    return next(r for r in rep["rows"] if r["id"] == pid)


def mut(w, fn):
    w2 = copy.deepcopy(w)
    fn(w2.cases)
    return w2


# ---------------------------------------------------------------- the files
def pm_read(p1_mw=50000, temp_cc=5000, thr=0):
    b = bytearray(pj.pm_blob(p1=p1_mw))
    struct.pack_into("<H", b, pmr.HEADER_SIZE + pmr.offset_of("GfxTemperature"), temp_cc)
    struct.pack_into("<H", b, pmr.HEADER_SIZE + pmr.offset_of("ThrottlerStatus"), thr)
    return bytes(b)


def pair_recs(seq, arg, t):
    """One pair sequence (kinds 0, 2, 3, 4, 1, 2) starting at t (ns)."""
    data = (pm_read(), pj.txt(20000000), pj.txt(800), pj.txt(800), pj.gm_blob(65000), pj.txt(20000000))
    return [(k, seq, arg, t + 100000 * j, t + 100000 * j + 50000, d) for j, (k, d) in enumerate(zip(pj.PAIR_KINDS, data))]


def rec_bytes(groups, iters, c0, c1, P, marker_wg=None, iters_wg=None):
    L = (c1 - c0) // 4
    out = []
    for wg in range(groups):
        r0 = c0 + 500 + wg * ((c1 - c0 - 1000 - L) // groups)
        r1 = r0 + L
        m0, m1 = r0 * P // 100, r1 * P // 100
        it = iters if wg != iters_wg else iters + 1
        out.append(struct.pack("<16I", J.CLK_MAGIC, wg, it, 0, m0 & 0xFFFFFFFF, m0 >> 32, r0 & 0xFFFFFFFF,
                               r0 >> 32, m1 & 0xFFFFFFFF, m1 >> 32, r1 & 0xFFFFFFFF, r1 >> 32, 0, 0, 0, 0))
    return b"".join(out)


def pc_rec(groups, P, cp, vals, marker=False):
    desc = [(0, 0x0, 0, 0), (0, 0x2, 0, 0)]
    for se in range(2):
        desc += [(1, s, se << 16, 0) for s in (0x3, 0x4, 0x40, 0x3C, 0x3D, 0x3B, 0x44, 0x38)]
    for i in range(4):
        desc += [(2, s, i, 0) for s in (0x2, 0x3, 0x22, 0x23)]
    v = [vals.get(J.CNAME[(b, s)], 0) // (2 if b == 1 else 4 if b == 2 else 1) for b, s, _, _ in desc]
    if marker:
        v[5] = J.MARK64
    return (struct.pack("<4I", 2, 4, len(desc), groups) + b"".join(struct.pack("<4I", *d) for d in desc)
            + struct.pack("<2Q", cp, cp + 30) + struct.pack(f"<{len(v)}Q", *v))


def write_pms(path, ver, mode, recs):
    with open(path, "wb") as f:
        f.write(struct.pack("<4I", J.PMS_MAGIC, ver, mode, len(recs)))
        for kind, seq, arg, t0, t1, data in recs:
            f.write(struct.pack("<4I2Q", kind, len(data), seq, arg, t0, t1) + data + b"\0" * ((-len(data)) % 8))


def load_file(path, P, groups, iters, counters, reps=3, ver=None, marker=False, iters_wg=None, swap_c=False, cb=False):
    recs, cp, seq = [], 2_000_000, 0
    t = lambda c: 1_000_000_000 + 10 * c
    for k in range(reps):
        R = cp
        recs.append((J.K_BRACKET, 0, k, t(R) - 2000, t(R + 50) + 2000, rec_bytes(1, 1, R - 500, R + 50 + 1000, P)[:0]
                     or struct.pack("<16I", J.CLK_MAGIC, 0, 1, 0, R * P // 100, 0, R, 0, (R + 50) * P // 100, 0, R + 50, 0, 0, 0, 0, 0)))
        if cb:
            recs.append((J.K_PC, 1 if cb == "swap" else 0, k, t(R) - 2000, t(R + 50) + 2000,
                         pc_rec(1, P, R + 60, {"INSTS_VALU": 4 * 61})))
        c0 = cp + 5000
        c1 = c0 + 300000
        recs += pair_recs(seq, k, t((c0 + c1) // 2))
        seq += 1
        recs.append((J.K_LOAD, P, k, t(c0) - 100000, t(c1) + 100000,
                     struct.pack("<2Q", *((c1, c0) if swap_c and k == 1 else (c0, c1))) + rec_bytes(groups, iters, c0, c1, P, iters_wg=iters_wg)))
        if counters:
            recs.append((J.K_PC, P, k, t(c0) - 100000, t(c1) + 100000,
                         pc_rec(groups, P, c1 + 10, {"INSTS_VALU": 2 * groups * 22 * 1000, "COUNT": 3000, "REQ": 400},
                                marker=marker and k == 1)))
        R1 = c1 + 5000
        recs.append((J.K_BRACKET, 1, k, t(R1) - 2000, t(R1 + 50) + 2000,
                     struct.pack("<16I", J.CLK_MAGIC, 0, 1, 0, R1 * P // 100, 0, R1, 0, (R1 + 50) * P // 100, 0, R1 + 50, 0, 0, 0, 0, 0)))
        if cb:
            recs.append((J.K_PC, 0 if cb == "swap" else 1, k, t(R1) - 2000, t(R1 + 50) + 2000,
                         pc_rec(1, P, R1 + 60, {"INSTS_VALU": 2 * 61})))
        cp = R1 + 100000
    v = ver or (2 if counters or groups != 4096 or iters != 65536 else 1)
    write_pms(path, v, 5, recs)


def pcs_file(path, samples, decrease_at=None):
    nv = 34
    desc = [(0, 0x0, 0, 0), (0, 0x2, 0, 0)]
    for se in range(2):
        desc += [(1, s, se << 16, 0) for s in (0x3, 0x4, 0x40, 0x3C, 0x3D, 0x3B, 0x44, 0x38)]
    for i in range(4):
        desc += [(2, s, i, 0) for s in (0x2, 0x3, 0x22, 0x23)]
    with open(path, "wb") as f:
        f.write(struct.pack("<12I6Q", J.PCS_MAGIC, 1, 3, 10000, 2, 4, nv, len(samples), KHZ, 40 + 8 * nv, 0, 1,
                            0, 0, 0, 0, 0, 0))
        for d in desc:
            f.write(struct.pack("<4I", *d))
        for k, cp in enumerate(samples):
            vals = [k * 10 + j for j in range(nv)]
            if decrease_at == k:
                vals[3] = 0
            f.write(struct.pack("<2I4Q", k, 0, 1_000_000_000 + 10 * cp - 30000, 1_000_000_000 + 10 * cp - 20000, cp, cp + 30)
                    + struct.pack(f"<{nv}Q", *vals))


# ---------------------------------------------------------------- the checks
def run():
    res = []

    def check(name, good, info=""):
        res.append(good)
        print(f"{'ok' if good else 'FAIL'}: {name}" + (f" ({info})" if info and not good else ""))

    # ---------------- the worlds
    base = {br: World(br).build() for br in ("A", "B")}
    for br in ("A", "B"):
        rc, rep, out = judge(base[br])
        if rc == 3:
            check(f"world base {br}: judged", False, rep["error"])
            continue
        ok_rows = [r["id"] for r in rep["rows"] if r["data"] != "ok"]
        check(f"world base {br}: branch {br} decided by pc-load-2000", rep["branch"] == br, rep["branch"])
        check(f"world base {br}: every point ok", rc == 0 and not ok_rows, f"rc {rc}; {ok_rows[:3]}; "
              + "; ".join(row(rep, p)["data"] for p in ok_rows[:2]))
        for k in ("K-a", "K-b", "K-c"):
            check(f"world base {br}: {k} PASS", rep["K"][k]["result"] == "PASS", rep["K"][k]["result"])
        check(f"world base {br}: K-b's n = 1", rep["K"]["K-b"]["n"] == 1, str(rep["K"]["K-b"]["n"]))
        check(f"world base {br}: K-d reported", rep["K"]["K-d"]["result"].startswith("reported"), rep["K"]["K-d"]["result"])
        check(f"world base {br}: H-cnt COUNTER CLOCK", rep["hcnt"]["class"] == "COUNTER CLOCK", rep["hcnt"].get("why"))
        t = rep.get("q1")
        check(f"world base {br}: Q1 reported (char_fit.q1_report, amendment 3 D2)", t is not None and t["cls"] == cf.Q1_CLS,
              t and t["cls"])
        check(f"world base {br}: K-b' PASS on run 0b' (the leftover in the plain cases, none counted)",
              rep["K"]["K-b'"]["result"] == "PASS" and rep["K"]["K-b'"]["n"] == 1, rep["K"]["K-b'"]["result"])
        check(f"world base {br}: the soaked point described (kind soak, ok, 66 C), not in 7.5's family",
              row(rep, "L1-2000-soak")["data"] == "ok" and row(rep, "L1-2000-soak")["kind"] == "soak"
              and row(rep, "L1-2000-soak")["GfxTemperature"] == 66.0 and not any(p == "L1-2000-soak" for p, _, _ in rep["nb"]),
              row(rep, "L1-2000-soak")["data"])
        try:
            v = cf.judge(json.loads(json.dumps(rep["table"])))
            check(f"world base {br}: char_fit reads the table and gives M-P {v.get('MP', {}).get('cls', '?')}", True)
        except Exception as e:      # noqa: BLE001  (any refusal is the finding)
            check(f"world base {br}: char_fit reads the table", False, repr(e))
    w = base["A"]
    wB = base["B"]

    rc, rep, _ = judge(World("A", n=2).build())
    check("n = 2 world: K-b PASS with n = 2", rep["K"]["K-b"]["result"] == "PASS" and rep["K"]["K-b"]["n"] == 2,
          f"{rep['K']['K-b']['result']} n {rep['K']['K-b'].get('n')}")

    # ---------------- K-a
    def ka_rule(cs):
        for P in (1000, 2000):
            for r in cs[f"pc-load-{P}"]["pcs"]["samples"]:
                if P == 2000:
                    r["v"]["GUI_ACTIVE"] = int(r["v"]["GUI_ACTIVE"] * 1.004)
    rc, rep, _ = judge(mut(w, ka_rule))
    check("K-a: GUI_ACTIVE at 2000 0.4 % off q_H: FAIL (the rule), COUNT and GUI_ACTIVE rejected",
          rep["K"]["K-a"]["result"].startswith("FAIL: the rule") and {"COUNT", "GUI_ACTIVE"} <= rep["rejected"],
          rep["K"]["K-a"]["result"])
    check("  ... COUNT rejected forces H-cnt NOT A CLOCK", rep["hcnt"]["class"] == "NOT A CLOCK", rep["hcnt"]["why"])

    def ka_idle(cs):
        for s in cs["pc-idle"]["pcs"]["samples"]:
            s["v"]["GUI_ACTIVE"] = int(30 * (s["cp_s"]))
    rc, rep, _ = judge(mut(w, ka_idle))
    check("K-a: GUI_ACTIVE at idle above the loaded range: FAIL (must not move) alone",
          rep["K"]["K-a"]["result"] == "FAIL: the idle range not below the loaded one (must not move)",
          rep["K"]["K-a"]["result"])

    # ---------------- K-b
    def kb_count(cs):
        for r in cs["ib-load-1000-g4096"]["load"]["reps"][3:4]:
            r["pc"]["v"]["INSTS_VALU"] += 1
        cs.pop("kb-1000-g8192-cb")      # run 0b' not usable: K-b' not judged (amendment 3 D1)
    for nm, ww in (("A", w), ("B", wB)):
        rc, rep, _ = judge(mut(ww, kb_count))
        check(f"K-b ({nm}): one dispatch one VALU instruction over, run 0b' not usable: FAIL, INSTS_VALU rejected",
              rep["K"]["K-b"]["result"].startswith("FAIL: no single n") and "INSTS_VALU" in rep["rejected"],
              rep["K"]["K-b"]["result"])

    def kb_lds(cs):
        for s in cs["pc-alu-8192-2000"]["pcs"]["samples"][-1:]:
            s["v"]["INSTS_LDS"] += 7
    rc, rep, _ = judge(mut(w, kb_lds))
    check("K-b: INSTS_LDS 7 in the FMA kernel: FAIL alone", rep["K"]["K-b"]["result"] == "FAIL: INSTS_LDS not 0 in the FMA kernel",
          rep["K"]["K-b"]["result"])

    def kb_idle(cs):
        cs["pc-idle"]["pcs"]["samples"][-1]["v"]["INSTS_VALU"] = 64
    rc, rep, _ = judge(mut(w, kb_idle))
    check("K-b: INSTS_VALU 64 in the idle window: FAIL alone", rep["K"]["K-b"]["result"] == "FAIL: INSTS_VALU 64 in the idle window",
          rep["K"]["K-b"]["result"])

    def kb_client(cs):
        cs["pc-alu-4096-2000"]["fd"] = (snap([("900", "7", 100, 0)]), snap([("900", "7", 5000, 0)]))
        cs["pc-alu-4096-2000"]["pcs"]["samples"][-1]["v"]["INSTS_VALU"] += 1000
    rc, rep, _ = judge(mut(w, kb_client))
    check("K-b: another client in one case (its count off): that case not judged, K-b PASS",
          rep["K"]["K-b"]["result"] == "PASS" and rep["K"]["K-b"]["cases"]["pc-alu-4096-2000"].startswith("not judged: pc-alu-4096-2000: another client"),
          rep["K"]["K-b"]["cases"].get("pc-alu-4096-2000"))

    def kb_cover(cs):
        S = cs["pc-load-1000"]["pcs"]
        S["samples"] = S["samples"][:-40]
    rc, rep, _ = judge(mut(w, kb_cover))
    check("K-b: the sampler stopped before the last dispatch: FAIL", rep["K"]["K-b"]["result"].startswith("FAIL: a case's sampler coverage"),
          rep["K"]["K-b"]["result"])

    # ---------------- K-c
    def kc_double(cs):
        for s in cs["pc-mem-2x"]["pcs"]["samples"]:
            s["v"]["REQ"] = int(s["v"]["REQ"] * 0.95)
    rc, rep, _ = judge(mut(w, lambda cs: (kc_double(cs), cs.pop("kc-1000-i32768"))))
    check("K-c: REQ at twice the bytes 1.9 x, K-c' not judged: FAIL alone, REQ rejected",
          rep["K"]["K-c"]["result"] == "FAIL: REQ does not double with the bytes" and "REQ" in rep["rejected"],
          rep["K"]["K-c"]["result"])
    rc, rep, _ = judge(mut(w, kc_double))
    check("K-c' (amendment 3 section 7): K-c failing, K-c' passing: REQ used (before: rejected)",
          rep["K"]["K-c"]["result"].startswith("FAIL") and rep["K"]["K-c'"]["result"] == "PASS"
          and "REQ" not in rep["rejected"], rep["K"]["K-c'"]["result"])
    check("K-c' base: PASS (the constant 4 x 4096 + 108 per dispatch cancels; the doubling control fails)",
          judge(w)[1]["K"]["K-c'"]["result"] == "PASS", judge(w)[1]["K"]["K-c'"].get("info", ""))

    def kc2(fn):
        r = judge(mut(w, fn))[1]
        return r["K"]["K-c'"]["result"], r["rejected"]

    def bumpreq(case, x):
        return lambda cs: [r["pc"]["v"].update(REQ=r["pc"]["v"]["REQ"] + x) for r in cs[case]["load"]["reps"]]
    for nm, fn, want in (
            ("one byte point's REQ one over (every dispatch of iters 131072 + 1)", bumpreq("kc-1000-i131072", 1),
             "FAIL: N(131072) - N(65536) is not 2"),
            ("no constant at all (the doubling passes: not discriminating)",
             lambda cs: [bumpreq(f"kc-1000-i{it}", -KC2_EXTRA)(cs) for it in J.KC2_ITERS],
             "FAIL: the control (K-c's doubling) passes"),
            ("REQ not growing (iters 32768 at 65536's count)",
             lambda cs: [r["pc"]["v"].update(REQ=cs["kc-1000-i65536"]["load"]["reps"][0]["pc"]["v"]["REQ"])
                         for r in cs["kc-1000-i32768"]["load"]["reps"]], "FAIL: REQ not growing")):
        kres, rj = kc2(fn)
        check(f"K-c' control: {nm}: {want}, REQ rejected", kres.startswith(want) and "REQ" in rj, kres)

    def spread(cs):                     # 1e-4 relative spread in one dispatch of each case: within tol
        for it in J.KC2_ITERS:
            r = cs[f"kc-1000-i{it}"]["load"]["reps"][5]["pc"]["v"]
            r["REQ"] = round(r["REQ"] * (1 + 1e-4))
        r = cs["kc-1000-i131072"]["load"]["reps"]
        for x in r:
            x["pc"]["v"]["REQ"] += 5
    kres, rj = kc2(spread)
    check("K-c': N(131072) 5 off with dev 1e-4 in each case (the tolerance's dev terms, about 23): PASS", kres == "PASS", kres)

    def kc_fma(cs):
        for s in cs["pc-alu-8192-1000"]["pcs"]["samples"]:
            s["v"]["REQ"] = int(s["v"]["REQ"] * 1.5)
    rc, rep, _ = judge(mut(w, kc_fma))
    check("K-c: the FMA kernel's REQ 1.5 x at iters 8192: FAIL (must not move) alone",
          rep["K"]["K-c"]["result"] == "FAIL: the FMA kernel's REQ moves with iters (must not move)", rep["K"]["K-c"]["result"])
    rc, rep, _ = judge(mut(wB, kc_fma))
    check("K-c (B, samples between dispatches): the same FAIL", rep["K"]["K-c"]["result"].startswith("FAIL: the FMA"),
          rep["K"]["K-c"]["result"])

    # ---------------- H-cnt
    rc, rep, _ = judge(World("A", count_clock=False).build())
    check("H-cnt: COUNT at the light clock: NOT A CLOCK (the rule fails)",
          rep["hcnt"]["class"] == "NOT A CLOCK" and rep["hcnt"]["why"].startswith("the rule fails"), rep["hcnt"].get("why"))
    rc, rep, _ = judge(World("B", drop_scale=0.0).build())
    check("H-cnt: no drop at all: the control passes, NOT A CLOCK (not discriminating)",
          rep["hcnt"]["class"] == "NOT A CLOCK" and "not discriminating" in rep["hcnt"]["why"], rep["hcnt"].get("why"))
    rc, rep, _ = judge(mut(w, lambda cs: [r.update(q=r["q"] * (1 - 3e-3)) for r in cs["r2-L1-soak-A"]["load"]["reps"]]))
    t = rep.get("q1")
    check("Q1 (reported): the soaked point's drop 0.3 % larger: R_S beyond tol_S, Q1 still REPORTED, no class moves",
          t is not None and t["cls"] == cf.Q1_CLS and t["soak"] and abs(t["soak"]["R_S"][0]) > t["soak"]["R_S"][1]
          and rc == 0, t and str(t["soak"]))

    # ---------------- the data checks, each alone
    def client(cs):
        cs["r1-L1-cold-A"]["fd"] = (snap([("700", "3", 10, 0)]), snap([("700", "3", 10, 999)]))
    rc, rep, _ = judge(mut(w, client))
    r = row(rep, "L1-1000-cold")
    check("7.2: another client's compute time moved: that point not judged, named",
          r["data"].startswith("not judged: 7.2: another client: client (pid 700") and
          all(x["data"] == "ok" for x in rep["rows"] if x["id"] != "L1-1000-cold"), r["data"])

    def unread(cs):
        cs["r2-L4-cold"]["fd"] = (snap(unread=("55",)), snap(unread=("55",)))
    rc, rep, _ = judge(mut(w, unread))
    check("7.2: a process's fdinfo not readable: not proven, not judged", row(rep, "L4-2000-cold")["data"].startswith(
        "not judged: 7.2: not proven: fdinfo not readable"), row(rep, "L4-2000-cold")["data"])

    def appeared(cs):
        cs["r3-L0-cold"]["fd"] = (snap(), snap([("801", "9", 0, 77)]))
    rc, rep, _ = judge(mut(w, appeared))
    check("7.2: a client appearing with engine time: another client", "appeared during the case" in row(rep, "L0-1500-cold")["data"],
          row(rep, "L0-1500-cold")["data"])

    def gone(cs):
        cs["r3-L0-cold"]["fd"] = (snap([("802", "4", 5, 0)]), snap())
    rc, rep, _ = judge(mut(w, gone))
    check("7.2: a client gone by the second snapshot: not proven", "gone by the second snapshot" in row(rep, "L0-1500-cold")["data"],
          row(rep, "L0-1500-cold")["data"])

    def launcher_cl(cs):
        cs["r1-L1-cold-A"]["fd"] = (lsnap(10 ** 9), lsnap(2 * 10 ** 9))
    rc, rep, _ = judge(mut(w, launcher_cl))
    check("7.2: the launcher drawing during a matrix case (not the safe mode): another client",
          row(rep, "L1-1000-cold")["data"].startswith("not judged: 7.2: another client: ariel_launcher"),
          row(rep, "L1-1000-cold")["data"])
    rc, rep, _ = judge(w)
    check("run 6: the launcher is the case's named client: launcher-1000 ok",
          row(rep, "launcher-1000")["data"] == "ok" and rep["fdinfo"]["launcher-1000"] is None,
          row(rep, "launcher-1000")["data"])

    def title_open(cs):
        cs["launcher-2000"]["fd"] = (lsnap(10 ** 9, [("612", "4", 0, 0)]), lsnap(2 * 10 ** 9, [("612", "4", 9, 0)]))
    rc, rep, _ = judge(mut(w, title_open))
    check("run 6 control: another client beside the launcher (a title open): not judged, named",
          row(rep, "launcher-2000")["data"].startswith("not judged: 7.2: another client: client (pid 612"),
          row(rep, "launcher-2000")["data"])

    def still(cs):
        cs["launcher-2000"]["fd"] = (lsnap(10 ** 9), lsnap(10 ** 9))
    rc, rep, _ = judge(mut(w, still))
    check("run 6 control: the launcher used no engine time (did not draw): not proven",
          "used no engine time" in row(rep, "launcher-2000")["data"], row(rep, "launcher-2000")["data"])

    def restarted(cs):
        a = lsnap(10 ** 9)
        b = snap([("481", "3", 10 ** 9, 0)], comm={"481": J.LAUNCHER_COMM})
        cs["launcher-1000"]["fd"] = (a, b)
    rc, rep, _ = judge(mut(w, restarted))
    check("run 6 control: the launcher restarted during the case (another pid): not proven",
          "not one process with the same pid" in row(rep, "launcher-1000")["data"], row(rep, "launcher-1000")["data"])

    r = row(judge(w)[1], "titleD-1000")
    check("workloads: q_L, dev_q_L and W_q from the refs before and after (amendment 1 A17)",
          r["q_L"] is not None and r["dev_q_L"] > 0 and r["W_q"] is not None and r["W_q"] > 0, str(r)[:200])

    def late(cs):
        ss = cs["titleD-1000"]["pcs"]["samples"]
        ss[len(ss) // 2]["t0"] += 120_000_000
        ss[len(ss) // 2]["t1"] += 120_000_000
    rc, rep, _ = judge(mut(w, late))
    check("workloads control: one sample's stamps 120 ms off the CP line: FAIL (amendment 1 B19)",
          row(rep, "titleD-1000")["data"].startswith("FAIL: CLOCK_MONOTONIC's fit"), row(rep, "titleD-1000")["data"])

    def noref(cs):
        del cs["r5-ref-2000-b"]
    rc, rep, _ = judge(mut(w, noref))
    check("workloads control: the ref after title D absent: not judged",
          row(rep, "titleD-2000")["data"].startswith("not judged: a case absent"), row(rep, "titleD-2000")["data"])

    def nowin(cs):
        c = cs["r1-L2-cold-A"]
        r = c["load"]["reps"][7]
        c["pcs"]["samples"] = [s for s in c["pcs"]["samples"] if not (r["w0"] - PER <= s["cp_s"] <= r["w1"])]
    rc, rep, _ = judge(mut(w, nowin))
    check("7.2 A: a repetition without a sample window under load: FAIL",
          row(rep, "L2-1000-cold")["data"] == "FAIL: 7.2 A: a repetition without a sample window under load",
          row(rep, "L2-1000-cold")["data"])

    # 7.2 B's premise, and amendment 3 D4 (L3: the tail's difference in the tolerance, the launch still judged)
    wt = World("B")
    wt.build()
    wt.load("r1-L1-cold-g8192", 1000, "L1", "cold", "alu_aco_clock", groups=8192, inst="ib", tail_x=3.0, p1=60)
    rc, rep, _ = judge(wt)
    check("7.2 B: L1's tail three times longer at 8192: FAIL (the premise; D4 is L3's only)",
          row(rep, "L1-1000-cold")["data"].startswith("FAIL: 7.2 B: the tail differs"), row(rep, "L1-1000-cold")["data"])
    base_tol = judge(wB)[1]["extra"]["L3-1000-cold"]["tol_c"]["COUNT"]
    wt = World("B")
    wt.build()
    wt.load("r1-L3-cold-g8192", 1000, "L3", "cold", "mem_aco_clock", groups=8192, inst="ib", tail_x=3.0, p1=60)
    rc, rep, _ = judge(wt)
    c4, c8 = wt.cases["r1-L3-cold-g4096"]["load"]["reps"], wt.cases["r1-L3-cold-g8192"]["load"]["reps"]
    add = abs(J.med([r["c1"] - r["w1"] for r in c8]) - J.med([r["c1"] - r["w1"] for r in c4])) / (
        J.med([r["c1"] - r["c0"] for r in c8]) - J.med([r["c1"] - r["c0"] for r in c4]))
    got = rep["extra"].get("L3-1000-cold", {}).get("tol_c", {}).get("COUNT")
    check("amendment 3 D4: L3's tail three times longer at 8192: ok, |tail8 - tail4| / (Y8 - Y4) added to tol_s "
          "(before amendment 3: FAIL, the premise)", row(rep, "L3-1000-cold")["data"] == "ok" and got is not None
          and abs(got - (base_tol + add)) < 1e-12 and add > 0, f"{row(rep, 'L3-1000-cold')['data']}; {got} vs {base_tol} + {add}")
    wt = World("B")
    wt.build()
    wt.load("r1-L3-cold-g8192", 1000, "L3", "cold", "mem_aco_clock", groups=8192, inst="ib", launch_x=3.0, p1=60)
    rc, rep, _ = judge(wt)
    check("amendment 3 D4 control: L3's launch three times longer at 8192: FAIL (the launch still judged)",
          row(rep, "L3-1000-cold")["data"].startswith("FAIL: 7.2 B: the launch differs"), row(rep, "L3-1000-cold")["data"])

    def nogrow(cs):
        for r in cs["r2-L1-cold-g8192"]["load"]["reps"]:
            r["pc"]["v"]["REQ"] = 1
    rc, rep, _ = judge(mut(wB, nogrow))
    check("7.2 B: REQ not growing with the grid: FAIL", row(rep, "L1-2000-cold")["data"].startswith("FAIL: 7.2 B: REQ"),
          row(rep, "L1-2000-cold")["data"])

    # 7.5, amendment 1 B1: the rule alone. Exact: over every order of 8 values whose |deviations|
    # from the median are distinct at the top, the share failing is C(4, m) / C(8, m)
    xs = [0.0, 0.1, 0.3, 0.7, 1.6, 3.2, 6.5, 13.0]
    for m in (1, 2, 3, 4):
        nf = sum(not J.noise_rule_m(list(pm), m) for pm in itertools.permutations(xs))
        check(f"7.5 rule, exact: {nf} of 8! orders fail at m = {m}, 8! C(4, m) / C(8, m) = "
              f"{40320 * math.comb(4, m) // math.comb(8, m)}", nf * math.comb(8, m) == 40320 * math.comb(4, m))
    rng = random.Random(7)
    ser = [[1 + 1e-4 * rng.gauss(0, 1) for _ in range(20)] for _ in range(4000)]

    def literal(x):                 # the design's text: dev of 0-9 about their median covers 10-19
        m0 = J.med(x[:10])
        return max(abs(v / m0 - 1) for v in x[10:]) <= J.dev(x[:10])
    fl = sum(not literal(x) for x in ser) / len(ser)
    check(f"7.5, the design's literal rule on exchangeable noise: {fl:.3f} of 4000 series fail (> 0.45: the flaw)",
          fl > 0.45)
    f4 = sum(not J.noise_rule_m(x, 4) for x in ser) / len(ser)
    check(f"7.5 rule at m = 4 on the same noise: {f4:.4f} fail, C(10, 4) / C(20, 4) = 0.0433 within 4 sd",
          abs(f4 - 210 / 4845) <= 4 * math.sqrt(0.0433 * 0.9567 / 4000))
    mA = J.nb_m(20, J.NB_FAMILY / J.nb_series("A"))[0]
    fA = sum(not J.noise_rule_m(x, mA) for x in ser)
    check(f"7.5 rule at branch A's m = {mA} on the same noise: {fA} of 4000 fail (expected 1.4)", mA == 8 and fA <= 6)
    check("7.5 (amendment 3 D2): the family N(A) 76, N(B) 146; m for 20 repetitions 8 (A), 9 (B); L0's 50 pairs "
          f"{J.nb_m(50, J.NB_FAMILY / 76)[0]} (A), {J.nb_m(50, J.NB_FAMILY / 146)[0]} (B)",
          (J.nb_series("A"), J.nb_series("B")) == (76, 146) and J.nb_m(20, J.NB_FAMILY / 76)[0] == 8
          and J.nb_m(20, J.NB_FAMILY / 146)[0] == 9)

    # 7.5 in the worlds: the family, a step late in the series, a spread growing, one excursion
    for br, wx in (("A", w), ("B", wB)):
        rc, rep, _ = judge(wx)
        check(f"7.5: world {br} judges nb_series({br}) = {J.nb_series(br)} series, none failing",
              len(rep["nb"]) == J.nb_series(br) and all(ok for _, _, ok in rep["nb"]),
              f"{len(rep['nb'])} series; failing {[x for x in rep['nb'] if not x[2]][:3]}")

    def step(cs):
        for k in range(11, 20):
            cs["r1-L1-cold-A"]["load"]["reps"][k]["q"] *= 1.01
    rc, rep, _ = judge(mut(w, step))
    check("7.5 control: q_H 1 % higher in repetitions 11-19 (a late step): FAIL",
          row(rep, "L1-1000-cold")["data"].startswith("FAIL: 7.5: q_H: the 8 largest"), row(rep, "L1-1000-cold")["data"])

    def stepB(cs):
        for c in ("r1-L1-cold-g4096", "r1-L1-cold-g8192"):
            for k in range(11, 20):
                cs[c]["load"]["reps"][k]["q"] *= 1.01
    rc, rep, _ = judge(mut(wB, stepB))
    check("7.5 control, branch B: the same step at both grids: FAIL (m = 9)",
          row(rep, "L1-1000-cold")["data"].startswith("FAIL: 7.5: q_H: the 9 largest"), row(rep, "L1-1000-cold")["data"])

    def one(cs):
        cs["r1-L1-cold-A"]["load"]["reps"][15]["q"] *= 1.01
    rc, rep, _ = judge(mut(w, one))
    check("7.5: q_H 1 % off in repetition 15 alone: passes (one excursion is in dev, not a trend)",
          row(rep, "L1-1000-cold")["data"] == "ok", row(rep, "L1-1000-cold")["data"])

    def spread(cs):
        ps = cs["r2-L0-cold"]["pairs"]
        for k, p in enumerate(ps):
            p["P1"] = 30.0 * (1 + (1e-4 if k < len(ps) // 2 else 1e-2) * PAT[k % 20])
    rc, rep, _ = judge(mut(w, spread))
    check("7.5 control: L0's P1 over the pairs a hundred times wider in the second half: FAIL",
          row(rep, "L0-2000-cold")["data"].startswith("FAIL: 7.5: P1 (pairs)"), row(rep, "L0-2000-cold")["data"])

    # 7.3, amendment 3 D2: the wait before the point decides; the point's own temperature is a covariate
    r = row(judge(w)[1], "L3-2000-cold")
    check("7.3 (amendment 3 D2): L3 2000 at 62 C under load, above T_cold 55, its wait ending at 54: ok, 62 C "
          "recorded (before amendment 3: not judged, above T_cold)", r["data"] == "ok" and r["GfxTemperature"] == 62.0,
          f"{r['data']}; {r['GfxTemperature']}")

    def warm(cs):
        cs["r2-wait-L3"]["temps"][-1] = (cs["r2-wait-L3"]["temps"][-1][0], 55.25)
    rc, rep, _ = judge(mut(w, warm))
    check("7.3 control: L3 2000's wait ending at 55.25 C (T_cold 55): not judged",
          row(rep, "L3-2000-cold")["data"].startswith("not judged: 7.3: r2-wait-L3 ended at 55.25"),
          row(rep, "L3-2000-cold")["data"])
    rc, rep, _ = judge(mut(w, lambda cs: cs.pop("r2-wait-off")))
    check("7.3 control: the offset's wait absent: the offset point not judged",
          row(rep, "L1-1995-cold")["data"].startswith("not judged: 7.3: r2-wait-off: a case absent"), row(rep, "L1-1995-cold")["data"])
    rc, rep, _ = judge(mut(w, lambda cs: cs["r1-wait-L0"].update(st="FAIL", exit="8", passed=False)))
    check("7.3 control: L0 1000's wait at its cap (exit 8): not judged",
          row(rep, "L0-1000-cold")["data"].startswith("not judged: 7.3: r1-wait-L0"), row(rep, "L0-1000-cold")["data"])
    rc, rep, _ = judge(mut(w, lambda cs: cs["r2-soak"].update(st="FAIL", exit="9", passed=False)))
    check("the soaked point: its soak at the cutoff (exit 9): not judged, the matrix unchanged",
          row(rep, "L1-2000-soak")["data"].startswith("not judged: r2-soak exit 9") and row(rep, "L1-2000-cold")["data"] == "ok",
          row(rep, "L1-2000-soak")["data"])

    def cut(cs):
        cs["r3-L2-cold-A"].update(st="FAIL", exit="9", passed=False)
    rc, rep, _ = judge(mut(w, cut))
    check("7.6: exit 9 (the cutoff): not judged", row(rep, "L2-1500-cold")["data"].startswith("not judged: r3-L2-cold-A exit 9"),
          row(rep, "L2-1500-cold")["data"])

    def fail3(cs):
        cs["r3-L2-cold-A"].update(st="FAIL", exit="3", passed=False)
    rc, rep, _ = judge(mut(w, fail3))
    check("7.6: exit 3: FAIL, exit 1", rc == 1 and row(rep, "L2-1500-cold")["data"].startswith("FAIL: r3-L2-cold-A FAIL exit 3"),
          row(rep, "L2-1500-cold")["data"])

    def klog(cs):
        cs["r1-L1-cold-A"]["dmesg"] = ["amdgpu: ring gfx_0.0.0 timeout"]
    rc, rep, out = judge(mut(w, klog))
    check("kernel log: one line in a load case: STOP, its point FAIL, exit 1",
          rc == 1 and rep["stops"] and row(rep, "L1-1000-cold")["data"].startswith("FAIL: the kernel log"), str(rep["stops"]))

    def klog_stack(cs):
        cs["r1-L1-cold-A"]["dmesg"] = ["[  727.971857] pc_sample (14814) used greatest stack depth: 12200 bytes left"]
        cs["r1-set-1000"]["dmesg"] = cs["r1-set-1000"]["dmesg"] + ["[  728.000001] sh (15000) used greatest stack depth: 11800 bytes left"]
    rc, rep, out = judge(mut(w, klog_stack))
    check("kernel log (amendment 2): stack-depth lines in a load and a set case: notes, no STOP",
          not rep["stops"] and sum("stack-depth" in x for x in rep["notes"]) == 2, str(rep["stops"]))

    def klog_dtm(cs):
        cs["r1-set-1000"]["dmesg"] = cs["r1-set-1000"]["dmesg"] + ["[  366.130924] [drm] Failed to add display topology, DTM TA is not initialized."]
    rc, rep, out = judge(mut(w, klog_dtm))
    check("kernel log (amendment 4): the HDCP display-topology line in a set case: a note, no STOP",
          not rep["stops"] and any("display-topology" in x for x in rep["notes"]), str(rep["stops"]))

    def klog_dtm_like(cs):
        cs["r1-L1-cold-A"]["dmesg"] = ["[  366.130924] [drm] Failed to add display topology, DTM TA is not initialized. ring timeout"]
    rc, rep, out = judge(mut(w, klog_dtm_like))
    check("kernel log (amendment 4): a line only like the display-topology one: still a STOP",
          rc == 1 and len(rep["stops"]) == 1, str(rep["stops"]))

    def klog_stack_like(cs):
        cs["r1-L1-cold-A"]["dmesg"] = ["[  727.971857] amdgpu: used greatest stack depth: 12200 bytes left, ring reset",
                                       "[  727.971900] amdgpu: ring gfx_0.0.0 timeout x (1) used greatest stack depth: 1 bytes left"]
    rc, rep, out = judge(mut(w, klog_stack_like))
    check("kernel log (amendment 2): a line only like the stack-depth form: still a STOP",
          rc == 1 and len(rep["stops"]) == 1 and "r1-L1-cold-A" in rep["stops"][0], str(rep["stops"]))

    def klog_set(cs):
        cs["r1-set-1000"]["dmesg"] = cs["r1-set-1000"]["dmesg"][:8]
    rc, rep, out = judge(mut(w, klog_set))
    check("kernel log: a set case with 8 lines, not 9: STOP", rc == 1 and any("r1-set-1000" in s for s in rep["stops"]), str(rep["stops"]))

    def absent(cs):
        del cs["r4-L3-cold-A"]
    rc, rep, _ = judge(mut(w, absent))
    check("a case absent: its point not judged", row(rep, "L3-1000b-cold")["data"].startswith("not judged: a case absent"),
          row(rep, "L3-1000b-cold")["data"])

    rc, rep, _ = judge(w, states=None)
    check("no states: every matrix point not judged (no temperature states)",
          all(r["data"].startswith("not judged: no temperature states") for r in rep["rows"] if r["kind"] == "matrix"))

    def wrongbr(cs):
        cs["r1-L1-cold-g4096"] = copy.deepcopy(cs["r1-L1-cold-A"])
        cs["r1-L1-cold-g4096"]["role"] = J.roles()["r1-L1-cold-g4096"]
    rc, rep, _ = judge(mut(w, wrongbr))
    check("input: a branch-B case among branch A's: input error", rc == 3, str(rep))

    def nowl(cs):
        cs["titleD-2000"]["pairs"] = cs["titleD-2000"]["pairs"][:1]
    rc, rep, _ = judge(mut(w, nowl))
    check("workload: one window only: FAIL", row(rep, "titleD-2000")["data"].startswith("FAIL: fewer than two"),
          row(rep, "titleD-2000")["data"])

    # the branch alone: in world B, the samples inside pc-load-2000's windows
    br, why = J.decide_branch(wB.cases["pc-load-2000"], [])
    check("branch: samples only between dispatches -> B", br == "B", why)
    wA2 = mut(w, lambda cs: cs["pc-load-2000"]["pcs"].update(
        samples=[s for i, s in enumerate(cs["pc-load-2000"]["pcs"]["samples"]) if i % 10 == 0]))
    br, why = J.decide_branch(wA2.cases["pc-load-2000"], [])
    check("branch: fewer than 3 samples inside a repetition -> B (the control of A)", br == "B", why)

    # ---------------- the readers on written files
    with tempfile.TemporaryDirectory() as td:
        os.makedirs(os.path.join(td, "tests"))
        T = lambda n, e: os.path.join(td, "tests", f"{n}.{e}")
        rows = []

        def put(name, st="PASS", ex="0", dm=()):
            rows.append(f"{name}\tgfx-ok\t{st}\t{ex}\t1\t\t\tcmd")
            open(T(name, "dmesg"), "w").write("".join(x + "\n" for x in dm))
        load_file(T("pc-load-1000", "pms"), 1000, 4096, 65536, False)
        pcs_file(T("pc-load-1000", "pcs"), [2_000_000 + 7000 * k for k in range(200)])
        for e in ("fd0", "fd1"):
            open(T("pc-load-1000", e), "w").write("P 1 init ok\nP 2 kthreadd kthread\nP 77 x ok\nF 77 5 amdgpu 12 1000 -\n")
        put("pc-load-1000")
        load_file(T("ib-load-2000-g8192", "pms"), 2000, 8192, 65536, True)
        for e in ("fd0", "fd1"):
            open(T("ib-load-2000-g8192", e), "w").write("P 1 init ok\n")
        put("ib-load-2000-g8192")
        load_file(T("pc-mem-2x", "pms"), 1000, 4096, 131072, False)
        pcs_file(T("pc-mem-2x", "pcs"), [2_000_000 + 7000 * k for k in range(10)])
        for e in ("fd0", "fd1"):
            open(T("pc-mem-2x", e), "w").write("P 1 init ok\n")
        put("pc-mem-2x")
        put("0b-set-1000", dm=[J.UNSUPPORTED] * 9)
        open(os.path.join(td, "results.tsv"), "w").write("\n".join(rows) + "\n")
        try:
            cs = J.load_runs([td])
            c1, c2, c3 = cs["pc-load-1000"], cs["ib-load-2000-g8192"], cs["pc-mem-2x"]
            rp = c1["load"]["reps"]
            check("read: PMS1 v1, 4096 groups: 3 repetitions, no failure, one pair under load each, the clock 1000",
                  not c1["fails"] and len(rp) == 3 and all(len(r["under"]) == 1 for r in rp)
                  and abs(c1["load"]["clock"] - 1000) < 1e-6 and abs(rp[0]["q"] - 10) < 1e-9, str(c1["fails"][:2]))
            check("read: PCS1: 200 samples, 34 values summed into 14 counters",
                  len(c1["pcs"]["samples"]) == 200 and len(c1["pcs"]["samples"][0]["v"]) == 14 and not c1["fails"])
            check("read: the fdinfo snapshot: one amdgpu client, compute '-' read as 0, no other client",
                  c1["fd"][0]["clients"] == {("77", "12"): (1000, 0, "x")} and J.other_client(c1["fd"]) is None)
            pc = c2["load"]["reps"][1]["pc"]
            check("read: PMS1 v2 with kind 9 at 8192 groups: the counts summed over 2 SEs / 4 instances",
                  not c2["fails"] and pc["v"]["INSTS_VALU"] == 2 * 8192 * 22 * 1000 and pc["v"]["REQ"] == 400
                  and pc["n_se"] == 2 and pc["V"] == 34, str(c2["fails"][:2]))
            check("read: PMS1 v2 without counters, iters 131072 read from dword 2: accepted",
                  not c3["fails"] and len(c3["load"]["reps"]) == 3 and c3["load"]["reps"][0]["pc"] is None, str(c3["fails"][:2]))
        except J.InputError as e:
            check("read: the written run", False, str(e))
        # controls on files
        load_file(T("ib-load-2000-g8192", "pms"), 2000, 8192, 65536, True, marker=True)
        cs = J.load_runs([td])
        check("read control: a kind-9 copy still the marker: a data FAIL", any("marker" in f for f in cs["ib-load-2000-g8192"]["fails"]),
              str(cs["ib-load-2000-g8192"]["fails"][:1]))
        load_file(T("pc-mem-2x", "pms"), 1000, 4096, 131072, False, iters_wg=17)
        cs = J.load_runs([td])
        check("read control: one record's iters echo 131073: a data FAIL", any("iters (dword 2) not 131072" in f for f in cs["pc-mem-2x"]["fails"]),
              str(cs["pc-mem-2x"]["fails"][:1]))
        load_file(T("pc-mem-2x", "pms"), 1000, 4096, 131072, False, ver=1)
        try:
            J.load_runs([td])
            check("read control: iters 131072 in a version-1 file refused", False)
        except J.InputError:
            check("read control: iters 131072 in a version-1 file refused", True)
        load_file(T("pc-mem-2x", "pms"), 1000, 4096, 131072, False)
        pcs_file(T("pc-load-1000", "pcs"), [2_000_000 + 7000 * k for k in range(200)], decrease_at=50)
        cs = J.load_runs([td])
        check("read control: a counter decreasing in PCS1: a data FAIL", any("decreased" in f for f in cs["pc-load-1000"]["fails"]))
        open(os.path.join(td, "results.tsv"), "a").write("bogus-case\tgfx-ok\tPASS\t0\t1\t\t\tcmd\n")
        try:
            J.load_runs([td])
            check("read control: a case not in the plan refused", False)
        except J.InputError:
            check("read control: a case not in the plan refused", True)

    # ---------------- V(i)
    def ins(lst):
        out, off = [], 0
        for m, ops, size in lst:
            out.append((off, m, ops, size))
            off += size
        return out
    body = [("v_mul_f32", "v1, v2, v3", 4), ("v_mad_f32", "v1, v2, v3, v4", 8), ("s_add_u32", "s3, s3, 1", 4),
            ("s_cmp_ge_u32", "s3, s2", 4)]
    prog = [("v_mov_b32", "v0, 0", 4), ("s_mov_b32", "s3, 0", 4), ("s_branch", "4", 4)] + body + \
        [("s_cbranch_scc0", str(0x10000 - 6), 4), ("v_add_f32", "v0, v0, v1", 4), ("s_endpgm", "", 4)]
    try:
        a, b = J.vcount_linear(ins(prog))
        check("V(i): a while loop entered at its compare: V(i) = 2 i + 2", (a, b) == (2, 2), f"{a} i + {b}")
    except J.NotCountable as e:
        check("V(i): the synthetic loop", False, str(e))
    for nm, p in (("an s_cbranch_execz on the path", prog[:2] + [("s_cbranch_execz", "1", 4)] + prog[2:]),
                  ("the compare against an SGPR not modelled", [x if x[0] != "s_cmp_ge_u32" else ("s_cmp_ge_u32", "s3, s9", 4) for x in prog])):
        try:
            J.vcount_linear(ins(p))
            check(f"V(i) control: {nm}: refused", False)
        except J.NotCountable:
            check(f"V(i) control: {nm}: refused", True)
    try:
        vt = J.vtable_load()
        check("V table: tests/perf/char_vcount.json matches aco/*.bin (sha256) for the three kernels", set(vt) == set(J.VBLOBS))
    except J.InputError as e:
        check("V table: tests/perf/char_vcount.json", False, str(e))

    # ---------------- the states
    idle = [(k * 10 ** 9, 40.0 + (0.5 if k < 60 else 0)) for k in range(121)]
    soak = [(k * 10 ** 9, 50.0 + min(k, 300) / 10) for k in range(601)]
    s = J.states_of(idle, soak)
    check("states: T_idle 40, T_max 80, dT 40, T_cold 50, T_hot 70",
          (s["T_idle"], s["T_max"], s["dT"], s["T_cold"], s["T_hot"]) == (40.0, 80.0, 40.0, 50.0, 70.0), str(s))
    try:
        J.states_of(idle, [(k * 10 ** 9, 30.0) for k in range(100)])
        check("states control: a soak no hotter than idle refused", False)
    except J.InputError:
        check("states control: a soak no hotter than idle refused", True)
    env = J.states_env(s)
    with tempfile.NamedTemporaryFile("w", suffix=".env", delete=False) as f:
        f.write(env)
    try:
        back = J.read_states_env(f.name)
    finally:
        os.unlink(f.name)
    check("states: the env file reads back", back == {"T_cold": 50.0, "T_hot": 70.0, "dT": 40.0}, str(back))

    # ---------------- the plan
    with tempfile.TemporaryDirectory() as td:
        p = os.path.join(td, "perf-char.tests")
        txt = J.render_plan()
        open(p, "w", encoding="utf-8", newline="").write(txt)
        quiet = lambda *a: None
        check("plan: every stated run in its stated order (plan_order.py)", plan_order.check(p, out=quiet) == 0)
        L = txt.split("\n")
        i = next(k for k, l in enumerate(L) if l.startswith("r1-L1-cold-A "))
        L[i], L[i - 1] = L[i - 1], L[i]
        open(p, "w", encoding="utf-8", newline="").write("\n".join(L))
        check("plan control: a load moved before its ref: refused by plan_order.py", plan_order.check(p, out=quiet) == 1)
    cases, runs = J.model()
    cmds = [c[3] for c in cases]
    check("plan: every case gfx-ok, run 6's launcher cases included (amendment 1 B2)",
          all(c[1] == "gfx-ok" for c in cases))
    check("plan: runs 0a-5 open with the safe-mode case, run 6 with the launcher's (amendment 1 B2)",
          all(J.roles()[runs[r][0]]["kind"] == "pre" and (J.SAFE if r != "6" else J.LAUNCHER_ON) ==
              next(c[3] for c in cases if c[0] == runs[r][0]) for r in runs))
    check("plan: no '|' inside a command, no sudo, no game path but the gameD placeholder",
          all("|" not in c and "sudo" not in c for c in cmds) and
          all("private/" not in c or '"$HOME/ariel-lab/private/gameD/title"' in c for c in cmds))
    check("plan: char_case.sh given what it runs as its first three arguments (ArielOS ships only what a "
          "case names; char_deploy.py), and no case sources ./ (os_build_targets would build it)",
          all(c.startswith(f"sh tests/perf/char_case.sh {J.CASE_HELPERS} ") for c in cmds if "char_case.sh" in c)
          and any("char_case.sh" in c for c in cmds) and not any(". ./" in c for c in cmds))
    check("plan: the clock set only by gpu-clock-set with clk_pairs/*.pair, inside 1000-2000",
          all(int(c[5]["P"]) in (1000, 1003, 1500, 1504, 1995, 2000) for c in cases if c[5]["kind"] == "set")
          and all(("clk_pairs/" in c[3]) == (c[5]["kind"] == "set") for c in cases))
    check("plan: every run ends at 1000 MHz (its last set case)",
          all(next(n for n in reversed(runs[r]) if J.roles()[n]["kind"] == "set").endswith(("set-1000", "set-1000-end"))
              for r in runs if r != "0b") and runs["0b"][-1] == "0b-set-1000-end")

    amendment3_worlds(check, w, wB)
    mutation_worlds(check, w, wB)
    amendment3_mutation_worlds(check, w, wB)
    n_ok = sum(res)
    print(f"{n_ok} of {len(res)} checks")
    return 0 if n_ok == len(res) else 1


# ---------------------------------------------------------------- amendment 3's worlds
def amendment3_worlds(check, w, wB):
    """K-b' and its control (D1), the K-b report (F1), the observation of a run of amendment 2's plan,
    and the reader of --count-brackets' kind-9 records."""
    v1 = J.V(VT, "alu_aco_clock", 1)
    V65 = J.V(VT, "alu_aco_clock", 65536)

    def kb2(rep):
        return rep["K"]["K-b'"]["result"]

    def bump(case, k, x, field="INSTS_VALU"):
        return lambda cs: cs[case]["load"]["reps"][k]["pc"]["v"].update(
            {field: cs[case]["load"]["reps"][k]["pc"]["v"].get(field, 0) + x})

    def bumpb(case, k, j, x, field="INSTS_VALU"):
        return lambda cs: cs[case]["load"]["reps"][k]["bpc"][j]["v"].update(
            {field: cs[case]["load"]["reps"][k]["bpc"][j]["v"].get(field, 0) + x})

    # the rule before amendment 3 against the one after: run 0b's in-IB counts with the leftover observed
    def leftover0b(cs):
        for P in (1000, 2000):
            for g in (4096, 8192):
                for k, r in enumerate(cs[f"ib-load-{P}-g{g}"]["load"]["reps"]):
                    r["pc"]["v"]["INSTS_VALU"] += v1 if k == 0 else 2 * v1
    rc, rep, out = judge(mut(wB, leftover0b))
    check("D1: run 0b's in-IB counts with the bracket leftover (as observed): K-b FAIL on record, K-b' PASS, "
          "INSTS_VALU and INSTS_LDS used (before amendment 3: rejected)",
          rep["K"]["K-b"]["result"].startswith("FAIL: no single n") and kb2(rep) == "PASS"
          and not {"INSTS_VALU", "INSTS_LDS"} & rep["rejected"], f"{rep['K']['K-b']['result']}; {kb2(rep)}; {rep['rejected']}")
    check("F1: K-b's in-IB line sums every dispatch, with the excess per dispatch (run 0b's report printed the "
          "first dispatch under a total-looking label)",
          any(f"summed over 20 dispatches: measured {20 * 4096 * V65 + 39 * v1}" in x and "excess over n = 1 min "
              f"{v1}, median {2 * v1}, max {2 * v1}" in x for x in out), [x for x in out if "ib-load-1000-g4096" in x][:1])
    rc, rep, _ = judge(mut(wB, lambda cs: (leftover0b(cs), cs.pop("kb-1000-g8192-cb"))))
    check("D1: run 0b' not usable (a case absent) and K-b failing: K-b' not judged, INSTS_VALU rejected",
          kb2(rep).startswith("not judged") and "INSTS_VALU" in rep["rejected"], f"{kb2(rep)}; {rep['rejected']}")
    rc, rep, _ = judge(mut(w, lambda cs: cs.pop("kb-1000-g8192-cb")))
    check("D1: run 0b' not usable and K-b passing: nothing rejected by K-b'", kb2(rep).startswith("not judged")
          and not {"INSTS_VALU", "INSTS_LDS"} & rep["rejected"], f"{kb2(rep)}; {rep['rejected']}")
    for nm, fn, want in (
            ("the slope one VALU off (every 8192 dispatch + 1)", lambda cs: [r["pc"]["v"].update(
                INSTS_VALU=r["pc"]["v"]["INSTS_VALU"] + 1) for r in cs["kb-1000-g8192"]["load"]["reps"]],
             "FAIL: the slope is not n"),
            ("control: a counted case's load dispatch with the leftover (rep 4 + 2 V(1))",
             bump("kb-1000-g4096-cb", 4, 2 * v1), "FAIL: control: kb-1000-g4096-cb: a load dispatch"),
            ("control: a bracket window 2 V(1) (rep 6, the closing one)", bumpb("kb-1000-g8192-cb", 6, 1, v1),
             "FAIL: control: kb-1000-g8192-cb: a bracket window"),
            ("mechanism: a plain case's rep 3 excess 3 V(1)", bump("kb-1000-g4096", 3, v1), "FAIL: mechanism: kb-1000-g4096"),
            ("INSTS_LDS 5 in a bracket window", bumpb("kb-1000-g4096-cb", 2, 0, 5, "INSTS_LDS"),
             "FAIL: INSTS_LDS not 0"),
            ("INSTS_LDS 5 in a plain case's load dispatch", bump("kb-1000-g8192", 3, 5, "INSTS_LDS"),
             "FAIL: INSTS_LDS not 0"),
            ("control: repetition 5's opening bracket window 2 V(1) (only repetition 0's is excepted)",
             bumpb("kb-1000-g4096-cb", 5, 0, v1), "FAIL: control: kb-1000-g4096-cb: a bracket window"),
            ("INSTS_VALU 64 over 0b2-pc-idle", lambda cs: cs["0b2-pc-idle"]["pcs"]["samples"][-1]["v"].update(INSTS_VALU=64),
             "FAIL: INSTS_VALU 64 in the idle window"),
            ("the counted cases without their bracket windows (kind 9 missing)",
             lambda cs: [r.update(bpc=None) for r in cs["kb-1000-g4096-cb"]["load"]["reps"]],
             "FAIL: kb-1000-g4096-cb: the bracket windows not recorded")):
        rc, rep, _ = judge(mut(w, fn))
        check(f"K-b' control: {nm}: {want}, INSTS_VALU rejected", kb2(rep).startswith(want)
              and "INSTS_VALU" in rep["rejected"], kb2(rep))
    rc, rep, _ = judge(mut(w, bumpb("kb-1000-g4096-cb", 0, 0, 5 * v1)))
    check("K-b': repetition 0's opening bracket window holding what ran before (7 V(1)): reported, PASS",
          kb2(rep) == "PASS" and f"repetition 0's opening {7 * v1}" in rep["K"]["K-b'"]["info"], kb2(rep))
    rc, rep, _ = judge(mut(w, bump("kb-1000-g8192", 0, v1)))
    check("K-b': a plain case's repetition 0 at 2 V(1) (history): reported, PASS", kb2(rep) == "PASS", kb2(rep))
    rc, rep, _ = judge(World("B", n=2).build())
    check("K-b' with n = 2 (every count doubled, V(1) windows too): PASS, n 2", kb2(rep) == "PASS"
          and rep["K"]["K-b'"]["n"] == 2, kb2(rep) + " n " + str(rep["K"]["K-b'"].get("n")))

    # the observation (--observe): a run of amendment 2's plan, read with its cases, never judged
    ow = World("B", legacy=True)
    ow.cp = 50_000_000
    for L, st in (("L1", "cold"), ("L1", "hot"), ("L3", "hot")):
        ow.ref(f"r1-ref-{L}-{st}-B", 1000, st)
        ow.sensor(f"r1-{L}-{st}", 1000, L, st)
    ow.case("r1-topup-L1", temps=[(0, 71.0)])
    rc, rep, out = judge(wB, observed=ow.cases)
    ob = rep.get("observed") or {}
    ids_ = [r["id"] for r in ob.get("rows", [])]
    check("observation: run 1-B's cases (amendment 2's plan) read and reported, its hot points included, none in the "
          "table, the verdict unchanged", rc == 0 and "L1-1000-hot" in ids_ and
          next(r for r in ob["rows"] if r["id"] == "L1-1000-hot")["data"] == "ok" and
          not any(r["state"] == "hot" for r in rep["table"]["points"]) and any(x.startswith("observation") for x in out),
          f"rc {rc}; {ids_[:4]}")
    check("observation control: amendment 2's hot cases are not the plan's (the main runs refuse them)",
          "r1-L1-hot-g4096" in J.roles(True) and "r1-L1-hot-g4096" not in J.roles() and "r1-topup-L1" not in J.roles())

    # the reader: --count-brackets' kind-9 records after each bracket
    with tempfile.TemporaryDirectory() as td:
        os.makedirs(os.path.join(td, "tests"))
        T = lambda n, e: os.path.join(td, "tests", f"{n}.{e}")     # noqa: E731

        def run_with(cb_file, name="kb-1000-g4096-cb", groups=4096):
            load_file(T(name, "pms"), 1000, groups, 65536, True, cb=cb_file)
            for e_ in ("fd0", "fd1"):
                open(T(name, e_), "w").write("P 1 init ok\n")
            open(T(name, "dmesg"), "w").write("")
            open(os.path.join(td, "results.tsv"), "w").write(f"{name}\tgfx-ok\tPASS\t0\t1\t\t\tcmd\n")
            return J.load_runs([td])[name]
        try:
            c = run_with(True)
            bp = c["load"]["reps"][1]["bpc"]
            check("read (--count-brackets): a kind 9 after each bracket, groups 1, both windows decoded, each in its "
                  "place (the opening's 4 x 61, the closing's 2 x 61)",
                  not c["fails"] and bp is not None and bp[0]["v"]["INSTS_VALU"] == 4 * 61 and bp[1]["v"]["INSTS_VALU"] == 2 * 61,
                  str(c["fails"][:2]))
        except J.InputError as ex:
            check("read (--count-brackets): the written file", False, str(ex))
        try:
            run_with(False)
            check("read control: a --count-brackets case without the brackets' kind 9: refused", False)
        except J.InputError:
            check("read control: a --count-brackets case without the brackets' kind 9: refused", True)
        try:
            run_with("swap")
            check("read control: the brackets' kind 9 with their seq swapped (1 after the opening): refused", False)
        except J.InputError:
            check("read control: the brackets' kind 9 with their seq swapped (1 after the opening): refused", True)
        try:
            run_with(True, name="kb-1000-g4096")
            check("read control: brackets' kind 9 in a case without --count-brackets: refused", False)
        except J.InputError:
            check("read control: brackets' kind 9 in a case without --count-brackets: refused", True)


# ---------------------------------------------------------------- the mutation run's worlds
def mutation_worlds(check, w, wB):
    """Worlds and unit checks added by S7's mutation run (char_mutate.py): each sits at a rule's
    boundary, or holds the case one rule alone decides. No rule changes here."""
    def data(rep, pid):
        return row(rep, pid)["data"]

    # ---- 7.5's m (amendment 1 B1): the smallest m, at the bound itself, and an odd n
    a = math.comb(4, 2) / math.comb(8, 2)
    check("7.5 nb_m: alpha exactly C(4, 2) / C(8, 2) gives m = 2 (<= alpha)", J.nb_m(8, a)[0] == 2, str(J.nb_m(8, a)))
    want = next(m for m in range(1, 6) if math.comb(5, m) / math.comb(9, m) <= 0.05)
    check(f"7.5 nb_m: n = 9, the second half 5 values: m = {want}", J.nb_m(9, 0.05)[0] == want, str(J.nb_m(9, 0.05)))
    check("dev: all zeros is 0", J.dev([0, 0, 0]) == 0.0)

    # ---- the kernel log: a set case's 9 lines must all be the Unsupported line, and no more
    for nm, fn in (("one of a set case's 9 lines another message", lambda L: L[:8] + ["amdgpu: ring gfx timeout"]),
                   ("a set case with 10 Unsupported lines", lambda L: L + L[:1])):
        rc, rep, _ = judge(mut(w, lambda cs: cs["r2-set-2000"].update(dmesg=fn(cs["r2-set-2000"]["dmesg"]))))
        check(f"kernel log: {nm}: STOP", rc == 1 and any("r2-set-2000" in s for s in rep["stops"]), str(rep["stops"]))

    # ---- 7.6: exits 8, 48 and 49 leave the point not judged, as 9 does
    for ex in (8, 48, 49):
        rc, rep, _ = judge(mut(w, lambda cs: cs["r3-L2-cold-A"].update(st="FAIL", exit=str(ex), passed=False)))
        check(f"7.6: exit {ex}: not judged", data(rep, "L2-1500-cold").startswith(f"not judged: r3-L2-cold-A exit {ex}"),
              data(rep, "L2-1500-cold"))
    # ---- 7.6: exit 7 is overdraw's 85 C cutoff in an L4 case (not judged), pm_sample's failed mid read elsewhere (FAIL)
    rc, rep, _ = judge(mut(w, lambda cs: cs["r1-L4-cold"].update(st="FAIL", exit="7", passed=False)))
    check("7.6: exit 7 in an L4 case (overdraw's cutoff): not judged",
          data(rep, "L4-1000-cold").startswith("not judged: r1-L4-cold exit 7"), data(rep, "L4-1000-cold"))
    rc, rep, _ = judge(mut(w, lambda cs: cs["r3-L2-cold-A"].update(st="FAIL", exit="7", passed=False)))
    check("7.6: exit 7 in a pm_sample load case (a failed mid read): FAIL, exit 1",
          rc == 1 and data(rep, "L2-1500-cold").startswith("FAIL: r3-L2-cold-A FAIL exit 7"), data(rep, "L2-1500-cold"))
    plan = J.render_plan()
    check("the plan header lists exit 7 (overdraw's cutoff) and exit 13 (pm_sample's EXIT_SIGNAL)",
          "#!exit 7 = overdraw" in plan and "#!exit 13 = " in plan)
    rc, rep, _ = judge(mut(w, lambda cs: cs["r1-L3-cold-A"]["fails"].append("records: synthetic")))
    check("a case's data check failing: its point FAIL, exit 1", rc == 1 and data(rep, "L3-1000-cold").startswith(
        "FAIL: r1-L3-cold-A: records: synthetic"), data(rep, "L3-1000-cold"))

    # ---- 7.2: the SE / GL2C counts the same in every file
    rc, rep, _ = judge(mut(w, lambda cs: cs["r2-L2-cold-A"]["pcs"].update(n_se=4)))
    check("7.2: one PCS1 file with 4 SEs: FAIL, exit 1", rc == 1 and any("SE / GL2C counts differ" in f for f in rep["fails"]),
          str(rep["fails"]))
    rc, rep, _ = judge(mut(wB, lambda cs: [r["pc"].update(n_gl2c=8) for r in cs["r2-L2-cold-g8192"]["load"]["reps"]]))
    check("7.2: one kind-9 file with 8 GL2C instances: FAIL", any("SE / GL2C counts differ" in f for f in rep["fails"]),
          str(rep["fails"]))

    # ---- the branch: exactly 3 samples inside every repetition is A; a sample reaching past max r0 does not count
    def branch_with(extra):
        c = copy.deepcopy(w.cases["pc-load-2000"])
        ss = []
        for r in c["load"]["reps"]:
            ss += [{"cp_s": x, "cp_e": x + 30, "t0": 0, "t1": 0, "v": {}} for x in (r["w0"], r["w0"] + 500, r["w0"] + 1000)[:2 + (not extra)]]
            if extra:
                ss.append({"cp_s": r["w1"] - 10, "cp_e": r["w1"] + 20, "t0": 0, "t1": 0, "v": {}})
        c["pcs"]["samples"] = ss
        return J.decide_branch(c, [])[0]
    check("branch: exactly 3 samples inside each repetition -> A", branch_with(False) == "A")
    check("branch: 2 inside and one ending past max r0 -> B", branch_with(True) == "B")
    smp = lambda s, e: {"cp_s": s, "cp_e": e, "v": {"X": s}}     # noqa: E731
    check("windows: a pair whose second sample ends past hi is not a window",
          J.windows({"samples": [smp(100, 130), smp(200, 230)]}, 100, 220) == [])
    # bracket_counts: the last sample ending by c0, the first starting from c1, none reaching a neighbour
    S1 = {"samples": [smp(80, 99), smp(90, 110), smp(210, 230)]}
    S2 = {"samples": [smp(80, 99), smp(290, 320), smp(410, 430)]}
    b1, b2 = J.bracket_counts(S1, [(100, 200)], "X"), J.bracket_counts(S2, [(100, 200), (300, 400)], "X")
    check("bracket counts: s_lo the last sample ending by c0 (one straddling c0 is not it)", b1 == [210 - 80], str(b1))
    check("bracket counts: a bracketing sample reaching into a neighbour's span: not attributable", b2 == [None, None], str(b2))

    # ---- 4.2.1 B: the slope, its premise and its tolerance
    def gcase(N, Y, w0=None, w1=None):
        return {"load": {"reps": [{"pc": {"v": {"X": n}}, "c0": 0, "c1": y, "w0": (w0 or [500] * len(Y))[i],
                                   "w1": y - (w1 or [500] * len(Y))[i]} for i, (n, y) in enumerate(zip(N, Y))]}}
    q, L = 9.97, 2500
    Y4, Y8 = [300000, 300030, 299970], [600000, 600060, 599940]
    s = J.slope(gcase([q * (y + L) for y in Y4], Y4), gcase([q * (y + L) for y in Y8], Y8), "X")
    check("slope: counts with a launch term q (Y + 2500): s = q exactly (the launch removed)", abs(s["s"] / q - 1) < 1e-12, str(s["s"]))
    N4, N8 = [1000, 1010, 990], [2000, 2040, 1960]
    s = J.slope(gcase(N4, Y4), gcase(N8, Y8), "X")
    t = (0.02 * 2000 + 0.01 * 1000) / 1000 + (1e-4 * 600000 + 1e-4 * 300000) / 300000
    check(f"slope: tol_s = (dev N8 N8 + dev N4 N4) / dN + (dev Y8 Y8 + dev Y4 Y4) / dY = {t:.6g}", abs(s["tol"] / t - 1) < 1e-9,
          str(s["tol"]))
    s = J.slope(gcase(N4, Y8), gcase(N8, Y4), "X")
    check("slope: N growing but Y not: not ok", not s["ok"])
    lt = J.launch_tail(gcase(N4, Y4), gcase(N8, Y8, w0=[1500] * 3))[0]
    check("launch / tail: the launch three times longer at 8192: refused", lt is not None and lt.startswith("the launch differs"), str(lt))
    lt = J.launch_tail(gcase(N4, Y4, w0=[-5] * 3), gcase(N8, Y8, w0=[-5] * 3))[0]
    check("launch / tail: a launch not positive: refused", lt is not None and "not positive" in lt, str(lt))
    lt = J.launch_tail(gcase(N4, Y4), gcase(N8, Y8, w0=[500, 505, 520]))[0]
    check("launch / tail: 8192's launch 1 % longer, inside dev(4096) 0 + dev(8192) 3 %: accepted", lt is None, str(lt))
    lt, add = J.launch_tail(gcase(N4, Y4), gcase(N8, Y8, w1=[1700] * 3), tail_in_tol=True)
    check("launch / tail (amendment 3 D4): L3's tail 1200 ticks longer at 8192: accepted, 1200 / (600000 - 300000) "
          "= 0.004 added", lt is None and abs(add - 0.004) < 1e-15, f"{lt}; {add}")
    lt, add = J.launch_tail(gcase(N4, Y4), gcase(N8, Y8, w1=[1700] * 3))
    check("launch / tail: the same tail without D4 (any other load): refused", lt is not None and lt.startswith("the tail differs")
          and add is None, str(lt))
    lt, add = J.launch_tail(gcase(N4, Y4), gcase(N8, Y8, w0=[1500] * 3, w1=[1700] * 3), tail_in_tol=True)
    check("launch / tail (D4 control): L3's launch three times longer: still refused", lt is not None
          and lt.startswith("the launch differs"), str(lt))

    # ---- the pairs (amendment 3 D3): P1 the mean, its dev over the repetitions' means, T the median,
    # ThrottlerStatus the largest
    pr = lambda P1, T=50.0, thr=0: {"P1": P1, "T": T, "thr": thr}     # noqa: E731
    ps = J.pairs_stats([[pr(10.0), pr(12.0, 50.0, 4)], [pr(11.0, 60.0), pr(11.0)]])
    check("pairs: dev_P1 over the repetitions' means (11, 11): 0; P1 the mean 11; T the median 50; ThrottlerStatus "
          "the largest 4", ps["dev_P1"] == 0.0 and ps["P1"] == 11.0 and ps["T"] == 50.0 and ps["thr"] == 4, str(ps))
    ps = J.pairs_stats([[pr(49.433), pr(49.433), pr(48.716)], [pr(49.433), pr(48.716), pr(48.716)]])
    check("pairs (amendment 3 D3): readings on a 0.717 W step: P1 the mean 49.0745, dev_P1 of the means "
          "(49.194, 48.955) 2.44e-3 (before amendment 3: the median 49.0745 of two medians, dev of medians 7.3e-3)",
          abs(ps["P1"] - 49.0745) < 1e-9 and abs(ps["dev_P1"] - (49.194 / 49.0745 - 1)) < 1e-9, str(ps))

    # ---- K-a: the tolerance has both terms (GUI_ACTIVE's dev and q's dev), at its boundary
    def ka_parts(cs):
        tg, dq, gq = {}, {}, {}
        for P in (1000, 2000):
            c = cs[f"pc-load-{P}"]
            rr = [x for x in J.per_rep_rates(c, "GUI_ACTIVE") if x is not None]
            qs = [r["q"] for r in c["load"]["reps"]]
            tg[P], dq[P], gq[P] = J.dev(rr), J.dev(qs), J.med(rr) / J.med(qs)
        return tg[1000] + tg[2000], dq[1000] + dq[2000], gq[2000] / gq[1000] - 1
    tgs, dqs, e0 = ka_parts(w.cases)
    x = (1 + 0.5 * (max(tgs, dqs) + tgs + dqs)) / (1 + e0) - 1
    ww = mut(w, lambda cs: [s.update(v=dict(s["v"], GUI_ACTIVE=s["v"]["GUI_ACTIVE"] * (1 + x)))
                            for s in cs["pc-load-2000"]["pcs"]["samples"]])
    rc, rep, _ = judge(ww)
    check(f"K-a: GUI_ACTIVE at 2000 off by halfway between max(dev GUI_ACTIVE {tgs:.2g}, dev q {dqs:.2g}) and their sum: PASS",
          rep["K"]["K-a"]["result"] == "PASS", rep["K"]["K-a"]["result"] + f" (err {rep['K']['K-a'].get('err')}, tol {rep['K']['K-a'].get('tol')})")

    # ---- K-b: every case with its precondition counts, the noclk case does not; the FMA loads' LDS
    for nm, ww, want in (
            ("pc-mem-2x one VALU over (a K-c case counts in K-b)", mut(w, lambda cs: cs["pc-mem-2x"]["pcs"]["samples"][-1]["v"].update(
                INSTS_VALU=cs["pc-mem-2x"]["pcs"]["samples"][-1]["v"]["INSTS_VALU"] + 1)), "FAIL: no single n"),
            ("the noclk case 64 VALU over (not K-b's: K-d reports it)", mut(w, lambda cs: cs["pc-alu-4096-noclk"]["pcs"]["samples"][-1]["v"].update(
                INSTS_VALU=cs["pc-alu-4096-noclk"]["pcs"]["samples"][-1]["v"]["INSTS_VALU"] + 64)), "PASS"),
            ("INSTS_LDS 7 in pc-load-1000 (the FMA blob under pm_sample)", mut(w, lambda cs: cs["pc-load-1000"]["pcs"]["samples"][-1]["v"].update(
                INSTS_LDS=7)), "FAIL: INSTS_LDS not 0 in the FMA kernel"),
            ("the sampler started after the first dispatch", mut(w, lambda cs: cs["pc-load-1000"]["pcs"].update(
                samples=cs["pc-load-1000"]["pcs"]["samples"][8:])), "FAIL: a case's sampler coverage")):
        rc, rep, _ = judge(ww)
        check(f"K-b: {nm}: {want}", rep["K"]["K-b"]["result"].startswith(want), rep["K"]["K-b"]["result"])
    rc, rep, _ = judge(mut(w, lambda cs: (cs["ib-load-1000-g4096"]["load"]["reps"][3]["pc"]["v"].update(
        INSTS_VALU=cs["ib-load-1000-g4096"]["load"]["reps"][3]["pc"]["v"]["INSTS_VALU"] + 1), cs.pop("0b2-pc-idle"))))
    check("K-b failing, K-b' not judged (run 0b' not usable): INSTS_VALU and INSTS_LDS rejected",
          {"INSTS_VALU", "INSTS_LDS"} <= rep["rejected"], str(rep["rejected"]))
    rc, rep, _ = judge(mut(w, lambda cs: cs["ib-load-1000-g4096"]["load"]["reps"][3]["pc"]["v"].update(
        INSTS_VALU=cs["ib-load-1000-g4096"]["load"]["reps"][3]["pc"]["v"]["INSTS_VALU"] + 1)))
    check("K-b failing, K-b' passing (amendment 3 D1): INSTS_VALU and INSTS_LDS used", rep["K"]["K-b'"]["result"] == "PASS"
          and not {"INSTS_VALU", "INSTS_LDS"} & rep["rejected"], str(rep["rejected"]))

    # ---- K-c: each tolerance at work (the medians off by eps, one dispatch 3 eps: dev 2 eps), and 3 dispatches
    def kc_world(case, eps=1e-4):
        def fn(cs):
            c = cs[case]
            ss = c["pcs"]["samples"]
            r = (c.get("alu") or c["load"])["reps"][5]
            for x in ss:
                x["v"] = dict(x["v"], REQ=x["v"]["REQ"] * (1 + eps))
            lo = [x for x in ss if x["cp_e"] <= r["c0"]][-1]
            hi = next(x for x in ss if x["cp_s"] >= r["c1"])
            add = 2 * eps * (hi["v"]["REQ"] - lo["v"]["REQ"])
            for x in ss:
                if x["cp_s"] >= r["c1"]:
                    x["v"]["REQ"] += add
        return mut(w, fn)
    for case, nm in (("pc-mem-2x", "REQ doubling"), ("pc-alu-8192-1000", "the FMA kernel's REQ")):
        rc, rep, _ = judge(kc_world(case))
        check(f"K-c: {nm} 1e-4 off with dev 2e-4 in its series: PASS (the tolerance's dev)", rep["K"]["K-c"]["result"] == "PASS",
              rep["K"]["K-c"]["result"] + " " + rep["K"]["K-c"].get("info", ""))

    def two(cs):
        c = cs["pc-mem-1x"]
        c0 = c["load"]["reps"][2]["c0"]
        c["pcs"]["samples"] = [s for s in c["pcs"]["samples"] if s["cp_s"] < c0]
    rc, rep, _ = judge(mut(w, two))
    check("K-c: two dispatches attributable in pc-mem-1x: not judged", rep["K"]["K-c"]["result"].startswith(
        "not judged: fewer than 3"), rep["K"]["K-c"]["result"])

    # ---- W_q: the run's refs of the clock and state that passed, and at least two of them
    def wq_world(cs):
        for n, c in cs.items():
            r = c["role"]
            if r["kind"] == "ref" and r.get("state") in ("off", "soak"):
                c["q"] = [x * 1.001 for x in c["q"]]
            if r["kind"] == "ref" and r.get("run") == 4:
                c["q"] = [x * 1.001 for x in c["q"]]
        cs["r1-ref-L4-cold-A"].update(st="FAIL", exit="3", passed=False, q=[x * 1.01 for x in cs["r1-ref-L4-cold-A"]["q"]])
    ww = mut(w, wq_world)
    rc, rep, _ = judge(ww)
    qs = [J.med(ww.cases[f"r1-ref-{L}-cold-A"]["q"]) for L in ("L1", "L2", "L3", "L0")]
    want = max(abs(a / b - 1) for a in qs for b in qs)
    check("W_q(1000, cold): run 1's passing cold refs only (the offset's, the soaked point's, run 4 and a failed ref "
          "1e-3 / 1e-2 apart left out)",
          abs(row(rep, "L1-1000-cold")["W_q"] - want) < 1e-15, f"{row(rep, 'L1-1000-cold')['W_q']} want {want}")

    def lone(keep, run, st):
        def fn(cs):
            for L in ("L1", "L2", "L3", "L4", "L0"):
                if L != keep:
                    del cs[f"r{run}-ref-{L}-{st}-A"]
        return fn
    rc, rep, _ = judge(mut(w, lone("L1", 3, "cold")))
    check("W_q: L1 1500 cold's ref the only one passed: not judged (W_q)", data(rep, "L1-1500-cold").startswith("not judged: W_q"),
          data(rep, "L1-1500-cold"))
    rc, rep, _ = judge(mut(w, lone("L4", 2, "cold")))
    check("W_q: L4 2000 cold's ref the only one passed: not judged (W_q)", data(rep, "L4-2000-cold").startswith("not judged: W_q"),
          data(rep, "L4-2000-cold"))

    # ---- a sensor point: its ref's client, its fields
    rc, rep, _ = judge(mut(w, lambda cs: cs["r1-ref-L2-cold-A"].update(fd=(snap([("700", "3", 10, 0)]), snap([("700", "3", 99, 0)])))))
    check("7.2 A: another client during the point's ref: not judged", data(rep, "L2-1000-cold").startswith(
        "not judged: 7.2: another client"), data(rep, "L2-1000-cold"))
    rc, rep, _ = judge(w)
    srows = [r for r in rep["rows"] if r["load"] in J.SENSOR and r["data"] == "ok" and r["kind"] != "soak"]
    check("sensor rows: C_COUNT = c_COUNT / q_H, dev_q_L > 0", all(r["C_COUNT"] == r["c_COUNT"] / r["q_H"] and r["dev_q_L"] > 0
                                                                   for r in srows))
    rc, rep, _ = judge(mut(wB, lambda cs: [r.update(q=r["q"] * 1.002) for r in cs["r1-L1-cold-g8192"]["load"]["reps"]]))
    check("branch B: q_H at 8192 0.2 % above 4096's: dev_q_H over both grids (> 9e-4)", row(rep, "L1-1000-cold")["dev_q_H"] > 9e-4,
          str(row(rep, "L1-1000-cold")["dev_q_H"]))
    rc, rep, _ = judge(mut(w, lambda cs: cs["r2-L1-cold-A"].update(fd=None)))
    check("7.2: no fdinfo snapshots: not proven, not judged", "no fdinfo snapshots" in data(rep, "L1-2000-cold"), data(rep, "L1-2000-cold"))

    # ---- 7.3 at its bound (amendment 3 D2): a wait ending at T_cold is cold; 0.01 C above is not
    def temps(cs):
        for n, T in (("r1-wait-L1", 55.0), ("r1-wait-L2", 55.01)):
            cs[n]["temps"][-1] = (cs[n]["temps"][-1][0], T)
    rc, rep, _ = judge(mut(w, temps))
    check("7.3: a wait ending at T_cold (55) ok, one ending at 55.01 not judged",
          data(rep, "L1-1000-cold") == "ok" and data(rep, "L2-1000-cold").startswith("not judged: 7.3"),
          f"{data(rep, 'L1-1000-cold')}; {data(rep, 'L2-1000-cold')}")
    rc, rep, _ = judge(mut(w, lambda cs: cs["r1-wait-L4"].update(temps=[])))
    check("7.3: a wait that read no temperature: not judged", data(rep, "L4-1000-cold").startswith(
        "not judged: 7.3: r1-wait-L4 read no temperature"), data(rep, "L4-1000-cold"))

    # ---- L0 / L4: frames 10 .. F-10, the pairs inside, P1 the median
    base_rep = judge(w)[1]

    def burst(cs):
        c = cs["r1-L4-cold"]
        cut = c["frames"][3][0] * c["pcs"]["khz"] / 1e6
        for s in c["pcs"]["samples"]:
            if s["cp_s"] >= cut:
                s["v"] = dict(s["v"], COUNT=s["v"]["COUNT"] + 10 ** 7)
        for p in c["pairs"][:5]:
            p["P1"] *= 3
    rc, rep, _ = judge(mut(w, burst))
    r0, r1 = row(base_rep, "L4-1000-cold"), row(rep, "L4-1000-cold")
    check("L4: a COUNT burst in frame 3 and five pairs at 3x before frame 10: c_COUNT and dev_P1 as without them",
          abs(r1["c_COUNT"] / r0["c_COUNT"] - 1) < 1e-12 and r1["dev_P1"] < 0.01, f"{r1['c_COUNT']} / {r0['c_COUNT']}; {r1['dev_P1']}")
    rc, rep, _ = judge(mut(w, lambda cs: cs["r1-L4-cold"].update(frames=cs["r1-L4-cold"]["frames"][:20])))
    check("L4: 20 frames: FAIL (fewer than 21)", data(rep, "L4-1000-cold").startswith("FAIL: overdraw wrote fewer than 21"),
          data(rep, "L4-1000-cold"))
    ww = mut(w, lambda cs: cs["r2-L0-cold"]["pairs"][0].update(P1=90.0))
    rc, rep, _ = judge(ww)
    c = ww.cases["r2-L0-cold"]
    fit = J.fit_line(c["pcs"])
    lo, hi = J.cp_of(fit, c["pairs"][0]["t0"]), J.cp_of(fit, c["pairs"][-1]["t1"])
    inn = [p["P1"] for p in c["pairs"] if lo <= J.cp_of(fit, p["t0"]) and J.cp_of(fit, p["t1"]) <= hi]
    check("L0 (amendment 3 D3): one pair at 3x: P1 the mean of the pairs (before amendment 3: the median, within 0.2 % "
          "of 30 W)", abs(row(rep, "L0-2000-cold")["P1"] - sum(inn) / len(inn)) < 1e-9
          and row(rep, "L0-2000-cold")["P1"] > 30 * 1.01, str(row(rep, "L0-2000-cold")["P1"]))

    # ---- the workloads (runs 5, 6)
    def wl(cs):
        cs["r5-ref-1000-b"]["q"] = [x * 1.001 for x in cs["r5-ref-1000-b"]["q"]]
        for k in range(11, 20):
            cs["r5-ref-2000-a"]["q"][k] *= 1.01
    ww = mut(w, wl)
    rc, rep, _ = judge(ww)
    qa, qb = ww.cases["r5-ref-1000-a"]["q"], ww.cases["r5-ref-1000-b"]["q"]
    r = row(rep, "titleD-1000")
    check("workload: q_L and dev_q_L over both refs' 40 repetitions (A17)", r["q_L"] == J.med(qa + qb) and r["dev_q_L"] == J.dev(qa + qb),
          str(r)[:150])
    check("workload: a late 1 % step in the ref before title D 2000: FAIL 7.5", data(rep, "titleD-2000").startswith("FAIL: 7.5"),
          data(rep, "titleD-2000"))
    check("workload: three 1 s windows in 3 s, each c_COUNT = 0.6 q_H per CP tick",
          len(r["windows"]) == 3 and all(abs(x["c_COUNT"] / (0.6 * w.qH(1000, "L1", "cold")) - 1) < 1e-6 for x in r["windows"]),
          str([x["c_COUNT"] for x in r["windows"]]))

    def off20(cs):
        ss = cs["titleD-1000"]["pcs"]["samples"]
        ss[len(ss) // 2]["t0"] += 20_000_000
        ss[len(ss) // 2]["t1"] += 20_000_000
    rc, rep, _ = judge(mut(w, off20))
    check("workload: one sample 20 ms off the CP line: within B19's 50 ms, ok", data(rep, "titleD-1000") == "ok", data(rep, "titleD-1000"))

    def flat(cs):
        ss = cs["titleD-1000"]["pcs"]["samples"]
        lo = ss[0]["cp_s"]
        w1 = [i for i, x in enumerate(ss) if lo + KHZ * 1000 <= x["cp_s"] < lo + 2 * KHZ * 1000]
        c0, step = ss[w1[0]]["v"]["COUNT"], ss[w1[-1]]["v"]["COUNT"] - ss[w1[0]]["v"]["COUNT"]
        for i, x in enumerate(ss):
            if i in w1:
                x["v"] = dict(x["v"], COUNT=c0)
            elif i > w1[-1]:
                x["v"] = dict(x["v"], COUNT=x["v"]["COUNT"] - step)
    rc, rep, _ = judge(mut(w, flat))
    r = row(rep, "titleD-1000")
    check("workload: COUNT still in the second second: that window left out (c_COUNT > 0), char_fit reads the table",
          len(r["windows"]) == 2 and rep.get("q1") is not None, f"{len(r['windows'])} windows; q1 {rep.get('q1') is not None}")

    def straddle(cs):
        c = cs["titleD-2000"]
        lo = c["pcs"]["samples"][0]["cp_s"]
        a, b = mono(lo + KHZ * 1000), mono(lo + 2 * KHZ * 1000)
        c["pairs"] = [p for p in c["pairs"] if not a <= p["t0"] < b] + [{"t0": b - 10_000_000, "t1": b + 10_000_000,
                                                                          "P1": 60.0, "T": 55.0, "thr": 0}]
    rc, rep, _ = judge(mut(w, straddle))
    check("workload: a pair across the 2 s boundary is in no window (the second window without pairs, left out)",
          len(row(rep, "titleD-2000")["windows"]) == 2, str(len(row(rep, "titleD-2000")["windows"])))

    # ---- H-cnt: the control's point, the median, the tolerance's three terms at the boundary
    rc, rep, _ = judge(mut(w, lambda cs: cs.pop("r2-ref-L1-cold-A")))
    check("H-cnt: L1-2000-cold not judged: NOT A CLOCK, the control not judged", rep["hcnt"]["class"] == "NOT A CLOCK"
          and "not judged" in rep["hcnt"]["why"], rep["hcnt"]["why"])
    rc, rep, _ = judge(mut(w, lambda cs: [s.update(v=dict(s["v"], COUNT=s["v"]["COUNT"] * 1.01))
                                          for s in cs["r3-L3-cold-A"]["pcs"]["samples"]]))
    check("H-cnt: one point's COUNT 1 % high: the rule fails there only (the median)", rep["hcnt"]["why"] ==
          "the rule fails at ['L3-1500-cold']", rep["hcnt"]["why"])

    def wqup(cs):
        cs["r1-ref-L2-cold-A"]["q"] = [x * (1 + 3e-4) for x in cs["r1-ref-L2-cold-A"]["q"]]
    w3 = mut(w, wqup)
    rep = judge(w3)[1]
    pts = [r for r in rep["rows"] if r["kind"] == "matrix" and r["load"] in J.SENSOR and r["data"] == "ok"]
    C = {r["id"]: r["c_COUNT"] / r["q_H"] for r in pts}
    M = J.med(list(C.values()))
    cand = [r for r in pts if r["id"].endswith("-1000-cold") and C[r["id"]] > M]
    if not cand:
        check("H-cnt boundary world: a run-1 cold point above the median", False, str(C))
    else:
        p = max(cand, key=lambda r: C[r["id"]])
        parts = (rep["extra"][p["id"]]["tol_c"]["COUNT"], p["dev_q_H"], p["W_q"])
        tgt = sum(parts) - 0.5 * min(parts)
        x = (1 + tgt) * M / C[p["id"]] - 1
        case = "r1-" + p["id"].split("-")[0] + "-cold-A"
        rep = judge(mut(w3, lambda cs: [s.update(v=dict(s["v"], COUNT=s["v"]["COUNT"] * (1 + x)))
                                        for s in cs[case]["pcs"]["samples"]]))[1]
        check(f"H-cnt: {p['id']} off by its tolerance less half its smallest term (tol_c, dev q_H, W_q = "
              f"{', '.join(f'{v:.2g}' for v in parts)}): COUNTER CLOCK", rep["hcnt"]["class"] == "COUNTER CLOCK",
              rep["hcnt"].get("why", "") + " " + rep["hcnt"].get("info", ""))

    # ---- run 0c in the inputs, and --branch against run 0b
    def run0c(ti, tm):
        def fn(cs):
            for n, T, secs in (("idle-120s", ti, 120), ("soak-2000-600s", tm, 600)):
                role = J.roles()[n]
                cs[n] = {"name": n, "role": role, "st": "PASS", "exit": "0", "fails": [], "passed": True, "fd": None,
                         "run_dir": "synthetic", "dmesg": [], "temps": [(k * 10 ** 9, T) for k in range(secs + 1)]}
        return mut(w, fn)
    rc, rep, _ = judge(run0c(48.0, 72.0), states=None)
    check("run 0c read: T_cold 54, T_hot 66 from its cases; the points judged", rep.get("states") is not None and
          rep["states"]["T_cold"] == 54.0 and rep["states"]["T_hot"] == 66.0 and data(rep, "L1-1000-cold") == "ok",
          str(rep.get("states")))
    rc, rep, _ = judge(run0c(48.0, 72.0))
    check("run 0c against another states file (55 / 65): input error", rc == 3, str(rep)[:120])
    rc, rep, _ = judge(w, branch="B")
    check("--branch B while pc-load-2000 gives A: input error", rc == 3, str(rep)[:120])

    # ---- the states (4.4 A): the last 60 s, floor / ceil to 0.01, the 84.99 bound
    idle = [(k * 10 ** 9, 40.0 + k / 10) for k in range(121)]      # the last 60 s: median 49.0
    soak = [(k * 10 ** 9, 80.35) for k in range(601)]
    s = J.states_of(idle, soak)
    check("states: a ramp's median over exactly the last 60 s (49.0); T_cold floor 56.83, T_hot ceil 72.52",
          (s["T_idle"], s["T_cold"], s["T_hot"]) == (49.0, 56.83, 72.52), str(s))
    try:
        J.states_of([(k * 10 ** 9, 60.0) for k in range(121)], [(k * 10 ** 9, 95.0) for k in range(601)])
        check("states control: T_hot above 84.99 refused", False)
    except J.InputError:
        check("states control: T_hot above 84.99 refused", True)

    # ---- V(i): the walk refuses what it cannot follow
    def ins(lst):
        out, off = [], 0
        for m, ops, size in lst:
            out.append((off, m, ops, size))
            off += size
        return out
    body = [("v_mul_f32", "v1, v2, v3", 4), ("s_add_u32", "s3, s3, 1", 4), ("s_cmp_ge_u32", "s3, s2", 4)]
    loop = [("s_mov_b32", "s3, 0", 4)] + body + [("s_cbranch_scc0", str(0x10000 - 4), 4), ("s_endpgm", "", 4)]
    back = ("s_cbranch_scc0", str(0x10000 - 5), 4)    # to v_mul when one instruction sits before the branch
    cases_v = (
        ("an s_setpc_b64 on the path", loop[:1] + [("s_setpc_b64", "s[4:5]", 4)] + loop[1:]),
        ("a branch on iters > 2 (V not linear in i)", [("s_cmp_gt_u32", "s2, 2", 4), ("s_cbranch_scc0", "1", 4),
                                                         ("v_add_f32", "v0, v0, v1", 4)] + loop),
        ("an s_and_b32 between the compare and the branch",
         loop[:4] + [("s_and_b32", "s6, s6, s7", 4), back, ("s_endpgm", "", 4)]),
        ("the counter rewritten by s_lshl_b32 before the compare",
         loop[:3] + [("s_lshl_b32", "s3, s3, 1", 4), loop[3], back, ("s_endpgm", "", 4)]))
    try:
        a_, b_ = J.vcount_linear(ins(loop))
        check("V(i) control's loop: V(i) = i", (a_, b_) == (1, 0), f"{a_} i + {b_}")
    except J.NotCountable as e:
        check("V(i) control's loop", False, str(e))
    for nm, p in cases_v:
        try:
            J.vcount_linear(ins(p))
            check(f"V(i) control: {nm}: refused", False)
        except J.NotCountable:
            check(f"V(i) control: {nm}: refused", True)

    # ---- the readers: each record and file check alone
    recs = rec_bytes(4, 7, 1000, 9000, 1000)

    def clk(b, n=4, it=7):
        f = []
        J.clk_check(b, 0, n, it, "x", f)
        return f
    check("records: the synthetic dispatch records pass", clk(recs) == [], str(clk(recs)))
    for nm, k, v in (("magic", 0, 0), ("workgroup index", 1, 9), ("pad dword 3", 3, 1), ("pad dword 13", 13, 1),
                     ("m1 <= m0", 8, 0), ("r1 <= r0", 10, 0)):
        b = bytearray(recs)
        struct.pack_into("<I", b, 64 * 2 + 4 * k, v)
        if k in (8, 10):
            struct.pack_into("<I", b, 64 * 2 + 4 * (k + 1), 0)
        check(f"records control: {nm} wrong in one record: a data FAIL", clk(bytes(b)) != [], nm)
    check("records control: one record short: a data FAIL", clk(recs[:-64]) != [])
    pcb = bytearray(pc_rec(4096, 1000, 5000, {"INSTS_VALU": 100}))
    struct.pack_into("<2Q", pcb, 16 + 16 * 34, 5000, 4000)
    f = []
    J.decode_pc(bytes(pcb), 4096, "x", f)
    check("kind 9 control: cp_e before cp_s: a data FAIL", any("cp_s >= cp_e" in x for x in f), str(f))
    with tempfile.TemporaryDirectory() as td:
        p = os.path.join(td, "s.pcs")
        pcs_file(p, [2_000_000 + 7000 * k for k in range(6)])
        f = []
        S = J.read_pcs(p, f)
        check("PCS1: INSTS_VALU summed over 2 SEs (sample 1: 14 + 22)", S["samples"][1]["v"]["INSTS_VALU"] == 36 and not f,
              str(S["samples"][1]["v"].get("INSTS_VALU")))
        raw = bytearray(open(p, "rb").read())
        o = 96 + 16 * 34
        for nm, off, val, frag in (("sample 3's cp_s before sample 2's", o + 312 * 3 + 24, 2_000_000, "cp_s not after"),
                                   ("the header's GL2C count 3 (34 values for 30)", 20, 3, "the counts give"),
                                   ("the sampler's stop 2", 44, 2, "stopped on a failure")):
            b = bytearray(raw)
            struct.pack_into("<Q" if off > 96 else "<I", b, off, val)
            open(p, "wb").write(b)
            f = []
            J.read_pcs(p, f)
            check(f"PCS1 control: {nm}: a data FAIL", any(frag in x for x in f), str(f))
        os.makedirs(os.path.join(td, "tests"))
        T = lambda n, e: os.path.join(td, "tests", f"{n}.{e}")       # noqa: E731
        load_file(T("pc-mem-1x", "pms"), 1000, 4096, 65536, True)
        pcs_file(T("pc-mem-1x", "pcs"), [2_000_000 + 7000 * k for k in range(10)])
        open(T("pc-mem-1x", "dmesg"), "w").write("")
        open(os.path.join(td, "results.tsv"), "w").write("pc-mem-1x\tgfx-ok\tPASS\t0\t1\t\t\tcmd\n")
        try:
            J.load_runs([td])
            check("read control: a kind-9 record in a case without --counters refused", False)
        except J.InputError:
            check("read control: a kind-9 record in a case without --counters refused", True)
        load_file(T("pc-mem-1x", "pms"), 1000, 4096, 65536, False, swap_c=True)
        cs = J.load_runs([td])
        check("read control: c0 after c1 in repetition 1's dispatch record: a data FAIL",
              any("c0 >= c1" in x for x in cs["pc-mem-1x"]["fails"]), str(cs["pc-mem-1x"]["fails"][:2]))
        load_file(T("pc-mem-1x", "pms"), 1000, 4096, 65536, False)
        rp = J.load_runs([td])["pc-mem-1x"]["load"]["reps"][0]
        # rec_bytes: workgroup wg's r0 = c0 + 500 + wg * step, r1 = r0 + L (c0 2_005_000, c1 c0 + 300000)
        c0, c1 = 2_005_000, 2_305_000
        L_, step = (c1 - c0) // 4, (c1 - c0 - 1000 - (c1 - c0) // 4) // 4096
        check("read: the window [min r1, max r0] from the records", (rp["w0"], rp["w1"]) == (c0 + 500 + L_, c0 + 500 + 4095 * step),
              f"{rp['w0']}, {rp['w1']}")



def amendment3_mutation_worlds(check, w, wB):
    """Worlds added by amendment 3's mutation run (char_mutate.py): K-c' tolerance at each term's
    bound, the stack-depth form's edges, the soaked point's client, a failed wait, P1 the mean. No
    rule changes here."""
    def data(rep, pid):
        return row(rep, pid)["data"]

    # ---- K-c': each dev term of the tolerance at its bound (one dispatch delta off in one case: that
    # case's dev N = delta, every other dev 0), the medians (not the means), the control's form
    def kcw(out_it, delta, shift_it, s):
        def fn(cs):
            for x in cs[f"kc-1000-i{shift_it}"]["load"]["reps"]:
                x["pc"]["v"]["REQ"] += s
            cs[f"kc-1000-i{out_it}"]["load"]["reps"][7]["pc"]["v"]["REQ"] += delta
        r = judge(mut(w, fn))[1]["K"]["K-c'"]
        return r["result"], r.get("info", "")
    for nm, args, want in (
            ("N(131072) 99 off, one 131072 dispatch 100 off (tol 1 x 100; the mean would be 104 off)",
             (131072, 100, 131072, 99), "PASS"),
            ("N(131072) 250 off, one 65536 dispatch 100 off (tol 3 x 100)", (65536, 100, 131072, 250), "PASS"),
            ("N(131072) 190 off, one 32768 dispatch 100 off (tol 2 x 100)", (32768, 100, 131072, 190), "PASS")):
        res, info = kcw(*args)
        check(f"K-c' tolerance: {nm}: {want}", res == want, f"{res}; {info}")
    K = KC2_EXTRA                       # |N(131072) - 2 N(65536)| = |N(65536) - 2 N(32768)| = K here
    for nm, args in (
            ("one 65536 dispatch K / 2 + 100 off: the doubling within 2 dev(65536) N(65536)", (65536, K // 2 + 100, 65536, 0)),
            ("one 131072 dispatch K + 100 off: the doubling within dev(131072) N(131072)", (131072, K + 100, 131072, 0)),
            ("N(131072) 20 up, one 131072 dispatch K - 10 off: N(131072) - 2 N(65536) within, N(65536) - "
             "2 N(32768) not (the control's form)", (131072, K - 10, 131072, 20))):
        res, info = kcw(*args)
        check(f"K-c' control at its bound: {nm}: FAIL, not discriminating",
              res.startswith("FAIL: the control (K-c's doubling) passes"), f"{res}; {info}")

    # ---- amendment 2: the stack-depth form's edges, each line in a case of its own
    lines = {"r1-L1-cold-A": "[  727.971857] abcdefghijklmnop (14814) used greatest stack depth: 12200 bytes left",
             "r1-L2-cold-A": "[  727.971857] amdgpu: ring gfx timeout pc_sample (14814) used greatest stack depth: 12200 bytes left",
             "r1-L3-cold-A": "[  727.971857] pc_sample (14814) used greatest stack depth: 12200 bytes left, ring reset",
             "r2-L1-cold-A": "[  727.971857] pc_sample (14814) used greatest stack depth: many bytes left"}
    rc, rep, _ = judge(mut(w, lambda cs: [cs[n].update(dmesg=[x]) for n, x in lines.items()]))
    check("kernel log (amendment 2): a 16-character comm, a line with text before the comm, text after 'bytes "
          "left', a count not a number: each a STOP",
          rc == 1 and all(any(s.startswith(f"kernel log: {n}:") for s in rep["stops"]) for n in lines), str(rep["stops"]))

    # ---- D2: the soaked point's other client; a failed wait case
    rc, rep, _ = judge(mut(w, lambda cs: cs["r2-L1-soak-A"].update(fd=(snap([("700", "3", 10, 0)]),
                                                                      snap([("700", "3", 10, 999)])))))
    check("the soaked point with another client's compute time moved: not judged, 7.2",
          data(rep, "L1-2000-soak").startswith("not judged: 7.2: another client"), data(rep, "L1-2000-soak"))
    rc, rep, _ = judge(mut(w, lambda cs: cs["r1-wait-L1"].update(st="FAIL", exit="3", passed=False)))
    check("7.3: the wait case failing (exit 3): its point FAIL, exit 1",
          rc == 1 and data(rep, "L1-1000-cold").startswith("FAIL: r1-wait-L1"), data(rep, "L1-1000-cold"))

    # ---- D3: P1 the mean over the pairs; 7.5's P1 series the repetitions' means; a window's P1 its mean
    def one_high(cs):
        cs["r1-L1-cold-g4096"]["load"]["reps"][0]["under"][0]["P1"] += 10.0
    wh = mut(wB, one_high)
    rc, rep, _ = judge(wh)
    allp = [p["P1"] for g in (4096, 8192) for x in wh.cases[f"r1-L1-cold-g{g}"]["load"]["reps"] for p in x["under"]]
    r = row(rep, "L1-1000-cold")
    check("D3: one pair 10 W high: the point's P1 the mean of every pair (the median would not move)",
          r["data"] == "ok" and abs(r["P1"] - J.mean(allp)) < 1e-9 and abs(r["P1"] - J.med(allp)) > 0.1,
          f"{r['data']}; {r['P1']} vs {J.mean(allp)}")

    def third_pair(cs):
        for k, x in enumerate(cs["r1-L1-cold-g4096"]["load"]["reps"]):
            p = x["under"][0]
            x["under"] = [dict(p), dict(p), dict(p, P1=p["P1"] + (3.0 if k >= 11 else 0.0))]
    rc, rep, _ = judge(mut(wB, third_pair))
    check("D3 / 7.5: three pairs a repetition, the third 3 W high in repetitions 11-19 (9, m in B): the repetitions' means "
          "move (7.5 FAIL on P1), their medians would not", data(rep, "L1-1000-cold").startswith("FAIL: 7.5: P1:"),
          data(rep, "L1-1000-cold"))

    def first_pair(cs):
        cs["titleD-1000"]["pairs"][0]["P1"] = 90.0
    rc, rep, _ = judge(mut(w, first_pair))
    wn = row(rep, "titleD-1000")["windows"] or [{}]
    check("D3: a workload window's P1 the mean of its pairs (one pair 30 W high moves its window's mean)",
          wn[0].get("P1", 0) > 60.5 and all(abs(x["P1"] - 60.0) < 1e-9 for x in wn[1:]), str([x.get("P1") for x in wn]))


if __name__ == "__main__":
    sys.exit(run())
