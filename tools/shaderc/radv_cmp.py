#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Project Ariel - compare ariel-shaderc's code with RADV's for the same SPIR-V and descriptor set.
#
# RADV is run on the gfx1013 drm-shim through tools/aco_probe (--set0, --ir Assembly). It prints
# ACO's print_program (no LLVM in the image's Mesa), ours is decoded by llvm-mc (disasm.py), so
# the two listings are normalized to one line per instruction:
#   opcode (VOP encoding suffixes dropped, RADV / LLVM spellings unified)
#   + the modifiers that change behavior (a16, offen, idxen, clamp, glc, dlc, slc, compr, done, vm)
#   + for scalar / buffer memory instructions, their integer offsets (where each binding is read).
# Register numbers are NOT compared: our ABI puts the table in s0 and RADV in s2, so ACO
# renumbers them. Equal lines mean the same instructions in the same order, the same resource
# offsets and the same addressing modes.
#
# Pairs (a case with a vertex shader): the pixel shader as above, and the vertex shader too. Since
# Phase 3 step 5 our VS has RADV's base-vertex SGPR (sdk/PROPOSAL-cube.md 3A), so the step 1-4
# exception (RADV's VS = ours plus one v_add_u32) is gone. What remains is RADV's 2-SGPR ring
# offsets in s[0:1] (and its scratch offset after the user SGPRs): they move every user SGPR up by
# two, and register allocation may then order a few instructions differently. So the VS is checked
# twice (the legacy VS, ariel_shaderc --legacy-vs; the default NGG VS is described further down):
# (1) ours compiled with RADV's argument layout (ariel_shaderc --control-radv-ring-offsets,
# never shipped) equals RADV's in order, exactly as the PS; (2) ours as shipped has the same
# instructions as a multiset (in order too when the shift moves nothing, reported), not counting
# s_clause: ACO's clause pass marks runs of consecutive memory instructions, so that hint follows
# the order (the cube: RADV's two descriptor loads are adjacent, ours are split by an s_mov).
# One more instruction follows the numbering: ACO's GFX10 VMEMtoScalarWriteHazard mitigation
# (aco_insert_NOPs.cpp) puts an s_waitcnt_depctr before an SMEM that writes SGPRs a VMEM just read.
# The legacy cube_inst VS as shipped has one (s_buffer_load_dwordx16 s[0:15] after a buffer_load
# reading s[8:11]; with RADV's layout the registers are s[16:23], no overlap): reported as a fact,
# only when (1) passed and that is the whole difference.
#
# Vertex input (the cube): the same --vertex-binding / --vertex-attrib options go to aco_probe (a
# static VkPipelineVertexInputStateCreateInfo) and to ariel_shaderc. The cube's VS is paired with a
# pixel shader without resources, so that set 0 holds only the VS's uniform buffer (binding 2) and
# both layouts put it at offset 0.
#
# The NGG vertex shader (ariel_shaderc's default; sdk/PROPOSAL-ngg.md): RADV's NGG passthrough VS is
# RADV_DEBUG=nonggc (its default on gfx1013 culls in the shader). An NGG VS has RADV's argument
# layout exactly (8 system SGPRs, user SGPRs from s8), so there is no control layout and no
# multiset: for every pair, ours must equal RADV's in order, twice:
#   - RADV's configuration: --ngg-radv (RADV's target_workgroup_size 128, WGP mode);
#   - the default: subgroup 64, CU mode, what PS5 vertex shaders carry. Whether the two builds
#     are the same bytes is reported (they are when neither input changes ACO's code).
# The registers the NGG blob carries (the "ngg" object of the .json) are compared with RADV's
# command buffers for the same shaders (tests/graphics/radv_ref/ngg_*_nonggc_ibs.txt): equal for RADV's
# configuration; the default must differ in the subgroup-size fields only, by RADV's formulas.
# Controls: RADV's culling VS, our legacy VS, and our NGG VS without its primitive export must
# each differ from RADV's passthrough VS; a register changed in the reference must be seen.
#
#   radv_cmp.py            every case in CASES (inside ariel-mesa, after `make`)
#   radv_cmp.py NAME ...   only these
# Exit 0 = all equal and both controls detected; 1 = a difference or a control missed.
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
PROBE_DIR = os.path.join(REPO, "tools", "aco_probe")
SHADERC = os.path.join(HERE, "ariel_shaderc")
DISASM = os.path.join(HERE, "disasm.py")
T = os.path.join(HERE, "tests")

# The cube's vertex input (tests/graphics/cube.vert): binding 0 stride 20, position vec3 at 0, uv vec2 at 12
CUBE_VI = ["--vertex-binding", "0:20", "--vertex-attrib", "0:0:R32G32B32_SFLOAT:0",
           "--vertex-attrib", "1:0:R32G32_SFLOAT:12"]

# The launcher's vertex input (shell/ui.vert): binding 0 stride 32, position vec2 at 0, uv vec2 at
# 8, color vec4 at 16
UI_VI = ["--vertex-binding", "0:32", "--vertex-attrib", "0:0:R32G32_SFLOAT:0",
         "--vertex-attrib", "1:0:R32G32_SFLOAT:8", "--vertex-attrib", "2:0:R32G32B32A32_SFLOAT:16"]

# tests/perf/cube_inst.vert's per-instance attribute: binding 1 stride 16, a vec4 at 0, instance rate
INST_VI = ["--vertex-binding", "1:16", "--vertex-attrib", "2:1:R32G32B32A32_SFLOAT:0:instance"]

# name: (source, set0 spec, vertex shader for a pixel-shader case or None[, vertex input options])
RING = "--control-radv-ring-offsets"

CASES = {
    "desc_read": (os.path.join(REPO, "tests", "graphics", "desc_read.comp"), "0:ssbo,1:texture,2:sampler", None),
    "depth_read": (os.path.join(REPO, "tests", "graphics", "depth_read.comp"), "0:ssbo,1:texture,2:sampler", None),
    "res_ssbo": (os.path.join(T, "res_ssbo.comp"), "0:ssbo", None),
    "res_length": (os.path.join(T, "res_length.comp"), "0:ssbo", None),
    "res_layout": (os.path.join(T, "res_layout.comp"), "0:ssbo,1:texturex2,3:ubox2,5:sampler", None),
    "res_fs": (os.path.join(T, "res_fs.frag"), "0:texture,1:sampler", os.path.join(REPO, "tests", "graphics", "tri.vert")),
    # Phase 3 step 4: varyings (smooth + flat), a texture sampled at a smooth uv
    "tri_uv": (os.path.join(REPO, "tests", "graphics", "tri_uv.frag"), "", os.path.join(REPO, "tests", "graphics", "tri_uv.vert")),
    "tri_tex": (os.path.join(REPO, "tests", "graphics", "tri_tex.frag"), "0:texture,1:sampler",
                os.path.join(REPO, "tests", "graphics", "tri_tex.vert")),
    # Mip levels (sdk/PROPOSAL-mips-tiling.md step 3): texture() with the implicit LOD (helper lanes,
    # s_wqm), the same pair otherwise
    "tri_tex_mip": (os.path.join(REPO, "tests", "graphics", "tri_tex_mip.frag"), "0:texture,1:sampler",
                    os.path.join(REPO, "tests", "graphics", "tri_tex.vert")),
    # Mip levels step 4, board test 3 (the font atlas shape): a color from push constants after the
    # resource table, alpha = the texture's red channel
    "tri_tex_alpha": (os.path.join(REPO, "tests", "graphics", "tri_tex_alpha.frag"), "0:texture,1:sampler",
                      os.path.join(REPO, "tests", "graphics", "tri_tex.vert")),
    # Phase 3 step 5: vertex attributes from a strided buffer, a uniform buffer in the VS
    "cube": (os.path.join(T, "uv_color.frag"), "2:ubo", os.path.join(REPO, "tests", "graphics", "cube.vert"), CUBE_VI),
    # Phase 7 (sdk/PROPOSAL-launcher.md): the launcher's quads, three attributes (position, uv,
    # color) from one strided buffer, a smooth uv and a flat color, alpha = color.a * the atlas
    "ui": (os.path.join(REPO, "shell", "ui.frag"), "0:texture,1:sampler", os.path.join(REPO, "shell", "ui.vert"),
           UI_VI),
    # sdk/PROPOSAL-game-library.md: the launcher's covers, the same pair with color * an RGBA texel
    "ui_img": (os.path.join(REPO, "shell", "ui_img.frag"), "0:texture,1:sampler",
               os.path.join(REPO, "shell", "ui.vert"), UI_VI),
    # Instanced draws (sdk/PROPOSAL-instancing.md): a per-instance attribute on its own binding (Vulkan's
    # rate is per binding), and gl_InstanceIndex alone; both read the start instance and the instance id
    "cube_inst": (os.path.join(T, "uv_color.frag"), "2:ubo", os.path.join(REPO, "tests", "perf", "cube_inst.vert"),
                  CUBE_VI + INST_VI),
    "cube_iid": (os.path.join(T, "uv_color.frag"), "2:ubo", os.path.join(REPO, "tests", "perf", "cube_iid.vert"), CUBE_VI),
}

FLAGS = ("a16", "offen", "idxen", "clamp", "glc", "dlc", "slc", "compr", "done", "vm")
SPELL = {"v_add_co_ci_u32": "v_addc_co_u32", "v_sub_nc_u32": "v_sub_u32", "v_subrev_nc_u32": "v_subrev_u32",
         "v_add_nc_u32": "v_add_u32"}
MEM = re.compile(r"^(s_load|s_buffer_load|s_store|buffer_)")


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def norm(op, rest):
    op = re.sub(r"_(e32|e64|sdwa|dpp)$", "", op)
    op = SPELL.get(op, op)
    # Modifiers of vector / export instructions only: RADV spells s_waitcnt_depctr's fields
    # (vm_vsrc) where LLVM prints a number.
    words = set(re.findall(r"[a-z0-9]+", rest)) if not op.startswith("s_") else set()
    out = [op] + [f for f in FLAGS if f in words]
    if MEM.match(op):
        r = re.sub(r"\bnull\b", " 0 ", rest)  # LLVM prints a zero SMEM offset as null
        r = re.sub(r"[sv]\[\d+([:-]\d+)?\]|\b[sv]\d+\b", " ", r)
        out += [str(int(n, 0)) for n in re.findall(r"\b(0x[0-9a-fA-F]+|\d+)\b", r)]
    return " ".join(out)


def radv_programs(text):
    """Every program in aco_probe's listing, in order (VS then PS for a graphics pipeline)."""
    progs = []
    for line in text.splitlines():
        if line.startswith("ACO shader stage"):
            progs.append([])
        elif line.startswith("\t") and progs:
            body = re.sub(r"%\d+:", "", line.split(" = ", 1)[-1]).strip()
            op, _, rest = body.partition(" ")
            progs[-1].append(norm(op, rest))
    return progs


def ours_lines(text):
    out = []
    for line in text.splitlines():
        line = line.strip()
        if line:
            op, _, rest = line.partition(" ")
            out.append(norm(op, rest))
    return out


def spirv(src, out):
    p = run(["glslangValidator", "-V", "--target-env", "vulkan1.3", "-o", out, src])
    if p.returncode:
        sys.exit(f"glslangValidator failed on {src}:\n{p.stdout}{p.stderr}")


def listings(name, tmp):
    src, set0, vs = CASES[name][:3]
    vi = CASES[name][3] if len(CASES[name]) > 3 else []
    spv = os.path.join(tmp, name + ".spv")
    spirv(src, spv)
    probe_args = [spv]
    if vs:
        vspv = os.path.join(tmp, name + "_vs.spv")
        spirv(vs, vspv)
        probe_args = [vspv, spv]
    # nongg: the legacy hardware VS, as the SDK (RADV defaults to NGG on gfx1013)
    env = dict(os.environ, LD_PRELOAD=os.environ.get("ARIEL_DRM_SHIM", ""), AMDGPU_GPU_ID="gfx1013", RADV_DEBUG="nongg")
    set_args = ["--set0", set0] if set0 else []
    p = run([os.path.join(PROBE_DIR, "aco_probe"), *probe_args, *set_args, *vi, "--ir", "Assembly"], env=env)
    if p.returncode or "[ir] end of Assembly" not in p.stdout:
        sys.exit(f"aco_probe failed on {name}:\n{p.stdout}{p.stderr}")
    progs = radv_programs(p.stdout)
    ours = [ours_listing(spv, name, tmp)]
    ring = None
    if vs:
        ours.insert(0, ours_listing(vspv, name + "_vs", tmp, [*vi, *LEGACY]))
        ring = ours_listing(vspv, name + "_vs_ring", tmp, [*vi, *LEGACY, RING])
    if len(progs) != len(ours):
        sys.exit(f"aco_probe printed {len(progs)} programs for {name}, expected {len(ours)}")
    return progs, ours, ring


NGG_RADV = ["--ngg-radv"]       # RADV's configuration: subgroup 128, WGP mode
NGG_OURS = []                   # the default: NGG, subgroup 64, CU mode
LEGACY = ["--legacy-vs"]        # the legacy hardware VS (RADV_DEBUG=nongg)
# .json "ngg" key -> the register in RADV's dump
NGG_REGS = {
    "vgt_shader_stages_en": "VGT_SHADER_STAGES_EN", "ge_cntl": "GE_CNTL",
    "vgt_gs_onchip_cntl": "VGT_GS_ONCHIP_CNTL", "ge_max_output_per_subgroup": "GE_MAX_OUTPUT_PER_SUBGROUP",
    "ge_ngg_subgrp_cntl": "GE_NGG_SUBGRP_CNTL", "vgt_gs_instance_cnt": "VGT_GS_INSTANCE_CNT",
    "spi_shader_idx_format": "SPI_SHADER_IDX_FORMAT", "vgt_primitiveid_en": "VGT_PRIMITIVEID_EN",
    "ge_pc_alloc": "GE_PC_ALLOC", "spi_shader_pgm_rsrc4_gs": "SPI_SHADER_PGM_RSRC4_GS",
}
# case -> RADV's NGG passthrough reference of the same vertex shader (tools/radv_draw_ref, make ngg)
NGG_REF = {"res_fs": "tests/graphics/radv_ref/ngg_tri_nonggc_ibs.txt", "cube": "tests/graphics/radv_ref/ngg_cube_nonggc_ibs.txt",
           "cube_inst": "tests/perf/radv_ref/inst_attr_n4_ibs.txt", "cube_iid": "tests/perf/radv_ref/inst_iid_n4_ibs.txt"}


def radv_vs(name, tmp, debug):
    """RADV's vertex shader of a pair, with RADV_DEBUG=debug (the SPIR-V is already in tmp)."""
    _, set0, _ = CASES[name][:3]
    vi = CASES[name][3] if len(CASES[name]) > 3 else []
    env = dict(os.environ, LD_PRELOAD=os.environ.get("ARIEL_DRM_SHIM", ""), AMDGPU_GPU_ID="gfx1013", RADV_DEBUG=debug)
    set_args = ["--set0", set0] if set0 else []
    p = run([os.path.join(PROBE_DIR, "aco_probe"), os.path.join(tmp, name + "_vs.spv"),
             os.path.join(tmp, name + ".spv"), *set_args, *vi, "--ir", "Assembly"], env=env)
    if p.returncode or "[ir] end of Assembly" not in p.stdout:
        sys.exit(f"aco_probe (RADV_DEBUG={debug}) failed on {name}:\n{p.stdout}{p.stderr}")
    if "HW (NEXT_GEN_GEOMETRY_SHADER)" not in p.stdout:
        sys.exit(f"aco_probe (RADV_DEBUG={debug}) on {name}: RADV did not compile an NGG vertex shader")
    return radv_programs(p.stdout)[0]


def radv_reg_dump(path):
    """The last value written to each register in a RADV_DEBUG=dumpibs listing."""
    regs = {}
    for line in open(path, encoding="utf-8"):
        m = re.match(r"^([0-9a-f]{8})\s+([A-Z][A-Z0-9_]+) <- ", line)
        if m:
            regs[m.group(2)] = int(m.group(1), 16)
    return regs


def no_prim_export(lines):
    """A normalized listing without its primitive export: the one export that is 'done' and not
    'vm' (the position export is 'exp done vm', a parameter export 'exp')."""
    if lines.count("exp done") != 1:
        sys.exit(f"expected exactly one primitive export, found {lines.count('exp done')}")
    return [l for l in lines if l != "exp done"]


def ngg_checks(name, tmp, legacy_vs):
    """The NGG vertex shader of a pair against RADV's passthrough VS. Returns the failures."""
    import json
    bad = 0
    vi = CASES[name][3] if len(CASES[name]) > 3 else []
    vspv = os.path.join(tmp, name + "_vs.spv")
    rv = radv_vs(name, tmp, "nonggc")
    as_radv = ours_listing(vspv, name + "_vs_ngg_radv", tmp, [*vi, *NGG_RADV])
    ours = ours_listing(vspv, name + "_vs_ngg", tmp, [*vi, *NGG_OURS])
    bad += not same(f"{name} NGG VS, RADV's configuration (subgroup 128, WGP mode)", rv, as_radv)
    bad += not same(f"{name} NGG VS, the default (subgroup 64, CU mode)", rv, ours)
    a = open(os.path.join(tmp, name + "_vs_ngg_radv.bin"), "rb").read()
    b = open(os.path.join(tmp, name + "_vs_ngg.bin"), "rb").read()
    print(f"[fact] {name} NGG VS: the two configurations are "
          + (f"the same {len(a)} bytes of code" if a == b else "DIFFERENT code bytes"))
    # controls: RADV's default (culling), our legacy VS, ours without the primitive export
    cull = radv_vs(name, tmp, "")
    for what, other in (("RADV's culling VS (its default)", cull), ("our legacy VS", legacy_vs),
                        ("our NGG VS without its primitive export",
                         no_prim_export(ours))):
        ok = other != rv and bool(other)
        bad += not ok
        print(f"[{'ok' if ok else 'FAIL'}]   control: {name}: {what} "
              f"{'differs from' if ok else 'compares EQUAL to'} RADV's NGG passthrough VS")
    if name not in NGG_REF:
        return bad
    # the registers the blob carries, against RADV's command buffer for the same vertex shader
    ref = radv_reg_dump(os.path.join(REPO, *NGG_REF[name].split("/")))
    jr = json.load(open(os.path.join(tmp, name + "_vs_ngg_radv.json"), encoding="utf-8"))["ngg"]
    jo = json.load(open(os.path.join(tmp, name + "_vs_ngg.json"), encoding="utf-8"))["ngg"]
    diff = [f"{reg} ours 0x{int(jr[k], 16):08x} RADV 0x{ref.get(reg, -1):08x}"
            for k, reg in NGG_REGS.items() if int(jr[k], 16) != ref.get(reg)]
    bad += bool(diff)
    print(f"[{'FAIL' if diff else 'ok'}]   {name} NGG registers, RADV's configuration: "
          + ("; ".join(diff) if diff else f"{len(NGG_REGS)} registers equal to RADV's ({NGG_REF[name]})"))
    # the default: only the subgroup-size fields differ, by RADV's formulas with 64 for 128
    # (radv_precompute_registers_hw_ngg(); GE_CNTL.VERT_GRP_SIZE = ES_VERTS_PER_SUBGRP - 5 on GFX10)
    expect = dict(ref)
    expect["VGT_GS_ONCHIP_CNTL"] = 64 | 64 << 11 | 64 << 22        # ES_VERTS, GS_PRIMS, GS_INST_PRIMS
    expect["GE_MAX_OUTPUT_PER_SUBGROUP"] = 64
    expect["GE_CNTL"] = 64 | (64 - 5) << 9                         # PRIM_GRP_SIZE, VERT_GRP_SIZE
    changed = sorted(reg for k, reg in NGG_REGS.items() if int(jo[k], 16) != ref.get(reg))
    wrong = [f"{reg} 0x{int(jo[k], 16):08x} expected 0x{expect[reg]:08x}"
             for k, reg in NGG_REGS.items() if int(jo[k], 16) != expect[reg]]
    ok = not wrong and changed == ["GE_CNTL", "GE_MAX_OUTPUT_PER_SUBGROUP", "VGT_GS_ONCHIP_CNTL"]
    bad += not ok
    print(f"[{'ok' if ok else 'FAIL'}]   {name} NGG registers, the default: "
          + (f"differ from RADV's in {', '.join(changed)} only, each by RADV's formula with 64"
             if ok else f"changed {changed}; {'; '.join(wrong)}"))
    # control: the comparison sees one register of the reference changed
    poked = dict(ref, GE_NGG_SUBGRP_CNTL=ref["GE_NGG_SUBGRP_CNTL"] ^ 1)
    seen = any(int(jr[k], 16) != poked.get(reg) for k, reg in NGG_REGS.items())
    bad += not seen
    print(f"[{'ok' if seen else 'FAIL'}]   control: {name}: the reference with GE_NGG_SUBGRP_CNTL changed "
          f"{'is seen' if seen else 'compares EQUAL'}")
    return bad


def ours_listing(spv, name, tmp, extra=()):
    b, j = os.path.join(tmp, name + ".bin"), os.path.join(tmp, name + ".json")
    q = run([SHADERC, spv, "--target", "gfx1013", "--name", name, "--out-bin", b, "--out-json", j, *extra])
    if q.returncode:
        sys.exit(f"ariel_shaderc failed on {name}:\n{q.stderr}")
    d = run([sys.executable, DISASM, b, "--mcpu", "gfx1013"])
    if d.returncode:
        sys.exit(f"disasm failed on {name}:\n{d.stderr}")
    return ours_lines(d.stdout)


def multiset(lines):
    """A listing as a sorted multiset, without the s_clause scheduling hints."""
    return sorted(l for l in lines if l != "s_clause")


def same(n, radv, ours):
    """Equal listings (in order), printed; the differing lines otherwise."""
    if radv == ours and radv:
        print(f"[ok]   {n}: {len(ours)} instructions, same order, modifiers and memory offsets as RADV")
        return True
    print(f"[FAIL] {n}: RADV {len(radv)} vs ours {len(ours)} instructions")
    for i in range(max(len(radv), len(ours))):
        a = radv[i] if i < len(radv) else "-"
        o = ours[i] if i < len(ours) else "-"
        if a != o:
            print(f"         {i:3}: RADV '{a}'  ours '{o}'")
    return False


def main():
    names = sys.argv[1:] or list(CASES)
    for n in names:
        if n not in CASES:
            sys.exit(f"unknown case {n} (known: {', '.join(CASES)})")
    if not os.path.exists(os.path.join(PROBE_DIR, "aco_probe")):
        sys.exit("build tools/aco_probe first (make -C tools/aco_probe aco_probe)")
    bad = 0
    got, got_vs = {}, {}
    with tempfile.TemporaryDirectory() as tmp:
        for n in names:
            progs, mine, ring = listings(n, tmp)
            if len(mine) == 2:
                rv, ov = progs[0], mine[0]
                got_vs[n] = (rv, ov)
                ring_ok = same(f"{n} VS with RADV's argument layout", rv, ring)
                bad += not ring_ok
                extra = [k for k in sorted(set(rv) | set(ov)) if rv.count(k) != ov.count(k) and k != "s_clause"]
                if ring_ok and extra == ["s_waitcnt_depctr"] and ov.count(extra[0]) > rv.count(extra[0]):
                    # ACO's GFX10 VMEMtoScalarWriteHazard mitigation (aco_insert_NOPs.cpp): an SMEM
                    # writing SGPRs a VMEM just read. Which SGPRs overlap follows the register
                    # numbering, so the 2-SGPR shift can add one; equal in order with RADV's layout.
                    print(f"[fact] {n} VS as shipped: RADV's instructions plus "
                          f"{ov.count(extra[0]) - rv.count(extra[0])} s_waitcnt_depctr (ACO's GFX10 "
                          "VMEMtoScalarWriteHazard: the shifted SGPRs overlap; none with RADV's layout)")
                elif multiset(rv) == multiset(ov):
                    print(f"[ok]   {n} VS as shipped: the same {len(ov)} instructions as a multiset"
                          + (", in order too" if rv == ov else
                             f"; {sum(a != b for a, b in zip(rv, ov))} positions differ in order (the 2-SGPR shift)"))
                else:
                    bad += 1
                    print(f"[FAIL] {n} VS as shipped: not the same multiset as RADV's (s_clause aside)")
                    for k in sorted(set(rv) | set(ov)):
                        if rv.count(k) != ov.count(k) and k != "s_clause":
                            print(f"         RADV {rv.count(k)} x '{k}'  ours {ov.count(k)}")
            radv, ours = progs[-1], mine[-1]
            got[n] = (radv, ours)
            bad += not same(n, radv, ours)
            if len(mine) == 2:
                bad += ngg_checks(n, tmp, mine[0])
        # Vertex input controls (cube): the attribute offset and the attribute order are in the
        # code, so ours compiled with uv at offset 8, or with the two attributes swapped in the
        # buffer, must differ from RADV's. The stride is NOT in the code (the V# carries it): ours
        # with stride 24 compiles to the same instructions, recorded as a fact, not a control.
        if "cube" in got_vs:
            rv, ov = got_vs["cube"]
            vspv = os.path.join(tmp, "cube_vs.spv")
            variants = [
                ("uv at offset 8", ["--vertex-binding", "0:20", "--vertex-attrib", "0:0:R32G32B32_SFLOAT:0",
                                    "--vertex-attrib", "1:0:R32G32_SFLOAT:8"], False),
                ("the attributes swapped in the buffer", ["--vertex-binding", "0:20", "--vertex-attrib",
                 "0:0:R32G32B32_SFLOAT:8", "--vertex-attrib", "1:0:R32G32_SFLOAT:0"], False),
                ("stride 24", ["--vertex-binding", "0:24", "--vertex-attrib", "0:0:R32G32B32_SFLOAT:0",
                               "--vertex-attrib", "1:0:R32G32_SFLOAT:12"], True),
            ]
            for what, opts, equal in variants:
                cv = ours_listing(vspv, "cube_vs_ctl", tmp, [*opts, *LEGACY, RING])
                ok = (cv == rv) == equal
                bad += not ok
                kind = "fact" if equal else "control"
                print(f"[{'ok' if ok else 'FAIL'}]   {kind}: cube VS (RADV's argument layout) compiled with {what} "
                      f"{'compares equal to' if cv == rv else 'differs from'} RADV's")
        # Instancing controls (sdk/PROPOSAL-instancing.md): ours with the attribute at vertex rate
        # must differ from RADV's per-instance code (the fetch index is in the code), and the
        # instance-rate blob must carry ES_VGPR_COMP_CNT 3 and the start instance after the base
        # vertex, as RADV's command buffer (USER_SGPR 5)
        if "cube_inst" in got_vs:
            import json
            rv = radv_vs("cube_inst", tmp, "nonggc")
            vspv = os.path.join(tmp, "cube_inst_vs.spv")
            vrate = [o.replace(":instance", ":vertex") for o in CUBE_VI + INST_VI]
            cv = ours_listing(vspv, "cube_inst_vs_vrate", tmp, [*vrate, *NGG_RADV])
            ok = cv != rv
            bad += not ok
            print(f"[{'ok' if ok else 'FAIL'}]   control: cube_inst NGG VS with the attribute at vertex rate "
                  f"{'differs from' if ok else 'compares EQUAL to'} RADV's per-instance VS")
            for n in ("cube_inst", "cube_iid"):
                if n not in got_vs:
                    continue
                j = json.load(open(os.path.join(tmp, n + "_vs_ngg_radv.json"), encoding="utf-8"))
                kinds = [u["kind"] for u in j["user"]]
                ok = j["es_vgpr_comp_cnt"] == 3 and kinds[:3] == ["vb_table32", "vertex_offset", "start_instance"] \
                    and len(kinds) == 5
                bad += not ok
                print(f"[{'ok' if ok else 'FAIL'}]   {n}: ES_VGPR_COMP_CNT {j['es_vgpr_comp_cnt']}, user SGPRs "
                      f"{', '.join(kinds)} (RADV: 5, the start instance at GS_2 after the base vertex)")
    # Implicit LOD (sdk/PROPOSAL-mips-tiling.md step 3): texture() must not compare equal to
    # textureLod(..., 0); the instructions that tell them apart are printed (the implicit LOD needs
    # whole quads: s_wqm, and a sample without _lz).
    if "tri_tex" in got and "tri_tex_mip" in got:
        mip, lod0 = got["tri_tex_mip"][0], got["tri_tex"][1]
        ok = mip != lod0
        bad += not ok
        only = sorted(set(mip) ^ set(lod0))
        print(f"[{'ok' if ok else 'FAIL'}]   control: RADV's tri_tex_mip (texture()) vs our tri_tex "
              f"(textureLod 0) {'differ' if ok else 'compare EQUAL'}: in one only: {', '.join(only)}")
    # Controls: the comparison must see (1) another shader, (2) one modifier dropped.
    if len(got) >= 2:
        a, b = list(got)[:2]
        ok = got[a][0] != got[b][1]
        bad += not ok
        print(f"[{'ok' if ok else 'FAIL'}]   control: RADV's {a} vs our {b} {'differ' if ok else 'compare EQUAL'}")
    for n, (radv, ours) in got.items():
        i = next((k for k, l in enumerate(ours) if any(f" {f}" in l for f in FLAGS)), None)
        if i is None:
            continue
        cut = list(ours)
        cut[i] = " ".join(w for w in cut[i].split() if w not in FLAGS)
        ok = cut != radv
        bad += not ok
        print(f"[{'ok' if ok else 'FAIL'}]   control: {n} with the modifiers of instruction {i} dropped "
              f"{'differs' if ok else 'compares EQUAL'}")
        break
    # VS controls: another VS, and our VS with the 'done' modifier dropped from its exports
    # (the last two cases whose VS differ in source or vertex input: ui and ui_img share ui.vert)
    pairs = [(a, b) for a in got_vs for b in got_vs if list(got_vs).index(a) < list(got_vs).index(b)
             and CASES[a][2:] != CASES[b][2:]]
    if len(got_vs) >= 2 and not pairs:
        print(f"[info] no VS control: the cases {', '.join(got_vs)} share one vertex shader")
    if pairs:
        a, b = pairs[-1]
        ok = multiset(got_vs[a][0]) != multiset(got_vs[b][1])
        bad += not ok
        print(f"[{'ok' if ok else 'FAIL'}]   control: RADV's {a} VS vs our {b} VS {'differ' if ok else 'compare EQUAL'}")
    for n, (rv, ov) in got_vs.items():
        cut = [" ".join(w for w in l.split() if w != "done") if l.startswith("exp") else l for l in ov]
        ok = cut != ov and multiset(rv) != multiset(cut)
        bad += not ok
        print(f"[{'ok' if ok else 'FAIL'}]   control: {n} VS with 'done' dropped from its exports "
              f"{'differs' if ok else 'compares EQUAL'}")
        break
    print("--- all equal to RADV" if not bad else f"--- {bad} FAILED")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
