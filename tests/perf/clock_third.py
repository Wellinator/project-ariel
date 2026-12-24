#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: the third clock (amendment 6).

    clock_third.py --sample N --interval S --out FILE   (on the dev PC; ssh to the board)
    clock_third.py --judge FILE
    clock_third.py --selftest

Run 11 measured s_memrealtime at 99.8135 / 99.8143 MHz against the board's CLOCK_MONOTONIC
(research/bc250-power-telemetry-reading/results-runs-1-10-11.md). This compares the board's
CLOCK_MONOTONIC with the dev PC's clock: each sample is the PC's time.time_ns() before an ssh
command, the board's /proc/uptime (CLOCK_BOOTTIME, the same timekeeper as CLOCK_MONOTONIC, 10 ms
resolution; fs/proc/uptime.c) and the PC's time after it. No GPU access.

The judgement (amendment-6.md, written before the samples): the least-squares line
uptime = a + (1 + x 1e-6) t_pc through (t_pc midpoint, uptime) over every sample; x in ppm. The
two hypotheses: x = 0 (the board's MONOTONIC keeps the PC's time: s_memrealtime is the one off,
at 99.81 MHz real) and x = X_GPU_RIGHT = 1e6 (1 / 0.998135 - 1) = +1868.5 ppm (s_memrealtime is
100.000 MHz real and the board's MONOTONIC runs fast). Verdict: GPU OFF when |x| < 934 - M,
MONOTONIC OFF when |x - 1868.5| < 934 - M, else NOT DECIDED; M = the fit's own margin,
3 x (the largest |residual| in s) / (the span in s) x 1e6 ppm. Data checks (exit 1): at least
10 samples, a span of at least 300 s, every ssh command exit 0 with a numeric uptime, the
board's boot_id the same and non-empty in every sample, each sample's round trip below 2 s.

Exit: 0 verdict given (GPU OFF or MONOTONIC OFF), 2 NOT DECIDED, 1 a data check failed,
3 input / usage error.
"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
X_GPU_RIGHT = 1e6 * (1 / 0.998135 - 1)  # run 11's 99.8135 MHz against MONOTONIC, if s_memrealtime is 100.000
HALF = 934.0                            # half the distance between the two hypotheses (ppm)
MIN_SAMPLES, MIN_SPAN_S, MAX_RTT_S = 10, 300.0, 2.0
PROBE = "cat /proc/sys/kernel/random/boot_id /proc/uptime"


def ssh_board():
    sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
    import ariel                        # noqa: E402  (the .env's board, as `ariel test` uses it)
    ariel.load_first_env(ariel.worktree_roots())
    t, _, opts = ariel.resolve_target(None)
    return ["ssh", *opts, "-o", "BatchMode=yes", "-o", "ConnectTimeout=8", t, PROBE]


def sample(n, interval, out):
    cmd, rows = ssh_board(), []
    for i in range(n):
        start = time.monotonic()
        t0 = time.time_ns()
        r = subprocess.run(cmd, capture_output=True, text=True)
        t1 = time.time_ns()
        lines = r.stdout.split("\n")
        rows.append({"t0": t0, "t1": t1, "rc": r.returncode, "boot_id": lines[0].strip() if lines else "",
                     "uptime": lines[1].split()[0] if len(lines) > 1 and lines[1].split() else ""})
        print(f"{i}: rc {r.returncode} rtt {(t1 - t0) / 1e6:.1f} ms uptime {rows[-1]['uptime']}", flush=True)
        with open(out, "w", encoding="utf-8") as f:
            json.dump(rows, f, indent=0)
        if i + 1 < n:
            time.sleep(max(0.0, interval - (time.monotonic() - start)))
    return 0


def judge(rows, out=sys.stdout):
    pr = lambda s: print(s, file=out)
    fails = []
    if len(rows) < MIN_SAMPLES:
        fails.append(f"{len(rows)} samples, fewer than {MIN_SAMPLES}")
    def num(v):
        try:
            float(v)
            return True
        except (TypeError, ValueError):
            return False
    bad = [i for i, r in enumerate(rows) if r["rc"] != 0 or not num(r["uptime"])]
    if bad:
        fails.append(f"samples {bad}: the ssh command failed")
    if len({r["boot_id"] for r in rows}) > 1:
        fails.append("the board's boot_id changed between samples (a reboot)")
    if any(not r["boot_id"] for r in rows):
        fails.append("a sample without the board's boot_id")
    slow = [i for i, r in enumerate(rows) if (r["t1"] - r["t0"]) / 1e9 >= MAX_RTT_S]
    if slow:
        fails.append(f"samples {slow}: round trip {MAX_RTT_S} s or more")
    if fails:
        for f in fails:
            pr(f"FAIL (data) {f}")
        return 1, {"verdict": "FAIL"}
    t = [(r["t0"] + r["t1"]) / 2e9 for r in rows]
    u = [float(r["uptime"]) for r in rows]
    span = t[-1] - t[0]
    if span < MIN_SPAN_S:
        pr(f"FAIL (data) span {span:.1f} s, below {MIN_SPAN_S} s")
        return 1, {"verdict": "FAIL"}
    tm, um = sum(t) / len(t), sum(u) / len(u)
    s = sum((a - tm) * (b - um) for a, b in zip(t, u)) / sum((a - tm) ** 2 for a in t)
    res = max(abs(b - (um + s * (a - tm))) for a, b in zip(t, u))
    x, m = 1e6 * (s - 1), 3e6 * res / span
    rtt = sorted((r["t1"] - r["t0"]) / 1e6 for r in rows)
    pr(f"samples {len(rows)}, span {span:.1f} s, round trip min/med/max {rtt[0]:.1f}/{rtt[len(rtt) // 2]:.1f}/"
       f"{rtt[-1]:.1f} ms")
    pr(f"board CLOCK_MONOTONIC against the PC: x = {x:+.1f} ppm; largest residual {res * 1e3:.1f} ms; "
       f"margin M = {m:.1f} ppm")
    if abs(x) < HALF - m:
        v, code = "GPU OFF (s_memrealtime runs at about 99.81 MHz real; MONOTONIC keeps the PC's time)", 0
    elif abs(x - X_GPU_RIGHT) < HALF - m:
        v, code = "MONOTONIC OFF (s_memrealtime keeps 100 MHz; the board's MONOTONIC runs fast)", 0
    else:
        v, code = "NOT DECIDED", 2
    pr(f"verdict: {v}")
    return code, {"verdict": v.split(" (")[0], "x": x, "m": m}


def selftest():
    ok = bad = 0

    def world(name, xppm, want, n=21, step=30.0, rtt=0.05, jitter=0.004, mod=None):
        nonlocal ok, bad
        rows, T = [], 1.8e9
        for i in range(n):
            tp = T + i * step
            j = jitter * ((i * 7919) % 11 - 5) / 5          # deterministic, within +-jitter s
            rows.append({"t0": int((tp - rtt / 2) * 1e9), "t1": int((tp + rtt / 2) * 1e9), "rc": 0,
                         "boot_id": "b", "uptime": f"{1000 + i * step * (1 + xppm * 1e-6) + j:.2f}"})
        if mod:
            mod(rows)
        import io
        code, S = judge(rows, io.StringIO())
        if S["verdict"] != want:
            bad += 1
            print(f"BAD {name}: {S} (want {want})")
        else:
            ok += 1
            print(f"ok {name}: {S['verdict']}" + (f", x {S['x']:+.1f} ppm" if "x" in S else ""))
    world("0 ppm", 0, "GPU OFF")
    world("+1868.5 ppm", X_GPU_RIGHT, "MONOTONIC OFF")
    world("-1868.5 ppm (neither)", -X_GPU_RIGHT, "NOT DECIDED")
    world("+934 ppm (half-way)", 934, "NOT DECIDED")
    world("+800 ppm with the 10 ms rounding (inside 934 - M)", 800, "GPU OFF")
    world("+1000 ppm", 1000, "MONOTONIC OFF")
    world("a span of 270 s", 0, "FAIL", n=10)
    world("9 samples", 0, "FAIL", n=9, step=60)
    world("a reboot", 0, "FAIL", mod=lambda r: r[5].update(boot_id="c"))
    world("a failed ssh", 0, "FAIL", mod=lambda r: r[3].update(rc=255, uptime=""))
    world("a non-numeric uptime", 0, "FAIL", mod=lambda r: r[3].update(uptime="x"))
    world("no boot_id in any sample", 0, "FAIL", mod=lambda r: [x.update(boot_id="") for x in r])
    world("a 2 s round trip", 0, "FAIL", mod=lambda r: r[4].update(t1=r[4]["t0"] + 2000000000))
    world("residual 0.5 s (margin past the gap)", 0, "NOT DECIDED",
          mod=lambda r: r[10].update(uptime=f"{float(r[10]['uptime']) + 0.5:.2f}"))
    print(f"selftest: {ok} ok, {bad} BAD")
    return 1 if bad else 0


def main(argv):
    if argv == ["--selftest"]:
        return selftest()
    if len(argv) == 2 and argv[0] == "--judge":
        try:
            with open(argv[1], encoding="utf-8") as f:
                rows = json.load(f)
        except (OSError, ValueError) as e:
            print(f"input error: {e}")
            return 3
        return judge(rows)[0]
    if len(argv) == 6 and argv[0] == "--sample" and argv[2] == "--interval" and argv[4] == "--out":
        return sample(int(argv[1]), float(argv[3]), argv[5])
    print(__doc__.split("\n\n")[1], file=sys.stderr)
    return 3


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
