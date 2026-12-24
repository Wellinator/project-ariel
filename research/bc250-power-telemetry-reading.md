# S6: judging the reading patch on the board (design, offline, 2026-11-27)

Step S6 of `research/bc250-ps5-power-model.md` (section 6): the image's kernel carries patch 1
(`sdk/PROPOSAL-power-telemetry.md`, 1A and 2A's first part; `os/README/kernel-image/kernel-patches.md`, "The
kernel patches (power telemetry)"). S6 judges what the firmware's `GetGfxFrequency` (0x37) and
`QueryGfxclk` (0x0F) answer, against S3's sensor, and whether the full metrics table read
through `pm_metrics` is sane. **Written before any S6 run: the rules below are the
pre-registered verdict** (revised five times before any run, after five reviews). A later change is an
amendment written before the runs it judges, in `research/bc250-power-telemetry-reading/`
(amendment 1, 2026-11-28: the window's 113 reads, `rd-idle-P`, the mid-read windows).

Acceptance (S6's "done when"): a verdict for 0x37 and one for 0x0F from runs whose data checks
held and whose controls failed as required; the `pm_metrics` checks (header, identities, rails,
wrap, window) each with its class and its data. Patch 2 (Van Gogh's `pp_dpm_sclk` form, Raven's
sensor form) is written only if 0x37's verdict is CLOCK (the proposal, "Steps and checks" 5).

## 1. Facts the design rests on (each with its source)

Kernel paths are Linux v6.18.62 (`drivers/gpu/drm/` unless stated; the image's build tree).

| Fact | Source |
|---|---|
| Two read-only (0444) debugfs files, one message each, argument 0: `amdgpu_smu_gfxclk_freq` sends `GetGfxclkFrequency` = 0x37 and prints `GetGfxFrequency 0x%08x ret %d`; `amdgpu_smu_gfxclk_query` sends `QueryGfxclk` = 0x0F and prints `QueryGfxclk 0x%08x ret %d`; each send under `adev->pm.mutex`, the send itself taking `smu->message_lock`; created only with DPM enabled on MP1 11.0.8 | `os/br2-external/patches/linux/0002-*.patch` (`cyan_skillfish_msg_show()`, the two `debugfs_create_file()` calls); `os/README/kernel-image/kernel-patches.md` lines 31-54 |
| The files live in the device's real debugfs directory (`dri/<PCI name>/`); `dri/0` and `dri/128` are symlinks to it and `dri/client-N/` are per-client directories, so a glob over `dri/*/` finds the same file up to three times | `drm_debugfs.c` lines 356-377, 401-407, 433-443 (443: `minor->debugfs_root = dev->debugfs_root`); `drm_drv.c` lines 186-187 |
| With `single_open()` the show function runs on the first read at position 0; a read or `lseek` back to 0 on the same fd runs it again. So **one open, one read to the end, close = one send** | `include/linux/seq_file.h` lines 207-219; `fs/seq_file.c` lines 557-560, 171-298 |
| An answer the driver does not know marks the SMU hung (`SMU_FW_HANG`); a later send is then refused (`SMU is in hanged state`). The state is reset only when the SMU is started again, `smu_start_smc_engine()` at hardware init and resume (`amdgpu_smu.c` line 1884): in practice a power cycle | `pm/swsmu/smu_cmn.c` lines 332-333, 378, 448-449, 471; `tests/plans/perf-clksw.tests` (the stop lines) |
| What 0x37 and 0x0F answer is stated by no first-party source; the community governor reads `GetGfxFrequency` as MHz (R) | proposal, "Facts" (H rows); `research/bc250-power-management.md`, "What the community governor does" |
| `pm_metrics` = 16-byte header (`structure_size` 260, MP1 11.0.8, `pmfw_version`, `pmmetrics_version` 0) + the raw 244-byte `SmuMetrics_t`; each read a fetch bypassing the cache. `smu_cmn_get_smc_version()` returns the version cached at init (fetched by `smu_v11_0_check_fw_version()`), so a read sends **only the table transfer**: no gfxclk message | `os/README/kernel-image/kernel-patches.md` lines 19-30; `smu_cmn.c` lines 919-956; `smu11/smu_v11_0.c` line 202; `tools/pm_metrics_read.py` docstring |
| The metrics cache: a fetch (bypass or not) refreshes the cached copy and its time; a cached read reuses it while `jiffies <= metrics_time + 1` (`CONFIG_HZ=1000`: up to about 2 ms, at least 1 ms); `gpu_metrics` bypasses it on 6.18. With `NO_HZ_IDLE` a jiffy update may lag, which can only make a hwmon read refetch (an identity FAIL to look at), never reuse an older copy (no false pass) | `pm/swsmu/smu_cmn.c` lines 1036-1048; `research/bc250-power-management.md`, "The caches" |
| `power1_input` = `(Current.CurrentSocketPower << 8) / 1000`, printed `power_2_mwatt(q) * 1000` uW with `power_2_mwatt(q) = (q >> 8) * 1000 + (q & 0xff)`: whole watts plus 0..255 mW, **up to 0.744 W under** the true value (a value ending in 999 mW: 999 mW gives q = 255, printed 255 mW) | `pm/swsmu/smu11/cyan_skillfish_ppt.c` lines 163-165; `pm/amdgpu_pm.c` lines 43, 3261-3274; `tools/smu_metrics_check.py` `hwmon_from_mw()` |
| `in0_input` = VDDGFX = `Current.Voltage[1]`, `in1_input` = VDDNB = `Current.Voltage[0]`, mV, unconverted | `amdgpu_pm.c` lines 3186-3252 (VDDNB at 3233-3252, `AMDGPU_PP_SENSOR_VDDNB` at 3246), 3566-3568; `cyan_skillfish_ppt.c` lines 179-183, 245-256 |
| `gpu_metrics` powers are `uint16` copies of the `uint32` mW (wrap above 65.535 W) | `research/bc250-power-management.md`, "What goes where" |
| The firmware version the board reported: `0x00580600` (88.6.0) | `research/bc250-power-management.md`, "Facts" (Bazzite's log, 7.2's boot line) |
| `power1_average` reads 0 right after a `gpu_metrics` read (8 of 8, never with 5 ms or more between): H2, each fetch may close the `Average` window | `docs/BOARD-FACTS/machine-and-clock.md`; `research/bc250-power-management.md`, "Readings (H)" |
| S3 / S3b: `q = d(s_memtime) / d(s_memrealtime)` counts the clock in effect under the work that reads it; `f_rt` = 100.000 MHz | `research/bc250-ps5-power-model.md` section 10; `research/bc250-power-clock-under-load.md`, "The results" |
| S4: the change starts 34-75 us before `write("c")` returns; down is one step; up ramps, about 4.9 ms to 1250 and 22.5-22.9 ms to 2000 (about 44 MHz/ms), no stall; the epoch's uncertainty `w` 15.7-25.8 us; the `c` syscall lasts 352-1321 us | `research/bc250-power-clock-switch/runs-amendment-4.md`; `runs-and-amendments.md` (w) |
| On ArielOS the runner's user `ariel` is root; `sudo`, `bash`, `python3`, `kms` cases and `#!clock` are refused by name; the image has no python3 | `tools/README.md`, "The board booted in ArielOS"; `tools/ariel.py` `os_refusal()` |
| ArielOS's init mounts proc, sysfs, devtmpfs, devpts and two tmpfs, **not debugfs**; the kernel has `CONFIG_DEBUG_FS=y` | `os/init/init.c` `mounts()` (lines 173-183); `os/README/kernel-image/kernel-patches.md` line 179 |

S3b's levels, used for expectations only: light `q_L` 10.153535 / 12.682841 / 15.212643 /
17.714793 / 20.216510 and full load `q_H` 10.138759 / 12.648897 / 15.150739 / 17.625282 /
20.098205 at 1000 / 1250 / 1500 / 1750 / 2000 MHz.

## 2. Access: debugfs from a `gfx-ok` case (route A, approved)

Root is not the obstacle (the runner is root); the mount is (section 1). Route A: the plan
mounts debugfs itself, as a case, `mount -t debugfs debugfs /sys/kernel/debug` (busybox
`mount`, the applet the image's own scripts use: `usr/lib/arielos/bringup`,
`usr/bin/ariel-update`), and each run's last case unmounts it. `os_refusal()` refuses no
`mount` word. Rejected: B (init mounts it: permanent, for one step's files) and C (by hand: no
stamps against the sensor).

Every S6 program resolves each match of `/sys/kernel/debug/dri/*/amdgpu_smu_gfxclk_<name>` to its
real path and refuses to run unless **exactly one real path** remains (the PCI-named directory;
`0` and `128` are symlinks to it, section 1); it opens that file read only, once per read.

## 3. Run 0: the first sends (safety), each its own run (R0-A, approved)

Patch 0002 is split into one file per message (section 1), so each first send is a run of its
own (To decide 4). Run 0a sends 0x37 first (the message the governor uses as its reading, R, and
the one patch 2 depends on); run 0b sends 0x0F; run 0c is the first `pm_metrics` read (new kernel
code; it sends only the table transfer, no gfxclk message: the version is cached, section 1). Each run, the board
at the boot's 1000 MHz:

| Case | What is read |
|---|---|
| `dbg-mount` | the mount; `ls -lL` of the file: one real path, mode 0444 (0a, 0b) |
| `set-1000` | `gpu-clock-set` with `tests/perf/clk_pairs/1000.pair` (the boot's state) |
| `pre-clk` | S3's light sensor, `clk_test --groups 96 --loops 2000000 --reps 5` (the clock before) |
| `once-freq` (0a) / `once-query` (0b) / `pm-once` (0c) | `smuclk_test --file freq --once` / `--file query --once`: **one** open, read, close; prints and parses the line (format, `ret` 0) and its span (TSC before / after). `pm_sample --once`: one `pm_metrics` read, the raw bytes to a file. GPU idle |
| `post-clk` | the same sensor case (the clock after) |
| `dbg-umount` | unmount |

Checks (each one a stop):

1. The line parses and `ret` is 0 (0c: 260 bytes that `pm_metrics_read.py` accepts).
2. The kernel log of every case: no line from the SMU or the ring (`SMU is in hanged state`,
   `__smu_cmn_reg_print_error`'s lines, `Set sclk failed`, any `amdgpu` error, a ring timeout or
   reset); the only lines allowed are `set-1000`'s 9 `Unsupported clock type` (S3's cause).
3. The send moved nothing: `abs(q_post / q_pre - 1) <= dev(q_pre) + dev(q_post)` (S3's `q` and
   `dev`, section 5; S3's 1000b repeated 1000 to 2e-5 in `q`).
4. The board answers `ariel status` after the run.

**Stop rule.** Any of 1-4 failing ends S6's runs: no further send until the cause is understood
and written here. A hung SMU needs a power cycle (the smart plug, the author's). Run 0b is not
started until 0a's four checks are read; the judged runs not until 0a, 0b and 0c pass.

Run 1 (cost, GPU idle): `rd-idle-1000` and, after `set-2000`, `rd-idle-2000`
(`smuclk_test --idle`: 256 reads of each file back to back, then 64 of each 20 ms apart),
`set-1000`. Reported: each read's length `tb - ta` (min / median / max) per file, the raw
answers with no GPU work. Judged: `ret` 0 at every read, the kernel log clean (stop rule).

## 4. The clock readings: hypotheses and what discriminates them

For each message (0x37, 0x0F), `v` = its raw 32-bit answer, judged on its own, from cases that
read **only its file** (`rd-*-freq`, `rd-*-query`, section 10): each case keeps the full read
density for its message, and no reading of one is between two reads of the other.

- **H-clk**: `v` is proportional to the clock in effect (the sensor's `q`) when sent;
- **H-req**: `v` is proportional to the requested clock (the `c` write's MHz), whatever the load
  and through the ramp;
- **H-other**: neither (zero, a constant, a status word, a limit, a lagging value, a staircase).
  Units are not assumed: every rule is a ratio, so any fixed scale is judged the same; the scale
  is reported (`v / P`, and `v / (f_rt q)` under S3's 21-tick inference).

The GPU states in which `v` is read:

| State | GPU work | Sensor | Use |
|---|---|---|---|
| idle | none | none | reported only (`rd-idle-P`) |
| light | S4's sampler, `clksw.s`, 2 one-wave workgroups, `L` 400, `N` 131072 | `q` per interval (S4) | the steady light points, the ramps |
| full | S3b's `alu_aco_clock.asb`, 4096 workgroups, `--iters 65536` (**new**: S3b ran 4096 / 8192; about 292 ms at 1000 MHz and 146 at 2000 from S3b's 4459.54 ns per iteration, 25 ms per workgroup), one dispatch per repetition | `q_H` per workgroup (S3b's records) | the steady full-load points |

**What the data can resolve (expectations, not rules).** If `v` is integer MHz, one count is
1/P: 0.100 % at 1000, 0.050 % at 2000.

- Light, across points: `q_L(P) / q_L(1000)` differs from `P / 1000` by -0.07, -0.12, -0.30,
  -0.45 % at 1250 .. 2000. With one count of noise the tolerances sum to at least 0.30 % at
  2000: only 2000 is expected to discriminate.
- Full load against light (`D = q_H / q_L - 1`): -0.15, -0.27, -0.41, -0.51, -0.59 % at 1000 ..
  2000; H-req predicts no change. With one count each side the tolerances sum to at least 0.40,
  0.32, 0.27, 0.23, 0.20 %: **1500-2000 are expected to discriminate, 1000 and 1250 not**. A
  coarser or noisier `v` resolves fewer or none; the judge says so per point.
- **The ramp (the control)**: from 1000 to 2000 the clock climbs about 44 MHz/ms for about
  22.5 ms after `t1`. H-req reads the end value from the first read after `t1`; H-clk the
  climbing clock. Mid-ramp they differ by hundreds of MHz, against tolerances of tenths of a
  percent.

**The polls stay** (sampler modes only: the load has no wave-0 sample area). S4's polls of wave
0's sample area remain, one after every read (a memory read, no ioctl), so every repetition polls at least once (S4's fix, `runs-amendment-4.md`) and
the epoch keeps the polls' lower bounds.

**The sampling rate.** Judged cases read **back to back** (approved, Q3): ArielOS has no other
mailbox user, so the rate is the read's own, and the ramp needs density. Bounds: ramp cases read
in two windows, from `t_sub` to `t_sub + F` (F = 100 ms, the start level) and from `t1` to
`t1 + 100 ms` (over four times the 22.9 ms ramp: the ramp and, after it, the arrived window of
section 5), then wait for the fence; at most 4096 reads in each window, so at most 8192 a
repetition. A window holds its 4096 reads only if a read lasts at least 24.4 us (100 ms / 4096):
if run 1's shortest read is below that, the ramp cases get a fixed gap of 25 us between reads,
written here before run 8. The loop checks the time after each gap and before each read and
ends a window when it is past the window's end; the program records why each window ended, and
a data check requires the second window to have ended by its time (past `t1 + 100 ms`), not by
the 4096 cap. Steady cases read through the dispatch and stop at 8192 reads (they
need a level, not the whole dispatch). The disturbance this may cause is judged (section 6); a 1 ms-gap variant of
the 1000 -> 2000 case runs beside it.

**A read's time.** `ta` = `AMDGPU_INFO_TIMESTAMP` (S4's `tsc()`, 100 MHz), open, read to the
end, close, `tb`. The answer was taken at an unknown instant inside `[ta, tb]`. With S4's epoch
(the 16 brackets, `[d_lo, d_hi]`) the read's span on `s_memrealtime`'s line is `[ta + d_lo,
tb + d_hi]`, of length `len(k)`. For the light sampler, three ratios `dm / dr` of one estimator on **wave 0** (the
wave the polls read; wave 1's same three ratios are computed and their difference from wave 0's
reported, not judged), each over a **count of whole sample intervals**, not a time (32: a choice,
about 135 us at 2000 MHz and 270 us at 1000 from S4's 8516 cycles per interval). With `a_k` the
last sample at or before the span's start and `b_k` the first at or after its end:

- `q_pre(k)`: the 32 intervals ending at sample `a_k` (samples `a_k - 32` .. `a_k`);
- `q_post(k)`: the 32 intervals starting at sample `b_k` (samples `b_k` .. `b_k + 32`);
- `q(k)`: the intervals between the first sample at or after the span's start and the last at
  or before its end when there are at least 32, else the 32 intervals centred on the sample
  nearest the span's midpoint.

`q_pre`'s window lies wholly at or before the span and `q_post`'s wholly at or after it, so the
monotone-ramp bound of section 5 holds whatever the windows' length. **A read's windows are
defined** only when every sample they use lies inside wave 0's samples after amendment 4's head
exclusion (from sample `HEAD` = 2, the start of interval 3) up to its last sample. A read
without defined windows is left out of every sensor term (`q_s`, `tol_qs`, `q_B`, the ramp
classification, K1, K6): in the steady cases this removes the reads made before the sampler's
first samples (reads start at `t_sub`) and after its last; its `v` still counts for `v`'s own
terms, rule 2 and the data checks. Per-interval `q_i` (S4's `tol_q`, 1.2-1.9 % per interval,
`runs-amendment-4.md` lines 41-43) are not used in the reading's rules: each window averages at
least 32 intervals, and its own bound is measured (`tol_qs`, section 5).

## 5. The judged quantities

Notation as S3 / S3b / S4: `dev(x)` the largest relative deviation of a repetition from its
median; S4's per-interval tolerances from the run's own `ctl-P` (no write, no reads), amendment
4's head exclusion and reader step included.

Per point P, from `rd-ctl-P-<file>` (S4's sampler, no write, reads), **over all 5
repetitions** (as S4: the noise-bound check below uses repetitions 0-2 only to test the bound):

- `v_L(P)`: the median of `v` over every read; `tol_v(P)`: the largest `abs(v_k / v_L(P) - 1)`
  plus one step of `v` relative to the level, `step / v_L(P)` (`step` in counts: the smallest
  non-zero difference between two of that point's own answers, in `rd-ctl-P-<file>` for
  `tol_v` and the reads under load for `tol_vH`; if they are all equal, 1, the word's least
  significant bit). Computed only when no answer is 0 (section 6, rule 2);
- `q_s(P)`: the median of the reads' `q(k)`; `tol_qs(P)`: the largest relative deviation from
  `q_s(P)` of any `q(k)`, `q_pre(k)` or `q_post(k)` (the three windows of section 4, at a steady
  clock all estimates of one level), **each window's ratio taken with its reader one step either
  way** (S4's per-reader step, amendment 4, applied to both readers of the ratio; `runs-and-amendments.md`, "Amendment 4", the step): `dr`
  one `s_memrealtime` step earlier and later (`s`, the gcd of every `dr` of the case; 4 ticks in
  S4) and `dm` one cycle either way, the four combinations; a held-out window one lattice step
  past the training extreme then holds, two fail;
- **the noise-bound check** (S4's amended rule, the step included): `tol_v` and `tol_qs` computed from
  repetitions 0-2 MUST hold for every read of repetitions 3-4, else a data FAIL ("the noise is
  not bounded at this sample size"), never an answer.

From `rd-load-P-<file>`: a read is **under load** when its span lies inside `[min r0 + 1 ms,
max r0]` of the repetition's records (while workgroups wait to start, every CU is busy);
`v_H(P)`, `tol_vH(P)` as `v_L`, `tol_v` over those reads (same noise-bound check); `q_H(P)` S3b's
(median over repetitions of the median over workgroups of `dm / dr`), `dev(q_H(P))`.

**The tolerance rule** (S3's derivation, used everywhere below): a value compared with a median
can deviate by its own bound plus the median's; a ratio of two medians by the sum of both
bounds. Every tolerance is such a sum of the data's own worst deviations plus one reading step:
no factor chosen by hand.

### Steady rules (1000 the anchor; 1000b judged against it)

| # | Hypothesis | Passes when |
|---|---|---|
| L-clk | light ratio follows the clock | `Rc(P) = (v_L(P) / v_L(1000)) / (q_s(P) / q_s(1000))` within `tc(P) = tol_v(P) + tol_v(1000) + tol_qs(P) + tol_qs(1000)` of 1 |
| L-req | light ratio follows the request | `Rr(P) = (v_L(P) / v_L(1000)) / (P / 1000)` within `tr(P) = tol_v(P) + tol_v(1000)` of 1 |
| L-disc | the point discriminates | `1 + gL(P)` outside `[(1 - tr) / (1 + tc), (1 + tr) / (1 - tc)]`, `gL(P) = (q_s(P) / q_s(1000)) / (P / 1000) - 1`: since `Rr / Rc = 1 + gL` exactly, L-clk and L-req then cannot both pass (to first order the condition is `abs(gL) > tc + tr`) |
| H-clk | the load's drop is seen | `Lc(P) = (v_H(P) / v_L(P)) / (q_H(P) / q_s(P))` within `hc(P) = tol_v(P) + tol_vH(P) + dev(q_H(P)) + tol_qs(P)` of 1 |
| H-req | the load changes nothing | `Lr(P) = v_H(P) / v_L(P)` within `hr(P) = tol_v(P) + tol_vH(P)` of 1 |
| H-disc | the point discriminates | `q_H(P) / q_s(P)` outside `[(1 - hr) / (1 + hc), (1 + hr) / (1 - hc)]` (`Lr / Lc = q_H / q_s` exactly; to first order `abs(q_H / q_s - 1) > hc + hr`), at every point, 1000 included |
| MOVE | the reading moves with the clock at all | `abs(v_L(2000) / v_L(1000) - 1) > tr(2000)` (both hypotheses predict about 2: 1.98-2.00) |

### The ramp rules (`rd-sw-1000-2000-<file>`, `rd-sw-1000-1250-<file>`)

Per repetition A -> B, the sensor's own arrival first: S4's rules on the sampler's intervals
alone (no reads), unchanged: its level A and "arrived" checks (data checks) and its `arrive`
interval `[r_(j-1), r_j]`. **The arrived window** runs from `r_j - d_lo` (the latest instant
the sensor can have arrived, placed on the TSC line) to `t1 + 100 ms`, the end of the reads:
about 77 ms for 1000 -> 2000 and 95 ms for 1000 -> 1250 at S4's arrivals. A read lies inside it
when its TSC stamps do, `ta >= r_j - d_lo` and `tb <= t1 + 100 ms` (the TSC line, the
conservative reading). `v_B` = the median of the reads inside it, `q_B` = the median of those reads' `q(k)` (the estimator
`tol_qs` bounds); data check: at least 3 such reads (an arrival after `t1 + 100 ms` leaves none:
a FAIL, and the read window then needs an amendment). With B's steady tolerances (`tol_v(B)`, `tol_qs(B)`), for each read k between `t1`
and the arrived window:

- **the bound on the clock during the span**: on an upward ramp whose clock does not fall, the
  clock at any instant of the span lies between the mean over the window before it and the mean
  over the window after it: `[q_pre(k), q_post(k)]`. Each is one window ratio of the estimator
  whose bound is `tol_qs`, so no per-interval tolerance enters. Data check (the premise): the
  reads' `q(k)` after `t1` never fall, `q(k+1) >= q(k) (1 - 2 tol_qs(B))`, until arrival. The
  premise uses `tol_qs(B)` along the whole ramp: the window bound at clocks between the levels is
  not measured (no steady point there), so B's stands in for it;
- **ramp-clk(k)**: `v_k / v_B` inside `[q_pre(k) / q_B (1 - e_B), q_post(k) / q_B (1 + e_B)]`,
  `e_B = 2 tol_v(B) + 2 tol_qs(B)` (`v_k` and the median `v_B`; a window ratio and the median
  `q_B`, both of the estimator `tol_qs` bounds);
- **ramp-req(k)**: `abs(v_k / v_B - 1) <= r_B`, `r_B = 2 tol_v(B)` (`v_k` and the median `v_B`);
- **discriminating(k)**: `q_post(k) / q_B (1 + e_B) < 1 - r_B` (the clock is below B by more
  than both bounds through the whole span; ramp-clk's upper end is then below ramp-req's lower
  end, so the two cannot both pass, exactly).

Each discriminating read is exactly one of **clk** (ramp-clk), **req** (ramp-req) or **none**
(neither). The minimum to judge: **3 discriminating reads in every repetition of
`rd-sw-1000-2000-<file>`** (a design choice, not derived: one read can coincide by chance).
About 20 are expected per repetition if a read lasts about 1 ms; run 1 measures it.

Every bound in these rules comes from the steady runs 2-7 and is applied to the ramp runs 8-9.
If the ramp runs are noisier, a true clock read can only fall outside its interval (none: being
discriminating it cannot be req) or fail a data check: a true CLOCK can become MIXED or FAIL,
never REQUEST or a false CLOCK.

**What each case is for** (and which reads count for rule 2's "judged case", section 6):

| Case | Status | Rules |
|---|---|---|
| `rd-sw-1000-2000-<file>` | judged | the ramp rules; rule 5's minimum; K1 and K6 |
| `rd-sw-1000-1250-<file>` | judged | the ramp rules: its discriminating reads enter rules 6-9; no minimum, no K1 (a 4.9 ms ramp at about 4.0 % of B per ms against a 2 ms shift: many shifted spans fall off the ramp onto the A or B level, so the eligible count is not assured on either side; K1 computed and reported) |
| `rd-sw-2000-1000-<file>` | reported | one step, both hypotheses predict the same; data checks only |
| `rd-sw-1000-2000-freq-g1000` | reported | the 1 ms-gap disturbance comparison; data checks only |
| `rd-ctl-P-<file>`, `rd-load-P-<file>` | judged | the steady rules (section 5); for the load, the reads under load only |
| `rd-idle-P` | reported | no GPU work; data checks only |


Reported, not judged: every read's `(t - t1, v / v_B, q(k) / q_B)`; the best-fit lag (the span
shift, in 0.1 ms steps within +-5 ms, that minimises ramp-clk failures); for 2000 -> 1000 (one
step: both hypotheses predict the same) the first read at the new level against `t1`; the shape
of `v` in the ramp (steps, their size and spacing).

## 6. The verdict, per message (`tests/perf/smuclk_judge.py`)

The first rule that applies, in this order; so every outcome is in exactly one class:

1. **FAIL (instruments)**: a data check of section 7 other than `v`'s noise bound fails (the
   sensor's `tol_qs` bound, the records, the epoch, the ramp's premise included), or K4-K6 do
   not fail as required.
2. **NEITHER (zero)**: `v = 0` in any read of a judged case (section 5's table; for the load,
   a read under load) (both hypotheses
   predict a positive value there). Tested **before** anything computed from `v`: `v`'s
   tolerances, its noise-bound check and its ratios are then not computed.
3. **FAIL (reading not bounded)**: `v`'s noise-bound check (`tol_v`, `tol_vH`, section 5) fails.
4. **NEITHER (static)**: MOVE fails (a constant or a word that does not follow a 2x clock
   change; a constant would otherwise pass ramp-req).
5. **INCONCLUSIVE**: a repetition of `rd-sw-1000-2000-<file>` has fewer than 3 discriminating
   reads (the control cannot be judged; the steady results are reported, not a verdict). Only
   that case counts here; `rd-sw-1000-1250-<file>` may have none.
6. **CLOCK** candidate: every discriminating ramp read (both ramp cases) is clk; L-clk and H-clk
   pass at every point; L-req fails at every L-disc point and H-req at every H-disc point. It is
   **CLOCK** when K1's counts are met on `rd-sw-1000-2000-<file>` and K2 and K3 fail as
   required; **INCONCLUSIVE** when
   only K1's count of eligible reads there is short; else **FAIL**.
7. **REQUEST** candidate: every discriminating ramp read is req; L-req and H-req pass at every
   point; L-clk fails at every L-disc point and H-clk at every H-disc point. It is **REQUEST**
   when K2 and K3 fail as required; else **FAIL**.
8. **NEITHER (other)**: every discriminating ramp read is none.
9. **MIXED**: anything else, with the counts of clk / req / none, the failing points and the
   best-fit lag printed.

Under classes 2, 4, 8 and 9, K1-K3 are computed where defined and reported (they judge a reading
that moves); K4-K6 are required in every case (rule 1), as they judge the instruments.

The resolution, printed with the verdict: CLOCK means "proportional to the sensor's clock within
`e_B` at every discriminating read and within `tc` / `hc` at every steady point"; a lag or lead
shorter than K1's `s` is not excluded. The load drop is part of the verdict only at H-disc points
(printed elsewhere: "not resolved at P").

**Controls**, from the same data:

| # | Control | Must |
|---|---|---|
| K1 | **a lagging or leading reading is excluded** (CLOCK candidates; required on `rd-sw-1000-2000-<file>` only, computed and reported on `rd-sw-1000-1250-<file>`): ramp-clk with every read's span shifted by `+s`, and separately by `-s` (each shift its own test). A discriminating read is **eligible** for a shift when the shifted acceptance interval does not overlap the unshifted one; for a reading inside the unshifted interval the shifted test then fails by construction, so what K1 judges is the count. `s` = 2 ms (a choice), or, if run 1's median span `len` (with `2 w`) is longer than 0.5 ms, `4 len` rounded up to 0.5 ms, written here before run 8. Expected width of the unshifted interval at S4's ramp rate (about 2.2 % of 2000 per ms): `2 len` of ramp plus `2 e_B` | at least 3 eligible reads for `+s` and at least 3 for `-s` in every repetition (fewer: INCONCLUSIVE, rule 6) |
| K2 | **discrimination across points**: L-clk with `q_s` of the nearest other point, L-req with the nearest other point's P (`tests/perf/clk_judge.py` `nearest()`: by MHz, a tie to the smaller relative gap; 1000 and 1000b not each other's) | fail at every point |
| K3 | **a constant-rate counter is not taken for the clock**: L-clk with `q_s(P) / q_s(1000)` replaced by 1 (what any constant-rate counter gives; `s_memrealtime` against the TSC: `a` = 0.999998 at every point, S3 (a)) | fail at every point but 1000 and 1000b |
| K4 | **the epoch sees a wrong rate** (S4's C4): the same-rate check with `s_memtime` for `s_memrealtime` | empty intersection in every repetition |
| K5 | **the disturbance detector sees a pause of the size asked**: S4's C3 as amended (amendment 2's conditions 1-5 over `E` = 400, 800, 1200 at 1000 and 2000, the constant 21 not judged, carried through amendment 4's head exclusion and reader step: as `tests/perf/clksw_judge.py` implements it), on run 8's six stall cases | hold at 1000 and at 2000 |
| K6 | **the sensor sees the ramp**: in each `rd-sw-1000-2000-<file>` repetition `q` leaves A and arrives at B (S4's C1) and at least one read lies between `leave` and `arrive` | hold (else a data FAIL for that repetition) |

**Disturbance** (an answer of its own, per message, beside the verdict): S4's stall detector on
`rd-ctl-P-<file>` and `rd-sw-*-<file>` with the same run's `ctl-P` tolerances: **NONE** or
**SEEN** (count, place against the reads). Under load: `abs(q_H,rd(P) / q_H,no(P) - 1) <=
dev(q_H,rd) + dev(q_H,no)` (`rd-load-P-<file>` against `load-P`): NONE, else SEEN. The ramp:
`arrive` of `rd-sw-1000-2000-<file>` within the range of `sw-1000-2000`'s (S4's case, no reads,
same run) widened by one sample interval: NONE, else SEEN. SEEN does not change the rules (each
read is judged against the sensor in its own span); the 1 ms-gap variant is reported beside it.

## 7. Data checks (a fail is FAIL, before any verdict)

- every read: one line in its file's exact format, `ret` 0, `ta < tb`, no read inside `[t0, t1]`
  (the program does not read while writing; `pm.mutex` also serialises it);
- S4's data checks on the sampler (design, "The verdict is FAIL" 1, as amended: records, epoch
  intersection, level A, window, the same-rate check); S3b's record checks on the load (magic,
  workgroup, `m1 > m0`, `r1 > r0`, `c1 > c0`, guard intact);
- every repetition file present (none is written after a fence timeout or a changed guard, exit
  2 / 5); at least one read under load in every `rd-load-P-<file>` repetition;
- the noise-bound checks (section 5; `v`'s after the zero test, section 6 rule 2);
- the ramp's premise (section 5): the reads' `q(k)` do not fall before arrival;
- reads with defined windows (section 4): at least 32 in every `rd-ctl-P-<file>` repetition, and
  the arrived window's 3 reads counted among them;
- the ramp cases' read windows: the second window's last read ends at or after `t1 + 100 ms`
  (section 4), and at least 3 reads lie in the arrived window (section 5);
- the kernel log of every case: only the expected `Unsupported clock type` lines (3 per
  `pp_od_clk_voltage` read by `clksw_test` / `smuclk_test`, 9 per `gpu-clock-set`), none for a
  debugfs or `pm_metrics` read. Any SMU line ends the sequence.

## 8. `pm_metrics` (`tests/perf/pm_judge.py`)

Read by `pm_sample` (C: no python3 on the image): each read a `CLOCK_MONOTONIC` stamp, the whole
file (`pread` at 0, 260 bytes expected), a stamp; the hwmon and `gpu_metrics` reads of a sequence
stamped too; raw bytes to a file, parsed on the PC by `pm_metrics_read.parse()` (imported).

**Header and size** (data checks): every read accepted by `parse()` (`structure_size` 260, MP1
11.0.8, nothing past it); `pad` 0; `pmmetrics_version` 0; `pmfw_version` `0x00580600`
(section 1). A different `pmfw_version` is a FAIL to look at: the header's offsets are then in
question.

**Identities, the same fetch** (data checks, exact). The sequence `pm_metrics` (a fetch: it
refreshes the cache), then `power1_input`, `in0_input`, `in1_input`. A hwmon read that ends less
than 1 ms after the `pm_metrics` read began sees at most one jiffy pass, so it reads that
fetch's cached copy (section 1) and must give exactly:

- I1: `power1_input` = `hwmon_from_mw(Current.CurrentSocketPower, '6.18')` (imported);
- I2: `in0_input` = `Current.Voltage[1]`, `in1_input` = `Current.Voltage[0]`.

Pairs past 1 ms are reported (`same` / `other`). A mismatch within 1 ms is a FAIL to look at:
the layout, or a late jiffy under `NO_HZ_IDLE` (section 1; never a false pass). Controls (each
MUST fail at least one judged pair, else the identity is reported as not discriminating and
counts as unproven): I1 with `Average.CurrentSocketPower`; I2 with `Voltage[0]` and `[1]` swapped.

**The wrap (H1 on the image).** The sequence `gpu_metrics` (a fetch), `power1_input` (its cached
copy, within 1 ms): `smu_metrics_check.py`'s check W, unchanged (the `k` with `gpu + 65536 k`
predicting the hwmon value exactly). 6.18 prints whole watts plus 0..255 mW (section 1), so a
printed value of 66.000 W or more means a true power of at least 66 W, and one of 64.255 W or
less a true power below 65 W; a printed 65.000-65.255 W can be either side of 65.535 W and is not
judged. **CONFIRMED**: every pair printed at 66.000 W or more is `wrap` (k = 1), every pair at
64.255 W or less `same` (k = 0); **REFUTED**: any judged pair otherwise; **NOT JUDGED**: no pair
at 66.000 W or more.

**The rails** (sanity; each a hypothesis H, judged as stated; no first-party source gives the
rails' relation to the socket). A field's range = min .. max over a case's fetches:

- R-a (dynamic power grows with the clock at a fixed voltage and activity, the model's premise,
  `research/bc250-ps5-power-model.md` section 5): `Current.Power[1]` under the full load at 2000
  above its range at 1000, the ranges not overlapping;
- R-b (work costs power): `Current.Power[1]` under the full load above its range at idle,
  **at 1000 only** (the idle pairs are taken at the boot's 1000 MHz), not overlapping;
- R-c (a rail is part of the package, inferred): `Power[0] + Power[1] <= CurrentSocketPower` in
  every fetch.

**SANE**: R-a, R-b and R-c pass; **NOT SANE**: which failed, with the data. Reported, not judged:
`Voltage[i] x Current[i] / 1000` against `Power[i]`; `Power[1]`'s share of the socket; `Average`
against `Current`; `CurrentSocketPower` against `power1_average`; `GfxclkFrequency` in both
halves (the fields that read 2-100 MHz and about half, BOARD-FACTS).

**The window (H2).** `pm-window-idle`: `pm_metrics` alone, the GPU idle, gaps (end of one read to
the start of the next) of 0, 2, 5, 10, 20, 50, 100 ms cycled in that order 16 times (112 reads,
about 3 s; cycling keeps a drift from aligning with a gap). Per read k: `dur_k =
(SampleStopTime_k - SampleStartTime_k) mod 2^32`, `G_k = ta_k - ta_(k-1)` (ns), `cont_k =
(SampleStartTime_k - SampleStopTime_(k-1)) mod 2^32`, `Accnt_k`; per gap group g, `med_g` and
`range_g` of `dur`, and `tol_g` = the largest relative deviation of a read's `dur / G` from its
group's median `dur / G`.

- data check: for reads 5 ms or more apart, `(SampleStopTime_k - SampleStopTime_(k-1)) mod 2^32`
  is non-zero and below 2^31 (the words move, forward; a stale buffer gives equal words);
- **GROWS**: `min range_100 > max range_2` (every 100 ms window longer than every 2 ms one);
- classes, the first that applies:
  1. **H2** (each fetch closes the window): GROWS, and for every gap of 5 ms or more the median
     `dur / G` within `tol_g + tol_50` of the 50 ms group's (two medians, each with its bound);
  2. **OTHER (grows)**: GROWS without that proportionality;
  3. **FIXED** (the firmware's own window, reads do not close it): every group's `med_g` inside
     every other group's `range` (under GROWS `med_2 <= max range_2 < min range_100`, so FIXED
     is never reached from a growing window);
  4. **OTHER**: anything else.
- control (required for an H2 verdict): rule 1's proportionality with each `dur` paired with the
  next read's gap (the cycle shifted by one) MUST fail.

Reported, not judged: `cont_k` (contiguous windows or not); the window's unit (the slope of `dur`
against `G`); `Accnt` against `G`; the `Average` fields at gap 0 (zeros predicted by BOARD-FACTS'
observation); `pm-window-freq` and `pm-window-query`, the 50 ms gap with one read of that file in
its middle, against the plain 50 ms group (does a message close the window).

## 9. The parts to build (offline, before the runs)

| Part | What it does |
|---|---|
| patch 0002, split (done, 2026-11-27) | two files, one message each (section 1); the image rebuilt (`linux-dirclean` follows the patch set's fingerprint, `os/README/kernel-image/kernel-patches.md`) |
| `tests/perf/clksw_common.h` | S4's writer (`od_write_pair`, `od_read_vddc`, the 1000-2000 / 1000 mV refusals), `tsc()`, the bracket and epoch code, moved out of `clksw_test.c` unchanged (S4's offline checks and judge selftest rerun to show it) |
| `tests/perf/smuclk_test.c` | `--file freq` or `--file query` (the one file it reads); modes `--once` (run 0), `--idle` (run 1), `--sampler` (S4's `clksw.s`: no write, or A -> B with S4's writer and time line), `--load` (S3b's `alu_aco_clock.asb`, 4096 workgroups, records, S4's epoch brackets around it); `--gap-us G`, bounded as section 4; the file check of section 2; per repetition a raw `SMC1` file (S4's `CSW1` header and parts, then `reads x { u64 ta, u64 tb, u32 file, u32 v, i32 ret, u32 pad }`, for the load S3b's records); `--no-reads`, `--check-only`, `--no-dispatch`, `--debugfs-root DIR` (offline fakes only) |
| `tests/perf/pm_sample.c` | `--once`; `--pairs N --gap-ms G` (identity and wrap sequences); `--window` (section 8), with `--mid-read freq or query`; `--load P` (the same ALU dispatch, repeated, pairs during it); raw blobs and stamps; `--sysfs-root DIR` (offline fakes) |
| `tests/perf/smuclk_judge.py` | sections 4-7; `--selftest` worlds, on a synthetic board defined exactly: S3b's steady levels (section 1), the clock `f = f_rt q` in MHz (`f_rt` 100 MHz, so 1015.35 .. 2021.65 light); a linear ramp from A to B over S4's median transition (22.94 ms to 2000, 4.98 ms to 1250) starting 50 us before `t1`; one step down at `t1 - 50 us`; reads of 0.2 ms back to back; the sampler's interval 8516 cycles (S4's measured `R`), `dm` exact, every `s_memrealtime` read rounded down to a multiple of 4 ticks (as `clksw_judge.py` does), no random term (so `tol_qs` is the lattice and its step, and every assertion below follows deterministically); `v` an integer. Worlds whose class follows from the rules in a line, each asserted: **true clock**, `v = round(f(t*))` with `f` the clock in MHz at the read's midpoint `t*`: every discriminating read clk, CLOCK; **true request**, `v` = the last requested MHz: every discriminating read req, REQUEST; **zero**, `v = 0`: rule 2, NEITHER (zero), before any `v` tolerance; **constant**, `v = 1500`: MOVE fails, NEITHER (static); **counter**, `v` = the read's index in its case, counting from 1 (from 0 the first read would be 0, rule 2): repetitions 3-4 lie beyond 0-2's bound, rule 3, FAIL; **2 ms lead**, `v = round(f(t* + 2 ms))`: reads more than 2 ms before arrival read above their clock interval and below B (none), reads in the ramp's last 2 ms read B while the clock is still up to 88 MHz below (req), MIXED; **request with a busy code**, the true request except `v = 65535` from `t0` until the sensor's arrival: every discriminating read none (`v / v_B` = 65535 / 2000, about 32.8), MOVE and the steady request rules pass, NEITHER (other) (the one NEITHER (other) world asserted). **drift**, the true clock times `1 + 0.01 t` with `t` the case's time in seconds (1 % a second, far above the noise bound): repetitions 3-4 lie beyond 0-2's bound, rule 3, FAIL. Worlds whose class is not derived here, defined exactly: a clock lagging by 3 ms, `v = round(f(t* - 3 ms))`; a noisy word, `v` uniform over 1 .. 2^32 - 1, independent per read; a staircase, `v` = the clock rounded down to a multiple of 100 MHz, updated every 2 ms: the selftest records the class the rules give and asserts only that it is neither CLOCK nor REQUEST (no false verdict). INCONCLUSIVE: the true clock with reads of 10 ms (fewer than 3 discriminating reads), and the true clock with K1's `+s` or `-s` eligible count short; at integer-MHz resolution H-disc true at 1500-2000 and false at 1000-1250 (section 4). Each control: K2 or K3 made to pass (its input corrupted) in a CLOCK and in a REQUEST world gives FAIL, K1's eligible count short in a CLOCK world gives INCONCLUSIVE (rule 6), K4-K6 failing gives FAIL in every world, each at a single repetition and point; each data check with its corruption; the noise-bound check against a Gaussian tail (S4's seeds rule); disturbance NONE / SEEN; the classes' order (a world meeting two rules lands in the first); every formula recomputed independently; mutated copies (each rule, term, control) must fail, survivors listed with their reason (`clksw_mutate.py`'s pattern) |
| `tests/perf/pm_judge.py` | section 8; `--selftest`: blobs from `pm_metrics_read.synth()` with fake hwmon values: I1 / I2 exact and off by one, their controls; the wrap CONFIRMED / REFUTED / NOT JUDGED with printed values 64.255 W (judged below), 65.128 W (not judged) and 66.000 W (judged above); windows H2, OTHER (grows), FIXED, OTHER (the review's case: `dur` at 100 ms 1..200 with median 150, at 2 ms 2..3) and the shifted-gap control; a `SampleStopTime` wrap across 2^32 accepted; rails SANE and each of R-a / R-b / R-c failing; mutants as above |
| plan `tests/plans/perf-smuread.tests` | the cases of section 10, `gfx-ok`, the header listing the runs in order, the expected kernel lines per case, the stop lines |

Offline checks (`make -C tests/perf check`, `make -C system check` when the build volume is
free): both programs `--check-only` and `--expect-refusal` (another interface); the reader on a
fake debugfs tree (a good line per file, a malformed one, `ret` -5, the other file's format, the
same file through a symlink (one real path: accepted), two real paths, none: each with its own
exit); `pm_sample` on a fake sysfs tree (a `synth()` blob, a short one); the writer's refusals
(1999.5, 900, 2001, any voltage argument) as S4; both judges' selftests; the runner's chroot test
(`tools/remote/ariel-run-os-test.sh`) with a case that runs `mount` (not refused).

## 10. The runs (gw; one run at a time; the kernel log read after each)

`<f>` is `freq` or `query`: each `rd-*` case exists once per file, run one after the other.

| Run | Cases |
|---|---|
| 0a, 0b, 0c | section 3, each its own run with the author's go-ahead |
| 1 | `dbg-mount`, `rd-idle-1000`, `set-2000`, `rd-idle-2000`, `set-1000`, `dbg-umount` |
| 2-7 | one point per run, S3's order 1000, 2000, 1250, 1750, 1500, 1000b: `dbg-mount`, `ctl-P` (S4's `clksw_test --no-write`), `rd-ctl-P-freq`, `rd-ctl-P-query`, `load-P` (no reads), `rd-load-P-freq`, `rd-load-P-query`, `rd-idle-P`, `set-1000`, `dbg-umount`; each GPU case sets P itself with S4's writer |
| 8 | `dbg-mount`, `ctl-1000`, `ctl-2000`, `stall-1000`, `stall-1000-e800`, `stall-1000-e1200`, `stall-2000`, `stall-2000-e800`, `stall-2000-e1200` (S4's, for K5), `sw-1000-2000` (S4's, no reads), `rd-sw-1000-2000-freq`, `rd-sw-1000-2000-query`, `rd-sw-1000-2000-freq-g1000` (1 ms gaps), `set-1000`, `dbg-umount` |
| 9 | `dbg-mount`, `ctl-1000`, `ctl-1250`, `ctl-2000`, `rd-sw-2000-1000-<f>`, `sw-1000-1250`, `rd-sw-1000-1250-<f>`, `set-1000`, `dbg-umount` |
| 10 | `pm-pairs-idle` (200 sequences 50 ms apart: identities, wrap below 65.5 W), `pm-window-idle`, `dbg-mount`, `pm-window-freq`, `pm-window-query`, `dbg-umount` |
| 11 | `pm-pairs-load-1000`, `set-2000`, `pm-pairs-load-2000`, `set-1000` (the full load; the wrap judged where the socket passes 65.535 W) |

Every case's 5 repetitions set their own start clock; every run ends at 1000 MHz. Timeouts as S4
(60 s a case). A ring timeout, a GPU reset or an SMU line ends the sequence (section 7).

## 11. Safety

- Clocks only 1000-2000 MHz, the voltage only the board's 1000 mV (`docs/DECISIONS.md`,
  2026-11-26), written only by S4's writer (its refusals, moved unchanged) and `gpu-clock-set`.
- **No user-space write to the SMU mailbox** (same row): each message is the kernel's own send
  through the driver's locks (patch 0002), the table transfer the driver's own. The programs open
  the debugfs files and `pm_metrics` read only; nothing writes debugfs.
- One run at a time; the kernel log after each; each first send a run of its own with the
  author's go-ahead (To decide 4; section 3); section 3's stop rule holds for the whole step.
- Reads are bounded (count, time; section 4); the dispatches are S3b's kernel (25 ms per
  workgroup, about 0.3 s a dispatch) and S4's sampler (about 1.1 s at 1000 MHz, already run),
  far below the 10 s job timeout and the programs' 5 s fence.
- The debugfs mount is undone by each run's last case; a reboot also clears it (no init change).
- A hung SMU or GPU: the author power-cycles the board (smart plug); ArielOS boots by itself.

## 12. What is not judged

- The absolute clock: `v` in MHz against `f_rt q` rests on S3's 21-tick inference (reported).
- What either message is when the verdict is NEITHER or MIXED (only the data shown).
- The load drop at points that do not discriminate (expected 1000 and 1250); the drop's cause.
- A lag or lead shorter than K1's shift.
- An idle GPU's clock (no sensor); voltages other than 1000 mV; clocks other than the five
  points; the temperature (S7's axis); `GetGfxVid` (0x38), not in the patch.
- The cost of the reads as a policy input (reported per read; S9's question); long-term or
  high-rate safety beyond these runs.
- The meaning of the `Average` half and of `Accnt` beyond the window rule; the CPU core fields.
- Patch 2's correctness (its own review, after the verdict).

## 13. The author's decisions

Answered 2026-11-27 (the author: "prossiga", which approves the recommended options):

| # | Question as asked | Options | Answer |
|---|---|---|---|
| Q1 | one first send per run, as To decide 4 says? | R0-A (split patch 0002 into one file per message) or R0-B (the patch as built: one first run sends 0x0F then 0x37) | R0-A (recommended) |
| Q2 | debugfs access | route A (the plan mounts and unmounts it), B (init mounts it), C (by hand, run 0 only) | A (recommended) |
| Q3 | may the judged cases read the mailbox back to back for up to about 1 s a repetition (the governor sent the same messages routinely, R; ArielOS has no other user)? | yes or no | yes (recommended) |
| Q4 | runs 0a / 0b / 0c with the author's go-ahead but not at the board (smart plug), or at the board? | go-ahead (the 2026-11-26 envelope, `docs/DECISIONS.md`) or present | the go-ahead, not at the board (recommended) |
