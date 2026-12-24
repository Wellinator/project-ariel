#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S6: the round trip of smuclk_test --sampler's SMC1 mode-3 file
(research/bc250-power-telemetry-reading/amendment-3.md B3), on the PC.

    smc1_roundtrip.py DIR     DIR holds smc1_selftest's files and expect.json

Each file is read back with smuclk_judge.read_smc1() and every field smc1_selftest wrote is
compared: the header (mode 3, file, n_reads, csw_bytes, gap_us, the window word's two ends and
bit 16), the CSW1 part as clksw_judge.parse_rep() reads it (A, B, t_sub, t0, t1, t_fence, the
polls and waves counts, N; no DataError), every record (ta, tb, file, v, ret, pad) and its
window (tb <= t0: window 1). Then the controls, each made from a good file and each of which must
be refused with InputError: the file truncated by one byte, csw_bytes off by 8, a reserved bit
of the window word set, the no-reads bit on a freq file, an end code of 5, a record's file id
changed.

Mode 4 (smuclk_test --load, amendment-7.md G8): each file read back the same way and compared
field by field (the header: file, n_reads, csw_bytes, P, the window end and bit 16; the load part:
groups, iters, t_sub, t_f, c0, c1, the 16 brackets, the 4096 records; every read; "load_error"
None). Its controls, made from load-freq.bin: each layout defect refused with InputError (the file
truncated by one byte, csw_bytes off by 64, the load part's magic, groups 4095, 15 brackets, P
2001, an end code of 1, a window-2 end in bits 8-15, the no-reads bit on a freq file, the last
read's file id) and each data defect read with "load_error" set (a record's magic, workgroup, iters,
pad dword 13, m1 = m0, r1 = r0, c1 = c0, a bracket's r_e zero).
Exit 0 all matched and every control refused; 1 otherwise.
"""
import json
import os
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import smuclk_judge as j     # noqa: E402


def check(d, e):
    """The mismatches between read_smc1's dict d and smc1_selftest's expectation e."""
    bad = []

    def eq(what, got, want):
        if got != want:
            bad.append(f"{what}: {got!r}, written {want!r}")

    eq("mode", d["mode"], 3)
    eq("file", d["file"], e["file_id"])
    eq("n_reads", d["n"], e["n"])
    eq("csw_bytes", d["csw_bytes"], e["csw_bytes"])
    eq("gap_us", d["gap_us"], e["gap_us"])
    eq("window 1 end", d["end1"], e["end1"])
    eq("window 2 end", d["end2"], e["end2"])
    eq("no-reads bit", d["no_reads"], e["no_reads"])
    eq("CSW1 DataError", d["csw_error"], None)
    c = d["csw"] or {}
    for k in ("A", "B", "t_sub", "t0", "t1", "t_fence", "N"):
        eq(f"CSW1 {k}", c.get(k), e[k])
    eq("CSW1 polls", len(c.get("polls", [])), e["npolls"])
    eq("CSW1 waves", len(c.get("w", [])), e["waves"])
    eq("records", [list(r) for r in d["recs"]], e["recs"])
    eq("windows", d["win"], [1] * e["n1"] + [2] * e["n2"])
    return bad


def check_load(d, e):
    """The mismatches between read_smc1's mode-4 dict d and smc1_selftest's expectation e."""
    bad = []

    def eq(what, got, want):
        if got != want:
            bad.append(f"{what}: {str(got)[:80]}, written {str(want)[:80]}")

    eq("mode", d["mode"], 4)
    eq("file", d["file"], e["file_id"])
    eq("n_reads", d["n"], e["n"])
    eq("csw_bytes", d["csw_bytes"], e["csw_bytes"])
    eq("P", d["P"], e["P"])
    eq("window end", d["end"], e["end"])
    eq("no-reads bit", d["no_reads"], e["no_reads"])
    for k in ("groups", "iters", "t_sub", "t_f", "c0", "c1"):
        eq(k, d[k], e[k])
    eq("brackets", [list(x) for x in d["brackets"]], e["brackets"])
    eq("load records", [list(x) for x in d["load_recs"]], e["load_recs"])
    eq("reads", [list(r) for r in d["recs"]], e["recs"])
    eq("load_error", d["load_error"], None)
    return bad


def data_seen(path, want_file, mutate, what):
    """A data defect: the file still reads (smuclk_test writes it, exit 3), with load_error set."""
    with open(path, "rb") as f:
        b = bytearray(f.read())
    mutate(b)
    with tempfile.TemporaryDirectory() as t:
        p = os.path.join(t, "ctl.bin")
        with open(p, "wb") as f:
            f.write(b)
        try:
            d = j.read_smc1(p, want_file)
        except j.InputError as ex:
            print(f"FAIL: read_smc1 refused {what} as a layout error: {ex}")
            return False
    if d["load_error"] is None:
        print(f"FAIL: read_smc1 did not see {what}")
        return False
    print(f"control: read_smc1 sees {what}: load_error '{d['load_error']}'")
    return True


def refused(path, want_file, mutate, what):
    with open(path, "rb") as f:
        b = bytearray(f.read())
    mutate(b)
    with tempfile.TemporaryDirectory() as t:
        p = os.path.join(t, "ctl.bin")
        with open(p, "wb") as f:
            f.write(b)
        try:
            j.read_smc1(p, want_file)
        except j.InputError as ex:
            print(f"control: read_smc1 refuses {what}: {str(ex).split(': ', 1)[1]}")
            return True
    print(f"FAIL: read_smc1 accepted {what}")
    return False


def poke(off, fmt, f):
    def m(b):
        (v,) = struct.unpack_from(fmt, b, off)
        struct.pack_into(fmt, b, off, f(v))
    return m


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 1
    d = argv[1]
    with open(os.path.join(d, "expect.json")) as f:
        exp = json.load(f)
    ok = True
    for e in exp:
        p = os.path.join(d, e["name"] + ".bin")
        if os.path.getsize(p) != e["len"]:
            print(f"FAIL {e['name']}: {os.path.getsize(p)} bytes, written {e['len']}")
            ok = False
            continue
        try:
            r = j.read_smc1(p, e["file"])
        except (j.InputError, OSError) as ex:
            print(f"FAIL {e['name']}: refused: {ex}")
            ok = False
            continue
        if e.get("mode", 3) == 4:
            bad = check_load(r, e)
            if bad:
                print(f"FAIL {e['name']}: " + "; ".join(bad))
                ok = False
            else:
                print(f"ok: SMC1 mode 4 '{e['name']}': {e['len']} bytes, file {e['file']}, P {e['P']}, {e['n']} reads, "
                      f"window end {e['end']}{', no-reads bit' if e['no_reads'] else ''}, load part {e['csw_bytes']} "
                      f"bytes (16 brackets, {e['groups']} records): every field as written")
            continue
        bad = check(r, e)
        if bad:
            print(f"FAIL {e['name']}: " + "; ".join(bad))
            ok = False
        else:
            print(f"ok: SMC1 mode 3 '{e['name']}' ({r['case']}): {e['len']} bytes, file {e['file']}, "
                  f"{e['n']} reads ({e['n1']} + {e['n2']}), window ends {e['end1']} / {e['end2']}"
                  f"{', no-reads bit' if e['no_reads'] else ''}, gap {e['gap_us']} us, CSW1 {e['csw_bytes']} "
                  f"bytes parsed by clksw_judge: every field as written")
    s = os.path.join(d, "steady.bin")
    w = os.path.join(d, "switch.bin")
    ok &= refused(s, "freq", lambda b: b.pop(), "a file truncated by one byte")
    ok &= refused(s, "freq", poke(20, "<I", lambda v: v + 8), "csw_bytes off by 8 (the length unchanged)")
    ok &= refused(s, "freq", poke(28, "<I", lambda v: v | 1 << 20), "a reserved bit (20) of the window word")
    ok &= refused(s, "freq", poke(28, "<I", lambda v: v | 1 << 16), "the no-reads bit on a freq file")
    ok &= refused(w, "query", poke(28, "<I", lambda v: (v & ~0xFF) | 5), "an end code of 5")
    ok &= refused(w, "query", poke(os.path.getsize(w) - 16, "<I", lambda v: 0), "the last record's file id changed")
    # mode 4: offsets in the file (header 32; the load part's head 48 at 32, brackets at 80, records at 592)
    lf = os.path.join(d, "load-freq.bin")
    br0, rec0 = 32 + 48, 32 + 48 + 16 * 32
    ok &= refused(lf, "freq", lambda b: b.pop(), "a mode-4 file truncated by one byte")
    ok &= refused(lf, "freq", poke(20, "<I", lambda v: v + 64), "mode 4 csw_bytes off by 64")
    ok &= refused(lf, "freq", poke(32, "<I", lambda v: v ^ 1), "the load part's magic changed")
    ok &= refused(lf, "freq", poke(36, "<I", lambda v: 4095), "the load part's groups 4095")
    ok &= refused(lf, "freq", poke(44, "<I", lambda v: 15), "the load part's 15 brackets")
    ok &= refused(lf, "freq", poke(24, "<I", lambda v: 2001), "P 2001 MHz")
    ok &= refused(lf, "freq", poke(28, "<I", lambda v: (v & ~0xFF) | 1), "a mode-4 end code of 1 (past: no time end)")
    ok &= refused(lf, "freq", poke(28, "<I", lambda v: v | 3 << 8), "a window-2 end in mode 4")
    ok &= refused(lf, "freq", poke(28, "<I", lambda v: v | 1 << 16), "the no-reads bit on a mode-4 freq file")
    ok &= refused(lf, "freq", poke(os.path.getsize(lf) - 16, "<I", lambda v: 1), "a mode-4 read's file id changed")
    ok &= data_seen(lf, "freq", poke(rec0 + 64 * 9, "<I", lambda v: 0), "record 9's magic zeroed")
    ok &= data_seen(lf, "freq", poke(rec0 + 64 * 7 + 4, "<I", lambda v: v + 1), "record 7's workgroup changed")
    ok &= data_seen(lf, "freq", poke(rec0 + 64 * 100 + 8, "<I", lambda v: 1), "record 100's iters 1")
    ok &= data_seen(lf, "freq", poke(rec0 + 64 * 4095 + 52, "<I", lambda v: 1), "record 4095's pad dword 13 set")
    ok &= data_seen(lf, "freq", lambda b: struct.pack_into("<Q", b, rec0 + 32, struct.unpack_from("<Q", b, rec0 + 16)[0]),
                    "record 0's m1 = m0")
    ok &= data_seen(lf, "freq", lambda b: struct.pack_into("<Q", b, rec0 + 64 * 4095 + 40,
                                                           struct.unpack_from("<Q", b, rec0 + 64 * 4095 + 24)[0]),
                    "record 4095's r1 = r0")
    ok &= data_seen(lf, "freq", lambda b: struct.pack_into("<Q", b, 72, struct.unpack_from("<Q", b, 64)[0]), "c1 = c0")
    ok &= data_seen(lf, "freq", poke(br0 + 3 * 32 + 8, "<Q", lambda v: 0), "bracket 3's r_e zero")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
