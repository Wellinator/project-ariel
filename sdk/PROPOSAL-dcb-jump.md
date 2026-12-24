# Proposal: the submission carries out `sceAgcDcbJump` (2026-11-13)

Status: **decided 2026-11-13** by the author ("Vamos seguir com a sua recomendação", after
asking which option is closest to the PS5: 1A is, 1B is AnyPS5's and needs nothing unmeasured):
1B, 2A, 3A. **Steps 1-3 done 2026-11-13** (`system/libs/agc_submit.c` walk_buf and the pieces,
`run_job()` / `run_cjob()`; `test_agc_submit` 186 -> 198, the control against the previous
file fails all 12). Step 4 (`run-c` on the board) waits for the author; the 1A probe later.

## Why

Title C stops at its first graphics buffer that ends in a jump: `sceAgcDcbJump(buf, 1, 0, NULL, 0)`,
then `sceAgcJumpPatchSetTarget_0300(<the packet>, 0, <target>, 26)`, then
`sceAgcDriverSubmitMultiDcbs(..., 1)`; the buffer is 135 dwords and the jump is its last packet
(dword 131), chained (mode 1) to a 26-dword buffer elsewhere. The census refuses every
INDIRECT_BUFFER by name (`system/libs/agc_submit.c:663-669`), so the run stops there
(`20261113-133922-system-cq`, `tests/run-c.log:2962-2967`). Who follows the jump, the GPU's CP or
Ariel's submission, changes what reaches the GPU and what the census can check: a decision, so a
proposal first (the SDK's API does not change).

## Facts

| Fact | Level, source |
|---|---|
| The console's packet: `0xc0023f00`, the target with its low two bits cleared, its high half, then `0x0f200000` \| CACHE_POLICY [29:28] \| CHAIN [20] from mode bit 0 \| IB_SIZE [19:0]. Ariel writes these words (`agc_cb.c:1844-1862`, `test_agc_cb` "packet: DcbJump"; the rows `DcbJump_a-c` are local since 2026-12-22) | 3: prosper's console oracle (`agcbuild_DcbJump_a-c`), AnyPS5 `libSceAgc/Command/src/Control.cpp:5-11` |
| Mesa's INDIRECT_BUFFER control word for gfx10: IB_SIZE [19:0], CHAIN [20], PRE_ENA [21], VALID [23]; no field at [27:24] (the gfx12 table names [22] INHERIT_VMID and [27:24] VMID, [29:28] TEMPORAL) | 1: mesa 26.2.6 `build/src/amd/common/amdgfxregs.h:401-416`, `amd_cp_packets_gfx12.h:1095-1116` |
| RADV chains its own user IBs on the GFX and compute rings under Linux by default: the last 4 dwords of an IB are `PKT3(INDIRECT_BUFFER, 2, 0)`, the next IB's address, `CHAIN(1) \| VALID(1) \| PRE_ENA(pre_ena) \| size` | 1: `src/amd/vulkan/winsys/amdgpu/radv_amdgpu_cs.c:435-440`, `:564-590`, `radv_amdgpu_winsys.c:254` (off only with `RADV_DEBUG` `noibchaining`) |
| So the console's word differs from Mesa's in two places: VALID [23] clear, and [27:24] = 0xf where gfx10 has no field. Whether gfx1013's CP, under a Linux user context, takes the console's word, ignores the jump or faults is not known | not measured |
| AnyPS5 follows jumps on the CPU when the title submits: it copies the target's packets into the submission in place of the packet; a chained jump ends the parent there, an unchained one returns to the packet after it; nested jumps are followed with a budget of 2^26 dwords ("a jump loop?"); a chain inside a conditional range or a predicated chain is refused | 3: AnyPS5 `libSceAgcDriver/Execution/src/Driver/Queues/Submission.cpp:141-226` |
| Kyty (PS4) runs the target recursively as a call, whatever the CHAIN bit | 3: Kyty `GraphicsRun.cpp:2997-3016` |
| Ariel's submission already makes one amdgpu submission of several IBs per title buffer: the preamble, the title's runs where they lie, a mark or gate after each cut (up to `AGC_MAX_IBS` 192); seen on the board for titles A and B (R3 headless and the launcher, 2026-11-13) | 1: `agc_submit.c:19-36`, `run_job()` `:1221-1252`; `docs/BOARD-FACTS.md` |
| The census already reads some title memory when the buffer is handed over, not when the GPU reaches it: the register arrays of LOAD_*_REG_INDEX | 1: `agc_submit.c:13-17`, `load_regs()` |

## Options

**1. Who follows the jump.**

- **A. The CP, with the console's words** (the PS5's way): the census follows the target only to
  check it; the run goes to the GPU as it lies and the CP fetches the target. Needs a board probe
  first (a system IB chaining with the console's word, and with Mesa's as the control), with the
  author at the board: a CP that faults on VALID clear or [27:24] may hang the ring. A flip, wait
  or interrupt release inside the target cannot be cut there (the cuts are IB boundaries), so the
  census would refuse those.
- **B. The submission, as AnyPS5 does:** the walk follows the target, and the target becomes the
  next IB of the same amdgpu submission, the jump packet left out (as Ariel's flip NOPs are). A
  chained jump ends the parent's run at the packet; an unchained one runs the target, then the
  parent resumes after the packet. The target's packets get every check the parent's get, and
  cuts inside the target work, because a run is (buffer, from, to). Only mechanisms already seen
  on the board. Deviation: the target is read when the title submits, not when the CP gets there
  (as the LOAD_*_REG arrays now); a title that writes a target between its submit and the GPU's
  arrival would differ. Recorded in `docs/PS5-ALIGNMENT.md`.
- **C. The CP, with Mesa's words:** as A, the submission rewriting dw3 in the title's memory to
  `CHAIN | VALID | size`. Changes the title's own words (a later `sceAgcJumpPatchSetTarget_0300`
  writes the console's form again), a compatibility layer.

**2. Which jumps.**

- **A. Chained and unchained** (mode 1 and 0): the CP's two meanings are both level 1 (RADV
  chains with CHAIN; without it "an IB2 packet can execute another IB and then continue
  execution of the current IB", `radv_amdgpu_cs.c:662-693`);
  each one with its test and control.
- **B. Chained only** (what title C uses); an unchained jump keeps the stop by name.

**3. Nesting and branches.** **A.** A jump inside a target is followed the same way, with a budget
(the walk refuses more than 2^20 dwords followed per buffer, a loop); `sceAgcCbBranch`'s
COND_INDIRECT_BUFFER keeps its stop (no title has carried it; it is a separate step with its
comparison semantics). **B.** One level only.

## Recommendation

**1B, 2A, 3A.** 1B carries the jump with nothing unmeasured: the GPU runs the same packets in the
same order on the same ring as on the console, through the multi-IB submission the board has
already run, and the census checks what the GPU will read. 1A is the PS5's literal way, but its
packet word is unknown on this CP under Linux and its probe risks a hang; it stays an open item
for when the author is at the board (if the console's word works there, a later step can switch
to 1A for chains with no cut inside). 1C rewrites the title's buffers. 2A because both meanings
have a level-1 source and a test costs little. 3A as AnyPS5.

## Steps and checks

1. **The walk** (`agc_submit.c`): the census becomes a list of segments (buffer address, from, to)
   instead of one buffer; the INDIRECT_BUFFER case checks the packet (4 dwords, not predicated,
   size not 0, the target GPU-visible for its whole size through `gpu()`), walks the target, and
   for a chain ends the parent there (the dwords after it are not walked, as the CP never reads
   them). Cuts and copies/waits name their segment. Tests (`system/test_agc_submit`): a chain to a
   buffer with a draw and a flip passes, the flip cut in the target; an unchained call resumes
   after the packet; a target of 0 dwords, a null or unmapped target, a predicated jump and a
   loop each stop by name. Control: the test against the HEAD's `agc_submit.c` stops at the
   first jump.
2. **The run** (`run_job()`): one IB per segment piece between cuts, in order; the fake GPU's
   recorded IB list is compared with the expected (address, size) list. Control: the IB list
   with the jump packet left in, or the parent's tail after a chain, fails the check.
3. **Docs:** `research/libSceAgcDriver-spec/submit-dcb.md` (jumps), `docs/PS5-ALIGNMENT.md` (the deviation of
   1B), `TODO.md`, `docs/DECISIONS.md`, this status.
4. **Board, with the author** (not in safe mode: new GPU state): `tests/plans/system-cq.tests` `run-c`;
   expected: past the jump to the next stop, no kernel message.

## To decide

1. The jump carried out by **the submission, as AnyPS5 (B)**, by the CP with the console's words
   after a board probe (A), or by the CP with the words rewritten (C)?
2. **Chained and unchained (A)** or chained only (B)?
3. **Nested jumps followed with a budget, CbBranch still a stop (A)**, or one level (B)?
