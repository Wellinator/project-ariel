#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: where the judged ramp's reads lie (a report, never a rule).

    smuclk_none_report.py RUN2 RUN3 RUN8

Runs smuclk_verdict's judge on the three runs as the verdict does, then, for each message and
each repetition of the judged ramp (rd-sw-1000-2000-<f>), prints every discriminating ramp read's
class (clk / req / none) with: its start after t1 and before the arrived window (ms, GPU ticks x
10 ns), u = v / v_B, the clk band [lo, hi] (the pre / post windows over q_B with eB), and for a
none read on which side of the band it lies (below: the answer trails the sensor's clock; above:
it leads it). A summary groups the none reads by side and by tenth of the ramp. Nothing here
changes a class; amendment 8 cites it as a report of data already seen.
"""
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import smuclk_verdict as V  # noqa: E402


def main(argv):
    if len(argv) != 4:
        print(__doc__)
        return 1
    runs = {w: V.load_run(p, w) for w, p in zip(("2", "3", "8"), argv[1:])}
    for msg in V.MSGS:
        X = V.judge_message(msg, runs)
        rows = X.get("rp", {}).get(f"{V.RAMP}-{msg}")
        print(f"== {msg}: verdict rule {X.get('rule')}")
        if not rows or "eB" not in X["num"]:
            print("  the ramp was not classified (the verdict stopped before the ramp rules)")
            continue
        eB, rB = X["num"]["eB"], X["num"]["rB"]
        print(f"  eB {eB:.6f}  rB {rB:.6f}")
        side = {"below": 0, "above": 0}
        tenth = {}
        for row in rows:
            rep, an, t1, A0 = row["rep"], row["an"], row["t1"], row["A0"]
            qB, vB = row["q_B"], row["v_B"]
            L = A0 - t1
            print(f"  rep {row['k']}: ramp t1 -> arrived window {L / 1e5:.3f} ms, v_B {vB}, "
                  f"q_B {qB:.6f}")
            for i in sorted(row["cls"]):
                c = row["cls"][i]
                lo, hi = an["pre"][i] / qB * (1 - eB), an["post"][i] / qB * (1 + eB)
                u = rep["v"][i] / vB
                t = rep["ta"][i] - t1
                s = ""
                if c == "none":
                    s = "below" if u < lo else "above"
                    side[s] += 1
                    b = min(9, int(10 * t / L))
                    tenth[b] = tenth.get(b, 0) + 1
                print(f"    {t / 1e5:8.3f} ms  to A0 {(A0 - rep['ta'][i]) / 1e5:7.3f}  "
                      f"v {rep['v'][i]:5d}  u {u:.5f}  band [{lo:.5f}, {hi:.5f}]  {c} {s}")
        print(f"  none by side: {side}")
        print("  none by tenth of t1 -> A0: "
              + ", ".join(f"{b / 10:.1f}-{(b + 1) / 10:.1f}: {tenth[b]}" for b in sorted(tenth)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
