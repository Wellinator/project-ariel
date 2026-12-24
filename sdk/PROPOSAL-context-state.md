# Proposal: the context-state operations of `sceAgcDcbContextStateOp_0100` (2026-11-23)

Status: **implemented 2026-11-24 (uncommitted)**; **approved 2026-11-23 by the author's "prossiga" after the measurement**: C-A without the two
CONTEXT_CONTROL shadow packets (a recorded deviation), operation 1 in the `_0100` form too, and
first a board case with the push and its pop in two submitted buffers. Earlier: proposed
2026-11-23. The measurement was run on 2026-11-23
(section "The result so far"): push, pop, the defaults list and the label block work; the shadow
enables hung the board.

## What is needed

Title D brackets each pass's draws with `sceAgcDcbContextStateOp_0100(buf, 3)` and
`sceAgcDcbContextStateOp_0100(buf, 2)` (7 and 9 of the 18 call sites read, one passes 1). Ariel
writes only operation 1 and stops by name at any other (`system/libs/agc_cb.c`, around line 1669).
The words of all four operations are read and sourced (`research/libSceAgc-spec/context-state-op-and-board.md`,
"sceAgcDcbContextStateOp_0100, the four operations"); what is missing is how they are carried out
on this board.

## Facts

- **The words** (spec section above; sources: the libSceAgc module of title D's dump, whose
  plain form equals the measured rows `agcbuild_DcbContextStateOp_a-c` word for word, rank 2 if it
  is the console's library; OpenAGC `3c7e807` `game_compat.c:3103-3161`; AnyPS5 `5e58891`
  `ContextState.cpp:15-60` for the sizes):
  operation 3 = a 22-dword block S on a library-owned 8-byte label (COND_EXEC, RELEASE_MEM with an
  interrupt, ATOMIC_MEM), CONTEXT_CONTROL `0 0x80018001`, CLEAR_STATE `1`, and a 5-dword load R of
  the library's flat list of context-register defaults (128 bytes); operation 2 = CONTEXT_CONTROL
  `0 0x80018003`, S, CLEAR_STATE `2` (108 bytes); operation 1 = S, CONTEXT_CONTROL `0 0x80018001`,
  CLEAR_STATE `1` (108 bytes); operation 0 = R (20 bytes).
- **The meaning**: CLEAR_STATE's body is the CP's `cmd`: 1 `push_state`, 2 `pop_state`, 3
  `push_clear_state` (Mesa 26.2.6 `src/amd/packets/cp_pm4_table_data_gfx11.json`; the table is
  GFX11's, Mesa has none for GFX10). So 3 saves the context state and loads the defaults, 2
  restores it. Level: the words are rank 2/3; their effect on gfx1013 is not known.
- **Nothing on this board has run them.** Mesa writes CLEAR_STATE with body 0 only
  (`radv_queue.c:704`) and never push or pop; amdgpu sets up no CP shadow memory on GFX10 (no
  `emit_gfx_shadow` in `gfx_v10_0.c`; `cp_gfx_shadow` is GFX11's, `gfx_v11_0.c:699`, linux
  v6.18.62). A packet the microcode does not expect can hang the graphics ring; the kernel then
  resets it after its 10 s job timeout (`amdgpu_device.c:4370`).
- **Ariel's walker** refuses ATOMIC_MEM in a graphics buffer (`agc_submit.c`, class A step 2) and
  lets any CONTEXT_CONTROL and CLEAR_STATE pass unread.
- **Ariel's preamble** writes CLEAR_STATE 0 before each title buffer (`agc_submit_gpu.c`). Whether a
  state pushed in one buffer survives that and the kernel's own packets until a pop in a later
  buffer is not known. Not read: whether title D's 3 and its 2 are always in the same buffer.
- **The interrupt** of S's RELEASE_MEM (INT_SEL 4, a context id naming the operation) is read by
  the console's driver; what amdgpu does with it was not read.
- **Operation 1 as Ariel writes it** is the plain form's 5 dwords, 22 short of the `_0100` form,
  and its CLEAR_STATE `1` is a push nothing pops. Title B imports the function; whether a title B
  buffer carried it to the GPU was not looked up.

## Options

**C-A, the console's words, carried out by the CP (closest to the PS5).** `sceAgcInit` allocates the
library's label (`{0, 1}`) and its defaults list in GPU-visible memory; `_0100` writes the four
operations word for word; the walker accepts exactly these packets (ATOMIC_MEM only on the
library's label, the two CONTEXT_CONTROL bodies, CLEAR_STATE 1 / 2 / 3, the load of the library's
list) and still refuses any other. Operation 1 becomes the `_0100` form. Size: `agc_cb.c`,
`agc_submit.c`, `sceAgcInit`'s allocation, tests with controls; about one session. Works only if
the measurement's case `full` passes and the push survives where title D needs it to.

**C-B, the console's words in the buffer, the save and restore done by Ariel's submission.** The
title's buffer holds the console's sizes and words; the walker keeps the context registers set
between an operation 3 and its 2 and writes the saved ones back at the 2, and the CP packets are
not run (how, if Ariel does not copy the title's buffer, is not settled here). A recorded
deviation; more code in the walker, and every context register write has to be tracked.

**C-C, keep the stop** until a source or a measurement settles it. Title D does not go on.

## Recommendation

Measure first, with the author at the board (below). If `full` exits 0, **C-A**; if push or pop
does not do what the words need, **C-B** as a recorded deviation. Operation 1 follows the same
answer (item 2 of "To decide").

## Where this differs from the PS5

C-A: none in the words; the console's kernel also tells the CP about its shadow memory, which
amdgpu does not, so C-A rests on the CP doing push and pop without it (the measurement). C-B: the
CP's save and restore replaced by Ariel's.

## The measurement (author present, not run)

`tests/plans/core-ctxstate.tests`, one case per command (`python tools\ariel.py test
core-ctxstate <case>`), in order: `readback` and `clear` (controls: a context register written and
read back with COPY_DATA), `cond-exec`, `push-pop`, `pushclear-pop`, `cc` (the shadow enables with
no shadow memory: the first case that may fault), `op1-op2`, `op3-op2`, `atomic`, `block`,
`block-int`, `full`. Each case is one IB that opens and closes with the kernel's own
CONTEXT_CONTROL / CLEAR_STATE 0 words, and waits 15 s, past the kernel's timeout, so a hang ends
in a ring reset (exit 2) rather than a frozen board. After every case the kernel log is read; a
ring timeout, an illegal opcode or a page fault ends the sequence and the board is rebooted.
Off the board, `make -C tests/core check` builds every case's IB and checks the sizes of
operations 3 and 2 (32 and 27 dwords).
Not covered: a push in one submitted buffer and its pop in a later one (with Ariel's preamble
between them).

## The result so far (2026-11-23)

Facts and runs: `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, "The context-state packets".
- `readback`, `clear`, `cond-exec`, `push-pop`, `pushclear-pop`: exit 0, no kernel line. CLEAR_STATE
  1 / 3 and 2 push and pop a context register on gfx1013 from a user IB, without shadow memory.
- `cc` hung the whole board (SSH lost, no ring reset): CONTEXT_CONTROL 0 0x80018001 / 0x80018003,
  the shadow enables of operations 1, 3 and 2, with no shadow memory set up.
- After the author's reset (ArielOS, 2026-11-23 22:12-22:17, one case per command): `atomic`,
  `block`, `block-int`, `op3-op2-nocc`, `full-nocc`: exit 0, no kernel line. The console's
  ATOMIC_MEM turns the label {0, 1} into {1, 0}; the label block skips its RELEASE_MEM on {0, 1}
  and runs it on {1, 0} (the interrupt with a context id, nothing in the kernel log); operation 3's
  push and defaults list then operation 2's pop give 0x3f000000 (the list's value), 0x3f400000
  (written inside), 0x3e800000 (back); `full-nocc`, every word but CONTEXT_CONTROL's, leaves the
  label {0, 1} as it found it.
- `push-2sub` (2026-11-23 22:29, after the approval): operation 3 in one submission, Ariel's system
  preamble and operation 2 in the next: the preamble left the register at 0, the pop gave
  0x3e800000 back, the label {0, 1}, exit 0, no kernel line. A push survives into a later
  submitted buffer.
- Not run: `op1-op2`, `op3-op2`, `full` (they carry `cc`'s packet). The kernel log of `cc`'s boot
  is lost (no pstore on ArielOS).

What it means for the options (not decided): C-A with every word carries the packet that hung the
board. **C-A without the CONTEXT_CONTROL shadow enables** (the console's push, pop, defaults list
and label block, word for word, the two CONTEXT_CONTROL packets left out because amdgpu sets up no
shadow memory on GFX10; a recorded deviation) now rests on `full-nocc`, which passed. Still not
covered: a push in one submitted buffer and its pop in a later one, with Ariel's preamble
(CLEAR_STATE 0) between them. Open: why `cc` hung, and whether the PS5's kernel sets up the shadow
memory these enables need (`docs/PS5-ALIGNMENT.md` has no entry for it).

## To decide

1. Run the measurement with the author at the board, one case per command, as the plan says?
2. After it: C-A if `full` passes, C-B otherwise (recommended), or C-C until then?
3. Operation 1 changed to the `_0100` form together with operations 2 and 3?
4. Add a case for a push and its pop in two submitted buffers before choosing C-A?
