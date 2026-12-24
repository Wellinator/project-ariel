# libSceAgc clean-room specification: rules for the implementer, the cut, common facts

Part of the [libSceAgc clean-room specification](../av-agc.md) (index; the section numbers are the
whole specification's).

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; what remains of `system/libs/agc_shader.c` and
  `system/libs/agc_cb.c` after the cut (both keep their header comments, structs, the command-buffer
  helpers and every function not cut); `system/libs/agc_private.h`, `system/libs/process.h`,
  `sdk/include/ariel/pm4.h` and `sdk/include/ariel/cmdbuf.h` (PM4 opcodes and fields with their Mesa
  / kernel citations); `system/libs/agc_submit.c` (the parser that reads these packets back);
  `system/test_agc_shader.c`, `system/test_agc_cb.c`, `system/Makefile`, `system/libs/nid_table.c`;
  Mesa `src/amd` (`common/sid.h`, `registers/gfx10.json`, `common/ac_cmdbuf_cp.c`,
  `vulkan/radv_*`), the kernel's `drivers/gpu/drm/amd/amdgpu/nvd.h` / `soc15d.h`, AMD PAL's public
  PM4 headers. The pinned Mesa is `/opt/src/mesa-26.2.6` in the `ariel-mesa` image
  (`docs/WORKFLOW/sources-and-radv-reference.md`); no Mesa or kernel tree is on the PC.
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are
  evidence for the spec writer only); `private/license-audit-20261208/`; the removed code in any
  form (`git log -p`, `git show`, `git blame`, `git diff` or an old checkout of either file);
  `research/libSceAgc-spec/` (its sections on these functions describe the old code step by step;
  everything needed from it is restated here).
- Run the cut with `bash research/clean-room/cuts/av-agc.sh` from the repository root **without
  opening the script**. It prints only line counts. It refuses (exit 1) if either file changed since
  this spec was written; then ask the main session.
- Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 2 Sony's code in the
  author's dumps (a title's or a system module's call sites, read in disassembly); 4 a third party's
  measurement or firmware reading as reported (here: prosper's console oracle
  `agcbuild.golden.tsv` / `agc.golden.tsv`, the bytes a console's libSceAgc wrote, captured
  2026-10-08; OpenAGC 3c7e807, Apache-2.0, where it names the firmware or SPRX address it read);
  5 two emulators that agree; 6 one emulator alone (AnyPS5 6c1efc7 unless said). Where a fact is
  cited to an emulator it is restated here so the source is not needed.
- PM4 opcodes and fields come from Mesa / the kernel / PAL as cited; never add one this file or
  those sources do not name (`CLAUDE.md` rule 2).

## 1. The cut

`bash research/clean-room/cuts/av-agc.sh` (tried on a copy 2026-12-21: exit 0; `agc_shader.c`
1190 -> 723 lines in 6 spans, `agc_cb.c` 3069 -> 2859 lines in 5 spans). Each removed span leaves
one marker line `// clean-room: lines:A-B removed (research/clean-room/av-agc.md)`.

In `agc_shader.c`:
- the table that gives each shader type its program register (with its comment and the
  register-offset macros it used); `sceAgcCreateShader` still calls it by its old name, so the
  implementer writes a replacement (section 3.1) and changes that one call;
- in the GS oversubscription: the counters and getter of the comparison with a second reference,
  the comment of the exported value function, the lines that compute the number of waves a
  subgroup takes, and the tail of `sceAgcGetGsOversubscription` after the stages are read (the
  calls, the store of the two values, the comparison and its log). Section 3.2;
- everything after `sceAgcGetShaderInstrumentation`: the three interpolant-mapping imports with
  their helpers, constants and comments; `sceAgcLinkShaders`; the fusion pair with its helpers,
  constants, the size/alignment struct and the exported shared-VGPR helper. Sections 3.3-3.5.

In `agc_cb.c`:
- the comment of `sceAgcDcbWaitRegMem`, the frame writer and `sceAgcDcbWaitRegMem` (the two
  opcode macros `PM4_OP_WAIT_REG_MEM_AGC` / `PM4_OP_WAIT_REG_MEM64_AGC` stay, the patch functions use
  them); `sceAgcAcbWaitRegMem` with its comment. Section 3.6;
- the DMA_DATA writer with both imports and the comment. Section 3.7;
- the COPY_DATA writer with both imports and their comments. Section 3.8.

What stays and must not change: every other function of both files (in particular
`sceAgcCreateShader` apart from the one call, `sceAgcCreatePrimState`, `sceAgcUpdatePrimState`,
`sceAgcGetGsPrimPayload`, the instrumentation pair, the patch functions, `cb_alloc` / `pkt` /
`cb_stop`, the WAIT frame checker used by the patches). Stale comments left in kept code that
mention the cut functions may be reworded.

## 2. Common facts

- **Calling convention.** SysV x86-64; every function is reached through `system/libs/nid_table.c`.
- **The shader header** (`struct agc_shader`, kept in `agc_shader.c`, its layout cited there):
  `user_data` +0x08, `code` +0x10, `cx_registers` +0x18, `sh_registers` +0x20, `specials` +0x28,
  `input_semantics` +0x30, `output_semantics` +0x38, `num_input_semantics` u32 +0x50,
  `scratch_size_dw_per_thread` u16 +0x54, `num_output_semantics` u16 +0x56, `type` u8 +0x5a,
  `num_cx_registers` u8 +0x5b, `num_sh_registers` u8 +0x5c. A register list is an array of
  `{u32 offset, u32 value}` pairs (`struct agc_reg_pair`); SH offsets are dwords from 0xB000,
  context offsets dwords from 0x28000, uconfig offsets dwords from 0x30000 (Mesa `gfx10.json`).
  The specials block (`struct agc_specials`, kept) holds VGT_SHADER_STAGES_EN at +0x08.
- **Shader types** (AnyPS5 `ShaderBinaryType`, rank 6; Kyty agrees on 1 and 2, rank 5 for those):
  0 compute, 1 pixel, 2 geometry (the whole stage), 3 hull (the whole stage), 4 geometry front
  half, 5 hull front half, 6 geometry back half, 7 hull back half, 8 fetch.
- **Error codes** (AnyPS5 `ShaderConstants.hpp`, rank 6, the code values corroborated by Sony's own
  wrappers that test for them, rank 2): `0x8a6c0005` GRAPHICS5_ERROR_INVALID_SHADER_PROGRAM,
  `0x8a6c0008` INVALID_SHADER_HALVES (also "wrong type" in JobManager's wrappers), `0x8a6c000a`
  (a null pointer, answered by the wrappers before the import), `0x8a6c000b` (an argument out of
  range, wrappers only).
- **Stops.** Where the console's answer is not known Ariel stops the run with `ariel_stop` and a
  line naming the function and the reason (`docs/DECISIONS.md`, "no false-positive stubs"). The
  wording is the implementer's.
- **Command buffer and allocation**: kept in `agc_cb.c`. A writer returns its first dword's address.
  PM4 type-3 header: `PM4_PKT3(op, count)` (`sdk/include/ariel/pm4.h`), count = body dwords - 1.
