# Pinned Mesa: RADV + ACO without a GPU

`ariel-mesa:26.2.6-f44`, built on top of `ariel-dev:f44` (the main image does not change):

```sh
docker build -t ariel-mesa:26.2.6-f44 docker/mesa/       # ~6 minutes, 2.7 GB
```

Why: from Phase 3 on, ACO (Mesa's compiler, used by RADV) is the SDK's main
shader compiler, so that Ariel and RADV run the same GPU code and the Phase 5
comparison isolates the API/driver cost (`tests/compute/README.md`, compiler decision).

| What | Value |
|---|---|
| Mesa | 26.2.6, the version Fedora 44 packages. The board's Bazzite ships **26.2.4** (`mesa-vulkan-drivers-26.2.4-1.fc44`, run `20261104-140648-phase2`): before the Phase 5 comparison, pin to 26.2.4 or diff ACO between the two |
| Tarball | `archive.mesa3d.org`; SHA-512 equal to Fedora dist-git `rpms/mesa` f44 `sources`; SHA-256 pinned in the Dockerfile |
| Built | RADV with ACO only (`-Dllvm=disabled -Damd-use-llvm=false`), AMDGPU drm-shim, `amdgpu_dump_states`; no GL, no WSI, no video |
| Local patch | a **gfx1013** drm-shim entry (`gfx1013_device.inc`, the board's `amdgpu_dump_states` output; added by `add_gfx1013.py` in its own layer, so only `amdgpu_devices.c` rebuilds) |
| Extra package | `python3-packaging` (Mesa's meson.build checks the mako version with it) |

## First result (2026-11-04): ACO compiles offline through the drm-shim

`tools/aco_probe` creates one compute pipeline from SPIR-V and prints RADV's
statistics and internal representations (`VK_KHR_pipeline_executable_properties`).
Nothing is submitted.

```sh
docker run --rm -v <repo>:/work -w /work/tools/aco_probe ariel-mesa:26.2.6-f44 make run GPU_ID=navi10
```

The fill (`tools/aco_probe/fill.comp`: address and value as push constants)
on the emulated **navi10** (gfx1010):

| Compiler | Instructions | Arguments |
|---|---|---|
| hand-written (`tests/compute/fill.s`) | 6 | s[0:1] address, s2 value, s3 workgroup id |
| ACO via RADV, navi10 | 8 (48 bytes; 4 VGPRs) | push constants inlined in user SGPRs: s[2:3] address, s4 value; s5 workgroup id; s[0:1] RADV's scratch ring arguments |
| LLVM (`tests/compute/fill_cl.cl`) | 12 | kernarg in memory behind s[4:5] |

Limits, stated plainly:

- ~~The emulated chip is navi10, not gfx1013.~~ Fixed 2026-11-04: Mesa 26.2.6 knows
  the BC-250 (`CHIP_GFX1013` in `amd_family.h`) but had no drm-shim entry. The
  entry now comes from `amdgpu_dump_states` run on the board (`tests/plans/tools-mesa.tests`,
  run `20261104-185938-tools-mesa`; read-only `AMDGPU_INFO` queries), minus the dump's
  `.pci` / `.drm` blocks (not fields of `struct amdgpu_device`). `make run GPU_ID=gfx1013`
  selects it; an unknown id aborts (control).
  Cross-check: the fill compiled by the emulated gfx1013 (Mesa 26.2.6) and by the
  board's own RADV (Mesa 26.2.4, `aco-probe` in the same run) has the same code hash,
  **3203040710** (48 bytes, 8 instructions, 4 VGPRs). Limit: navi10 gives the same
  hash for this trivial shader, so the match does not exercise gfx1013-specific rules.
- **No hex disassembly:** RADV disassembles through LLVM, which this build
  leaves out, so the "Assembly" representation is ACO's own listing. Our own
  tool around `aco_compile_shader()` will get the code bytes directly.
