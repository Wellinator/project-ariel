# Proposal: resource descriptors in the SDK (2026-11-04)

Status: **approved 2026-11-04: option A** (one 32-bit resource-table pointer per shader, RADV's
code for one descriptor set). Not implemented yet: it comes **after** Phase 3 step 1 (the
triangle needs no descriptors) and before the cube.

## What is needed

Shaders must read buffers, images and samplers. On AMD hardware they do it through
*descriptors*: small records in memory that the shader loads into SGPRs and passes to the
memory instructions. In the console model the game writes those records itself, into its
own memory, and tells the shader where they are through user data (user SGPRs). There is
no driver-managed descriptor pool.

## Facts from the sources (Mesa 26.2.6, pinned in `ariel-mesa`)

| Fact | Source |
|---|---|
| Descriptor sizes: buffer 16 B (`desc[4]`), image 32 B (`desc[8]`), sampler 16 B (`desc[4]`) | `src/amd/common/ac_descriptors.c`: `ac_build_buffer_descriptor()`, `ac_build_gfx10_texture_descriptor()`, `ac_build_sampler_descriptor()` |
| RADV gives each used descriptor set **one user SGPR** holding a **32-bit** pointer | `radv_shader_args.c` `add_descriptor_set()` (`AC_ARG_CONST_ADDR`, `num_sgprs = 1`) |
| The high 32 bits are a constant, `address32_hi`, queried from the kernel | `radv_nir_lower_descriptors.c` `convert_pointer_to_64_bit()`; `ac_gpu_info.c` (`amdgpu_sw_info_address32_hi`) |
| Descriptors are loaded with scalar loads (`s_load`) at `set pointer + binding offset` | `radv_nir_lower_descriptors.c` `load_buffer_descriptor()` -> `ac_nir_load_smem()` |
| Too many sets -> one pointer to a table of set pointers (`AC_UD_INDIRECT_DESCRIPTORS`) | `radv_shader_args.c` |
| RADV 26.2 also has a "descriptor heap" mode: one resource heap + one sampler heap pointer | `radv_shader_args.c` `add_descriptor_heap()` |
| The SDK's heaps today get a general VA (`amdgpu_gpu_va_range_general`), above 4 GiB (code at VA 0x100000100 in the board logs) | `sdk/src/heap.c` |

PS5 side (public descriptions of GNM/PSSL, **not verified** against SDK documents we do not
have): shaders receive up to 16 user-data dwords that hold descriptors directly or pointers
to tables; PSSL lets a shader declare a "shader resource table" struct passed by pointer.

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **One resource table per shader**, pointed to by **one user SGPR (32-bit)** + `address32_hi`; table layout fixed at compile time (SPIR-V set 0, bindings at offsets) and stored in the blob | Same ISA as RADV with one descriptor set (keeps the Phase 5 "same code" claim checkable); console-like (the game writes the table, one pointer per draw/dispatch); one SGPR | Tables must live in the 32-bit VA window: a new heap allocated with `AMDGPU_VA_RANGE_32_BIT` (libdrm), and `address32_hi` queried at init |
| B | Same, with a 64-bit pointer (2 SGPRs; `ARIEL_CS_USER_ADDR64` exists) | No 32-bit window | ISA differs from RADV (one SGPR more, different load setup); not what any Mesa path emits |
| C | Descriptors inline in user SGPRs (4 per buffer, 8 per image) | No memory load | 16 SGPRs total: two images fill it; later as an optimization, not the base model |
| D | Bindless (RADV descriptor-heap mode): two global heaps, shaders index them | Simple for large scenes | Needs an index per resource from somewhere (push constants); further from what PS5 shaders do (Part III) |

## What A means concretely

- **Blob** (`.asb` v3): a resource-table layout: entries `{binding, kind (buffer/image/sampler),
  offset, count}` and the table size; a new user-SGPR kind `table32` (1 SGPR). The loader checks
  the layout like the user table today (sizes, alignment, no overlap) and the header CRC
  covers it.
- **shaderc**: accepts set 0 SSBO/UBO/sampled image/storage image/sampler bindings (other sets
  refused). The descriptor lowering mirrors `radv_nir_lower_descriptors.c` for one set and
  no dynamic descriptors, so the code matches RADV; the regression suite compares the hash
  with RADV's through `aco_probe` on the **gfx1013 drm-shim** (now available).
- **SDK API** (new, CPU-side): `ariel_desc_buffer()`, `ariel_desc_image()`,
  `ariel_desc_sampler()` encode GFX10 descriptors (bit fields from `gfx10.json` /
  `ac_descriptors.c`), and a descriptor heap in the 32-bit VA window; per frame the game
  writes a table and passes its address in the dispatch/draw. A CPU test compares every
  encoder bit for bit with Mesa's `ac_build_*()` in `ariel-mesa`.
- **Board tests**: a compute kernel reading an SSBO and a texture through the table,
  bit-exact; controls: wrong table pointer (results must change), descriptor with a
  smaller `num_records` (what out-of-range loads return is to be observed, not assumed).

## Order relative to the triangle

Phase 3 step 1 (one flat-colored triangle) does **not** need descriptors: positions can come
from `gl_VertexIndex` and the color from a push constant. So the triangle can come first and
descriptors right after (needed for the vertex buffer and texture of the cube).

## Addendum (2026-11-04, night): how the table pointer and the layout reach the game

Status: **approved 2026-11-04: 1a (pointer in the argument block, user-SGPR kind TABLE32), 2 and 3 as written**. D1 (encoders, equal to
RADV's) and the 32-bit window heaps (`ariel_heap_create_va32()`, `address32_hi` = 0xffff8000 on
the board) are done.

Facts found while doing D1:

| Fact | Source |
|---|---|
| RADV builds the 64-bit table address from one SGPR and the constant `address32_hi`, baked into the shader code at compile time | `radv_nir_lower_descriptors.c` `convert_pointer_to_64_bit()` |
| `address32_hi` is the **high** 32-bit window's (`AMDGPU_VA_RANGE_HIGH \| 32_BIT`), 0xffff8000 on the board | libdrm `amdgpu_query_sw_info()`, board run `20261104-215132-phase3` |
| RADV's set layout: per binding, size by type (buffer 16, sampler 16, sampled image 64 = T# + an FMASK slot, combined image+sampler 96), two passes grouping by alignment (32 then 16, or the reverse) | `radv_descriptor_set.c`, `radv_constants.h` |

Decisions to take (recommendation first, by the "closest to the PS5" rule):

1. **How the table address reaches the shader.**
   - **(a, recommended)** As a 64-bit field of the shader's **argument block**, through a new
     user-SGPR kind `TABLE32` (1 SGPR = the low 32 bits). The SDK checks at record time that the
     high 32 bits equal the shader's `address32_hi` and refuses the draw / dispatch otherwise.
     Same as PSSL's shader resource table: a pointer in user data, set together with the other
     arguments; no new call.
   - (b) A separate call, `ariel_cmd_set_table(cb, shader, va)`. One more API concept.
2. **What the blob carries.** `.asb` v4 = v3 + a resource section: the `address32_hi` the code
   was compiled with (the loader refuses a blob whose value differs from the device's: the code
   would read the wrong address), the table size, and up to 16 bindings `{binding, kind, count,
   offset}` in RADV's set-layout order, so the code equals RADV's for set 0.
3. **How the game fills a table.** It allocates the table itself (a va32 heap) and writes each
   descriptor at the binding's offset: `ariel_table_put(table_cpu, &shader->resources, binding,
   element, &desc)` checks the binding exists, the kind matches the descriptor (buffer / image /
   sampler) and the element is in range, then copies the dwords. A VS and a PS can share one
   table if their layouts agree, or use one each.
