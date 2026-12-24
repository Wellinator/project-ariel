# SPDX-License-Identifier: MIT
"""
Project Ariel - power track, S7: the word test of pm_sample --load --counters and the check of the
load's destination size per kernel and grid (research/bc250-power-characterization.md 4.2.1,
branch B; 5.1, pm_sample's row).

    python3 -I pm_words_test.py ./pm_sample

1. The in-IB counter words. pm_sample --load ... --counters --check-only --se N --gl2c M --dump
   prints the load IB as load_build() records it (on fixed fake addresses, with a stand-in for the
   loaded kernel; no ring prologue, fence or padding) and the end IB. This test walks the packets
   and requires, in this order: the DMA_DATA fills (the destination and its 64 KiB guard with
   0x6A6A6A6A, the records with 0, their guard with 0x6A6A6A6A, each range covered exactly), a
   RELEASE_MEM to ts (c0), the begin span, the dispatch (SET_SH_REG runs, COMPUTE_USER_DATA_0.. =
   the 32-byte block: dst, iters 65536, seed 0x1234, a, pad 0, rec; DISPATCH_DIRECT groups x 1 x 1),
   EVENT_WRITE CS_PARTIAL_FLUSH, a RELEASE_MEM to ts + 8 (c1), the sample span, the end span, and
   nothing after. The three spans and the end IB must be, word for word, pc_words_test.py's
   expected_begin / expected_sample / expected_end (without their padding), which write the cited
   sequence out from the sources (radeonsi's GFX10 sequence and the departures pc_regs.h names) and
   not from pc_regs.h. Without --counters the same IB holds none of the counter packets (no
   SET_UCONFIG_REG, no perf-counter EVENT_WRITE, no COPY_DATA).
   Sources: the design's 4.2.1 (reset and start after c0; sample and copy after CS_PARTIAL_FLUSH
   and c1; broadcast after the per-instance copies); packets: mesa src/amd/common/sid.h (RELEASE_MEM
   0x49, DMA_DATA 0x50, SET_SH_REG 0x76, DISPATCH_DIRECT 0x15, EVENT_WRITE 0x46); the fill layout
   and its 1 MiB chunks: sdk/include/ariel/pm4.h ariel_pm4_fill(); COMPUTE_USER_DATA_0 0xB900:
   sdk/include/ariel/compute.h (mesa amdgfxregs.h R_00B900); CS_PARTIAL_FLUSH 7, EVENT_INDEX 4:
   research/bc250-perfcounters-gfx1013.md section 2 (gfx10.json VGT_EVENT_TYPE).
2. The destination size. pm_sample --check-only prints "[dst] NAME: N bytes" for each kernel and
   grid; N must be groups x the bytes one workgroup writes: alu_aco_clock and lds_aco_clock one
   dword per thread of the 64-thread workgroup (alu.comp -DARIEL_CLOCK and lds.comp -DARIEL_CLOCK,
   dst[wg * 64 + l]; alu_ref.h ALU_WG 64), mem_aco_clock MEM_SLICE = MEM_CHUNKS x 256 bytes, read
   from mem.comp's #defines and checked against the kernel's code (llvm-mc: the slice offset is
   s_lshl_b64 by log2(MEM_SLICE) of the workgroup id before the loop). The dump's fills must cover
   exactly that size plus the guard.
3. Refusals: a blob in the interface but not a known kernel (mem_aco_clock.asb with its slice shift
   15 made 14 and both CRCs recomputed: a changed footprint under the same name; alu_aco_clock.asb
   renamed mem_aco_clock); the same CRC recomputation on an unchanged copy is accepted (the control
   of the control); --groups outside 4096 / 8192; --counters with --soak; --se without --counters.
4. The safety check load_ib_check() refuses each --inject (exit 12): cc, perfcount, ucfg (with and
   without the counters), event, nobcast, endcntl.
5. --iters (K-c, the characterization's 8.1: the memory kernel at twice the bytes on one grid).
   --iters 131072 at --groups 4096: the 32-byte block's dword 2 (COMPUTE_USER_DATA_2) is 131072
   and the rest of the IB as section 1 (with and without the counters); the destination is the
   same as at 65536 for every kernel (mem.comp's loop wraps inside its slice: the footprint does
   not change with iters); --iters 65536 given is the default's IB word for word. Refused (exit 1):
   every other value (0, 1, 16384, 65535, 65537, 131071, 131073, 196608, 262144, -1, abc, 0x20000),
   --iters 131072 with --groups 8192, --iters with --soak or --pairs. --iters 32768 (amendment 3,
   the K-c' third point) at --groups 4096: dword 2 is 32768, the rest as section 1 (with and without
   the counters), the destination unchanged; its control (judged as 65536) seen; refused with
   --groups 8192.
6. The bracket IB (research/bc250-power-characterization/amendment-3.md D1, the control of K-b':
   --count-brackets). The dump's "bracket" IB must be, in this order: the DMA_DATA fills (the bracket's
   destination, 64 threads x 4 bytes and its 64 KiB guard with 0x6A6A6A6A, its 64-byte record with 0,
   the record's guard with 0x6A6A6A6A), with --count-brackets the begin span, the dispatch
   (COMPUTE_USER_DATA_0.. = bdst, iters 1, seed 0x1234, a, pad 0, brec; DISPATCH_DIRECT 1 x 1 x 1),
   EVENT_WRITE CS_PARTIAL_FLUSH, with --count-brackets the sample span into the bracket's own slot
   (bpcres, never the load's pcres) and the end span, and nothing after; the spans word for word
   pc_words_test.py's expected_begin / expected_sample / expected_end, the same sequence as the load
   IB's (no other register, event or packet). --count-brackets changes no word of the load IB or the
   end IB. Without it the bracket IB holds no counter packet. Refused: --count-brackets without
   --counters. Controls: the counted bracket judged as not counted, the plain one judged as counted,
   the begin span after the dispatch, iters 2 in the user data, the sample span judged against the
   load's slot; one per remaining check of bracket_structure() (amendment 3's mutation run: a fill's
   value and address, a begin-span word, DISPATCH_DIRECT x 2, the event after the dispatch, an
   end-span word, a NOP after the end span).
Controls on the real dumps (each must be seen as a difference): the begin span after the dispatch;
the sample's CP_PERFMON_CNTL 0x401 -> 0x400; the end span dropped; DISPATCH_DIRECT's x 4096 -> 8192;
the memory kernel's destination at the old fixed 1 MiB; one per remaining check of structure()
(a fill's value, address, size and CP_SYNC; c0's address; a begin-span word; a SET_SH_REG of
COMPUTE_PERFCOUNT_ENABLE; the event after the dispatch; a NOP after the end span: S7's mutation
run, char_mutate.py); the iters-131072 IB judged as iters 65536
and the default IB judged as 131072; the iters-131072 IB with its dword 2 set back to 65536.

Exit: 0 every check passed, 1 a check failed, 2 the program could not be run or its dump read.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pc_words_test as pw  # noqa: E402  (the expected counter words, written out from the sources)

OP_NOP, OP_DISPATCH, OP_COPY, OP_EVENT, OP_RELEASE, OP_DMA, OP_SH, OP_UCFG = 0x10, 0x15, 0x40, 0x46, 0x49, 0x50, 0x76, 0x79
SH_BASE, USER_DATA_0 = 0xB000, 0xB900
MARK, GUARD, CHUNK = 0x6A6A6A6A, 64 << 10, 1 << 20
CS_PARTIAL_FLUSH = 7 | (4 << 8)
ITERS, SEED0, ALU_A = 65536, 0x1234, 0.7182818
WG_THREADS = 64                                  # alu_ref.h ALU_WG; the 64x1x1 workgroup
GROUPS = (4096, 8192)

fails = 0


def check(ok, msg):
    global fails
    print(("ok    " if ok else "FAIL  ") + msg)
    if not ok:
        fails += 1


def run(prog, args):
    r = subprocess.run([prog] + args, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def dump(prog, args):
    rc, out = run(prog, args + ["--check-only", "--dump"])
    if rc != 0:
        raise RuntimeError("%s: exit %d: %s" % (" ".join(args), rc, out))
    ibs, va = {}, None
    for line in out.splitlines():
        f = line.split()
        if f and f[0] == "ib":
            w = [int(x, 16) for x in f[3:]]
            if len(w) != int(f[2]):
                raise RuntimeError("ib %s: %d words, the line says %s" % (f[1], len(w), f[2]))
            ibs[f[1]] = w
        elif f and f[0] == "va":
            va = {f[i]: int(f[i + 1], 0) for i in range(1, len(f) - 1, 2)}
    if "load" not in ibs or va is None:
        raise RuntimeError("the dump lacks the load IB or the va line: %r" % out)
    return ibs, va


def packets(w):
    """(offset, opcode, words) of every type-3 packet; ValueError on anything else."""
    out, i = [], 0
    while i < len(w):
        h = w[i]
        if h >> 30 != 3:
            raise ValueError("dword %d: not type 3" % i)
        n = 1 if h == pw.pkt3(OP_NOP, 0x3FFF) else 2 + ((h >> 16) & 0x3FFF)
        out.append((i, (h >> 8) & 0xFF, w[i:i + n]))
        i += n
    return out


def unpadded(items):
    return [it for it in items if it[0] != "padding"]


def flat(items):
    return [x for _, ws in items for x in ws]


def structure(w, va, groups, dst_bytes, counters, se=0, gl2c=0, iters=ITERS):
    """None if the load IB is as section 1 says, else the first difference."""
    try:
        P = packets(w)
    except ValueError as e:
        return str(e)
    i = 0
    # the fills, in order, each range covered exactly
    want = [(va["dst"], dst_bytes + GUARD, MARK), (va["rec"], va["rec_bytes"], 0),
            (va["rec"] + va["rec_bytes"], GUARD, MARK)]
    for base, size, val in want:
        at, left = base, size
        while left:
            if i >= len(P) or P[i][1] != OP_DMA:
                return "fill of 0x%x: a DMA_DATA expected at packet %d (%d bytes left)" % (base, i, left)
            b = P[i][2]
            n = min(left, CHUNK)
            last = left == n
            if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:
                return "fill of 0x%x: packet %d writes 0x%08x to 0x%x, %d bytes, CP_SYNC %d (expected 0x%08x to 0x%x, " \
                       "%d bytes, CP_SYNC %d)" % (base, i, b[2], b[4] | (b[5] << 32), b[6] & 0x3FFFFFF, b[1] >> 31,
                                                 val, at, n, last)
            at, left, i = at + n, left - n, i + 1

    def release(name, addr):
        nonlocal i
        if i >= len(P) or P[i][1] != OP_RELEASE or P[i][2][3] | (P[i][2][4] << 32) != addr:
            return "%s: a RELEASE_MEM to 0x%x expected at packet %d" % (name, addr, i)
        i += 1
        return None

    def span(name, items):
        nonlocal i
        exp = flat(unpadded(items))
        got = []
        while i < len(P) and len(got) < len(exp):
            got += P[i][2]
            i += 1
        d = pw.compare(name, got, unpadded(items))
        return d

    d = release("c0", va["ts"])
    if d:
        return d
    if counters:
        d = span("the begin span", pw.expected_begin(True, True))
        if d:
            return d
    sh = []
    while i < len(P) and P[i][1] == OP_SH:
        sh.append(P[i][2])
        i += 1
    regs = {}
    for b in sh:
        for k, v in enumerate(b[2:]):
            regs[SH_BASE + ((b[1] & 0xFFFF) << 2) + 4 * k] = v
    user = [regs.get(USER_DATA_0 + 4 * k) for k in range(8)]
    a_bits = struct.unpack("<I", struct.pack("<f", ALU_A))[0]
    want_user = [va["dst"] & 0xFFFFFFFF, va["dst"] >> 32, iters, SEED0, a_bits, 0, va["rec"] & 0xFFFFFFFF,
                 va["rec"] >> 32]
    if user != want_user:
        return "COMPUTE_USER_DATA_0..7 %s, expected %s" % (user, want_user)
    if 0xB82C in regs:
        return "COMPUTE_PERFCOUNT_ENABLE written"
    if i >= len(P) or P[i][1] != OP_DISPATCH or P[i][2][1:4] != [groups, 1, 1]:
        return "DISPATCH_DIRECT %d x 1 x 1 expected at packet %d (%s)" % (groups, i, P[i][2][1:4] if i < len(P) else "end")
    i += 1
    if i >= len(P) or P[i][2] != [pw.pkt3(OP_EVENT, 0), CS_PARTIAL_FLUSH]:
        return "EVENT_WRITE CS_PARTIAL_FLUSH expected at packet %d" % i
    i += 1
    d = release("c1", va["ts"] + 8)
    if d:
        return d
    if counters:
        d = span("the sample span", pw.expected_sample(True, se, gl2c, va["pcres"], va["pcres"] + 16)) or \
            span("the end span", pw.expected_end())
        if d:
            return d
    if i != len(P):
        return "%d packets after the last expected one (first opcode 0x%02x)" % (len(P) - i, P[i][1])
    return None


BR_DST = WG_THREADS * 4                         # pm_sample.c BR_DST_BYTES (ALU_WG * 4)
REC_BYTES = 64                                  # pm_sample.c CLK_REC_BYTES


def bracket_structure(w, va, counted, se=0, gl2c=0):
    """None if the bracket IB is as section 6 says, else the first difference."""
    try:
        P = packets(w)
    except ValueError as e:
        return str(e)
    i = 0
    for base, size, val in ((va["bdst"], BR_DST + GUARD, MARK), (va["brec"], REC_BYTES, 0),
                            (va["brec"] + REC_BYTES, GUARD, MARK)):
        at, left = base, size
        while left:
            if i >= len(P) or P[i][1] != OP_DMA:
                return "fill of 0x%x: a DMA_DATA expected at packet %d (%d bytes left)" % (base, i, left)
            b = P[i][2]
            n = min(left, CHUNK)
            last = left == n
            if b[2] != val or b[4] | (b[5] << 32) != at or (b[6] & 0x3FFFFFF) != n or bool(b[1] >> 31) != last:
                return "fill of 0x%x: packet %d not 0x%08x over %d bytes" % (base, i, val, n)
            at, left, i = at + n, left - n, i + 1

    def span(name, items):
        nonlocal i
        exp = flat(unpadded(items))
        got = []
        while i < len(P) and len(got) < len(exp):
            got += P[i][2]
            i += 1
        return pw.compare(name, got, unpadded(items))

    if counted:
        d = span("the bracket's begin span", pw.expected_begin(True, True))
        if d:
            return d
    regs = {}
    while i < len(P) and P[i][1] == OP_SH:
        b = P[i][2]
        for k, v in enumerate(b[2:]):
            regs[SH_BASE + ((b[1] & 0xFFFF) << 2) + 4 * k] = v
        i += 1
    user = [regs.get(USER_DATA_0 + 4 * k) for k in range(8)]
    a_bits = struct.unpack("<I", struct.pack("<f", ALU_A))[0]
    want_user = [va["bdst"] & 0xFFFFFFFF, va["bdst"] >> 32, 1, SEED0, a_bits, 0, va["brec"] & 0xFFFFFFFF,
                 va["brec"] >> 32]
    if user != want_user:
        return "the bracket's COMPUTE_USER_DATA_0..7 %s, expected %s" % (user, want_user)
    if 0xB82C in regs:
        return "COMPUTE_PERFCOUNT_ENABLE written"
    if i >= len(P) or P[i][1] != OP_DISPATCH or P[i][2][1:4] != [1, 1, 1]:
        return "DISPATCH_DIRECT 1 x 1 x 1 expected at packet %d" % i
    i += 1
    if i >= len(P) or P[i][2] != [pw.pkt3(OP_EVENT, 0), CS_PARTIAL_FLUSH]:
        return "EVENT_WRITE CS_PARTIAL_FLUSH expected at packet %d" % i
    i += 1
    if counted:
        d = span("the bracket's sample span", pw.expected_sample(True, se, gl2c, va["bpcres"], va["bpcres"] + 16)) or \
            span("the bracket's end span", pw.expected_end())
        if d:
            return d
    if i != len(P):
        return "%d packets after the last expected one (first opcode 0x%02x)" % (len(P) - i, P[i][1])
    return None


def mem_slice():
    """MEM_SLICE from mem.comp's #defines, and the shift of the slice offset in mem_aco_clock.asb's code."""
    src = open(os.path.join(HERE, "mem.comp"), encoding="utf-8").read()
    chunks = int(re.search(r"#define MEM_CHUNKS (\d+)u", src).group(1))
    if not re.search(r"#define MEM_SLICE\s+\(MEM_CHUNKS \* 256u\)", src):
        raise RuntimeError("mem.comp: MEM_SLICE is not MEM_CHUNKS * 256u")
    import alu_clock_static as acs
    _, _, code, _, _ = acs.load(os.path.join(HERE, "mem_aco_clock.asb"))
    ins = acs.disasm(code)
    first_mem = next(o for o, m, _, _ in ins if m == "s_memtime")
    sh = [int(ops.split(",")[-1]) for o, m, ops, _ in ins if m == "s_lshl_b64" and o < first_mem]
    return chunks * 256, sh


def recrc(b):
    """The blob's code CRC-32 (header word 10, over its code) and header CRC-32 (bytes 0..203, at 204)."""
    f = struct.unpack_from("<24I", b, 0)
    code_off, code_bytes = f[8], f[9]
    struct.pack_into("<I", b, 40, zlib.crc32(bytes(b[code_off:code_off + code_bytes])) & 0xFFFFFFFF)
    struct.pack_into("<I", b, 204, zlib.crc32(bytes(b[:204])) & 0xFFFFFFFF)
    return b


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    prog = sys.argv[1]
    L = ["--load", "1000", "--reps", "20", "--gap-ms", "10"]

    # ---- 2. the destination size per kernel and grid ----
    try:
        slice_b, shifts = mem_slice()
    except (OSError, RuntimeError, StopIteration, AttributeError) as e:
        print("FAIL  mem.comp / mem_aco_clock.asb: %s" % e)
        return 2
    check(slice_b == 32768 and shifts == [15] and 1 << 15 == slice_b,
          "mem_aco_clock: MEM_SLICE %d bytes (mem.comp MEM_CHUNKS x 256), the code's slice offset s_lshl_b64 by %s "
          "(2^15 = 32768)" % (slice_b, shifts))
    per_wg = {"alu_aco_clock": WG_THREADS * 4, "lds_aco_clock": WG_THREADS * 4, "mem_aco_clock": slice_b}
    sizes = {}
    for k, wb in per_wg.items():
        for g in GROUPS:
            rc, out = run(prog, L + ["--blob", k + ".asb", "--groups", str(g), "--check-only"])
            m = re.search(r"\[dst\] (\S+): (\d+) bytes", out)
            got = int(m.group(2)) if m and m.group(1) == k else None
            sizes[(k, g)] = got
            check(rc == 0 and got == g * wb, "%s at %d workgroups: dst %s bytes, expected %d x %d = %d (exit %d)"
                  % (k, g, got, g, wb, g * wb, rc))
    check(sizes[("mem_aco_clock", 4096)] != 4096 * WG_THREADS * 4,
          "control: the old fixed destination (LOAD_DST_BYTES, 1 MiB) for mem_aco_clock at 4096 is seen as wrong")

    # ---- 1. the in-IB words ----
    cases = [("alu, 4096, 2 SEs, 16 GL2C", "alu_aco_clock", 4096, True, 2, 16),
             ("mem, 8192, 1 SE, 4 GL2C", "mem_aco_clock", 8192, True, 1, 4),
             ("lds, 8192, 4 SEs, 1 GL2C", "lds_aco_clock", 8192, True, 4, 1),
             ("alu, 4096, no counters", "alu_aco_clock", 4096, False, 0, 0),
             ("mem, 8192, no counters", "mem_aco_clock", 8192, False, 0, 0)]
    dumps = {}
    for name, k, g, pc, se, gl2c in cases:
        args = L + ["--blob", k + ".asb", "--groups", str(g)] + (["--counters", "--se", str(se), "--gl2c", str(gl2c)] if pc else [])
        try:
            ibs, va = dump(prog, args)
        except (OSError, RuntimeError, ValueError) as e:
            print("FAIL  %s: %s" % (name, e))
            return 2
        dst_bytes = g * per_wg[k]
        check(va["dst_bytes"] == dst_bytes and va["rec_bytes"] == g * 64,
              "%s: the dump's dst_bytes %d and rec_bytes %d" % (name, va["dst_bytes"], va["rec_bytes"]))
        d = structure(ibs["load"], va, g, dst_bytes, pc, se, gl2c)
        check(d is None, "%s: the load IB, %d dwords: fills, c0, %sdispatch %d x 1 x 1, CS_PARTIAL_FLUSH, c1%s%s"
              % (name, len(ibs["load"]), "the begin span, " if pc else "", g, ", the sample and end spans word for "
                 "word as the cited sequence" if pc else "", "" if d is None else ": " + d))
        if pc:
            d = pw.compare("end", ibs.get("end", []), unpadded(pw.expected_end()))
            check(d is None, "%s: the end IB, word for word DISABLE_AND_RESET, RLC_PERFMON_CLK_CNTL 0, broadcast%s"
                  % (name, "" if d is None else ": " + d))
        else:
            ops = {op for _, op, _ in packets(ibs["load"])}
            check(not ops & {OP_UCFG, OP_COPY} and "end" not in ibs,
                  "%s: no SET_UCONFIG_REG, no COPY_DATA, no end IB (opcodes %s)" % (name, sorted(hex(o) for o in ops)))
        dumps[name] = (ibs, va, g, dst_bytes, pc, se, gl2c)

    # ---- controls on the real dumps ----
    ibs, va, g, db, pc, se, gl2c = dumps["alu, 4096, 2 SEs, 16 GL2C"]
    w = ibs["load"]
    P = packets(w)
    bspan = len(flat(unpadded(pw.expected_begin(True, True))))
    b0 = next(o for o, op, ws in P if op == OP_UCFG)               # the begin span's first packet
    disp = next(o for o, op, ws in P if op == OP_DISPATCH)
    first_sh = next(o for o, op, ws in P if op == OP_SH)

    def control(desc, mutated, groups=g, dst=db):
        d = structure(mutated, va, groups, dst, pc, se, gl2c)
        check(d is not None, "control: %s is seen (%s)" % (desc, d))

    moved = w[:b0] + w[b0 + bspan:disp + 5] + w[b0:b0 + bspan] + w[disp + 5:]
    check(first_sh == b0 + bspan, "the dispatch's SET_SH_REG runs follow the begin span")
    control("the begin span after the dispatch", moved)
    cntl = [o for o, op, ws in P if op == OP_UCFG and ws[1] == (0x36020 - 0x30000) >> 2 and ws[2] == 0x401]
    m = list(w)
    m[cntl[0] + 2] = 0x400
    control("the sample's CP_PERFMON_CNTL 0x401 -> 0x400", m)
    control("the end span dropped", w[:-len(flat(unpadded(pw.expected_end())))])
    m = list(w)
    m[disp + 1] = 8192
    control("DISPATCH_DIRECT x 4096 -> 8192", m)
    # one control per remaining check of structure() (S7's mutation run, char_mutate.py)
    dma = next(o for o, op, ws in P if op == OP_DMA)                # the destination's first fill
    for desc, k, f in (("the first fill's value 0x6A6A6A6A -> 0x6A6A6A6B", 2, lambda x: x ^ 1),
                       ("the first fill's address + 4 KiB", 4, lambda x: x + 4096),
                       ("the first fill's size - 4 bytes", 6, lambda x: x - 4),
                       ("CP_SYNC set on the first fill (not the last of its range)", 1, lambda x: x | 1 << 31)):
        m = list(w)
        m[dma + k] = f(m[dma + k])
        control(desc, m)
    rel = next(o for o, op, ws in P if op == OP_RELEASE)            # c0
    m = list(w)
    m[rel + 3] += 8
    control("the c0 RELEASE_MEM to ts + 8", m)
    m = list(w)
    m[b0 + 2] ^= 1                                                  # CP_PERFMON_CNTL DISABLE_AND_RESET -> 1
    control("the begin span's first CP_PERFMON_CNTL value 0 -> 1", m)
    m = w[:disp] + [pw.pkt3(OP_SH, 1), (0xB82C - SH_BASE) >> 2, 1] + w[disp:]
    control("a SET_SH_REG of COMPUTE_PERFCOUNT_ENABLE before the dispatch", m)
    m = list(w)
    m[disp + 6] ^= 1                                                # CS_PARTIAL_FLUSH (7) -> 6
    control("the EVENT_WRITE after the dispatch not CS_PARTIAL_FLUSH", m)
    control("a NOP after the end span", w + [pw.pkt3(OP_NOP, 0x3FFF)])
    ibs2, va2, g2, db2, pc2, se2, gl2c2 = dumps["mem, 8192, no counters"]
    d = structure(ibs2["load"], va2, g2, 1 << 20, pc2)
    check(d is not None, "control: the memory kernel's destination at the old fixed 1 MiB is seen (%s)" % d)

    # ---- 3. refusals ----
    with tempfile.TemporaryDirectory() as t:
        mem = bytearray(open(os.path.join(HERE, "mem_aco_clock.asb"), "rb").read())
        alu = bytearray(open(os.path.join(HERE, "alu_aco_clock.asb"), "rb").read())
        same = os.path.join(t, "same.asb")
        open(same, "wb").write(recrc(bytearray(mem)))
        rc, out = run(prog, L + ["--blob", same, "--check-only"])
        check(rc == 0, "control of the control: mem_aco_clock.asb with its CRCs recomputed unchanged is accepted "
              "(exit %d)" % rc)
        import alu_clock_static as acs
        _, code_off, code, _, _ = acs.load(os.path.join(HERE, "mem_aco_clock.asb"))
        o = next(o for o, m_, ops, _ in acs.disasm(code) if m_ == "s_lshl_b64")
        assert mem[code_off + o + 1] == 128 + 15          # SOP2 ssrc1 = the inline constant 15
        mem[code_off + o + 1] = 128 + 14
        bad = os.path.join(t, "mem14.asb")
        open(bad, "wb").write(recrc(mem))
        rc, out = run(prog, L + ["--blob", bad, "--check-only"])
        check(rc == 1 and "not one of the known clocked kernels" in out,
              "control: mem_aco_clock with its slice shift 15 -> 14 (CRCs recomputed) refused, exit %d" % rc)
        rc, out = run(prog, L + ["--blob", bad, "--expect-refusal"])
        check(rc == 0, "control: --expect-refusal on it exit 0 (%d)" % rc)
        name_off = 176                                  # struct ariel_asb_header_v2: name[28] before header_crc32
        assert bytes(alu[name_off:name_off + 13]) == b"alu_aco_clock"
        alu[name_off:name_off + 13] = b"mem_aco_clock"
        ren = os.path.join(t, "renamed.asb")
        open(ren, "wb").write(recrc(alu))
        rc, out = run(prog, L + ["--blob", ren, "--check-only"])
        check(rc == 1 and "not one of the known clocked kernels" in out,
              "control: alu_aco_clock renamed mem_aco_clock (header CRC recomputed) refused, exit %d" % rc)
    for gs in ("0", "2048", "4095", "4097", "16384", "-1", "abc", "4096x"):
        rc, out = run(prog, L + ["--blob", "alu_aco_clock.asb", "--groups", gs, "--check-only"])
        check(rc == 1 and "--groups '%s'" % gs in out, "--groups %s refused, exit %d" % (gs, rc))
    refusals = [(["--soak", "2000", "--seconds", "5", "--blob", "alu_aco_clock.asb", "--counters", "--check-only"],
                 "--counters is --load's"),
                (["--pairs", "3", "--gap-ms", "1", "--groups", "8192", "--out", "/nonexistent/o.pms"],
                 "--groups is --load's and --soak's"),
                (L + ["--blob", "alu_aco_clock.asb", "--se", "2", "--gl2c", "16", "--check-only"],
                 "--se and --gl2c are --check-only --counters'"),
                (L + ["--blob", "alu_aco_clock.asb", "--counters", "--se", "2", "--check-only"], "both or neither"),
                (L + ["--blob", "alu_aco_clock.asb", "--counters", "--se", "9", "--gl2c", "1", "--check-only"], "--se '9'"),
                (L + ["--blob", "alu_aco_clock.asb", "--dump", "--out", "/nonexistent/o.pms"], "are --check-only's")]
    for args, want in refusals:
        rc, out = run(prog, args)
        check(rc == 1 and want in out, "refused (%s): exit %d" % (want, rc))

    # ---- 4. the safety check refuses each injected defect ----
    C = L + ["--blob", "alu_aco_clock.asb", "--counters", "--se", "2", "--gl2c", "16", "--check-only"]
    for inj, why in (("cc", "CONTEXT_CONTROL"), ("perfcount", "COMPUTE_PERFCOUNT_ENABLE"),
                     ("ucfg", "outside a counter span"), ("event", "not PERFCOUNTER_START"),
                     ("nobcast", "not left at broadcast"), ("endcntl", "DISABLE_AND_RESET")):
        rc, out = run(prog, C + ["--inject", inj])
        check(rc == 12 and "refused by load_ib_check()" in out and why in out,
              "control: --inject %s refused by load_ib_check() (%s), exit %d" % (inj, why, rc))
    for inj, why in (("ucfg", "outside a counter span"), ("perfcount", "COMPUTE_PERFCOUNT_ENABLE")):
        rc, out = run(prog, L + ["--blob", "mem_aco_clock.asb", "--check-only", "--inject", inj])
        check(rc == 12 and why in out, "control: without --counters, --inject %s refused (%s), exit %d" % (inj, why, rc))

    # ---- 5. --iters (K-c) ----
    I2 = 2 * ITERS
    icases = [("mem, 4096, iters 131072, no counters", "mem_aco_clock", False, 0, 0),
              ("mem, 4096, iters 131072, 1 SE, 4 GL2C", "mem_aco_clock", True, 1, 4),
              ("alu, 4096, iters 131072, no counters", "alu_aco_clock", False, 0, 0),
              ("lds, 4096, iters 131072, no counters", "lds_aco_clock", False, 0, 0)]
    idumps = {}
    for name, k, pc, se, gl2c in icases:
        args = L + ["--blob", k + ".asb", "--iters", str(I2)] + \
            (["--counters", "--se", str(se), "--gl2c", str(gl2c)] if pc else [])
        try:
            ibs, va = dump(prog, args)
        except (OSError, RuntimeError, ValueError) as e:
            print("FAIL  %s: %s" % (name, e))
            return 2
        dst_bytes = 4096 * per_wg[k]
        check(va.get("iters") == I2 and va["dst_bytes"] == dst_bytes == sizes[(k, 4096)] and va["rec_bytes"] == 4096 * 64,
              "%s: the dump's iters %s, dst_bytes %d (the same as at iters 65536: %s), rec_bytes %d"
              % (name, va.get("iters"), va["dst_bytes"], sizes[(k, 4096)], va["rec_bytes"]))
        d = structure(ibs["load"], va, 4096, dst_bytes, pc, se, gl2c, iters=I2)
        check(d is None, "%s: the load IB, %d dwords: COMPUTE_USER_DATA_2 = 131072, the rest as section 1%s"
              % (name, len(ibs["load"]), "" if d is None else ": " + d))
        idumps[name] = (ibs, va, pc, se, gl2c, dst_bytes)
    try:
        ibs_d, va_d = dump(prog, L + ["--blob", "mem_aco_clock.asb"])
        ibs_e, va_e = dump(prog, L + ["--blob", "mem_aco_clock.asb", "--iters", str(ITERS)])
    except (OSError, RuntimeError, ValueError) as e:
        print("FAIL  mem, iters default / 65536: %s" % e)
        return 2
    check(va_d.get("iters") == ITERS and ibs_d == ibs_e and va_d == va_e,
          "mem, 4096: --iters 65536 given is the default's IB word for word (iters %s)" % va_d.get("iters"))
    ibs2, va2, pc2, se2, gl2c22, db2 = idumps["mem, 4096, iters 131072, no counters"]
    d = structure(ibs2["load"], va2, 4096, db2, pc2, iters=ITERS)
    check(d is not None, "control: the iters-131072 IB judged as iters 65536 is seen (%s)" % d)
    d = structure(ibs_d["load"], va_d, 4096, db2, False, iters=I2)
    check(d is not None, "control: the default IB judged as iters 131072 is seen (%s)" % d)
    w = list(ibs2["load"])
    at = [i for i, x in enumerate(w) if x == I2]
    if len(at) == 1:
        w[at[0]] = ITERS
        d = structure(w, va2, 4096, db2, False, iters=I2)
        check(d is not None, "control: the iters-131072 IB with its one 131072 word set back to 65536 is seen (%s)" % d)
    else:
        check(False, "the iters-131072 IB holds the word 131072 %d times, expected once" % len(at))
    for v in ("0", "1", "16384", "65535", "65537", "131071", "131073", "196608", "262144", "-1", "abc", "0x20000"):
        rc, out = run(prog, L + ["--blob", "mem_aco_clock.asb", "--iters", v, "--check-only"])
        check(rc == 1 and "--iters '%s'" % v in out, "--iters %s refused, exit %d" % (v, rc))
    irefusals = [(L + ["--blob", "mem_aco_clock.asb", "--groups", "8192", "--iters", str(I2), "--check-only"],
                  "--groups 4096's only"),
                 (["--soak", "1000", "--seconds", "5", "--blob", "mem_aco_clock.asb", "--iters", str(I2), "--check-only"],
                  "--iters is --load's"),
                 (["--soak", "1000", "--seconds", "5", "--blob", "mem_aco_clock.asb", "--iters", str(ITERS), "--check-only"],
                  "--iters is --load's"),
                 (["--pairs", "3", "--gap-ms", "1", "--iters", str(I2), "--out", "/nonexistent/o.pms"], "--iters is --load's")]
    for args, want in irefusals:
        rc, out = run(prog, args)
        check(rc == 1 and want in out, "refused (%s): %s, exit %d" % (want, " ".join(args[:2] + args[-4:]), rc))

    # ---- 6. the bracket IB (amendment 3 D1: --count-brackets) ----
    for name in ("alu, 4096, 2 SEs, 16 GL2C", "mem, 8192, 1 SE, 4 GL2C", "alu, 4096, no counters"):
        ibs, va, g, db, pc, se, gl2c = dumps[name]
        d = bracket_structure(ibs.get("bracket", []), va, False)
        check(d is None, "%s: the bracket IB without --count-brackets: fills, dispatch 1 x 1 x 1 (iters 1), "
              "CS_PARTIAL_FLUSH, no counter packet%s" % (name, "" if d is None else ": " + d))
    bdumps = {}
    for name, k, g, se, gl2c in (("alu, 4096, 2 SEs, 16 GL2C", "alu_aco_clock", 4096, 2, 16),
                                 ("mem, 8192, 1 SE, 4 GL2C", "mem_aco_clock", 8192, 1, 4)):
        args = L + ["--blob", k + ".asb", "--groups", str(g), "--counters", "--se", str(se), "--gl2c", str(gl2c),
                    "--count-brackets"]
        try:
            ibs, va = dump(prog, args)
        except (OSError, RuntimeError, ValueError) as e:
            print("FAIL  %s, --count-brackets: %s" % (name, e))
            return 2
        d = bracket_structure(ibs.get("bracket", []), va, True, se, gl2c)
        check(d is None, "%s, --count-brackets: the bracket IB: fills, the begin span, dispatch 1 x 1 x 1, "
              "CS_PARTIAL_FLUSH, the sample span into bpcres and the end span, word for word as the cited "
              "sequence%s" % (name, "" if d is None else ": " + d))
        base_ibs, base_va = dumps[name][0], dumps[name][1]
        check(ibs["load"] == base_ibs["load"] and ibs["end"] == base_ibs["end"] and va["bpcres"] not in (0, va["pcres"]),
              "%s, --count-brackets: the load IB and the end IB word for word as without it; the bracket's slot "
              "0x%x not the load's 0x%x" % (name, va["bpcres"], va["pcres"]))
        bdumps[name] = (ibs, va, se, gl2c)
    ibs, va, se, gl2c = bdumps["alu, 4096, 2 SEs, 16 GL2C"]
    bw = ibs["bracket"]
    plain_bw = dumps["alu, 4096, 2 SEs, 16 GL2C"][0]["bracket"]

    def bcontrol(desc, mutated, counted=True, v=va):
        d = bracket_structure(mutated, v, counted, se, gl2c)
        check(d is not None, "control: %s is seen (%s)" % (desc, d))

    bcontrol("the counted bracket IB judged as not counted", bw, counted=False)
    bcontrol("the plain bracket IB judged as counted", plain_bw, counted=True)
    BP = packets(bw)
    bb0 = next(o for o, op, ws in BP if op == OP_UCFG)
    bdisp = next(o for o, op, ws in BP if op == OP_DISPATCH)
    bspan2 = len(flat(unpadded(pw.expected_begin(True, True))))
    bcontrol("the bracket's begin span after its dispatch", bw[:bb0] + bw[bb0 + bspan2:bdisp + 5] + bw[bb0:bb0 + bspan2]
             + bw[bdisp + 5:])
    m = list(bw)
    for o, op, ws in BP:                        # COMPUTE_USER_DATA_2, the 32-byte block's iters
        rb = SH_BASE + ((ws[1] & 0xFFFF) << 2) if op == OP_SH else None
        if rb is not None and rb <= USER_DATA_0 + 8 < rb + 4 * (len(ws) - 2):
            m[o + 2 + (USER_DATA_0 + 8 - rb) // 4] = 2
    bcontrol("the bracket's iters (COMPUTE_USER_DATA_2) 1 -> 2", m)
    bcontrol("the bracket's sample span judged against the load's slot", bw, v=dict(va, bpcres=va["pcres"]))
    # one control per remaining check of bracket_structure() (amendment 3's mutation run, char_mutate.py)
    bdma = next(o for o, op, ws in BP if op == OP_DMA)              # the bracket destination's first fill
    for desc, k, f in (("the bracket's first fill's value 0x6A6A6A6A -> 0x6A6A6A6B", 2, lambda x: x ^ 1),
                       ("the bracket's first fill's address + 4 KiB", 4, lambda x: x + 4096)):
        m = list(bw)
        m[bdma + k] = f(m[bdma + k])
        bcontrol(desc, m)
    m = list(bw)
    m[bb0 + 2] ^= 1                                                 # CP_PERFMON_CNTL DISABLE_AND_RESET -> 1
    bcontrol("the bracket's begin span's first CP_PERFMON_CNTL value 0 -> 1", m)
    m = list(bw)
    m[bdisp + 1] = 2
    bcontrol("the bracket's DISPATCH_DIRECT x 1 -> 2", m)
    m = list(bw)
    m[bdisp + 6] ^= 1                                               # CS_PARTIAL_FLUSH (7) -> 6
    bcontrol("the EVENT_WRITE after the bracket's dispatch not CS_PARTIAL_FLUSH", m)
    bend = len(flat(unpadded(pw.expected_end())))
    m = list(bw)
    m[-bend + 2] ^= 1                                               # the end span's first written value
    bcontrol("the bracket's end span's first value changed", m)
    bcontrol("a NOP after the bracket's end span", bw + [pw.pkt3(OP_NOP, 0x3FFF)])
    rc, out = run(prog, L + ["--blob", "alu_aco_clock.asb", "--count-brackets", "--check-only"])
    check(rc == 1 and "--count-brackets is --counters'" in out, "refused: --count-brackets without --counters, exit %d"
          % rc)

    # ---- 5b. --iters 32768 (amendment 3, the K-c' third point) ----
    IH = ITERS // 2
    for name, pc, se, gl2c in (("mem, 4096, iters 32768, no counters", False, 0, 0),
                               ("mem, 4096, iters 32768, 1 SE, 4 GL2C", True, 1, 4)):
        args = L + ["--blob", "mem_aco_clock.asb", "--iters", str(IH)] + \
            (["--counters", "--se", str(se), "--gl2c", str(gl2c)] if pc else [])
        try:
            ibs, va = dump(prog, args)
        except (OSError, RuntimeError, ValueError) as e:
            print("FAIL  %s: %s" % (name, e))
            return 2
        db = 4096 * per_wg["mem_aco_clock"]
        check(va.get("iters") == IH and va["dst_bytes"] == db == sizes[("mem_aco_clock", 4096)],
              "%s: iters %s, dst_bytes %d (as at 65536)" % (name, va.get("iters"), va["dst_bytes"]))
        d = structure(ibs["load"], va, 4096, db, pc, se, gl2c, iters=IH)
        check(d is None, "%s: the load IB: COMPUTE_USER_DATA_2 = 32768, the rest as section 1%s"
              % (name, "" if d is None else ": " + d))
        d = structure(ibs["load"], va, 4096, db, pc, se, gl2c, iters=ITERS)
        check(d is not None, "control: %s judged as iters 65536 is seen (%s)" % (name, d))
    rc, out = run(prog, L + ["--blob", "mem_aco_clock.asb", "--groups", "8192", "--iters", str(IH), "--check-only"])
    check(rc == 1 and "--groups 4096's only" in out, "refused: --iters 32768 with --groups 8192, exit %d" % rc)

    print("%s: %d check(s) failed" % ("FAIL" if fails else "ok", fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
