#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - disassemble raw GFX10 code with LLVM (an independent check of ACO's output).

    disasm.py code.bin [--mcpu gfx1013]

Feeds the bytes to `llvm-mc --disassemble` (wave64). Exit code 1 if LLVM reports an invalid
instruction, so a bad encoding cannot pass silently.
"""
import argparse
import subprocess
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("code")
    ap.add_argument("--mcpu", default="gfx1013")
    a = ap.parse_args()
    data = open(a.code, "rb").read()
    hexs = " ".join(f"0x{b:02x}" for b in data)
    p = subprocess.run(["llvm-mc", "--disassemble", "-triple=amdgcn-amd-amdhsa", f"-mcpu={a.mcpu}",
                        "-mattr=+wavefrontsize64"], input=hexs, capture_output=True, text=True)
    sys.stdout.write(p.stdout)
    sys.stderr.write(p.stderr)
    if p.returncode or "invalid instruction" in p.stderr:
        sys.exit(1)


if __name__ == "__main__":
    main()
