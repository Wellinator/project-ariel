#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: amendment 8 H3, the hypothesis H-target for GetGfxclkFrequency
(0x37), judged beside section 6's verdict (never in place of it).

    smuclk_target.py RUN2 RUN3 RUN8     section 6's verdict of freq, then T1-T3 and H-target
    smuclk_target.py --selftest         H3's worlds (amendment 8's table) on section 9's board

H-target: 0x37 answers the firmware's ramped set point, sampled and held about 1 ms; the clock
follows it, and the load's drop at a fixed set point is not in the answer. Written after the
first set (runs 2, 3, 8 of 2026-11-29) and judged only on attempt 2 (amendment 8 H4).

- T1: every read of rd-ctl-P-freq and every read under load of rd-load-P-freq answers exactly P
  at 1000 and 2000, and section 5's H-disc holds at 2000.
- T2: in each repetition of the judged ramp (window 2's reads from t1 to the arrived window) v
  never falls, changes at least T2_MIN_CHANGES times, and the median interval between successive
  changes (a change at the midpoint of the last old read's tb and the first new read's ta; the
  first change excluded) lies in [T2_LO, T2_HI].
- T3: every discriminating ramp read has lo' <= u <= hi: hi section 6's, lo' the pre window of
  the span moved T3_BACK earlier (with eB); reads with undefined moved windows not counted; at
  least T3_MIN_COUNTED of each repetition's discriminating reads counted.

Judged only when section 6's verdict reached rules 4-9 (no FAIL); else "not judged".
Exit: 0 printed (any outcome); 1 an input error. --selftest: 0 only when every world gives its
stated outcome.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import smuclk_verdict as V  # noqa: E402

TICK_MS = V.TICK_MS
T2_MIN_CHANGES = 15                 # H3: at least 15 changes (22 seen in the first set; ~21 for 22 ms held 1 ms)
T2_LO, T2_HI = 8 * TICK_MS // 10, 12 * TICK_MS // 10    # H3: [0.8, 1.2] ms
T3_BACK = 12 * TICK_MS // 10        # H3: the span moved 1.2 ms earlier
T3_MIN_COUNTED = 0.9                # H3: at least 90 % of the discriminating reads counted
MSG = "freq"


def med(xs):
    s = sorted(xs)
    n = len(s)
    return s[n // 2] if n % 2 else (s[n // 2 - 1] + s[n // 2]) / 2


def t1_rule(X):
    st, ld, S = X["st"], X["ld"], X["num"]["S"]
    bad = []
    for P in V.POINTS:
        for k, rep, _ in st[P]["ra"]:
            n = sum(1 for v in rep["v"] if v != P)
            if n:
                bad.append(f"rd-ctl-{P}-{MSG} r{k}: {n} reads not {P}")
        nl = 0
        for k, lr, _, ul in ld[P]["rd"]:
            nl += len(ul)
            n = sum(1 for i in ul if lr["v"][i] != P)
            if n:
                bad.append(f"rd-load-{P}-{MSG} r{k}: {n} reads under load not {P}")
        if nl == 0:
            bad.append(f"rd-load-{P}-{MSG}: no read under load")
    if not S[2000]["Hdisc"]:
        bad.append("H-disc does not hold at 2000")
    return not bad, bad


def changes(rep, idx):
    """[(time, old, new)] of v's changes over the reads idx (in order)."""
    out = []
    for a, b in zip(idx, idx[1:]):
        if rep["v"][b] != rep["v"][a]:
            out.append(((rep["tb"][a] + rep["ta"][b]) / 2, rep["v"][a], rep["v"][b]))
    return out


def t2_rule(X):
    rows = X["rp"][f"{V.RAMP}-{MSG}"]
    bad, info = [], []
    for row in rows:
        rep, t1, A0 = row["rep"], row["t1"], row["A0"]
        idx = [i for i, (ta, w) in enumerate(zip(rep["ta"], rep["win"])) if w == 2 and t1 <= ta < A0]
        ch = changes(rep, idx)
        falls = sum(1 for _, a, b in ch if b < a)
        iv = [b[0] - a[0] for a, b in zip(ch, ch[1:])][1:]
        m = med(iv) if iv else None
        info.append((row["k"], len(ch), falls, m))
        if falls:
            bad.append(f"r{row['k']}: v falls {falls} times")
        if len(ch) < T2_MIN_CHANGES:
            bad.append(f"r{row['k']}: {len(ch)} changes, fewer than {T2_MIN_CHANGES}")
        if m is None or not T2_LO <= m <= T2_HI:
            bad.append(f"r{row['k']}: median interval "
                       f"{'none' if m is None else f'{m / TICK_MS:.3f} ms'} outside "
                       f"[{T2_LO / TICK_MS:.1f}, {T2_HI / TICK_MS:.1f}] ms")
    return not bad, bad, info


def t3_rule(X):
    rows = X["rp"][f"{V.RAMP}-{MSG}"]
    eB = X["num"]["eB"]
    bad, info = [], []
    for row in rows:
        rep, an, vB, qB = row["rep"], row["an"], row["v_B"], row["q_B"]
        disc = sorted(row["cls"])
        counted = out = 0
        for i in disc:
            back = V.shifted(rep, an, i, -T3_BACK)
            if back is None:
                continue
            counted += 1
            u = rep["v"][i] / vB
            if not back[0] / qB * (1 - eB) <= u <= an["post"][i] / qB * (1 + eB):
                out += 1
        info.append((row["k"], len(disc), counted, out))
        if not disc or counted < T3_MIN_COUNTED * len(disc):
            bad.append(f"r{row['k']}: {counted} of {len(disc)} discriminating reads counted")
        if out:
            bad.append(f"r{row['k']}: {out} reads outside [lo', hi]")
    return not bad, bad, info


def judge_target(X):
    """{'outcome', 'T': {T1, T2, T3: (ok, why)}, 'info'}; outcome 'not judged' before rules 4-9."""
    if X["rule"] < 4 or "rp" not in X:
        return {"outcome": f"not judged (section 6: {X['cls']}, rule {X['rule']})", "T": {}, "info": {}}
    ok1, b1 = t1_rule(X)
    ok2, b2, i2 = t2_rule(X)
    ok3, b3, i3 = t3_rule(X)
    T = {"T1": (ok1, b1), "T2": (ok2, b2), "T3": (ok3, b3)}
    failed = [k for k, (ok, _) in T.items() if not ok]
    outcome = "SUPPORTED" if not failed else f"NOT SUPPORTED ({' / '.join(failed)})"
    return {"outcome": outcome, "T": T, "info": {"T2": i2, "T3": i3}}


def report(R, out=sys.stdout):
    pr = lambda *a: print(*a, file=out)
    for k, (ok, why) in R["T"].items():
        pr(f"  {k}: {'holds' if ok else 'fails'}" + (f": {'; '.join(why[:6])}" if why else ""))
    for k, n, f, m in R["info"].get("T2", []):
        pr(f"  T2 r{k}: {n} changes, {f} falls, median interval "
           f"{'-' if m is None else f'{m / TICK_MS:.3f} ms'}")
    for k, d, c, o in R["info"].get("T3", []):
        pr(f"  T3 r{k}: discriminating {d}, counted {c}, outside {o}")
    pr(f"H-TARGET (amendment 8 H3, beside section 6's verdict): {R['outcome']}")


def main(argv):
    if argv[1:2] == ["--selftest"]:
        return selftest()
    if len(argv) != 4:
        print(__doc__)
        return 1
    try:
        runs = {w: V.load_run(p, w) for w, p in zip(("2", "3", "8"), argv[1:])}
        X = V.judge_message(MSG, runs)
    except (V.sj.InputError, V.cj.InputError, OSError) as e:
        print(f"INPUT ERROR: {e}")
        return 1
    print(f"section 6, {MSG}: {X['cls']} (rule {X['rule']})")
    report(judge_target(X))
    return 0


# ---------------------------------------------------------------- selftest (amendment 8's table)

def held(period, phase=37_000):
    """tu: the last tick of a hold of `period` ticks (phase from the repetition's base)."""
    def fn(meta, ta, tb):
        mid = (ta + tb) / 2
        if period is None:
            return mid
        p0 = meta["T"] + phase
        return p0 + math.floor((mid - p0) / period) * period
    return fn


def v_target(hold):
    def fn(meta, i, ta, tb, idx):
        if meta["kind"] != "ramp":
            return meta["P"]
        if tb <= meta["t0"]:
            return 1000
        c = meta["clock"]
        return round(2000 * c.f_at(hold(meta, ta, tb)) / c.f[-1])
    return fn


def v_held_clock(hold):
    tgt = v_target(hold)

    def fn(meta, i, ta, tb, idx):
        if meta["kind"] in ("steady", "load"):
            P = meta["P"]
            return round(P * meta["clock"].f_at((ta + tb) / 2) / V.QL[P])
        return tgt(meta, i, ta, tb, idx)
    return fn


def one_off(fn):
    """fn, but read 40 of rd-ctl-1000 r0 answers P + 1 (T1 on a steady read alone)."""
    def g(meta, i, ta, tb, idx):
        v = fn(meta, i, ta, tb, idx)
        return v + 1 if (meta["kind"], meta["P"], meta["k"], i) == ("steady", 1000, 0, 40) else v
    return g


def one_fall(fn):
    """fn, but the ramp read starting 10.5 ms after t1 answers the value held 2 ms earlier."""
    per = V.READ_T + V.POLL_T + V.GAP_RAMP

    def g(meta, i, ta, tb, idx):
        if meta["kind"] == "ramp" and 0 <= ta - meta["t1"] - 105 * TICK_MS // 10 < per:
            return fn(meta, i, ta - 2 * TICK_MS, tb - 2 * TICK_MS, idx)
        return fn(meta, i, ta, tb, idx)
    return g


def late(fn, d):
    """fn, but the ramp reads answer 1000 until t1 + d (the answer starts moving late)."""
    def g(meta, i, ta, tb, idx):
        if meta["kind"] == "ramp" and tb > meta["t0"] and ta < meta["t1"] + d:
            return 1000
        return fn(meta, i, ta, tb, idx)
    return g


def selftest():
    bad, n = [], [0]

    def check(name, ok, info=""):
        n[0] += 1
        print(f"{'ok' if ok else 'FAIL'}: {name}" + (f" ({info})" if info and not ok else ""))
        if not ok:
            bad.append(name)

    B = V.Base()
    try:
        base = B.runs()
        worlds = [
            ("held target", v_target(held(TICK_MS)), "SUPPORTED", {}),
            ("held clock", v_held_clock(held(TICK_MS)), "NOT SUPPORTED (T1)", {}),
            ("true clock", V.v_true, None, {"T1": False, "T2": False, "T3": True}),
            ("true request", V.v_request, None, {"T1": True, "T2": False, "T3": False}),
            ("target, no hold", v_target(held(None)), "NOT SUPPORTED (T2)", {}),
            ("target, 2 ms hold", v_target(held(2 * TICK_MS)), None, {"T1": True, "T2": False, "T3": False}),
            # the mutation run's gaps closed (smuclk_mutate.py), each outcome from H3's text
            ("held target, one steady read 1 MHz high (rd-ctl-1000 r0)", one_off(v_target(held(TICK_MS))),
             "NOT SUPPORTED (T1)", {}),
            ("held target, one ramp read an older held value (v falls)", one_fall(v_target(held(TICK_MS))),
             None, {"T2": False}),
            ("held target, held from t1 + 12 ms only (about 11 changes)",
             late(v_target(held(TICK_MS)), 12 * TICK_MS), None, {"T2": False}),
            ("target, 1.4 ms hold (16 changes, median outside [0.8, 1.2] ms)",
             v_target(held(14 * TICK_MS // 10)), None, {"T2": False}),
            ("target, 1.15 ms hold (median 1.13 ms on the read lattice)",
             v_target(held(115 * TICK_MS // 100)), None, {"T2": True}),
        ]
        for name, fn, want, wantT in worlds:
            X = V.judge_message(MSG, V.set_v(base, fn))
            R = judge_target(X)
            got = {k: ok for k, (ok, _) in R["T"].items()}
            if want is not None:
                ok = R["outcome"] == want
            else:
                ok = bool(got) and all(got[k] == v for k, v in wantT.items())
            check(f"world '{name}': {want or wantT} (section 6 {X['cls']})", ok,
                  f"got {R['outcome']}; {R['T']}; {R['info']}")
        # T1's H-disc: the load at 2000 run at the light clock (q_H(2000) = q_L(2000)), held target
        hb = base
        for k in range(V.REPS):
            hb = V.replace_rep(hb, "3", "load", f"rd-load-2000-{MSG}", k,
                               dict(V.synth_load(2000, k, q_scale=V.QL[2000] / V.QH[2000]),
                                    name=f"rd-load-2000-{MSG}-r{k}.bin"))
        X = V.judge_message(MSG, V.set_v(hb, v_target(held(TICK_MS))))
        R = judge_target(X)
        hd = X.get("num", {}).get("S", {}).get(2000, {}).get("Hdisc")
        check(f"world 'held target, the load at 2000 at the light clock': H-disc false at 2000, "
              f"NOT SUPPORTED (T1) (section 6 {X['cls']})",
              hd is False and R["outcome"] == "NOT SUPPORTED (T1)", f"H-disc {hd}; got {R['outcome']}; {R['T']}")
        # the gate: a FAIL of section 6 is never judged
        X = V.judge_message(MSG, V.set_v(base, V.V_WORLDS["counter"]))
        R = judge_target(X)
        check("a section 6 FAIL: H-target not judged", R["outcome"].startswith("not judged"), R["outcome"])
    finally:
        V.LOAD_KLOG_PER_REP = B.saved_klog
    print(f"{n[0] - len(bad)} of {n[0]} checks passed")
    if bad:
        print("FAILED: " + "; ".join(bad))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
