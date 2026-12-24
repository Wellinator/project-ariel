#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S8: the fit and the validation (offline, on S7's point table).

    char_fit.py TABLE.json     Q1 reported (amendment 3 D2: the offset controls' resolution, the
                               soaked point, the T terms), M-P (9.2), M-D (9.3), their controls
                               c1-c5, from one point table
    char_fit.py --selftest     synthetic worlds with known coefficients: every class, each control
                               failing alone, the input checks

The design is research/bc250-power-characterization.md sections 4.6, 8.2 and 9 (approved
2026-11-29, To decide 8 answered "read it"). The table is written by char_judge.py (sections 7-8);
this script reads only the table. Amendment 1 (research/bc250-power-characterization/amendment-1.md)
rules where the design's text is ambiguous (its A1-A20); its B2: the launcher's drop is described,
not judged (its q_L is measured beside the launcher); its A20: a form linear in f per load passes
at 1500 on its own r_max, so D-pow and D-act are told apart only by title D under COUNTER CLOCK.
Amendment 3 (amendment-3.md) D2: the matrix is cold only (every point from an idle heatsink), the die
temperature of each point a covariate; Q1 is reported, never judged (q1_report()): 8.2's offset
controls give each clock's resolution, the soaked point (L1 at 2000 after a 600 s soak) is set
against L1 2000 cold, and each judged model is refitted with one more column, c_T u, u = T - (a + b
P1) the point's die temperature less the line fitted on the training points' own (P1, T) (the heat
the point's power does not explain): its coefficient, the share of T's spread u holds (rho) and the
r_max with it are printed; they change no class. D3: P1 is the mean over the pairs under load.

INPUT FORMAT "ariel-charfit-2" (one JSON object; every value a JSON number unless stated):

    {"format": "ariel-charfit-2",
     "f_rt_mhz": 100,                  # f = f_rt q: the nominal MHz per unit of q (section 4.6)
     "hcnt_class": "COUNTER CLOCK" | "NOT A CLOCK",   # 8.3's class (char_judge.py's)
     "rejected_counters": ["REQ", ...],   # counters K-a .. K-c rejected (8.1): not used here
     "dT": 15.0 | null,                # run 0c's T_max - T_idle (C), reported with Q1's class
     "points": [ROW, ...]}

    ROW (one per point; every field present, null where the row's kind has no value):
      id          string, unique
      kind        "matrix" (section 5's 15 cold points, amendment 3 D2) | "offset" (8.2's L1 cold
                  at P + k) | "repeat" (run 4, L1 / L3 at 1000 cold) | "soak" (D2: L1 at 2000 after
                  run 2's 600 s soak, at most one; described only) | "workload" (runs 5 / 6)
      load        "L0".."L4" (matrix, offset, repeat) | "titleD" | "launcher" (workload)
      P           the clock point, 1000 | 1500 | 2000 (an offset row: its base P)
      P_req       the request in MHz: P, or P + k (1003, 1504, 1995) for an offset row
      state       "cold" ("soaked" for the soak row, null for a workload)
      held_out    true for the 1500 matrix rows and every workload row (checked against 9.2/9.3)
      data        "ok" | "FAIL: <reason>" (a data check of section 7 failed) |
                  "not judged: <reason>" (7.2's other client or fdinfo not proven, 7.3 between
                  states, 7.6 exit 8 / 9); only "ok" rows need the numeric fields
      P1, dev_P1  the mean of Current.Power[1] (W) over the pairs under load (amendment 3 D3); dev
                  (S3's) of the repetitions' means (L0 / L4: of the pairs)
      q_H, dev_q_H   sensor loads L1-L3 and offset rows: the clock under the load
      q_L, dev_q_L   matrix and offset rows (the ref case before the load); a workload: the two refs
                  around its case pooled (amendment 1 A17); optional on a workload
      W_q         W_q(P, state) of section 8 (matrix; the soak row: W_q(2000, cold), optional); a
                  workload: |q_L(before) / q_L(after) - 1|
      c_INSTS_VALU, c_INSTS_LDS, c_INSTS_EXP, c_REQ, c_COUNT, c_GUI_ACTIVE
                  counts per CP tick under the load (8.3 / 9.1), summed over SEs and instances
      C_COUNT, C_GUI_ACTIVE   c_X / q_H (sensor loads)
      GfxTemperature   the point's median under load (C): the covariate of amendment 3 D2
      ThrottlerStatus  reported, not judged (7.4)
      windows     workload rows only: the 1 s windows, each {"P1", "c_INSTS_VALU", "c_INSTS_LDS",
                  "c_INSTS_EXP", "c_REQ", "c_COUNT"} (counts per CP tick in that window)

Exit: 0 a verdict printed (any class, FAIL included); 1 an input error. --selftest exits 0 only
when every world gives its stated result.
"""
import json
import math
import random
import statistics
import sys

FORMAT = "ariel-charfit-2"
LOADS = ("L0", "L1", "L2", "L3", "L4")         # section 5
SENSOR = ("L1", "L2", "L3")                     # section 5: the loads with q_H
WORKLOADS = ("titleD", "launcher")              # 4.5 A: V2, V3
CLOCKS = (1000, 1500, 2000)                     # 4.1 A
TRAIN = (1000, 2000)                            # 9.2 V1 / 9.3: the fit's clocks
HELD = 1500                                     # 9.2 V1: the held-out clock
STATES = ("cold",)                              # amendment 3 D2: cold only (4.4 A's hot state removed)
SOAK = "soaked"                                 # amendment 3 D2: the soak row's state
OFFSET_K = {1000: 3, 1500: 4, 2000: -5}         # 8.2: k = +3, +4, -5 MHz (5.1: 1003, 1504, 1995)
WP_LOADS = ("L1", "L3")                         # 9.1: W_P over L1 and L3 at 1000 cold
HCNT = ("COUNTER CLOCK", "NOT A CLOCK")         # 8.3's classes
# 4.6: M-P's activity terms and M-D's D-act terms, (coefficient, counter)
MP_TERMS = (("c_V", "INSTS_VALU"), ("c_L", "INSTS_LDS"), ("c_E", "INSTS_EXP"), ("c_R", "REQ"))
MD_TERMS = (("b_V", "INSTS_VALU"), ("b_L", "INSTS_LDS"), ("b_E", "INSTS_EXP"), ("b_R", "REQ"))
MODEL_COUNTERS = tuple(c for _, c in MP_TERMS)
COUNTERS = MODEL_COUNTERS + ("COUNT", "GUI_ACTIVE")
WIN_FIELDS = ("P1",) + tuple("c_" + c for c in MODEL_COUNTERS) + ("c_COUNT",)
RANK_TOL = 1e-9     # a pivot below this fraction of the largest: the column is not identified


class InputError(Exception):
    pass


class NotIdentified(Exception):
    pass


def dev(xs):
    """S3's dev: the largest relative deviation of a value from the median."""
    m = statistics.median(xs)
    return max(abs(x / m - 1) for x in xs)


def lstsq(X, y):
    """Unweighted least squares (9.1) by Householder QR on max-scaled columns."""
    m, n = len(X), len(X[0])
    if m < n:
        raise NotIdentified(f"{m} points for {n} coefficients")
    s = [max(abs(r[j]) for r in X) for j in range(n)]
    A = [[r[j] / s[j] for j in range(n)] for r in X]
    b = list(y)
    diag = []
    for j in range(n):
        norm = math.sqrt(sum(A[i][j] ** 2 for i in range(j, m)))
        if norm == 0.0:
            diag.append(0.0)
            continue
        alpha = -norm if A[j][j] >= 0 else norm
        v = [0.0] * m
        v[j] = A[j][j] - alpha
        for i in range(j + 1, m):
            v[i] = A[i][j]
        vv = sum(x * x for x in v[j:])
        if vv > 0:
            for k in range(j, n):
                t = 2 * sum(v[i] * A[i][k] for i in range(j, m)) / vv
                for i in range(j, m):
                    A[i][k] -= t * v[i]
            t = 2 * sum(v[i] * b[i] for i in range(j, m)) / vv
            for i in range(j, m):
                b[i] -= t * v[i]
        diag.append(A[j][j])
    big = max(abs(d) for d in diag)
    for j, d in enumerate(diag):
        if big == 0 or abs(d) < RANK_TOL * big:
            raise NotIdentified(f"column {j} not identified")
    x = [0.0] * n
    for j in range(n - 1, -1, -1):
        x[j] = (b[j] - sum(A[j][k] * x[k] for k in range(j + 1, n))) / A[j][j]
    return [x[j] / s[j] for j in range(n)]


def fit(feats, y, names):
    """Fit y on the named features (dicts). A column zero on every training point is dropped and
    named (not identified; taken as 0 in predictions)."""
    keep = [n for n in names if any(f[n] != 0 for f in feats)]
    dropped = [n for n in names if n not in keep]
    coef = lstsq([[f[n] for n in keep] for f in feats], y)
    return {"coef": dict(zip(keep, coef)), "dropped": dropped}


def predict(model, f):
    return sum(c * f[n] for n, c in model["coef"].items())


# ---------------------------------------------------------------- input

ROW_KEYS = ("id", "kind", "load", "P", "P_req", "state", "held_out", "data", "P1", "dev_P1", "q_H",
            "dev_q_H", "q_L", "dev_q_L", "W_q") + tuple("c_" + c for c in COUNTERS) + \
           ("C_COUNT", "C_GUI_ACTIVE", "GfxTemperature", "ThrottlerStatus", "windows")


def _num(r, k, pos=True):
    v = r.get(k)
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) \
            or (pos and v <= 0) or (not pos and v < 0):
        raise InputError(f"{r.get('id')}: {k} = {v!r} is not a {'positive' if pos else 'non-negative'} number")
    return float(v)


def read_table(doc):
    """Check the table against the format above; returns the context the judgement uses."""
    if not isinstance(doc, dict) or doc.get("format") != FORMAT:
        raise InputError(f"not a {FORMAT} table")
    f_rt = doc.get("f_rt_mhz")
    if isinstance(f_rt, bool) or not isinstance(f_rt, (int, float)) or f_rt <= 0:
        raise InputError("f_rt_mhz missing")
    if doc.get("hcnt_class") not in HCNT:
        raise InputError(f"hcnt_class {doc.get('hcnt_class')!r} not one of {HCNT}")
    rej = doc.get("rejected_counters")
    if not isinstance(rej, list) or any(c not in COUNTERS for c in rej):
        raise InputError(f"rejected_counters {rej!r}: a list of {COUNTERS}")
    if doc["hcnt_class"] == "COUNTER CLOCK" and "COUNT" in rej:
        raise InputError("COUNTER CLOCK with COUNT rejected by K-a")
    dT = doc.get("dT")
    if dT is not None and (isinstance(dT, bool) or not isinstance(dT, (int, float))):
        raise InputError("dT not a number or null")
    rows = doc.get("points")
    if not isinstance(rows, list) or not rows:
        raise InputError("no points")
    ctx = {"f_rt": float(f_rt), "hcnt": doc["hcnt_class"], "rejected": list(rej), "dT": dT,
           "M": {}, "O": {}, "R": {}, "W": {}, "S": {}, "rows": rows}
    ids = set()
    for r in rows:
        if not isinstance(r, dict):
            raise InputError("a point is not an object")
        miss = [k for k in ROW_KEYS if k not in r]
        if miss:
            raise InputError(f"{r.get('id')}: fields missing: {', '.join(miss)}")
        if not isinstance(r["id"], str) or r["id"] in ids:
            raise InputError(f"id {r['id']!r} not a unique string")
        ids.add(r["id"])
        kind, load, P, st = r["kind"], r["load"], r["P"], r["state"]
        if P not in CLOCKS:
            raise InputError(f"{r['id']}: P {P!r} not one of {CLOCKS}")
        d = r["data"]
        if not isinstance(d, str) or not (d == "ok" or d.startswith("FAIL") or d.startswith("not judged")):
            raise InputError(f"{r['id']}: data {d!r}: 'ok', 'FAIL: ...' or 'not judged: ...'")
        if kind == "workload":
            if load not in WORKLOADS or st is not None or P not in TRAIN:
                raise InputError(f"{r['id']}: a workload is titleD / launcher at 1000 or 2000, state null")
            key, table = (load, P), ctx["W"]
        elif kind == "soak":
            if load != "L1" or P != 2000 or st != SOAK:
                raise InputError(f"{r['id']}: the soak row is L1 at 2000, state {SOAK!r} (amendment 3 D2)")
            key, table = "soak", ctx["S"]
        else:
            if load not in LOADS or st not in STATES:
                raise InputError(f"{r['id']}: load {load!r} / state {st!r}")
            if kind == "matrix":
                key, table = (load, P, st), ctx["M"]
            elif kind == "offset":
                if load != "L1" or st != "cold":
                    raise InputError(f"{r['id']}: an offset row is L1 cold (8.2)")
                key, table = P, ctx["O"]
            elif kind == "repeat":
                if load not in WP_LOADS or P != 1000 or st != "cold":
                    raise InputError(f"{r['id']}: a repeat row is L1 or L3 at 1000 cold (9.1)")
                key, table = load, ctx["R"]
            else:
                raise InputError(f"{r['id']}: kind {kind!r}")
        want_req = P + OFFSET_K[P] if kind == "offset" else P
        if r["P_req"] != want_req:
            raise InputError(f"{r['id']}: P_req {r['P_req']!r}, section 8.2 / 5.1 give {want_req}")
        want_ho = (kind == "matrix" and P == HELD) or kind == "workload"
        if r["held_out"] is not want_ho:
            raise InputError(f"{r['id']}: held_out {r['held_out']!r}, sections 9.2 / 9.3 give {want_ho}")
        if key in table:
            raise InputError(f"{r['id']}: a second row for {kind} {key}")
        table[key] = r
        if d != "ok":
            continue
        # the numeric fields an ok row needs
        if kind in ("matrix", "repeat"):
            _num(r, "P1")
        if kind == "matrix":
            for k in ("dev_P1", "dev_q_L", "W_q"):
                _num(r, k, pos=False)
            _num(r, "q_L")
            for c in COUNTERS:
                _num(r, "c_" + c, pos=False)
            _num(r, "c_COUNT")
            _num(r, "GfxTemperature", pos=False)
        if kind == "offset" or (kind == "matrix" and load in SENSOR):
            for k in ("q_H", "q_L"):
                _num(r, k)
            for k in ("dev_q_H", "dev_q_L"):
                _num(r, k, pos=False)
        if kind == "matrix" and load in SENSOR:
            _num(r, "C_COUNT")
        if kind == "soak":
            for k in ("P1", "q_H", "q_L"):
                _num(r, k)
            for k in ("dev_P1", "dev_q_H", "dev_q_L", "GfxTemperature"):
                _num(r, k, pos=False)
        if kind == "workload":
            w = r["windows"]
            if not isinstance(w, list) or len(w) < 2:
                raise InputError(f"{r['id']}: windows: at least two")
            for x in w:
                if not isinstance(x, dict):
                    raise InputError(f"{r['id']}: a window is not an object")
                for k in WIN_FIELDS:
                    _num(dict(x, id=r["id"]), k, pos=k in ("P1", "c_COUNT"))
            if r["q_L"] is not None:
                _num(r, "q_L")
                _num(r, "dev_q_L", pos=False)
                _num(r, "W_q", pos=False)
    # W_q is one value per (P, state) (section 8)
    for P in CLOCKS:
        for st in STATES:
            v = {r["W_q"] for (l, p, s), r in ctx["M"].items() if p == P and s == st and r["data"] == "ok"}
            if len(v) > 1:
                raise InputError(f"W_q({P}, {st}) differs between rows: {sorted(v)}")
    return ctx


def ok(r):
    return r is not None and r["data"] == "ok"


def wq(ctx, P, st):
    for (l, p, s), r in ctx["M"].items():
        if p == P and s == st and ok(r):
            return r["W_q"]
    return None


# ---------------------------------------------------------------- Q1, reported (amendment 3 D2)

Q1_CLS = "REPORTED (cold only, amendment 3 D2: nothing judged)"


def q1_report(ctx):
    """Q1 under amendment 3 D2: reported, never judged, no class carried.
    (1) Each clock's resolution: 8.2's offset controls with W_q(P, cold) in both W_q slots (there is
        no hot state): (a) |q_L(P + k) / q_L(P) - 1| against dev(q_L) + dev(q_L off) + 2 W_q, (b)
        |q_H(P + k) / q_H(P) - 1| against 2 dev(q_L) + 2 W_q + dev(q_H) + dev(q_H off); a clock whose
        two controls fail resolves a change of the offset's size (0.25-0.30 %).
    (2) The soaked point against L1 2000 cold, in 8.2's forms: the light ratio's |q_L(soak) /
        q_L(cold) - 1| beside tol_L = dev(q_L cold) + dev(q_L soak) + 2 W_q(2000, cold), R_S =
        (q_H(soak) / q_H(cold)) / (q_L(soak) / q_L(cold)) - 1 beside tol_S = tol_L + dev(q_H cold) +
        dev(q_H soak), and the differences of P1 and of the die temperature (the stored heat).
    (3) The T terms are reported by judge_mp() / judge_md() (t_term())."""
    M, O, S = ctx["M"], ctx["O"], ctx["S"].get("soak")
    out = {"cls": Q1_CLS, "P": {}, "soak": None, "lines": []}
    L = out["lines"]
    for P in CLOCKS:
        c, o, wc = M.get(("L1", P, "cold")), O.get(P), wq(ctx, P, "cold")
        if not (ok(c) and ok(o)) or wc is None:
            out["P"][P] = {"disc": False, "why": "not computed (L1 cold, the offset row or W_q missing or not ok)"}
            L.append(f"resolution {P}: {out['P'][P]['why']}")
            continue
        tol_a = c["dev_q_L"] + o["dev_q_L"] + 2 * wc
        ea = abs(o["q_L"] / c["q_L"] - 1)
        tol_b = 2 * c["dev_q_L"] + 2 * wc + c["dev_q_H"] + o["dev_q_H"]
        eb = abs(o["q_H"] / c["q_H"] - 1)
        a_pass, b_pass = ea <= tol_a, eb <= tol_b
        out["P"][P] = {"disc": not a_pass and not b_pass, "a": (ea, tol_a, a_pass), "b": (eb, tol_b, b_pass),
                       "why": "" if not (a_pass or b_pass) else "a control passes: the offset not resolved"}
        L.append(f"resolution {P}: (a) {ea:.3e} tol {tol_a:.3e} {'pass' if a_pass else 'fail'}; (b) {eb:.3e} tol "
                 f"{tol_b:.3e} {'pass' if b_pass else 'fail'}; "
                 + ("resolves the offset" if out["P"][P]["disc"] else out["P"][P]["why"]))
    c, wc = M.get(("L1", 2000, "cold")), wq(ctx, 2000, "cold")
    if S is None or not ok(S):
        L.append("soaked point: " + ("not given" if S is None else S["data"]))
    elif not ok(c) or wc is None:
        L.append("soaked point: L1 2000 cold or W_q(2000, cold) missing or not ok")
    else:
        tol_L = c["dev_q_L"] + S["dev_q_L"] + 2 * wc
        eL = abs(S["q_L"] / c["q_L"] - 1)
        R_S = (S["q_H"] / c["q_H"]) / (S["q_L"] / c["q_L"]) - 1
        tol_S = tol_L + c["dev_q_H"] + S["dev_q_H"]
        out["soak"] = {"L": (eL, tol_L), "R_S": (R_S, tol_S), "dT": S["GfxTemperature"] - c["GfxTemperature"],
                       "dP1": S["P1"] / c["P1"] - 1, "disc": out["P"].get(2000, {}).get("disc", False)}
        L.append(f"soaked point against L1 2000 cold: die temperature {S['GfxTemperature'] - c['GfxTemperature']:+.2f} C; "
                 f"P1 {S['P1'] / c['P1'] - 1:+.3e}; light ratio {eL:.3e} (tol_L {tol_L:.3e}); R_S {R_S:+.3e} "
                 f"(tol_S {tol_S:.3e}, {'beyond' if abs(R_S) > tol_S else 'within'}); 2000's resolution "
                 f"{'shown' if out['soak']['disc'] else 'not shown'}; described, not judged")
    return out


def t_term(feats, y, names, T, P1, resid):
    """Amendment 3 D2's T term, reported: the form refitted with one more column, u = T - (a + b P1),
    a and b the least-squares line of the training points' own (P1, T). Returns a dict: the
    coefficient of u, rho = sum u^2 / sum (T - mean T)^2 (the share of T's spread the point's power
    does not explain), and r_max with the term; or 'why' when it is not identified."""
    n = len(T)
    if n < 3:
        return {"why": f"{n} training points"}
    try:
        a, b = lstsq([[1.0, p] for p in P1], T)
    except NotIdentified as e:
        return {"why": f"the T line: {e}"}
    u = [t - (a + b * p) for t, p in zip(T, P1)]
    tm = sum(T) / n
    sst = sum((t - tm) ** 2 for t in T)
    rho = sum(x * x for x in u) / sst if sst > 0 else 0.0
    if rho <= RANK_TOL:             # lstsq's own bound: u is zero within rounding
        return {"why": "not identified: u is zero on every training point (within rounding)", "rho": rho,
                "line": (a, b)}
    try:
        m = fit([dict(f, t_T=x) for f, x in zip(feats, u)], y, list(names) + ["t_T"])
    except NotIdentified as e:
        return {"why": f"not identified ({e})", "rho": rho, "line": (a, b)}
    if "t_T" not in m["coef"]:
        return {"why": "u is zero on every training point", "rho": rho, "line": (a, b)}
    r_max = max(abs(resid(predict(m, dict(f, t_T=x)), yy)) for f, x, yy in zip(feats, u, y))
    return {"coef": m["coef"]["t_T"], "rho": rho, "r_max": r_max, "line": (a, b), "model": m}


def t_text(t, unit):
    if "coef" not in t:
        return "T term: " + t["why"] + (f" (rho {t['rho']:.3g})" if "rho" in t else "")
    return (f"T term (amendment 3 D2, reported): {t['coef']:+.4g} {unit} per C of u; rho {t['rho']:.3g}; the T line "
            f"T = {t['line'][0]:.2f} + {t['line'][1]:.4f} P1; r_max with the term {t['r_max']:.3e}")


# ---------------------------------------------------------------- the clocks and rates (9.1)

def c_count_const(ctx):
    """C_COUNT: the median over the ok sensor points (8.3's rule), never over the rows it serves."""
    v = [r["C_COUNT"] for (l, P, s), r in ctx["M"].items() if l in SENSOR and ok(r)]
    return statistics.median(v) if v else None


def clock(ctx, r):
    """f of a matrix row (9.1) and its mark."""
    if r["load"] in SENSOR:
        return ctx["f_rt"] * r["q_H"], "sensor"
    if ctx["hcnt"] == "COUNTER CLOCK":
        return ctx["f_rt"] * r["c_COUNT"] / ctx["CC"], "counter"
    return ctx["f_rt"] * r["q_L"], "light (upper bound)"


def win_clock(ctx, r, w):
    if ctx["hcnt"] == "COUNTER CLOCK":
        return ctx["f_rt"] * w["c_COUNT"] / ctx["CC"], "counter"
    if r["q_L"] is not None:
        return ctx["f_rt"] * r["q_L"], "light (upper bound)"
    return None, "no clock (NOT A CLOCK and no q_L)"


def mp_feats(ctx, f, cnt):
    """M-P's features: 1, f, f a_i, with a_i = c_i / (f / f_rt) (9.1)."""
    x = {"p0": 1.0, "c0": f}
    for name, c in ctx["mp_terms"]:
        x[name] = f * (cnt["c_" + c] / (f / ctx["f_rt"]))
    return x


def md_feats(ctx, f, cnt):
    x = {"b0": 1.0}
    for name, c in ctx["md_terms"]:
        x[name] = f * (cnt["c_" + c] / (f / ctx["f_rt"]))
    return x


# ---------------------------------------------------------------- M-P (9.2)

def judge_mp(ctx):
    M, R, W = ctx["M"], ctx["R"], ctx["W"]
    X = {"notes": [], "flags": set(), "fails": []}
    rows = [r for r in ctx["rows"] if r["kind"] in ("matrix", "repeat", "workload")]
    X["fails"] = [f"{r['id']}: {r['data']}" for r in rows if r["data"].startswith("FAIL")]
    X["notes"] += [f"{r['id']}: {r['data']}" for r in rows if r["data"].startswith("not judged")]
    # W_P (9.1)
    wp = []
    for load in WP_LOADS:
        a, b = R.get(load), M.get((load, 1000, "cold"))
        if not (ok(a) and ok(b)):
            X["fails"].append(f"W_P: run 4's or run 1's {load} 1000 cold missing or not ok")
        else:
            wp.append(abs(a["P1"] / b["P1"] - 1))
    if len(wp) < len(WP_LOADS):
        X["cls"] = "FAIL (instruments)"
        return X
    W_P = X["W_P"] = max(wp)
    pts = {}
    for k, r in M.items():
        if ok(r):
            f, mark = clock(ctx, r)
            pts[k] = {"r": r, "f": f, "mark": mark, "x": mp_feats(ctx, f, r), "tol": r["dev_P1"] + W_P}
    train = [p for (l, P, s), p in pts.items() if P in TRAIN]
    held = [p for (l, P, s), p in pts.items() if P == HELD]
    if not held:
        raise InputError("M-P: no ok 1500 point (V1)")
    names = ["p0", "c0"] + [n for n, _ in ctx["mp_terms"]]
    try:
        model = fit([p["x"] for p in train], [p["r"]["P1"] for p in train], names)
    except NotIdentified as e:
        X["fails"].append(f"M-P fit: {e}")
        X["cls"] = "FAIL (instruments)"
        return X
    X["model"] = model
    for p in pts.values():
        p["hat"] = predict(model, p["x"])
        p["e"] = p["hat"] / p["r"]["P1"] - 1
    r_max = X["r_max"] = max(abs(p["e"]) for p in train)
    X["pts"] = pts
    X["T"] = t_term([p["x"] for p in train], [p["r"]["P1"] for p in train], names,
                    [p["r"]["GfxTemperature"] for p in train], [p["r"]["P1"] for p in train],
                    lambda yh, y: yh / y - 1)
    # V1
    v1 = [(p["r"]["id"], p["e"], p["tol"] + r_max, abs(p["e"]) <= p["tol"] + r_max) for p in held]
    X["V1"] = all(v[3] for v in v1)
    X["V1_rows"] = v1
    # c1: the 1000 prediction given for 1500
    c1 = []
    for (l, P, s), p in pts.items():
        q = pts.get((l, 1000, s))
        if P == HELD and q is not None:
            e = q["hat"] / p["r"]["P1"] - 1
            c1.append(abs(e) <= p["tol"] + r_max)
    if not c1 or all(c1):
        X["flags"].add("c1")
        X["fails"].append("c1: " + ("not judged (no 1000 / 1500 pair)" if not c1 else
                                    "the 1000 prediction passes at every 1500 point"))
    # c2: the clock-only model on the same training data
    try:
        m2 = fit([p["x"] for p in train], [p["r"]["P1"] for p in train], ["p0", "c0"])
        c2 = [abs(predict(m2, p["x"]) / p["r"]["P1"] - 1) > p["tol"] for p in train]
        X["c2_misses"] = sum(c2)
        if not any(c2):
            X["flags"].add("c2")
    except NotIdentified as e:
        X["notes"].append(f"c2: {e}")
        X["flags"].add("c2")
    # V2 / V3, and c3 (V2 with L1's counts)
    X["V"] = {}
    for wl in WORKLOADS:
        res = []
        for P in TRAIN:
            r = W.get((wl, P))
            if r is None:
                continue
            if not ok(r):
                res.append((P, None, f"{r['data']}"))
                continue
            res.append((P, win_judge(ctx, r, model, r_max, W_P), ""))
        X["V"][wl] = res
    c3 = []
    for P in TRAIN:
        r, l1 = W.get(("titleD", P)), M.get(("L1", P, "cold"))
        if ok(r) and ok(l1):
            j = win_judge(ctx, r, model, r_max, W_P, swap=l1)
            if j is not None:
                c3.append(j["pass"])
    # amendment 1 A11: c3 passes only if it passes at both clocks; judged at one clock only, it is
    # not judged (and so does not pass)
    X["c3_judged"] = len(c3) == len(TRAIN)
    if c3 and not X["c3_judged"]:
        X["notes"].append(f"c3: judged at {len(c3)} of {len(TRAIN)} clocks: not judged")
    if X["c3_judged"] and all(c3):
        X["flags"].add("c3")
        X["fails"].append("c3: title D's V2 with L1's counts passes")

    def vstate(wl):
        res = X["V"][wl]
        if not res or any(j is None for _, j, _ in res):
            return "not judged"
        return "pass" if all(j["pass"] for _, j, _ in res) else "fail"
    X["V2"], X["V3"] = vstate("titleD"), vstate("launcher")
    if X["fails"]:
        cls = "FAIL (instruments)"
    elif not X["V1"]:
        cls = "NO FIT"
    elif X["V2"] == "pass" and X["V3"] == "pass":
        cls = "FITS"
    else:
        cls = "FITS MICRO"
    X["cls"] = cls
    if "c2" in X["flags"]:
        X["qual"] = "ACTIVITY NOT RESOLVED"
    # refitted on everything after the verdict (every ok matrix point), reported
    try:
        X["refit"] = fit([p["x"] for p in pts.values()], [p["r"]["P1"] for p in pts.values()], names)
    except NotIdentified as e:
        X["notes"].append(f"refit: {e}")
    return X


def win_judge(ctx, r, model, r_max, W_P, swap=None):
    """V2 / V3 on one workload row: per 1 s window the prediction from that window's counts; the
    median of P1_hat / P1 within tol_val, tol = dev(P1 over windows) + W_P."""
    es, P1s = [], []
    for w in r["windows"]:
        f, mark = win_clock(ctx, r, w)
        if f is None:
            return None
        cnt = swap if swap is not None else w
        es.append(predict(model, mp_feats(ctx, f, cnt)) / w["P1"])
        P1s.append(w["P1"])
    tol = dev(P1s) + W_P + r_max
    e = statistics.median(es) - 1
    return {"e": e, "tol": tol, "pass": abs(e) <= tol, "mark": mark}


# ---------------------------------------------------------------- M-D (9.3)

def judge_md(ctx, MP):
    M, W = ctx["M"], ctx["W"]
    X = {"notes": [], "flags": set(), "fails": []}
    rows = [r for (l, P, s), r in M.items() if l in SENSOR]
    X["fails"] = [f"{r['id']}: {r['data']}" for r in rows if r["data"].startswith("FAIL")]
    X["notes"] += [f"{r['id']}: {r['data']}" for r in rows if r["data"].startswith("not judged")]
    use_hat = MP["cls"] in ("FITS", "FITS MICRO")
    X["pow_input"] = "P1_hat (M-P)" if use_hat else "measured P1 (M-P " + MP["cls"] + ": a pass is a description only)"
    pts = {}
    for (l, P, s), r in M.items():
        if l in SENSOR and ok(r):
            f = ctx["f_rt"] * r["q_H"]
            d = 1 - r["q_H"] / r["q_L"]
            x = mp_feats(ctx, f, r)
            p1 = predict(MP["model"], x) if use_hat else r["P1"]
            pts[(l, P, s)] = {"r": r, "d": d, "tol": r["dev_q_H"] + r["dev_q_L"] + r["W_q"],
                              "pow": {"k": p1}, "act": md_feats(ctx, f, r)}
    train = [p for (l, P, s), p in pts.items() if P in TRAIN]
    held = [p for (l, P, s), p in pts.items() if P == HELD]
    if not held:
        raise InputError("M-D: no ok 1500 sensor point")
    # the workloads, under COUNTER CLOCK only (9.3)
    wins = []
    if ctx["hcnt"] != "COUNTER CLOCK":
        X["notes"].append("V2 / V3 for the drop: not judged (NOT A CLOCK, 8.3)")
    else:
        for (wl, P), r in sorted(W.items()):
            if not ok(r):
                X["notes"].append(f"{r['id']}: {r['data']}")
            elif r["q_L"] is None:
                X["notes"].append(f"{r['id']}: drop not judged (no q_L for this workload)")
            else:
                ws = []
                for w in r["windows"]:
                    f = ctx["f_rt"] * w["c_COUNT"] / ctx["CC"]
                    qh = w["c_COUNT"] / ctx["CC"]
                    p1 = predict(MP["model"], mp_feats(ctx, f, w)) if use_hat else w["P1"]
                    ws.append({"qh": qh, "d": 1 - qh / r["q_L"], "pow": {"k": p1}, "act": md_feats(ctx, f, w)})
                wins.append({"r": r, "ws": ws, "desc": r["load"] == "launcher",
                             "tol": dev([w["qh"] for w in ws]) + r["dev_q_L"] + r["W_q"]})

    def rel(d_hat, d):
        # the residual of the ratio q_H / q_L, relative: tol_d's terms are relative q deviations
        return (1 - d_hat) / (1 - d) - 1

    def form(kind):
        names = ["k"] if kind == "pow" else ["b0"] + [n for n, _ in ctx["md_terms"]]
        model = fit([p[kind] for p in train], [p["d"] for p in train], names)
        for p in pts.values():
            p["hat_" + kind] = predict(model, p[kind])
        r_max = max(abs(rel(p["hat_" + kind], p["d"])) for p in train)
        # amendment 1 section 9 item 1 (T-FIT, approved 2026-11-30): every training point's residual
        # within its tol_d (c2's rule) before the form is validated; a form missing one is NO FIT
        tmiss = [p["r"]["id"] for p in train if abs(rel(p["hat_" + kind], p["d"])) > p["tol"]]
        res = []
        for p in held:
            e = rel(p["hat_" + kind], p["d"])
            res.append((p["r"]["id"], e, p["tol"] + r_max, abs(e) <= p["tol"] + r_max))
        desc = []
        for wv in wins:
            e = statistics.median(rel(predict(model, w[kind]), w["d"]) for w in wv["ws"])
            # amendment 1 B2: the launcher's q_L is measured beside the launcher (it cannot be
            # paused), so its own drop is partly in q_L: described, not judged
            (desc if wv["desc"] else res).append((wv["r"]["id"], e, wv["tol"] + r_max, abs(e) <= wv["tol"] + r_max))
        # c4: another load's prediction at the same clock and state (cyclic L1 -> L2 -> L3 -> L1)
        c4 = []
        for (l, P, s), p in pts.items():
            o = pts.get((SENSOR[(SENSOR.index(l) + 1) % len(SENSOR)], P, s))
            if P == HELD and o is not None:
                c4.append(abs(rel(o["hat_" + kind], p["d"])) <= p["tol"] + r_max)
        # c5: the 1000 prediction given for 1500
        c5 = []
        for (l, P, s), p in pts.items():
            o = pts.get((l, 1000, s))
            if P == HELD and o is not None:
                c5.append(abs(rel(o["hat_" + kind], p["d"])) <= p["tol"] + r_max)
        return {"model": model, "r_max": r_max, "res": res, "tfit": tmiss,
                "pass": not tmiss and all(v[3] for v in res), "c4": c4, "c5": c5, "desc": desc}

    try:
        X["pow"] = form("pow")
        X["act"] = None
        if not X["pow"]["pass"]:
            X["act"] = form("act")
    except NotIdentified as e:
        X["fails"].append(f"M-D fit: {e}")
        X["cls"] = "FAIL (instruments)"
        return X
    judged = X["pow"] if X["pow"]["pass"] or X["act"] is None else X["act"]
    X["judged"] = "D-pow" if judged is X["pow"] else "D-act"
    kind = "pow" if judged is X["pow"] else "act"
    X["T"] = t_term([p[kind] for p in train], [p["d"] for p in train],
                    ["k"] if kind == "pow" else ["b0"] + [n for n, _ in ctx["md_terms"]],
                    [p["r"]["GfxTemperature"] for p in train], [p["r"]["P1"] for p in train], rel)
    if not judged["c4"] or all(judged["c4"]):
        X["flags"].add("c4")
    if not judged["c5"] or all(judged["c5"]):
        X["flags"].add("c5")
        X["fails"].append("c5: " + ("not judged" if not judged["c5"] else
                                    "the 1000 prediction passes at every 1500 point"))
    if X["fails"]:
        cls = "FAIL (instruments)"
    elif X["pow"]["pass"]:
        cls = "D-POW"
    elif X["act"]["pass"]:
        cls = "D-ACT"
    else:
        cls = "NO FIT"
    X["cls"] = cls
    if "c4" in X["flags"]:
        X["qual"] = "ACTIVITY NOT RESOLVED"
    return X


# ---------------------------------------------------------------- the whole judgement

def judge(doc):
    ctx = read_table(doc)
    ctx["mp_terms"] = [(n, c) for n, c in MP_TERMS if c not in ctx["rejected"]]
    ctx["md_terms"] = [(n, c) for n, c in MD_TERMS if c not in ctx["rejected"]]
    ctx["CC"] = c_count_const(ctx)
    if ctx["CC"] is None:
        raise InputError("no ok sensor point (C_COUNT, f)")
    Q = q1_report(ctx)
    MP = judge_mp(ctx)
    # amendment 1 A15: under M-P NO FIT or FAIL (a fit or not: W_P missing, NotIdentified) M-D uses
    # the measured P1, a description only (judge_md: use_hat only under FITS / FITS MICRO)
    MD = judge_md(ctx, MP)
    return {"ctx": ctx, "Q1": Q, "MP": MP, "MD": MD}


def report(V, out=sys.stdout):
    ctx, Q, MP, MD = V["ctx"], V["Q1"], V["MP"], V["MD"]
    pr = lambda *a: print(*a, file=out)   # noqa: E731
    pr(f"inputs: H-cnt {ctx['hcnt']}; C_COUNT {ctx['CC']:.6g}; rejected counters "
       f"{', '.join(ctx['rejected']) or 'none'}; M-P terms {[n for n, _ in ctx['mp_terms']]}")
    pr("Q1 (amendment 3 D2, reported):")
    for s in Q["lines"]:
        pr("  " + s)
    pr(f"Q1: {Q['cls']} (run 0c's dT {ctx['dT'] if ctx['dT'] is not None else 'not given'} C)")
    pr("M-P (9.2):")
    if "model" in MP:
        pr(f"  fit on 1000 / 2000: {fmt_model(MP['model'])}; W_P {MP['W_P']:.3e}; r_max {MP['r_max']:.3e}")
        pr("  " + t_text(MP["T"], "W"))
        for i, e, t, p in MP["V1_rows"]:
            pr(f"  V1 {i}: {e:+.3e} tol_val {t:.3e} {'pass' if p else 'FAIL'}")
        for wl in WORKLOADS:
            for P, j, why in MP["V"][wl]:
                pr(f"  {'V2' if wl == 'titleD' else 'V3'} {wl} {P}: " +
                   (f"median {j['e']:+.3e} tol_val {j['tol']:.3e} {'pass' if j['pass'] else 'FAIL'} "
                    f"(clock {j['mark']})" if j else f"not judged {why}"))
        pr(f"  c2 (clock-only) misses at {MP.get('c2_misses', 0)} training point(s); c3 "
           f"{'judged' if MP['c3_judged'] else 'not judged'}")
        if "refit" in MP:
            pr(f"  refitted on every point: {fmt_model(MP['refit'])}")
    for n in MP["notes"] + MP["fails"]:
        pr("  " + n)
    pr(f"M-P: {MP['cls']}{' + ' + MP['qual'] if MP.get('qual') else ''}")
    pr("M-D (9.3):")
    if "pow" in MD:
        pr(f"  D-pow input: {MD['pow_input']}")
        for k in ("pow", "act"):
            F = MD.get(k)
            if not F:
                continue
            pr(f"  D-{k}: {fmt_model(F['model'])}; r_max {F['r_max']:.3e}; "
               f"{'pass' if F['pass'] else 'FAIL'}")
            pr(f"    T-FIT (amendment 1, 9.1): " + (f"FAIL at {', '.join(F['tfit'])}" if F["tfit"] else
                                                    "every training point within its tol_d"))
            for i, e, t, p in F["res"]:
                pr(f"    {i}: {e:+.3e} tol_val {t:.3e} {'pass' if p else 'FAIL'}")
            for i, e, t, p in F.get("desc", []):
                pr(f"    {i}: {e:+.3e} (tol_val {t:.3e}; described, not judged: q_L beside the launcher, "
                   f"amendment 1 B2)")
        if "T" in MD:
            pr(f"  {MD['judged']}: " + t_text(MD["T"], "of d"))
    for n in MD["notes"] + MD["fails"]:
        pr("  " + n)
    pr(f"M-D: {MD['cls']}{' + ' + MD['qual'] if MD.get('qual') else ''}")


def fmt_model(m):
    s = ", ".join(f"{n} {c:.6g}" for n, c in m["coef"].items())
    if m["dropped"]:
        s += f" (not identified, zero on every training point, taken as 0: {', '.join(m['dropped'])})"
    return s


# ---------------------------------------------------------------- selftest

BASE = {
    "seed": 1, "f_rt": 100.0, "p0": 10.0, "c0": 0.010,
    "coefP": {"INSTS_VALU": 6e-4, "INSTS_LDS": 5e-4, "INSTS_EXP": 2e-3, "REQ": 1.5e-3},
    # activity, counts per GPU cycle (no source: synthetic)
    "act": {"L0": {"INSTS_VALU": 0.01, "INSTS_LDS": 0.0, "INSTS_EXP": 0.001, "REQ": 0.05},
            "L1": {"INSTS_VALU": 40.0, "INSTS_LDS": 0.0, "INSTS_EXP": 0.0, "REQ": 0.2},
            "L2": {"INSTS_VALU": 4.0, "INSTS_LDS": 30.0, "INSTS_EXP": 0.0, "REQ": 0.2},
            "L3": {"INSTS_VALU": 3.0, "INSTS_LDS": 0.0, "INSTS_EXP": 0.0, "REQ": 12.0},
            "L4": {"INSTS_VALU": 10.0, "INSTS_LDS": 0.0, "INSTS_EXP": 8.0, "REQ": 3.0},
            "titleD": {"INSTS_VALU": 4.0, "INSTS_LDS": 2.0, "INSTS_EXP": 5.0, "REQ": 4.0},
            "launcher": {"INSTS_VALU": 1.0, "INSTS_LDS": 0.2, "INSTS_EXP": 6.0, "REQ": 0.5}},
    # the drop: "matched" (D-act, b solved so the training loads also fit k P1), "pow" (d = k P1),
    # "act" (explicit b0 / b), "fonly" (D-act, b solved so every training load gives beta)
    "drop": "matched", "k": 8e-5, "b0": -2e-3, "beta": 4e-6,
    "b": {"INSTS_VALU": 1e-7, "INSTS_LDS": 3e-7, "INSTS_EXP": 0.0, "REQ": 3e-7},
    # amendment 3 D2: the die temperature of a point T = T0 + kT P1 + u (u the heat its power does not
    # explain, uniform in +-noise_T, a generator of its own); beta_T the drop and leak_T the power per C
    # of u; the soaked point u = soak_dT (T0, kT and soak_dT shaped like run 1-B's fit and run 0c's
    # stored heat, amendment 3 F2; all synthetic)
    "beta_T": 0.0, "leak_T": 0.0, "T0": 47.9, "kT": 0.248, "noise_T": 1.0, "soak_dT": 4.0, "soak": True,
    "dev_P1": 0.004, "dev_q": 1e-4, "W_q": 1e-4, "wp": 0.002,
    "noise_P1": 1e-3, "noise_q": 2e-5, "noise_win": 0.03,
    "hcnt": "COUNTER CLOCK", "C": 1.0, "coarse": (), "workloads": WORKLOADS, "rejected": [],
    "held_P1": 1.0, "held_d": 0.0, "titleD_extra": 0.0, "dev_P1_held": None, "dev_qH_held": None,
}


def synth(**kw):
    o = dict(BASE, **kw)
    rng = random.Random(o["seed"])
    rngT = random.Random(o["seed"] + 1000)
    nz = lambda a: 1 + a * rng.uniform(-1, 1)   # noqa: E731
    cP, act = o["coefP"], o["act"]
    b = dict(o["b"])
    b0 = o["b0"]
    if o["drop"] in ("matched", "fonly"):
        cols = ("INSTS_VALU", "INSTS_LDS", "REQ")
        rhs = [o["k"] * (o["c0"] + sum(cP[c] * act[l][c] for c in cP)) if o["drop"] == "matched"
               else o["beta"] for l in SENSOR]
        sol = lstsq([[act[l][c] for c in cols] for l in SENSOR], rhs)
        b = dict(zip(cols, sol), INSTS_EXP=0.0)
        b0 = o["k"] * o["p0"] if o["drop"] == "matched" else o["b0"]

    def power(f, a):
        return o["p0"] + f * (o["c0"] + sum(cP[c] * a[c] for c in cP))

    def solve(P_req, a, u=0.0):
        q_L = P_req / o["f_rt"]
        d = 0.0
        for _ in range(60):
            f = o["f_rt"] * q_L * (1 - d)
            P1 = power(f, a) + o["leak_T"] * u
            d = (o["k"] * P1 if o["drop"] == "pow" else b0 + f * sum(b[c] * a[c] for c in b))
            d += o["beta_T"] * u
        return q_L, q_L * (1 - d), P1

    def temp(P1, u):
        return o["T0"] + o["kT"] * P1 + u

    def uu():
        return o["noise_T"] * rngT.uniform(-1, 1)

    def row(**r):
        base = {k: None for k in ROW_KEYS}
        base.update(data="ok", ThrottlerStatus=0)
        base.update(r)
        return base

    def counts(a, qh):
        x = {"c_" + c: a[c] * qh for c in MODEL_COUNTERS}
        x.update(c_COUNT=o["C"] * qh, c_GUI_ACTIVE=o["C"] * qh)
        return x

    pts = []
    for P in CLOCKS:
        for load in LOADS:
            u = uu()
            q_L, q_H, P1 = solve(P, act[load], u)
            if P == HELD:
                P1 *= o["held_P1"]
                q_H = q_L * (1 - (1 - q_H / q_L) - o["held_d"])
            r = row(id=f"{load}-{P}-cold", kind="matrix", load=load, P=P, P_req=P, state="cold",
                    held_out=P == HELD, P1=P1 * nz(o["noise_P1"]),
                    dev_P1=o["dev_P1_held"] if P == HELD and o["dev_P1_held"] else o["dev_P1"],
                    q_L=q_L * nz(o["noise_q"]), dev_q_L=o["dev_q"], W_q=o["W_q"],
                    GfxTemperature=temp(P1, u), **counts(act[load], q_H))
            if load in SENSOR:
                r["q_H"] = q_H * nz(o["noise_q"])
                r["dev_q_H"] = o["dev_qH_held"] if P == HELD and o["dev_qH_held"] else o["dev_q"]
                r["C_COUNT"] = r["c_COUNT"] / r["q_H"]
                r["C_GUI_ACTIVE"] = r["c_GUI_ACTIVE"] / r["q_H"]
            pts.append(r)
        k = OFFSET_K[P]
        q_L, q_H, P1 = solve(P if P in o["coarse"] else P + k, act["L1"])
        pts.append(row(id=f"off-{P + k}", kind="offset", load="L1", P=P, P_req=P + k, state="cold",
                       held_out=False, q_L=q_L * nz(o["noise_q"]), dev_q_L=o["dev_q"],
                       q_H=q_H * nz(o["noise_q"]), dev_q_H=o["dev_q"], GfxTemperature=temp(P1, 0.0)))
    if o["soak"]:
        u = o["soak_dT"]
        q_L, q_H, P1 = solve(2000, act["L1"], u)
        pts.append(row(id="L1-2000-soak", kind="soak", load="L1", P=2000, P_req=2000, state=SOAK, held_out=False,
                       P1=P1 * nz(o["noise_P1"]), dev_P1=o["dev_P1"], q_L=q_L * nz(o["noise_q"]), dev_q_L=o["dev_q"],
                       q_H=q_H * nz(o["noise_q"]), dev_q_H=o["dev_q"], W_q=o["W_q"], GfxTemperature=temp(P1, u)))
    for load in WP_LOADS:
        _, _, P1 = solve(1000, act[load])
        pts.append(row(id=f"rep-{load}", kind="repeat", load=load, P=1000, P_req=1000, state="cold",
                       held_out=False, P1=P1 * (1 + o["wp"])))
    for wl in o["workloads"]:
        for P in TRAIN:
            ws = []
            for _ in range(20):
                a = {c: v * nz(o["noise_win"]) for c, v in act[wl].items()}
                q_L, q_H, P1 = solve(P, a)
                if wl == "titleD":
                    P1 *= 1 + o["titleD_extra"]
                w = {"P1": P1 * nz(o["noise_P1"])}
                w.update({k2: v for k2, v in counts(a, q_H).items() if k2 != "c_GUI_ACTIVE"})
                ws.append(w)
            pts.append(row(id=f"{wl}-{P}", kind="workload", load=wl, P=P, P_req=P, state=None,
                           held_out=True, q_L=P / o["f_rt"], dev_q_L=o["dev_q"], W_q=o["W_q"],
                           GfxTemperature=55.0, windows=ws))
    doc = {"format": FORMAT, "f_rt_mhz": o["f_rt"], "hcnt_class": o["hcnt"],
           "rejected_counters": list(o["rejected"]), "dT": 15.25, "points": pts}
    truth = {"p0": o["p0"], "c0": o["c0"], "c_V": cP["INSTS_VALU"], "c_L": cP["INSTS_LDS"],
             "c_E": cP["INSTS_EXP"], "c_R": cP["REQ"], "k": o["k"], "b0": b0,
             "b_V": b["INSTS_VALU"], "b_L": b["INSTS_LDS"], "b_R": b["REQ"], "beta_T": o["beta_T"],
             "leak_T": o["leak_T"]}
    return doc, truth


def selftest():
    bad, n = [], [0]

    def check(name, good, info=""):
        n[0] += 1
        print(f"{'ok' if good else 'FAIL'}: {name}" + (f" ({info})" if info and not good else ""))
        if not good:
            bad.append(name)

    def run(doc):
        try:
            return judge(doc)
        except Exception as e:      # a crash is a failing selftest, not a pass
            return {"crash": f"{type(e).__name__}: {e}"}

    def flags(V):
        return sorted(V["MP"]["flags"] | V["MD"]["flags"])

    def why(V):
        if "crash" in V:
            return V["crash"]
        return (f"Q1 {V['Q1']['cls'][:8]}; M-P {V['MP']['cls']} {V['MP'].get('qual', '')} V2 {V['MP'].get('V2')} "
                f"V3 {V['MP'].get('V3')}; M-D {V['MD']['cls']} {V['MD'].get('qual', '')}; flags {flags(V)}; "
                f"fails {V['MP']['fails'][:2] + V['MD']['fails'][:2]}")

    def world(name, doc, q1=None, mp=None, md=None, fl=(), mpq=None, mdq=None, more=None):
        V = run(doc)
        good = "crash" not in V
        if good:
            good = ((q1 is None or V["Q1"]["cls"] == Q1_CLS) and (mp is None or V["MP"]["cls"] == mp)
                    and (md is None or V["MD"]["cls"].startswith(md)) and flags(V) == sorted(fl)
                    and V["MP"].get("qual") == mpq and V["MD"].get("qual") == mdq)
        check(f"world '{name}': Q1 {q1 or '-'}, M-P {mp or '-'}{' + ' + mpq if mpq else ''}, M-D {md or '-'}"
              f"{' + ' + mdq if mdq else ''}, controls passing {list(fl) or 'none'}", good, why(V))
        if good and more:
            for mname, fn in more:
                try:
                    r = fn(V)
                except Exception as e:
                    r = f"{type(e).__name__}: {e}"
                check(f"  {name}: {mname}", r is True, str(r))
        return V

    def mut(doc, fn):
        for r in doc["points"]:
            fn(r)
        return doc

    # ---- the PS5's activity-only worlds
    doc, tr = synth(noise_P1=0, noise_q=0)
    world("PS5 activity, drop from activity (D-act), noise-free", doc, "REPORTED", "FITS", "D-ACT", more=[
        ("M-P's V1 fit recovers p0, c0, c_V, c_L, c_E, c_R within 1e-6",
         lambda V: all(abs(V["MP"]["model"]["coef"][k] / tr[k] - 1) < 1e-6
                       for k in ("p0", "c0", "c_V", "c_L", "c_E", "c_R")) or V["MP"]["model"]["coef"]),
        ("D-act recovers b0, b_V, b_L, b_R within 1e-6; b_E not identified (zero on L1-L3)",
         lambda V: (all(abs(V["MD"]["act"]["model"]["coef"][k] / tr[k] - 1) < 1e-6
                        for k in ("b0", "b_V", "b_L", "b_R"))
                    and V["MD"]["act"]["model"]["dropped"] == ["b_E"]) or V["MD"]["act"]["model"]),
        ("D-pow failed on a held-out workload only (title D; the launcher is described), every 1500 point passed",
         lambda V: (not V["MD"]["pow"]["pass"]
                    and all(p for i, e, t, p in V["MD"]["pow"]["res"] if "-1500-" in i)) or V["MD"]["pow"]["res"]),
        ("L0 / L4 clocked by COUNT (COUNTER CLOCK)",
         lambda V: {p["mark"] for k, p in V["MP"]["pts"].items() if k[0] in ("L0", "L4")} == {"counter"}),
    ])
    doc, tr = synth(drop="pow", noise_P1=0, noise_q=0)
    world("PS5 activity, drop from power (D-pow), noise-free", doc, "REPORTED", "FITS", "D-POW", more=[
        ("D-pow recovers k within 1e-6",
         lambda V: abs(V["MD"]["pow"]["model"]["coef"]["k"] / tr["k"] - 1) < 1e-6 or V["MD"]["pow"]["model"]),
        ("D-pow's input is M-P's P1_hat", lambda V: V["MD"]["pow_input"].startswith("P1_hat")),
        ("T-FIT passes: every training point within its tol_d", lambda V: V["MD"]["pow"]["tfit"] == []),
    ])
    doc, tr = synth(drop="act", workloads=("launcher",))
    world("T-FIT fails: the drop from activity, not proportional to power, no judged workload: D-pow passes "
          "at 1500 (A20) but misses its training points, D-ACT", doc, "REPORTED", "FITS MICRO", "D-ACT", more=[
              ("D-pow NO FIT by T-FIT alone", lambda V: bool(V["MD"]["pow"]["tfit"]) and not V["MD"]["pow"]["pass"]
               and all(p for *_, p in V["MD"]["pow"]["res"])),
              ("D-act passes T-FIT", lambda V: V["MD"]["act"]["tfit"] == [])])
    world("PS5 activity, D-act, with noise", synth()[0], "REPORTED", "FITS", "D-ACT")
    world("PS5 activity, D-pow, with noise", synth(drop="pow")[0], "REPORTED", "FITS", "D-POW")

    # ---- Q1, reported (amendment 3 D2): no class but REPORTED; the resolution, the soaked point, the T terms
    exact0 = dict(noise_P1=0, noise_q=0)
    world("cold only, no temperature effect: Q1 reported, every clock resolves the offset, the soaked point "
          "within tol_S, the T terms near 0 (the rule before amendment 3 gave INCONCLUSIVE: no hot row)",
          synth(**exact0)[0], "REPORTED", "FITS", "D-ACT", more=[
              ("every clock resolves the offset", lambda V: [V["Q1"]["P"][P]["disc"] for P in CLOCKS] == [True] * 3),
              ("the soaked point: R_S within tol_S, its die temperature 4 C of u above the line, less the cold point's own u (within 1 C)",
               lambda V: abs(V["Q1"]["soak"]["R_S"][0]) <= V["Q1"]["soak"]["R_S"][1]
               and abs(V["Q1"]["soak"]["dT"] - 4.0) < 1.0 or V["Q1"]["soak"]),
              ("M-P's T term below 1e-9 W per C, rho in (0, 1)",
               lambda V: abs(V["MP"]["T"]["coef"]) < 1e-9 and 0 < V["MP"]["T"]["rho"] < 1 or V["MP"]["T"]),
              ("M-D's T term below 1e-9 per C", lambda V: abs(V["MD"]["T"]["coef"]) < 1e-9 or V["MD"]["T"])])
    doc, tr = synth(drop="pow", beta_T=2e-4, **exact0)
    world("the stored heat in the drop (beta_T 2e-4 per C of u): D-pow's T term recovers it within 10 %, the soaked "
          "point's R_S beyond tol_S; reported only, the class unchanged", doc, "REPORTED", "FITS", more=[
              ("D-pow's T term within 10 % of beta_T",
               lambda V: abs(V["MD"]["T"]["coef"] / tr["beta_T"] - 1) < 0.1 or V["MD"]["T"]),
              ("R_S beyond tol_S (about -beta_T soak_dT = -8e-4)",
               lambda V: abs(V["Q1"]["soak"]["R_S"][0]) > V["Q1"]["soak"]["R_S"][1] or V["Q1"]["soak"])])
    doc, tr = synth(leak_T=0.3, **exact0)
    world("leakage with the stored heat (0.3 W per C of u): M-P's T term recovers it within 10 %", doc, "REPORTED",
          more=[("M-P's T term within 10 % of leak_T",
                 lambda V: abs(V["MP"]["T"]["coef"] / tr["leak_T"] - 1) < 0.1 or V["MP"]["T"])])
    world("u zero on every point (noise_T 0): the T term not identified, said, nothing else changes",
          synth(noise_T=0.0, **exact0)[0], "REPORTED", "FITS", "D-ACT", more=[
              ("M-P's T term 'not identified' or 'zero'", lambda V: "why" in V["MP"]["T"] or V["MP"]["T"])])
    world("the SMU ignores k at every P: no clock resolves the offset (reported)", synth(coarse=CLOCKS)[0],
          "REPORTED", "FITS", "D-ACT", more=[
              ("no clock resolves", lambda V: [V["Q1"]["P"][P]["disc"] for P in CLOCKS] == [False] * 3)])
    world("the SMU ignores k at 1000 only", synth(coarse=(1000,))[0], "REPORTED", more=[
        ("1000 not resolving, 1500 and 2000 resolving",
         lambda V: [V["Q1"]["P"][P]["disc"] for P in CLOCKS] == [False, True, True])])
    world("no soaked point: said, nothing else changes", synth(soak=False)[0], "REPORTED", "FITS", "D-ACT", more=[
        ("'not given'", lambda V: V["Q1"]["soak"] is None and any("not given" in x for x in V["Q1"]["lines"]))])

    # ---- M-P's classes
    world("1500's power 8 % above the model", synth(held_P1=1.08)[0], "REPORTED", "NO FIT", "D-ACT", more=[
        ("D-pow's input is the measured P1 (a description only)",
         lambda V: V["MD"]["pow_input"].startswith("measured P1"))])
    world("title D's power 15 % above its counters", synth(titleD_extra=0.15)[0], "REPORTED",
          "FITS MICRO", "D-ACT", more=[("V2 fails, V3 passes",
                                         lambda V: (V["MP"]["V2"], V["MP"]["V3"]) == ("fail", "pass"))])
    world("REQ rejected by K-c (a world whose power does not use REQ)",
          synth(rejected=["REQ"], drop="pow", coefP=dict(BASE["coefP"], REQ=0.0))[0], "REPORTED", "FITS",
          "D-POW", more=[("c_R not in M-P's terms", lambda V: "c_R" not in V["MP"]["model"]["coef"]
                          and ("REQ" not in [c for _, c in V["ctx"]["md_terms"]]))])
    world("REQ rejected by K-c in a world whose power uses it: the controls see the misfit",
          synth(rejected=["REQ"])[0], mp="FAIL (instruments)", fl=("c1", "c3", "c4", "c5"),
          mdq="ACTIVITY NOT RESOLVED")
    world("NOT A CLOCK", synth(hcnt="NOT A CLOCK")[0], "REPORTED", more=[
        ("L0 / L4 on the light clock, marked an upper bound",
         lambda V: {p["mark"] for k, p in V["MP"]["pts"].items() if k[0] in ("L0", "L4")} == {"light (upper bound)"}),
        ("M-D judged on 1500 only", lambda V: all("-1500-" in i for i, *_ in V["MD"]["pow"]["res"])),
    ])
    doc = synth()[0]
    mut(doc, lambda r: r.update(data="FAIL: 7.1 a record's magic") if r["id"] == "L2-2000-cold" else None)
    world("a data check fails (L2 2000 cold)", doc, mp="FAIL (instruments)", md="FAIL (instruments)")
    doc = synth()[0]
    mut(doc, lambda r: r.update(data="not judged: 7.3 the wait above T_cold", P1=None)
        if r["id"] == "L4-2000-cold" else None)
    world("a point not judged (L4 2000 cold) is left out and named", doc, "REPORTED", "FITS", "D-ACT", more=[
        ("named", lambda V: any("L4-2000-cold" in x for x in V["MP"]["notes"]))])

    # ---- M-D's classes
    world("1500's drop 2e-3 above both forms", synth(held_d=2e-3)[0], "REPORTED", "FITS", "NO FIT")

    # ---- each control failing alone
    world("c1 alone: 1500's dev(P1) 0.5 (the tolerance blind to a clock-sized error)",
          synth(dev_P1_held=0.5)[0], mp="FAIL (instruments)", md="D-ACT", fl=("c1",))
    # c2 alone in M-P (the launcher's rows only: title D's would let c3 pass, since counts do not
    # matter to a clock-only power). In M-D the launcher's drop is described, not judged (amendment 1
    # B2), so no workload is judged: amendment 1 A20, D-pow, the wrong form, passes at every 1500 point
    # on its own r_max; T-FIT (amendment 1 section 9, approved 2026-11-30) fails it on its training
    # points, D-act is tried and passes, and c4 / c5 (D-act's) fail: the A10 side effect is gone
    world("c2 alone in M-P; M-D: A20's wrong form caught by T-FIT (no judged workload)",
          synth(coefP={c: 0.0 for c in MODEL_COUNTERS}, drop="act", workloads=("launcher",))[0],
          mp="FITS MICRO", md="D-ACT", fl=("c2",), mpq="ACTIVITY NOT RESOLVED", more=[
              ("D-pow passes at every 1500 point but misses training points (T-FIT), D-act judged",
               lambda V: V["MD"]["judged"] == "D-act" and V["MD"]["pow"]["tfit"]
               and all(p for *_, p in V["MD"]["pow"]["res"])),
              ("the launcher's drop described, not judged", lambda V: [i for i, *_ in V["MD"]["pow"]["desc"]]
               == ["launcher-1000", "launcher-2000"] and not any(i.startswith("launcher") for i, *_ in V["MD"]["pow"]["res"]))])
    act = dict(BASE["act"], titleD=dict(BASE["act"]["L1"]))
    world("c3 alone: title D's counts are L1's", synth(act=act, noise_win=0)[0], mp="FAIL (instruments)",
          fl=("c3",))
    doc = synth(act=act, noise_win=0)[0]
    mut(doc, lambda r: r.update(data="not judged: 7.6 exit 9", windows=None) if r["id"] == "titleD-2000" else None)
    world("c3 at one clock only (title D 2000 not judged): c3 not judged, so not passing (A11)", doc,
          mp="FITS MICRO", fl=(), more=[("c3 not judged", lambda V: V["MP"]["c3_judged"] is False),
                                        ("V2 not judged", lambda V: V["MP"]["V2"] == "not judged")])
    world("c4 alone: every training load drops by the clock only", synth(drop="fonly")[0], "REPORTED",
          "FITS", "D-ACT", fl=("c4",), mdq="ACTIVITY NOT RESOLVED")
    world("c5 alone: 1500's dev(q_H) 1.7e-3, loads apart by more than clocks",
          synth(drop="pow", coefP=dict(BASE["coefP"], INSTS_LDS=0.0), dev_qH_held=1.7e-3)[0],
          mp="FITS", md="FAIL (instruments)", fl=("c5",))
    doc = synth(drop="pow", coefP=dict(BASE["coefP"], INSTS_LDS=0.0), dev_qH_held=1.7e-3)[0]
    ids_ = {r["id"]: r for r in doc["points"]}
    ids_["L2-1500-cold"]["dev_q_H"] = 1e-4
    world("c5 at one 1500 point failing (L2's dev(q_H) back to 1e-4), passing at the others: c5 passes only "
          "at every 1500 point, so it fails", doc, mp="FITS", md="D-POW", fl=(),
          more=[("c5 mixed", lambda V: sorted(V["MD"]["pow"]["c5"]) == [False, True, True] or V["MD"]["pow"]["c5"])])

    # ---- worlds at a rule's boundary, or where one rule alone decides (char_mutate.py's run, S7):
    # noise-free where the margin is small, so each boundary is exact
    def ids(doc):
        return {r["id"]: r for r in doc["points"]}

    def scale(doc, pick, **f):
        return mut(doc, lambda r: r.update({k: r[k] * v for k, v in f.items()}) if pick(r) else None)

    exact = dict(noise_P1=0, noise_q=0)
    doc = synth(**exact)[0]
    R = ids(doc)
    for P, k in OFFSET_K.items():   # (a): 4.5e-4 inside tol_a = 1e-4 + 3e-4 + 2 W_q = 6e-4
        R[f"off-{P + k}"].update(q_L=R[f"L1-{P}-cold"]["q_L"] * (1 + 4.5e-4), dev_q_L=3e-4)
    world("resolution: q_L(P + k) 4.5e-4 off, inside tol_a 6e-4 (its dev 3e-4, 2 W_q 2e-4 of it): (a) passes, "
          "the offset not resolved", doc, "REPORTED", more=[
              ("no clock resolves", lambda V: not any(V["Q1"]["P"][P]["disc"] for P in CLOCKS))])
    doc = synth(**exact)[0]
    R = ids(doc)
    for P, k in OFFSET_K.items():   # (b): 5.5e-4 inside tol_b = 2e-4 + 2 W_q + 2e-4 = 6e-4, (a) failing
        R[f"off-{P + k}"]["q_H"] = R[f"L1-{P}-cold"]["q_H"] * (1 + 5.5e-4)
    world("resolution: q_H(P + k) 5.5e-4 off, inside tol_b 6e-4, (a) failing: one control passing is not "
          "resolving", doc, "REPORTED", more=[
              ("no clock resolves", lambda V: not any(V["Q1"]["P"][P]["disc"] for P in CLOCKS))])
    doc = synth(**exact)[0]
    R = ids(doc)                    # R_S at its bound: tol_S = 2 dev q_L + 2 W_q + 2 dev q_H = 6e-4
    R["L1-2000-soak"]["q_H"] = R["L1-2000-cold"]["q_H"] * (1 - 5.9e-4)
    world("the soaked point's R_S -5.9e-4 inside tol_S 6e-4: within", doc, "REPORTED", more=[
        ("within", lambda V: abs(V["Q1"]["soak"]["R_S"][0]) <= V["Q1"]["soak"]["R_S"][1] or V["Q1"]["soak"])])
    R["L1-2000-soak"]["q_H"] = R["L1-2000-cold"]["q_H"] * (1 - 6.1e-4)
    world("the soaked point's R_S -6.1e-4 past tol_S 6e-4: beyond", doc, "REPORTED", more=[
        ("beyond", lambda V: abs(V["Q1"]["soak"]["R_S"][0]) > V["Q1"]["soak"]["R_S"][1] or V["Q1"]["soak"])])
    # amendment 3's mutation run: Q1's report and the T terms at their edges (reported quantities, each
    # checked against its formula; no class moves)
    doc = synth(**exact)[0]
    R = ids(doc)
    for P, k in OFFSET_K.items():   # (a): 5.5e-4 inside tol_a = 1e-4 + 3e-4 + 2 W_q (2e-4) = 6e-4, past 1 W_q
        R[f"off-{P + k}"].update(q_L=R[f"L1-{P}-cold"]["q_L"] * (1 + 5.5e-4), dev_q_L=3e-4)
    world("resolution: q_L(P + k) 5.5e-4 off, inside tol_a 6e-4 only with both W_q: (a) passes", doc, "REPORTED",
          more=[("no clock resolves", lambda V: not any(V["Q1"]["P"][P]["disc"] for P in CLOCKS))])
    doc = synth(**exact)[0]
    R = ids(doc)
    for k_ in ("q_H", "q_L"):       # the soak's clock 1e-3 off in both: its light ratio removes it from R_S
        R["L1-2000-soak"][k_] = R["L1-2000-cold"][k_] * (1 + 1e-3)
    world("the soaked point's q_H and q_L both 1e-3 up: R_S 0 (the light ratio divides it out)", doc, "REPORTED", more=[
        ("R_S within 1e-12 of 0", lambda V: abs(V["Q1"]["soak"]["R_S"][0]) < 1e-12 or V["Q1"]["soak"])])
    doc = synth(**exact)[0]
    ids(doc)["L1-2000-soak"]["data"] = "not judged: 7.6: r2-soak exit 9"
    world("the soaked point not judged: not compared, said", doc, "REPORTED", more=[
        ("no comparison", lambda V: V["Q1"]["soak"] is None and any("not judged" in x for x in V["Q1"]["lines"])
         or V["Q1"]["soak"])])
    world("the SMU ignores k at 2000 only: the soaked point's comparison says 2000 does not resolve",
          synth(coarse=(2000,))[0], "REPORTED", more=[
              ("2000's resolution not shown (1000's is)", lambda V: V["Q1"]["soak"]["disc"] is False
               and V["Q1"]["P"][1000]["disc"] is True or V["Q1"]["soak"])])
    # t_term on a hand-made set: y = 5 + 2 u exactly, u the residual of T on the line of (P1, T)
    P1s, Ts = [1.0, 2.0, 3.0, 4.0, 5.0], [10.0, 12.5, 13.8, 16.2, 18.0]
    mP, mT = sum(P1s) / 5, sum(Ts) / 5
    bb = sum((p - mP) * (t - mT) for p, t in zip(P1s, Ts)) / sum((p - mP) ** 2 for p in P1s)
    aa = mT - bb * mP
    uu = [t - (aa + bb * p) for p, t in zip(P1s, Ts)]
    ys = [5 + 2 * x for x in uu]
    t = t_term([{"p0": 1.0}] * 5, ys, ["p0"], Ts, P1s, lambda yh, y: yh - y)
    rho = sum(x * x for x in uu) / sum((x - mT) ** 2 for x in Ts)
    check("t_term: y = 5 + 2 u: the coefficient 2, the line (a, b), rho = sum u^2 / sum (T - mean T)^2, r_max 0 "
          "with the term", "coef" in t and abs(t["coef"] - 2) < 1e-9 and abs(t["line"][0] - aa) < 1e-9
          and abs(t["line"][1] - bb) < 1e-9 and abs(t["rho"] / rho - 1) < 1e-9 and t["r_max"] < 1e-9, str(t))
    t2 = t_term([{"p0": 1.0}] * 2, ys[:2], ["p0"], Ts[:2], P1s[:2], lambda yh, y: yh - y)
    check("t_term: two training points: not identified (2 training points)", "coef" not in t2
          and t2.get("why") == "2 training points", str(t2))
    V = run(synth()[0])
    if "crash" in V:
        check("the noisy D-act world runs", False, V["crash"])
    else:
        tr_ = [p for (l, P, s), p in V["MP"]["pts"].items() if P in TRAIN]
        ln = lstsq([[1.0, p["r"]["P1"]] for p in tr_], [p["r"]["GfxTemperature"] for p in tr_])
        check("M-P's T line from the training points' measured P1 (not P1_hat)",
              max(abs(x - y) for x, y in zip(ln, V["MP"]["T"]["line"])) < 1e-9, f"{ln} vs {V['MP']['T']['line']}")
        check("M-D's T term in the judged form's columns (D-act: b0 .. and t_T, no k)",
              V["MD"]["judged"] == "D-act" and "k" not in V["MD"]["T"]["model"]["coef"]
              and "b0" in V["MD"]["T"]["model"]["coef"], str(V["MD"]["T"].get("model")))
    V = run(synth(drop="pow")[0])
    if "crash" in V:
        check("the noisy D-pow world runs", False, V["crash"])
    else:
        ctx, mpm = V["ctx"], V["MP"]["model"]
        trp = [p for (l, P, s), p in V["MP"]["pts"].items() if l in SENSOR and P in TRAIN]
        x = [p["hat"] for p in trp]
        dd = [1 - p["r"]["q_H"] / p["r"]["q_L"] for p in trp]
        k = sum(a * b for a, b in zip(x, dd)) / sum(a * a for a in x)
        check("A15: under FITS D-pow's k is fitted on M-P's P1_hat at the sensor points (not the measured P1)",
              abs(V["MD"]["pow"]["model"]["coef"]["k"] / k - 1) < 1e-9, f"{V['MD']['pow']['model']['coef']['k']} vs {k}")
        r = ctx["W"][("titleD", 1000)]
        es = []
        for w in r["windows"]:
            f = ctx["f_rt"] * w["c_COUNT"] / ctx["CC"]
            hat = predict(mpm, mp_feats(ctx, f, w))
            dw = 1 - (w["c_COUNT"] / ctx["CC"]) / r["q_L"]
            es.append((1 - V["MD"]["pow"]["model"]["coef"]["k"] * hat) / (1 - dw) - 1)
        got = next((e for i, e, *_ in V["MD"]["pow"]["res"] if i == r["id"]), None)
        check("A15: under FITS title D's windows enter D-pow with P1_hat from their counts (not the measured P1)",
              got is not None and abs(got - statistics.median(es)) < 1e-12, f"{got} vs {statistics.median(es)}")
    world("COUNT ticking twice per GPU cycle (C_COUNT 2): f = f_rt c_COUNT / C_COUNT", synth(C=2.0)[0],
          "REPORTED", "FITS", "D-ACT")
    world("C_COUNT 2, the workloads' windows exact, the drop ten times larger (k 8e-4): title D's f from "
          "COUNT, not q_L (A6)", synth(C=2.0, noise_win=0, k=8e-4)[0], "REPORTED", "FITS", "D-ACT")
    doc = synth(held_P1=1.009)[0]   # W_P = 0.01 from L3 (L1's 0.002): the 1500 points 0.9 % off pass
    scale(doc, lambda r: r["id"] == "rep-L3", P1=1.01 / 1.002)
    world("W_P the larger repeat (L3's 1 %): 1500 0.9 % above the model passes", doc, "REPORTED", "FITS",
          "D-ACT")
    doc = synth(wp=0, dev_P1=0, **exact)[0]     # tol_P = 0: V1 passes on r_max alone
    scale(doc, lambda r: r["id"] == "L4-1000-cold", P1=1.01)   # amendment 3: at 2000 (cold only) it reaches 1500
    world("V1 on r_max alone (dev(P1) and W_P 0, one training point 1 % off)", doc, "REPORTED", "FITS", "D-ACT")
    world("V1: one 1500 point 8 % above the model: NO FIT", scale(
        synth()[0], lambda r: r["id"] == "L2-1500-cold", P1=1.08), "REPORTED", "NO FIT", "D-ACT")
    world("c1: one 1500 point's dev(P1) 0.5 passes the 1000 prediction, the others fail: c1 fails", mut(
        synth()[0], lambda r: r.update(dev_P1=0.5) if r["id"] == "L0-1500-cold" else None), "REPORTED",
          "FITS", "D-ACT")
    doc = synth()[0]
    for r in doc["points"]:
        if r["load"] == "launcher":
            for w in r["windows"]:
                w["P1"] *= 1.15
    world("the launcher's power 15 % above its counters: V3 fails alone", doc, "REPORTED", "FITS MICRO",
          "D-ACT", more=[("V2 passes, V3 fails", lambda V: (V["MP"]["V2"], V["MP"]["V3"]) == ("pass", "fail"))])
    world("NOT A CLOCK, the launcher without q_L: V3 not judged (A6), FITS MICRO (A8)", mut(
        synth(hcnt="NOT A CLOCK")[0], lambda r: r.update(q_L=None) if r["load"] == "launcher" else None),
          "REPORTED", "FITS MICRO", more=[("V3 not judged", lambda V: V["MP"]["V3"] == "not judged")])
    world("title D's power 1 % above its counters: inside dev(P1 over windows) (A7)", synth(titleD_extra=0.01)[0],
          "REPORTED", "FITS", "D-ACT")
    world("title D 0.1 % above, windows exact: inside W_P 0.2 % (A7)",
          synth(titleD_extra=0.001, noise_win=0, **exact)[0], "REPORTED", "FITS", "D-ACT")
    doc = synth()[0]
    ids(doc)["titleD-1000"]["windows"][3]["P1"] *= 0.01
    world("one title D window's P1 at 1 % (a glitch): the median window holds", doc, "REPORTED", "FITS",
          "D-ACT")
    world("1500's drop 2.5e-4 above, inside tol_d 3e-4 (W_q 1e-4, dev(q_H) 1e-4 of it)",
          synth(held_d=2.5e-4, **exact)[0], "REPORTED", "FITS", "D-ACT")
    doc = synth()[0]
    ids(doc)["titleD-1000"]["windows"][3]["c_COUNT"] *= 0.01
    world("one title D window's COUNT at 1 % (a glitch): the median window's drop holds", doc, "REPORTED",
          "FITS", "D-ACT")
    doc = synth(**exact)[0]     # title D's d 2.1e-4 off: inside dev(q_H over windows) + dev(q_L) + W_q
    for i in ("titleD-1000", "titleD-2000"):
        for w in ids(doc)[i]["windows"]:
            w["c_COUNT"] *= 1 - 2.1e-4
    world("title D's drop 2.1e-4 off, inside its tol 2.2e-4 / 2.7e-4 (dev(q_H) over windows 2e-5 / 7e-5 of it)",
          doc, "REPORTED", "FITS", "D-ACT")
    doc = synth(workloads=("launcher",), **exact)[0]    # L2's drop + 8e-4 f / f(2000): D-act absorbs it
    for r in doc["points"]:                             # in b_L; D-pow misses by 5.9e-4, in (tol_d, 2 tol_d]
        if r["load"] == "L2" and r["kind"] == "matrix":
            r["q_H"] = r["q_L"] * (r["q_H"] / r["q_L"] - 8e-4 * r["P"] / 2000)
            r["c_COUNT"] = r["C_COUNT"] * r["q_H"]
    world("T-FIT at its bound: D-pow misses L2 2000 by 5.9e-4 against tol_d 3e-4 (no judged workload): D-ACT",
          doc, "REPORTED", md="D-ACT")
    world("D-pow passing: D-act not fitted (9.3: D-act only if D-pow fails)", synth(drop="pow")[0], "REPORTED",
          "FITS", "D-POW", more=[("D-act not fitted", lambda V: V["MD"]["act"] is None)])
    act = {lo: dict(a, INSTS_EXP=a["INSTS_LDS"]) for lo, a in BASE["act"].items()}
    world("INSTS_EXP equal to INSTS_LDS on every load: a rank deficit, FAIL (instruments) (A16)", synth(act=act)[0],
          mp="FAIL (instruments)", md="FAIL (instruments)")
    doc = synth()[0]
    keep = ("L1-1000-cold", "L3-1000-cold", "L1-2000-cold", "L2-2000-cold")
    mut(doc, lambda r: r.update(data="not judged: 7.3") if r["kind"] == "matrix" and r["P"] in TRAIN
        and r["id"] not in keep else None)
    # amendment 1 A15: M-P without a model (NotIdentified, or W_P missing) still leaves M-D judged on
    # the measured P1, a description only
    desc_only = [("M-P has no model", lambda V: "model" not in V["MP"]),
                 ("D-pow's input is the measured P1 (a description only)",
                  lambda V: V["MD"]["pow_input"].startswith("measured P1") and "description only" in V["MD"]["pow_input"])]
    world("four training points for five coefficients: M-P not identified, FAIL (instruments); M-D on the "
          "measured P1 (A15)", doc, mp="FAIL (instruments)", md="D-ACT", more=desc_only)
    world("run 4's L3 repeat not judged: W_P missing, M-P FAIL (instruments) with no fit; M-D on the measured "
          "P1 (A15)", mut(synth()[0], lambda r: r.update(data="not judged: 7.3") if r["id"] == "rep-L3" else None),
          "REPORTED", "FAIL (instruments)", "D-ACT", more=desc_only)

    # ---- input checks (exit 1)
    def refused(name, fn):
        doc = synth()[0]
        fn(doc)
        try:
            judge(doc)
            check(f"input refused: {name}", False, "accepted")
        except InputError as e:
            check(f"input refused: {name}", True)
        except Exception as e:
            check(f"input refused: {name}", False, f"{type(e).__name__}: {e}")

    refused("a field missing", lambda d: d["points"][3].pop("W_q"))
    refused("held_out false on a 1500 point", lambda d: mut(d, lambda r: r.update(held_out=False)
                                                           if r["id"] == "L1-1500-cold" else None))
    refused("an offset at 1005", lambda d: mut(d, lambda r: r.update(P_req=1005) if r["kind"] == "offset"
                                               and r["P"] == 1000 else None))
    refused("W_q differs within (1000, cold)", lambda d: mut(d, lambda r: r.update(W_q=2e-4)
                                                            if r["id"] == "L3-1000-cold" else None))
    refused("COUNTER CLOCK with COUNT rejected", lambda d: d.update(rejected_counters=["COUNT"]))
    refused("a second L1 1000 cold", lambda d: d["points"].append(dict(d["points"][1], id="dup")))
    refused("q_H missing on an ok sensor point", lambda d: mut(d, lambda r: r.update(q_H=None)
                                                              if r["id"] == "L2-1000-cold" else None))
    refused("another format", lambda d: d.update(format="x"))

    def row_set(rid, **kv):
        return lambda d: mut(d, lambda r: r.update(kv) if r["id"] == rid else None)

    def win_set(rid, **kv):
        return lambda d: mut(d, lambda r: r["windows"][0].update(kv) if r["id"] == rid else None)
    refused("f_rt_mhz missing", lambda d: d.pop("f_rt_mhz"))
    refused("hcnt_class not a class", lambda d: d.update(hcnt_class="COUNTER"))
    refused("a rejected counter not a counter", lambda d: d.update(rejected_counters=["MISS"]))
    refused("dT a string", lambda d: d.update(dT="15"))
    refused("points not a list", lambda d: d.update(points=None))
    refused("a field no check reads missing (ThrottlerStatus)", lambda d: d["points"][3].pop("ThrottlerStatus"))
    refused("two rows with one id", lambda d: d["points"][2].update(id=d["points"][1]["id"]))
    refused("P 1200", row_set("L0-1000-cold", P=1200, P_req=1200))
    refused("data neither ok, FAIL nor not judged", row_set("L0-1000-cold", data="maybe"))
    refused("a workload with a state", row_set("titleD-1000", state="cold"))
    refused("a matrix row of load L9", row_set("L0-1000-cold", load="L9"))
    refused("an offset row hot", row_set("off-1003", state="hot"))
    refused("an offset row of L2", row_set("off-1003", load="L2"))
    refused("a matrix row hot (amendment 3 D2: cold only)", row_set("L1-1000-cold", state="hot"))
    refused("the soak row at 1000", row_set("L1-2000-soak", P=1000, P_req=1000))
    refused("the soak row of L2", row_set("L1-2000-soak", load="L2"))
    refused("the soak row cold", row_set("L1-2000-soak", state="cold"))
    refused("a second soak row", lambda d: d["points"].append(dict(next(r for r in d["points"] if r["kind"] == "soak"),
                                                                   id="soak2")))
    refused("an ok soak row without q_H", row_set("L1-2000-soak", q_H=None))
    refused("an ok matrix row without GfxTemperature (the covariate)", row_set("L2-1000-cold", GfxTemperature=None))
    refused("a repeat row of L2", row_set("rep-L3", load="L2"))
    refused("a row of kind 'other'", row_set("L0-1000-cold", kind="other"))
    refused("an ok row's P1 0", row_set("L0-1000-cold", P1=0.0))
    refused("an ok row's dev_P1 negative", row_set("L0-1000-cold", dev_P1=-0.1))
    refused("an ok row's P1 not finite", row_set("L0-1000-cold", P1=float("inf")))
    refused("an ok row's P1 null", row_set("L0-1000-cold", P1=None))
    refused("an ok row's c_REQ null", row_set("L0-1000-cold", c_REQ=None))
    refused("an ok sensor row's C_COUNT null", row_set("L2-1000-cold", C_COUNT=None))
    refused("a workload with one window", lambda d: mut(d, lambda r: r.update(windows=r["windows"][:1])
                                                         if r["id"] == "titleD-1000" else None))
    refused("a window's c_REQ null", win_set("titleD-1000", c_REQ=None))
    refused("a window's P1 0", win_set("titleD-1000", P1=0.0))
    V = run(synth()[0])
    check("the report prints", "crash" not in V and report_ok(V))

    print(f"{n[0] - len(bad)} of {n[0]} checks passed")
    if bad:
        print("FAILED: " + "; ".join(bad))
        return 1
    return 0


def report_ok(V):
    import io
    buf = io.StringIO()
    report(V, buf)
    return "M-D: " in buf.getvalue()


def main(argv):
    if argv == ["--selftest"]:
        return selftest()
    if len(argv) == 1 and not argv[0].startswith("-"):
        try:
            with open(argv[0], encoding="utf-8") as fh:
                V = judge(json.load(fh))
        except (OSError, ValueError, InputError) as e:
            print(f"char_fit: input error: {e}", file=sys.stderr)
            return 1
        report(V)
        return 0
    print("usage: char_fit.py TABLE.json | --selftest", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
