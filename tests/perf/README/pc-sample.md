# pc_sample: the external perf-counter sampler (power track, S7)

`pc_sample` is the sampler of option A in `research/bc250-power-characterization.md` section 4.2,
its row in 5.1, and the instrument of runs 0a and 0b (section 6). It programs the GPU's performance
counters from its own amdgpu context on GFX ring 0, samples them every 10 ms or 100 ms, and writes a
raw `PCS1` file that `char_judge.py` reads on the PC. The register sequence lives in `pc_regs.h`,
which `pm_sample --counters` (branch B, 4.2.1) reuses inside its load IBs (the last section).
Built 2026-11-30. **Not yet run on the board.** Runs 0a and 0b are the author's, with the author
present (section 11).

## Use

    pc_sample --once --out FILE                     run 0a: GRBM only, GPU idle, two samples 100 ms apart
    pc_sample [--grbm-only] [--noclk] --period-ms 10|100 (--samples N | --seconds S) --out FILE
    pc_sample ... --check-only [--se N --gl2c M] [--dump] [--out FILE]

Run beside a load (`&`, then `wait`), it stops after N samples, or at SIGINT / SIGTERM (`kill
-TERM`). Either way it sends the end IB. `--noclk` is K-d's case (`pc-alu-4096-noclk`), where
`RLC_PERFMON_CLK_CNTL` is not written at the start. `--check-only` builds the IBs and checks them
without submitting anything. With `--se` and `--gl2c` it opens no device; without them it opens the
device only to read the two counts. The program's header comment holds the full contract: options,
exit codes and the file layout.

## The sequence (pc_regs.h; each value's source is in the header)

| IB | Packets, in order |
|---|---|
| begin | `CP_PERFMON_CNTL` (0x36020) = 0 DISABLE_AND_RESET; `SQ_PERFCOUNTER_CTRL` (0x36780) = 0x7f; `RLC_PERFMON_CLK_CNTL` (0x37390) = 1; `GRBM_GFX_INDEX` (0x30800) = 0xE0000000 (broadcast); the selects, one `SET_UCONFIG_REG` each: GRBM 0x36100 / 0x36104 = COUNT 0x0 / GUI_ACTIVE 0x2; SQ 0x36700 + 4n = event \| 0xF000 (SQC_BANK_MASK 15) for BUSY_CYCLES 0x3, WAVES 0x4, INSTS_VALU 0x40, SALU 0x3c, SMEM 0x3d, LDS 0x3b, TEX 0x44, EXP 0x38; GL2C 0x36E00 / 08 / 10 / 14 = BUSY 0x2, REQ 0x3, HIT 0x22, MISS 0x23, SELECT1 0x36E04 / 0C = 0; `EVENT_WRITE PERFCOUNTER_START` (0x17); `CP_PERFMON_CNTL` = 1 START_COUNTING |
| sample | `COPY_DATA` timestamp -> `cp_s`; `EVENT_WRITE PERFCOUNTER_SAMPLE` (0x1b); `CP_PERFMON_CNTL` = 0x401 (START_COUNTING \| PERFMON_SAMPLE_ENABLE); `GRBM_GFX_INDEX` = SE 0 / instance 0 with SA broadcast, the two GRBM copies; for each SE, `GRBM_GFX_INDEX` = that SE, its 8 SQ copies (0x34700 + 8n); for each GL2C instance, `GRBM_GFX_INDEX` = that instance, its 4 copies (0x34E00 + 8n); `GRBM_GFX_INDEX` = broadcast; `COPY_DATA` timestamp -> `cp_e` |
| end | `CP_PERFMON_CNTL` = 0; `RLC_PERFMON_CLK_CNTL` = 0; `GRBM_GFX_INDEX` = broadcast |

Sources: radeonsi's `si_perfcounter.c` (resume / suspend, GFX10's `never_stop_sq_perf_counters`),
the survey `research/bc250-perfcounters-gfx1013.md` sections 2-4, Mesa's `ac_perfcounter_gfx10.c`
and `amdgfxregs.h`, and the kernel's `gc_10_1_0_offset.h`, `_sh_mask.h` and `navi10_enum.h`.
Every perf-counter copy is a 64-bit `COPY_DATA` (source PERF, LO then HI) to memory with
WR_CONFIRM. Where the sequence departs from radeonsi, and why:

- `SQ_PERFCOUNTER_CTRL` is written alone. radeonsi also writes 0xffffffff to 0x36784, which is
  `SQ_PERFCOUNTER_MASK` only on gfx7-9 and is no register on GC 10.1 (the kernel's offsets jump
  from 0x39e0 to 0x39e2). RADV writes only CTRL on GFX10.
- The selects and every `CP_PERFMON_CNTL` write set `RESET_FILTER_CAM` (header bit 2). This is
  Mesa's own workaround for GFX10's ME register CAM, which "can skip register writes": RADV uses it
  on its selects, and radeonsi's selects do not. The sampler writes 0x401 to `CP_PERFMON_CNTL` again
  in every sample, the same value each time.
- A sample sends no `PERFCOUNTER_STOP` and does not wait for idle. One counting window stays open
  for the whole run (4.2: "no wait for idle"). radeonsi's stop closes one query.
- `GRBM_GFX_INDEX` is set to broadcast before the selects, using radeonsi's own broadcast word.

Never written: `CONTEXT_CONTROL` (the packet that froze this board,
`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`), any `SET_SH_REG` (so no
`COMPUTE_PERFCOUNT_ENABLE`, which radeonsi does not write on GFX10 either), `SPI_CONFIG_CNTL`, and
any register outside the list above. `pc_ib_check()` walks every IB before its submit and refuses
any other packet, register or event. It also refuses an IB that does not leave `GRBM_GFX_INDEX` at
broadcast, and an end IB that does not leave `CP_PERFMON_CNTL` at DISABLE_AND_RESET (exit 4). The
program never takes the profiling lock (`SET_STABLE_PSTATE`), creates no second context or queue,
writes nothing to sysfs, debugfs or the SMU, and does not use the SDK ring: it adds no
`ACQUIRE_MEM` and no cache flush per sample.

## Timing

The sampler keeps 64 slots, each with its own IB and results. Sample k uses slot k mod 64 and is
submitted at its deadline, without waiting for the previous sample. A slot is reused only after
the kernel fence of its last submit has signalled. Its results are read at that point, when the
fence's end-of-pipe write has put the copies in memory. A submit more than 1 ms after its deadline
is recorded as late. Deadlines are never moved.

**Not known, and decided by run 0b:** whether a sample can run during another process's dispatch.
The kernel source points to no: `amdgpu_ib_schedule()` (`amdgpu_ib.c`, Linux master, lines
183-212) emits a pipeline sync when the ring's last context differs from the job's
(`need_ctx_switch`). `gfx_v10_0_ring_emit_pipeline_sync()` (`gfx_v10_0.c` 8747-8755) is a
WAIT_REG_MEM on the ring's last fence, so it waits for every earlier job to finish. If the board's
6.18.62 kernel does the same, each sample IB waits for the load's dispatch to end, which is
branch B of 4.2.1. Run 0b's `pc-load-2000` judges it.

## The PCS1 file

Little-endian. The program's header comment is the reference; in short:

- **Header, 96 bytes:** u32 magic 0x31534350 ("PCS1"), u32 version 1, u32 flags (bit 0 SQ and GL2C,
  bit 1 clock gating inhibited, bit 2 `--once`), u32 period_us, u32 n_se, u32 n_gl2c, u32 V (values
  per sample), u32 n_samples, u32 gpu_counter_freq (kHz), u32 sample_bytes (40 + 8V), u32 n_late,
  u32 stop (0 done, 1 signal, 2 failure); u64 t_begin_ns, u64 t_end_ns (`CLOCK_MONOTONIC`), u64 tsc
  (`AMDGPU_INFO_TIMESTAMP` once after the begin IB), u64 tsc_m0, u64 tsc_m1 (monotonic around that
  read), u64 0.
- **V descriptors, 16 bytes each:** u32 block (0 GRBM, 1 SQ, 2 GL2C), u32 select (the event ID),
  u32 the `GRBM_GFX_INDEX` value written before the copy, u32 the `_LO` register's byte address.
- **Samples, sample_bytes each:** u32 index, u32 late_us; u64 t0_ns and t1_ns (`CLOCK_MONOTONIC`
  just before the submit and just after it returned); u64 cp_s and cp_e (the CP's counter before
  the sample event and after the last copy); V u64 values.

SE and GL2C counts come from the kernel's device info (`num_shader_engines`, `num_tcc_blocks`) at
run time. They are printed, written to the header, and refused outside 1..8 and 1..64.

## Checks

- In the program: every copy written (each slot is filled with 0x6A6A6A6A6A6A6A6A before its IB),
  and `cp_s < cp_e`. Exit 3 otherwise; the end IB is still sent.
- `make check` runs `pc_words_test.py`. It writes the expected words from the sources itself and
  compares, register by register, every dword of the begin, sample and end IBs that
  `pc_sample --check-only --dump` prints, padded as submitted. Four configurations: `--once`, all
  blocks at 2 SEs / 16 GL2C, `--noclk` at 1 / 4, and 4 / 1. Seven controls must each be seen as a
  difference: a sampled `CP_PERFMON_CNTL` of 0x400, an SQ select on the wrong register,
  RESET_FILTER_CAM cleared, the last broadcast turned into a NOP, two copy sources swapped, a padding
  count changed, an IB one dword short, and one dword long. The dump's reader refuses a line one word
  short of its count and a dump without the end IB. The test also reads back the PCS1 header and
  descriptors from `--check-only --out`, and lints `pc_sample.c` / `pc_regs.h` for the calls section
  11 forbids, with a control.
- `make check` also requires `pc_ib_check()` to refuse each `--inject` defect (CONTEXT_CONTROL,
  SPI_CONFIG_CNTL, a CS_PARTIAL_FLUSH event, no final broadcast, an end IB left counting) with
  exit 4, and the program to refuse each bad option set with exit 1 and no out file.

## Uncertain on gfx1013 (judged by runs 0a / 0b, section 8.1)

- Mesa's table is Navi1x's. Neither Mesa nor the kernel has a gfx1013 exception (survey section 6).
- The kernel-only event IDs rest on `navi10_enum.h` alone: GRBM COUNT, SQ BUSY_CYCLES / INSTS_EXP /
  INSTS_TEX, GL2C BUSY / HIT.
- Whether SQ counts compute waves without `COMPUTE_PERFCOUNT_ENABLE` (K-b).
- Whether repeating START_COUNTING | SAMPLE_ENABLE with no STOP takes a fresh sample every time and
  never resets the counts (K-b's exact count; data check 7.2's non-decreasing counters).
- Whether the SQ counters are 64 bits wide (LO and HI are read, as both drivers do).
- Whether the ME's CAM skips a repeated `GRBM_GFX_INDEX` write. radeonsi writes SE 0 / instance 0
  twice in a row (GRBM, then SQ's SE 0), and so does the sampler. The value is the same either way.
- Whether the samples run during a dispatch (see Timing).

## In-IB counting: pm_sample --counters (branch B)

Under branch B of 4.2.1 the microbenchmarks count inside their own IB, and the sampler does not run
beside them (both would program the same global registers). `pm_sample --load P --counters
[--groups 4096|8192]` builds each load dispatch's IB in this order, with this file's sequence from
`pc_regs.h` (no constant is duplicated): the fills, `c0` (RELEASE_MEM after an L2 write-back), the
**begin** span, the kernel, `CS_PARTIAL_FLUSH`, `c1`, the **sample** span (into a slot filled with
0x6A6A6A6A6A6A6A6A before the submit), the **end** span. Every load IB therefore leaves the
counters at DISABLE_AND_RESET and `GRBM_GFX_INDEX` at broadcast. The brackets are other IBs and are
not counted. After the last repetition, and on every exit once a counter IB was submitted (a failed
check, a fence not seen, SIGINT or SIGTERM), an end IB of the end packets alone is sent and waited
for (exit 11 if it is not done). A signal stops the run before the next repetition (exit 13).

Where it departs from `pc_sample`:

- The counting window is one dispatch: begin and end in the same IB, a fresh reset per dispatch.
  One dispatch's count includes its launch and tail; 4.2.1's slope over the two grids removes them.
- The sample follows `CS_PARTIAL_FLUSH`, so it does not need radeonsi's wait for idle after
  PERFCOUNTER_SAMPLE either: the dispatch's waves have already ended.
- The IB also holds the dispatch (SET_SH_REG, DISPATCH_DIRECT, the fills and the timestamps).
  `pc_ib_check()` judges only the three spans, so `load_ib_check()` walks the whole IB: no
  `CONTEXT_CONTROL`; no SET_SH_REG of `COMPUTE_PERFCOUNT_ENABLE`; outside the spans no
  SET_UCONFIG_REG, no perf-counter event and no counter copy; the IB ends with the end span. Every
  IB `pm_sample` submits passes it, the plain `--load`, `--soak` and bracket IBs included (exit 12).

**`COMPUTE_PERFCOUNT_ENABLE` is not written.** The design leaves "whether SQ counts compute waves
without `COMPUTE_PERFCOUNT_ENABLE` in the load's own IB" to run 0b's K-b (section 14), so its
in-IB path does not write it. radeonsi, whose GFX10 sequence the design takes (4.2), never writes it
(mesa 26.2.6: no match under `src/gallium/drivers/radeonsi`; `gfx10_init_compute_preamble_state()`
in `ac_cmdbuf.c` has no write, the GFX12 and CDNA preambles write 0). RADV writes it in
`radv_emit_windowed_counters()` (`radv_perfcounter.c` :37-49), on a path RADV does not run on GFX10.
If K-b finds `WAVES` or `INSTS_VALU` at 0 under the load, that is the "compute waves not enabled"
defect K-b exists to see, and writing it becomes a proposal of its own.

The counts go into the PMS1 file, which becomes version 2 with `--counters` or `--groups 8192`
(version 1 is unchanged otherwise, so a version-1 reader refuses these files): a kind-9 record
follows each kind-7 dispatch record (seq P, arg the repetition), holding u32 n_se, n_gl2c, V,
groups; V descriptors of 16 bytes as PCS1's; u64 cp_s, cp_e; V u64 values. Each copy is checked
written, and `cp_s < cp_e` (exit 3). `pm_sample.c`'s header comment is the reference.

`make check` runs `pm_words_test.py`. It reads `pm_sample --check-only --counters --se N --gl2c M
--dump` (the IBs on fake addresses, no device) and requires the order above, packet by packet: each
fill's range exact, the user SGPRs the 32-byte block, `DISPATCH_DIRECT` G x 1 x 1, and the three
spans and the end IB word for word as `pc_words_test.py`'s expected sequence, which is written from
the sources and not from `pc_regs.h`. Without `--counters` the IB must hold no counter packet. Five
controls are each seen: the begin span after the dispatch, a sampled `CP_PERFMON_CNTL` of 0x400, the
end span dropped, the grid changed, the memory kernel's destination at the old 1 MiB, and one for
each other check of `structure()`: a fill's value, address, size and CP_SYNC, c0's address, a
begin-span word, a SET_SH_REG of `COMPUTE_PERFCOUNT_ENABLE`, the event after the dispatch, and a NOP
after the end span. Each `--inject` (cc, perfcount, ucfg, event, nobcast, endcntl) is refused by
`load_ib_check()`.

**`--count-brackets`** (with `--counters` only; `research/bc250-power-characterization/amendment-3.md`
D1, the control of K-b'). Run 0b's in-IB counts held, per load dispatch, one wave of the bracket
kernel per SE beyond `G x V(iters)`: the brackets run while the counters are at DISABLE_AND_RESET
and their instructions appear after the next start (observed, no source). With this option each
bracket's IB (`bracket_build()`) carries the same three spans around its own one-workgroup
dispatch, so the brackets count in a window of their own: no register, event or packet beyond the
load IB's spans, the IB passes `load_ib_check()` unchanged and ends with the end span, and a kind-9
record (seq 0 / 1, groups 1) follows each bracket's kind 8. The prediction is `G x V(iters)` exactly
in every load window and `V(1)` in each bracket window. `--check-only --dump` prints the bracket IB
too, and `pm_words_test.py` section 6 checks it word for word with and without the option, the load
and end IBs unchanged by it, its refusal without `--counters`, and five controls.

S7's mutation run (`make mutate-char`, `char_mutate.py`, in the build container) mutates the check
logic of both word tests (`compare()`, the lint, the dump's reader, `structure()`): 26 mutants. The
first pass left 12 alive (the reader's checks and most of `structure()`'s had no control); the
controls above were added for them, and all 26 are now killed.

Not checked offline: the kind-9 record's bytes (written only after a real dispatch) and anything the
board decides (the uncertain list above, and whether the counts of one dispatch are exact).
