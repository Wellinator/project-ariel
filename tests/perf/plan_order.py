#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - a plan's stated runs come out in their stated order (offline, no board).

    python3 -I plan_order.py PLAN.tests [PLAN.tests ...]
    python3 -I plan_order.py --expect-refusal PLAN.tests     (control: must find a misordered run)

The ArielOS runner (tools/remote/ariel-run-os.sh) reads the plan line by line and runs only the
selected cases (`ariel test <plan> <cases...>` passes them as --only a,b,...), so the cases run in
the plan file's order, whatever order they are named in. A plan's header states its runs as
comment lines `#   run <id>: python tools/ariel.py test <plan> <case> <case> ...`; for each one
this check requires every named case to exist once in the plan and the file's order of the named
cases to equal the stated order. Exit 0 every run holds; 1 a run would run in another order, a
case is missing or named twice, or a header names another plan; 3 no stated run found.
"""
import os
import re
import sys

RUN_RE = re.compile(r"^#\s+run\s+(\S+):\s+python\s+tools/ariel\.py\s+test\s+(\S+)\s+(.+?)\s*$")


def check(path, out=print):
    plan = os.path.basename(path)[:-len(".tests")] if path.endswith(".tests") else os.path.basename(path)
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    names = [l.split("|")[0].strip() for l in lines if l.strip() and not l.startswith("#") and "|" in l]
    runs = [m.groups() for m in map(RUN_RE.match, lines) if m]
    if not runs:
        out(f"{path}: no stated run ('#   run <id>: python tools/ariel.py test {plan} ...')")
        return 3
    bad = 0
    for rid, p, rest in runs:
        want = rest.split()
        if p != plan:
            out(f"{path}: run {rid} names plan {p}, not {plan}")
            bad += 1
            continue
        missing = [c for c in want if names.count(c) != 1]
        if missing or len(set(want)) != len(want):
            out(f"{path}: run {rid}: cases missing, repeated in the plan or named twice: {missing or want}")
            bad += 1
            continue
        got = [n for n in names if n in want]
        if got != want:
            out(f"{path}: run {rid} would run {' '.join(got)}, not the stated {' '.join(want)}")
            bad += 1
        else:
            out(f"ok: {plan} run {rid}: {len(want)} cases in the stated order")
    return 1 if bad else 0


def main(argv):
    if len(argv) == 2 and argv[0] == "--expect-refusal":
        rc = check(argv[1], out=lambda *a: None)
        print(f"control: plan_order.py refuses {os.path.basename(argv[1])} (exit {rc})" if rc == 1 else
              f"FAIL control: plan_order.py did not refuse {argv[1]} (exit {rc})")
        return 0 if rc == 1 else 1
    if not argv or argv[0].startswith("-"):
        print(__doc__.split("\n\n")[1], file=sys.stderr)
        return 3
    rc = 0
    for p in argv:
        rc = max(rc, check(p))
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
