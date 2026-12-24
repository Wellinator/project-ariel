#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S7: the clocked LDS and memory loads are what K-b and the matrix
need (no GPU).

    clock_kernel_static.py lds|mem BLOB                         the check (exit 0 = every rule holds)
    clock_kernel_static.py --expect-refusal WHY lds|mem BLOB    control: exit 0 only if refused, with
                                                                WHY (a regex) among the reasons
    clock_kernel_static.py --patch KIND OUT BLOB                writes a control's copy of BLOB (any
                                                                of the three clocked kernels)

research/bc250-power-characterization.md 5.1 (the parts `lds_aco_clock.asb`, `mem_aco_clock.asb`)
and 8.1 (K-b): lds.comp -DARIEL_CLOCK (tests/perf/aco/lds_aco_clock) and mem.comp
(tests/perf/aco/mem_aco_clock), both in S3b's interface (alu.comp -DARIEL_CLOCK). The code is
disassembled by llvm-mc (gfx1013, wave64) to the first s_endpgm and its loop found from its only
backward branch, as alu_clock_static.py does (its functions are used). Checked, every reason listed:

  1. the four clock reads sit outside the loop: exactly two s_memtime and two s_memrealtime, one
     s_memtime then one s_memrealtime before the body's first instruction, the same pair after its
     back branch, none inside;
  2. the loop is not unrolled (alu_clock_static.unroll_bad(): no other branch in the body, the back
     branch on an s_cmp_* of a counter with iters (s2), the counter stepped by 1, set to 0 before);
  3. lds: the body has at least one ds_write* and one ds_read*, no global_ / buffer_ / flat_
     access, and no VALU FMA (a v_fma*, v_fmac*, v_mad*, v_mac* on f16 / f32 / f64, packed, mix or
     legacy forms included; the integer v_mad_u32_u24 and the like are not FMA); the header's LDS
     bytes are not 0;
     mem: the body has exactly one vector load and one vector store, each a dword (global_ or
     buffer_ load_dword / store_dword), and no ds_ instruction.

Printed, not judged: per round the VALU, SALU, LDS and vector-memory instructions (K-b's V(i) counts
the VALU ones), the VALU FMA count for mem, VGPRs, LDS bytes, WGP_MODE.

Controls (`--patch KIND`; tests/perf/Makefile check, each must be refused for its own reason):
  reads-in-loop   the back branch retargeted to the first s_memtime: the reads inside the loop
  step-2          the counter's add immediate 1 -> 2 (SOP2 ssrc byte, inline constant 129 -> 130)
  cmp-other       the loop compare's iters operand s2 -> s1 (SOPC ssrc byte 2 -> 1)
  second-back     the first 4-byte instruction after the loop replaced by a copy of the back branch
                  aimed at the loop's start: two backward branches
  branch-in-body  a 4-byte VALU instruction in the body replaced by a copy of the back branch aimed
                  forward at the loop's end: a branch inside the body
The FMA rule's control is alu_aco_clock.asb judged as lds (its loop is the FMA loop); the kind
rules' controls are each kernel judged as the other.
Encodings (LLVM AMDGPU, SIInstrFormats / SOPInstructions.td): SOPP's simm16 is bits 15:0, a branch
target is the next instruction + 4 * simm16; SOP2 / SOPC ssrc0 bits 7:0, ssrc1 bits 15:8; an SGPR
operand n is encoded as n, the inline integer constant k (1..64) as 128 + k.
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import alu_clock_static as acs  # noqa: E402

CLOCKS = ("s_memtime", "s_memrealtime")
FMA = re.compile(r"v_(pk_)?(fma|fmac|mad|mac)(ak|mk)?(_legacy|_mix|_mixlo|_mixhi)?_f(16|32|64)(_|$)")
VMEM = ("global_", "buffer_", "flat_")


def classes(body):
    n = {"VALU": 0, "SALU": 0, "LDS": 0, "VMEM": 0, "SMEM": 0}
    for _, m, _, _ in body:
        if m.startswith("v_"):
            n["VALU"] += 1
        elif m.startswith("ds_"):
            n["LDS"] += 1
        elif m.startswith(VMEM):
            n["VMEM"] += 1
        elif m.startswith(("s_load", "s_buffer_load", "s_memtime", "s_memrealtime")):
            n["SMEM"] += 1
        elif m.startswith("s_"):
            n["SALU"] += 1
    return n


def check(kind, path):
    """The list of reasons (empty: every rule holds)."""
    blob, _, code, vgprs, rsrc1 = acs.load(path)
    lds_bytes = struct.unpack_from("<24I", blob, 0)[14]
    ins, loop, why = acs.loop_of(path, code)
    if why:
        return [why]
    lo, hi = loop
    body = [x for x in ins if lo <= x[0] < hi]
    bad = []
    reads = [(o, m) for o, m, _, _ in ins if m in CLOCKS]
    inside = [r for r in reads if lo <= r[0] < hi]
    before = [m for o, m in reads if o < lo]
    after = [m for o, m in reads if o >= hi]
    if inside:
        bad.append(f"clock read inside the loop: {inside}")
    elif before != list(CLOCKS) or after != list(CLOCKS):
        bad.append(f"clock reads not one s_memtime + s_memrealtime pair on each side: before {before}, after {after}")
    why = acs.unroll_bad(ins, loop)
    if why:
        bad.append(f"loop unrolled or not counted by iters: {why}")
    fma = [m for _, m, _, _ in body if FMA.match(m)]
    vmem = [m for _, m, _, _ in body if m.startswith(VMEM)]
    ds = [m for _, m, _, _ in body if m.startswith("ds_")]
    if kind == "lds":
        if fma:
            bad.append(f"VALU FMA in the loop: {len(fma)} ({sorted(set(fma))})")
        if not any(m.startswith("ds_write") for m in ds) or not any(m.startswith("ds_read") for m in ds):
            bad.append(f"the loop lacks an LDS write or read: {ds}")
        if vmem:
            bad.append(f"vector memory in the LDS loop: {vmem}")
        if not lds_bytes:
            bad.append("the header allocates no LDS")
    else:
        loads = [m for m in vmem if "load" in m]
        stores = [m for m in vmem if "store" in m]
        if loads not in (["global_load_dword"], ["buffer_load_dword"]) or \
                stores not in (["global_store_dword"], ["buffer_store_dword"]) or len(vmem) != 2:
            bad.append(f"the loop's vector memory is not one dword load and one dword store: {vmem}")
        if ds:
            bad.append(f"LDS in the memory loop: {ds}")
    if not bad:
        acs.unroll_info(path, ins, loop)
        for o, m in reads:
            print(f"[info] {path}: {m} at byte {o} ({'before' if o < lo else 'after'} the loop)")
        n = classes(body)
        print(f"[info] {path}: per round {n['VALU']} VALU, {n['SALU']} SALU (the compare and back branch "
              f"included), {n['LDS']} LDS {sorted(set(ds))}, {n['VMEM']} vector memory {vmem}; "
              f"VALU FMA {len(fma)}")
        print(f"[info] {path}: {vgprs} VGPRs, LDS {lds_bytes} bytes, WGP_MODE {(rsrc1 >> 29) & 1}")
    return bad


def sopp_retarget(word, at, target):
    simm = (target - (at + 4)) // 4
    assert (target - (at + 4)) % 4 == 0 and -0x8000 <= simm < 0x8000
    return (word & 0xFFFF0000) | (simm & 0xFFFF)


def patch(kind, out, path):
    blob, code_off, code, _, _ = acs.load(path)
    ins, loop, why = acs.loop_of(path, code)
    if why:
        sys.exit(why)
    lo, hi = loop
    body = [x for x in ins if lo <= x[0] < hi]
    b = bytearray(blob)
    back = body[-1]
    bword = struct.unpack_from("<I", code, back[0])[0]

    def put(off, word):
        struct.pack_into("<I", b, code_off + off, word)

    def setbyte(off, idx, old, new):
        assert b[code_off + off + idx] == old, (off, idx, b[code_off + off + idx], old)
        b[code_off + off + idx] = new

    if kind == "reads-in-loop":
        first = next(o for o, m, _, _ in ins if m == "s_memtime" and o < lo)
        put(back[0], sopp_retarget(bword, back[0], first))
        what = f"the back branch at byte {back[0]} aimed at the s_memtime at byte {first}"
    elif kind == "step-2":
        cmp_ = [t.strip() for t in body[-2][2].split(",")]
        c = cmp_[1] if cmp_[0] == acs.ITERS_SGPR else cmp_[0]
        o, m, ops, _ = next(x for x in body if x[1] in ("s_add_u32", "s_add_i32") and
                            [t.strip() for t in x[2].split(",")][0] == c)
        t = [u.strip() for u in ops.split(",")]
        setbyte(o, 1 if t[2] == "1" else 0, 129, 130)
        what = f"`{m} {ops}` at byte {o}: the immediate 1 made 2"
    elif kind == "cmp-other":
        o, m, ops, _ = body[-2]
        t = [u.strip() for u in ops.split(",")]
        setbyte(o, t.index(acs.ITERS_SGPR), 2, 1)
        what = f"`{m} {ops}` at byte {o}: {acs.ITERS_SGPR} made s1"
    elif kind == "second-back":
        o = next(x[0] for x in ins if x[0] >= hi and x[3] == 4 and x[1] != "s_endpgm")
        put(o, sopp_retarget(bword, o, lo))
        what = f"the 4-byte instruction at byte {o} made a copy of the back branch aimed at byte {lo}"
    elif kind == "branch-in-body":
        o = next(x[0] for x in body[:-2] if x[3] == 4 and x[1].startswith("v_"))
        put(o, sopp_retarget(bword, o, hi))
        what = f"the 4-byte VALU instruction at byte {o} made a copy of the back branch aimed at byte {hi}"
    else:
        sys.exit(f"clock_kernel_static: unknown patch {kind}")
    open(out, "wb").write(bytes(b))
    print(f"[info] {out}: {path} with {what}")


def main():
    a = sys.argv[1:]
    if len(a) == 4 and a[0] == "--patch":
        patch(a[1], a[2], a[3])
        return 0
    expect = None
    if len(a) == 4 and a[0] == "--expect-refusal":
        expect, a = a[1], a[2:]
    if len(a) != 2 or a[0] not in ("lds", "mem"):
        sys.exit(__doc__)
    kind, path = a
    bad = check(kind, path)
    if expect is not None:
        hit = [r for r in bad if re.search(expect, r)]
        if hit:
            print(f"[ok] control: {path} refused as {kind} ({hit[0]})")
            return 0
        print(f"[ERROR] control: {path} as {kind} not refused for '{expect}' (reasons: {bad or 'none'})")
        return 1
    if bad:
        for r in bad:
            print(f"[ERROR] {path} as {kind}: {r}")
        return 1
    print(f"[ok] {path}: the {kind} load's clock reads outside its loop, the loop not unrolled and counted "
          f"by iters, {'LDS writes and reads, no VALU FMA' if kind == 'lds' else 'one dword load and one dword store'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
