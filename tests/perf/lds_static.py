#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Phase 4: static facts of the LDS test blobs (no GPU).

    lds_static.py LABEL=file.asb [...]

Per blob: code size, VGPRs, LDS bytes and RSRC2.LDS_SIZE, CU/WGP mode, the s_barrier count and
how many of them have an `s_waitcnt lgkmcnt(0)` among the 3 instructions before (all LDS
accesses of the wave done before the barrier), and the occupancy by RADV's rule
(radv_shader.c radv_get_max_waves(), GFX10, wave64): min(20, 512 / align(VGPRs, 4)) by VGPRs,
and by LDS ceil(lds_per_cu_wgp / align(lds, 512) * waves_per_workgroup / simds_per_cu_wgp)
with 64 KiB per CU (x2 in WGP mode) and 2 SIMDs per CU (x2 in WGP mode) (ac_gpu_info.c).
"""
import struct
import subprocess
import sys


def listing(code):
    hexs = " ".join(f"0x{b:02x}" for b in code)
    p = subprocess.run(["llvm-mc", "--disassemble", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx1013",
                        "-mattr=+wavefrontsize64"], input=hexs, capture_output=True, text=True)
    if p.returncode or "invalid" in p.stderr:
        sys.exit(f"lds_static: llvm-mc failed: {p.stderr[:200]}")
    ins = [l.split()[0] + " " + " ".join(l.split()[1:]) for l in p.stdout.splitlines() if l.strip() and
           not l.strip().startswith(".")]
    end = next(i for i, x in enumerate(ins) if x.startswith("s_endpgm"))
    return ins[:end + 1]


def main():
    print("| | code | VGPRs | LDS bytes | LDS_SIZE | mode | s_barrier | with lgkmcnt(0) before | "
          "occupancy by VGPRs / by LDS (wave64 per SIMD) |")
    print("|---|---|---|---|---|---|---|---|---|")
    for arg in sys.argv[1:]:
        label, path = arg.split("=", 1)
        b = open(path, "rb").read()
        f = struct.unpack_from("<24I", b, 0)
        code_off, code_bytes, vgprs, lds, block, rsrc1, rsrc2 = f[8], f[9], f[11], f[14], f[16:19], f[21], f[22]
        ins = listing(b[code_off:code_off + code_bytes])
        bars = [i for i, x in enumerate(ins) if x.startswith("s_barrier")]
        waited = sum(1 for i in bars if any(x.startswith("s_waitcnt lgkmcnt(0)") for x in ins[max(0, i - 3):i]))
        wgp = bool(rsrc1 & (1 << 29))
        occ_v = min(20, 512 // ((vgprs + 3) // 4 * 4))
        waves_wg = (block[0] * block[1] * block[2] + 63) // 64
        lds_cu = 65536 * (2 if wgp else 1)
        simds = 2 * (2 if wgp else 1)
        occ_l = -(-(lds_cu // ((lds + 511) // 512 * 512)) * waves_wg // simds) if lds else 20
        print(f"| {label} | {len(ins)} instr ({code_bytes} B) | {vgprs} | {lds} | {(rsrc2 >> 15) & 0x1FF} | "
              f"{'WGP' if wgp else 'CU'} | {len(bars)} | {waited} | {occ_v} / {min(20, occ_l)} |")


if __name__ == "__main__":
    main()
