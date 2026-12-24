# Proposal: the title's compute queues in the submission (2026-11-11)

Status: **approved 2026-11-11, options 1A (B if the probe fails), 2A, 3A, 4A; 1B taken
2026-11-12** (the probe hung the board) (the author:
"let's go on with C"). Proposed and amended the same day (rule 3: the option closest to the PS5
leads, a KFD user-mode queue per title queue, after a board probe).
Concretely step 1 done 2026-11-11 (`ariel_cmd_compute_system_preamble()`, checked against RADV);
it found a new fact that bears on option 1 (Mesa turns the BC-250's compute queues off, the
facts table): question 5 below, decided 2026-11-11 by the author's delegation ("take the best
decision based on the PS5"): the recommendation, 1A kept and the probe checks a dispatch's output.
Concretely step 2 run once, 2026-11-12 (`20261112-091725-system`, `system/kfd_probe.c`): the
render node's VM became KFD's and graphics kept working on the same file, one PM4 queue was made
on render-node BOs, **the second queue's creation answered EIO and the board hung** (off the
network, a power cycle needed). By the approved rule a failed probe takes **1B**; the cause is
not readable: the kernel log of that boot (read 2026-11-12) ends at 09:17:09, before the probe
started, with no GPU line, so 1B stands (built). Had the log shown a fault of
the probe's own (a size, an argument), the probe is fixed and run again with the author at the
board before 1B is built. KFD runs on the board only with the author present from now on
(`tests/plans/system-kfd.tests`).
Concretely steps 4 and 6 done 2026-11-12, offline, the part that does not depend on 1A / 1B:
`sceAgcDriverSubmitAcb` / `SubmitMultiAcbs`, the compute walk, a worker per title queue and the
2 s stop, tested against fake GPU ops (`system/test_agc_submit.c`). The backend (step 3) is five
`cq_*` GPU ops, null on the board until it is written: a compute buffer there stops the run by
name. One finding: the console's own `sceAgcAcbWaitRegMem` words put a `SET_UCONFIG_REG`
thread-trace tag (`SQ_THREAD_TRACE_USERDATA_2/3`) around each wait, so that register passes the
compute walk.
Concretely steps 3 (with 1B) and 5 done 2026-11-12, offline, built before the hung boot's log was
read (the board was still off; the author: "build 1B now"): an amdgpu context per title queue on
compute ring 0 (`agc_submit_gpu.c`), the `COPY_DATA` values logged for each queue's first four
buffers. Step 7 on the board, the author present (2026-11-12): `20261112-125649-system-cq`, title
C's first compute buffer ran on its own amdgpu context on compute ring 0 (11 IBs, done after
227 us, 5 interrupt cuts, no hang); its COPY_DATAs wrote a non-zero GPU timestamp
(`0x1d47c9e933`). All four the log prints write the same address, so it shows the last value only:
the growth from one copy to the next is not seen. C then stopped in Ariel at a buffer whose
`cursor_down` is null (fixed: null is the top, as AnyPS5 reads it). Rerun
`20261112-125929-system-cq` (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`): the compute buffer ran again (289 us,
timestamp `0x20f9733a4f`) and C stops next at a graphics buffer's INDIRECT_BUFFER
(`sceAgcDcbJump`), which the census does not follow yet. `run-a` / `run-b` after it
(`20261112-125945-system`): no regression.
If the log shows a fault of the probe's own, 1A is reopened before any run.
**Amendment 1 approved 2026-11-12, F1 A, F2 A, F3 A** (the author: "Prossiga", the recommended
options; [amendment-1.md](PROPOSAL-compute-queue/amendment-1.md), course review R1): the graphics-ring fallback, and `run-c` judged by a
probe's compared output. Steps 1-4 and step 5's offline part done the same day (the probe,
`system/cq_probe.c`, and its plan). **Decided 2026-11-13 (F2 A): 1B stays, the fallback
removed.** The board run with the author (`20261113-133922-system-cq`): the probe 128 checks, 0
bad on both paths, controls seen, so 1B's outputs equal the graphics ring's; `run-c-gfx` also
showed the fallback cannot carry title C (a wait never provided in the single ring's order).
Step 6 done the same day.
**Amendment 2 proposed 2026-11-23, waiting for the author** ([amendment-2.md](PROPOSAL-compute-queue/amendment-2.md)): a title's wait
on memory across queues, after title D's ended in a kernel ring reset; only a diagnosis exists
(`ariel-run --hold-waits`, off by default).
**Amendment 3 approved 2026-12-07** ([amendment-3.md](PROPOSAL-compute-queue/amendment-3.md), the author: "Prossiga"): while a
wait carried on the CPU misses, the held queue's worker hands over a GL2 write-back job (first miss, then every
1 ms, one at a time), after title F's twelfth run froze on a write the CPU could not see. Built the same day.
**Amendment 4 proposed 2026-12-08, waiting for the author** ([amendment-4.md](PROPOSAL-compute-queue/amendment-4.md)): the
write-back handed over from a VM of the system's own, after run screen2's write-back stalled (inferred) on the title's VM;
the board showed a second VM's write-back makes the write visible (`l2vm`, `l2vmblk`, 20 of 20 each).
It adds a second kind of queue to the system's submission (`system/libs/agc_submit.c`,
`agc_submit_gpu.c`; until now the graphics ring only, `sdk/PROPOSAL-title-submit.md`) and one
public SDK function, the compute preamble (rule 4).

The proposal and its four amendments, one file each (in the folder `sdk/PROPOSAL-compute-queue/`):

- [proposal.md](PROPOSAL-compute-queue/proposal.md): what is needed, the facts from the sources and the board, options 1 to 4, where it differs from the PS5, "Concretely" steps 1-8, "To decide".
- [amendment-1.md](PROPOSAL-compute-queue/amendment-1.md): the graphics-ring fallback and the compared output (F1-F3; decided and closed 2026-11-13, 1B stays).
- [amendment-2.md](PROPOSAL-compute-queue/amendment-2.md): a wait on memory across queues (W-A, W-B, W-C; proposed 2026-11-23, waiting for the author).
- [amendment-3.md](PROPOSAL-compute-queue/amendment-3.md): the GL2 write-back while a wait carried on the CPU misses (G-A, G2-a; approved and built 2026-12-07, passed on the board 2026-12-08, title F's screen run).
- [amendment-4.md](PROPOSAL-compute-queue/amendment-4.md): the write-back from a VM of the system's own (G4-A recommended; proposed 2026-12-08, waiting for the author).
