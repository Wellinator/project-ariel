# libSceAgcDriver specification: the resource registry (title D) and the flat slot of a pixel shader

Part of the [libSceAgcDriver specification](../libSceAgcDriver-spec.md) (index).

## The rest of the resource registry, title D (2026-11-23)

The resource registry is the debugger's list of GPU resources. Title D imports 11 more of its
functions (NIDs hashed with `tools/ps5scan/ps5scan.py nid()`, checked by `system/check_nids.py`).
How the PS5 solves it: a retail system has no registry. Every owner or resource call answers
`RESOURCE_REGISTRATION_UNAVAILABLE` 0x8A6C9018 and ignores its arguments. Nothing is missing to
do the same. The earlier calls (`Init`, `QueryUserMemoryRequirements`, `MaxNameLength`,
`RegisterDefaultOwner`, `GetDefaultOwner`, `RegisterOwner`, `RegisterResource`,
`UnregisterResource`) are in `agc_driver.c` with their sources.

| Function (NID) | Signature (AnyPS5 `Resource/src/Registration.cpp`) |
|---|---|
| `sceAgcDriverRegisterGdsResource` (`emP3ckeS2uo`) | `int f(u32 *res, u32 owner, u32 gds_offset, u32 gds_size, const char *name, u32 type, u64 user)` (:72-81) |
| `sceAgcDriverUnregisterOwnerAndResources` (`ZLJk9r2+2Aw`) | `int f(u32 owner)` (:62-65) |
| `sceAgcDriverUnregisterAllResourcesForOwner` (`SCoAN5fYlUM`) | `int f(u32 owner)` (:83-86) |
| `sceAgcDriverGetOwnerName` (`LepGrgk77sM`) | `int f(u32 owner, const char **name)` (:107-111) |
| `sceAgcDriverGetResourceName` (`M9yBzRKkjPc`) | `int f(u32 res, const char **name)` (:113-117) |
| `sceAgcDriverGetResourceType` (`rI9lNAXPMIw`) | `int f(u32 res, u32 *type)` (:119-123) |
| `sceAgcDriverGetResourceUserData` (`ls4jfY576lw`) | `int f(u32 res, u64 *user)` (:125-129) |
| `sceAgcDriverSetResourceUserData` (`VOMSpd9+vxU`) | `int f(u32 res, u64 user)` (:131-135) |
| `sceAgcDriverGetResourceBaseAddressAndSizeInBytes` (`NghWEUXp1qM`) | `int f(u32 res, void **mem, size_t *size)` (:137-142) |
| `sceAgcDriverGetResourceShaderGuid` (`mXn+K9E-wOA`) | `int f(u32 res, void *guid)` (:144-148) |
| `sceAgcDriverFindResourcesPublic` (`5l3IfCFJxBs`) | `int f(const void *callback, void *user)` (:150-154) |

- **Answer:** each returns 0x8A6C9018 and writes no out-parameter. A null or bad argument gives
  the same answer, since nothing is read or written. Sources: AnyPS5 `6c1efc7` and `5e58891`
  (both the same for these 11), level 3. AnyPS5's own test checks the out-parameters are not
  written (`core/libs/tests/GuestAgcDriverResources.cpp:62-77`).
- **The stand-in in title D's dump** (`libSceAgcDriver.sprx` in its `fakelib/`, read only): its
  exports for these 11 NIDs, and for `RegisterOwner`, `RegisterResource`, `UnregisterResource`
  and `GetDefaultOwner`, only return 0x8A6C9018 and write no argument either. The sources agree,
  so no choice under rule 2.5 was needed.

**Tests.** `test_agc_driver` (102 checks, 28 of them new): the 11 answers with real and null
arguments, sentinels in every out-parameter left unchanged (type, user data, base and size,
names, the 16 guid bytes, the GDS handle). Control (must fail): `GetResourceType` expected to
answer 0, and a planted write to its out-parameter, are both reported wrong.
Unproven: the console itself. No retail answer has been measured on a PS5. The two sources above
agree, but they are not a PS5 run.

## The flat slot of a title's pixel shader (2026-11-15)

`sdk/PROPOSAL-flat-slot.md`, approved 1A 2A 3A 4A; `system/libs/agc_flat_slot.c`. A deviation
(`docs/PS5-ALIGNMENT.md`, "Known deviations").

- **What.** At each draw of a buffer that points `SPI_SHADER_PGM_LO_PS` at a program, the walk
  passes the program's address and its flat inputs (`SPI_PS_INPUT_CNTL_0..31`, context
  0x191 + n, true flat: `FLAT_SHADE` [10] set and OFFSET's bit 5 clear, as the buffer wrote them
  by that draw; one it did not write holds the preamble's `CLEAR_STATE` 0). The first time a program address is drawn with a flat
  input, the program is scanned to its end and each `v_interp_mov_f32` of P10 or P20 (VINTRP,
  op 2, VSRC 0 or 1) on a flat attribute gets VSRC 2 (P0), in the title's memory, before the
  buffer goes on. One log line per program: `[agcdriver] flat slot: the pixel shader at <va>
  (<bytes> bytes): <n> v_interp_mov P10 / P20 -> P0 on flat attribute(s) <list>`.
- **The scan.** Instruction by instruction, by gfx10's encodings (LLVM `SIInstrFormats.td`, each
  form checked with `llvm-mc -mcpu=gfx1013 -show-encoding`): literals (SRC 255 in SOP1 / SOP2 /
  SOPC / VOP1 / VOP2 / VOPC / VOP3 / VOP3P, the K of `v_madmk` / `v_madak` / `v_fmamk` /
  `v_fmaak`, `s_setreg_imm32_b32`), the SDWA / DPP / DPP8 word, MIMG's NSA dwords. It ends at the
  first `s_endpgm` (or `_saved`, `_ordered_ps_done`) no forward branch before it jumps past, as
  the dumper. It stops with a name on an encoding it does not know, a program running past
  GPU-visible memory, an attribute past 31, and memory with no program in it.
- **The scan's end** (2026-12-28). The program's length has no bound of Ariel's own. The first one, 64 KiB,
  was the dumper's, with no source in the hardware, and stopped title D's play at a talk with an NPC.
  64 zero dwords in a row that no forward branch passes over are memory with no program: on gfx10 a zero
  dword is no instruction (`llvm-mc -mcpu=gfx1013 -disassemble`: `v_illegal`; gfx9's `v_cndmask_b32`),
  where the scan read it as any VOP2. The number is Ariel's choice (256 bytes, a program's alignment);
  fewer pass as before. Such a stop looks for up to 1 s whether the code arrives and says it: if it does,
  the walk reads too early (code that a packet of the same buffer writes cannot arrive, the buffer is not
  on the GPU yet). The cost of no bound: other data left at the address that decodes to an `s_endpgm`
  past 64 KiB is now taken for the program, where the old bound stopped, and a word in it that looks
  like a read of a flat input is rewritten in the title's memory. Every
  failed scan leaves the program's bytes, as the title wrote them, in
  `/tmp/ariel-flat-slot-<pid>-<va>.bin` (4 KiB past the failure, 1 MiB at most). Title D
  met the first: with the bound gone the same talk passed (the author's play, 2026-12-28). Tests: `test_agc_submit` "flat scan"; controls m67 to m69.
- **Kept.** A table by address with the first 8 dwords (after the rewrite) and the words
  rewritten. Other first dwords, or a rewritten word back on P10 / P20 (the title uploaded the
  code again), make it a new program, scanned again. A program first drawn with no flat input is
  kept unscanned and scanned (read only) the first time it is drawn with one.
- **Stops (3A).** An attribute the program reads with P10 / P20 that was flat at its first draw
  and is not flat now, or the reverse: the word is wrong for one of the two draws.
- **Passthrough and default inputs** (2026-12-09, `sdk/PROPOSAL-flat-slot-amendment1.md`, 5A and
  6A as approved). Only a true flat input (`cntl & 0x420` == 0x400) counts as flat. A passthrough
  input (0x420, FLAT_SHADE with OFFSET's bit 5; RADV's "explicit" input, Mesa `radv_cmd_buffer.c`
  `offset_to_ps_input`) is not: on gfx1013 its P0 / P10 / P20 give the raw v0 / v1 / v2
  (`uv-slots-pass`, `docs/BOARD-FACTS/hardware-memory-raster.md`), as on the console, so its reads
  are left as the title wrote them. A program first drawn with passthrough inputs is not rewritten,
  and its later smooth draw is not a change of kind (title F's 3A stop at 0x210802cb00). A read
  rewritten at a true flat draw that meets a passthrough input later still stops (its P0 would give
  v0 where the title reads v1). One case passes: the input later a default value (`cntl & 0x420`
  == 0x20) and every rewritten read of it on a channel (ATTRCHAN) whose DEFAULT_VAL constant is 0
  (DEFAULT_VAL [9:8] 0..3 = (0,0,0,0) (0,0,0,1) (1,1,1,0) (1,1,1,1), Mesa
  `src/amd/common/nir/ac_nir.h` `AC_EXP_PARAM_DEFAULT_VAL_*`): a default gives the constant in P0
  and 0 in P10 / P20 on gfx1013 (`uv-slots-default1/-3`), so the rewritten word reads what the
  title's word read. A constant 1 on such a channel stops. An input with FP16_INTERP_MODE [19]
  (`gfx10.json`) at a rewritten read is never classified: it stops, its reason naming every
  attribute that changed and then `attribute(s) <n> now with FP16_INTERP_MODE (fp16, not
  classified ...)`, and the 3A record decodes the bit. An fp16 input keeps the approved 1A rule:
  with FP16_INTERP_MODE, OFFSET's bit 5 means a half not produced, not passthrough
  (`system/libs/agc_shader.c` `interp_value` writes 0x80420 | OFFSET | FLAT_SHADE for a matched
  flat fp16 input), so FLAT_SHADE alone makes it flat and its reads are rewritten as before. The
  check runs only at a draw whose kind changed and keeps no state. `test_agc_submit` (553 -> 572 checks): passthrough first draw
  0x422 / 0x423 (no line, words unchanged), later 0x2 / 0x3 (passes), later 0x402 / 0x403 (stops);
  rewritten at 0x402, later 0x422 (stops); title H's 0x402..0x407 (rewritten, its line); rewritten
  at 0x402, later 0x120 on .x / .y (passes), 0x320 (stops), 0x80120 (stops, fp16; with attribute
  3 smooth at the same draw both named); a .w read, later 0x120 (stops), 0x220 (passes); .x with
  .w, either order, later 0x120 (stops); a first draw with fp16 0x80422 (rewritten). Controls: `test_agc_submit_m24`
  (`AGC_FLAT_PASS_MUTATION=1`, FLAT_SHADE alone flat) fails the passthrough checks;
  `test_agc_submit_m25` (`AGC_FLAT_DEFAULT_MUTATION=1`, every default input stops) fails the two
  that pass on a constant 0.
- **What the 3A stop records** (2026-12-09, a diagnosis: the run stops where it stopped before).
  Title F stopped here (program 0x20f4c32800, attributes 2 3) with nothing to tell a truly smooth
  input from a default one. Each kept program now holds every P10 / P20 read (dword, the slot the
  title wrote, attribute, channel, rewritten or not) and the `SPI_PS_INPUT_CNTL_0..31` of its
  first draw; the walk keeps the packet that last set `SPI_SHADER_PGM_LO_PS`. Before the stop,
  lines `[agcdriver] flat slot 3A: ...`:
  - the program's address and size, and `SPI_SHADER_PGM_LO_PS set by SET_SH_REG at dword <n>
    (<header>)` or `by LOAD_SH_REG_INDEX at dword <n> (<header>), its pair at <va>` (`of the jump
    target <va>` when the packet lies in one);
  - per input read with P10 / P20: `SPI_PS_INPUT_CNTL_<n> now <value> (OFFSET .., DEFAULT_VAL ..,
    FLAT_SHADE ..: <kind>); at the first draw <value> (...)`, fields from Mesa
    `src/amd/registers/gfx10.json` (OFFSET [5:0], DEFAULT_VAL [9:8], FLAT_SHADE [10]); kind by
    `value & 0x420`: 0 smooth, 0x400 flat, 0x20 `default` with DEFAULT_VAL's vector (0,0,0,0)
    (0,0,0,1) (1,1,1,0) (1,1,1,1) (Mesa `radv_cmd_buffer.c` `offset_to_ps_input`, `src/amd/common/nir/ac_nir.h`
    `AC_EXP_PARAM_DEFAULT_VAL_*`), 0x420 `passthrough (0x420)` (the same function's "explicit"
    input), `, FP16_INTERP_MODE 1` before the kind when bit 19 is set. A passthrough input is
    not flat since amendment 1 (above);
  - per read: `read at +<offset>: v_interp_mov P10|P20 attr<n>.<x|y|z|w>, rewritten to P0` or
    `, as the title wrote it`;
  - `s_getpc_b64 <count> (first at +<offset>), s_setpc_b64 .., s_swappc_b64 ..` (SOP1 ops 0x1f,
    0x20, 0x21, LLVM `SOPInstructions.td`; llvm-mc `-mcpu=gfx1013`: `s_getpc_b64 s[4:5]`
    0xbe841f00): whether a copy of the program elsewhere would have to relocate them;
  - `the program as the title wrote it (<bytes> bytes, <n> rewritten read(s) put back):
    /tmp/ariel-flat-slot-<pid>-<va>.bin` (mode 0600, the whole program, written only at
    this stop), or why it was not written.
  `test_agc_submit` (523 -> 538 checks): a smooth input (SET_SH_REG) and a default one
  (`0x220` since amendment 1, `0x120` before; LOAD_SH_REG_INDEX, a program with `s_getpc_b64` and an `s_setpc_b64` behind a branch),
  each line's decoded values, the file's bytes equal the program before the rewrite (mode 0600);
  controls: the memory still holds the rewritten words (the passthrough control of then, 0x423 not
  stopping, is a stop since amendment 1);
  `test_agc_submit_m21` (`AGC_FLAT_ORIG_MUTATION=1`, the original slot not kept) fails the 4
  reads / file checks.
- **Off.** `ARIEL_FLAT_SLOT=0` leaves the reads as the title wrote them (a test control).
- **Checked.** `test_agc_submit` (219 -> 280): the lengths of 36 llvm-mc encodings and an unknown
  one; a program with flat P10 and P20 reads (rewritten), a smooth P10 read, a p1 read, a literal
  that is the word of a P10 read, a P0 read and a word past the end (untouched), a flat read past
  the first `s_endpgm` a branch jumps over (rewritten); drawn again, nothing changes; uploaded
  again, rewritten again; both 3A stops and their controls; an unknown encoding and a program
  past GPU-visible memory stop. Controls: `ARIEL_FLAT_SLOT=0` changes nothing, and the same child
  without it sees the program changed. Offline on the board's dumps (not versioned, a scratch
  tool linking this file): the scan's instruction lengths equal llvm-mc's on all 31 distinct
  pixel shaders dumped from titles B and H (7860 instructions); control: the VOP3 literal rule
  removed, 3 programs differ. On H's 2432-byte interface shader with attributes 2-7 flat: 22
  bytes change, llvm-mc's listing differs in exactly the 22 reads, `p10` -> `p0`; its background
  shader (21632 bytes) is left as it is.
- **On the board** (`20261115-174425-system`): one `flat slot` line for H's shader (22 reads),
  its glyphs and top bar in the frames; with `ARIEL_FLAT_SLOT=0` none (`docs/BOARD-FACTS/community-and-milestones.md`).
