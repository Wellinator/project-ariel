#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Phase 4: control blobs for alu_test's interface check (never dispatched).

    make_controls.py OUTDIR

Each is a valid .asb (asb_pack.py accepts it) made from aco/alu_aco.{bin,json} with one
interface property changed, and the reason alu_test --expect-refusal must print:
  ctl_block.asb   workgroup 128x1x1                     -> "workgroup is not 64x1x1"
  ctl_tgid.asb    TGID x and y                          -> "workgroup ids"
  ctl_swap.asb    s0/s1 argument offsets swapped        -> "arguments neither kernarg"
  ctl_short.asb   4 push dwords, 16-byte block          -> "argument block is not 20 bytes"
and one for lds_test, from aco/lds_aco_big.{bin,json}:
  ctl_lds_under.asb  the 32 KiB LDS kernel with 512 bytes of LDS in the header (and RSRC2)
                     -> lds_test refuses it normally ("LDS smaller than the array"); with
                        --expect-wrong it runs it on the GPU and must see wrong results
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    out = sys.argv[1]
    base = json.load(open(os.path.join(HERE, "aco", "alu_aco.json"), encoding="utf-8"))
    code = os.path.join(HERE, "aco", "alu_aco.bin")
    variants = {}
    m = json.loads(json.dumps(base)); m["block"] = [128, 1, 1]; variants["ctl_block"] = m
    m = json.loads(json.dumps(base)); m["tgid"] = "xy"; variants["ctl_tgid"] = m
    m = json.loads(json.dumps(base)); m["user"][0]["arg"], m["user"][1]["arg"] = 4, 0; variants["ctl_swap"] = m
    m = json.loads(json.dumps(base)); m["user"] = m["user"][:4]; m["args"] = 16; variants["ctl_short"] = m
    # LDS: the 32 KiB kernel's code with a header that allocates one 512-byte granule. Valid as a
    # blob (RSRC2.LDS_SIZE agrees with the header); lds_test --expect-wrong must see wrong results.
    lds = json.load(open(os.path.join(HERE, "aco", "lds_aco_big.json"), encoding="utf-8"))
    lds["lds"] = 512
    variants["ctl_lds_under"] = lds
    codes = {"ctl_lds_under": os.path.join(HERE, "aco", "lds_aco_big.bin")}
    for name, meta in variants.items():
        meta["name"] = name
        jp = os.path.join(out, name + ".json")
        with open(jp, "w", encoding="utf-8", newline="") as f:
            json.dump(meta, f)
        p = subprocess.run([sys.executable, os.path.join(HERE, "..", "..", "tools", "asb_pack.py"), "--code",
                            codes.get(name, code),
                            "--meta", jp, "--out", os.path.join(out, name + ".asb")], capture_output=True, text=True)
        if p.returncode:
            sys.exit(f"make_controls: asb_pack refused {name}: {p.stderr.strip()}")
    print("make_controls: " + " ".join(n + ".asb" for n in variants))


if __name__ == "__main__":
    main()
