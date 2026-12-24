#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S3b: the clocked ALU kernel's loop is the calibration's loop (no GPU).

    alu_clock_static.py PLAIN.asb CLOCK.asb                    the check (exit 0 = identity holds)
    alu_clock_static.py --expect-refusal PLAIN.asb CLOCK.asb   control: exit 0 only if refused
    alu_clock_static.py --flip-body OUT.asb CLOCK.asb          writes the control's copy: one byte of
                                                               the loop body changed

research/bc250-power-clock-under-load.md, "Tests offline": alu.comp built with -DARIEL_CLOCK
(tests/perf/aco/alu_aco_clock) must run the loop of the default build (aco/alu_aco) byte for
byte, with its two clock reads outside it. In each blob the code is disassembled by llvm-mc
(gfx1013, wave64) from the entry to the first s_endpgm and the loop is found from its only
backward branch (as alu_static.py does): the body runs from the branch target to the end of
the branch. Checked:

  1. the two bodies are equal byte for byte (the same length, the same instructions);
  2. the clocked blob has exactly two s_memtime and two s_memrealtime, none inside its body:
     one s_memtime followed by one s_memrealtime before the body's first instruction, and one
     s_memtime followed by one s_memrealtime after its back branch;
  3. the plain blob has none (it is the calibration kernel);
  4. both blobs have the same VGPR count and the same RSRC1 FLOAT_MODE and WGP_MODE (the
     occupancy and the arithmetic of the calibration);
  5. (power S7, research/bc250-power-characterization.md 5.1, K-b) in both blobs the loop is not
     unrolled: unroll_bad() below, judged before 1, so its control's reason is its own.

Printed, not judged: each body's offset and its offset mod 64 (the instruction-cache line split;
the research file says why the variant's time is measured on its own).
"""
import re
import struct
import subprocess
import sys


def disasm(code):
    hexs = " ".join(f"0x{b:02x}" for b in code)
    p = subprocess.run(["llvm-mc", "--disassemble", "--show-encoding", "-triple=amdgcn-amd-amdhsa",
                        "-mcpu=gfx1013", "-mattr=+wavefrontsize64"], input=hexs, capture_output=True, text=True)
    if p.returncode or "invalid" in p.stderr:
        sys.exit(f"alu_clock_static: llvm-mc failed: {p.stderr[:300]}")
    out, off = [], 0
    for line in p.stdout.splitlines():
        m = re.match(r"\s+(\S+)(.*?)\s*;\s*encoding: \[(.*)\]", line)
        if not m:
            continue
        size = len(m.group(3).split(","))
        out.append((off, m.group(1), m.group(2).strip(), size))
        off += size
    return out


def load(path):
    blob = open(path, "rb").read()
    f = struct.unpack_from("<24I", blob, 0)
    magic, version, code_off, code_bytes, vgprs, rsrc1 = f[0], f[1], f[8], f[9], f[11], f[21]
    if magic != 0x31425341 or version != 2:
        sys.exit(f"{path}: not a v2 .asb")
    return blob, code_off, blob[code_off:code_off + code_bytes], vgprs, rsrc1


def loop_of(path, code):
    ins = disasm(code)
    end = next(i for i, x in enumerate(ins) if x[1] == "s_endpgm")
    ins = ins[:end + 1]
    loops = []
    for off, m, ops, size in ins:
        if m.startswith(("s_branch", "s_cbranch")):
            imm = int(ops.split()[-1], 0)
            simm = imm - 0x10000 if imm >= 0x8000 else imm
            if simm < 0:
                loops.append((off + size + 4 * simm, off + size))
    if len(loops) != 1:
        return ins, None, f"{path}: {len(loops)} backward branches (expected 1 loop)"
    return ins, loops[0], None


# The 32-byte block's dword 2 (iters) arrives in user SGPR s2: the block is the 8 dwords in s0..s7
# (aco/*_clock.json "user", arg 8 is the third; pm_sample.c / alu_test.c interface_ok() refuse any
# other mapping).
ITERS_SGPR = "s2"
BRANCHES = ("s_branch", "s_cbranch", "s_setpc", "s_swappc", "s_call")
NO_DEST = ("s_cmp", "s_bitcmp", "s_waitcnt", "s_nop", "s_endpgm", "s_barrier", "s_sleep",
           "s_dcache", "s_icache", "s_inst_prefetch", "s_setprio", "s_clause") + BRANCHES


def sgprs_of(tok):
    """The SGPR numbers an operand names: s9 -> {9}, s[4:5] -> {4, 5}, anything else -> {}."""
    m = re.fullmatch(r"s(\d+)", tok) or re.fullmatch(r"s\[(\d+):(\d+)\]", tok)
    if not m:
        return set()
    lo = int(m.group(1))
    return set(range(lo, int(m.group(m.lastindex)) + 1))


def writes(x, reg):
    """Whether instruction x writes SGPR reg (an int): the destination of a SALU or SMEM
    instruction (its first operand), or a VALU instruction's SGPR destination (its first operand;
    the carry-out of a VOP3b *_co_* its second)."""
    _, m, ops, _ = x
    toks = [t.strip() for t in ops.split(",")] if ops else []
    if not toks or m.startswith(NO_DEST):
        return False
    if m.startswith("s_"):
        return reg in sgprs_of(toks[0])
    if m.startswith("v_"):
        return reg in sgprs_of(toks[0]) or ("_co_" in m and len(toks) > 1 and reg in sgprs_of(toks[1]))
    return False


def unroll_bad(ins, loop, iters=ITERS_SGPR):
    """None when the loop is one loop of `iters` rounds, not unrolled, else the reason
    (research/bc250-power-characterization.md 5.1: K-b's V(i) is linear in i only then). With the
    loop's only backward branch already found (loop_of), checked:
      - the body holds no other branch (one fixed stream: no data-dependent or early exit);
      - the back branch is an s_cbranch_scc0 / scc1 whose SCC comes from the instruction just
        before it, an s_cmp_* of a counter SGPR c with iters;
      - iters is written nowhere before the back branch;
      - c is written exactly once in the body, by s_add_u32 / s_add_i32 c, c, 1 (or c, 1, c), or
        s_addk_i32 c, 1: stepped by 1;
      - the last write of c before the body is s_mov_b32 c, 0 (the count starts at 0)."""
    lo, hi = loop
    it = int(iters[1:])
    body = [x for x in ins if lo <= x[0] < hi]
    back = body[-1]
    inner = [f"{m} at byte {o}" for o, m, _, _ in body[:-1] if m.startswith(BRANCHES)]
    if inner:
        return f"a branch inside the loop body besides its back branch: {inner}"
    if back[1] not in ("s_cbranch_scc0", "s_cbranch_scc1"):
        return f"the back branch is {back[1]}, not an s_cbranch_scc0 / scc1"
    if len(body) < 2 or not body[-2][1].startswith("s_cmp_"):
        return f"the instruction before the back branch is not an s_cmp_* ({body[-2][1] if len(body) > 1 else 'none'})"
    cmp_ = body[-2]
    toks = [t.strip() for t in cmp_[2].split(",")]
    if iters not in toks or len(toks) != 2:
        return f"the loop's compare `{cmp_[1]} {cmp_[2]}` is not against iters ({iters})"
    ctok = toks[1] if toks[0] == iters else toks[0]
    if not re.fullmatch(r"s\d+", ctok):
        return f"the loop's compare `{cmp_[1]} {cmp_[2]}`: the counter {ctok} is not an SGPR"
    c = int(ctok[1:])
    wi = [f"{m} at byte {o}" for o, m, ops, sz in ins if o < back[0] and writes((o, m, ops, sz), it)]
    if wi:
        return f"iters ({iters}) written before the back branch: {wi}"
    cw = [x for x in body if writes(x, c)]
    if len(cw) != 1:
        return f"the counter {ctok} written {len(cw)} times in the body: {[f'{m} {ops}' for _, m, ops, _ in cw]}"
    _, m, ops, _ = cw[0]
    t = [u.strip() for u in ops.split(",")]
    step = None
    if m in ("s_add_u32", "s_add_i32") and len(t) == 3 and t[0] == ctok and ctok in t[1:]:
        step = t[2] if t[1] == ctok else t[1]
    elif m == "s_addk_i32" and len(t) == 2 and t[0] == ctok:
        step = t[1]
    if step is None:
        return f"the counter {ctok} is not stepped by an add: `{m} {ops}`"
    try:
        stepv = int(step, 0)
    except ValueError:
        return f"the counter {ctok} stepped by {step}, not by 1"
    if stepv != 1:
        return f"the counter {ctok} stepped by {stepv}, not by 1"
    before = [x for x in ins if x[0] < lo and writes(x, c)]
    if not before or before[-1][1] != "s_mov_b32" or             [u.strip() for u in before[-1][2].split(",")] != [ctok, "0"]:
        last = f"{before[-1][1]} {before[-1][2]}" if before else "none"
        return f"the counter {ctok} is not set to 0 before the loop (last write: {last})"
    return None


def unroll_info(path, ins, loop):
    lo, hi = loop
    body = [x for x in ins if lo <= x[0] < hi]
    cmp_ = body[-2]
    print(f"[info] {path}: one loop of iters rounds, not unrolled: `{cmp_[1]} {cmp_[2]}` then "
          f"`{body[-1][1]}` back to byte {lo}, {len(body)} instructions per round")


def check(plain, clock):
    """None if the identity holds, else the reason."""
    _, _, pcode, pv, pr = load(plain)
    _, _, ccode, cv, cr = load(clock)
    pins, ploop, why = loop_of(plain, pcode)
    if why:
        return why
    cins, cloop, why = loop_of(clock, ccode)
    if why:
        return why
    for path, ins, loop in ((plain, pins, ploop), (clock, cins, cloop)):
        why = unroll_bad(ins, loop)
        if why:
            return f"{path}: loop unrolled or not counted by iters: {why}"
        unroll_info(path, ins, loop)
    plo, phi = ploop
    clo, chi = cloop
    print(f"[info] {plain}: loop body at byte {plo} ({plo % 64} mod 64), {phi - plo} bytes "
          f"({(phi - plo) // 4} dwords)")
    print(f"[info] {clock}: loop body at byte {clo} ({clo % 64} mod 64), {chi - clo} bytes "
          f"({(chi - clo) // 4} dwords)")
    if pcode[plo:phi] != ccode[clo:chi]:
        n = min(phi - plo, chi - clo)
        d = next((i for i in range(n) if pcode[plo + i] != ccode[clo + i]), n)
        return (f"loop body differs (lengths {phi - plo} / {chi - clo} bytes, first difference at body byte {d})")
    if any(m in ("s_memtime", "s_memrealtime") for _, m, _, _ in pins):
        return f"{plain} reads a clock (it should be the calibration kernel)"
    reads = [(off, m) for off, m, _, _ in cins if m in ("s_memtime", "s_memrealtime")]
    inside = [r for r in reads if clo <= r[0] < chi]
    before = [m for off, m in reads if off < clo]
    after = [m for off, m in reads if off >= chi]
    if inside:
        return f"clock read inside the loop body: {inside}"
    if before != ["s_memtime", "s_memrealtime"] or after != ["s_memtime", "s_memrealtime"]:
        return f"clock reads not one s_memtime + s_memrealtime pair on each side: before {before}, after {after}"
    if pv != cv:
        return f"VGPRs differ ({pv} / {cv})"
    if (pr >> 12) & 0xFF != (cr >> 12) & 0xFF or (pr >> 29) & 1 != (cr >> 29) & 1:
        return f"RSRC1 FLOAT_MODE / WGP_MODE differ (0x{pr:08x} / 0x{cr:08x})"
    for off, m in reads:
        print(f"[info] {clock}: {m} at byte {off} ({'before' if off < clo else 'after'} the loop)")
    print(f"[info] both: {pv} VGPRs, FLOAT_MODE 0x{(pr >> 12) & 0xFF:02x}, WGP_MODE {(pr >> 29) & 1}")
    return None


def flip(out, clock):
    blob, code_off, code, _, _ = load(clock)
    ins, loop, why = loop_of(clock, code)
    if why:
        sys.exit(why)
    lo, hi = loop
    # the destination register byte of the body's first v_mad_f32 (VOP3: byte 0 is VDST), its low
    # bit flipped: still a valid instruction, one register changed
    off = next(o for o, m, _, _ in ins if lo <= o < hi and m == "v_mad_f32")
    b = bytearray(blob)
    b[code_off + off] ^= 1
    open(out, "wb").write(bytes(b))
    print(f"[info] {out}: {clock} with code byte {off} (loop body byte {off - lo}) flipped")


def main():
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "--flip-body":
        flip(a[1], a[2])
        return 0
    expect_refusal = len(a) == 3 and a[0] == "--expect-refusal"
    if expect_refusal:
        a = a[1:]
    if len(a) != 2:
        sys.exit(__doc__)
    why = check(*a)
    if expect_refusal:
        if why:
            print(f"[ok] control: loop identity refused {a[1]} ({why})")
            return 0
        print(f"[ERROR] control: loop identity accepted {a[1]}")
        return 1
    if why:
        print(f"[ERROR] loop identity: {why}")
        return 1
    print(f"[ok] loop identity: {a[1]}'s loop body is {a[0]}'s byte for byte, its clock reads outside it, "
          f"the loop not unrolled")
    return 0


if __name__ == "__main__":
    sys.exit(main())
