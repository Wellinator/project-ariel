#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Phase 4: static comparison of ALU kernel blobs (no GPU).

    alu_static.py LABEL=file.asb [LABEL=file.asb ...]

For each .asb (sdk/include/ariel/shader.h): header counts and RSRC1 mode bits, then the code
disassembled by llvm-mc (gfx1013, wave64) from the entry to the first s_endpgm (LLVM's .text
also holds a callable copy of the kernel after it), the loop found from its backward branch,
and per region (whole kernel, loop body) instruction counts by class. The loop body also goes
through llvm-mca (LLVM's gfx10 scheduling model: an estimate, the same yardstick for both).

Occupancy, the RADV rule (radv_shader.c radv_get_max_waves(), GFX10, wave64, no LDS):
min(max_waves_per_simd = 20, 512 / align(VGPRs, 4)) with 512 wave64 VGPRs per SIMD
(ac_gpu_info.c, used when the kernel does not report num_shader_visible_vgprs; to be
confirmed by the board's amdgpu_dump_states). RADV then scales its statistic by
wave_size / 32; the value printed here is before that scaling, the unit LLVM's
"Occupancy [waves/SIMD]" remark uses.

FLOAT_MODE (RSRC1 bits 19:12) fields, ACO aco_ir.h struct float_mode ("matches encoding of
the MODE register"): round32 [1:0], round16_64 [3:2], denorm32 [5:4], denorm16_64 [7:6];
denorm 0 = flush, 3 = keep (aco_ir.h enum fp_denorm).
"""
import re
import struct
import subprocess
import sys

FMA = {"v_fma_f32", "v_fmac_f32", "v_mad_f32", "v_mac_f32", "v_fmaak_f32", "v_fmamk_f32",
       "v_madak_f32", "v_madmk_f32"}
INTMUL = {"v_mul_lo_u32", "v_mul_hi_u32", "v_mad_u64_u32", "v_mul_u32_u24", "v_mad_u32_u24"}


def strip(m):
    return re.sub(r"_e(32|64)$", "", m)


def klass(m):
    b = strip(m)
    if b in FMA:
        return "fma"
    if b in INTMUL:
        return "intmul"
    if m.startswith("v_"):
        return "valu"
    if m.startswith(("global_", "buffer_", "flat_")):
        return "vmem"
    if m.startswith(("s_load", "s_buffer_load")):
        return "smem"
    if m.startswith(("s_branch", "s_cbranch")):
        return "branch"
    if m.startswith(("s_waitcnt", "s_nop", "s_clause", "s_code_end", "s_inst_prefetch")):
        return "wait/nop"
    if m.startswith("s_"):
        return "salu"
    return "other"


CLASSES = ["fma", "intmul", "valu", "salu", "smem", "vmem", "branch", "wait/nop", "other"]


def disasm(code):
    hexs = " ".join(f"0x{b:02x}" for b in code)
    p = subprocess.run(["llvm-mc", "--disassemble", "--show-encoding", "-triple=amdgcn-amd-amdhsa",
                        "-mcpu=gfx1013", "-mattr=+wavefrontsize64"], input=hexs, capture_output=True, text=True)
    if p.returncode or "invalid" in p.stderr:
        sys.exit(f"alu_static: llvm-mc failed: {p.stderr[:300]}")
    out, off = [], 0
    for line in p.stdout.splitlines():
        m = re.match(r"\s+(\S+)(.*?)\s*;\s*encoding: \[(.*)\]", line)
        if not m:
            continue
        size = len(m.group(3).split(","))
        out.append((off, m.group(1), m.group(2).strip(), size))
        off += size
    return out


def mca(lines):
    text = "\n".join(f"{m} {ops}" for m, ops in lines) + "\n"
    p = subprocess.run(["llvm-mca", "-mtriple=amdgcn-amd-amdhsa", "-mcpu=gfx1013", "-mattr=+wavefrontsize64",
                        "-iterations=1000"], input=text, capture_output=True, text=True)
    total = re.search(r"Total Cycles:\s+(\d+)", p.stdout)
    rthr = re.search(r"Block RThroughput:\s+([\d.]+)", p.stdout)
    return (int(total.group(1)) / 1000 if total else None), (float(rthr.group(1)) if rthr else None)


def analyze(label, path):
    blob = open(path, "rb").read()
    f = struct.unpack_from("<24I", blob, 0)
    (magic, version, hbytes, stage, gmaj, gmin, gstep, flags, code_off, code_bytes, _crc, vgprs,
     sgprs, user_sgprs, lds, scratch, bx, by, bz, tgid, tidig, rsrc1, rsrc2, rsrc3) = f
    if magic != 0x31425341 or version != 2:
        sys.exit(f"{path}: not a v2 .asb")
    code = blob[code_off:code_off + code_bytes]
    ins = disasm(code)
    end = next(i for i, x in enumerate(ins) if x[1] == "s_endpgm")
    ins = ins[:end + 1]
    loops = []
    for i, (off, m, ops, size) in enumerate(ins):
        if m.startswith(("s_branch", "s_cbranch")):
            imm = int(ops.split()[-1], 0)
            simm = imm - 0x10000 if imm >= 0x8000 else imm
            if simm < 0:
                target = off + size + 4 * simm
                loops.append((target, off))
    if len(loops) != 1:
        sys.exit(f"{path}: {len(loops)} backward branches (expected 1 loop)")
    lo, hi = loops[0]
    body = [x for x in ins if lo <= x[0] <= hi]
    fm = (rsrc1 >> 12) & 0xFF
    ld = {0: "flush", 1: "keep-in", 2: "keep-out", 3: "keep"}
    occ = min(20, 512 // ((vgprs + 3) // 4 * 4))
    cyc, rthr = mca([(m, o) for _, m, o, _ in body])

    def count(lst):
        c = {k: 0 for k in CLASSES}
        for _, m, _, _ in lst:
            c[klass(m)] += 1
        return c

    whole, loop = count(ins), count(body)
    return {
        "label": label, "path": path, "vgprs": vgprs, "sgprs": sgprs, "user_sgprs": user_sgprs,
        "rsrc1": rsrc1, "rsrc2": rsrc2, "fm": fm,
        "fm_s": f"0x{fm:02x} (round {fm & 3}/{(fm >> 2) & 3}, denorm32 {ld[(fm >> 4) & 3]}, "
                f"denorm16/64 {ld[(fm >> 6) & 3]})",
        "ieee": bool(rsrc1 & (1 << 23)), "wgp": bool(rsrc1 & (1 << 29)), "occ": occ,
        "n": len(ins), "bytes": ins[-1][0] + ins[-1][3], "loop_n": len(body), "loop_bytes": hi + 4 - lo,
        "whole": whole, "loop": loop, "mca_cyc": cyc, "mca_rthr": rthr, "body": body,
        "fma_ops": sorted({strip(m) for _, m, _, _ in body if klass(m) == "fma"}),
        "intmul_ops": sorted({strip(m) for _, m, _, _ in body if klass(m) == "intmul"}),
    }


def main():
    rs = [analyze(*a.split("=", 1)) for a in sys.argv[1:]]
    w = max(len(r["label"]) for r in rs)
    rows = [
        ("kernel instructions (entry..s_endpgm)", lambda r: f"{r['n']} ({r['bytes']} B)"),
        ("loop body instructions", lambda r: f"{r['loop_n']} ({r['loop_bytes']} B)"),
    ] + [(f"  loop: {k}", (lambda k: lambda r: str(r["loop"][k]))(k)) for k in CLASSES] + [
        ("  loop FMA-class opcodes", lambda r: ",".join(r["fma_ops"]) or "-"),
        ("  loop integer multiply opcodes", lambda r: ",".join(r["intmul_ops"]) or "-"),
        ("llvm-mca cycles/iteration (1 wave)", lambda r: f"{r['mca_cyc']:.2f}"),
        ("llvm-mca block reciprocal throughput", lambda r: f"{r['mca_rthr']:.2f}"),
        ("VGPRs / SGPRs (header)", lambda r: f"{r['vgprs']} / {r['sgprs']}"),
        ("user SGPRs", lambda r: str(r["user_sgprs"])),
        ("occupancy (RADV rule, wave64/SIMD)", lambda r: str(r["occ"])),
        ("RSRC1 / RSRC2", lambda r: f"0x{r['rsrc1']:08x} / 0x{r['rsrc2']:08x}"),
        ("FLOAT_MODE", lambda r: r["fm_s"]),
        ("IEEE_MODE / WGP_MODE", lambda r: f"{int(r['ieee'])} / {int(r['wgp'])}"),
    ]
    print("| | " + " | ".join(r["label"] for r in rs) + " |")
    print("|---|" + "---|" * len(rs))
    for name, fn in rows:
        print(f"| {name} | " + " | ".join(fn(r) for r in rs) + " |")
    for r in rs:
        print(f"\n--- {r['label']}: loop body ({r['path']})")
        for off, m, ops, _ in r["body"]:
            print(f"  {off:4x}: {m} {ops}")


if __name__ == "__main__":
    main()
