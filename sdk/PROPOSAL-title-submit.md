# Proposal: the title's first command buffer on the GPU (2026-11-08)

Status: **approved 2026-11-08** (a bare "prossiga": options 1A, 2A, 3A). Item 1 of "Concretely"
implemented 2026-11-08: `ariel_cmd_gfx_system_preamble()` in `sdk/include/ariel/draw.h`;
`ariel_cmd_gfx_default_state()` records the same 257 dwords as before the split (compared word
for word with the previous build), `make -C tests/graphics check` unchanged. Revised 2026-11-10: 1A's
"no PS5 defaults written by the system" no longer holds; the system preamble now also writes the
console's initial context (81 context registers, 92 since 2026-12-22,
`sdk/PROPOSAL-initial-context.md`, approved 1B), because title B draws on it without writing it.
Items 2-4 implemented 2026-11-08, with three changes found on the way ("As carried out" below): **title A's first
buffer ran on the GPU** (`20261108-074607-system`). Part III step 5, the item that follows
`sceAgcDriverSubmitDcb`'s walk and check (`research/libSceAgcDriver-spec/submit-dcb.md`). It applies
`sdk/PROPOSAL-agc-runtime.md` 2A (submission), 3A (GPU events) and 4A (video out) to the first
real buffer, and adds one function to the SDK's API (item 3).

## What is needed

Title A has recorded its first frame and handed it over (`20261108-063906-system`): 298 dwords,
49 packets, four dispatches, one indexed draw, a release with an interrupt, then its flip. The
walk finds nothing the GPU must not get. What is left: the state the GPU is in when the title's
first packet runs, the submission itself, the flip once the work before it is done, and the eq
event of the interrupt release.

## Facts from the sources and the board

- **The title's buffer as an IB** (`20261108-064341-part2`, `tests/agc/agc_cs --odd-ib`): a 7-dword IB
  at 16 mod 32 bytes, as the second IB of one amdgpu submission, runs to its last dword (control
  seen). Title A's buffer is 298 dwords at `..270`; it can be submitted where it lies, after an IB
  of the system's own.
- **What the title writes** (`20261108-064613-system`, the walk's census): 136 context registers
  (render target and depth `0x28040-0x28054`, `0x28c60..`; viewport and scissor `0x28250..`,
  `0x2843c..`; interpolants `0x28644-0x286c4`; blend `0x28780`, `0x287fc-0x28814`; stages
  `0x28b54`; MSAA `0x28bf8-0x28c34`; ...), 44 SH registers (its shaders' programs and user data)
  and 7 uconfig (`GE_CNTL 0x3096c`, `VGT_INDEX_TYPE`, the primitive type, thread-trace tags). Every
  other register is whatever the GPU holds when the buffer starts.
- **What a PS5 title starts from** is not documented. The library hands the title its register
  defaults (`sceAgcGetRegisterDefaults2`, 137 primary groups and 24 internal ones; the data since
  2026-12-22: `research/clean-room/agc-defaults.md`); whether the system also writes them before a
  submission, no source says. AnyPS5 builds its Vulkan state from its own defaults per draw (not
  comparable).
- **What every GPU user needs first** on GFX10: `CONTEXT_CONTROL` + `CLEAR_STATE` (every context
  register to the kernel's golden value) and RADV's GFX10 preamble (mesa `ac_cmdbuf.c`
  `gfx10_init_graphics_preamble_state`, `radv_queue.c`), already in the SDK and checked against
  RADV register by register (`sdk/src/draw.c` `k_preamble_sh`, `k_preamble_ctx`, the RMI cache
  controls, `PA_SC_BINNER_CNTL_1`), then `SQ_NON_EVENT`, `GE_MULTI_PRIM_IB_RESET_EN`,
  `VGT_FLUSH`. The SDK's `ariel_cmd_gfx_default_state()` adds to it a fixed-function state of its
  own (`k_fixed_state`: depth off, blending off, legacy VS stages, the PS5 binner default) for SDK
  programs; a title writes that state itself.
- **The tessellation ring and off-chip parameters** the title gave (`sceAgcDriverSetTFRing(ring,
  0x3fff8)`, `sceAgcDriverSetHsOffchipParam(0, 0x1ff)`) are kept by Ariel and not yet written
  anywhere; RADV writes `VGT_TF_RING_SIZE`, `VGT_TF_MEMORY_BASE(_HI)` and `VGT_HS_OFFCHIP_PARAM`
  in its preamble (mesa `radv_queue.c` `radv_emit_tess_factor_ring` -> `ac_emit_cp_tess_rings`).

## Options

### 1. The state the title's buffer starts from

- **A. CLEAR_STATE and RADV's GFX10 preamble, then the title's TF ring and off-chip values; no
  PS5 defaults written by the system (recommended).** The title asked for the defaults and writes
  what it needs (136 context registers in its first buffer); the system writes only what any GPU
  user must, the part already matched with RADV. If a draw needs a default the title did not
  write, it shows as a wrong pixel against a known register list, not as a hidden layer.
- B. As A, plus the 137 PS5 default groups written by the system before each buffer. Closer to a
  guess of the console's driver than to anything measured; it doubles the state a title might
  already write, and a wrong default would hide where the state came from.
- C. The SDK's whole `ariel_cmd_gfx_default_state()` (with `k_fixed_state`). SDK conveniences
  the PS5 does not have.

### 2. Carrying out the buffer (2A, 3A)

- **A. One worker thread per queue (recommended).** `sceAgcDriverSubmitDcb` checks the buffer
  (as now), cuts it at each flip, queues the runs and returns. The worker submits each run as
  one amdgpu submission: the system's preamble IB, then the run where it lies (its first dword
  to the dword before the flip). When the run's fence signals, the worker carries out the flip
  (`sceVideoOutSubmitFlip`'s path, its registered-buffer check included) and triggers the eq
  event of each interrupt release in the run (`sceAgcDriverAddEqEvent`'s queue). A run that does
  not finish in 2 seconds stops the process with the run's census and the kernel's messages.
- B. Submit and wait inside `sceAgcDriverSubmitDcb`. Simpler, but the title's CPU thread waits
  for its own GPU work, which a PS5 title does not expect.

### 3. The SDK function

- **A. `ariel_cmd_gfx_system_preamble(cb, g, tf)` in `draw.h` (recommended):** what
  `ariel_cmd_gfx_default_state()` writes before `k_fixed_state`, plus the TF ring and off-chip
  registers when `tf` is given. `ariel_cmd_gfx_default_state()` becomes that call followed by
  the fixed state, so SDK programs are unchanged (the phase 3 RADV comparisons must still match).
- B. A private copy of the preamble in `system/libs/`. Two lists to keep equal.

## Concretely (1A, 2A, 3A)

1. SDK: split `ariel_cmd_gfx_default_state()` as in 3A; the RADV comparison tests unchanged.
2. `agc_submit.c`: the walk returns the cut points; a queue and its worker; the preamble IB in
   the system's own GTT memory, made once and reused; runs submitted with the BO list of the
   userptr ranges the walk counted (none in title A's first buffer).
3. The flip at the fence through the video-out flip path; the interrupt release's eq event.
4. A board-free test of the cutting and the queue; a part2-style board test first: an SDK-made
   buffer (a dispatch writing a label, then a flip packet) submitted through the same path, with a
   control; then `run-a`.

## As carried out (2026-11-08)

Three changes from the text above, each forced by what was found; none changes an SDK call.

- **One submission per buffer, not one per run.** The worker makes each title buffer one amdgpu
  submission of several IBs: the preamble, the runs where they lie, and after each cut a mark
  (an IB of the system's: `ariel_cmd_signal()`, an end-of-pipe release with the kernel's fence
  write-back writing a label). The worker carries out the flip, or delivers the interrupt's
  event, when the mark's label arrives; the fence ends the buffer. Separate submissions would
  lose the title's register state between runs: another process (the desktop) may use the ring
  in between, and a second preamble would clear it. A buffer is also cut after each release that
  asks for an interrupt, so the event comes when the GPU gets there.
- **The compute half of RADV's GFX10 preamble** (mesa `gfx10_init_compute_preamble_state`: the CU
  masks, `CP_COHER_START_DELAY`, `USER_ACCUM`, `DISPATCH_TUNNEL`) and the dispatch registers a
  title does not write (`COMPUTE_START_X/Y/Z`, `RESOURCE_LIMITS`, `TMPRING_SIZE`, all 0: Kyty's register
  defaults, level 3, and RADV's values for a dispatch with no base and no
  scratch) are in `ariel_cmd_gfx_system_preamble()` only. SH registers are not reset by
  `CLEAR_STATE`. Whether they were needed was not isolated: the hang they were added for had
  another cause (next item).
- **The title gets the whole GDS.** Title A's first dispatch writes the global data share (its
  shader 0525: `ds_write_b32 .. gds`, `m0 = 0xC000`). Under amdgpu a job's GDS window is 0 unless
  its BO list holds a GDS-domain BO (linux `gfx_v10_0.c` `gfx_v10_0_init_gds_vmid`,
  `gfx_v10_0_ring_emit_gds_switch`; `amdgpu_cs.c` `amdgpu_job_set_resources`). Without one the
  dispatch never finished: the ring stopped at the title's `CS_PARTIAL_FLUSH` after it, with no
  kernel message but the timeout (`20261108-074218-system`). With a 64 KiB GDS BO (the whole of
  `gds_total_size`) in the BO list of every title submission the buffer runs
  (`20261108-074607-system`). On the PS5 the title uses GDS directly; it is the title's.

The flip at a mark is carried out by Ariel's worker on the CPU through `sceVideoOutSubmitFlip`
(its checks included), about 0.2 ms after the submission for title A's first buffer.

## To decide

1. The starting state: A (CLEAR_STATE + RADV preamble + TF / off-chip, no PS5 defaults), B or C?
2. Carrying out: A (a worker per queue) or B?
3. The SDK function: A (`ariel_cmd_gfx_system_preamble`) or B?
