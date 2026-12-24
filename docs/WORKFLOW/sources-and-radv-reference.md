# Workflow: where values come from and the RADV reference

Part of [Workflow](../WORKFLOW.md), the how-to of the project.

## Where values come from

Never invent a register, PM4 opcode, IOCTL, field or layout. Cite the source of each value next
to it, as the SDK headers do (`[M-G10]`, `[K-NVD]`, ...).

| What | Source |
|---|---|
| Register addresses, fields, enums | Mesa `src/amd/registers/gfx10.json`; descriptors: `gfx10-rsrc.json`. Read them with python inside `ariel-mesa` |
| What a driver writes and why | Mesa `src/amd` (RADV, ACO, `ac_*`, addrlib). Pinned copy in the image: `/opt/src/mesa-26.2.6`, build in `/opt/src/mesa-26.2.6/build` |
| Packets, clear state, IOCTLs | Linux `drivers/gpu/drm/amd`, `include/uapi/drm/amdgpu_drm.h`. Not on the machine: download from `raw.githubusercontent.com/torvalds/linux/master/...` into the scratchpad, read only |
| ISA, ABI, memory model | LLVM `AMDGPUUsage`, `SIDefines` (llvmorg-22.1.8); AMD RDNA2 ISA guide |
| Allocation, VA ranges | libdrm `amdgpu/` |
| Shape of the PS5 API | `docs/PS5-ALIGNMENT.md` (never a source for values) |

If something is uncertain on gfx1013, say so and leave a board test ready. Undocumented
behaviour is observed and recorded (`docs/BOARD-FACTS.md`), not assumed.

## The reference is RADV itself

Every piece of GPU state the SDK emits is compared with what RADV emits for the same work on
the gfx1013 drm-shim (built from the board's device info). Nothing is submitted to a GPU.

| What is compared | Tool | Kept in |
|---|---|---|
| Command-buffer state at the draw, register by register | `tools/radv_draw_ref` (`RADV_DEBUG=nongg,dumpibs,noibchaining`; the NGG path: `make ngg`, without `nongg`; another CU map: `make ngg_cu`) and `tests/graphics/draw_ib_test` | `tests/graphics/radv_ref/` (`ngg_*`: NGG) |
| State difference between two references | `tools/radv_draw_ref/reg_diff.py` | `tests/graphics/radv_ref/*_diff.txt` |
| Descriptors, bit for bit | `tools/radv_desc_ref` (`vkGetDescriptorEXT`) and `tests/graphics/desc_test` | `tests/graphics/desc_ref/` |
| Tiled texture bytes (`.atx`), by CRC-32 of a known pattern | `tools/texc` (addrlib per element) against `tools/radv_desc_ref --hic` (RADV's host image copy); `tests/graphics/texture_test` for the loader. A second path, not an authority: where they differ the board decides (`tools/texc/README.md`) | `tests/graphics/desc_ref/radv_hic_tex.txt`, `tests/graphics/atx/` |
| Shader code, both stages of a pair | `tools/aco_probe`, `make radv-cmp` in `tools/shaderc` (`radv_cmp.py`); against the board's own RADV: `tests/plans/tools-aco.tests` + `board_cmp.py` | `tests/graphics/aco/`, `tools/shaderc/tests/gold/` |

Rules learned the hard way:

- **Comparing opcodes is not enough.** Compare operands, modifiers and offsets. The review of
  2026-11-05 found a missing A16 that only showed in the modifiers.
- `radv_cmp.py` compares both stages. Since Phase 3 step 5a our VS has RADV's base vertex, so
  the VS is compared in order with RADV's argument layout (`ariel_shaderc
  --control-radv-ring-offsets`, test only) and as a multiset (`s_clause` aside) as shipped: RADV's
  ring offsets move every user SGPR by two, which can reorder a few instructions. A new
  vertex-shader feature must keep both checks passing, or extend the tool.
- RADV links the stages of a pipeline; the SDK compiles each stage alone. Test shaders are
  chosen so that linking is a no-op, and the reference shows it.
- Every check has a control: a planted defect the check must see. A check with no control
  proves nothing.
- `draw_ib_test`: the default state writes several DB / CB registers first; a control must use
  `poke_last()` (the last write is the one the draw sees), not `poke()`.
