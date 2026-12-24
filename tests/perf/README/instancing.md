# Phase 4: instanced draws, RADV's reference to the board

Part of the Phase 4 measurements: [index](../README.md).

## Instanced draws: RADV's reference (`sdk/PROPOSAL-instancing.md` step 1, CPU, 2026-11-06)

`tools/radv_draw_ref` `make instancing` (needs `make -C ../../shaderc spv5 spv_inst`) draws the NGG
passthrough cube (`RADV_DEBUG=nonggc,nohiz`, as `tests/graphics/radv_ref/ngg_cube_nonggc`) on the gfx1013
drm-shim with `--instances N`, `--first-instance F` and two new vertex shaders:
`cube_inst.vert` (location 2 from binding 1 at input rate INSTANCE, `--inst-attr`, stride 16) and
`cube_iid.vert` (placed by `gl_InstanceIndex`, no per-instance buffer). `inst_cube_n1` is byte for
byte `ngg_cube_nonggc`'s main IB. What each draw changes against it (`radv_ref/inst_*_diff.txt`,
`reg_diff.py`; the IBs `inst_*_ibs.txt`):

| Reference | Changes |
|---|---|
| `inst_cube_n4` (the cube VS, 4 instances) | no register; `NUM_INSTANCES` 1 -> 4 (`c0002f00 00000004`, before the vertex group's `SET_SH_REG`, as with 1) |
| `inst_attr_n4` (`cube_inst`, 4) | `RSRC2_GS`: `USER_SGPR` 4 -> 5, `ES_VGPR_COMP_CNT` 0 -> 3; a start-instance SGPR at `USER_DATA_GS_2`, so the descriptor set moves from `GS_2` to `GS_3` (and `NGG_LDS_LAYOUT` to `GS_4`) |
| `inst_attr_n4_f7` (first instance 7) | against `inst_attr_n4`: `USER_DATA_GS_2` 0 -> 7, nothing else |
| `inst_attr_n1000` | `NUM_INSTANCES` 1000 (`000003e8`), registers as `inst_attr_n4` |
| `inst_iid_n4`, `inst_iid_n4_f7` | the same user SGPR layout and `ES_VGPR_COMP_CNT` 3 as `inst_attr` (`gl_InstanceIndex` = instance id + start instance), plus the PS's code address (`SPI_SHADER_PGM_LO_PS` 0x12 -> 0x13: where RADV placed the code, not drawing state) |

RADV writes the vertex group as one `SET_SH_REG` of two registers before the draw:
`USER_DATA_GS_1` = the base vertex, `GS_2` = the start instance (`c0027600 0000008d 0 7`); the
proposal's facts hold on gfx1013 (the order base vertex, start instance; `ES_VGPR_COMP_CNT` 3 for
v8). ACO's code for both shaders: `radv_ref/inst_attr_vs_aco.txt`, `inst_iid_vs_aco.txt`.

## Instanced draws: shaderc and the SDK (`sdk/PROPOSAL-instancing.md` steps 2 and 3, CPU, 2026-11-06)

**shaderc** (`tools/shaderc/README.md`, "Instanced draws"): `--vertex-attrib ...:instance` and
`gl_InstanceIndex`; the start-instance SGPR after the base vertex and `ES_VGPR_COMP_CNT` 3, as
RADV. `make radv-cmp`: `cube_inst` and `cube_iid` NGG VS equal to RADV's in order (55 and 59
instructions, both configurations), their NGG registers equal to `radv_ref/inst_*_ibs.txt`.
The blobs: `aco/cube_inst_vs*.bin`, `aco/cube_iid_vs*.bin` (default and `_radv`).

**The SDK** (`draw.h`, `compute.h`, `gfx.h`):
- `ariel_cmd_set_num_instances(cb, n)`: the PS5's packet (`c0002f00`, n), its own call; later
  draws of the command buffer emit no `NUM_INSTANCES`; a command buffer that never sets it keeps
  the draws' `NUM_INSTANCES 1` (every earlier comparison unchanged); 0 is refused.
- `ariel_cmd_set_start_instance(cb, vs, n)`: one `SET_SH_REG` of the VS's `START_INSTANCE` SGPR
  (user kind 9, right after `VERTEX_OFFSET`), refused for a VS without it.
- Bit 26 of an attribute dword = per instance (`ARIEL_VS_ATTRIB_INSTANCE`); the loader requires
  the `START_INSTANCE` entry and `ES_VGPR_COMP_CNT` 3 (`VGPR_COMP_CNT` 3 for a legacy VS) with it;
  `asb_pack.py` applies the same rules.

**`tests/graphics/draw_ib_test` section 12** (in `make -C tests/graphics check`), against `radv_ref/inst_*`: the
cube VS with 4 instances; `cube_inst` with 4, 4 from 7 and 1000 instances; `cube_iid` with 4 and 4
from 7; each in RADV's configuration (0 unexpected differences) and the default (0 unexpected,
the PS5's 4 choices expected), `NUM_INSTANCES` = RADV's in one packet. The blobs: `RSRC2_GS`
0x0003000a = RADV's. `cube_iid`'s pixel shader sits where RADV's arena put it (`PGM_LO_PS` 0x13,
not 0x12: RADV's own placement after a 312-byte VS). Controls, each seen: no
`set_num_instances` against the 4-instance reference (`NUM_INSTANCES` 1 vs 4); start instance 0
against the first-instance-7 one (`USER_DATA_GS_2`); 7 written as the base vertex (`GS_1` and
`GS_2`). The recorder: count 0 and a start instance on a VS without the SGPR refused with
nothing recorded; after a count, two draws emit no `NUM_INSTANCES`; a new command buffer's draw
emits `NUM_INSTANCES 1` again.

**`tests/graphics/draw_ib_test` section 13** (2026-11-11, `sdk/PROPOSAL-compute-queue/proposal.md` step 1), against
`radv_ref/cq_navi10_*` and the gfx1013 `tri_preamble.hex`: `ariel_cmd_compute_system_preamble()`
= the compute block of RADV's preamble (15 equal; `COMPUTE_PGM_HI` not written,
`COMPUTE_RESOURCE_LIMITS` and `COMPUTE_TMPRING_SIZE` 0 added), only `SET_SH_REG` /
`SET_UCONFIG_REG`, the same words inside the graphics preamble. Mesa has no compute queue on
gfx1013 (`cq_gfx1013_run.txt`), so RADV's compute-queue preamble is taken on navi10 (GFX10, 2
SEs): the same 16 registers and values as the gfx1013 block. Four controls, each seen.

### On the board: instanced cubes per pixel (step 4, `20261106-111300-phase4-inst`, PASS 5/5)

`inst_test` (`tests/plans/perf-inst.tests`, gfx-ok) records ONE draw of N cubes through
`cube_inst.vert`: `ariel_cmd_set_num_instances(N)`, `ariel_cmd_set_start_instance(F)`, the
per-instance buffer of F + N entries (xyz offset, w = 1.0) at binding 1, the rest as phase 3's
cube (36 16-bit indices, the UBO matrix, the checker texture, cull back, D32 LESS). Entries
0 .. F-1 are decoys (each grid offset moved by half a spacing). The reference (`inst_ref.h`) is
`tests/graphics/cube_ref.h`'s per instance, with three changes and their reasons in the header: the
camera at 7.0 (no vertex near the near plane: the reference does not clip), the facing from each
instance's own center, and a depth-tie band between instances (0 pixels fell in it in these
poses). Each instance must have at least 100 judged pixels every iteration. `make check` runs
the references and the controls' predictions on the CPU (`--ref-only`).

| Case | Result |
|---|---|
| `inst-16` (4 x 4 grid, 4 poses) | every judged pixel exact: 598,717 .. 598,932 judged per iteration, 33,133 .. 72,457 of them on cubes; each instance 104 .. 10,865 |
| `inst-16-f5` (from entry 5) | the same, exact: the start instance reaches the fetch index |
| `inst-1` | exact: one instance through the instanced path |
| control `count1` (`set_num_instances(1)`) | 62,908 and 22,673 wrong px, in 15 of 16 instances (all but instance 0), none outside: seen |
| control `start0` (start instance 0, entries 0 .. 15 read) | 30,356 and 5,854 wrong px, 14 of 16 instances, 960 / 66 decoy pixels outside the cubes: seen |

No kernel message. The count1 control's wrong pixels match the CPU's prediction (62,887 judged px
differ there; the board counts over the correct reference's judged pixels, so a few more). Not
judged on the board: `cube_iid.vert` (`gl_InstanceIndex` alone; its code and state are RADV's on
the CPU, and the per-instance path already exercises the InstanceID VGPR and the start-instance
SGPR it reads); depth (judged for the same pipeline by `tests/graphics/cube_test`).
