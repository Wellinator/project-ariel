# S7+S8 amendment 2: the kernel's stack-depth line (2026-11-30, after run 0a, before run 0b)

Part of `research/bc250-power-characterization.md` (section 6, the kernel log; section 11). Written
after run 0a and before run 0b, the first run it judges. It changes nothing that run 0a judged
differently (see "Run 0a" below).

## What was seen

Run 0a (`captures/20261130-162530-perf-char`, deployed the 2026-11-30 commit): every case exit 0. The kernel
log held the 9 `amdgpu: Unsupported clock type` lines of `0a-set-1000`, nothing in `0a-safe` and
`0a-post-clk`, and one line in `pc-once-grbm`:

    [  727.971857] pc_sample (14814) used greatest stack depth: 12200 bytes left

Section 6 says "every other case none", so `char_judge.py` would have made this line a STOP.

## Its source

- The image's kernel is built with `CONFIG_DEBUG_STACK_USAGE=y` (the build's `.config`, line 5301,
  `linux-6.18.62` in the volume `ariel-os-build`).
- `kernel/exit.c` `check_stack_usage()` (line 868 in that tree) runs at every process exit and
  prints `"%s (%d) used greatest stack depth: %lu bytes left"` (`pr_info`) whenever that exit's
  free kernel stack is lower than every earlier exit's since boot (a static low-water mark).
- It names a process's own kernel stack, not the GPU, the ring or the SMU. It is printed at most
  once per new low-water mark, so any case may carry one, at any point of a session.

## The rule

- A kernel log line of exactly this form, `[<time>] <comm> (<pid>) used greatest stack depth: <n>
  bytes left` with `<comm>` at most 15 characters (TASK_COMM_LEN 16 with its NUL), is set aside
  from section 6's count and listed as a note (`char_judge.py` `STACK_DEPTH`, `kernel_log()`).
  A set case still needs exactly its 9 `Unsupported clock type` lines besides it.
- Any other line keeps section 6's rule. A line only like this one (another tail, a longer name)
  is still a STOP. `char_judge_selftest.py` holds both: the line in a load case and in a set case
  gives two notes and no STOP; two look-alike lines give a STOP (183 checks now).

## Run 0a

Run 0a's purpose (section 11): the first perf-counter write, GRBM only, GPU idle, with the author
present, and a clean kernel log before run 0b. `pc_sample --once` wrote 2 samples; its begin IB
reset, selected and started the counters, and its end IB left `CP_PERFMON_CNTL` at
DISABLE_AND_RESET, `RLC_PERFMON_CLK_CNTL` 0 and `GRBM_GFX_INDEX` at broadcast (its log). The
post check `0a-post-clk` read the same 1000 MHz state as before (`(r1 - r0) / (c1 - c0)` median
0.999977, `(m1 - m0) / (r1 - r0)` median 10.153). With the line above understood, run 0a passed
and run 0b may follow.

An earlier attempt the same day (`captures/20261130-161404-perf-char`, deployed the 2026-11-30 12:27 commit) stopped
at `pc-once-grbm` with exit 1 before any counter write: `tests/perf/char_fdinfo.sh` was not on the
board, because the ArielOS deploy ships only what a case's command names. Fixed in the 2026-11-30 13:23 commit
(char_case.sh given its helpers as arguments, `char_deploy.py` in `make check`).
