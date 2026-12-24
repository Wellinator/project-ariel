# Proposal: vertex input, indexed draw, a constant buffer in the VS, culling (Phase 3 step 5, the cube) (2026-11-05)

Status: **approved 2026-11-05** ("Aprovadas": the recommended options, 1. A, 2. A, 3. A, 4. A,
5. A, 6. A, 7. the scope as written, 8. the board check as written). 5a (shaderc, `.asb` v5, the
loader and the base vertex), 5b (the SDK calls, `draw_ib_test` / `desc_test`) and 5c (the board
offscreen, run `20261105-110202-phase3`, 68/68) and 5d (on screen, run
`20261105-123014-phase3-kms`, 4/4) **implemented** 2026-11-05 (tag `phase3-done`).

Reopened on one point (2026-11-05): option 4A writes the index size as the register; the board
has since shown the PS5's `INDEX_TYPE` packet works on GFX10 with the same state, so emitting the
packet instead is proposed in `sdk/PROPOSAL-index-type.md`.

Changes from the text below, found while implementing 5a:

- **The stride is not in the VS code.** The untyped loads take the stride from the V#, so a VS
  compiled for stride 24 is the same instructions as one for 20 (`radv_cmp.py` records this as a
  fact: RADV's cube VS = ours with stride 24). The "another stride baked in" control of the
  `radv_cmp` plan is replaced by an attribute moved to another offset (uv at 8) and the two
  attributes swapped in the buffer: both are in the code, both are seen. The stride in the `.asb`
  stays the contract the offsets were checked against; `ariel_vertex_table_put()` (5b) refuses a
  V# with another stride.
- **"VS exact, in order" holds with RADV's argument layout only.** With the base vertex the VS
  has RADV's instructions (same multiset, the `v_add` exception is gone), but RADV's ring offsets
  in s[0:1] move every user SGPR up by two and ACO's register allocation then orders a few
  instructions differently (`tri_uv`: 2 positions; the cube: 17, and one `s_clause` fewer because
  its two descriptor loads are no longer adjacent). Shown by a test-only shaderc flag,
  `--control-radv-ring-offsets` (RADV's ring offsets and scratch offset, never shipped): with it
  all four VS cases equal RADV's **in order**, the cube to the registers. `radv_cmp.py` checks both:
  in order with that layout, the same multiset (`s_clause` aside) as shipped.
- **RADV revectorizes the VS inputs** (`radv_graphics_shaders_link_varyings()`:
  `nir_opt_vectorize_io(nir_var_shader_in, allow holes)`) after I/O scalarization; without that
  pass the scalar fetches merge into `x4 + x1` instead of RADV's `x3 + x2 offset:12`. Ported, with
  the rest of that function's per-stage part (`nir_opt_undef`, alignment update); the FS and
  compute golds did not change.
- **v5 is every VS with the step 5 ABI**, not only one with attributes: the step 1-4 VS blobs
  (`tri`, `tri_z`, `tri_uv`, `tri_tex`) gain only the `VERTEX_OFFSET` SGPR and become v5 with an
  empty vertex section, so a v4 loader refuses them by version instead of misreading kind 7. The
  resource section of a v5 blob may be empty. Section layout: `vi_address32_hi`, `num_bindings`,
  `num_attribs`, `stride[16]`, `attrib[16]` at bytes 384..495, reserved words, header CRC at 508.
- **API additions (confirmed by the author 2026-11-05):** `struct ariel_vertex_layout` gains
  `address32_hi` (the high half the code rebuilds the vertex table address with, checked against
  the device like the resource table's) and `struct ariel_cs_abi` gains `vb_address32_hi` (what
  `ariel_cs_abi_user()` checks a `VB_TABLE32` address against). Helpers: `ariel_vertex_layout_check()`,
  `ariel_vertex_format_bytes()`, `ARIEL_VS_ATTRIB*()`. No call of the proposal changes.
- **Narrower scope:** attribute offsets and strides must be multiples of 4 (dword-aligned
  untyped fetches); refused with that reason otherwise.
- **5b, found:** `draw_index` takes any canonical GPU address (bits 63..48 = bit 47), not only
  one below 2^48: RADV's index buffer in the reference is at `0xffff8001_00020000`. The VS table
  address is compared by meaning in `draw_ib_test`: ours = RADV's set + 80 (the UBO's offset in
  RADV's union set), and RADV's own value is a failure (control). The recorder remembers the index
  size (`ariel_cmdbuf.index_bytes`, internal) to refuse a `draw_index` without one or after a
  `draw_auto`.
- **5c, the scene:** "five faces partly visible" is not possible: a convex cube seen from
  outside shows at most three faces. Even iterations show three faces, odd ones (the model turned
  by 180 degrees) the other three, so two iterations judge all six. The vertices' w spans 1.30 to
  3.00; those of the visible faces 1.32 to 2.52.
- **5c, the tolerance:** the checker boundary is treated as an edge: on a planar face under a
  perspective map a line u * 24 = n is a straight line on the screen, so a pixel is judged when
  its center is 1/32 px from it (|U - round(U)| / |grad U|), the same band as the triangle edges.
  In texels that is 2.4e-4 .. 1.6e-3 (printed), against an FP32 uv error near 1e-5. Depth bound:
  |grad z| / 32 + 2^-20.
- **5c, two controls changed form:** `no-vertex-offset` writes 0 (an SGPR left unwritten holds
  the previous user's value, not reproducible); `stride` writes the V# into the table directly,
  since `ariel_vertex_table_put()` refuses a stride other than the compiled one (that refusal is
  checked first). Added variants: `--cull none` (the depth test hides the back faces: same image),
  `--index 32`, `--vertex-offset 24`, 1000x600.
- **Order:** the loader and `ariel_cmd_set_vertex_offset()` moved from 5b into 5a: the
  recompiled step 1-4 VS blobs need them for `make -C tests/graphics check` and the board tests (which now
  write vertex offset 0) to stay green in the same commit.
- **Review of 2026-11-05 (after 5c):** bit 26 of the attribute dword, where the PS5's dword has its
  fetch-index flag, is reserved and must be 0: `ariel_vertex_layout_check()` now refuses it (it was
  accepted; `ARIEL_VS_ATTRIB_RESERVED`, `gfx_blob_test`). The location in [31:27] is Ariel's own
  field, not a PS5 one (`docs/PS5-ALIGNMENT.md`, deviations). No call changed.

Done for this proposal: the RADV references (`tests/graphics/radv_ref/cube_*`, `make -C tools/radv_draw_ref
cube`, reproducible), ACO's code for the cube's vertex shader (`cube_vs_aco.txt`), the sources below,
and a second reading of Kyty for the index and draw packets.

Direction already decided (2026-11-05, `docs/DECISIONS.md`, not reopened here): a vertex buffer
table of strided V#, one per binding, plus an attribute layout fixed at compile time, the fetch
inside the vertex shader; the cube stays on the legacy VS and NGG comes right after it; no new call
may depend on legacy VS registers. This proposal defines the shape of the API.

## What is needed

A textured cube with depth, drawn by the SDK: 24 vertices (position `vec3` + uv `vec2`, one strided
buffer), 36 16-bit indices, a 4x4 matrix in a constant buffer read by the VS, back faces culled,
D32 depth, the step 4b pixel shader (texture through its table). On the board offscreen with a CPU
reference per pixel, then on screen rotating.

## Facts from the sources (Mesa 26.2.6 in `ariel-mesa`; reference = RADV on the gfx1013 drm-shim)

The reference draw: `tests/graphics/cube.vert` (`gl_Position = mvp * vec4(a_pos, 1)`, `v_uv = a_uv`; the
matrix in a uniform buffer at set 0 binding 2) with `tri_tex.frag`, `RADV_DEBUG=nongg,nohiz`, a
static vertex input state (binding 0 stride 20; location 0 `R32G32B32_SFLOAT` offset 0, location 1
`R32G32_SFLOAT` offset 12), `vkCmdDrawIndexed(36, 1, 0, 0, 0)` with `UINT16` indices, cull back,
front face CCW, D32 depth LESS with writes, the 4b texture. Set 0 is the union of both stages'
bindings (texture 0 and sampler 1 for the PS, the uniform buffer 2 for the VS), as one Vulkan
pipeline layout needs.

### State against the step 4b triangle (`cube_diff.txt`, `cube_*_vs_cube.txt`)

| Fact | Source |
|---|---|
| Against `tri_tex`, **29 registers differ and two packets are new**. 18 are step 3's depth target and depth control (already in the SDK, equal to `tri_depth`). The rest: `SPI_SHADER_PGM_RSRC1_VS` (VGPRS), `RSRC2_VS.USER_SGPR` 5, VS user data 2..4 (below), `PA_SU_SC_MODE_CNTL` 0x240 -> 0x242 (`CULL_BACK`), `VGT_INDEX_TYPE` 0 (16-bit). `VGPR_COMP_CNT` stays 0 (VertexID only) | `tests/graphics/radv_ref/cube_diff.txt` |
| New packets: `DRAW_INDEX_2` (0x27) instead of `DRAW_INDEX_AUTO`, and a second `DMA_DATA` (an L2 prefetch of the vertex buffer table, `DST_SEL DST_NOWHERE`; the SDK does not emit RADV's prefetches, as in step 1) | `cube_ibs.txt`; `radv_cmd_buffer.c` `radv_flush_vertex_descriptors()` (`RADV_PREFETCH_VBO_DESCRIPTORS`) |
| One change per variant, nothing else: cull none -> `PA_SU_SC_MODE_CNTL` 0x240; cull front -> 0x241 (`CULL_FRONT`); front face CW -> 0x246 (`FACE` 1); 32-bit indices -> `VGT_INDEX_TYPE` 1; vertex offset 4 -> `SPI_SHADER_USER_DATA_VS_3` = 4 (the base-vertex SGPR; no other register, no packet) | `cube_{nocull,front,cw,u32,vo4}_vs_cube.txt` |
| `PA_SU_SC_MODE_CNTL` fields: `CULL_FRONT` [0], `CULL_BACK` [1], `FACE` [2] (1 = clockwise is front), `POLYMODE_FRONT_PTYPE` [7:5] and `_BACK_PTYPE` [10:8] (2 = triangles: the 0x240 of the default state), `PROVOKING_VTX_LAST` [19] | `gfx10.json` |
| `VGT_INDEX_TYPE` (UCONFIG 0x3090C) `INDEX_TYPE` [1:0], 0 = 16-bit, 1 = 32-bit, written with `SET_UCONFIG_REG_INDEX` index 2 on GFX9+ (`PKT3_INDEX_TYPE` 0x2A is used by RADV only on GFX6-8). Only when the index type changes; a non-indexed draw makes RADV forget it ("non-indexed draws overwrite VGT_INDEX_TYPE") | `radv_cmd_buffer.c` `radv_emit_draw_registers()` (VGT_INDEX_TYPE), lines with `last_index_type = -1`; `sid.h` |
| `DRAW_INDEX_2` body: `MAX_SIZE` = the indices the buffer holds from the first one drawn, `INDEX_BASE_LO/HI` = buffer address + `firstIndex * size`, `INDEX_COUNT`, `VGT_DRAW_INITIATOR` 0 (`DI_SRC_SEL_DMA`). In the reference `MAX_SIZE` = `INDEX_COUNT` = 36 (the buffer holds exactly the drawn indices) | `radv_cs_emit_draw_indexed_packet()`, `radv_CmdBindIndexBuffer3KHR()` (`max_index_count = size / index_size`); `cube_ibs.txt` |
| The packets: `INDEX_BASE` 0x26, `INDEX_BUFFER_SIZE` 0x13, `DRAW_INDEX_2` 0x27, `INDEX_TYPE` 0x2A, `DRAW_INDEX_OFFSET_2` 0x35 exist on GFX10. RADV's direct draws use only `DRAW_INDEX_2` (the address in the packet; `INDEX_BASE` / `INDEX_BUFFER_SIZE` are for indirect draws) | kernel `nvd.h`; `radv_emit_index_buffer()` |
| The base vertex is **not** applied by the hardware: RADV keeps `GE_INDX_OFFSET` at 0 (preamble) and passes `vertexOffset` in a user SGPR the shader adds to VertexID | `cube_vo4_vs_cube.txt`; `radv_nir_lower_vs_inputs.c` `calc_vs_input_index()` |

### The vertex shader (`cube_vs_aco.txt`)

| Fact | Source |
|---|---|
| RADV's VS user SGPRs: `s[0:1]` ring offsets (ours has none), `s2` the vertex buffer table (`AC_UD_VS_VERTEX_BUFFERS`, 1 SGPR, 32-bit + `address32_hi`), `s3` the base vertex (`AC_UD_VS_BASE_VERTEX_START_INSTANCE`), `s4` descriptor set 0. The VS-specific SGPRs come **before** the descriptor sets; RADV declares the base vertex for every legacy VS, the vertex buffer pointer only when the shader reads inputs | `radv_shader_args.c` `declare_vs_specific_input_sgprs()` then `declare_global_input_sgprs()` |
| The code: `s_load_dwordx4` of the V# at `desc_index * 16` from the table, `v_add_u32 v0, base_vertex, v0`, then **untyped** `buffer_load_dwordx3 ... idxen` (position) and `buffer_load_dwordx2 ... idxen offset:12` (uv): the attribute offset is the instruction offset, the stride comes from the V#. The matrix: `s_load_dwordx4` of the UBO's V# at offset 80 of set 0, `s_buffer_load_dwordx16` | ACO, `cube_vs_aco.txt`; `radv_nir_lower_vs_inputs.c` `lower_load_vs_input()` |
| Untyped loads are used when every channel has the same size of 32 bits or more (`can_use_untyped_load()`); other formats (8 / 16-bit, packed) use typed loads (`tbuffer_load_format`) with the format in the instruction. The attribute format and offset are compiled in; the binding's alignment (`vertex_binding_align`) is a compile-time input too | `radv_nir_lower_vs_inputs.c` |
| `desc_index` = rank of the binding among the bindings the shader reads (`vb_desc_usage_mask`): one V# per binding, not per attribute (except with robustness or a VS prolog: not our case) | `radv_shader_info.c` `gather_load_vs_input_info()`, `radv_use_per_attribute_vb_descs()` |
| RADV's vertex buffer V# (static input): word 0 = address low; word 1 = `BASE_ADDRESS_HI` + `STRIDE` [29:16]; word 2 = `NUM_RECORDS` = `ceil(size / stride)` (in vertices); word 3 = `DST_SEL` XYZW, `FORMAT` 20 (`GFX10_FORMAT_32_UINT`), `RESOURCE_LEVEL` 1, `OOB_SELECT` 1 (structured: index >= NUM_RECORDS is out of bounds; 3 = raw if the stride is 0) = **0x11014FAC** | `radv_cmd_buffer.c` `radv_write_vertex_descriptor()`; fields `gfx10-rsrc.json` `SQ_BUF_RSRC_WORD1/3` |
| That V# lives in RADV's upload buffer, which the IB dump does not show, so it **cannot be compared bit for bit** the way `desc_test` compares the others. It is the step 2 raw V# (`ariel_desc_buffer()`, = RADV) with `STRIDE`, `NUM_RECORDS` in vertices and `OOB_SELECT` 1 instead of 3, read from the source; the board test below carries the controls that see each field | |

### PS5 side (levels 2 and 3, `docs/PS5-ALIGNMENT.md`; never a source for values)

| Fact | Level, source |
|---|---|
| A PS5 command buffer draws indexed with the **same packet**, `DRAW_INDEX_2` (`0xC0042700`: max size, address low / high, count, initiator 0): Kyty's parser accepts exactly that header and requires the count to repeat. The draw call takes the index count and the index address | 3, Kyty `GraphicsRun.cpp` `cp_op_draw_index`, `Graphics.cpp` `GraphicsDrawIndex(index_count, index_addr, flags, type)` |
| The index size is its own call, `DcbSetIndexSize(index_size, cache_policy)`, which emits the **`INDEX_TYPE` packet (0x2A)**, not RADV's register write | 3, Kyty `Graphics.cpp` `GraphicsDcbSetIndexSize` |
| A PS5 shader binary carries a **draw modifier** with `enbl_start_vertex_offset`, `enbl_start_index_offset`, `enbl_start_instance_offset`, `enbl_draw_index`: the shader declares whether it consumes a start-vertex value (a base vertex), as RADV's VS does | 3, Kyty `Shader.h` `ShaderDrawModifier` |
| Vertex fetch through a vertex buffer table + attribute table, one dword per attribute: buffer index [4:0], format [13:5], offset [25:14] (already recorded) | 3, `docs/PS5-ALIGNMENT.md` |
| GNM names: `Buffer::initAsVertexBuffer()`, `setVertexBuffers()`, `Buffer::initAsConstantBuffer()`, `setConstantBuffers()`, `setIndexSize()`, `drawIndex()`, `PrimitiveSetup` + `setPrimitiveSetup()` (cull face, front face, provoking vertex, polygon mode) | 2 |

## Options

### 1. How the vertex buffer table reaches the shader

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Its own user SGPR**, a new user-entry kind `VB_TABLE32` (1 SGPR, the low half of a u64 in the argument block; the high half must be `address32_hi`, as `TABLE32`). The game builds the table (one V# per binding) in a va32 heap and puts its address in the argument block | The PS5 shape (its own table pointer in user data) and RADV's code (`s2`, `desc_index * 16`), so `radv_cmp` stays exact. Same mechanism as the resource table: no new recorder state | One more SGPR per VS; a second va32 table to allocate |
| B | Vertex buffers as bindings of the existing resource table (a kind `VERTEX_BUFFER`) | One table, one SGPR | Neither the PS5's two-table shape nor RADV's code (the V# offset moves into the set); a layout change for NGG and native PS5 shaders later |

### 2. How the blob records the attribute layout

| | Encoding | Note |
|---|---|---|
| **A** (recommended) | **`.asb` v5 = v4 + a vertex-input section** in the free bytes 384..511 of the v4 header (the code stays at 512): `num_bindings`, `num_attribs`, `stride[16]` (u16, the stride the code was compiled for), `attrib[16]` (u32 each, **the PS5 field positions**: binding [4:0], format [13:5], offset [25:14], location in [31:27]). Format values are ours: the `GFX10_FORMAT` enum (`gfx10-rsrc.json`), which fits the 9-bit field | The PS5's dword shape (level 3) with level 1 values; v1..v4 blobs stay byte-identical and v4 loaders refuse v5 by version. The loader checks: bindings dense from 0, offsets + format sizes inside the stride, location unique |
| B | Keep v4 and put the layout in the JSON only (SDK takes it at load time from the game) | No format change, but the layout is part of the compiled code: a game passing another layout gets wrong data silently |

### 3. Base vertex

| | ABI | Note |
|---|---|---|
| **A** (recommended) | **A per-shader flag and one user SGPR**, kind `VERTEX_OFFSET` (1 SGPR, not from the argument block), present iff the VS fetches attributes or reads `gl_VertexIndex` (the PS5's `enbl_start_vertex_offset`, RADV's `base_vertex`). Written by `ariel_cmd_set_vertex_offset(cb, vs, n)` = one `SET_SH_REG`, as RADV writes it before each draw. Fetch index = VertexID + it | The VS code becomes **RADV's exactly** (the base-vertex `v_add` stops being the one tolerated difference in `radv_cmp.py`); a game can draw several meshes from one buffer as with `vertexOffset`. Cost: the step 1-4 VS blobs that read `gl_VertexIndex` (`tri`, `tri_z`, `tri_uv`, `tri_tex`) gain the SGPR; their golds and tests change (tests write 0) |
| B | No base vertex (as today): fetch index = VertexID; a game offsets meshes through the V# base address | No ABI change. The `v_add` (and its `s_mov`) stays a documented difference; no counterpart for the PS5 flag |
| C | `GE_INDX_OFFSET` (the hardware's index offset) | RADV never uses it (preamble 0); whether it reaches VertexID on gfx1013 is not documented: a board test first. Not recommended |

### 4. Index size and the indexed draw

| | Packets | Note |
|---|---|---|
| **A** (recommended) | `ariel_cmd_set_index_size(cb, 16 / 32)` -> `VGT_INDEX_TYPE` through `SET_UCONFIG_REG_INDEX` index 2 (RADV's GFX10 form); `ariel_cmd_draw_index(cb, prim, count, index_va)` -> primitive type as `draw_auto`, `NUM_INSTANCES` 1, `DRAW_INDEX_2` with `MAX_SIZE` = `count` | The PS5 call shape (`setIndexSize` + `drawIndex(count, addr)`) and the PS5's packet for the draw; the index register write equals RADV's, so `draw_ib_test` compares the state exactly. `MAX_SIZE` = count is the PS5's value (Kyty) and RADV's whenever the buffer holds exactly the drawn indices (the reference) |
| B | The same calls, but `set_index_size` emits the PS5's `INDEX_TYPE` packet (0x2A) | Closer to the PS5 binary, but RADV uses that packet only on GFX6-8; that the gfx1013 firmware honours it is observed nowhere yet. Would need a board test (draw with 32-bit indices set only through 0x2A) before use |

Rules for both: `index_va` aligned to the index size (Vulkan's `vkCmdBindIndexBuffer` rule); after a
`draw_auto` the index size must be set again before the next `draw_index` (RADV's "non-indexed draws
overwrite VGT_INDEX_TYPE"), documented and seen by `draw_ib_test`.

### 5. The constant buffer of the VS

| | Model | Note |
|---|---|---|
| **A** (recommended) | **No new call:** a uniform buffer is a binding of the VS's resource table (`ariel_desc_buffer()` + `ariel_table_put_buffer()`), as the PS's texture is. `shaderc` already lowers UBOs (`res_layout`, = RADV) | The GNM constant buffer slot is a descriptor the shader finds through its user-data table; it is RADV's code (V# from the set, `s_buffer_load_dwordx16`) |
| B | A separate constant-buffer table and pointer (`setConstantBuffers` as its own table) | Where GNM keeps constant buffers relative to other resources is not known (level 2 names only); a second pointer and layout for no gain today |

### 6. Primitive setup

| | API | Note |
|---|---|---|
| **A** (recommended) | `struct ariel_primitive_setup { uint32_t pa_su_sc_mode_cntl; }`, `ariel_primitive_setup_init(&p, cull, front_face)` (cull `NONE` / `BACK` / `FRONT`; front `CCW` / `CW`), `ariel_cmd_set_primitive_setup(cb, &p)`. The other fields keep the default state's values (triangles both faces, provoking vertex first) | GNM's `PrimitiveSetup` object and call; the object carries its word; one context register, the same under NGG |
| B | A cull argument on the draw call | Not GNM; state in the draw |

Provoking vertex, polygon mode and depth bias stay outside this step (the 4a test sets
`PROVOKING_VTX_LAST` with a raw register write; it can move into this object with its own reference).

## What A + A + A + A + A + A mean concretely

```c
/* compute.h: two new user-entry kinds (never renumbered) */
ARIEL_CS_USER_VB_TABLE32 = 6,       /* 1 SGPR = low 32 bits of the u64 at args[arg_offset]: the vertex
                                       buffer table; high half must be address32_hi */
ARIEL_CS_USER_VERTEX_OFFSET = 7,    /* 1 SGPR, written by ariel_cmd_set_vertex_offset(), not from args */

/* desc.h: GNM Buffer::initAsVertexBuffer; RADV radv_write_vertex_descriptor() (static input) */
int ariel_desc_vertex_buffer(struct ariel_buffer_desc *d, uint64_t va, uint32_t stride, uint32_t num_vertices);

/* gfx.h / shader.h: the layout the code was compiled for (.asb v5) */
#define ARIEL_VS_MAX_BINDINGS 16u
#define ARIEL_VS_MAX_ATTRIBS  16u
struct ariel_vertex_layout {
	unsigned num_bindings, num_attribs;
	uint16_t stride[ARIEL_VS_MAX_BINDINGS];
	uint32_t attrib[ARIEL_VS_MAX_ATTRIBS];  /* binding [4:0], GFX10 format [13:5], offset [25:14], location [31:27] */
};
/* Writes binding b's V# into a vertex buffer table; refused if b is not a binding of the VS or the
 * descriptor's stride is not the compiled one. */
int ariel_vertex_table_put(void *table, const struct ariel_vs *vs, unsigned binding, const struct ariel_buffer_desc *d);

/* draw.h */
#define ARIEL_INDEX_16 16u
#define ARIEL_INDEX_32 32u
bool ariel_cmd_set_index_size(struct ariel_cmdbuf *cb, unsigned bits);
bool ariel_cmd_draw_index(struct ariel_cmdbuf *cb, unsigned prim_type, unsigned index_count, uint64_t index_va);
bool ariel_cmd_set_vertex_offset(struct ariel_cmdbuf *cb, const struct ariel_vs *vs, uint32_t base_vertex);
#define ARIEL_CULL_NONE 0u
#define ARIEL_CULL_FRONT 1u
#define ARIEL_CULL_BACK 2u
#define ARIEL_FRONT_CCW 0u
#define ARIEL_FRONT_CW 1u
struct ariel_primitive_setup { uint32_t pa_su_sc_mode_cntl; };
void ariel_primitive_setup_init(struct ariel_primitive_setup *p, unsigned cull, unsigned front_face);
bool ariel_cmd_set_primitive_setup(struct ariel_cmdbuf *cb, const struct ariel_primitive_setup *p);
```

- The VS's argument block, as `shaderc` lays it out (RADV's SGPR order): the vertex buffer table
  (u64) first, then the resource table (u64), then push constants; the vertex offset SGPR sits
  between the two tables, where RADV puts the base vertex, but is not in the block.
- NGG check (checklist item 5): every new call takes the shader object (which knows its user-data
  registers) or writes context / UCONFIG registers and packets the NGG path uses unchanged
  (`PA_SU_SC_MODE_CNTL`, `VGT_INDEX_TYPE`, `DRAW_INDEX_2`). Nothing names a `*_VS` register.
- Limits of this step: one or more bindings at vertex rate, attribute formats with 32-bit channels
  (`R32`..`R32G32B32A32` `SFLOAT` / `UINT` / `SINT`: RADV's untyped loads); 8 / 16-bit formats (typed
  loads), instance rate, `gl_InstanceIndex`, more than one instance, primitive restart: refused
  with their reasons, each a later extension.
- New deviation rows for `docs/PS5-ALIGNMENT.md`: the vertex buffer table pointer is 32-bit (the
  row exists); 4A writes `VGT_INDEX_TYPE` as RADV does instead of the PS5's `INDEX_TYPE` packet.

## shaderc

- Vertex input: `--vertex-binding B:STRIDE` and `--vertex-attrib LOC:B:FORMAT:OFFSET` (Vulkan's
  `VkVertexInput*Description` fields), lowered as `radv_nir_lower_vs_inputs.c` does for a static
  state (a port for one VS: `desc_index` = rank of the binding, untyped load, instruction offset,
  binding alignment from the stride and offsets as RADV computes `vertex_binding_align`). The layout
  goes to the JSON and the `.asb` v5 section.
- SGPRs as RADV: `vertex_buffers`, then `base_vertex`, then the set, then push constants (our ABI
  still has no ring offsets). Base vertex per option 3A.
- A VS with a resource table (UBO): the existing set-0 lowering, now for the VS too.
- `radv_cmp.py` + `aco_probe`: `aco_probe` gains the same vertex-input options; the cube VS is
  compared with the PS paired as in the reference. With 3A the VS comparison becomes exact
  (in order, not as a multiset). Controls: another stride baked in (the code differs), the
  attributes swapped.
- The set: RADV's VS sees the union layout (UBO at offset 80 of set 0); ours sees only its own
  binding (UBO at 0). For the code comparison `radv_cmp` pairs the cube VS with a PS that has no
  resources (set 0 = only binding 2) so both layouts put the UBO at 0; the draw reference keeps the
  union (the offset is not in the state).

## CPU tests (before the board)

`tests/graphics/draw_ib_test`: record the cube with the SDK and replay against `radv_ref/cube_*`: **0
unexpected differences**; the expected ones are the documented ABI shift (`RSRC2_VS.USER_SGPR` 3 vs
5, user data shifted by the ring offsets) and the user-data values themselves (compared by meaning:
table addresses, vertex offset). Variants against their references: no cull, cull front, CW, 32-bit
indices, vertex offset 4. Controls, each must be seen: `CULL_BACK` dropped, `FACE` flipped, index
size 32 against the 16-bit reference, `set_index_size` left out after a `draw_auto`, `MAX_SIZE` + 1,
vertex offset not written, the draw left as `DRAW_INDEX_AUTO`. `desc_test`: `ariel_desc_vertex_buffer()`
word 3 = 0x11014FAC, `STRIDE` / `NUM_RECORDS` from the inputs, stride 0 -> `OOB_SELECT` 3 and bytes
(RADV's rule), refusals (stride > 16383, `va` beyond 48 bits).

## Board tests (`tests/plans/graphics.tests`, gfx-ok, no screen)

**`cube_test`**: the cube under a perspective projection with `w` from 1.3 to 3 (so `PERSP_CENTER`
really corrects), rotated so that five faces are partly visible and one is back-facing everywhere.
Each face samples its own region of a texture: a 4x4 checker of two colors unique to the face, nearest.

- Color per pixel against a CPU reference: the same float matrix, perspective-correct uv, the
  depth test on the CPU. The tolerance is derived, not tuned: pixels whose center lies within 1/32
  px of a projected triangle edge (as steps 1-4) or whose reference uv lies within `e` texels of a
  checker boundary are counted, not judged; `e` = the uv error of FP32 interpolation of
  `uv / w` and `1 / w` across the cube's screen extent (a few ulps of the largest term, derived in
  the test's comment and printed); every other pixel must be exactly its face's texel color.
- Depth per pixel through step 4c (`ariel_desc_image_from_depth` + `depth_read.comp`): judged pixels
  within the derived relative error of the reference's `z / w` (FP32 plane equation vs the
  hardware's interpolation; the bound printed), the clear value outside the cube exactly.
- Controls, each seen for its reason: cull front (the inner faces appear: wrong colors in every
  judged pixel of the cube), culling off with depth off (back faces overwrite where drawn later),
  one index changed (a triangle missing or wrong), vertex offset 24 with the vertices copied 24
  slots later (same image) and the same without `set_vertex_offset` (garbage geometry or nothing:
  wrong pixels), the V#'s stride + 4 (wrong geometry), `NUM_RECORDS` 12 (vertices 12..23 read as 0:
  their triangles collapse, observed and recorded as the structured bounds check).

**On screen** (`tests/plans/graphics-kms.tests`, the author runs it): `cube_kms`, the cube rotating one step
per frame, drawn into the scanout buffers, `ARIEL_KMS_LEAD=15`, the spot check before each flip and
the scanout check, as `tri_kms`.

Order: shaderc + `radv_cmp`, commit; SDK + `draw_ib_test` + `desc_test`, commit; board offscreen,
commit; on screen, commit; tag `phase3-done`.

## To decide

1. Vertex buffer table: **A** (its own user SGPR, kind `VB_TABLE32`, address in the argument block)?
2. Attribute layout in the blob: **A** (`.asb` v5 section, PS5-shaped attribute dwords with GFX10 format values)?
3. Base vertex: **A** (per-shader `VERTEX_OFFSET` SGPR + `ariel_cmd_set_vertex_offset`; the step 1-4
   VS blobs that read `gl_VertexIndex` are recompiled with it and their code becomes RADV's exactly)?
4. Index draw: **A** (`set_index_size` as RADV's `VGT_INDEX_TYPE` write, `draw_index` = `DRAW_INDEX_2`
   with `MAX_SIZE` = count)?
5. VS constant buffer: **A** (a UBO binding of the VS's resource table, no new call)?
6. Primitive setup: **A** (`ariel_primitive_setup` object: cull + front face only)?
7. Scope: 32-bit-channel attribute formats only, vertex rate, one instance, no primitive restart?
8. Board check with the derived edge / checker / depth tolerances above and the controls listed?
