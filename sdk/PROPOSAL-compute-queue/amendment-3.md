# Proposal: the title's compute queues, amendment 3

Part of [the proposal of the title's compute queues](../PROPOSAL-compute-queue.md). It amends
[amendment 2](amendment-2.md) (W-A: a wait on memory in a buffer's opening carried out on the CPU
by the queue's worker); "the facts table at the top" is the one in [proposal.md](proposal.md).
Amended by [amendment-4.md](amendment-4.md) (the write-back from a VM of the system's own,
approved and built 2026-12-08; this amendment's path is its fallback).

# Amendment 3: the GL2 write-back while a wait carried on the CPU misses (2026-12-07)

Status: **approved 2026-12-07, built, passed on the board 2026-12-08** (title F's screen run, "Concretely" 5) (the author: "Prossiga", after the probe's results and the
recommendation): G-A, a write-back job on the held queue at the first miss and every 1 ms while
the wait still misses, at most one outstanding. **Built 2026-12-07** (`system/libs/agc_submit.c`
"The GL2 write-back", `agc_submit_gpu.c` `wb`, `wb_done`; `system/test_agc_submit.c` `wb_tests`,
control `test_agc_submit_m7`); the board run of title F with the author pending. It changes no
public SDK function; it changes how the system's submission carries a title's wait (rule 4: the
submission model), so it is written as an amendment.

Why now: title F's twelfth run froze the board (`TODO/part3-title-f.md`, "The cross-queue wait
of the twelfth run"; `private/games/titleF-logs/run-20261207-twelfth.log`, the `[waits]` and
`[pending]` lines at the stop). Graphics buffer #186 wrote 0x63 to the label 0x203240a2e0 with
`sceAgcDcbWriteData` (dst_sel 2 TC_L2, WR_CONFIRM, cache policy 0 LRU: dword 1 0x00100200) at
dword 770, then waited on the GPU at dword 880 for 0xf111ed on the same label. Compute queue
0x20's buffer #1 waits in its opening (dword 78) for 0x63 on that label; W-A carries that wait on
the CPU. The CPU read 0x1 for 2 s, so queue 0x20 never went on, #186 never ended, and the run
stopped at "the GPU did not reach a cut in 2 s" with #186 left on the ring.

### Facts

| Fact | Level, source |
|---|---|
| A title's memory is mapped with no MTYPE flag, which the kernel turns into MTYPE_NC, cached by the GPU's GL2; UC only for COHERENT / UNCACHED BOs | 1, `system/libs/kernel_direct.c` (VA map flags 0); Linux v6.18 `gmc_v10_0.c:503-507, 533-536`; `research/label-visibility-to-the-cpu.md` |
| After every job the kernel's fence is a `RELEASE_MEM` with `GCR_SEQ \| GL2_WB \| GLM_WB \| GLM_INV`: a write in the GL2 reaches memory no later than the end of its job. A job that waits on the GPU never reaches that fence | 1, Linux v6.18 `gfx_v10_0.c` `gfx_v10_0_ring_emit_fence` (`:8712-8736`), on both ring types (`:9870`, `:9915`); `amdgpu_ib.c:281-293` |
| **Measured:** the title's `WRITE_DATA` (dst_sel 2 TC_L2, policy LRU) into a label in title memory (NC), made by a graphics job that then waits at a gate, is **not seen by the CPU in 200 ms**, 20 of 20; it reads 0x63 once the job has ended | 1, the board, `captures/20261207-223151-system-labelvis` (case `l2`, commit of 2026-12-07); `system/label_vis_probe.c` |
| **Measured:** the same with dst_sel 5 (memory) and policy LRU: hidden, 20 of 20; dst_sel 5 with policy 3 (BYPASS): seen at once, 20 of 20 | 1, `captures/20261207-223302-system-labelvis` (`mem`), `captures/20261207-223325-system-labelvis` (`bypass`) |
| **Measured, the write-back:** while the graphics job waits, a compute job handed to queue 0x20 makes the write visible: with an `ACQUIRE_MEM` (GL2_WB \| GLM_WB \| GLM_INV, 0x8030) of its own, 0.108-0.248 ms after its hand-over (mean 0.158), 20 of 20; with only Ariel's compute preamble (which opens with `ACQUIRE_MEM` over all memory, GL2_WB included) and a `WRITE_DATA`, 0.108-0.292 ms (mean 0.132), 20 of 20 | 1, `captures/20261207-223222-system-labelvis` (`l2wb`), `captures/20261207-223242-system-labelvis` (`l2job`); the preamble: `agc_submit_gpu.c` `cq_up` (`ariel_cmd_acquire_mem_all(&cb, ARIEL_GCR_ACQUIRE_ALL)`) |
| Controls: the same packet into a UC-mapped label is seen at once (`uc`, 20 of 20); with no gate the job ends and the label is seen after its fence (`end`, 20 of 20). Every case exit 0, no kernel message | 1, `captures/20261207-223101-system-labelvis`, `captures/20261207-223126-system-labelvis` (their `tests/*.dmesg`) |
| Which part of those compute jobs wrote the GL2 back (the preamble's `ACQUIRE_MEM`, the title-side one, or the kernel's fence at the job's end) was not separated: both measured jobs had all of the first and the last | 1, the probe's cases as built |
| The packet: `ACQUIRE_MEM` (7 dwords after the header): dword 1 the engine (0: on the graphics ring the PFP, ENGINE_SEL bit 31; ignored on compute), COHER_SIZE 0xffffffff, COHER_SIZE_HI 0x00ffffff (the kernel's value; Mesa writes 0xffffff there only for GFX11+ on the graphics ring, `ac_cmdbuf_cp.c:416-417`), base 0, POLL_INTERVAL 0xA, GCR_CNTL. RADV's write-back of the L2 on gfx10 sets GL2_WB and, because "GLM doesn't support WB alone", GLM_WB \| GLM_INV | 1, Mesa 26.2.6 `src/amd/common/ac_cmdbuf_cp.c:402-427` (`ac_emit_cp_acquire_mem`, the GFX10 form, for the order of the dwords), `src/amd/vulkan/radv_cs.c:72-85` (`RADV_CMD_FLAG_WB_L2`), ENGINE_SEL `build/src/amd/common/amd_cp_packets_gfx11.h:35-39`; the bits: `sdk/include/ariel/cmdbuf.h` `ACQUIRE_GCR_*` (Linux `nvd.h`); the layout Ariel already writes: `sdk/src/cmdbuf.c` `ariel_cmd_acquire_mem_all` (the kernel's `gfx_v10_0_emit_mem_sync`) |
| On the console the CP's wait reads the label through the same GL2 the write went into, so the title's order (write, then wait on the other queue) does not deadlock there | 3, inference: one GPU, one GL2 (the facts table at the top, the PS5's queues are hardware queues on the same GPU); no source documents the console's cache path |
| `hold_poll` runs for the graphics queue too: a graphics buffer that opens with a wait on memory is held the same way (amendment 2, "The graphics queue too") | 1, `agc_submit.c` `run_job` and `gfx_part` call `hold_poll` |
| Title F's earlier waits on the same kind of label held within 1 ms (`[waits] queue 0x20 buffer #1: its wait at dword 4 held after 0.001 s (the label reads 0x63)`, the same for queue 0x28), and #186's waits for 0xf111ed on the labels 0x203240a2c0, 0x203240a300 and 0x203240a260 (written 0x63 at dwords 110, 393, 504) passed. Why those 0x63 writes reached the CPU and the one at dword 770 did not is **not known**: the walk does not decode the GCR bits of the title's `RELEASE_MEM`s between them | 2, the log; open, "To decide" below |

### Options

#### G. How the CPU comes to see a write another queue left in the GL2

- **G-A. A write-back job on the held queue (recommended).** While a wait carried on the CPU
  misses with nothing of its buffer on the GPU, the queue's worker hands over a small job of its
  own on that queue: one IB, `ACQUIRE_MEM` over all memory with GL2_WB \| GLM_WB \| GLM_INV, and
  the kernel's fence after it (which writes the GL2 back too). The board showed a compute job of
  this kind makes the write visible in 0.11-0.29 ms. It needs nothing from the title, holds no
  wait on any ring, and costs nothing while no hold misses.
- G-B. Give the wait back to the GPU (the CP reads through the GL2, as the console's). Not
  recommended: it is what amendment 2 removed, the kernel's 10 s ring timeout and reset on a wait
  that lasts (run `ao2q`).
- G-C. Map a label UC. Not recommended: which title memory is a label is not known when it is
  mapped (a label is any 8 bytes a packet names, and the title maps first).
- G-D. Map all title memory UC. Not recommended: every title read and write past the GL2 (the
  cost of the whole title's memory traffic) for a few labels.

#### G2. When, and how often

- **G2-a (recommended): at the first miss, then every period P while it still misses, at most
  one outstanding**: no new write-back until the last one's fence is seen signaled (looked at
  without blocking, at the poll's step). **P = 1 ms.** Derivation: a write-back made the write
  visible 0.11-0.29 ms after its hand-over (facts), so one is done well before the next is due; a
  write made after a write-back waits for the next one, so P bounds the added latency, about
  1.3 ms past the write at most, three orders under the 2 s limit of a job that waits on the GPU
  for the held queue (title F's #186). A longer P (10 ms) would add up to 10 ms per such wait to
  a frame (title F's order looks per frame); a shorter one adds submissions for no visibility
  gained. The first write-back at the first miss covers a write made before the hold began.
- G2-b: one write-back at the first miss only. Not recommended: title F's order hands the compute
  buffer over before the graphics write (queue 0x20's buffer is held first), so a single early
  write-back can come before the write.

### Cost

- **Only while a hold misses:** at most one small submission per ms on the held queue (one IB of
  8 dwords plus padding, the kernel's fence), each a GL2 write-back over all memory; nothing while
  no wait carried on the CPU misses (title C's and most of title D's holds hold at once or within
  a job's fence). A hold that lasts long (a wait on a buffer another thread hands over seconds
  later) pays about 1000 submissions a second for as long as it lasts, on the compute ring the
  title queues share (1B) or on the graphics ring for a graphics hold. Not measured; the board
  run reports the count (below). A cost the board shows goes to `docs/OPTIMIZATION-BACKLOG.md`
  (a back-off of P, or a write-back only when the label's writer is known to be on the GPU).
- **Latency:** up to P plus the write-back's 0.11-0.29 ms after the write lands in the GL2, where
  the console's CP sees it within its own poll interval.

### Where this differs from the PS5

Checked against `docs/PS5-ALIGNMENT.md` (2026-12-07): the row "A title's wait on memory in a
buffer's opening is carried out by the system's worker on the CPU, not by the CP" gets one more
cost, written into that row: the CPU does not see a write another queue left in the GL2 without
a write-back, which the system now hands over (up to about 1.3 ms of latency, one small
submission per ms while a hold misses). No new row: the console reads the label through the GL2
and needs none of this; the deviation is the same one, W-A's.

### Concretely (G-A, G2-a), built 2026-12-07

1. `agc_gpu_ops` gets `wb(queue, *seq)` (one write-back job on the graphics ring for queue 0,
   else on that title queue's context) and `wb_done(queue, seq)` (0 signaled, 1 not yet, < 0 an
   error, not blocking). On the board: one 256-byte IB per ring, made once (`agc_submit_gpu.c`
   `ariel_agc_wb_build`, `ariel_cmd_acquire_mem_all` with GCR 0x8030).
2. `hold_poll`: once the queue is held, `wb_step` at each poll step: if one is outstanding, its
   fence is looked at; else at the first miss and every 1 ms one is handed over. A refused
   hand-over or a failed fence read is reported once per hold and the wait is polled on (the 2 s
   limits and W4-a unchanged).
3. Reported: one `[waits]` line per buffer whose hold ended after a write-back (how many), and in
   the queues' report the count handed over, the holds that ended after one, the failures.
4. `system/test_agc_submit.c` `wb_tests` (16 checks): the fake's label takes the hidden value only
   at a write-back's hand-over; a held wait ends on a compute and on the graphics queue; the
   first write-back before the hidden write, the next ones at least 0.9 ms apart, at most one per
   ms; a 5 ms fence spaces them 5 ms (one outstanding); none for a wait that holds at once; a
   refused one named once, the wait polled on until the label is written. Control
   `test_agc_submit_m7` (`AGC_WB_MUTATION=1`, no write-back): the three "reaches the GPU" checks
   fail (`make -C system check`).
5. Board, the author present (the twelfth run froze the board; a job may still wait on the GPU if
   this is not the whole cause): title F, the same start; read the `[waits]` write-back lines and
   the report's count. **Done 2026-12-08: passed** (the author's screen run from the launcher (2026-12-08, main of 2026-12-07 by `ariel hot`, `private/games/titleF-logs/run-20261208-screen1.launcher.log` and `.dmesg`): title F went past #186 to graphics buffer #436, showed frames and a cutscene's start; 845 waits carried on the CPU, 632 held, all 632 ended after a write-back (2792 handed over, 0 failed); queue 0x28's held about 0-2 ms (1-2 write-backs), queue 0x20's 7-12 ms (7-11); no kernel GPU message; the run ended at 15.64 s, exit 0, at the next trap (AR-201 sceAvPlayerGetStreamInfo)). The 7-12 ms holds of queue 0x20
   are the title's own order (its writer comes later), each ended by a write-back.

### Run screen2 (2026-12-08): a write-back that never finished

What was seen (the author's second screen run from the launcher, main's build of this amendment,
`private/games/titleF-logs/run-20261208-screen2.launcher.log` and `.dmesg`): the run stopped
at AR-203, graphics buffer #37 not at its cut in 2 s (its wait at dword 643 for 0xf111ed); compute
queue 0x20's buffer #23 was held 2 s at its opening wait on 0x2032402ba0 for == 0x63, reading 0x1,
nothing of it on the GPU. #37 writes that label 0x63 by `WRITE_DATA` at dword 420 (the `[pending]`
lines). Before the stop every hold ended after 1-10 write-backs (the run's count: 258 handed over,
67 holds ended after one, 0 failed). **Inferred from those counts, not seen:** in #23's hold the
write-backs stopped after 1 to 10, one handed over and its fence never seen signaled, so no other
followed (one outstanding). The log of that build could not show it: it named the write-backs of a
hold only once the hold ended, and #23's never ended; a stop of the same kind under the new
logging (below) would show it.
The kernel's messages name only `gfx_0.0.0`'s timeout and ring reset, after the stop; no compute
ring timeout.

The inference (level 3, not measured): the compute write-back job was held by the kernel's
scheduler before the ring, behind a dependency on the title's VM that waits for graphics #37
(which waits for queue 0x20): an always-valid BO's move or eviction synced through
`vm->last_update` (Linux v6.18 `amdgpu_ttm.c`, `amdgpu_vm.c`), or a page-table update
(`amdgpu_vm_bo_update`'s clear) synced with `AMDGPU_SYNC_EQ_OWNER`. Not separated from case 4 of
"To decide" (the write-back behind another queue's GPU wait on the shared compute ring), which the
run cannot tell apart either. The candidate fix, not built: hand the write-back over from a VM of
its own (a second DRM file of Ariel's, with no title BO; the GL2 is one for the whole device), so
no dependency of the title's VM can hold it. The board probe of it (built and run 2026-12-08):
`labelvis-l2vm` (the write-back from a second VM while a graphics job waits with the write in the
GL2) and `labelvis-l2vmblk` (the same while a compute job of the title's VM is held in the
scheduler behind that graphics job). **Run 2026-12-08, both VISIBLE 20 of 20** (`captures/20261208-172637-system-labelvis`,
`-172702`; amendment 4's facts, which proposes the fix). Their reach: `l2vmblk` shows only that the scheduler does not
hold one entity's job behind another entity's unmet dependency, not a shared ring (the held job
never reaches a ring, and the kernel may give each context's compute entity a different compute
ring); neither exercises case 4 of "To decide"; a VISIBLE `l2vm` does not separate the
`ACQUIRE_MEM` from the kernel fence's own GL2 write-back at the job's end. What each result means:
`research/label-visibility-to-the-cpu.md`, "A write-back from a VM of its own".

What the new logging settles (built 2026-12-08, `agc_submit.c` `wb_step`, `wb_state`; checks in
`system/test_agc_submit.c` `wb_tests`, "write-back outstanding"): the held line ("held N s") and
the queue's line in the stop's report now name, for the hold, the write-backs handed over and seen
done, the one outstanding (its fence's sequence, its age since its hand-over, and whether an
earlier hold handed it over: one left outstanding when a hold ends is the next hold's start, in
neither of its counts; since the review of the 2026-12-08 commit), and the longest
hand-over (the CS ioctl) and fence look in the run; the run's count line gives the two longest
too. A next stop of this kind shows whether one write-back stayed outstanding for the whole hold
(age near the hold's), or whether they went on finishing and the label still read the old value
(then the write is not in the GL2, a different cause). The `[pending]` writes now decode a
`WRITE_DATA`'s dst_sel, engine and cache policy and a `RELEASE_MEM`'s GCR bits, cache policy and
dst_sel (`agc_submit.c` `ariel_agc_write_path`, field positions cited there), which answers "To
decide" 1 for the writes the stop lists.

### To decide (amendment 3)

Decided: G-A, G2-a, P = 1 ms. Still open, for the board run to answer, not a decision for now:

1. Why title F's earlier 0x63 writes (dwords 110, 393, 504 of #186) reached the CPU and the one at
   dword 770 did not: decode the whole dword 1 (GCR bits 12-22, cache policy bits 25-26) and the
   destination select of the title's `RELEASE_MEM`s between each write and its wait
   (`research/label-visibility-to-the-cpu.md`, "The smallest board check"). If the title's own
   releases write the GL2 back, the console's behaviour may rest on them and the write-back here
   covers only what the console's shared GL2 covers.
2. The cost of a long hold (above) on the board: the report's count against the run's length.
3. **Not measured, the board run is the first evidence:** a write-back on the graphics ring (a
   graphics hold whose writer is a compute job; the probe measured compute-ring jobs only), and a
   label in VRAM (the probe's labels were in GTT; title memory is in VRAM). A title F run that
   passes covers only the path it took: the report's write-back count says which queue held.
4. **A write-back behind a wait on the shared compute ring:** every title queue submits on compute
   ring 0 (1B, `agc_submit_gpu.c` `cq_submit`). If another queue's job sits at a wait left on the
   GPU, the write-back queues behind it, its fence does not signal, no further one is handed over
   (one outstanding) and the hold misses with no limit (W4-a), as before this amendment. The
   1.3 ms bound above assumes the ring is free. The held line (2 s, then every 10 s) and the stop's
   report name a write-back still outstanding and its age (since 2026-12-08, "Run screen2").
