# libSceAgc specification: sources, init, register defaults, trinity mode

Part of the [libSceAgc specification](../libSceAgc-spec.md) (index).


Scope: the libSceAgc functions title A calls, in the order it calls them, as Ariel supplies them
(`sdk/PROPOSAL-agc-runtime.md`, approved 2026-11-07, option 1A; code in `system/libs/agc.c`).
Each section is added when the title reaches the function. Every module of title A together imports
136 libSceAgc functions, the executable 68 (`research/A-report.md`).

Sources, all read and evidence level 3 per `docs/PS5-ALIGNMENT.md`:

- **AnyPS5** commit `6c1efc7` (GPL-2.0-only): read only, no code or data copied. Its notes
  (`docs/dev/debt/libSceAgc.md`) record what its authors read from the console's library code or
  measured on a console; this page marks those "(AnyPS5 note)".
- **OpenAGC** commit `3c7e8072f0d7684e930454794fd5c02056946d73` (Apache-2.0), "clean-room
  PlayStation 5 Advanced Graphics Controller library": read for what the functions do. Its
  register-default table is no longer used ("Provenance" below).
- **Kyty** commit `4733b7e` (MIT): structure layouts, and most of the register defaults' keys, order
  and values (`research/clean-room/agc-defaults.md`).
- **prosper** `github.com/mattias800/prosper` commit `3ea5cb9` (no license: read only, nothing
  copied): its "console oracle" files (`prosper/tests/data/console_oracle/*.golden.tsv`, captured
  2026-10-08, the firmware is not stated) hold the bytes a console's libSceAgc wrote for given
  arguments. Measured, but by a third party with a harness Ariel has not seen; this page cites the
  row it uses. The rows themselves are in the local `private/` only (since 2026-12-22, see the index
  of this specification).

Nothing here was run on a PS5. What title A's own code shows (its call sites, disassembled from
the executable in `private/`) is marked "(title A)".

## sceAgcInit_0090

- Signature: `int sceAgcInit_0090(uint32_t *state, uint32_t version)` (Kyty `Graphics.cpp`
  `GraphicsInit`; AnyPS5 `DcbState/src/Init.cpp`).
- **Title A** passes a pointer to a static word and version **13** (`eboot.bin+0x3a4954`), and
  stops its start-up on a non-zero result (`+0x3a4962`).
- Behaviour: a console probe of the unversioned `sceAgcInit(&buf, 8)` answered 0 and wrote
  nothing (AnyPS5 note, `libSceAgc.md:11`); the `_0090` form checks the pointer and calls it
  (same note; OpenAGC `src/game_compat.c`). Kyty accepts only version 8.
- Ariel: records the version and returns 0; writes nothing. A null `state` stops the run with a
  message: no source says what the console answers.

## sceAgcGetRegisterDefaults2 / sceAgcGetRegisterDefaults2Internal

- Signature: `void *f(uint32_t version)` (Kyty `Graphics.cpp:1307-1325`).
- **What the title does with the result (title A, `eboot.bin+0x3a489d`)**: it walks the type table
  12 bytes at a time comparing the key at +0 (for example `0xa20efc70`), takes the word at +4,
  `bank = word & 3`, `slot = (word & 0x3fc) >> 2`, reads `table[bank]` (a pointer at `header + 8 *
  bank`), then the group pointer at `table[bank] + 8 * slot`, then the group's first
  `{offset, value}` pair. A key it does not find leaves its all-ones sentinel.
- **Layout** (Kyty `RegisterDefaults`, `Graphics.cpp:766-775`, `offsetof(count) == 0x38` checked
  there; title A's walk): `0x00` four bank pointers (context, SH, uconfig, config), `0x20` four u32
  register counts, one per bank (title H reads them: "Batch 3" in
  `batch-1a-batch-3-lots-12a-12b.md`), `0x30` type table pointer, `0x38` type count. Each bank's
  groups lie one after another in slot order, so `bank[b][0]` starts one array of `counts[b]`
  registers (title H walks bank 0 so, `eboot.bin+0x274310`).
  Type entry: `{u32 key; u32 slot << 2 | bank; u32 0}`; the title masks the word to its low 10 bits.
  The full interface: `research/clean-room/agc-defaults.md` section 2.
- **Which table a version gets**: 10 and 12 one set of groups (128 public, 28 internal), 11 and 13
  the other (137 public, 24 internal), 7 a third (126 public, 21 internal; "Version 7" below), after the
  keys the titles look up; 8 has internal groups only (22), which the system sends; any other version stops
  the run with a message.
- **The data, since 2026-12-22**: written clean-room from permissive sources. One row per entry, each
  with its source or its reason, in `research/clean-room/agc-defaults.tsv`; the rules in
  `research/clean-room/agc-defaults.md`; `tools/agc_regdefs.py` generates `system/libs/agc_regdefs.c`
  and `sdk/src/initial_ctx.h` from them. **None of it is the console's measured data**, and it has
  not run on the board: section 10 of that file has the steps, one change at a time.
- **Provenance: why the earlier tables went.** Until 2026-12-22 Ariel used OpenAGC's tables. OpenAGC
  `3c7e807` says it converted them from another emulator's file (`src/register_defaults_v*.c` line 18,
  the docstring of `tools/convert_register_defaults.py`), and that file's format and version map are
  AnyPS5's, which is GPL-2.0-only. So the two were one source, not two (read 2026-11-12), rank 6 of
  `docs/PS5-ALIGNMENT.md`, "When the sources disagree", and the licence audit found Ariel's copy equal
  to AnyPS5's (`docs/DECISIONS.md`, 2026-12-22). AnyPS5 states no origin for the values, and its note
  says no console dump of the runtime table was compared (`libSceAgc.md:10`). Kyty (2022, its own
  format) is independent of both.
- **The number of groups has a console measurement behind it**, by a third party (ps5-vulkan `4bb0c8b`
  `src/color_runtime_defaults.h`, cited in AnyPS5's note; rank 4): 128 public entries on 10.x, 137 on
  12.02 and 13.x. It gives no internal value.
- **Version 8** (title H's `sceAgcInit(8)`; 2026-11-12): only the internal groups are used, written
  after the system preamble (`agc_internal_groups()`, `agc_defaults.h`). `sceAgcGetRegisterDefaults2(8)`
  stops: title H reads the unversioned `sceAgcGetRegisterDefaults()` ("Batch 3" in
  `batch-1a-batch-3-lots-12a-12b.md`), and no title asks a getter for 8.
- **Version 12** (title E, 2026-11-29): title E calls `sceAgcInit_0090(&static, 12)`, then
  `sceAgcGetRegisterDefaults2(12)` and `sceAgcGetRegisterDefaults2Internal(12)`, each from its own
  function that walks the type table 12 bytes at a time (count at +0x38, entries at +0x30, key at
  +0, `bank = word & 3`, `slot * 8 = (word & 0x3fc) * 2`, a missing key leaving an all-ones
  sentinel), title A's walk; a non-zero answer from sceAgcInit_0090 or either walk ends its start-up. It looks up
  128 public and 28 internal keys: exactly those title B looks up with version 10. Sources for the
  table of 12:
  - The libSceAgc module of title D's dump (`fakelib/`, read only, rank 2 if it is a console
    library, not proven: "sceAgcDcbContextStateOp_0100" in `context-state-op-and-board.md`): both
    getters (exports at module+0x9ed0 and +0xa0b0) switch on the version through a 13-entry jump
    table (module+0x1b7e8, +0x1b81c), and entries 10 and 12 are the same case in both. That case
    builds one table or another on a word of the module's (compared with `0x840f00`), the same for
    10 and 12; Ariel's version 10 answer stands for both.
  - OpenAGC's getters send 12 to 10 as well (`src/game_compat.c:644`, "SPRX-confirmed" for 0-12).

  Ariel: 12 hands out the version 10 tables, the same pointers as 10; the system preamble writes the
  version 10 internal groups for it (`agc_internal_groups()`); the context-state list of a first
  `sceAgcInit*(12)` is built from the version 10 context banks (487 pairs since 2026-12-22, the same
  pairs as version 11's list).
  The module's rule for 12 and versions below 11 (module+0x90ce..+0x9128): when
  libkernel's `sceKernelIsTrinityMode()` (its import at module+0x16f90, NID `tU5e3f9gSiU`; the
  implementer's reading of the stub's relocation, not confirmed independently by the review)
  answers non-zero in its low byte (`movzbl %al`), the list's pair of offset 0x212 takes `0x2400`; with no such pair the module prints
  "[libSceAgc] Default context state is incomplete. CxDepthEqaaControl::NumPsIterSamples will not
  work." and leaves the list. Version 10's context banks have no 0x212 (its 0x212 is an SH
  register), so on a trinity answer the message is printed; Ariel's libkernel answers 0 (the base
  console), so nothing changes in a run. Version 10 still builds no list (the claim covered 12 only;
  the same rule now applies to it). Test (`system/test_agc.c`): the tables of 12 are those of 10,
  every version 10 group by its key, version 11's data seen to differ (control); a first
  `sceAgcInit_0090(12)` in a process of its own: 487 sorted pairs, 0x202 = `0x00cc0010` (Kyty's
  value), no message on the base console, the message on a trinity answer, none for 13 (controls), 10
  without a list; the patch rule on a made-up list (0x212 patched, the others kept; no 0x212, nothing
  written); versions 9 and 14 stop. A trinity answer of `0x100` (low byte 0): no patch, no message
  (control of the low-byte rule). `make -C system check` builds `test_agc` five more times with
  `AGC_CTX_MUTATION` 1-5 (agc.c: 1 no version gate, 2 no trinity call, 3 the patch at 0x213, 4 the
  value 0x2401, 5 the whole answer instead of its low byte) and requires each to fail.
- **Version 7** (title I, SDK 1.00; read 2026-12-23): title I calls `sceAgcInit_0090(&static, 7)`, then
  `sceAgcGetRegisterDefaults2(7)` and `sceAgcGetRegisterDefaults2Internal(7)`, once each and in that order. It
  does not import the unversioned `sceAgcGetRegisterDefaults()` or `sceAgcGetDefaultCxStateFlat`. A non-zero
  answer to the init ends its start-up.
  - **Its walk** is title A's: 12-byte entries, count at +0x38, entries at +0x30, bank `word & 3`, slot
    `(word & 0x3fc) >> 2`. A missing key, or a NULL group, leaves an all-ones pair, no stop.
  - **Public keys: 126**, all with data already: version 10's 128 without `UcMemoryMappingMask` (0x4cc673a0) and
    `CxDualSourceBlendControl` (0xa6d12629). It copies 97 pairs of 43 groups (16 of the render target, 16 of the
    depth target, 10 of the viewport) and discards what it finds for the other 83 keys.
  - **Internal keys: 21**: version 8's 22 without `CxNggModeCntl` (0xd427322f). It uses none of what it finds, so
    these groups matter only as what the system writes after its preamble.
  - **7 is a version of its own**: in both getters of the libSceAgc module of title D's backup (above) the
    jump table's entry 7 is a case no other version shares, with a builder of its own, except on the module's
    `0x840f00` word, where every version up to 12 but 11 gets one table. Only the switch was read, not the tables.
  - **What is not shown**: that version 7's values equal the other versions'. The sources (Kyty's
    table is version 8's; AMD, RADV) do not tell versions apart, so Ariel gives a shared key the shared
    value. The number of pairs is confirmed by title I's copies for the 43 groups only. The two public keys and the internal one it does not ask for are left out.

  Ariel: tables of their own (`v7p`, `v7i` in the TSV, no new row); the preamble is followed by version 7's
  internal groups (3 context, 15 SH; `PA_SC_NGG_MODE_CNTL` keeps the preamble's 0x200, version 8's value); a first
  `sceAgcInit*(7)` builds the context-state list, 481 pairs, since title I calls
  `sceAgcDcbContextStateOp_0100` with operations 3 and 2. The module's trinity rule covers it (below 11): no
  0x212 pair, so a trinity answer would only print the message. Checked off the board: title I's own walk,
  run on these tables on a PC, finds every key and stores only their pairs. On the board (2026-12-23, title I's
  fifth run) both getters were called and its start-up went on; no GPU work has used the values yet.
- The table lives in memory of its own (allocated once per table, never freed), written
  before it is handed out; the same pointer on every call.
- Test (`system/test_agc.c`): every group found by its key through the title's own lookup, with its
  registers; the tables equal to the TSV, which the test reads itself; one value per offset in a
  version; the slots in the order of the keys; the register counts per bank; two of Kyty's values
  (CB_COLOR_CONTROL `0x00cc0010`, DB_ALPHA_TO_MASK `0x0000aa00`); versions 6, 9 and 14 and a getter for
  8 stop. Controls: one expected value changed gives exactly one mismatch, and builds with defective
  data (`tools/agc_regdefs_test.py --mutant`) must fail.

## sceAgcGetIsTrinityMode

- Signature: `int sceAgcGetIsTrinityMode(uint8_t *flag)`.
- Behaviour (AnyPS5 note, `libSceAgc.md:19`, read from the SDK 9.04 library's code): stores
  libkernel's `sceKernelIsTrinityMode()` result through the pointer as one byte and returns it; no
  error path (a null pointer faults on the console).
- **Title A** passes the address of a static byte (`eboot.bin+0x3a49b7`), ignores the result, and
  reads the byte back through a getter that returns `flag != 0` (`+0x3a49d0`).
- Ariel: as described; `sceKernelIsTrinityMode` answers 0, the base console (`kernel_time.c`). A
  null pointer stops the run with a message (instead of a fault). Test: the byte and the result for
  both answers of libkernel, and the byte after it untouched.

