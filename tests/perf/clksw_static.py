#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S4: the clock-switch sampler's code is the sensor's (no GPU).

    clksw_static.py CLK.asb CLKSW.asb                       the check (exit 0 = it holds)
    clksw_static.py --expect-refusal CLK.asb CLKSW.asb      control: exit 0 only if refused
    clksw_static.py --reads-after-store OUT.asb CLKSW.asb   writes the control's copy: the two
                                                            reads and their wait moved after
                                                            the sample's store

research/bc250-power-clock-switch/design.md, "Tests offline": clksw.s's SALU loop must be clk.s's byte
for byte, each sample's two reads (s_memtime, s_memrealtime) must come before its store, and the
store's address must come from the sample index. In each blob the code is disassembled by
llvm-mc (gfx1013, wave64) from the entry to the first s_endpgm (as alu_clock_static.py does);
loops are found from their backward branches. Checked:

  1. clk.s has exactly one backward branch (its loop); clksw.s exactly two: the inner one (the
     loop) nested in the outer one (the samples), and the inner body equal to clk.s's byte for
     byte;
  2. clksw.s has exactly one s_memtime and one s_memrealtime, in that order, both in the outer
     body before the inner loop, then an s_waitcnt lgkmcnt(0), then the outer body's only store
     (global_store_dwordx4), with no read after the store;
  3. the store's data VGPRs are written by v_mov from the two reads' SGPRs (m lo, m hi, r lo,
     r hi), and its address VGPR by v_mov from an SGPR built as (i << 4) + base, where i is the
     outer loop's counter (s_add_u32 i, i, 1 and s_cmp_lg_u32 i, ... before the outer branch).

Printed, not judged: each loop body's offset and its offset mod 64 (the instruction-cache line).
"""
import re
import struct
import subprocess
import sys

READS = ("s_memtime", "s_memrealtime")


def disasm(code):
    hexs = " ".join(f"0x{b:02x}" for b in code)
    p = subprocess.run(["llvm-mc", "--disassemble", "--show-encoding", "-triple=amdgcn-amd-amdhsa",
                        "-mcpu=gfx1013", "-mattr=+wavefrontsize64"], input=hexs, capture_output=True, text=True)
    if p.returncode or "invalid" in p.stderr:
        sys.exit(f"clksw_static: llvm-mc failed: {p.stderr[:300]}")
    out, off = [], 0
    for line in p.stdout.splitlines():
        m = re.match(r"\s+(\S+)(.*?)\s*;\s*encoding: \[(.*)\]", line)
        if not m:
            continue
        size = len(m.group(3).split(","))
        ops = [o.strip() for o in m.group(2).strip().split(",")] if m.group(2).strip() else []
        out.append((off, m.group(1), ops, size))
        off += size
    end = next(i for i, x in enumerate(out) if x[1] == "s_endpgm")
    return out[:end + 1]


def load(path):
    blob = open(path, "rb").read()
    f = struct.unpack_from("<24I", blob, 0)
    magic, version, code_off, code_bytes = f[0], f[1], f[8], f[9]
    if magic != 0x31425341 or version != 2:
        sys.exit(f"{path}: not a v2 .asb")
    return blob, code_off, blob[code_off:code_off + code_bytes]


def back_branches(ins):
    """(target, end) of every backward branch, by its end offset."""
    loops = []
    for off, m, ops, size in ins:
        if m.startswith(("s_branch", "s_cbranch")):
            imm = int(ops[-1].split()[-1], 0)
            simm = imm - 0x10000 if imm >= 0x8000 else imm
            if simm < 0:
                loops.append((off + size + 4 * simm, off + size))
    return loops


def sgpr_pair(op):
    """'s[14:15]' -> ('s14', 's15')."""
    m = re.fullmatch(r"s\[(\d+):(\d+)\]", op)
    return (f"s{m.group(1)}", f"s{int(m.group(1)) + 1}") if m and int(m.group(2)) == int(m.group(1)) + 1 else None


def last_write(ins, before, reg):
    """The last instruction before index 'before' whose first operand is 'reg'."""
    for k in range(before - 1, -1, -1):
        if ins[k][2] and ins[k][2][0] == reg:
            return k
    return None


def check(clk, clksw):
    """None if every rule holds, else the reason."""
    _, _, kcode = load(clk)
    _, _, scode = load(clksw)
    kins, sins = disasm(kcode), disasm(scode)
    kl = back_branches(kins)
    if len(kl) != 1:
        return f"{clk}: {len(kl)} backward branches (expected 1 loop)"
    sl = back_branches(sins)
    if len(sl) != 2:
        return f"{clksw}: {len(sl)} backward branches (expected the loop inside the sample loop)"
    inner, outer = sorted(sl, key=lambda x: x[1] - x[0])
    if not (outer[0] <= inner[0] and inner[1] <= outer[1]):
        return f"{clksw}: the loop {inner} is not inside the sample loop {outer}"
    klo, khi = kl[0]
    ilo, ihi = inner
    print(f"[info] {clk}: loop body at byte {klo} ({klo % 64} mod 64), {khi - klo} bytes")
    print(f"[info] {clksw}: loop body at byte {ilo} ({ilo % 64} mod 64), {ihi - ilo} bytes; "
          f"sample loop at byte {outer[0]}, {outer[1] - outer[0]} bytes")
    if kcode[klo:khi] != scode[ilo:ihi]:
        n = min(khi - klo, ihi - ilo)
        d = next((i for i in range(n) if kcode[klo + i] != scode[ilo + i]), n)
        return f"loop body differs (lengths {khi - klo} / {ihi - ilo} bytes, first difference at body byte {d})"

    reads = [(k, x) for k, x in enumerate(sins) if x[1] in READS]
    if [x[1] for _, x in reads] != list(READS):
        return f"clock reads are not one s_memtime then one s_memrealtime: {[x[1] for _, x in reads]}"
    body = [k for k, x in enumerate(sins) if outer[0] <= x[0] < outer[1]]
    stores = [k for k in body if sins[k][1].startswith("global_store")]
    if len(stores) != 1 or sins[stores[0]][1] != "global_store_dwordx4":
        return f"the sample loop has {len(stores)} stores (expected one global_store_dwordx4)"
    st = stores[0]
    km, kr = reads[0][0], reads[1][0]
    if not (body[0] <= km < kr) or sins[st][0] >= ilo:
        return "the clock reads or the store are not in the sample loop before the inner loop"
    if not km < kr < st:
        return f"clock reads after the store (reads at byte {sins[km][0]}, {sins[kr][0]}, the store at {sins[st][0]})"
    waits = [k for k in range(kr + 1, st) if sins[k][1] == "s_waitcnt" and "lgkmcnt(0)" in " ".join(sins[k][2])]
    if not waits:
        return "no s_waitcnt lgkmcnt(0) between the reads and the store"

    # the data: v[a:a+3] from m lo, m hi, r lo, r hi
    vaddr, vdata, saddr = sins[st][2][:3]
    md, rd = sgpr_pair(sins[km][2][0]), sgpr_pair(sins[kr][2][0])
    m = re.fullmatch(r"v\[(\d+):(\d+)\]", vdata)
    if not (md and rd and m and int(m.group(2)) - int(m.group(1)) == 3):
        return f"store data {vdata} / read destinations not 64-bit pairs"
    for j, src in enumerate(md + rd):
        v = f"v{int(m.group(1)) + j}"
        w = last_write(sins, st, v)
        if w is None or w < kr or sins[w][1] != "v_mov_b32_e32" or sins[w][2][1] != src:
            return f"store data {v} is not v_mov from {src} after the reads"
    # the address: v_mov vaddr, sA; sA = (i << 4) + base; i the outer counter
    w = last_write(sins, st, vaddr)
    if w is None or w < body[0] or sins[w][1] != "v_mov_b32_e32":
        return f"the store address {vaddr} is not written by v_mov in the sample loop"
    sa = sins[w][2][1]
    a = last_write(sins, w, sa)
    if a is None or sins[a][1] != "s_add_u32" or sins[a][2][1] != sa:
        return f"the address SGPR {sa} is not (16 i) + base"
    s = last_write(sins, a, sa)
    if s is None or s < body[0] or sins[s][1] != "s_lshl_b32" or sins[s][2][2] != "4":
        return f"the address SGPR {sa} is not built from s_lshl_b32 by 4"
    idx = sins[s][2][1]
    tail = [x for x in sins if ihi <= x[0] < outer[1]]
    if not (len(tail) >= 3 and tail[-3][1] == "s_add_u32" and tail[-3][2] == [idx, idx, "1"]
            and tail[-2][1] == "s_cmp_lg_u32" and tail[-2][2][0] == idx):
        return f"{idx} (the address's index) is not the sample loop's counter"
    print(f"[info] {clksw}: s_memtime at byte {sins[km][0]}, s_memrealtime at {sins[kr][0]}, the store at "
          f"{sins[st][0]} ({vaddr} = ({idx} << 4) + {sins[a][2][2]})")
    return None


def reads_after_store(out, clksw):
    blob, code_off, code = load(clksw)
    ins = disasm(code)
    k = next(i for i, x in enumerate(ins) if x[1] == "s_memtime")
    if ins[k + 1][1] != "s_memrealtime" or ins[k + 2][1] != "s_waitcnt":
        sys.exit("clksw_static: the reads are not s_memtime, s_memrealtime, s_waitcnt")
    st = next(i for i in range(k, len(ins)) if ins[i][1].startswith("global_store"))
    lo, mid, hi = ins[k][0], ins[k + 3][0], ins[st][0] + ins[st][3]
    c = bytearray(code)
    c[lo:hi] = code[mid:hi] + code[lo:mid]     # the three instructions moved after the store
    b = bytearray(blob)
    b[code_off:code_off + len(c)] = c
    open(out, "wb").write(bytes(b))
    print(f"[info] {out}: {clksw} with code bytes {lo}..{mid} (the reads and their wait) moved after the store")


def main():
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "--reads-after-store":
        reads_after_store(a[1], a[2])
        return 0
    expect_refusal = len(a) == 3 and a[0] == "--expect-refusal"
    if expect_refusal:
        a = a[1:]
    if len(a) != 2:
        sys.exit(__doc__)
    why = check(*a)
    if expect_refusal:
        if why:
            print(f"[ok] control: clksw static check refused {a[1]} ({why})")
            return 0
        print(f"[ERROR] control: clksw static check accepted {a[1]}")
        return 1
    if why:
        print(f"[ERROR] clksw static check: {why}")
        return 1
    print(f"[ok] clksw static check: {a[1]}'s loop is {a[0]}'s byte for byte, both reads before each "
          f"sample's store, its address from the sample index")
    return 0


if __name__ == "__main__":
    sys.exit(main())
