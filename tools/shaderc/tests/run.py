#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - ariel-shaderc regression suite (CPU only, inside ariel-mesa).

    python3 tests/run.py [--update]          # from tools/shaderc, after `make`

For every case in tests/cases.txt:
  ok      GLSL -> SPIR-V (glslangValidator) -> ariel_shaderc (exit 0), then
          1. reproducible: .bin and .json equal to tests/gold/ (--update rewrites gold)
          2. LLVM (disasm.py, llvm-mc gfx1013) decodes every instruction
          3. the ABI in the .json is the one the case expects (push dwords, TGID, TIDIG,
             workgroup, FLOAT_MODE), and the listing matches the case's asm patterns
          4. asb_pack.py accepts it; 5. blob_test --generic passes on the .asb
  refuse  ariel_shaderc exits 2, stderr has the case's reason, and writes no output.

A vertex shader is an NGG one unless the case says hw=legacy (and its .args has --legacy-vs):
"hw_stage": "ngg", the ngg_lds_layout user entry last, the "ngg" register object for the case's
subgroup= size (default 64), CU mode unless mode=wgp (RADV's configuration, --ngg-radv).

A case NAME may have tests/NAME.args: extra ariel_shaderc arguments, whitespace separated (the
vertex input options of Phase 3 step 5).

Controls (each check must see the defect it looks for; run before the cases):
  - a gold file with one byte changed is reported as different;
  - code with an invalid word appended fails disasm.py;
  - asb_pack.py refuses metadata with 0 VGPRs; blob_test refuses a blob with a code byte flipped;
  - the ABI check fails when the expected push count or LDS size is off;
  - every asm pattern of a case does NOT match the plain fill (tests/compute/aco/fill_aco.bin);
  - every refusal reason matches only its own case's message;
  - with --control-skip-shared-lowering, the LDS shader is stopped by the pre-ACO guard (exit 3)
    instead of crashing inside ACO.

Exit code 0 if everything passes, 1 otherwise.
"""
import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SHADERC_DIR = os.path.dirname(HERE)
GOLD = os.path.join(HERE, "gold")
OUT = os.path.join(HERE, "out")
SHADERC = os.path.join(SHADERC_DIR, "ariel_shaderc")
DISASM = os.path.join(SHADERC_DIR, "disasm.py")
PACK = os.path.join(SHADERC_DIR, "..", "asb_pack.py")
BLOB_TEST = os.path.join(SHADERC_DIR, "..", "..", "tests", "compute", "blob_test")
FILL_BIN = os.path.join(SHADERC_DIR, "..", "..", "tests", "compute", "aco", "fill_aco.bin")

fails = []


def report(ok, what):
    print(("[ok]   " if ok else "[FAIL] ") + what)
    if not ok:
        fails.append(what)
    return ok


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def parse_cases():
    cases = []
    for ln in open(os.path.join(HERE, "cases.txt"), encoding="utf-8"):
        ln = ln.strip()
        if not ln or ln.startswith("#"):
            continue
        name, rest = (s.strip() for s in ln.split("|", 1))
        kind, _, arg = rest.partition(" ")
        if kind == "ok":
            exp = {"asm": []}
            for tok in shlex.split(arg, posix=False):
                k, _, v = tok.partition("=")
                if k == "asm":
                    exp["asm"].append(v)
                else:
                    exp[k] = v
            cases.append((name, "ok", exp))
        elif kind == "refuse":
            cases.append((name, "refuse", arg.strip()))
        else:
            sys.exit(f"cases.txt: bad line {ln!r}")
    return cases


EXTS = (".comp", ".vert", ".frag")


def source(name):
    found = [name + e for e in EXTS if os.path.exists(os.path.join(HERE, name + e))]
    if len(found) != 1:
        sys.exit(f"run.py: case {name}: expected one of {[name + e for e in EXTS]}, found {found}")
    return os.path.join(HERE, found[0])


def spirv(name):
    spv = os.path.join(OUT, name + ".spv")
    src = source(name)
    p = run(["glslangValidator", "-V", "--target-env", "vulkan1.3", "-o", spv, src])
    if p.returncode:
        sys.stdout.write(p.stdout + p.stderr)
        sys.exit(f"glslangValidator failed on {os.path.basename(src)}")
    return spv


def outputs(name):
    return os.path.join(OUT, name + ".bin"), os.path.join(OUT, name + ".json")


def case_args(name):
    """tests/NAME.args: extra ariel_shaderc arguments for this case (none if absent)."""
    p = os.path.join(HERE, name + ".args")
    return open(p, encoding="utf-8").read().split() if os.path.exists(p) else []


def same_file(a, b):
    with open(a, "rb") as fa, open(b, "rb") as fb:
        return fa.read() == fb.read()


def listing(bin_path):
    p = run([sys.executable, DISASM, bin_path, "--mcpu", "gfx1013"])
    return p.returncode, p.stdout, p.stderr


def backward_branch(text):
    """s_branch / s_cbranch_* with a negative simm16 (llvm-mc prints it as 32768..65535)."""
    for m in re.finditer(r"^\s*s_c?branch\w*\s+(\d+)\s*$", text, re.M):
        if int(m.group(1)) >= 0x8000:
            return True
    return False


def first_use_reads(reg, text):
    """The first instruction that names VGPR 'reg' (alone or in a v[a:b] range) reads it: an input
    register (v1/v2 = local id y/z), not a temporary the shader writes first. The destination is
    the first operand, except for stores (global_store_*: all operands are sources)."""
    n = int(reg[1:])
    for line in text.splitlines():
        parts = line.split(None, 1)
        if len(parts) < 2:
            continue
        ops = [o.strip() for o in parts[1].split(",")]
        hits = []
        for i, o in enumerate(ops):
            m = re.fullmatch(r"v(\d+)", o) or re.fullmatch(r"v\[(\d+):(\d+)\]", o)
            if m and (int(m.group(1)) == n if m.lastindex == 1 else int(m.group(1)) <= n <= int(m.group(2))):
                hits.append(i)
        if hits:
            store = parts[0].startswith(("global_store", "buffer_store", "flat_store"))
            return store or any(i > 0 for i in hits)
    return False


def asm_match(pattern, text):
    if pattern == "backward_branch":
        return backward_branch(text)
    if pattern.startswith("input:"):
        return first_use_reads(pattern[6:], text)
    return re.search(pattern, text) is not None


def vs_prefix(meta, exp):
    """A VS's own entries come first (RADV's order, sdk/PROPOSAL-cube.md): vb_table32 at argument
    offset 0 when the case says vb=1, then vertex_offset (no argument) when bv=1. Returns (errors,
    the entries after them, the argument offset they leave free)."""
    want = []
    if exp.get("vb") == "1":
        want.append({"kind": "vb_table32", "arg": 0})
    if exp.get("bv") == "1":
        want.append({"kind": "vertex_offset"})
    if exp.get("si") == "1":    # the start instance right after the base vertex (sdk/PROPOSAL-instancing.md)
        want.append({"kind": "start_instance"})
    user = meta.get("user", [])
    errs = []
    if user[:len(want)] != want:
        errs.append(f"first user entries {user[:len(want)]}, expected {want}")
    rest = user[len(want):]
    # an NGG vertex shader (the default for a VS; hw=legacy for the legacy one) ends its table with
    # the ngg_lds_layout SGPR, which is not part of the argument block
    if is_ngg(exp):
        if rest[-1:] != [{"kind": "ngg_lds_layout"}]:
            errs.append(f"last user entry {rest[-1:]}, expected ngg_lds_layout (NGG vertex shader)")
        rest = rest[:-1]
    if any(e.get("kind") in ("vb_table32", "vertex_offset", "start_instance", "ngg_lds_layout") for e in rest):
        errs.append("vb_table32 / vertex_offset / start_instance / ngg_lds_layout entries the case does not expect "
                    "(vb= / bv= / si= / hw=)")
    return errs, rest, 8 if exp.get("vb") == "1" else 0


def is_ngg(exp):
    return exp.get("stage") == "vs" and exp.get("hw", "ngg") == "ngg"


def ngg_errors(meta, exp):
    """The hardware stage of a VS: NGG by default (hw_stage "ngg", the GS / ES component counts, the
    "ngg" register object with the case's subgroup size, CU mode unless mode=wgp), or hw=legacy
    (no hw_stage, vgpr_comp_cnt, none of the NGG keys, never wgp_mode)."""
    errs = []
    wgp = "wgp_mode" in meta.get("mode", [])
    # iid=1: the instance id VGPR is loaded, VGPR_COMP_CNT / ES_VGPR_COMP_CNT 3 (RADV, radv_shader.c)
    comp = 3 if exp.get("iid") == "1" else 0
    if not is_ngg(exp):
        if "hw_stage" in meta or "ngg" in meta or "gs_vgpr_comp_cnt" in meta or wgp:
            errs.append("NGG metadata (hw_stage / ngg / gs_vgpr_comp_cnt / wgp_mode) the case does not expect")
        if exp.get("stage") == "vs" and meta.get("vgpr_comp_cnt") != comp:
            errs.append(f"legacy VS vgpr_comp_cnt {meta.get('vgpr_comp_cnt')}, expected {comp}")
        return errs
    n = meta.get("ngg", {})
    sub = int(exp.get("subgroup", 64))
    if meta.get("hw_stage") != "ngg" or "vgpr_comp_cnt" in meta:
        errs.append(f"hw_stage {meta.get('hw_stage')!r} (expected ngg, and no vgpr_comp_cnt)")
    if (meta.get("gs_vgpr_comp_cnt"), meta.get("es_vgpr_comp_cnt")) != (0, comp):
        errs.append(f"GS / ES VGPR_COMP_CNT {meta.get('gs_vgpr_comp_cnt')} / {meta.get('es_vgpr_comp_cnt')}, "
                    f"expected 0 / {comp}")
    if n.get("subgroup") != sub or n.get("user_sgpr_base") != 8:
        errs.append(f"ngg subgroup {n.get('subgroup')} base {n.get('user_sgpr_base')}, expected {sub} and 8")
    # VGT_GS_ONCHIP_CNTL: ES_VERTS [10:0], GS_PRIMS [21:11], GS_INST_PRIMS [31:22] (Mesa gfx10.json)
    onchip = sub | sub << 11 | sub << 22
    if int(n.get("vgt_gs_onchip_cntl", "0"), 16) != onchip:
        errs.append(f"VGT_GS_ONCHIP_CNTL {n.get('vgt_gs_onchip_cntl')}, expected 0x{onchip:08x}")
    if wgp != (exp.get("mode", "cu") == "wgp"):
        errs.append(f"mode {meta.get('mode')}, expected {exp.get('mode', 'cu').upper()} mode")
    return errs


def vin_errors(meta, exp):
    """vin=STRIDES/ATTRIBS: strides comma separated, attributes loc:binding:hw_format@offset, with
    ":i" after a per-instance one (sdk/PROPOSAL-instancing.md)."""
    v = meta.get("vertex_input")
    if "vin" not in exp:
        return ["vertex_input in the .json, the case expects none"] if v else []
    if not v:
        return ["no vertex_input in the .json"]
    got = (",".join(str(b["stride"]) for b in v["bindings"]) + "/" +
           ",".join(f"{a['location']}:{a['binding']}:{a['hw_format']}@{a['offset']}"
                    + (":i" if a.get("rate") == "instance" else "") for a in v["attribs"]))
    errs = [] if got == exp["vin"] else [f"vertex input {got}, expected {exp['vin']}"]
    if v.get("address32_hi") != "0xffff8000":
        errs.append(f"vertex input address32_hi {v.get('address32_hi')}, expected the board's 0xffff8000")
    return errs


def res_errors(meta, exp):
    """After the VS entries (vs_prefix): a resource table = table32 at the next argument offset, then
    the push dwords as u32 after it; the layout must equal the case's res= (binding:kind[count]@offset,
    comma separated) and table= (bytes). Returns (errors, the push-constant user entries, the push
    constants' argument offset)."""
    errs, user, base = vs_prefix(meta, exp)
    errs += vin_errors(meta, exp)
    r = meta.get("resources")
    if not r:
        if "res" in exp:
            errs.append("no resources in the .json")
        return errs, user, base
    if not user or user[0] != {"kind": "table32", "arg": base}:
        errs.append(f"first user entry {user[:1]}, expected table32 at {base}")
    push = user[1:]
    base += 8
    if any(e != {"kind": "u32", "arg": base + 4 * i} for i, e in enumerate(push)):
        errs.append(f"push entries are not u32 at {base}, {base + 4}, ...")
    if meta.get("args") != base + 4 * len(push) or meta.get("arg_align") != 8:
        errs.append(f"argument block {meta.get('args')} B align {meta.get('arg_align')}, expected "
                    f"{base + 4 * len(push)} B align 8")
    if r.get("address32_hi") != "0xffff8000":
        errs.append(f"address32_hi {r.get('address32_hi')}, expected the board's 0xffff8000")
    got = ",".join(f"{b['binding']}:{b['kind']}" + (f"[{b['count']}]" if b["count"] > 1 else "") + f"@{b['offset']}"
                   for b in r.get("bindings", []))
    if "res" in exp and got != exp["res"]:
        errs.append(f"layout {got}, expected {exp['res']}")
    if "table" in exp and r.get("table_bytes") != int(exp["table"]):
        errs.append(f"table {r.get('table_bytes')} B, expected {exp['table']} B")
    return errs, push, base


def abi_errors(meta, exp):
    """Differences between the shader's .json and the case's expectations (empty: ok)."""
    errs, user, base = res_errors(meta, exp)
    resources = "resources" in meta
    if meta.get("stage", "cs") != exp.get("stage", "cs"):
        errs.append(f"stage {meta.get('stage', 'cs')}, expected {exp.get('stage', 'cs')}")
    if "stage" in exp:          # graphics: no workgroup fields, no LDS, no WGP_MODE in RSRC1
        if "push" in exp and len(user) != int(exp["push"]):
            errs.append(f"push dwords {len(user)}, expected {exp['push']}")
        if not resources and any(e != {"kind": "u32", "arg": base + 4 * i} for i, e in enumerate(user)):
            errs.append(f"push entries are not u32 at {base}, {base + 4}, ...")
        if not resources and meta.get("args") != base + 4 * len(user):
            errs.append(f"argument block {meta.get('args')} B, expected {base + 4 * len(user)} B")
        if "float_mode" in exp and f"float_mode={exp['float_mode']}" not in meta.get("mode", []):
            errs.append(f"mode {meta.get('mode')}, expected float_mode={exp['float_mode']}")
        if "lds" in meta or "tgid" in meta:
            errs.append("graphics metadata with compute fields (lds / tgid)")
        errs += ngg_errors(meta, exp)
        if "spi" in exp and meta.get("spi_ps_input_ena") != exp["spi"]:
            errs.append(f"SPI_PS_INPUT_ENA {meta.get('spi_ps_input_ena')}, expected {exp['spi']}")
        if "col" in exp and meta.get("col_format") != exp["col"]:
            errs.append(f"COL_FORMAT {meta.get('col_format')}, expected {exp['col']}")
        # varyings (Phase 3 step 4a): params= (VS location mask), inputs= / flat= (PS), default 0
        num = lambda v: int(v, 0) if isinstance(v, str) else int(v)
        if exp["stage"] == "vs":
            pm = num(exp.get("params", "0"))
            if (meta.get("pos_exports"), num(meta.get("param_mask", 0)), meta.get("param_exports")) !=                     (1, pm, bin(pm).count("1")):
                errs.append(f"VS exports: pos {meta.get('pos_exports')}, param_mask {meta.get('param_mask')}, "
                            f"{meta.get('param_exports')} params; expected 1, 0x{pm:08x}, {bin(pm).count('1')}")
        else:
            im, fm = num(exp.get("inputs", "0")), num(exp.get("flat", "0"))
            got = (num(meta.get("input_mask", 0)), num(meta.get("flat_mask", 0)), meta.get("num_interp"))
            if got != (im, fm, bin(im).count("1")):
                errs.append(f"PS inputs {got}, expected (0x{im:x}, 0x{fm:x}, {bin(im).count('1')})")
        if meta.get("wave") != 64 or meta.get("target") != "gfx1013":
            errs.append("not wave64 gfx1013")
        return errs
    if "push" in exp and len(user) != int(exp["push"]):
        errs.append(f"push dwords {len(user)}, expected {exp['push']}")
    if not resources and any(e != {"kind": "u32", "arg": 4 * i} for i, e in enumerate(user)):
        errs.append("user table is not u32 entries at 0, 4, 8, ...")
    if not resources and meta.get("args") != 4 * len(user):
        errs.append(f"argument block {meta.get('args')} B, table covers {4 * len(user)} B")
    if "tgid" in exp and meta.get("tgid") != exp["tgid"]:
        errs.append(f"tgid {meta.get('tgid')!r}, expected {exp['tgid']!r}")
    if "tidig" in exp and meta.get("tidig_comp_cnt") != int(exp["tidig"]):
        errs.append(f"tidig {meta.get('tidig_comp_cnt')}, expected {exp['tidig']}")
    if "block" in exp and meta.get("block") != [int(x) for x in exp["block"].split(",")]:
        errs.append(f"block {meta.get('block')}, expected {exp['block']}")
    if "float_mode" in exp and f"float_mode={exp['float_mode']}" not in meta.get("mode", []):
        errs.append(f"mode {meta.get('mode')}, expected float_mode={exp['float_mode']}")
    lds = int(exp.get("lds", 0))
    if meta.get("lds", 0) != lds:
        errs.append(f"lds {meta.get('lds', 0)} B, expected {lds} B")
    mode = exp.get("mode", "cu" if lds else "wgp")     # RADV: CU mode exactly when LDS is used
    if ("wgp_mode" in meta.get("mode", [])) != (mode == "wgp"):
        errs.append(f"mode {meta.get('mode')}, expected {mode.upper()} mode")
    if meta.get("wave") != 64 or meta.get("target") != "gfx1013":
        errs.append("not wave64 gfx1013")
    return errs


def pack_and_blob_test(name, bin_path, json_path):
    asb = os.path.join(OUT, name + ".asb")
    p = run([sys.executable, PACK, "--code", bin_path, "--meta", json_path, "--out", asb])
    if not report(p.returncode == 0, f"{name}: asb_pack accepts it ({p.stdout.strip() or p.stderr.strip()})"):
        return
    meta = json.load(open(json_path, encoding="utf-8"))
    mode = "--any" if meta.get("resources") or meta.get("stage") else "--generic"
    p = run([BLOB_TEST, mode, asb])
    last = [l for l in p.stdout.splitlines() if l.startswith("[ok] all") or l.startswith("[ERROR]")]
    report(p.returncode == 0, f"{name}: blob_test {mode} ({last[-1] if last else p.stdout[-200:]})")


def controls(cases, fill_text, refusal_msgs):
    print("--- controls")
    # reproducibility check sees a one-byte change
    some = next(n for n, k, _ in cases if k == "ok")
    gold_bin = os.path.join(GOLD, some + ".bin")
    bad = os.path.join(OUT, "control_gold.bin")
    data = bytearray(open(gold_bin, "rb").read())
    data[len(data) // 2] ^= 0x01
    open(bad, "wb").write(data)
    report(not same_file(gold_bin, bad), f"control: gold {some}.bin with one byte flipped is reported different")
    # disasm.py sees an invalid encoding
    bad = os.path.join(OUT, "control_invalid.bin")
    open(bad, "wb").write(open(FILL_BIN, "rb").read() + b"\xff\xff\xff\xff")
    rc, _, _ = listing(bad)
    report(rc == 1, "control: disasm.py fails on code with 0xffffffff appended (invalid instruction encoding)")
    # asb_pack refuses bad metadata; blob_test refuses a corrupted blob
    meta = json.load(open(os.path.join(GOLD, some + ".json"), encoding="utf-8"))
    meta["vgprs"] = 0
    bad_json = os.path.join(OUT, "control_vgprs0.json")
    json.dump(meta, open(bad_json, "w", encoding="utf-8", newline=""))
    p = run([sys.executable, PACK, "--code", gold_bin, "--meta", bad_json, "--out", os.path.join(OUT, "control.asb")])
    report(p.returncode != 0 and "vgprs" in p.stderr, f"control: asb_pack refuses 0 VGPRs ({p.stderr.strip()})")
    asb = os.path.join(OUT, some + ".asb")
    if os.path.exists(asb):
        blob = bytearray(open(asb, "rb").read())
        blob[256 + 4] ^= 0x10
        bad_asb = os.path.join(OUT, "control_code_flip.asb")
        open(bad_asb, "wb").write(blob)
        p = run([BLOB_TEST, "--generic", bad_asb])
        report(p.returncode == 3 and "code CRC" in p.stdout,
               "control: blob_test --generic refuses a blob with one code byte flipped (code CRC)")
    # the ABI check sees a wrong expectation
    exp = dict(next(e for n, k, e in cases if n == some))
    exp["push"] = str(int(exp["push"]) + 1)
    meta = json.load(open(os.path.join(GOLD, some + ".json"), encoding="utf-8"))
    report(bool(abi_errors(meta, exp)), f"control: ABI check fails with push={exp['push']} on {some}")
    exp = dict(next(e for n, k, e in cases if n == "lds_reduce"))
    exp["lds"] = str(int(exp["lds"]) - 512)
    meta = json.load(open(os.path.join(GOLD, "lds_reduce.json"), encoding="utf-8"))
    report(bool(abi_errors(meta, exp)), f"control: ABI check fails with lds={exp['lds']} on lds_reduce")
    exp = dict(next(e for n, k, e in cases if n == "tri_fs"))
    exp["spi"] = "0x00000002"                       # PERSP_CENTER instead of LINE_STIPPLE_TEX
    meta = json.load(open(os.path.join(GOLD, "tri_fs.json"), encoding="utf-8"))
    report(bool(abi_errors(meta, exp)), f"control: ABI check fails with spi={exp['spi']} on tri_fs")
    exp = dict(next(e for n, k, e in cases if n == "tri_vs"))
    exp["stage"] = "ps"
    meta = json.load(open(os.path.join(GOLD, "tri_vs.json"), encoding="utf-8"))
    report(bool(abi_errors(meta, exp)), "control: ABI check fails with stage=ps on tri_vs")
    # varying masks (step 4a): a location moved or a flat bit dropped is seen
    exp = dict(next(e for n, k, e in cases if n == "varyings_vs"))
    exp["params"] = hex(int(exp["params"], 0) ^ 0x3)
    meta = json.load(open(os.path.join(GOLD, "varyings_vs.json"), encoding="utf-8"))
    report(bool(abi_errors(meta, exp)), f"control: ABI check fails with params={exp['params']} on varyings_vs")
    exp = dict(next(e for n, k, e in cases if n == "varyings_fs"))
    exp["flat"] = "0x0"
    meta = json.load(open(os.path.join(GOLD, "varyings_fs.json"), encoding="utf-8"))
    report(bool(abi_errors(meta, exp)), "control: ABI check fails with flat=0x0 on varyings_fs")
    # vertex input (step 5): a base vertex not expected, an offset moved, the table not expected
    exp = dict(next(e for n, k, e in cases if n == "tri_vs"))
    exp.pop("bv")
    meta = json.load(open(os.path.join(GOLD, "tri_vs.json"), encoding="utf-8"))
    report(bool(abi_errors(meta, exp)), "control: ABI check fails without bv=1 on tri_vs")
    exp = dict(next(e for n, k, e in cases if n == "vi_two"))
    exp["vin"] = exp["vin"].replace("@0", "@4", 1)
    meta = json.load(open(os.path.join(GOLD, "vi_two.json"), encoding="utf-8"))
    report(bool(abi_errors(meta, exp)), f"control: ABI check fails with vin={exp['vin']} on vi_two")
    exp = dict(next(e for n, k, e in cases if n == "vi_two"))
    exp.pop("vb")
    report(bool(abi_errors(meta, exp)), "control: ABI check fails without vb=1 on vi_two")
    # instancing: the start instance, the instance id and the per-instance mark are each seen
    meta = json.load(open(os.path.join(GOLD, "inst_attr.json"), encoding="utf-8"))
    for key, val, what in (("si", None, "without si=1"), ("iid", None, "without iid=1"),
                           ("vin", lambda v: v.replace(":i", ""), "with the attribute at vertex rate")):
        exp = dict(next(e for n, k, e in cases if n == "inst_attr"))
        if val:
            exp[key] = val(exp[key])
        else:
            exp.pop(key)
        report(bool(abi_errors(meta, exp)), f"control: ABI check fails {what} on inst_attr")
    # asm patterns discriminate: none matches the plain fill
    for name, kind, exp in cases:
        if kind != "ok":
            continue
        hit = [p for p in exp["asm"] if asm_match(p, fill_text)]
        report(not hit and exp["asm"], f"control: {name}: its asm patterns {exp['asm']} do not match the fill"
               + (f" (but {hit} do)" if hit else ""))
    # refusal reasons discriminate: each matches only its own case's message
    for name, kind, reason in cases:
        if kind != "refuse":
            continue
        others = [n for n, msg in refusal_msgs.items() if n != name and reason in msg]
        report(not others, f"control: reason of {name} matches no other refusal" + (f" (matches {others})" if others else ""))
    # the pre-ACO guard catches an unlowered access (instead of a crash inside ACO)
    lds = "lds_reduce"
    b, j = outputs("control_guard")
    p = run([SHADERC, os.path.join(OUT, lds + ".spv"), "--control-skip-shared-lowering", "--out-bin", b, "--out-json", j])
    report(p.returncode == 3 and "not lowered before ACO" in p.stderr,
           f"control: {lds} with the shared lowering skipped -> pre-ACO guard, exit {p.returncode}: {p.stderr.strip()}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--update", action="store_true", help="rewrite tests/gold/ from this compiler")
    a = ap.parse_args()
    for tool in (SHADERC, BLOB_TEST, FILL_BIN):
        if not os.path.exists(tool):
            sys.exit(f"run.py: {tool} missing (make, and make -C ../../tests/compute blob_test)")
    shutil.rmtree(OUT, ignore_errors=True)
    os.makedirs(OUT)
    os.makedirs(GOLD, exist_ok=True)
    cases = parse_cases()
    names = {n for n, _, _ in cases}
    comps = {f[:-5] for f in os.listdir(HERE) if f.endswith(EXTS)}
    report(names == comps, f"every shader has a case and every case a shader ({len(comps)} shaders)"
           + (f": differ {sorted(names ^ comps)}" if names != comps else ""))

    _, fill_text, _ = listing(FILL_BIN)
    refusal_msgs = {}
    for name, kind, exp in cases:
        print(f"--- {name} ({kind})")
        spv = spirv(name)
        b, j = outputs(name)
        p = run([SHADERC, spv, "--target", "gfx1013", "--name", name, "--out-bin", b, "--out-json", j,
                 *case_args(name)])
        if kind == "refuse":
            msg = p.stderr.strip()
            refusal_msgs[name] = msg
            report(p.returncode == 2 and exp in msg, f"{name}: refused, exit {p.returncode}: {msg}")
            report(not os.path.exists(b) and not os.path.exists(j), f"{name}: no output written")
            continue
        if not report(p.returncode == 0, f"{name}: compiled, exit {p.returncode} {p.stderr.strip()}"):
            continue
        print("       " + p.stdout.splitlines()[0])
        gb, gj = os.path.join(GOLD, name + ".bin"), os.path.join(GOLD, name + ".json")
        if a.update:
            shutil.copyfile(b, gb)
            shutil.copyfile(j, gj)
            print(f"       gold updated: {gb}")
        report(os.path.exists(gb) and same_file(b, gb) and same_file(j, gj),
               f"{name}: reproducible (identical to tests/gold/{name}.bin and .json)")
        rc, text, err = listing(b)
        report(rc == 0, f"{name}: llvm-mc gfx1013 decodes all {len(text.splitlines())} instructions"
               + (f": {err.strip()[:200]}" if rc else ""))
        meta = json.load(open(j, encoding="utf-8"))
        errs = abi_errors(meta, exp)
        if "stage" in exp:
            report(not errs, f"{name}: ABI as expected ({meta['stage']}, push {len(meta['user'])}, "
                   f"VGPRs {meta['vgprs']}" + (f", SPI_PS_INPUT_ENA {meta['spi_ps_input_ena']}, COL_FORMAT "
                   f"{meta['col_format']}, inputs {meta.get('input_mask')} flat {meta.get('flat_mask')}" if meta['stage'] == 'ps'
                   else f", 1 pos export, params {meta.get('param_mask')}") + ")"
                   + (": " + "; ".join(errs) if errs else ""))
            missing = [p for p in exp["asm"] if not asm_match(p, text)]
            report(not missing, f"{name}: listing has {exp['asm']}" + (f"; missing {missing}" if missing else ""))
            pack_and_blob_test(name, b, j)     # .asb v3 / v4: blob_test --any
            continue
        report(not errs, f"{name}: ABI as expected (push {len(meta['user'])}, tgid {meta['tgid'] or '-'}, "
               f"tidig {meta['tidig_comp_cnt']}, block {meta['block']}, VGPRs {meta['vgprs']}, "
               f"LDS {meta.get('lds', 0)} B, {'WGP' if 'wgp_mode' in meta['mode'] else 'CU'} mode)"
               + (": " + "; ".join(errs) if errs else ""))
        missing = [p for p in exp["asm"] if not asm_match(p, text)]
        report(not missing, f"{name}: listing has {exp['asm']}" + (f"; missing {missing}" if missing else ""))
        pack_and_blob_test(name, b, j)

    controls(cases, fill_text, refusal_msgs)
    n_ok = sum(1 for _, k, _ in cases if k == "ok")
    print(f"--- {n_ok} compiled, {len(cases) - n_ok} refused; "
          + (f"{len(fails)} FAILED" if fails else "all checks passed"))
    for f in fails:
        print("  FAIL: " + f)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
