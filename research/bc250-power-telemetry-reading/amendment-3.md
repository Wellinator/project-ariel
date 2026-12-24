# S6, amendment 3: `smuclk_test --sampler` (2026-11-28, before any S6 run)

Part of `research/bc250-power-telemetry-reading.md` (at its 500-line limit; amendments 1 and 2
in this folder). Written before any S6 run: no data has been seen. Each item fixes a point that
sections 4 and 9 leave open for the sampler mode; no rule, threshold or class changes.

## B1. One repetition, S4's steps with the reads inside them

Each repetition runs S4's steps 1-8 as `tests/perf/clksw_test.c`'s top comment states them (the
start point A, 8 brackets, `vc 0 B 1000` stored, the CPU marker, the submit at `t_sub`, the
polls, the write `c` at the first poll with `t_p1 >= t_sub + F`, polls until the fence, 8
brackets, the checks), with the same constants and the same refusals. The reads of the one file
(`--file freq|query`) take place inside steps 5-6, and **one S4 poll follows every read**
(section 4, "The polls stay"). Outside the read windows the polls are S4's, one every 1 ms.

- **Steady** (`--no-write`, the `rd-ctl-P-<f>` cases): one window, from right after the submit
  until the fence signals (end 3) or 8192 reads (end 2); then S4's 1 ms polls until the fence.
- **Switch** (`--to B`, the `rd-sw-*` cases): window 1 from right after the submit, ending when
  the time is past `t_sub + F` (end 1), at 4096 reads (end 2; S4's 1 ms polls then run until
  `t_sub + F`) or at the fence (end 3, S4's "the sampler ended before `t_sub + F`", the records
  wrong). The write `c` is S4's code at S4's place (t0, t1). Window 2 starts right after `t1`
  and ends past `t1 + 100 ms` (end 1), at 4096 reads (end 2) or at the fence (end 3). Then S4's
  1 ms polls until the fence. Section 4's data check (window 2 ended by its time) reads end 1.
- **The time check** ("after each gap and before each read"): a TSC value compared with the
  window's end in TSC ticks (`TSC_TICKS_PER_MS`, 100 MHz). With no gap it is the `t_p1` of the
  poll just made (nothing runs between it and the check); with a gap, a fresh `tsc()` taken
  after the gap. "Past" is strictly greater.
- **The fence** is checked before each read, as S4 checks it before each poll (only after the
  repetition's first poll, S4's fix of 2026-11-27).
- **`--gap-us G`** (0..10000, default 0): the CPU spins (S4's `pause` loop on CLOCK_MONOTONIC)
  for G us from the end of the poll after a read to the next time check. 1000 is section 10's
  1 ms-gap variant; 25 is section 4's fixed gap, if run 1 calls for it.

## B2. The stop rule inside the sampler

Section 3's stop rule (the first failed read is the last: a refused message can leave the SMU
marked hung) meets a dispatch in flight. Read as: after the first failed read (stamp, open,
read, malformed content, `ret != 0`) **no further read and no clock write** (`c` sends SMU
messages) take place in the program; S4's 1 ms polls continue until the fence (the GPU is never
left with work the CPU stopped watching), the 8 brackets after it run (GPU only), the
repetition's file is written with the records so far, its window marked end 4, and the program
ends with the read's exit code (smuclk_test.c's codes: 1, 6 or 7) without further repetitions.
A read failure before `t_sub + F` leaves B stored but not committed (`vc 0 B 1000` without
`c`); the plan's stop rule then ends the run, and the clock stays A.

## B3. The SMC1 file in sampler mode

One file per repetition, `PREFIX-r<k>.bin` (k from 0, as S4's), little-endian:

- the 32-byte SMC1 header (`smuclk_test.c`): magic `0x31434D53`, version 1, **mode 3**
  (sampler), file 0 freq / 1 query / **2 none** (with `--no-reads`), `n_reads`, `csw_bytes`
  (the length of the CSW1 part that follows), then for mode 3 field 24 = `gap_us` and field 28
  = the window word: bits 0-7 window 1's end, bits 8-15 window 2's (0: no window 2, or not
  run), bit 16 set with `--no-reads`, the other bits 0. End codes: 0 not run, 1 past its end
  time, 2 the read cap, 3 the fence, 4 a read failed (B2);
- the CSW1 part, `csw_bytes` long: byte for byte the file S4's `clksw_test` writes for the same
  repetition (its 80-byte header, the 4 stamps, the 16 brackets, the polls, the waves);
- `n_reads` records of 32 bytes, as mode 2 (`u64 ta, u64 tb, u32 file, u32 v, i32 ret, u32 pad`),
  in read order. A read belongs to window 1 when its `tb <= t0` (the CSW1 part's `t0`), else to
  window 2; in steady mode every read is window 1.

A read whose stamp, open or read failed has no record (mode 2's rule). The polls count stays
within S4's 16384: at most 8192 reads, one poll each, plus 1 ms polls over a dispatch of at
most about 3 s (S4's `MAX_EST_CYCLES`).

## B4. The controls

- `--no-reads`: the same repetition with no read (file 2, `n_reads` 0, bit 16): the sampler
  and the write as S4's alone, through this program.
- `--no-dispatch`: S4's control, unchanged (no write, no read, no file; exit 3 if a record or a
  poll saw data the dispatch did not write).
- `--check-only` / `--expect-refusal`: S4's interface check of the blob (`clksw.s`), no device.
- `--load` stays refused ("not built yet"): part 7.

## B5. Readings the build fixed (same day, before any run)

- The order inside a window: the fence check, the read, its poll, the gap, the time check,
  then S4's write check. A poll whose `t_p1` equals `t_sub + F` is not past window 1's end, but
  S4's write is due at it: window 1 then closes with end 1 before the write.
- The gap follows only a poll that followed a read: each window's first read has none.
- After a failed read (B2) the OD_VDDC read-back is skipped too (a `pp_od_clk_voltage` read may
  send an SMU message: `cyan_skillfish_print_clk_levels` is not read here to rule it out).
- With `--no-reads` both window ends are 0 and `--gap-us` is refused; `--no-dispatch` refuses
  `--file`, `--no-reads` and `--gap-us`.
- The reader (`smuclk_judge.read_smc1`, mode 3) returns S4's record-check failure of the CSW1
  part (e.g. the sampler ended before `t_sub + F`) as a data error of that file, not an input
  error, so a file stopped in window 1 is still read. It refuses as input errors: a steady file
  with a window 2 or an end 1, a window 2 without a write, an end-2 window whose count is not its
  cap, a non-zero `ret` that is not the last record, reserved bits, end codes above 4, a file id
  that differs from the header's, and any length mismatch.
- A window holding exactly its cap may have ended by the cap (end 2) or by a failed last read
  that was recorded (end 4, B2); any other end with the cap's count, or end 2 below it, is
  refused (the review's note, fixed the same day; no offline file exercises the end-4 case).
