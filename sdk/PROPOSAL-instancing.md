# Proposal: instanced draws: the instance count, the start instance, per-instance attributes (2026-11-06)

Status: **approved 2026-11-06, with one revision** (the author: "if the decisions are aligned with the final goal and closest to the PS5, proceed; if not, revise for the best result and proceed"): 1A and 2A as recommended; **steps 1-3 done on the CPU and step 4 on the board 2026-11-06** (`20261106-111300-phase4-inst`, PASS 5/5; `tests/perf/README/instancing.md`); **3A revised to a per-attribute rate**: the PS5's flag is in each attribute dword, one per input semantic (Kyty `ShaderParseAttrib()`), and RADV's lowering is per location (`instance_rate_inputs` is a location mask), so the per-binding rule of the first 3A was a Vulkan restriction with no PS5 or hardware reason. See "Decision". For the first Phase 4 workload,
"thousands of instanced cubes (draw-call cost)" (`docs/ROADMAP.md`, section 3). Today every draw
records `NUM_INSTANCES 1` (`sdk/src/draw.c`), and shaderc refuses `gl_InstanceIndex`,
`gl_BaseInstance` and instance-rate inputs (`tools/shaderc/README.md`).

## What is needed

One draw that runs the vertex shader for N instances, where the shader can tell instances apart.
Three pieces:

1. **The instance count** in the command buffer.
2. **The instance index** in the vertex shader: `gl_InstanceIndex`, and attributes fetched per
   instance (a per-cube position, colour or matrix from a second vertex buffer).
3. **The start instance** (`firstInstance`): the first value of the instance index.

## Facts from the sources

| Fact | Level, source |
|---|---|
| The instance count is a packet of its own: `PKT3_NUM_INSTANCES` 0x2F, one dword, the count. RADV emits it before a draw only when the count differs from the last one emitted in this command buffer (`last_num_instances`; reset to -1 at the start) | 1, Mesa 26.2.6 `src/amd/common/sid.h:69`, `src/amd/vulkan/radv_cmd_buffer.c:13915-13921` |
| A PS5 command buffer carries the same packet, header `0xC0002F00` then the count (Kyty refuses any other header); a count of 0 is treated as 1. Kyty stops on any count other than 1 (`EXIT_NOT_IMPLEMENTED`): it never ran an instanced draw | 3, Kyty `4733b7e` `GraphicsRun.cpp:1037-1049`, `:3188-3195`, `Pm4.h:40` |
| On GFX10 NGG the instance id reaches the vertex shader in **v8**: v5 VertexID, v6 / v7 user VGPRs, v8 InstanceID. RADV sets `ES_VGPR_COMP_CNT` 3 when the VS needs the instance id, 0 otherwise | 1, `radv_shader_args.c` `declare_vs_input_vgprs()` (the `is_ngg` branch), `radv_shader.c:2485-2496` |
| The PS5's native VS already loads all four (`ES_VGPR_COMP_CNT` 3), and the SDK's loader accepts that value (`*_ps5v.asb` blobs, board-checked) | 3 / 1, `docs/PS5-ALIGNMENT.md` (the NGG table), `20261105-163749-phase3` |
| RADV's start instance is a user SGPR in the VS's vertex group, after the base vertex (and after the draw id when that is used): `base_vertex`, [`draw_id`], `start_instance`, declared only when the VS needs it (`needs_base_instance`). RADV writes the group with one `SET_SH_REG` before a draw when a value changed | 1, `radv_shader_args.c` `declare_vs_specific_input_sgprs()`, `radv_cmd_buffer.c` `radv_emit_userdata_vertex_internal()` (`:11570-11595`) |
| A per-instance attribute's fetch index is `start_instance + instance_id / divisor` (`start_instance` alone when the divisor is 0); a per-vertex one is `first_vertex + vertex_id`. So **any instance-rate input makes the VS read the start-instance SGPR**, and the instance id | 1, `nir/radv_nir_lower_vs_inputs.c` `calc_vs_input_index_instance_rate()` (`:63-74`) |
| The PS5's vertex attribute dword has a one-bit flag at [26] that Kyty names `fetch_index`; Kyty implements only 0. That 1 means "index by instance" is **our reading of the name, not verified** | 3, Kyty `Shader.cpp:1116-1120`; `docs/PS5-ALIGNMENT.md` ("Vertex fetch is inside the vertex shader") |
| A PS5 shader binary declares `enbl_start_instance_offset` in its draw modifier, beside `enbl_start_vertex_offset`: the shader says whether it consumes a start instance, as RADV's VS declares its SGPR | 3, Kyty `Shader.h:931` (`ShaderDrawModifier`) |
| The SDK's attribute dword already has the PS5's field positions, with bit 26 reserved and required 0 ("no counterpart here yet") | `sdk/include/ariel/gfx.h` (`ARIEL_VS_ATTRIB_RESERVED`) |
| The SDK's base vertex is a VS user SGPR of kind `VERTEX_OFFSET`, written by `ariel_cmd_set_vertex_offset()` (one `SET_SH_REG`), not from the argument block | `sdk/include/ariel/compute.h`, `draw.h`; `sdk/PROPOSAL-cube.md` 3A |

## Ariel to the PS5 counterpart

| Ariel | Counterpart |
|---|---|
| `ariel_cmd_set_num_instances(cb, n)` (new) | the PS5's `NUM_INSTANCES` packet, a state packet of its own (level 3, above) |
| `ariel_cmd_set_start_instance(cb, vs, n)` (new) | the start instance a binary with `enbl_start_instance_offset` consumes (level 3) |
| attribute dword bit 26 = per-instance (shaderc, `.asb`) | the attribute dword's `fetch_index` flag (level 3, meaning inferred) |

## Options

### 1. The instance count

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | `ariel_cmd_set_num_instances(cb, n)`: records the PS5's two dwords (`PM4_PKT3(0x2F, 0)`, n), n >= 1 (0 refused). The draws stop emitting `NUM_INSTANCES` once the command buffer has set a count; a draw with no count set in this command buffer still emits `NUM_INSTANCES 1` first, as today | The PS5's shape: the count is state, set apart from the draw; the same words as RADV's; every existing IB stays byte for byte as it is (the CPU comparisons keep their 0 differences) | One more piece of recorder state (like the index size) |
| B | The count as a draw argument (`ariel_cmd_draw_index(..., instances)`), emitted when it changes | Vulkan's shape; one call | Not the PS5's: a PS5 command buffer sets the count with its own packet; every call site changes |

### 2. The start instance

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | A user SGPR kind `START_INSTANCE` (1 SGPR, not from the argument block), at RADV's place in the vertex group (after `VERTEX_OFFSET`); `ariel_cmd_set_start_instance(cb, vs, n)` writes it with one `SET_SH_REG`, refused if the VS has none. The `.asb` gains the kind; no new version (the user table already carries kinds) | RADV's code unchanged: an instance-rate input reads that SGPR anyway; the PS5's `enbl_start_instance_offset` | A second per-draw write when a title uses it |
| B | No start instance: shaderc substitutes 0 for `load_base_instance` | No new call | The code is no longer RADV's (the comparison of code with operands loses its reference); `firstInstance` and the PS5's flag have no counterpart |

### 3. Per-instance attributes and `gl_InstanceIndex`

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | shaderc: `--vertex-binding-rate B:instance` makes every attribute of binding B per-instance (Vulkan's `inputRate` is per binding; divisor 1 only); the lowering is RADV's `calc_vs_input_index_instance_rate()`. Each such attribute dword gets **bit 26 = 1**; the loader requires all attributes of one binding to agree. `gl_InstanceIndex` (= instance id + start instance) allowed; the VS then has `ES_VGPR_COMP_CNT` 3, RADV's value | The flag sits where the PS5's dword has it; per binding as RADV, so the code is RADV's | Bit 26's meaning is inferred (level 3, a name only): if a PS5 title's dwords mean something else there, the conversion layer translates; the SDK's dword is ours either way |
| B | The rate kept out of the attribute dword: a per-binding rate array in the `.asb` vertex section, bit 26 stays reserved | Says nothing about an unverified PS5 bit | Another place for one fact; further from the PS5 dword |

`gl_BaseInstance`, draw ids and divisors other than 1 stay refused (no use yet; each comes with
a test when needed).

## Steps and checks

1. **CPU, the reference:** `tools/radv_draw_ref --cube --instances N [--first-instance F]
   [--instance-binding]`: binding 1 at input rate instance (a `vec4` per instance: an offset
   and a colour), `vkCmdDrawIndexed(36, N, 0, vo, F)` on the gfx1013 drm-shim. Captures for
   N = 1, 4, 1000 and F = 0, 7.
2. **CPU, shaderc:** the instanced cube VS compiled by shaderc = RADV's code with operands
   (`make radv-cmp`), `ES_VGPR_COMP_CNT` 3; controls: the binding at vertex rate differs; an
   instance-rate input without `START_INSTANCE` in the ABI is refused.
3. **CPU, the SDK:** `draw_ib_test` against the captures: the `NUM_INSTANCES` words, the
   `START_INSTANCE` SGPR write and the vertex group = RADV's, register by register; controls: a
   count of 1 seen against the N capture; the start instance in the wrong SGPR seen. Every
   existing case keeps 0 unexpected differences (option 1A leaves the old IBs unchanged).
4. **Board (gfx-ok):** a grid of N instanced cubes offscreen, per-pixel against a CPU reference
   (each instance a distinct colour, so a missing or doubled instance shows); controls:
   `NUM_INSTANCES 1` draws one cube only; start instance 7 shifts the colours by 7.
5. **The workload (Phase 4):** thousands of instanced cubes against the same number of
   single-instance draws, timed with RADV's timestamp form, the frame CSV written, the cutoff
   polled; under `#!clock 1000` with the calibration first (the author), or in `auto` with
   ratios only.
6. **Docs:** `docs/PS5-ALIGNMENT.md` (the attribute dword's bit 26, the packet),
   `tests/graphics/README.md` or `tests/perf/README.md`, `tools/shaderc/README.md`, `docs/DECISIONS.md`.

## Decision (2026-11-06)

1. **A**: `ariel_cmd_set_num_instances(cb, n)`, the PS5's packet as its own call; draws without
   a count set in the command buffer keep emitting `NUM_INSTANCES 1`.
2. **A**: a `START_INSTANCE` SGPR at RADV's place, written by `ariel_cmd_set_start_instance()`.
3. **A, per attribute**: each attribute dword with bit 26 = 1 is fetched by instance index
   (`start_instance + instance_id`, divisor 1), whatever the other attributes of its binding do.
   shaderc takes the rate per attribute (`--vertex-attrib ...:instance`). The RADV reference for
   a binding with both rates is two Vulkan bindings on the same buffer (Vulkan's rate is per
   binding); the code is RADV's per-location lowering either way. Bit 26's meaning stays
   inferred (level 3).

## To decide (as proposed)

1. The instance count: **A** (`ariel_cmd_set_num_instances()`, the PS5's packet as its own call;
   draws without a count set keep emitting `NUM_INSTANCES 1`) or B (a draw argument)?
2. The start instance: **A** (a `START_INSTANCE` SGPR at RADV's place,
   `ariel_cmd_set_start_instance()`) or B (none, 0 substituted)?
3. Per-instance attributes: **A** (per binding, divisor 1, bit 26 of the attribute dword = 1) or
   B (a per-binding rate array, bit 26 reserved)?
