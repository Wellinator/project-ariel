#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Project Ariel - the refusals of tools/asb_pack.py (the blob packer), case by case.
#
# The SDK loader's refusals are tested in C (tests/graphics/gfx_blob_test, res_blob_test); this tests the
# packer's own checks, which run before a blob exists. Each case takes a versioned metadata JSON
# that packs today (the bases below), changes one field, runs asb_pack.py and requires that it
# fails AND that its message names the reason (a substring). A refusal for another reason counts as
# a failure: the check that was meant is not shown to exist.
#
# Controls (the test fails unless each is seen):
#   - every base packs unchanged, and where the build left the blob next to it (tests/graphics/*.asb,
#     made from the same inputs by the Makefile) the bytes are identical;
#   - a mutation the packer accepts (a rename) is reported as "not refused";
#   - a real refusal checked against the wrong reason is reported as "refused for another reason".
#
# Not covered here: the --elf path (LLVM code objects; tests/perf's Makefile has its two controls).
#
#   asb_pack_test.py            (from the repository root or anywhere; exit 0 = every case and
#                                control as expected)
import copy
import json
import os
import subprocess
import sys
import struct
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PACK = os.path.join(HERE, "asb_pack.py")

# name: (code, meta, the blob the Makefile builds from them or None)
BASES = {
    # the cube's vertex shader: on the NGG path (.asb v6, the default) and the legacy VS (v5)
    "cube_vs": ("tests/graphics/aco/cube_vs.bin", "tests/graphics/aco/cube_vs.json", "tests/graphics/cube_vs.asb"),
    "cube_legacy": ("tests/graphics/aco/cube_vs_legacy.bin", "tests/graphics/aco/cube_vs_legacy.json", "tests/graphics/cube_vs_legacy.asb"),
    "tri_uv_fs": ("tests/graphics/aco/tri_uv_fs.bin", "tests/graphics/aco/tri_uv_fs.json", "tests/graphics/tri_uv_fs.asb"),
    "desc_read": ("tests/graphics/aco/desc_read.bin", "tests/graphics/aco/desc_read.json", "tests/graphics/desc_read.asb"),
    "fill_aco": ("tests/compute/aco/fill_aco.bin", "tests/compute/aco/fill_aco.json", "tests/compute/fill_aco.asb"),
}


def setk(path, value):
    """m[a][b]... = value; path 'a.b.0.c'"""
    def f(m):
        keys = path.split(".")
        o = m
        for k in keys[:-1]:
            o = o[int(k)] if isinstance(o, list) else o[k]
        last = keys[-1]
        if isinstance(o, list):
            o[int(last)] = value
        else:
            o[last] = value
    return f


def delk(path):
    def f(m):
        keys = path.split(".")
        o = m
        for k in keys[:-1]:
            o = o[int(k)] if isinstance(o, list) else o[k]
        del o[int(keys[-1]) if isinstance(o, list) else keys[-1]]
    return f


def both(*fs):
    def f(m):
        for g in fs:
            g(m)
    return f


def append(path, value):
    def f(m):
        o = m
        for k in path.split("."):
            o = o[int(k)] if isinstance(o, list) else o[k]
        o.append(value)
    return f


VI = "vertex_input"
# (base, what is changed, mutation of the metadata, expected substring of the message)
CASES = [
    # a vertex shader (v5: vertex input, a resource table)
    ("cube_vs", "wave 32", setk("wave", 32), "wave64 only"),
    ("cube_vs", "vgprs 0", setk("vgprs", 0), "vgprs 1..256"),
    ("cube_legacy", "VGPR_COMP_CNT 4", setk("vgpr_comp_cnt", 4), "es_vgpr_comp_cnt 0..3"),
    ("cube_vs", "GS_VGPR_COMP_CNT 4", setk("gs_vgpr_comp_cnt", 4), "es_vgpr_comp_cnt 0..3"),
    ("cube_vs", "ES_VGPR_COMP_CNT 4", setk("es_vgpr_comp_cnt", 4), "es_vgpr_comp_cnt 0..3"),
    # the NGG vertex shader (.asb v6, sdk/PROPOSAL-ngg.md): the hardware stage, its user entry, its registers
    ("cube_vs", "hw_stage tess", setk("hw_stage", "tess"), "hw_stage 'tess'"),
    ("cube_vs", "an NGG VS without its ngg object", delk("ngg"), 'without an "ngg" object'),
    ("cube_vs", "an NGG VS without ngg_lds_layout", delk("user.3"), "exactly one ngg_lds_layout"),
    ("cube_legacy", "ngg_lds_layout in a legacy VS", append("user", {"kind": "ngg_lds_layout"}), "is an NGG vertex shader entry"),
    ("cube_vs", "vgpr_comp_cnt in an NGG VS", setk("vgpr_comp_cnt", 0), "is the legacy VS's"),
    ("cube_legacy", "an ngg object in a legacy VS", setk("ngg", {}), "is the legacy VS's"),
    ("cube_vs", "5 VGPRs in an NGG VS", setk("vgprs", 5), "VertexID in v5"),
    ("cube_vs", "user_sgpr_base 0", setk("ngg.user_sgpr_base", 0), "user_sgpr_base 0"),
    ("cube_vs", "an unknown ngg key", setk("ngg.turbo", 1), "unknown keys ['turbo']"),
    ("cube_vs", "a missing ngg register", delk("ngg.ge_cntl"), "missing ['ge_cntl']"),
    ("cube_vs", "PRIMGEN_PASSTHRU_EN cleared", setk("ngg.vgt_shader_stages_en", "0x00012010"), "VGT_SHADER_STAGES_EN 0x00012010"),
    ("cube_vs", "25 vertices per subgroup", setk("ngg.vgt_gs_onchip_cntl", hex(25 | 25 << 11 | 25 << 22)), "VGT_GS_ONCHIP_CNTL"),
    ("cube_vs", "more primitives than vertices", setk("ngg.vgt_gs_onchip_cntl", hex(64 | 65 << 11 | 65 << 22)), "VGT_GS_ONCHIP_CNTL"),
    ("cube_vs", "ngg subgroup not the register's", setk("ngg.subgroup", 128), "ngg subgroup 128"),
    ("cube_vs", "128 output vertices for 64", setk("ngg.ge_max_output_per_subgroup", "0x80"), "GE_MAX_OUTPUT_PER_SUBGROUP 128"),
    ("cube_vs", "PRIM_AMP_FACTOR 2", setk("ngg.ge_ngg_subgrp_cntl", 2), "GE_NGG_SUBGRP_CNTL"),
    ("cube_vs", "GS instancing enabled", setk("ngg.vgt_gs_instance_cnt", "0x5"), "VGT_GS_INSTANCE_CNT"),
    ("cube_vs", "IDX0 2COMP", setk("ngg.spi_shader_idx_format", 2), "SPI_SHADER_IDX_FORMAT 2"),
    ("cube_vs", "primitive id enabled", setk("ngg.vgt_primitiveid_en", 1), "VGT_PRIMITIVEID_EN"),
    ("cube_vs", "VERT_GRP_SIZE 64 (the GFX10 workaround dropped)", setk("ngg.ge_cntl", hex(64 | 64 << 9)), "GE_CNTL 0x00008040"),
    ("cube_vs", "GE_PC_ALLOC bit 11", setk("ngg.ge_pc_alloc", "0x9ff"), "GE_PC_ALLOC"),
    ("cube_vs", "RSRC4_GS bit 23", setk("ngg.spi_shader_pgm_rsrc4_gs", "0x0098ffff"), "SPI_SHADER_PGM_RSRC4_GS"),
    ("cube_vs", "param mask with 2 bits for 1 export", setk("param_mask", "0x3"), "does not have param_exports"),
    ("cube_vs", "an unknown mode bit", setk("mode", ["float_mode=0xc0", "dx10_clamp", "turbo"]), "unknown mode bit 'turbo'"),
    ("cube_legacy", "wgp_mode on a legacy VS (no such field)", setk("mode", ["float_mode=0xc0", "wgp_mode"]), "unknown mode bit 'wgp_mode'"),
    ("tri_uv_fs", "wgp_mode on a PS (no such field)", setk("mode", ["float_mode=0xc0", "wgp_mode"]), "unknown mode bit 'wgp_mode'"),
    ("cube_vs", "float_mode 0x100", setk("mode", ["float_mode=0x100"]), "float_mode 0x100 > 0xff"),
    ("cube_vs", "a psb entry in a graphics stage", setk("user.1", {"kind": "psb"}), "graphics stages take"),
    ("cube_vs", "attributes without vertex_offset", delk("user.1"), "without a vertex_offset user entry"),
    ("cube_vs", "vertex_input without vb_table32", both(delk("user.0"), setk("user.1.arg", 0)), "vertex_input without a vb_table32"),
    ("cube_vs", "stride 22", setk(f"{VI}.bindings.0.stride", 22), "stride 22"),
    ("cube_vs", "stride 4096 (above RADV's 2048)", setk(f"{VI}.bindings.0.stride", 4096), "stride 4096"),
    ("cube_vs", "attribute offset 14", setk(f"{VI}.attribs.1.offset", 14), "offset 14"),
    ("cube_vs", "an unknown attribute format", setk(f"{VI}.attribs.1.format", "R16G16_UNORM"), "not a known"),
    ("cube_vs", "hw_format not the format's", setk(f"{VI}.attribs.1.hw_format", 74), "not a known"),
    ("cube_vs", "a duplicate location", setk(f"{VI}.attribs.1.location", 0), "unique, ascending"),
    ("cube_vs", "an undeclared binding", setk(f"{VI}.attribs.1.binding", 1), "binding 1 not declared"),
    ("cube_vs", "bindings not dense from 0", setk(f"{VI}.bindings.0.binding", 1), "densely from 0"),
    ("cube_vs", "a binding without attributes", append(f"{VI}.bindings", {"binding": 1, "stride": 8}), "have no attribute"),
    ("cube_vs", "vertex address32_hi 0", setk(f"{VI}.address32_hi", "0x0"), "vertex_input address32_hi"),
    ("cube_vs", "a 28-byte name", setk("name", "x" * 28), "name longer than 27 bytes"),
    ("cube_vs", "table_bytes 8", setk("resources.table_bytes", 8), "table_bytes 8"),
    ("cube_vs", "an unknown resource kind", setk("resources.bindings.0.kind", "atomic"), "unknown kind 'atomic'"),
    ("cube_vs", "a buffer at offset 4", setk("resources.bindings.0.offset", 4), "not 16-byte aligned"),
    ("cube_vs", "a buffer past the table", setk("resources.bindings.0.offset", 16), "outside the 16-byte table"),
    ("cube_vs", "resource address32_hi 0", setk("resources.address32_hi", "0x0"), "address32_hi 0x0"),
    ("cube_vs", "an argument block of 15 bytes", setk("args", 15), "argument block of 15 bytes"),
    ("cube_vs", "argument alignment 3", setk("arg_align", 3), "argument alignment 3"),
    ("cube_vs", "a table address at 4", setk("user.2.arg", 4), "not 8-aligned"),
    ("cube_vs", "a table address past the block", setk("user.2.arg", 16), "outside the 16-byte block"),
    ("cube_vs", "two vertex_offset entries", setk("user.2", {"kind": "vertex_offset"}), "more than one"),
    # a pixel shader (v3)
    ("tri_uv_fs", "a vertex shader entry in a PS", setk("user", [{"kind": "vertex_offset"}]), "is a vertex shader entry"),
    ("tri_uv_fs", "input mask without num_interp bits", setk("input_mask", "0x1"), "does not have num_interp"),
    ("tri_uv_fs", "flat mask outside the inputs", setk("flat_mask", "0x4"), "is not inside input_mask"),
    ("tri_uv_fs", "stage gs", setk("stage", "gs"), "stage 'gs': vs or ps"),
    ("tri_uv_fs", "a bad target", setk("target", "gfx1013:xnack+"), "bad target"),
    # compute with a resource table (v4)
    ("desc_read", "a vertex shader entry in compute", setk("user.1", {"kind": "vertex_offset"}), "not for compute"),
    ("desc_read", "an unknown user kind", setk("user.1.kind", "u16"), "unknown user kind 'u16'"),
    ("desc_read", "user_sgprs not the table's", setk("user_sgprs", 5), "user_sgprs 5 but the table covers 3"),
    ("desc_read", "tgid w", setk("tgid", "w"), "tgid must be a subset"),
    ("desc_read", "a 2048-thread workgroup", setk("block", [2048, 1, 1]), "1..1024 threads"),
    ("desc_read", "TIDIG_COMP_CNT 3", setk("tidig_comp_cnt", 3), "tidig_comp_cnt 0..2"),
    ("desc_read", "lds 65540", setk("lds", 65540), "lds 65540 B outside"),
    ("desc_read", "resources without table32", setk("user.0.kind", "u32"), "resources without a table32"),
    ("desc_read", "table32 without resources", delk("resources"), "table32 user entry without resources"),
    ("desc_read", "two table32 entries", setk("user.1", {"kind": "table32", "arg": 0}), "more than one"),
    ("desc_read", "two bindings overlapping", setk("resources.bindings.2.offset", 64), "overlap"),
    ("desc_read", "a binding listed twice", setk("resources.bindings.2.binding", 0), "listed twice"),
    ("desc_read", "binding 256", setk("resources.bindings.0.binding", 256), "binding 0..255"),
    # (17 entries in compute are refused earlier by user_sgprs 0..16; a graphics stage reaches this rule)
    ("tri_uv_fs", "17 user entries", both(setk("user", [{"kind": "u32", "arg": 4 * i} for i in range(17)]),
                                          setk("args", 68)), "user table has 17 entries"),
    # compute v2 / v1
    ("fill_aco", "lds in a blob without a user table", both(delk("user"), setk("user_sgprs", 3), setk("lds", 512)),
     "lds needs a v2 blob"),
    ("fill_aco", "a missing field (v1 without user_sgprs)", delk("user"), "metadata: missing field 'user_sgprs'"),
    ("cube_vs", "a missing field (wave)", delk("wave"), "metadata: missing field 'wave'"),
    ("fill_aco", "an argument past the block", setk("user.2.arg", 12), "outside the 12-byte block"),
    ("fill_aco", "an arg offset on a kind that takes none", setk("user.0", {"kind": "kernarg", "arg": 4}), "arg_offset on a kind"),
    ("fill_aco", "wave 16", setk("wave", 16), "wave must be 32 or 64"),
]
# code-level and command-line refusals: (base, what, how, expected)
CODE_CASES = [
    ("cube_vs", "VS code of 6 bytes", "code6", "not a multiple of 4"),
    ("fill_aco", "compute code of 0 bytes", "code0", "code size 0"),
    ("fill_aco", "--code without --meta", "nometa", "--code needs --meta"),
]
# bytes of the v6 NGG section's GE_PC_ALLOC and RSRC4_GS (shader.h: the section at 512, 4 words, then
# the ten registers in gfx.h order: GE_PC_ALLOC is the ninth)
NGG_DEV_WORDS = 512 + 16 + 8 * 4
# controls: (base, what, mutation, expected) that MUST be reported wrong by the harness
CONTROL_ACCEPTED = ("cube_vs", "a rename (accepted by the packer)", setk("name", "cube_vs_x"), "anything")
CONTROL_REASON = ("cube_vs", "stride 22 checked against another reason", setk(f"{VI}.bindings.0.stride", 22),
                  "vgprs 1..256")


def run_pack(args, cwd):
    p = subprocess.run([sys.executable, PACK] + args, cwd=cwd, capture_output=True, text=True)
    return p.returncode, (p.stdout + p.stderr).strip()


def load(base):
    code, meta, _ = BASES[base]
    with open(os.path.join(REPO, meta), encoding="utf-8") as f:
        return os.path.join(REPO, code), json.load(f)


def judge(tmp, base, mutate, expect, idx):
    """'ok' (refused for the reason), 'accepted', or 'other: <message>'"""
    code, m = load(base)
    m = copy.deepcopy(m)
    mutate(m)
    mp = os.path.join(tmp, f"m{idx}.json")
    with open(mp, "w", encoding="utf-8") as f:
        json.dump(m, f)
    rc, out = run_pack(["--code", code, "--meta", mp, "--out", os.path.join(tmp, f"o{idx}.asb")], tmp)
    if rc == 0:
        return "accepted", out
    return ("ok" if expect in out else "other"), out


def main():
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        # control 1: every base packs, identical to the built blob when present
        for name, (code, meta, built) in BASES.items():
            out = os.path.join(tmp, f"{name}.asb")
            rc, msg = run_pack(["--code", os.path.join(REPO, code), "--meta", os.path.join(REPO, meta), "--out", out], tmp)
            same = "not built here"
            if rc == 0 and built and os.path.exists(os.path.join(REPO, built)):
                with open(out, "rb") as a, open(os.path.join(REPO, built), "rb") as b:
                    same = "identical to " + built if a.read() == b.read() else "DIFFERS from " + built
            ok = rc == 0 and not same.startswith("DIFFERS")
            bad += not ok
            print(f"[{'ok' if ok else 'ERROR'}]   base {name:9} packs ({same})" + ("" if rc == 0 else f": {msg}"))
        if bad:
            print("[ERROR] a base does not pack: the refusal cases below would prove nothing")
            return 1
        # the NGG device words (sdk/PROPOSAL-ngg-late-alloc.md 2A): GE_PC_ALLOC and RSRC4_GS are packed 0
        # whatever the JSON holds (its values stay RADV's, range-checked); the loader fills them.
        # Control: the same reader sees a non-zero word written at that place.
        def dev_words(data):
            return struct.unpack_from("<2I", data, NGG_DEV_WORDS)
        code, m = load("cube_vs")
        m["ngg"]["spi_shader_pgm_rsrc4_gs"] = "0x0028ffff"          # the 40-CU value: still packed 0
        mp, op = os.path.join(tmp, "dw.json"), os.path.join(tmp, "dw.asb")
        with open(mp, "w", encoding="utf-8") as f:
            json.dump(m, f)
        rc, msg = run_pack(["--code", code, "--meta", mp, "--out", op], tmp)
        with open(op, "rb") as f:
            data = bytearray(f.read()) if rc == 0 else bytearray(NGG_DEV_WORDS + 8)
        w = dev_words(data)
        # the offset itself: the first register of the same section, 8 words before, is the known
        # VGT_SHADER_STAGES_EN of an NGG passthrough VS (a wrong NGG_DEV_WORDS reads padding there)
        stages = struct.unpack_from("<I", data, NGG_DEV_WORDS - 8 * 4)[0]
        ok = rc == 0 and w == (0, 0) and stages == 0x02012010
        struct.pack_into("<I", data, NGG_DEV_WORDS + 4, 0x0028ffff)
        ctl = dev_words(data) != (0, 0)
        bad += (not ok) + (not ctl)
        print(f"[{'ok' if ok else 'ERROR'}]   cube_vs   GE_PC_ALLOC / RSRC4_GS packed 0 (JSON 0x1ff / 0x0028ffff): "
              f"0x{w[0]:x} / 0x{w[1]:x}, VGT_SHADER_STAGES_EN 8 words before 0x{stages:08x} (0x02012010)" +
              ("" if rc == 0 else f": {msg}"))
        print(f"[{'ok' if ctl else 'ERROR'}]   control: a non-zero RSRC4_GS word at the same place is "
              f"{'seen' if ctl else 'NOT seen'}")
        # the refusals
        for i, (base, what, mutate, expect) in enumerate(CASES):
            v, out = judge(tmp, base, mutate, expect, i)
            bad += v != "ok"
            line = out.splitlines()[-1] if out else ""
            print(f"[{'ok' if v == 'ok' else 'ERROR'}]   {base:9} {what:45} " +
                  (f"refused: {line.replace('asb_pack: ', '')}" if v == "ok" else
                   "ACCEPTED" if v == "accepted" else f"refused for another reason: {line}"))
        for i, (base, what, how, expect) in enumerate(CODE_CASES):
            code, m = load(base)
            mp = os.path.join(tmp, f"c{i}.json")
            with open(mp, "w", encoding="utf-8") as f:
                json.dump(m, f)
            cp = os.path.join(tmp, f"c{i}.bin")
            with open(code, "rb") as f:
                data = f.read()
            with open(cp, "wb") as f:
                f.write(data[:6] if how == "code6" else b"" if how == "code0" else data)
            args = ["--code", cp, "--out", os.path.join(tmp, f"c{i}.asb")] + ([] if how == "nometa" else ["--meta", mp])
            rc, out = run_pack(args, tmp)
            ok = rc != 0 and expect in out
            bad += not ok
            print(f"[{'ok' if ok else 'ERROR'}]   {base:9} {what:45} " +
                  (f"refused: {out.splitlines()[-1].replace('asb_pack: ', '')}" if ok else f"NOT refused for it: {out}"))
        # controls 2 and 3: the harness must see an accepted mutation and a wrong reason
        v2, _ = judge(tmp, CONTROL_ACCEPTED[0], CONTROL_ACCEPTED[2], CONTROL_ACCEPTED[3], 1000)
        v3, _ = judge(tmp, CONTROL_REASON[0], CONTROL_REASON[2], CONTROL_REASON[3], 1001)
        c2, c3 = v2 == "accepted", v3 == "other"
        bad += (not c2) + (not c3)
        print(f"[{'ok' if c2 else 'ERROR'}]   control: {CONTROL_ACCEPTED[1]}: seen as not refused" if c2 else
              f"[ERROR] control: {CONTROL_ACCEPTED[1]}: not seen ({v2})")
        print(f"[{'ok' if c3 else 'ERROR'}]   control: {CONTROL_REASON[1]}: seen as the wrong reason" if c3 else
              f"[ERROR] control: {CONTROL_REASON[1]}: not seen ({v3})")
    n = len(CASES) + len(CODE_CASES)
    print(f"[{'ok' if not bad else 'ERROR'}] asb_pack refusals: {n} cases, {bad} wrong; bases and two controls "
          f"{'as expected' if not bad else 'checked'}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
