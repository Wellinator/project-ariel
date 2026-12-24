# SPDX-License-Identifier: MIT
"""
Project Ariel - power track, S7: the word test of pc_sample (research/bc250-power-characterization.md
5.1, pc_sample's row: "a word test against the cited sequence in make check").

    python3 -I pc_words_test.py ./pc_sample

pc_sample --check-only --dump prints the three IBs it submits (begin, sample 0 on fixed fake
addresses, end), padded as submitted. This test writes the expected words itself, from the sources
(every register address and value below is written out here again, not taken from pc_regs.h), and
compares them register by register: each expected packet is one item (a SET_UCONFIG_REG of one
register, an EVENT_WRITE, a COPY_DATA, the padding), and every dword of every item must match.

Sources of the expected sequence (research/bc250-perfcounters-gfx1013.md sections 2-4):
  radeonsi's GFX10 sequence: mesa 26.2.6 src/gallium/drivers/radeonsi/si_perfcounter.c
    si_pc_query_resume() :229-272, si_pc_query_suspend() :274-310, si_pc_emit_instance() :69-94,
    si_pc_emit_select() :105-131, si_pc_emit_start() :133-145, si_pc_emit_stop() :149-177,
    si_pc_emit_read() :179-206; and the departures pc_regs.h's header names, each with its reason
    (SQ_PERFCOUNTER_CTRL alone as RADV on GFX10, radv_perfcounter.c :18-35; RESET_FILTER_CAM on the
    selects as RADV :535 and on CP_PERFMON_CNTL; COPY_DATA with WR_CONFIRM as RADV :550-589; no STOP
    event and no wait in a sample; DISABLE_AND_RESET at the end, the design's section 11)
  packets: mesa src/amd/common/sid.h (PKT3 header, SET_UCONFIG_REG 0x79, EVENT_WRITE 0x46,
    COPY_DATA 0x40 and its fields, RESET_FILTER_CAM header bit 2), ac_cmdbuf.h :298-345
  registers: mesa amdgfxregs.h (registers/gfx10.json) and linux gc_10_1_0_offset.h / _sh_mask.h
  events: linux navi10_enum.h
  padding: sdk/include/ariel/pm4.h ariel_pm4_pad() (mesa radv_amdgpu_cs.c: one NOP to a multiple of 8)

Controls (each must be seen as a difference, or the test fails), on the real dump:
  the sample's CP_PERFMON_CNTL value 0x401 -> 0x400; the begin IB's SQ_PERFCOUNTER0_SELECT written to
  0x36704; the RESET_FILTER_CAM bit cleared on GRBM_PERFCOUNTER1_SELECT; the sample's last
  GRBM_GFX_INDEX write turned into a NOP; two COPY_DATA source registers swapped; one padding NOP's
  count changed; the end IB with one dword fewer; the begin IB with one dword more; the dump's reader
  given the dump re-rendered with an ib line one word short of its count, or without the end IB.
Also: the PCS1 file --check-only --out writes (header and descriptors) read back field by field;
a lint of pc_sample.c and pc_regs.h for the calls section 11 forbids, with a control.

Exit: 0 every check passed, 1 a check failed, 2 the program could not be run or its dump read.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

# ---- packets (mesa sid.h) ----
def pkt3(op, count, cam=False):
    return (3 << 30) | ((count & 0x3FFF) << 16) | ((op & 0xFF) << 8) | (4 if cam else 0)

UCONFIG = 0x30000                           # CIK_UCONFIG_REG_OFFSET

def ucfg(name, reg, value, cam):
    return ("SET_UCONFIG_REG %s (0x%05x) = 0x%08x%s" % (name, reg, value, " [RESET_FILTER_CAM]" if cam else ""),
            [pkt3(0x79, 1, cam), (reg - UCONFIG) >> 2, value])

def event(name, ev):
    return ("EVENT_WRITE %s (0x%02x)" % (name, ev), [pkt3(0x46, 0), ev])      # EVENT_INDEX 0

def copy(name, src_sel, src_dw, dst):
    # COPY_DATA: SRC_SEL [3:0], DST_SEL [11:8] = 5 (memory), COUNT_SEL bit 16, WR_CONFIRM bit 20
    return ("COPY_DATA %s -> 0x%x" % (name, dst),
            [pkt3(0x40, 4), src_sel | (5 << 8) | (1 << 16) | (1 << 20), src_dw, 0, dst & 0xFFFFFFFF, dst >> 32])

def pad(items, n_pad=8):
    n = sum(len(w) for _, w in items)
    rem = n % n_pad
    if rem:
        fill = n_pad - rem
        items.append(("padding", [pkt3(0x10, 0x3FFF)] if fill == 1 else [pkt3(0x10, fill - 2)] + [0] * (fill - 1)))
    return items

# ---- registers (byte addresses; gc_10_1_0_offset.h dword offset + 0xA000, x 4) ----
GRBM_GFX_INDEX = 0x30800                    # mmGRBM_GFX_INDEX 0x2200 (BASE_IDX 0)
CP_PERFMON_CNTL = 0x36020                   # mm 0x3808
SQ_PERFCOUNTER_CTRL = 0x36780               # mm 0x39e0
RLC_PERFMON_CLK_CNTL = 0x37390              # mm 0x3ce4
GRBM_SEL = [0x36100, 0x36104]               # mm 0x3840, 0x3841
GRBM_LO = [0x34100, 0x3410C]                # mm 0x3040, 0x3043
SQ_SEL = [0x36700 + 4 * i for i in range(16)]       # mm 0x39c0 + i
SQ_LO = [0x34700 + 8 * i for i in range(16)]        # mm 0x31c0 + 2i
GL2C_SEL = [0x36E00, 0x36E08, 0x36E10, 0x36E14]     # mm 0x3b80, 0x3b82, 0x3b84, 0x3b85
GL2C_SEL1 = [0x36E04, 0x36E0C]                      # mm 0x3b81, 0x3b83
GL2C_LO = [0x34E00 + 8 * i for i in range(4)]       # mm 0x3380 + 2i
# ---- values ----
BCAST = (1 << 31) | (1 << 30) | (1 << 29)   # SE_BROADCAST_WRITES, INSTANCE_BROADCAST_WRITES, SA_BROADCAST_WRITES
def gfx_index(se, inst):                    # si_pc_emit_instance(se, instance) on GFX10
    return (1 << 29) | (se << 16) | inst
DISABLE_AND_RESET, START_COUNTING, SAMPLE_ENABLE = 0, 1, 1 << 10
SQC_BANK_MASK_15 = 15 << 12
GRBM_EV = [0x0, 0x2]                        # COUNT, GUI_ACTIVE
SQ_EV = [0x3, 0x4, 0x40, 0x3C, 0x3D, 0x3B, 0x44, 0x38]  # BUSY_CYCLES WAVES VALU SALU SMEM LDS TEX EXP
GL2C_EV = [0x2, 0x3, 0x22, 0x23]            # BUSY REQ HIT MISS
PERFCOUNTER_START, PERFCOUNTER_SAMPLE = 0x17, 0x1B
COPY_PERF, COPY_TIMESTAMP = 4, 9


def expected_begin(all_blocks, clk):
    it = [ucfg("CP_PERFMON_CNTL", CP_PERFMON_CNTL, DISABLE_AND_RESET, True)]
    if all_blocks:
        it.append(ucfg("SQ_PERFCOUNTER_CTRL", SQ_PERFCOUNTER_CTRL, 0x7F, False))
    if clk:
        it.append(ucfg("RLC_PERFMON_CLK_CNTL", RLC_PERFMON_CLK_CNTL, 1, False))
    it.append(ucfg("GRBM_GFX_INDEX", GRBM_GFX_INDEX, BCAST, False))
    for i in range(2):
        it.append(ucfg("GRBM_PERFCOUNTER%d_SELECT" % i, GRBM_SEL[i], GRBM_EV[i], True))
    if all_blocks:
        for i in range(8):
            it.append(ucfg("SQ_PERFCOUNTER%d_SELECT" % i, SQ_SEL[i], SQ_EV[i] | SQC_BANK_MASK_15, True))
        for i in range(4):
            it.append(ucfg("GL2C_PERFCOUNTER%d_SELECT" % i, GL2C_SEL[i], GL2C_EV[i], True))
        for i in range(2):
            it.append(ucfg("GL2C_PERFCOUNTER%d_SELECT1" % i, GL2C_SEL1[i], 0, True))
    it.append(event("PERFCOUNTER_START", PERFCOUNTER_START))
    it.append(ucfg("CP_PERFMON_CNTL", CP_PERFMON_CNTL, START_COUNTING, True))
    return pad(it)


def expected_sample(all_blocks, n_se, n_gl2c, ts, dst):
    it = [copy("timestamp cp_s", COPY_TIMESTAMP, 0, ts),
          event("PERFCOUNTER_SAMPLE", PERFCOUNTER_SAMPLE),
          ucfg("CP_PERFMON_CNTL", CP_PERFMON_CNTL, START_COUNTING | SAMPLE_ENABLE, True),
          ucfg("GRBM_GFX_INDEX", GRBM_GFX_INDEX, gfx_index(0, 0), False)]
    for i in range(2):
        it.append(copy("GRBM_PERFCOUNTER%d" % i, COPY_PERF, GRBM_LO[i] >> 2, dst))
        dst += 8
    if all_blocks:
        for se in range(n_se):
            it.append(ucfg("GRBM_GFX_INDEX", GRBM_GFX_INDEX, gfx_index(se, 0), False))
            for i in range(8):
                it.append(copy("SQ_PERFCOUNTER%d SE%d" % (i, se), COPY_PERF, SQ_LO[i] >> 2, dst))
                dst += 8
        for inst in range(n_gl2c):
            it.append(ucfg("GRBM_GFX_INDEX", GRBM_GFX_INDEX, gfx_index(0, inst), False))
            for i in range(4):
                it.append(copy("GL2C_PERFCOUNTER%d instance %d" % (i, inst), COPY_PERF, GL2C_LO[i] >> 2, dst))
                dst += 8
    it.append(ucfg("GRBM_GFX_INDEX", GRBM_GFX_INDEX, BCAST, False))
    it.append(copy("timestamp cp_e", COPY_TIMESTAMP, 0, ts + 8))
    return pad(it)


def expected_end():
    return pad([ucfg("CP_PERFMON_CNTL", CP_PERFMON_CNTL, DISABLE_AND_RESET, True),
                ucfg("RLC_PERFMON_CLK_CNTL", RLC_PERFMON_CLK_CNTL, 0, False),
                ucfg("GRBM_GFX_INDEX", GRBM_GFX_INDEX, BCAST, False)])


def compare(name, got, items):
    """None if got is exactly the items' words, else the first difference named by its item."""
    i = 0
    for k, (what, words) in enumerate(items):
        for j, w in enumerate(words):
            if i >= len(got):
                return "%s: ends at dword %d, inside item %d (%s)" % (name, i, k, what)
            if got[i] != w:
                return "%s: dword %d (item %d, %s, word %d): 0x%08x, expected 0x%08x" % (name, i, k, what, j, got[i], w)
            i += 1
    if i != len(got):
        return "%s: %d dwords, expected %d" % (name, len(got), i)
    return None


def run_dump(prog, args):
    r = subprocess.run([prog, "--check-only", "--dump"] + args, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("%s %s: exit %d: %s%s" % (prog, " ".join(args), r.returncode, r.stdout, r.stderr))
    return parse_dump(r.stdout)


def parse_dump(text):
    """The dump's 'ib NAME COUNT WORD...' and 'res TS DST' lines; RuntimeError when malformed."""
    ibs, res = {}, None
    for line in text.splitlines():
        f = line.split()
        if f and f[0] == "ib":
            words = [int(x, 16) for x in f[3:]]
            if len(words) != int(f[2]):
                raise RuntimeError("ib %s: %d words, the line says %s" % (f[1], len(words), f[2]))
            ibs[f[1]] = words
        elif f and f[0] == "res":
            res = (int(f[1], 16), int(f[2], 16))
    if set(ibs) != {"begin", "sample", "end"} or res is None:
        raise RuntimeError("the dump lacks an IB or the res line: %r" % text)
    return ibs, res


fails = 0

def check(ok, msg):
    global fails
    print(("ok    " if ok else "FAIL  ") + msg)
    if not ok:
        fails += 1


def strip_c_comments(src):
    src = re.sub(r"/\*.*?\*/", " ", src, flags=re.S)
    src = re.sub(r"//[^\n]*", " ", src)
    return re.sub(r'"(?:\\.|[^"\\])*"', '""', src)


# The calls section 11 forbids in the sampler's code (comments and strings removed first).
FORBIDDEN = [r"stable_pstate",r"STABLE_PSTATE", r"\bamdgpu_cs_ctx_create", r"AMDGPU_HW_IP_COMPUTE",
             r"\bod_write(_pair)?\s*\(", r"\bO_WRONLY\b", r"\bO_RDWR\b", r"\bSET_SH_REG\b",
             r"ariel_cmd_set_sh_regs", r"\bsmu", r"pp_od_clk", r"\bariel_ring_"]

def lint(text):
    return [p for p in FORBIDDEN if re.search(p, text)]


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    prog = sys.argv[1]
    cases = [
        ("--once (run 0a), 2 SEs, 16 GL2C", ["--once", "--se", "2", "--gl2c", "16"], False, True, 2, 16),
        ("all blocks, 2 SEs, 16 GL2C", ["--period-ms", "10", "--samples", "1", "--se", "2", "--gl2c", "16"], True, True, 2, 16),
        ("all blocks, --noclk, 1 SE, 4 GL2C", ["--noclk", "--period-ms", "100", "--samples", "1", "--se", "1", "--gl2c", "4"],
         True, False, 1, 4),
        ("all blocks, 4 SEs, 1 GL2C", ["--period-ms", "10", "--seconds", "1", "--se", "4", "--gl2c", "1"], True, True, 4, 1),
    ]
    dumps = {}
    for name, args, all_blocks, clk, se, gl2c in cases:
        try:
            ibs, (ts, dst) = run_dump(prog, args)
        except (OSError, RuntimeError, ValueError) as e:
            print("FAIL  %s: %s" % (name, e))
            return 2
        check(dst == ts + 16, "%s: the values follow the two timestamps (res 0x%x, 0x%x)" % (name, ts, dst))
        exp = {"begin": expected_begin(all_blocks, clk), "sample": expected_sample(all_blocks, se, gl2c, ts, dst),
               "end": expected_end()}
        for ib in ("begin", "sample", "end"):
            d = compare(ib, ibs[ib], exp[ib])
            check(d is None, "%s: the %s IB, %d dwords in %d items, every word as the cited sequence%s"
                  % (name, ib, len(ibs[ib]), len(exp[ib]), "" if d is None else ": " + d))
        dumps[name] = (ibs, exp)

    # ---- controls: each defect must be seen ----
    ibs, exp = dumps["all blocks, 2 SEs, 16 GL2C"]

    def find(words, w0, w1):
        for i in range(len(words) - 1):
            if words[i] == w0 and words[i + 1] == w1:
                return i
        raise RuntimeError("control: packet not found")

    def control(desc, ib, mutate):
        w = list(ibs[ib])
        mutate(w)
        d = compare(ib, w, exp[ib])
        check(d is not None, "control: %s is seen (%s)" % (desc, d))

    s_cntl = find(ibs["sample"], pkt3(0x79, 1, True), (CP_PERFMON_CNTL - UCONFIG) >> 2)
    control("the sample's CP_PERFMON_CNTL 0x401 -> 0x400", "sample", lambda w: w.__setitem__(s_cntl + 2, 0x400))
    b_sq0 = find(ibs["begin"], pkt3(0x79, 1, True), (SQ_SEL[0] - UCONFIG) >> 2)
    control("SQ_PERFCOUNTER0_SELECT written to 0x36704", "begin", lambda w: w.__setitem__(b_sq0 + 1, (0x36704 - UCONFIG) >> 2))
    b_g1 = find(ibs["begin"], pkt3(0x79, 1, True), (GRBM_SEL[1] - UCONFIG) >> 2)
    control("RESET_FILTER_CAM cleared on GRBM_PERFCOUNTER1_SELECT", "begin", lambda w: w.__setitem__(b_g1, pkt3(0x79, 1)))
    s_last = max(i for i in range(len(ibs["sample"]) - 2) if ibs["sample"][i] == pkt3(0x79, 1)
                 and ibs["sample"][i + 1] == (GRBM_GFX_INDEX - UCONFIG) >> 2)
    control("the sample's last GRBM_GFX_INDEX write turned into a NOP", "sample",
            lambda w: w.__setitem__(slice(s_last, s_last + 3), [pkt3(0x10, 1), 0, 0]))
    c0 = find(ibs["sample"], pkt3(0x40, 4), COPY_PERF | (5 << 8) | (1 << 16) | (1 << 20))   # GRBM 0's copy
    def swap(w):
        w[c0 + 2], w[c0 + 8] = w[c0 + 8], w[c0 + 2]
    control("two COPY_DATA source registers swapped (GRBM 0 and 1)", "sample", swap)
    e_pad = [i for i, x in enumerate(ibs["end"]) if (x >> 8) & 0xFF == 0x10 and x >> 30 == 3]
    if e_pad:
        control("the end IB's padding NOP count changed", "end",
                lambda w: w.__setitem__(e_pad[0], (w[e_pad[0]] & ~(0x3FFF << 16)) | (((w[e_pad[0]] >> 16) + 1 & 0x3FFF) << 16)))
    else:
        check(False, "control: the end IB has no padding NOP to change")
    control("the end IB one dword short", "end", lambda w: w.pop())
    control("the begin IB one dword long", "begin", lambda w: w.append(0))
    # the dump's reader (S7's mutation run, char_mutate.py): the real dump re-rendered, then broken
    text = "".join("ib %s %d %s\n" % (n, len(ibs[n]), " ".join("%08x" % x for x in ibs[n]))
                   for n in ("begin", "sample", "end")) + "res 1000 1010\n"
    ok_parse = parse_dump(text)[0] == ibs
    check(ok_parse, "the dump re-rendered reads back as the same three IBs")
    for desc, bad in (("an ib line one word short of its count", text.replace(" %08x\nib sample" % ibs["begin"][-1],
                                                                              "\nib sample")),
                      ("the end IB missing", "".join(l + "\n" for l in text.splitlines() if not l.startswith("ib end")))):
        try:
            parse_dump(bad)
            check(False, "control: the dump with %s is refused (accepted)" % desc)
        except RuntimeError as e:
            check(True, "control: the dump with %s is refused (%s)" % (desc, str(e)[:60]))

    # ---- the PCS1 header and descriptors --check-only --out writes ----
    with tempfile.TemporaryDirectory() as t:
        out = os.path.join(t, "h.pcs")
        r = subprocess.run([prog, "--check-only", "--period-ms", "10", "--samples", "5", "--se", "2", "--gl2c", "3",
                            "--out", out], capture_output=True, text=True)
        V = 2 + 8 * 2 + 4 * 3
        if r.returncode != 0 or not os.path.exists(out):
            check(False, "pc_sample --check-only --out: exit %d %s%s" % (r.returncode, r.stdout, r.stderr))
        else:
            b = open(out, "rb").read()
            check(len(b) == 96 + 16 * V, "PCS1 --check-only: %d bytes = 96 + 16 x %d descriptors" % (len(b), V))
            h = struct.unpack_from("<12I5QQ", b, 0)
            want = (0x31534350, 1, 3, 10000, 2, 3, V, 0, 0, 40 + 8 * V, 0, 0)
            check(h[:12] == want, "PCS1 header: magic 'PCS1', version 1, flags 3 (all, clk), period 10000 us, 2 SEs, "
                  "3 GL2C, V %d, 0 samples, khz 0, sample_bytes %d, 0 late, stop 0 (got %r)" % (V, 40 + 8 * V, h[:12]))
            check(b[:4] == b"PCS1", "PCS1 magic bytes")
            desc = [struct.unpack_from("<4I", b, 96 + 16 * i) for i in range(V)]
            wd = [(0, GRBM_EV[i], gfx_index(0, 0), GRBM_LO[i]) for i in range(2)]
            wd += [(1, SQ_EV[i], gfx_index(se, 0), SQ_LO[i]) for se in range(2) for i in range(8)]
            wd += [(2, GL2C_EV[i], gfx_index(0, n), GL2C_LO[i]) for n in range(3) for i in range(4)]
            check(desc == wd, "PCS1 descriptors: block, select, GRBM_GFX_INDEX and _LO register of each of the %d values, "
                  "in the sample IB's copy order" % V)

    # ---- the lint: nothing section 11 forbids in the sampler's code ----
    here = os.path.dirname(os.path.abspath(prog))
    for f in ("pc_sample.c", "pc_regs.h"):
        txt = strip_c_comments(open(os.path.join(here, f), encoding="utf-8").read())
        hits = lint(txt)
        check(not hits, "%s: none of the forbidden calls (profiling lock, a second context or queue, a sysfs / SMU "
              "write, SET_SH_REG, the SDK ring) %s" % (f, hits if hits else ""))
    ctl = strip_c_comments(open(os.path.join(here, "pc_sample.c"), encoding="utf-8").read()) + \
        "\nint x(void) { return amdgpu_cs_ctx_stable_pstate(c, 0, 0, 0); }\n"
    check(bool(lint(ctl)), "control: the lint sees an inserted amdgpu_cs_ctx_stable_pstate() call")

    print("%s: %d check(s) failed" % ("FAIL" if fails else "ok", fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
