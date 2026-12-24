#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - pack a shader binary and its metadata into an .asb blob.

    asb_pack.py --code fill.bin --meta fill.json --out fill.asb
    asb_pack.py --elf fill_cl.co --kernel ariel_fill --args ptr,u32 --out fill_cl.asb [--cu-mode]
    (--args: the kernarg layout to check, a list of ptr (8 bytes), u32 and f32 (4 bytes))

The format is defined in sdk/include/ariel/shader.h. This tool computes
COMPUTE_PGM_RSRC1/2/3 on its own, from the field definitions in
sdk/include/ariel/compute.h (Mesa gfx10.json); the SDK loader recomputes them
in C and refuses the blob if the two disagree. In --elf mode the computed values
must also equal the ones LLVM wrote into the kernel descriptor: three
independent derivations of the same registers.

Metadata (JSON, --meta):
  name            short name (<= 27 bytes)
  target          "gfx1013" -> gfx_major 10, gfx_minor 1, stepping 3
  wave            32 or 64
  vgprs           VGPRs used (>= 1)
  sgprs           SGPRs used (informational)
  user_sgprs      COMPUTE_USER_DATA dwords -> s0.. (v1; in v2 it must match the table)
  tgid            subset of "xyz": workgroup ids enabled (SGPRs after the user SGPRs)
  tidig_comp_cnt  0: v0 = x, 1: + v1 = y, 2: + v2 = z
  block           [x, y, z] threads per workgroup
  lds             (v2 only) LDS bytes per workgroup, 0..65536; RSRC2.LDS_SIZE = align(lds, 512) / 512
                  (Mesa ac_shader_encode_lds_size, GFX10)
  v2 only (present "user" -> a version 2 blob):
  mode            RSRC1 mode bits: list of "float_mode=0xNN", "dx10_clamp", "ieee_mode",
                  "wgp_mode", "mem_ordered", "fwd_progress"
  user            user-SGPR table, in SGPR order: [{"kind": "addr64"|"u32"|"psb"|"kernarg",
                  "arg": byte offset in the argument block (addr64/u32)}]
  args            argument block size in bytes; arg_align its alignment

Resource tables (.asb v4, any stage; sdk/include/ariel/desc.h, shader.h): a "resources" object
  {"address32_hi": the constant the code was compiled with, "table_bytes": N,
   "bindings": [{"binding": B, "kind": "buffer"|"image"|"sampler", "count": C, "offset": O}]}
  and exactly one user entry {"kind": "table32", "arg": 8-aligned offset of the table's u64
  address in the argument block}. The layout is checked as ariel_resources_check() does
  (slot 16 / 64 / 16 bytes, alignment 16 / 32 / 16, inside the table, no overlap, unique
  bindings). The v4 header is 384 bytes, so the code starts at 512.

Vertex shaders of Phase 3 step 5 (.asb v5, sdk/PROPOSAL-cube.md 1A-3A): a VS whose user table has a
  {"kind": "vb_table32", "arg": 8-aligned offset of the vertex buffer table's u64 address} or a
  {"kind": "vertex_offset"} entry (the base vertex SGPR, no argument) is written as v5: the v4 layout
  (the resource section may be empty), then a vertex-input section at bytes 384..507 from the JSON
  "vertex_input" object {"address32_hi", "bindings": [{"binding", "stride"}], "attribs": [{"location",
  "binding", "format" (VkFormat name without VK_FORMAT_), "hw_format" (GFX10_FORMAT_*), "offset"}]},
  header CRC at 508, code at 512. Rules = the loader's (sdk/src/gfx.c ariel_vertex_layout_check()):
  vb_table32 iff attributes, vertex_offset with them, bindings dense from 0 and each read,
  an attribute "rate": "instance" -> bit 26 of its dword, with a {"kind": "start_instance"} entry right
  after vertex_offset and (es_)vgpr_comp_cnt 3 (sdk/PROPOSAL-instancing.md),
  32-bit-channel formats, dword-aligned offsets with the element inside the stride (stride 0 aside),
  unique ascending locations 0..31.

Vertex shaders on the NGG path (.asb v6, sdk/PROPOSAL-ngg.md): a VS whose JSON has "hw_stage": "ngg"
  (absent: the legacy hardware VS, v3..v5). The v5 layout (resource and vertex-input sections, either
  may be empty), then an NGG section at bytes 512..571, header CRC at 572, code at 768:
  hw_stage (1), the user-data base (8: user entries are SPI_SHADER_USER_DATA_GS_n = s8 + n),
  ES_VGPR_COMP_CNT, 0, then ten register values from the JSON "ngg" object, in this order:
  vgt_shader_stages_en, ge_cntl, vgt_gs_onchip_cntl, ge_max_output_per_subgroup, ge_ngg_subgrp_cntl,
  vgt_gs_instance_cnt, spi_shader_idx_format, vgt_primitiveid_en, ge_pc_alloc, spi_shader_pgm_rsrc4_gs.
  The last two depend on the device: the JSON keeps shaderc's values (RADV's for the reference
  device, compared by radv_cmp.py) and they are range-checked here, but the blob's words are written
  0; the loader fills them from the running device (ariel_vs_init(), sdk/PROPOSAL-ngg-late-alloc.md).
  rsrc1 / rsrc2 are SPI_SHADER_PGM_RSRC1_GS / RSRC2_GS: mode bits in the GS layout (MEM_ORDERED 25,
  FWD_PROGRESS 26, "wgp_mode" 27 = the mode the code was compiled for), "gs_vgpr_comp_cnt" at
  [30:29] (stage word 0), USER_SGPR, "es_vgpr_comp_cnt" at RSRC2 [17:16]; no LDS. Exactly one user
  entry {"kind": "ngg_lds_layout"} (one SGPR, no argument: the draw writes it 0). The register rules
  are the loader's (sdk/src/gfx.c ariel_gfx_desc_check()): a passthrough primitive shader, subgroup
  sizes consistent with each other and with GE_CNTL (the GFX10 VERT_GRP_SIZE = ES_VERTS - 5
  workaround), no GS instancing, no reserved bit.

Graphics stages (.asb v3, one blob per stage as the PS5 ships them): a --meta JSON with
"stage": "vs" or "ps" (written by tools/shaderc). Mode bits use the stage's RSRC1 layout
(MEM_ORDERED / FWD_PROGRESS move, no WGP_MODE); stage registers: VS vgpr_comp_cnt,
pos_exports, param_exports, param_mask; PS spi_ps_input_ena / _addr, col_format, num_interp,
z_format, input_mask, flat_mask (masks by generic location, sdk/PROPOSAL-texture.md).
The loader (sdk/src/gfx.c) recomputes RSRC1/2 and checks the stage rules.

--elf: an AMDHSA code object from clang/ld.lld (code object v5). Read from it:
  code            the whole .text, which must start at the kernel entry
                  (kernel descriptor kernel_code_entry_byte_offset; 256-byte aligned)
  counts          the NT_AMDGPU_METADATA note (msgpack): .vgpr_count, .sgpr_count,
                  .kernarg_segment_size/_align, .reqd_workgroup_size, .wavefront_size, ...
  registers       the 64-byte kernel descriptor (layout: LLVM AMDHSAKernelDescriptor.h):
                  RSRC1/2/3, kernel_code_properties -> the user-SGPR table in HSA order
                  (AMDGPUUsage "SGPR Register Set Up Order")
  LDS: from group_segment_fixed_size. The descriptor's RSRC2.LDS_SIZE must be 0 (AMDGPUUsage,
  GRANULATED_LDS_SIZE: "Must be 0. CP uses the rounded value from the dispatch packet"), so the
  three-way RSRC check compares it with that field masked; the blob carries the computed value.
  Refused: dynamic LDS (a __local pointer argument), scratch, dynamic stack, kernarg preload, dispatch/queue ptr, dispatch id,
  flat scratch init, private segment size, any data the code could address (sections other
  than the kernel descriptors), a kernarg layout other than --args.
  --cu-mode clears RSRC1.WGP_MODE (the step 4 WGP vs CU measurement); nothing else changes.
  --set KEY=VALUE / --name (graphics, with --meta): a variant of a compiled shader for a board check
  (phase3: the values PS5 binaries carry that our compiler does not emit); numeric fields only.

WGP_MODE is a property of the compiled code, not a switch (tests/perf/README/lds.md, "LDS"): ACO and
LLVM emit different waits around s_barrier for WGP and CU mode (AMDGPUUsage, memory model
GFX10: "In WGP wavefront execution mode ... explicit management of the per CU L0 caches is
required" for work-group synchronization; in CU mode it is not). The .asb parser cannot tell
which mode the code was compiled for, so the guarantee lives here, in the tool that writes blobs:
  - WGP_MODE comes only from the compiler: the shaderc JSON "mode" list (or the author of
    hand-written ISA, who is its compiler) or the LLVM kernel descriptor. No option sets it.
  - --cu-mode (WGP -> CU) is the one change allowed, and it is an inference, not a source
    statement: WGP-mode code keeps its extra waits/invalidations, which CU mode does not need.
    tests/plans/perf-lds.tests checks it on the board with LDS (lds-llvm-32k-cu, bit-exact).
  - CU -> WGP is never done: it would remove ordering the code relies on.
"""
import argparse
import json
import re
import struct
import sys
import zlib

MAGIC = 0x31425341          # "ASB1"
STAGE_COMPUTE = 1
HEADER_V1 = 128
HEADER_V2 = 208
CODE_OFFSET = 256           # ARIEL_ASB_CODE_ALIGN
MAX_USER = 16

# COMPUTE_PGM_RSRC1/2 fields (sdk/include/ariel/compute.h, Mesa gfx10.json)
RSRC1_VGPRS_MASK = 0x3F
RSRC1_SGPRS_MASK = 0xF << 6
RSRC1_MODE = {
    "dx10_clamp": 1 << 21,
    "ieee_mode": 1 << 23,
    "wgp_mode": 1 << 29,
    "mem_ordered": 1 << 30,
    "fwd_progress": 1 << 31,
}
RSRC1_FLOAT_MODE_SHIFT = 12
RSRC1_MODE_ALLOWED = (0xFF << RSRC1_FLOAT_MODE_SHIFT) | sum(RSRC1_MODE.values())
RSRC1_MODE_DEFAULT = RSRC1_MODE["dx10_clamp"] | RSRC1_MODE["mem_ordered"]   # v1, as RADV
RSRC2_SCRATCH_EN = 1 << 0
RSRC2_TGID = {"x": 1 << 7, "y": 1 << 8, "z": 1 << 9}
RSRC2_LDS_SHIFT = 15
RSRC2_LDS_MASK = 0x1FF << RSRC2_LDS_SHIFT
LDS_GRANULE = 512           # Mesa ac_shader_get_lds_alloc_granularity(), GFX7..GFX10
MAX_LDS = 64 * 1024         # Mesa ac_gpu_info.c lds_size_per_workgroup

# User-SGPR kinds (compute.h enum ariel_cs_user_kind; part of the format)
USER_KIND = {"psb": 1, "kernarg": 2, "u32": 3, "addr64": 4, "table32": 5, "vb_table32": 6, "vertex_offset": 7,
             "ngg_lds_layout": 8, "start_instance": 9}
USER_SIZE = {1: 4, 2: 2, 3: 1, 4: 2, 5: 1, 6: 1, 7: 1, 8: 1, 9: 1}
VS_ONLY_KINDS = (6, 7, 9)   # the step 5 entries and the start instance: a legacy VS that has one is v5
VI_INSTANCE = 1 << 26       # the attribute dword's bit 26: fetched per instance (sdk/PROPOSAL-instancing.md)
NGG_KIND = 8                # an NGG VS has exactly one (RADV's AC_UD_NGG_LDS_LAYOUT); nothing else may

# Resource tables (desc.h enum ariel_res_kind; part of the format), RADV's slot sizes / alignments
RES_KIND = {"buffer": 1, "image": 2, "sampler": 3}
RES_STRIDE = {1: 16, 2: 64, 3: 16}
RES_ALIGN = {1: 16, 2: 32, 3: 16}
RES_MAX = 16
MAX_TABLE = 65536
HEADER_V4 = 384
CODE_OFFSET_V4 = 512
HEADER_V5 = 512             # v4 + the vertex-input section; the code still starts at 512
HEADER_V6 = 576             # v5 + the NGG section (struct ariel_asb_header_v6 in shader.h)
CODE_OFFSET_V6 = 768

# Vertex input (.asb v5; sdk/include/ariel/shader.h, gfx.h struct ariel_vertex_layout): the formats of
# step 5, GFX10 buffer formats (Mesa gfx10-rsrc.json GFX10_FORMAT_*) -> (VkFormat name, bytes)
VI_FORMATS = {
    20: ("R32_UINT", 4), 21: ("R32_SINT", 4), 22: ("R32_SFLOAT", 4),
    62: ("R32G32_UINT", 8), 63: ("R32G32_SINT", 8), 64: ("R32G32_SFLOAT", 8),
    72: ("R32G32B32_UINT", 12), 73: ("R32G32B32_SINT", 12), 74: ("R32G32B32_SFLOAT", 12),
    75: ("R32G32B32A32_UINT", 16), 76: ("R32G32B32A32_SINT", 16), 77: ("R32G32B32A32_SFLOAT", 16),
}
VI_MAX_BINDINGS = 16
VI_MAX_ATTRIBS = 16
VI_MAX_STRIDE = 2048        # radv_physical_device.c maxVertexInputBindingStride
VI_MAX_OFFSET = 4095        # the attribute dword's offset field [25:14]
VI_MAX_LOCATION = 31        # its location field [31:27]

# Kernel descriptor (LLVM AMDHSAKernelDescriptor.h, offsets asserted there)
KD_BYTES = 64
KCP_PRIVATE_SEGMENT_BUFFER = 1 << 0
KCP_DISPATCH_PTR = 1 << 1
KCP_QUEUE_PTR = 1 << 2
KCP_KERNARG_SEGMENT_PTR = 1 << 3
KCP_DISPATCH_ID = 1 << 4
KCP_FLAT_SCRATCH_INIT = 1 << 5
KCP_PRIVATE_SEGMENT_SIZE = 1 << 6
KCP_WAVEFRONT_SIZE32 = 1 << 10
KCP_USES_DYNAMIC_STACK = 1 << 11
NT_AMDGPU_METADATA = 32     # LLVM BinaryFormat/ELF.h


def die(msg):
    sys.exit(f"asb_pack: {msg}")


def rsrc_for(m):
    """RSRC1/2/3 from the counts, the same rule as ariel_cs_rsrc() in sdk/src/compute.c."""
    granule = 8 if m["wave"] == 32 else 4           # Mesa radv_shader.c
    rsrc1 = ((m["vgprs"] - 1) // granule) & RSRC1_VGPRS_MASK
    rsrc1 |= m.get("mode_bits", RSRC1_MODE_DEFAULT)
    rsrc2 = (m["user_sgprs"] & 0x1F) << 1
    rsrc2 |= (m["tidig_comp_cnt"] & 0x3) << 11
    for axis in m["tgid"]:
        rsrc2 |= RSRC2_TGID[axis]
    rsrc2 |= ((m.get("lds", 0) + LDS_GRANULE - 1) // LDS_GRANULE) << RSRC2_LDS_SHIFT
    return rsrc1, rsrc2, 0


def parse_mode(names, table=None):
    table = table or RSRC1_MODE
    bits = 0
    for n in names:
        f = re.fullmatch(r"float_mode=(0x[0-9a-fA-F]+|\d+)", n)
        if f:
            v = int(f.group(1), 0)
            if v > 0xFF:
                die(f"float_mode {v:#x} > 0xff")
            bits |= v << RSRC1_FLOAT_MODE_SHIFT
        elif n in table:
            bits |= table[n]
        else:
            die(f"unknown mode bit {n!r}")
    return bits


# Graphics stages (.asb v3; sdk/include/ariel/gfx.h, Mesa gfx10.json SPI_SHADER_PGM_RSRC1_VS/_PS):
# FLOAT_MODE, DX10_CLAMP and IEEE_MODE as in compute; MEM_ORDERED / FWD_PROGRESS move; no WGP_MODE.
GFX_STAGE = {"vs": 2, "ps": 3}
GFX_MODE = {
    "vs": {"dx10_clamp": 1 << 21, "ieee_mode": 1 << 23, "mem_ordered": 1 << 27, "fwd_progress": 1 << 28},
    "ps": {"dx10_clamp": 1 << 21, "ieee_mode": 1 << 23, "mem_ordered": 1 << 25, "fwd_progress": 1 << 26},
    # SPI_SHADER_PGM_RSRC1_GS (Mesa gfx10.json): the NGG vertex shader; WGP_MODE is bit 27 here
    "ngg": {"dx10_clamp": 1 << 21, "ieee_mode": 1 << 23, "mem_ordered": 1 << 25, "fwd_progress": 1 << 26,
            "wgp_mode": 1 << 27},
}

# The NGG section's registers, in blob order (shader.h ARIEL_NGG_REG_*)
NGG_REGS = ["vgt_shader_stages_en", "ge_cntl", "vgt_gs_onchip_cntl", "ge_max_output_per_subgroup",
            "ge_ngg_subgrp_cntl", "vgt_gs_instance_cnt", "spi_shader_idx_format", "vgt_primitiveid_en",
            "ge_pc_alloc", "spi_shader_pgm_rsrc4_gs"]
NGG_USER_SGPR_BASE = 8      # radv_shader_args.c: "for merged shaders the user SGPRs start at 8"
# VGT_SHADER_STAGES_EN of an NGG passthrough VS (radv_emit_vgt_shader_config_gfx6(), gfx10.json):
# ES_EN [4:3] = ES_STAGE_REAL 2, PRIMGEN_EN [13], MAX_PRIMGRP_IN_WAVE [18:15] = 2, PRIMGEN_PASSTHRU_EN [25]
NGG_STAGES_EN = (2 << 3) | (1 << 13) | (2 << 15) | (1 << 25)
NGG_MIN_ESVERTS = 24 - 1 + 3    # ac_ngg_compute_subgroup_info(): min_esverts on GFX10, triangles
NGG_MAX_SUBGROUP = 256          # its max_workgroup_size (RADV passes 256)


def ngg_section(m, es_cnt):
    """Bytes 512..571 of a v6 header from the "ngg" object. Same rules as the NGG part of
    ariel_gfx_desc_check() in sdk/src/gfx.c; GE_PC_ALLOC and RSRC4_GS depend on the device: the JSON's
    values are range-checked, the blob's words are 0 and the loader fills them from the device
    (ariel_vs_init(), sdk/PROPOSAL-ngg-late-alloc.md 1A / 2A)."""
    n = m.get("ngg")
    if not isinstance(n, dict):
        die('"hw_stage": "ngg" without an "ngg" object')
    extra = set(n) - set(NGG_REGS) - {"subgroup", "user_sgpr_base"}
    if extra or set(NGG_REGS) - set(n):
        die(f"ngg object: unknown keys {sorted(extra)}, missing {sorted(set(NGG_REGS) - set(n))}")
    num = lambda x: int(x, 0) if isinstance(x, str) else int(x)
    r = {k: num(n[k]) for k in NGG_REGS}
    if any(v < 0 or v >> 32 for v in r.values()):
        die("ngg object: a register value is not 32 bits")
    if num(n.get("user_sgpr_base", NGG_USER_SGPR_BASE)) != NGG_USER_SGPR_BASE:
        die(f"ngg user_sgpr_base {n['user_sgpr_base']}: the merged stage's user SGPRs start at s{NGG_USER_SGPR_BASE}")
    if r["vgt_shader_stages_en"] != NGG_STAGES_EN:
        die(f"VGT_SHADER_STAGES_EN 0x{r['vgt_shader_stages_en']:08x}: an NGG passthrough VS is 0x{NGG_STAGES_EN:08x} "
            f"(ES_EN REAL, PRIMGEN_EN, PRIMGEN_PASSTHRU_EN, MAX_PRIMGRP_IN_WAVE 2)")
    oc = r["vgt_gs_onchip_cntl"]
    es, prims, inst = oc & 0x7FF, (oc >> 11) & 0x7FF, oc >> 22
    if not (NGG_MIN_ESVERTS <= es <= NGG_MAX_SUBGROUP and 1 <= prims <= es <= 3 * prims and inst == prims):
        die(f"VGT_GS_ONCHIP_CNTL 0x{oc:08x}: {es} vertices / {prims} primitives / {inst} instanced primitives per "
            f"subgroup (vertices {NGG_MIN_ESVERTS}..{NGG_MAX_SUBGROUP}, primitives <= vertices <= 3 * primitives, "
            f"one GS instance)")
    if "subgroup" in n and num(n["subgroup"]) != es:
        die(f"ngg subgroup {n['subgroup']} but VGT_GS_ONCHIP_CNTL has {es} vertices per subgroup")
    if r["ge_max_output_per_subgroup"] != es:
        die(f"GE_MAX_OUTPUT_PER_SUBGROUP {r['ge_max_output_per_subgroup']}: a VS outputs one vertex per input "
            f"vertex ({es})")
    if r["ge_ngg_subgrp_cntl"] != 1:
        die(f"GE_NGG_SUBGRP_CNTL 0x{r['ge_ngg_subgrp_cntl']:x}: PRIM_AMP_FACTOR 1, THDS_PER_SUBGRP 0 (1)")
    if r["vgt_gs_instance_cnt"] & ~(0x7F << 2):
        die(f"VGT_GS_INSTANCE_CNT 0x{r['vgt_gs_instance_cnt']:x}: ENABLE, EN_MAX_VERT_OUT_PER_GS_INSTANCE or a "
            f"reserved bit set (only CNT [8:2])")
    if r["spi_shader_idx_format"] != 1:
        die(f"SPI_SHADER_IDX_FORMAT {r['spi_shader_idx_format']}: IDX0 1COMP (1)")
    if r["vgt_primitiveid_en"]:
        die(f"VGT_PRIMITIVEID_EN 0x{r['vgt_primitiveid_en']:x}: 0 (no primitive id)")
    gc = r["ge_cntl"]
    want_vert = es - 5 if es != 256 else 256    # radv_emit_hw_ngg(): the GFX10 workaround
    if gc >> 18 or (gc & 0x1FF) != prims or ((gc >> 9) & 0x1FF) != want_vert:
        die(f"GE_CNTL 0x{gc:08x}: PRIM_GRP_SIZE {gc & 0x1FF} / VERT_GRP_SIZE {(gc >> 9) & 0x1FF} (expected {prims} / "
            f"{want_vert} = ES_VERTS_PER_SUBGRP - 5, the GFX10 workaround; no other bit)")
    if r["ge_pc_alloc"] >> 11:
        die(f"GE_PC_ALLOC 0x{r['ge_pc_alloc']:x}: bits above NUM_PC_LINES")
    if r["spi_shader_pgm_rsrc4_gs"] >> 23:
        die(f"SPI_SHADER_PGM_RSRC4_GS 0x{r['spi_shader_pgm_rsrc4_gs']:x}: bits above SPI_SHADER_LATE_ALLOC_GS")
    sec = struct.pack("<4I", 1, NGG_USER_SGPR_BASE, es_cnt, 0)
    device = {"ge_pc_alloc", "spi_shader_pgm_rsrc4_gs"}    # the loader's (ngg_check() refuses non-zero)
    sec += struct.pack("<10I", *(0 if k in device else r[k] for k in NGG_REGS))
    sec += struct.pack("<I", 0)
    assert len(sec) == 60
    return sec, f" ngg[{es}v/{prims}p, GE_CNTL 0x{gc:x}]"
HEADER_V3 = 240


def gfx_header(code, m):
    """A v3 header for a VS / PS (layout: struct ariel_asb_header_v3 in shader.h)."""
    st = m["stage"]
    major, minor, stepping = target_of(m["target"])
    if m["wave"] != 64:
        die("graphics stages: wave64 only (as RADV)")
    if not 1 <= m["vgprs"] <= 256:
        die("vgprs 1..256")
    hw = m.get("hw_stage", "legacy" if st == "vs" else None)
    if hw not in (("legacy", "ngg") if st == "vs" else (None,)):
        die(f"hw_stage {hw!r}: \"ngg\" or absent (the legacy VS), for a vertex shader only")
    ngg = hw == "ngg"
    mode = parse_mode(m.get("mode", []), GFX_MODE["ngg" if ngg else st])
    num = lambda k: int(m.get(k, 0), 0) if isinstance(m.get(k, 0), str) else int(m.get(k, 0))
    es_cnt = 0
    if st == "vs":
        # stage word 0: VGPR_COMP_CNT (legacy) / GS_VGPR_COMP_CNT (NGG); word 3: the generic
        # locations written (parameter i = the i-th set bit)
        if ngg and "vgpr_comp_cnt" in m or not ngg and ("gs_vgpr_comp_cnt" in m or "es_vgpr_comp_cnt" in m or "ngg" in m):
            die("vgpr_comp_cnt is the legacy VS's; gs_vgpr_comp_cnt / es_vgpr_comp_cnt / ngg are the NGG VS's")
        regs = [num("gs_vgpr_comp_cnt" if ngg else "vgpr_comp_cnt"), num("pos_exports"), num("param_exports"),
                num("param_mask")]
        es_cnt = num("es_vgpr_comp_cnt")
        if regs[0] > 3 or es_cnt > 3:
            die("vgpr_comp_cnt / gs_vgpr_comp_cnt / es_vgpr_comp_cnt 0..3")
        if ngg and m["vgprs"] < 6 + es_cnt:
            die(f"{m['vgprs']} VGPRs, but an NGG VS has its VertexID in v5 and ES_VGPR_COMP_CNT {es_cnt} loads "
                f"up to v{5 + es_cnt}")
        if regs[3] >> 32 or bin(regs[3]).count("1") != regs[2]:
            die(f"param_mask 0x{regs[3]:x} does not have param_exports = {regs[2]} bits")
    else:
        # stage words 5 / 6: the generic locations read (input i = the i-th set bit), the flat ones
        regs = [num("spi_ps_input_ena"), num("spi_ps_input_addr"), num("col_format"), num("num_interp"),
                num("z_format"), num("input_mask"), num("flat_mask")]
        if regs[5] >> 32 or bin(regs[5]).count("1") != regs[3]:
            die(f"input_mask 0x{regs[5]:x} does not have num_interp = {regs[3]} bits")
        if regs[6] & ~regs[5]:
            die(f"flat_mask 0x{regs[6]:x} is not inside input_mask 0x{regs[5]:x}")
    regs += [0] * (8 - len(regs))
    table, sgpr = [], 0
    for e in m.get("user", []):
        kind = USER_KIND.get(e["kind"])
        if kind not in (USER_KIND["u32"], USER_KIND["addr64"], USER_KIND["table32"]) + VS_ONLY_KINDS + (NGG_KIND,):
            die(f"graphics stages take u32 / addr64 / table32 / vb_table32 / vertex_offset / start_instance / "
                f"ngg_lds_layout user entries, not {e['kind']!r}")
        if kind == NGG_KIND and not ngg:
            die("ngg_lds_layout is an NGG vertex shader entry")
        if kind in VS_ONLY_KINDS and st != "vs":
            die(f"{e['kind']} is a vertex shader entry")
        table.append((kind, sgpr, e.get("arg", 0)))
        sgpr += USER_SIZE[kind]
    if table:
        check_table(table, m["args"], m.get("arg_align", 4), sgpr)
    if ngg and [k for k, _, _ in table].count(NGG_KIND) != 1:
        die("an NGG vertex shader has exactly one ngg_lds_layout user entry")
    res = parse_resources(m, table)
    v5 = any(k in VS_ONLY_KINDS for k, _, _ in table)
    vin = parse_vertex_input(m, table) if v5 or ngg else None
    if not v5 and "vertex_input" in m:
        die("vertex_input without a vb_table32 entry")
    if st == "vs":
        has_si = USER_KIND["start_instance"] in [k for k, _, _ in table]
        per_inst = bool(vin) and any(a[4] for a in vin[2])
        if per_inst and not has_si:
            die("a per-instance vertex attribute without a start_instance user entry")
        cnt = es_cnt if ngg else regs[0]
        if (per_inst or has_si) and cnt != 3:
            die(f"a start instance or per-instance attribute with {'es_vgpr_comp_cnt' if ngg else 'vgpr_comp_cnt'} "
                f"{cnt} (3 loads InstanceID)")
    # The loader's rule (sdk/src/gfx.c ariel_gfx_rsrc): wave64 VGPR granule 4, the stage's mode bits,
    # VS VGPR_COMP_CNT at bits 25:24; RSRC2.USER_SGPR.
    # NGG (ariel_gfx_rsrc, RSRC1_GS / RSRC2_GS): GS_VGPR_COMP_CNT at 30:29, ES_VGPR_COMP_CNT at RSRC2 17:16.
    rsrc1 = ((m["vgprs"] - 1) // 4) | mode | ((regs[0] << (29 if ngg else 24)) if st == "vs" else 0)
    rsrc2 = sgpr << 1 | (es_cnt << 16 if ngg else 0)
    name = m["name"].encode()
    if len(name) > 27:
        die("name longer than 27 bytes")
    ver = 6 if ngg else 5 if v5 else 4 if res else 3
    hbytes = {6: HEADER_V6, 5: HEADER_V5, 4: HEADER_V4, 3: HEADER_V3}[ver]
    ngg_sec, ngg_desc = ngg_section(m, es_cnt) if ngg else (b"", "")
    hdr = struct.pack(
        "<24I",
        MAGIC, ver, hbytes, GFX_STAGE[st],
        major, minor, stepping, 0,
        CODE_OFFSET_V6 if ver == 6 else CODE_OFFSET_V4 if ver >= 4 else CODE_OFFSET, len(code),
        zlib.crc32(code) & 0xFFFFFFFF, m["vgprs"],
        m.get("sgprs", 0), sgpr, 0, 0,
        0, 0, 0, 0,
        0, rsrc1, rsrc2, 0,
    )
    hdr += struct.pack("<4I", m.get("args", 0) if table else 0, m.get("arg_align", 4) if table else 0, len(table), 0)
    hdr += b"".join(struct.pack("<BBH", kd, sg, off) for kd, sg, off in table + [(0, 0, 0)] * (MAX_USER - len(table)))
    hdr += struct.pack("<8I", *regs)
    if res or v5 or ngg:
        hdr += res_section(res) if res else struct.pack("<4I", 0, 0, 0, 0) + bytes(8 * RES_MAX)
    hdr += struct.pack("<28s", name)
    if v5 or ngg:
        hdr += struct.pack("<I", 0) + vi_section(vin)
    if ngg:
        hdr += struct.pack("<I", 0) + ngg_sec
    hdr += struct.pack("<I", zlib.crc32(hdr) & 0xFFFFFFFF)
    assert len(hdr) == hbytes
    desc = (f"v{ver} {st.upper()} {m['name']} {m['target']} wave64 code={len(code)} B rsrc1=0x{rsrc1:08x} "
            f"rsrc2=0x{rsrc2:08x} user[{len(table)}] args={m.get('args', 0)} B stage_regs="
            + ",".join(f"0x{r:x}" for r in regs[:5]) + res_desc(res) + vi_desc(vin if v5 else None) + ngg_desc)
    return hdr, desc


def parse_vertex_input(m, table):
    """The "vertex_input" object of a v5 VS -> (address32_hi, [stride], [(location, binding, format,
    offset)]); without attributes (a VS that only reads gl_VertexIndex) (0, [], []). Same rule as
    ariel_vertex_layout_check() in sdk/src/gfx.c."""
    kinds = [k for k, _, _ in table]
    has_vb = USER_KIND["vb_table32"] in kinds
    v = m.get("vertex_input")
    if v is None:
        if has_vb:
            die("vb_table32 user entry without vertex_input")
        return 0, [], []
    if not has_vb:
        die("vertex_input without a vb_table32 user entry")
    if USER_KIND["vertex_offset"] not in kinds:
        die("vertex attributes without a vertex_offset user entry (the fetch index is VertexID + it)")
    num = lambda x: int(x, 0) if isinstance(x, str) else int(x)
    hi = num(v["address32_hi"])
    if not hi or hi > 0xFFFFFFFF:
        die(f"vertex_input address32_hi {hi:#x}")
    bl, al = v.get("bindings", []), v.get("attribs", [])
    if not 1 <= len(bl) <= VI_MAX_BINDINGS or not 1 <= len(al) <= VI_MAX_ATTRIBS:
        die(f"{len(bl)} vertex bindings (1..{VI_MAX_BINDINGS}), {len(al)} attributes (1..{VI_MAX_ATTRIBS})")
    strides = []
    for i, b in enumerate(bl):
        st = num(b["stride"])
        if num(b["binding"]) != i:
            die(f"vertex bindings must be listed densely from 0 (entry {i} is binding {b['binding']})")
        if st % 4 or st > VI_MAX_STRIDE:
            die(f"vertex binding {i}: stride {st} (a multiple of 4, at most {VI_MAX_STRIDE})")
        strides.append(st)
    out, used, last = [], set(), -1
    for a in al:
        loc, bi, fmt, off = num(a["location"]), num(a["binding"]), num(a["hw_format"]), num(a["offset"])
        if fmt not in VI_FORMATS or VI_FORMATS[fmt][0] != a.get("format"):
            die(f"vertex attribute {loc}: format {a.get('format')!r} / GFX10 format {fmt}: not a known "
                f"32-bit-channel pair")
        if not last < loc <= VI_MAX_LOCATION:
            die(f"vertex attribute locations must be unique, ascending, 0..{VI_MAX_LOCATION} ({loc} after {last})")
        if bi >= len(strides):
            die(f"vertex attribute {loc}: binding {bi} not declared")
        if off % 4 or off > VI_MAX_OFFSET or (strides[bi] and off + VI_FORMATS[fmt][1] > strides[bi]):
            die(f"vertex attribute {loc}: offset {off} (a multiple of 4, at most {VI_MAX_OFFSET}, the element "
                f"inside the {strides[bi]}-byte stride)")
        rate = a.get("rate", "vertex")
        if rate not in ("vertex", "instance"):
            die(f"vertex attribute {loc}: rate {rate!r} (vertex or instance)")
        last = loc
        used.add(bi)
        out.append((loc, bi, fmt, off, rate == "instance"))
    if used != set(range(len(strides))):
        die(f"vertex bindings {sorted(set(range(len(strides))) - used)} have no attribute")
    return hi, strides, out


def vi_section(vin):
    """Bytes 384..507 of a v5 header (struct ariel_asb_header_v5 in shader.h). Attribute dword =
    the PS5's field positions: binding [4:0], GFX10 format [13:5], offset [25:14]; bit 26 (the PS5
    dword's fetch-index flag) = 1 for a per-instance attribute (sdk/PROPOSAL-instancing.md 3A); the
    location in [31:27] is Ariel's own."""
    hi, strides, attribs = vin
    sec = struct.pack("<4I", hi, len(strides), len(attribs), 0)
    sec += struct.pack("<16H", *(strides + [0] * (VI_MAX_BINDINGS - len(strides))))
    words = [bi | (fmt << 5) | (off << 14) | (VI_INSTANCE if inst else 0) | (loc << 27)
             for loc, bi, fmt, off, inst in attribs]
    sec += struct.pack("<16I", *(words + [0] * (VI_MAX_ATTRIBS - len(words))))
    sec += struct.pack("<3I", 0, 0, 0)
    assert len(sec) == 124
    return sec


def vi_desc(vin):
    if not vin:
        return ""
    hi, strides, attribs = vin
    if not attribs:
        return " vertex_offset"
    return (" vb=[" + " ".join(f"b{i}/{s}" for i, s in enumerate(strides)) + "] attribs=[" +
            " ".join(f"l{loc}=b{bi}+{off}:{VI_FORMATS[fmt][0]}" + ("/inst" if inst else "")
                     for loc, bi, fmt, off, inst in attribs) + "]")


def check_table(user, arg_bytes, arg_align, user_sgprs):
    """Same rule as ariel_cs_abi_check() in sdk/src/compute.c."""
    if not 1 <= len(user) <= MAX_USER:
        die(f"user table has {len(user)} entries (1..{MAX_USER})")
    if arg_bytes % 4 or arg_bytes > 4096:
        die(f"argument block of {arg_bytes} bytes (multiple of 4, max 4096)")
    if arg_align <= 0 or arg_align & (arg_align - 1) or arg_align > 256:
        die(f"argument alignment {arg_align} (power of two, max 256)")
    nxt = 0
    for i, (kind, sgpr, off) in enumerate(user):
        if sgpr != nxt:
            die(f"user entry {i} at s{sgpr}, expected s{nxt}")
        n = USER_SIZE[kind]
        if kind in (USER_KIND["u32"], USER_KIND["addr64"]):
            if off % 4 or off + 4 * n > arg_bytes:
                die(f"user entry {i}: argument [{off}, +{4 * n}) outside the {arg_bytes}-byte block")
        elif kind in (USER_KIND["table32"], USER_KIND["vb_table32"]):
            if off % 8 or off + 8 > arg_bytes:
                die(f"user entry {i}: table address [{off}, +8) not 8-aligned or outside the {arg_bytes}-byte block")
        elif off:
            die(f"user entry {i}: arg_offset on a kind that takes none")
        nxt += n
    kinds = [k for k, _, _ in user]
    if any(kinds.count(USER_KIND[k]) > 1 for k in ("kernarg", "psb", "table32", "vb_table32", "vertex_offset",
                                                    "ngg_lds_layout", "start_instance")):
        die("more than one kernarg / psb / table32 / vb_table32 / vertex_offset / ngg_lds_layout / start_instance "
            "entry")
    for i, k in enumerate(kinds):      # RADV's vertex group: the start instance right after the base vertex
        if k == USER_KIND["start_instance"] and (not i or kinds[i - 1] != USER_KIND["vertex_offset"]):
            die(f"user entry {i}: start_instance not right after vertex_offset")
    if nxt != user_sgprs:
        die(f"user table covers {nxt} SGPRs, shader has {user_sgprs}")


def parse_resources(m, table):
    """The "resources" object -> (address32_hi, table_bytes, [(binding, kind, count, offset)]), or None.
    Same rule as ariel_resources_check() in sdk/src/desc.c; a table32 user entry iff resources."""
    has_t32 = any(k == USER_KIND["table32"] for k, _, _ in table)
    r = m.get("resources")
    if r is None:
        if has_t32:
            die("table32 user entry without resources")
        return None
    if not has_t32:
        die("resources without a table32 user entry")
    num = lambda v: int(v, 0) if isinstance(v, str) else int(v)
    hi, size, bl = num(r["address32_hi"]), num(r["table_bytes"]), r["bindings"]
    if not hi or hi > 0xFFFFFFFF:
        die(f"address32_hi {hi:#x}")
    if not size or size % 16 or size > MAX_TABLE:
        die(f"table_bytes {size} (multiple of 16, 16..{MAX_TABLE})")
    if not 1 <= len(bl) <= RES_MAX:
        die(f"{len(bl)} bindings (1..{RES_MAX})")
    out = []
    for b in bl:
        kind = RES_KIND.get(b["kind"])
        if kind is None:
            die(f"binding {b['binding']}: unknown kind {b['kind']!r}")
        bi, cnt, off = num(b["binding"]), num(b.get("count", 1)), num(b["offset"])
        if not 0 <= bi <= 255 or not 1 <= cnt <= 0xFFFF:
            die(f"binding {bi}: binding 0..255, count 1..65535")
        if off % RES_ALIGN[kind]:
            die(f"binding {bi}: offset {off} not {RES_ALIGN[kind]}-byte aligned")
        end = off + cnt * RES_STRIDE[kind]
        if end > size:
            die(f"binding {bi}: [{off}, {end}) outside the {size}-byte table")
        for ob, ok, oc, oo in out:
            if ob == bi:
                die(f"binding {bi} listed twice")
            if off < oo + oc * RES_STRIDE[ok] and oo < end:
                die(f"bindings {ob} and {bi} overlap")
        out.append((bi, kind, cnt, off))
    return hi, size, out


def res_section(res):
    hi, size, out = res
    sec = struct.pack("<4I", hi, size, len(out), 0)
    sec += b"".join(struct.pack("<BBHI", *e) for e in out + [(0, 0, 0, 0)] * (RES_MAX - len(out)))
    return sec


def res_desc(res):
    if not res:
        return ""
    names = {v: k for k, v in RES_KIND.items()}
    hi, size, out = res
    return (f" table={size} B @0x{hi:08x}_xxxxxxxx [" +
            " ".join(f"b{b}={names[k]}" + (f"[{c}]" if c > 1 else "") + f"@{o}" for b, k, c, o in out) + "]")


def target_of(s):
    t = re.fullmatch(r"gfx(\d+)(\d)([0-9a-f])", s)
    if not t:
        die(f"bad target {s!r}")
    return int(t.group(1)), int(t.group(2)), int(t.group(3), 16)


# ---- minimal msgpack decoder (the AMDGPU metadata note; the image has no msgpack module) ----
# Spec: https://github.com/msgpack/msgpack/blob/master/spec.md. Only the types LLVM's
# msgpack writer can emit for this note; anything else is refused.
def mp_decode(b):
    def rd(p):
        t = b[p]
        if t <= 0x7F:
            return t, p + 1
        if 0x80 <= t <= 0x8F:
            return rd_map(p + 1, t & 0x0F)
        if 0x90 <= t <= 0x9F:
            return rd_arr(p + 1, t & 0x0F)
        if 0xA0 <= t <= 0xBF:
            n = t & 0x1F
            return b[p + 1:p + 1 + n].decode(), p + 1 + n
        if t >= 0xE0:
            return t - 0x100, p + 1
        if t == 0xC0:
            return None, p + 1
        if t in (0xC2, 0xC3):
            return t == 0xC3, p + 1
        simple = {0xCC: "<B", 0xCD: "<H", 0xCE: "<I", 0xCF: "<Q", 0xD0: "<b", 0xD1: "<h", 0xD2: "<i", 0xD3: "<q"}
        if t in simple:
            fmt = ">" + simple[t][1]
            n = struct.calcsize(fmt)
            return struct.unpack_from(fmt, b, p + 1)[0], p + 1 + n
        if t in (0xD9, 0xDA, 0xDB):
            ln = {0xD9: ">B", 0xDA: ">H", 0xDB: ">I"}[t]
            k = struct.calcsize(ln)
            n = struct.unpack_from(ln, b, p + 1)[0]
            q = p + 1 + k
            return b[q:q + n].decode(), q + n
        if t in (0xDC, 0xDD):
            ln = ">H" if t == 0xDC else ">I"
            return rd_arr(p + 1 + struct.calcsize(ln), struct.unpack_from(ln, b, p + 1)[0])
        if t in (0xDE, 0xDF):
            ln = ">H" if t == 0xDE else ">I"
            return rd_map(p + 1 + struct.calcsize(ln), struct.unpack_from(ln, b, p + 1)[0])
        die(f"metadata: msgpack type 0x{t:02x} not supported")

    def rd_arr(p, n):
        out = []
        for _ in range(n):
            v, p = rd(p)
            out.append(v)
        return out, p

    def rd_map(p, n):
        out = {}
        for _ in range(n):
            k, p = rd(p)
            v, p = rd(p)
            out[k] = v
        return out, p

    v, end = rd(0)
    if end != len(b):
        die(f"metadata: {len(b) - end} trailing bytes after the msgpack document")
    return v


def from_elf(path, kernel, argsig, cu_mode):
    from elftools.elf.elffile import ELFFile        # python3-pyelftools, in the image

    f = open(path, "rb")
    elf = ELFFile(f)
    if elf["e_machine"] != "EM_AMDGPU" or elf.elfclass != 64 or not elf.little_endian:
        die(f"{path}: not a 64-bit little-endian AMDGPU ELF")

    # --- metadata note ---
    meta = None
    for sec in elf.iter_sections():
        if sec["sh_type"] != "SHT_NOTE":
            continue
        for note in sec.iter_notes():
            if note["n_name"] == "AMDGPU" and note["n_type"] == NT_AMDGPU_METADATA:
                desc = note["n_descdata"]
                meta = mp_decode(desc if isinstance(desc, bytes) else desc.encode("latin-1"))
    if meta is None:
        die(f"{path}: no NT_AMDGPU_METADATA note")
    t = re.fullmatch(r"amdgcn-amd-amdhsa--(gfx[0-9a-f]+)", meta.get("amdhsa.target", ""))
    if not t:
        die(f"unsupported target {meta.get('amdhsa.target')!r} (target features are not supported)")
    target = t.group(1)
    ks = [k for k in meta.get("amdhsa.kernels", []) if k.get(".name") == kernel]
    if len(ks) != 1:
        die(f"kernel {kernel!r}: {len(ks)} matches in the metadata")
    k = ks[0]

    # --- symbols: the kernel descriptor and the entry ---
    symtab = elf.get_section_by_name(".symtab")
    syms = {s.name: s for s in symtab.iter_symbols()}
    kd_sym = syms.get(k[".symbol"])
    if kd_sym is None or kd_sym["st_size"] != KD_BYTES or kd_sym["st_info"]["type"] != "STT_OBJECT":
        die(f"kernel descriptor symbol {k['.symbol']!r} missing or not a 64-byte object")
    kd_sec = elf.get_section(kd_sym["st_shndx"])
    kd_off = kd_sym["st_value"] - kd_sec["sh_addr"]
    kd = kd_sec.data()[kd_off:kd_off + KD_BYTES]
    (group_size, private_size, kernarg_size, res0, entry_off) = struct.unpack_from("<III4sq", kd, 0)
    res1 = kd[24:44]
    rsrc3, rsrc1, rsrc2, kcp, preload = struct.unpack_from("<IIIHH", kd, 44)
    res3 = kd[60:64]
    if any(res0) or any(res1) or any(res3):
        die("kernel descriptor reserved bytes are not zero")
    entry = kd_sym["st_value"] + entry_off
    fn = syms.get(kernel)
    if fn is None or fn["st_info"]["type"] != "STT_FUNC" or fn["st_value"] != entry:
        die(f"kernel entry 0x{entry:x} is not the function symbol {kernel!r}")

    # --- code: the whole .text, entry at its start ---
    text = elf.get_section_by_name(".text")
    if text is None or text["sh_addr"] != entry:
        die(f"kernel entry 0x{entry:x} is not the start of .text")
    if entry % CODE_OFFSET:
        die(f"kernel entry 0x{entry:x} is not {CODE_OFFSET}-byte aligned")
    code = text.data()
    # The loader copies only .text, so nothing else may be addressable by the code:
    # every other allocated section must be ELF bookkeeping or kernel descriptors.
    n_kd = sum(1 for s in syms.values() if s.name.endswith(".kd") and s["st_info"]["type"] == "STT_OBJECT")
    for sec in elf.iter_sections():
        if not sec["sh_flags"] & 0x2 or sec.name == ".text" or sec["sh_size"] == 0:      # SHF_ALLOC
            continue
        if sec.name in (".note", ".dynsym", ".gnu.hash", ".hash", ".dynstr", ".dynamic", ".relro_padding"):
            continue
        if sec.name == ".rodata" and sec["sh_size"] == KD_BYTES * n_kd:
            continue
        die(f"section {sec.name} ({sec['sh_size']} bytes) could hold data the code addresses; not supported")
    if elf.get_section_by_name(".rela.dyn") or elf.get_section_by_name(".rel.dyn"):
        die("dynamic relocations present; not supported")

    # --- checks: everything the loader does not support is refused here ---
    wave = k[".wavefront_size"]
    if wave not in (32, 64) or bool(kcp & KCP_WAVEFRONT_SIZE32) != (wave == 32):
        die(f"wave size: metadata {wave}, descriptor WAVEFRONT_SIZE32={bool(kcp & KCP_WAVEFRONT_SIZE32)}")
    if group_size != k[".group_segment_fixed_size"]:
        die(f"LDS: descriptor {group_size} B, metadata {k['.group_segment_fixed_size']} B")
    if group_size > MAX_LDS:
        die(f"LDS {group_size} B > {MAX_LDS} B per workgroup")
    if rsrc2 & RSRC2_LDS_MASK:
        die(f"descriptor RSRC2.LDS_SIZE is {(rsrc2 & RSRC2_LDS_MASK) >> RSRC2_LDS_SHIFT}, AMDGPUUsage says it must be 0")
    if any(a.get(".value_kind") == "dynamic_shared_pointer" for a in k.get(".args", [])):
        die("dynamic LDS (a __local pointer argument) not supported")
    if private_size or k[".private_segment_fixed_size"] or rsrc2 & RSRC2_SCRATCH_EN:
        die("scratch (private segment) not supported yet")
    if kcp & KCP_USES_DYNAMIC_STACK or k.get(".uses_dynamic_stack"):
        die("dynamic stack not supported")
    if preload:
        die(f"kernarg preload 0x{preload:x} not supported")
    allowed_kcp = KCP_PRIVATE_SEGMENT_BUFFER | KCP_KERNARG_SEGMENT_PTR | KCP_WAVEFRONT_SIZE32
    if kcp & ~allowed_kcp:
        die(f"kernel_code_properties 0x{kcp:04x}: SGPR inputs other than private segment buffer "
            f"and kernarg pointer are not supported")
    if kernarg_size != k[".kernarg_segment_size"]:
        die(f"kernarg size: descriptor {kernarg_size}, metadata {k['.kernarg_segment_size']}")
    if kernarg_size and not kcp & KCP_KERNARG_SEGMENT_PTR:
        die("kernel has arguments but no kernarg pointer")
    rq = k.get(".reqd_workgroup_size")
    if not rq or len(rq) != 3:
        die("kernel needs reqd_work_group_size (the workgroup size goes into the blob)")
    if rq[0] * rq[1] * rq[2] > k.get(".max_flat_workgroup_size", 1024):
        die("reqd_workgroup_size larger than max_flat_workgroup_size")
    if bool(rsrc1 & RSRC1_MODE["wgp_mode"]) != bool(k.get(".workgroup_processor_mode", 0)):
        die("RSRC1.WGP_MODE disagrees with .workgroup_processor_mode")

    # --- the argument block layout must be the one the caller will build ---
    if argsig is not None:
        # u32 and f32 are both 4-byte by_value: only .type_name (clang -cl-kernel-arg-info)
        # tells them apart, so it is required
        want = {"ptr": (8, "global_buffer"), "u32": (4, "by_value"), "f32": (4, "by_value")}
        type_ok = {"ptr": lambda t: t.endswith("*"), "u32": lambda t: t in ("uint", "unsigned int"),
                   "f32": lambda t: t == "float"}
        off = 0
        got = k.get(".args", [])
        if len(got) != len(argsig):
            die(f"kernel has {len(got)} arguments, --args says {len(argsig)}")
        for i, (a, s) in enumerate(zip(got, argsig)):
            size, vk = want[s]
            off = (off + size - 1) // size * size
            if (a[".offset"], a[".size"], a[".value_kind"]) != (off, size, vk):
                die(f"argument {i}: offset {a['.offset']} size {a['.size']} {a['.value_kind']}, "
                    f"expected {off} {size} {vk} ({s})")
            if ".type_name" not in a:
                die(f"argument {i}: no .type_name in the metadata (compile with -cl-kernel-arg-info)")
            if not type_ok[s](a[".type_name"]):
                die(f"argument {i}: type {a['.type_name']!r}, expected {s}")
            off += size

    # --- user-SGPR table in HSA order (AMDGPUUsage "SGPR Register Set Up Order") ---
    user, sgpr = [], 0
    if kcp & KCP_PRIVATE_SEGMENT_BUFFER:
        user.append((USER_KIND["psb"], sgpr, 0))
        sgpr += 4
    if kcp & KCP_KERNARG_SEGMENT_PTR:
        user.append((USER_KIND["kernarg"], sgpr, 0))
        sgpr += 2
    user_sgprs = (rsrc2 >> 1) & 0x1F
    if sgpr != user_sgprs:
        die(f"RSRC2.USER_SGPR {user_sgprs}, kernel_code_properties imply {sgpr}")

    # VGPRs: AMDGPUUsage defines the descriptor's GRANULATED_WORKITEM_VGPR_COUNT as
    # ceil(vgprs_used / 4) - 1 (wave64), i.e. the metadata's .vgpr_count. LLVM 22 does not always
    # do that: when LDS limits occupancy it sets .amdhsa_next_free_vgpr to what that occupancy
    # allows (seen: .vgpr_count 5, descriptor 104, with 32 KiB of LDS). The descriptor is what
    # the HSA runtime programs, so it wins when it allocates more; never when it allocates less.
    gran = 8 if wave == 32 else 4
    kd_vgprs = ((rsrc1 & RSRC1_VGPRS_MASK) + 1) * gran
    vgprs = k[".vgpr_count"]
    if kd_vgprs < vgprs:
        die(f"descriptor allocates {kd_vgprs} VGPRs, metadata says the kernel uses {vgprs}")
    if (vgprs - 1) // gran != (kd_vgprs - 1) // gran:
        print(f"asb_pack: note: metadata .vgpr_count {vgprs}, descriptor allocates {kd_vgprs}; "
              f"using the descriptor's")
        vgprs = kd_vgprs
    tidig = (rsrc2 >> 11) & 3
    m = {
        "name": kernel + ("-cu" if cu_mode else ""),
        "target": target,
        "wave": wave,
        "vgprs": vgprs,
        "sgprs": k[".sgpr_count"],
        "user_sgprs": user_sgprs,
        "tgid": "".join(a for a in "xyz" if rsrc2 & RSRC2_TGID[a]),
        "tidig_comp_cnt": tidig,
        "block": list(rq),
        "mode_bits": rsrc1 & RSRC1_MODE_ALLOWED,
        "lds": group_size,
        "table": user,
        "args": kernarg_size,
        "arg_align": k[".kernarg_segment_align"],
    }
    # Three derivations must agree: LLVM's descriptor, this tool's rule (and later the loader's).
    mine = rsrc_for(m)
    mine = (mine[0], mine[1] & ~RSRC2_LDS_MASK, mine[2])     # LLVM leaves LDS_SIZE to the loader
    if mine != (rsrc1, rsrc2, rsrc3):
        die(f"RSRC from the counts 0x{mine[0]:08x}/0x{mine[1]:08x}/0x{mine[2]:08x} != kernel descriptor "
            f"0x{rsrc1:08x}/0x{rsrc2:08x}/0x{rsrc3:08x}: a field the SDK does not model")
    if cu_mode:
        if not m["mode_bits"] & RSRC1_MODE["wgp_mode"]:
            die("--cu-mode: the kernel is already compiled for CU mode")
        m["mode_bits"] &= ~RSRC1_MODE["wgp_mode"]
    print(f"asb_pack: {path}: kernel {kernel}: descriptor rsrc1=0x{rsrc1:08x} rsrc2=0x{rsrc2:08x} "
          f"rsrc3=0x{rsrc3:08x} kcp=0x{kcp:04x} kernarg={kernarg_size} B LDS={group_size} B; .text {len(code)} B")
    return code, m


def from_json(code_path, meta_path):
    code = open(code_path, "rb").read()
    m = json.load(open(meta_path, encoding="utf-8"))
    if "user" in m:
        m["mode_bits"] = parse_mode(m.get("mode", []))
        table, sgpr = [], 0
        for e in m["user"]:
            kind = USER_KIND.get(e["kind"])
            if kind is None:
                die(f"unknown user kind {e['kind']!r}")
            if kind in VS_ONLY_KINDS + (NGG_KIND,):
                die(f"{e['kind']} is a vertex shader entry, not for compute")
            table.append((kind, sgpr, e.get("arg", 0)))
            sgpr += USER_SIZE[kind]
        m["table"] = table
        if m.setdefault("user_sgprs", sgpr) != sgpr:
            die(f"user_sgprs {m['user_sgprs']} but the table covers {sgpr}")
    return code, m


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--code", help="raw code (.text) as produced by llvm-objcopy -O binary")
    ap.add_argument("--meta", help="metadata JSON (with --code)")
    ap.add_argument("--elf", help="AMDHSA code object (clang -target amdgcn-amd-amdhsa)")
    ap.add_argument("--kernel", help="kernel name in the code object (with --elf)")
    ap.add_argument("--args", help="expected kernarg layout, e.g. ptr,u32,f32 (with --elf)")
    ap.add_argument("--cu-mode", action="store_true", help="WGP-compiled code run in CU mode: clear RSRC1.WGP_MODE (with --elf; inferred safe, never the reverse)")
    ap.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                    help="test variants only (with --meta, graphics stages): override one numeric metadata field, "
                         "e.g. ngg.vgt_gs_instance_cnt=0; never the mode list (WGP_MODE is the compiler's)")
    ap.add_argument("--name", help="with --set: the variant's blob name")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    if a.elf:
        if a.code or a.meta or not a.kernel:
            die("--elf needs --kernel and excludes --code/--meta")
        sig = a.args.split(",") if a.args else None
        if sig and set(sig) - {"ptr", "u32", "f32"}:
            die("--args: ptr, u32 and f32 only")
        code, m = from_elf(a.elf, a.kernel, sig, a.cu_mode)
    else:
        if not (a.code and a.meta) or a.kernel or a.args or a.cu_mode:
            die("--code needs --meta; --kernel/--args/--cu-mode are for --elf")
        m = json.load(open(a.meta, encoding="utf-8"))
        if (a.set or a.name) and m.get("stage") not in GFX_STAGE:
            die("--set / --name are for graphics stages (--meta with a stage)")
        # A variant of a compiled shader for a board check: the packer's and the loader's rules still
        # apply to the result. The mode list cannot be changed here (shader.h: WGP_MODE is a property
        # of the code).
        for kv in a.set:
            key, eq, val = kv.partition("=")
            obj, parts = m, key.split(".")
            for p in parts[:-1]:
                obj = obj.get(p) if isinstance(obj, dict) else None
            if not eq or not isinstance(obj, dict) or parts[-1] not in obj or isinstance(obj[parts[-1]], (list, dict)):
                die(f"--set {kv}: KEY=VALUE with KEY an existing numeric field of the metadata (not the mode list)")
            try:
                obj[parts[-1]] = int(val, 0)
            except ValueError:
                die(f"--set {kv}: the value is not a number")
        if a.name:
            m["name"] = a.name
        if m.get("stage") in GFX_STAGE:
            code = open(a.code, "rb").read()
            if not code or len(code) % 4:
                die(f"code size {len(code)} is 0 or not a multiple of 4")
            hdr, desc = gfx_header(code, m)
            off = CODE_OFFSET_V6 if len(hdr) == HEADER_V6 else CODE_OFFSET_V4 if len(hdr) >= HEADER_V4 else CODE_OFFSET
            with open(a.out, "wb") as f:
                f.write(hdr + b"\0" * (off - len(hdr)) + code)
            print(f"asb_pack: {a.out}: {desc}")
            return
        if "stage" in m:
            die(f"stage {m['stage']!r}: vs or ps (compute blobs have no stage field)")
        code, m = from_json(a.code, a.meta)

    if not code or len(code) % 4:
        die(f"code size {len(code)} is 0 or not a multiple of 4")
    major, minor, stepping = target_of(m["target"])
    if m["wave"] not in (32, 64):
        die("wave must be 32 or 64")
    if not 1 <= m["vgprs"] <= 256 or not 0 <= m["user_sgprs"] <= 16 or m["tidig_comp_cnt"] not in (0, 1, 2):
        die("vgprs 1..256, user_sgprs 0..16, tidig_comp_cnt 0..2")
    if set(m["tgid"]) - set("xyz"):
        die("tgid must be a subset of 'xyz'")
    bx, by, bz = m["block"]
    if not 1 <= bx * by * bz <= 1024:
        die("workgroup must have 1..1024 threads")
    name = m["name"].encode()
    if len(name) > 27:
        die("name longer than 27 bytes")
    v2 = "table" in m
    res = parse_resources(m, m.get("table", []))
    v4 = res is not None
    lds = m.get("lds", 0)
    if not 0 <= lds <= MAX_LDS:
        die(f"lds {lds} B outside 0..{MAX_LDS}")
    if lds and not v2:
        die("lds needs a v2 blob (a user table)")
    if v2:
        if m["mode_bits"] & ~RSRC1_MODE_ALLOWED:
            die(f"mode bits 0x{m['mode_bits']:08x} outside the allowed list")
        check_table(m["table"], m["args"], m.get("arg_align", 4), m["user_sgprs"])

    rsrc1, rsrc2, rsrc3 = rsrc_for(m)
    tgid_mask = sum({"x": 1, "y": 2, "z": 4}[c] for c in set(m["tgid"]))
    ver, hbytes = (4, HEADER_V4) if v4 else (2, HEADER_V2) if v2 else (1, HEADER_V1)
    hdr = struct.pack(
        "<24I",
        MAGIC, ver, hbytes, STAGE_COMPUTE,
        major, minor, stepping, 1 if m["wave"] == 32 else 0,
        CODE_OFFSET_V4 if v4 else CODE_OFFSET, len(code), zlib.crc32(code) & 0xFFFFFFFF, m["vgprs"],
        m.get("sgprs", 0), m["user_sgprs"], lds, 0,
        bx, by, bz, tgid_mask,
        m["tidig_comp_cnt"], rsrc1, rsrc2, rsrc3,
    )
    if v2:
        hdr += struct.pack("<4I", m["args"], m.get("arg_align", 4), len(m["table"]), 0)
        table = list(m["table"]) + [(0, 0, 0)] * (MAX_USER - len(m["table"]))
        hdr += b"".join(struct.pack("<BBH", kd, sg, off) for kd, sg, off in table)
    if v4:
        hdr += struct.pack("<8I", *([0] * 8)) + res_section(res)
    hdr += struct.pack("<28s", name)
    hdr += struct.pack("<I", zlib.crc32(hdr) & 0xFFFFFFFF)     # header_crc32 over every byte before it
    assert len(hdr) == hbytes
    with open(a.out, "wb") as f:
        f.write(hdr + b"\0" * ((CODE_OFFSET_V4 if v4 else CODE_OFFSET) - len(hdr)) + code)
    names = {v: k for k, v in USER_KIND.items()}
    tab = " ".join(f"s{sg}={names[kd]}" + (f"@{off}" if kd in (3, 4, 5) else "") for kd, sg, off in m.get("table", []))
    print(f"asb_pack: {a.out}: v{ver} {m['name']} {m['target']} wave{m['wave']} code={len(code)} B "
          f"rsrc1=0x{rsrc1:08x} rsrc2=0x{rsrc2:08x} rsrc3=0x{rsrc3:08x}"
          + (f" user[{tab}] args={m['args']} B" if v2 else "") + (f" lds={lds} B" if lds else "") + res_desc(res))


if __name__ == "__main__":
    try:
        main()
    except KeyError as e:          # a required metadata field is missing: a refusal, not a traceback
        die(f"metadata: missing field {e}")
