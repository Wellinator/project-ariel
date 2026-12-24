# Proposal: a wait before the system preamble's tessellation ring registers (2026-12-10)

Status: **superseded 2026-12-11, not to be decided**: title F's hang was the title's Z_ORDER RE_Z
with `PA_SC_MODE_CNTL_1` left at 0 (`sdk/PROPOSAL-db-shader-control-rez.md`), and option 2B relied
on the first-tessellated-draw stop, removed the same day. Kept as the record of the study.
Was: **proposed** (title F track, 2026-12-10). It changes what `ariel_cmd_gfx_system_preamble()`
(`sdk/include/ariel/draw.h`) emits, so it is an SDK change. No code is changed until it is
approved.

## Why

Ariel's graphics preamble rewrites the tessellation ring registers (`VGT_TF_RING_SIZE`,
`VGT_HS_OFFCHIP_PARAM`, `VGT_TF_MEMORY_BASE`, `VGT_TF_MEMORY_BASE_HI`) at the start of every part
of every graphics job. Nothing waits for the pipeline before them. RADV and radeonsi always put
`VS_PARTIAL_FLUSH` and then `VGT_FLUSH` before the same writes. Ariel's only `VGT_FLUSH` comes
after them. Title D's research ranks this as candidate cause 2 of its intermittent tessellation
hangs (`research/libSceAgc-tessellation-gfx10-state.md`, section 3 and section 6, commit of 2026-12-09).
Title F's screen run hangs every time, 40 to 56 s in, in a graphics buffer that has no
tessellated draw. This proposal weighs the difference against the sources and the board logs. It
also says plainly what the evidence does not support.

## Facts

| Fact | Level, source |
|---|---|
| Ariel's preamble, in order: `CONTEXT_CONTROL`, `CLEAR_STATE`, its register tables, then (when the title set a ring) one `SET_UCONFIG_REG` of 0x30938..0x30940 and one of 0x30984, then `SQ_NON_EVENT`, `GE_MULTI_PRIM_IB_RESET_EN` 0, `VGT_FLUSH`. No event comes before the ring writes | 1, `sdk/src/draw.c` `emit_preamble` (`:390`, `:394-399`), `emit_tess_rings` (`:306-313`) |
| The preamble IB opens every part of every graphics job. It is rebuilt only when the ring, the off-chip parameter or the `sceAgcInit` version changes. Otherwise the same words are submitted each time | 1, `system/libs/agc_submit.c:3014` (`gfx_part`); `system/libs/agc_submit_gpu.c` `preamble()` (`:218-269`) |
| RADV: in each of its three graphics preamble variants, if any ring BO exists (ESGS, GSVS, tess, task), `VS_PARTIAL_FLUSH` then `VGT_FLUSH`, then `ac_emit_cp_tess_rings`. One of these preambles is the first IB of **every** submission. The "full flush" variant (used when the submission waits on a fence) also adds `CS_PARTIAL_FLUSH` and `PS_PARTIAL_FLUSH` | 1, Mesa 26.2.6 `src/amd/vulkan/radv_queue.c:1047-1058`, `:1088-1098`, `:1704-1708` |
| radeonsi: `si_emit_spi_ge_ring_state` writes `VS_PARTIAL_FLUSH`, `VGT_FLUSH` and then the rings, with the comment "Required before writing tessellation config registers." The atom is marked dirty at every new gfx CS | 1, Mesa 26.2.6 `src/gallium/drivers/radeonsi/gfx/si_state_shaders.cpp:4570-4575`; `si_gfx_cs.c:402` |
| So both references rewrite the **same** values at each submission or CS, always after the two events. Neither writes them only once | 1, the two rows above |
| Event codes: `VS_PARTIAL_FLUSH` 15, `VGT_FLUSH` 36. `EVENT_INDEX` is 4 for the VS/PS/CS partial flushes and 0 for `VGT_FLUSH` | 1, Mesa `src/amd/registers/gfx10.json`; `src/amd/common/ac_cmdbuf.h:372-383` |
| `ariel_cmd_event()` always writes `EVENT_INDEX` 0. The only index-4 writer is the compute `CS_PARTIAL_FLUSH` | 1, `sdk/src/draw.c:76-84`; `sdk/src/compute.c:251` |
| The kernel writes none of the four registers on GFX10.1 | 1 (read), research note section 3 (`gfx_v10_0.c`, Linux v6.18) |
| The kernel adds a pipeline sync between jobs (a `WAIT_REG_MEM` on the ring's last fence) only for an explicit dependency, a context switch or a VM flush that needs one. Each job's fence is a `RELEASE_MEM` of `CACHE_FLUSH_AND_INV_TS` at end of pipe | 1, Linux v6.18 `amdgpu_ib.c:198-207`, `amdgpu_vm.c:819-820`, `gfx_v10_0.c:8712-8753` |
| **Ariel's graphics worker waits on the CPU for each part's fence before it submits the next part.** One worker carries the buffers in order (`gfx_part`: `g->wait(seq, ..)` at `:3148`, or `hold_poll`, which ends only once the fence is seen). So when a preamble's ring writes run, the earlier graphics job of this process has reached end of pipe. A job of another context sits behind the kernel's pipeline sync (row above) | 1 (code reading), `system/libs/agc_submit.c` `gfx_part`, `run_job`; **not measured** |
| Title D's note says the rings are rewritten "while the previous job's tessellated work may still be in the GE". The two rows above contradict that premise for Ariel's current submission path | 1, by the rows above |
| What the GE does when a ring register is written with the same value, with or without work in flight, and why radeonsi calls the flush "required": no source says | none found (Mesa, Linux, LLVM) |
| PS5: the title hands its rings to the system through `sceAgcDriverSetTFRing` / `sceAgcDriverSetHsOffchipParam`. What the PS5's system then writes, when, and with which wait: no source | 3, AnyPS5 (GPL: facts read, nothing copied), `research/libSceAgcDriver-spec/events-and-rings.md`; `docs/PS5-ALIGNMENT.md` (the `ariel_cmd_gfx_system_preamble()` row: "no source says what the PS5's system writes") |
| Title F sets a factor ring of 0x3fff8 bytes and `VGT_HS_OFFCHIP_PARAM` 0x1ff. The run prints one preamble line (448 dwords), so every job wrote the same values | 1, title F's screen-run log of 2026-12-10 (private) |
| Title F makes eight primitive states with a hull shader, but no tessellated draw ran before the hang. Without `--allow-tess` the first one stops the run by name, and none did. The hung buffer's walk reads "no tessellated draw (HS_EN) in it" | 1, same log (`[agc] prim state .. with a hull shader`, the `[pending]` report); `agc_submit.c` `tess_draw` rule |
| Title F, hung buffer #894 (34,359 dwords): its `WRITE_DATA` at dword 9744 was done, because the compute queue's buffer #695 passed its wait on that location. Its `RELEASE_MEM` at dword 11593 was not done (its location still reads 0). Cut 1 (dword 34328) was not reached in 2 s. Earlier buffers finished (last finished #893). #695 then hangs, waiting for a write #894 makes at dword 16170 | 1, same log, the `[pending]` report |
| Title F, both screen runs (2026-12-09, 2026-12-10): `ring gfx_0.0.0 timeout`, "Ring gfx_0.0.0 reset failed", MODE1 reset, then the board stops answering. The timeout comes about 56 s and 40 s after the display came up | 1, the two runs' kernel logs (private) |
| Title D (`tess3`..`tess7`): about 1,190 tessellated draws finish, then a buffer of about 3,330 dwords stops short of its first cut. There is no page fault, and the hang is intermittent | 1, research note section 1 |
| These registers were rewritten at every job for thousands of buffers (title F: 893 before the hang; title D: about 6,400 in `tess3`; title A's runs) with no hang tied to the write. This does not prove the write is harmless | 1, the logs above; `docs/BOARD-FACTS/scanout-formats.md` |

## What is not proven

- **Whether title F's hung buffer uses the ring registers at all.** Its walk finds no `HS_EN`
  draw. The words between dwords 9744 and 11593 have not been read yet: the stop dump now on main
  is what will show them.
- **Whether a missing flush can hang a job with no tessellated draw.** No source says so. And in
  Ariel's path the preamble runs about 9,700 dwords before the point where #894 stopped.
- **Whether the pipe is really idle at the ring writes.** This follows from the code and the
  kernel source. It was not measured.
- **Whether rewriting an unchanged ring register matters.** The references rewrite the same values
  at every submission, but always after the two events. Nothing says what happens without them.

## Question 1: the ring writes in the system preamble

- **1A. Emit RADV's two events before the ring writes.** When the title set a ring, write
  `EVENT_WRITE VS_PARTIAL_FLUSH` (index 4), then `EVENT_WRITE VGT_FLUSH` (index 0), immediately
  before `emit_tess_rings`, where RADV puts them (after its graphics state). Without a ring,
  write nothing more, as RADV does with no ring BO. The trailing `VGT_FLUSH` stays: it is the
  NGG to legacy switch flush (`draw.h`). Cost: 4 dwords per graphics part, and the wait finds an
  idle pipe (fact row above; not measured). The SDK's `ariel_cmd_gfx_default_state()` is
  unchanged (it writes no rings).
- 1B. Write the rings once per process, or only when they change. Neither reference does this.
  The registers are uconfig state that another process on the ring, or a GPU reset, can change.
  The reset values differ (`VGT_TF_RING_SIZE` 0xc000 on GC 10.1.0, research note section 3). So 1B
  would need Ariel to track other contexts and resets. It is closer to the shape of the PS5 API
  (one set call), but not to any known PS5 system behaviour.
- 1C. Both. This is 1B's tracking, with 1A's events on the writes that remain.
- 1D. Leave it as it is.

Closest to the PS5: **unknown** (no source for the console's system). Closest to the reference:
1A, the order of RADV and radeonsi, for the cost of two events.

Recommended: **1A**. Confidence: **high** that it is the reference order and harmless. **Low**
that it changes title F's hang: that buffer has no tessellated draw, and its preamble ran with the
pipe idle long before the stop. **Low to moderate** for title D: the same idle-pipe reading
weakens candidate 2 as the note wrote it, but leaves open a flush that is needed even when the
pipe is idle.

## Question 2: a control for title F (a diagnosis, not the console's way)

- **2A.** None beyond 1A. If title F still hangs with 1A, the missing flush is not its cause, but
  the ring writes themselves are not ruled out.
- **2B. A diagnosis switch, `ARIEL_DIAG_NO_TESS_RINGS=1`, that leaves the four ring registers out
  of the preamble for one run.** It is refused together with `--allow-tess`, so no tessellated
  draw can run without rings; without `--allow-tess` the first one already stops by name. It is
  printed in the run's log. If title F still hangs at the same place, the ring registers are not
  its cause. If it stops hanging, they are, and 1A's run shows whether the flush is the fix.

Recommended: **2B**, since the evidence predicts that 1A alone will not change title F's hang.

## Question 3: the record

- **3A.** The `draw.h` preamble comment and `emit_preamble` cite RADV's order
  (`radv_queue.c:1047-1058`, radeonsi's "Required" comment). The research note's candidate 2 gets
  the idle-pipe facts (a note on title D's track, or on main after it lands). The board results go
  into `docs/BOARD-FACTS`. `docs/PS5-ALIGNMENT.md` gets nothing new: the preamble is already
  recorded as RADV's, with the PS5's own preamble unknown.

Recommended: **3A**.

## Check and control

- **Offline, RADV on the gfx1013 drm-shim (rule 5):** `tools/radv_draw_ref` gets a tessellated
  draw case, so that RADV's preamble carries the rings. `tests/graphics/draw_ib_test` then compares
  Ariel's system preamble with ring writes against it: the two `EVENT_WRITE`s
  (`0xC0004600 0x0000040F`, `0xC0004600 0x00000024`) immediately before the `SET_UCONFIG_REG` of
  0x30938, the ring words in RADV's order, and no extra events in a preamble without rings.
  **Control:** a mutation that drops the two events (or writes `VS_PARTIAL_FLUSH` with index 0)
  must fail the comparison. `test_agc_submit`'s preamble checks are updated for the 4 dwords.
- **Board, title F (screen, the author at the board):** the hang ended in a failed ring reset and
  a MODE1 reset that froze the board. So ask "está na placa?" first, and one run per command.
  - Run 1, with 1A: expected per the evidence, a hang again at about 40 to 56 s. Failure of the
    prediction (support for 1A): no hang over at least three times that span (3 min).
  - At the stop, the stop dump (`system/libs/agc_dump.c` `ariel_agc_stop_dump`, folder
    `/system_data/priv/ariel/stop-dumps/<pid>-<time>/`, each file fsynced before the teardown)
    keeps the hung buffer, its jump targets and its programs. That lets dwords 9744 to 11593 be
    read offline: which draw, dispatch or wait the CP stopped in, and whether anything there
    reads the tessellation rings. Whether the files survive the MODE1 freeze is to be seen in
    that run.
  - Run 2, with 2B (if approved): the same run without the ring registers. A hang at the same
    place rules the ring registers out for title F.
- **Board, title D (its track, `--allow-tess`, the author at the board):** the long run from the
  research note, section 6 (at least three times `tess6`'s 4.5 min of tessellation), with 1A. No
  stop supports candidate 2. A stop with 1A in place weakens it further.

## To decide

1. 1A (RADV's `VS_PARTIAL_FLUSH` + `VGT_FLUSH` before the ring writes), 1B, 1C or 1D.
2. 2B (a diagnosis switch without the ring registers, refused with `--allow-tess`) or 2A.
3. 3A (the comments, the research note's candidate 2, the board facts).
