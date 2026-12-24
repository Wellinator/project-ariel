#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Project Ariel - our shader code against the BOARD's own RADV (not the image's), case by case.
#
# radv_cmp.py compares ariel-shaderc with RADV on the gfx1013 drm-shim of the ariel-mesa image
# (Mesa 26.2.6). The board runs Terra's mesa-vulkan-drivers 26.2.4 (docs/BOARD-FACTS/machine-and-clock.md), which may
# carry its own patches. This closes that gap: the board's RADV compiles the same SPIR-V with the
# same descriptor set and vertex input (tools/aco_probe: pipeline creation only, nothing
# submitted, plan tests/plans/tools-aco.tests), and its final assembly (LLVM's disassembly there) is
# compared with ours under radv_cmp's rules and normalization:
#   - the pixel / compute shader: the same instructions in the same order, the modifiers that
#     change behaviour, the memory offsets;
#   - the vertex shader: in order against ours compiled with RADV's argument layout
#     (--control-radv-ring-offsets, never shipped), and as a multiset (s_clause aside) as shipped.
#
#   board_cmp.py --emit             write the SPIR-V the plan uses into tools/shaderc/board/ (build
#                                   output, not versioned) and check tests/plans/tools-aco.tests lists
#                                   every case with radv_cmp's options; run inside ariel-mesa
#   board_cmp.py RUNDIR             compare the plan's logs (captures/<run>/tests/aco-<case>.log)
#                                   with ours; run inside ariel-mesa
# Controls (the comparison fails unless each is seen): the board's listing of one case against
# our code of another differs; one modifier dropped from our listing differs.
# Exit 0 = every case equal and both controls seen.
import os
import re
import sys

sys.dont_write_bytecode = True          # no tools/shaderc/__pycache__ from the import below
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import radv_cmp as rc                   # noqa: E402  (CASES, norm rules, our listings)

REPO = rc.REPO
BOARD_DIR = os.path.join(HERE, "board")
PLAN = os.path.join(REPO, "tests", "plans", "tools-aco.tests")
PROBE = "./tools/aco_probe/aco_probe"


def plan_command(name):
    """The plan's command for one case: the same options radv_cmp gives aco_probe."""
    src, set0, vs = rc.CASES[name][:3]
    vi = rc.CASES[name][3] if len(rc.CASES[name]) > 3 else []
    spv = [f"tools/shaderc/board/{name}_vs.spv"] if vs else []
    spv.append(f"tools/shaderc/board/{name}.spv")
    args = [*spv, "--device", "RADV"] + (["--set0", set0] if set0 else []) + list(vi) + ["--ir", "Assembly"]
    return "RADV_DEBUG=nongg " + PROBE + " " + " ".join(args)


def emit():
    os.makedirs(BOARD_DIR, exist_ok=True)
    for name in rc.CASES:
        src, _, vs = rc.CASES[name][:3]
        rc.spirv(src, os.path.join(BOARD_DIR, name + ".spv"))
        if vs:
            rc.spirv(vs, os.path.join(BOARD_DIR, name + "_vs.spv"))
    with open(PLAN, encoding="utf-8") as f:
        plan = {l.split("|")[0].strip(): l.split("|")[3].strip() for l in f
                if l.strip() and not l.startswith("#") and l.count("|") >= 3}
    bad = 0
    for name in rc.CASES:
        want = plan_command(name)
        got = plan.get("aco-" + name.replace("_", "-"))
        if got != want:
            bad += 1
            print(f"[ERROR] tests/plans/tools-aco.tests: case aco-{name.replace('_', '-')} should run:\n        {want}\n"
                  f"        it runs: {got}")
    print(f"[{'ok' if not bad else 'ERROR'}] {len(rc.CASES)} cases: SPIR-V in tools/shaderc/board/, plan "
          f"{'matches radv_cmp' if not bad else 'out of date'}")
    return 1 if bad else 0


def board_programs(log):
    """The Assembly listings of a board log, in order (VS then PS for a graphics pipeline)."""
    progs, cur = [], None
    for line in log.splitlines():
        if re.match(r"\[ir\] \d+: Assembly ", line):
            cur = []
        elif line.startswith("[ir] end of Assembly"):
            progs.append(cur)
            cur = None
        elif cur is not None:
            text = line.split(";", 1)[0].strip()      # drop LLVM's "; encoding" comment
            if text and not text.endswith(":"):         # and the block labels
                op, _, rest = text.partition(" ")
                cur.append(rc.norm(op, rest))
    return progs


def compare(rundir):
    import tempfile
    bad, got = 0, {}
    with tempfile.TemporaryDirectory() as tmp:
        for name in rc.CASES:
            path = os.path.join(rundir, "tests", "aco-" + name.replace("_", "-") + ".log")
            if not os.path.exists(path):
                print(f"[ERROR] {name}: no board log {path}")
                bad += 1
                continue
            log = open(path, encoding="utf-8", errors="replace").read()
            drv = re.search(r"\[dev\] driver: (.*)", log)
            progs = board_programs(log)
            src, _, vs = rc.CASES[name][:3]
            vi = rc.CASES[name][3] if len(rc.CASES[name]) > 3 else []
            spv = os.path.join(tmp, name + ".spv")
            rc.spirv(src, spv)
            ours = [rc.ours_listing(spv, name, tmp)]
            ring = None
            if vs:
                vspv = os.path.join(tmp, name + "_vs.spv")
                rc.spirv(vs, vspv)
                ours.insert(0, rc.ours_listing(vspv, name + "_vs", tmp, vi))
                ring = rc.ours_listing(vspv, name + "_vs_ring", tmp, [*vi, rc.RING])
            if len(progs) != len(ours):
                print(f"[ERROR] {name}: the board printed {len(progs)} programs, expected {len(ours)}")
                bad += 1
                continue
            tag = f" ({drv.group(1)})" if drv and not got else ""
            if vs:
                rv, ov = progs[0], ours[0]
                bad += not rc.same(f"{name} VS (board RADV{tag}) with RADV's argument layout", rv, ring)
                ok = rc.multiset(rv) == rc.multiset(ov)
                bad += not ok
                print(f"[{'ok' if ok else 'FAIL'}]   {name} VS as shipped: "
                      + ("the same instructions as a multiset" if ok else "NOT the same multiset"))
                tag = ""
            bad += not rc.same(f"{name} (board RADV{tag})", progs[-1], ours[-1])
            got[name] = (progs[-1], ours[-1])
    # controls
    if len(got) >= 2:
        a, b = list(got)[:2]
        ok = got[a][0] != got[b][1]
        bad += not ok
        print(f"[{'ok' if ok else 'FAIL'}]   control: the board's {a} vs our {b} {'differ' if ok else 'compare EQUAL'}")
    else:
        bad += 1
        print("[FAIL]   control: fewer than two cases compared")
    seen = False
    for name, (board, ours) in got.items():
        i = next((k for k, l in enumerate(ours) if any(f" {f}" in l for f in rc.FLAGS)), None)
        if i is None:
            continue
        cut = list(ours)
        cut[i] = " ".join(w for w in cut[i].split() if w not in rc.FLAGS)
        seen = cut != board
        print(f"[{'ok' if seen else 'FAIL'}]   control: {name} with the modifiers of instruction {i} dropped "
              f"{'differs' if seen else 'compares EQUAL'}")
        break
    bad += not seen
    print("--- all equal to the board's RADV" if not bad else f"--- {bad} FAILED")
    return 1 if bad else 0


def main():
    if len(sys.argv) == 2 and sys.argv[1] == "--emit":
        return emit()
    if len(sys.argv) == 2 and os.path.isdir(sys.argv[1]):
        return compare(sys.argv[1])
    print(__doc__ or "usage: board_cmp.py --emit | RUNDIR")
    return 1


if __name__ == "__main__":
    sys.exit(main())
