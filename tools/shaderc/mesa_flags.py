#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - print the -D defines Mesa's own build used for src/amd/common/ac_gpu_info.c.

    mesa_flags.py /opt/src/mesa-26.2.6/build/compile_commands.json

ariel_shaderc includes Mesa's internal headers, which depend on those defines (endianness,
threads, builtins). Taking them from the pinned build keeps them right if the Mesa version
changes. Defines with quoted string values (PACKAGE_*) are not needed and are left out.
"""
import json
import shlex
import sys


def main():
    cmds = json.load(open(sys.argv[1], encoding="utf-8"))
    entry = [c for c in cmds if c["file"].endswith("amd/common/ac_gpu_info.c")]
    if len(entry) != 1:
        sys.exit("mesa_flags: ac_gpu_info.c not found in compile_commands.json")
    args = shlex.split(entry[0]["command"])
    out = [a for a in args if a.startswith("-D") and '"' not in a and not a.startswith("-DPACKAGE_")]
    print(" ".join(out))


if __name__ == "__main__":
    main()
