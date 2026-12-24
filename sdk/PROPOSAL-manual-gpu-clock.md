# Proposal: a GPU clock chosen by the user (2026-12-15)

Status: **approved 2026-12-15** (the author: "Prossiga": 1A, 2A, 3A, 4A, 5 clocks up to 2000 as product states, 5A, 7 checks 3-5 unattended; the soak is a one-time measurement, not a gate). **Amendment 1, 2026-12-18** (the author): the thermal latch becomes a throttle that recovers when the board cools; the soak dropped. **Amendment 2, approved 2026-12-18 for version 2** (the author): a stepped throttle over the five points with an emergency drop, and the automatic clock obeying the user's limit. Power track (`TODO/power.md`); the task the
author chose on 2026-12-15 after S11 step 3. Not a change to a title-facing SDK call: no title sees
the clock (the console contract, `docs/ROADMAP.md`). A proposal because it changes the clock the
board runs titles at (today one fixed 1000 MHz state, `docs/DECISIONS.md` 2026-11-13), adds a
system setting and a UI contract, and asks the author for a product decision on 2000 MHz.

## What is needed

The board runs everything at 1000 MHz. Every point up to 2000 MHz at the board's own 1000 mV has
run on this board in tests (S3-S8), title F included, but only inside test runs. The user should
be able to give titles a higher clock, as the BC250 Control Center does on Bazzite, without making
the board less safe than it is now, and in a shape the automatic clock (S9, the PS5's model, on the
`power-clock` sub-track) can later take over without a new contract.

## Facts (with sources)

B = this board, C = Ariel's code on `power` (= `main` at the 2026-12-15 commit), CC = the BC250 Control Center
(`github.com/movacx/bc250-control-center`, MIT, commit `8ef7fc8`, read 2026-12-15 for facts only,
nothing copied; other boards, unverified here), H = a hypothesis.

| Fact | Source |
|---|---|
| The image writes one clock state at boot: `gpu-clock-set` writes `vc 0 MHZ MV` then `c` to `pp_od_clk_voltage`, the pair from `/usr/lib/arielos/gpu-clock` (1000 1000) | C, `os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/gpu-clock-set:16-19`, `:85-89`; `bringup:286-290`; `docs/DECISIONS.md` 2026-11-13 |
| `gpu-clock-set` refuses before writing: a voltage other than 1000 mV, a clock above `ARIEL_GPU_CEIL` (default 1000; the variable itself refused outside 1000-2000), a clock or voltage outside the `OD_RANGE` the kernel prints; after a failed `vc` no `c`, never a second value | C, `gpu-clock-set:24-32`, `:36-39`, `:75-83` |
| The kernel's `OD_RANGE` on this board: SCLK 1000-2000 MHz, VDDC 700-1129 mV (read on Bazzite's kernel; the image's own range is read from the file by `gpu-clock-set` at every call, which refuses a clock outside it) | B, `docs/BOARD-FACTS/machine-and-clock.md:155-165`; `docs/DECISIONS.md` 2026-12-01; C, `gpu-clock-set:78-83` |
| At 1000 mV the clock in effect, light / full ALU load, for the requests 1000 / 1250 / 1500 / 1750 / 2000: 1015.4 / 1268.5 / 1521.3 / 1771.7 / 2022.0 and 1013.9 / 1264.9 / 1515.1 / 1762.5 / 2009.8 MHz (inferred through `s_memtime`'s 21 ticks, not judged). Points between them never measured | B, `machine-and-clock.md:52-69` (S3, S3b) |
| A change does not stall work in flight: down in one step, up as a ramp (1000 -> 2000 in 22.50-22.91 ms after the write returns) | B, `machine-and-clock.md:70-76` (S4) |
| S11's step 3d already raises the clock to 2000 and back on every pending-map boot, through `gpu-clock-set` with `ARIEL_GPU_CEIL=2000` (the live change proven on the image); it already passes the pair as a file argument (`gpu-clock-set [PAIR [SYSROOT]]`) | C, `usr/lib/arielos/wgp-check:15`, `:58`, `:109-110`; `gpu-clock-set:5`; B, `sdk/PROPOSAL-cu-map-boot.md`, "Board results of step 3" |
| Title F at 2000 MHz (headless, rate 1 forced): 700 / 700 frames held 2 vblanks; at 1000 MHz 24 fps. Power and temperature not judged in that run (instantaneous reads 80-157 W). The only title run above 1000 MHz; 1250-1750 ran calibration kernels only (S3, S3b, S4) | B, `docs/DECISIONS.md` 2026-12-11; `sdk/PROPOSAL-frame-rate-cap.md`, "Facts" |
| Test runs in 1000-2000 MHz at 1000 mV are allowed without the author; the image's boot state stays 1000 MHz. **No clock above 1000 MHz is a product state today** (the raised ceiling is for test runs) | `docs/DECISIONS.md` 2026-11-06, 2026-11-26; `gpu-clock-set:10-12` |
| S9's power budget is 93 W on the GFX rail (`Power[1]`); the activity model's clock and constant terms grow with the clock (`4.02402 + 0.0213915 f` W at 1000 mV), so at a fixed voltage power and heat rise with the clock for the same work [I beyond the fit] | `docs/DECISIONS.md` 2026-12-01 (93 W); `research/bc250-cu-count/facts.md`, section 5, quoting `sdk/PROPOSAL-power-policy.md`, "Facts" |
| The voltage stays 1000 mV at every clock until S10 (a voltage per clock), so a lower clock saves less power than it could | `docs/DECISIONS.md` 2026-12-01 |
| **No thermal protection runs on the image.** The 85 C cutoff exists only in the test harness (`TELE_CUTOFF_C`, hwmon `temp1_input`, which reads `Current.GfxTemperature`) and in S9's approved but unbuilt backstop 5A (`GfxTemperature` >= 85 C latches 1000 MHz until the next boot) | C, `tests/perf/telemetry.h:39`; `tests/perf/pm_sample.c:29`; `research/bc250-power-characterization.md:37`; `sdk/PROPOSAL-power-policy.md`, option 5A |
| The hottest reads so far: S7 74.75 C (`GfxTemperature`); the ALU kernel's edge 64 C over 300 repetitions. No run has held 2000 MHz under a title for 30 minutes | B, `sdk/PROPOSAL-power-policy.md`, 5A; `docs/BOARD-FACTS/hardware-memory-raster.md:91` |
| The launcher runs as uid 0 (writes sysfs), starts a title by `fork` + `execv` and reaps it with `waitpid` in its loop; PID 1 restarts a launcher that exits | C, `os/README/boot-system.md:342-343`, `:304`; `shell/launcher/title.h:9-13`, `:126-171`, `:205` |
| S11's per-board system settings live in `system_data/priv/arielos/` (`wgp-map`), written durably by one writer | C, `system/libs/wgp_map.h:8-14` |
| The per-title options file (`system_data/priv/mms/ariel-title-options`) is approved for S12 but not built | `sdk/PROPOSAL-frame-rate-cap.md`, 2A; `next_prompt-power.md` |
| S9's kernel patch 0004 (on `power-clock`, 2026-12-14) adds `amdgpu_smu_clock_policy`; at boot its mode is `fixed`: nothing runs, no register written; it writes no clock in any mode yet | C (`power-clock`), `os/br2-external/patches/linux/0004-...-clock-policy-observe.patch:10-19` |
| **CC writes no clock itself**: it drives one of two governor daemons. Oberon (`oberon-governor`): CC edits `/etc/oberon-config.yaml` (`frequency` / `voltage` min and max) and restarts the service, after checking the GPU is idle (busy under 5 %), since a restart applies the minimum point at once. Cyan (`cyan-skillfish-governor-smu`): a range or a fixed clock over D-Bus (`SetRange`, `SetFixedFrequency`), the startup range in a TOML | CC `privileged/helpers/bc250-governor-config-helper:100`, `:109`; `src/bc250cc/infrastructure/gpu/gpu_repository.py:257-263`, `:1926-1948`; `cyan_gpu_engine.py:18-20`, `:155-170`; `src/bc250cc/domain/gpu/oberon.py:43` |
| CC's Oberon presets are ranges at 1000 mV: 1000-1500, 1000-1850, 1000-2000 MHz (and a legacy 2000-2000). Its Cyan route also changes the voltage (a 17-point table up to 2400 MHz / 1150 mV, custom 600-1210 mV): outside Ariel's rule. No preset is named "Extreme" at this commit (`docs/DECISIONS.md` 2026-11-06 calls 2000 MHz "the Control Center's Extreme": an older version's name, not checked) | CC `src/bc250cc/shared/contract.py:143`, `:153-170`; `privileged/lib/governor_toml.py:98-121`; `bc250-governor-config-helper:162` |
| **CC has no thermal protection of its own**: it reads the Cyan daemon's throttling properties and the `edge` temperature for display; any throttling is the daemon's. No timeout or watchdog revert; a fixed clock the hardware does not confirm raises an error and stays | CC `cyan_gpu_engine.py:108-129`, `:224-245`; `gpu_repository.py:1951-1982` |
| **CC's clock is global on the desktop; per game in its Game Mode plugin** (Decky): a profile per Steam app id stores a preset name, applied when the game starts, the previous state put back when it stops. Its config edits need root (pkexec) | CC `integrations/decky/bc250-quick-access/main.py:349-361`, `:1750-1784`, `:1809-1838`; `bc250-governor-config-helper:42-43` |

## What is closest to the PS5

- **On the PS5 the user never chooses the clock.** The system sets it from a fixed power budget and
  activity; "the clock rates of PS5 are fully automatic"; the title never sets it; dev kits offer
  locked profiles for optimization (M. Cerny, "The Road to PS5", 2020; Sony via Igor's Lab; press,
  level 3: `research/bc250-ps5-power-model.md`, section 2). S9 is that model; it is not ready
  (`power-clock`, part E).
- So a user-chosen clock is a **deviation** and is recorded as one (draft row below). The parts that
  stay close: the title still never sees or sets the clock; the choice is applied by the system,
  outside the title, before it starts (as a dev kit's locked profile is fixed for a run, not changed
  under it); the system at rest (the launcher) stays at its own state.
- The UI shape has room for "Automatic" so the PS5's model replaces the manual value later without
  a new contract.

## Options

### 1. Scope: one value for the board, or one per title

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **One value for the board, in the advanced system area** (beside the WGP map), applied to every title. Per title in V2, with S12's options file | The same step as the CU count (per title went to V2 on 2026-12-15, `docs/DECISIONS.md`); no dependency on S12's unbuilt file; one place to look | A title that does not need 2000 runs at it anyway (more power, more heat) |
| B | One value per title | Only the titles that need it run hot | Waits for S12's file (2A); one more state per title for the UI |
| C | Both (a board default, a per-title override) | Most flexible | Two places, a precedence rule; the most UI work for a first version |

### 2. When it applies

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **At a title's start, back to 1000 at its end**: the launcher sets the chosen clock just before it forks the title, and 1000 when it reaps the title; and 1000 at its own start (so a launcher restarted after a crash under a title puts the board back). No change during play | Close to a dev kit's locked profile (fixed for the run) and to CC's per-game form (applied at start, put back at stop); the launcher, the menus and idle time stay at 1000; the change is the one S4 measured (no stall) | A change needs the title restarted |
| B | Live, at once, the launcher included | Simplest | The board idles at the high clock; heat with nothing running |
| C | At boot (the pair file) | No new writer | Needs a restart for a change though the clock does not need one (unlike the CU map); the launcher runs hot |

### 3. The values

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The five measured points: 1000 (default), 1250, 1500, 1750, 2000 MHz**, all at 1000 mV | Each ran on this board under calibration kernels (S3, S3b, S4), their real clocks known; only 2000 ran a title (title F) | Coarse steps |
| B | Any 100 MHz step in 1000-2000 | Finer | The steps between were never measured; a run like S3 first |

### 4. Thermal protection in the system

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The launcher reads hwmon `temp1_input` once a second while a title runs above 1000 MHz; at 85 C or more it sets 1000 at once, latches 1000 until the next boot, logs one line and tells the UI** (a state word: "limited by temperature"). The 85 C and the latch are the harness's and S9's 5A (no new threshold, no recovery to invent) | The board can no longer run hot unattended; one read a second in a loop that already runs | The same reading as 5A (`temp1_input` = `GfxTemperature`), with no patch. A title loses its clock until a reboot. The latch lives in the launcher's loop: a launcher that hangs without exiting leaves the clock where it was (PID 1 restarts only a launcher that exits, and its start writes 1000); S9's kernel backstop closes that later |
| B | Wait for S9's kernel backstop | One backstop, in the kernel | S9 is not ready; until then no protection while a user runs 2000 |
| C | None (CC has none of its own) | Nothing to build | Unattended heat with no guard |

### 5. Who writes the clock

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The launcher runs `gpu-clock-set <pair file>` with `ARIEL_GPU_CEIL=2000`**, as `wgp-check:109-110` already does (no change to the tool's code; its header's "a test run may raise it" becomes "a test run or the user's setting"); its answer line is what the launcher records (`OD_SCLK` in the file is not the setting) | The one checked writer the boot and S11's 3d already use; its refusals stay the only checks | A fork + exec per start and end (milliseconds) |
| B | The launcher writes `pp_od_clk_voltage` itself in C | No exec | A second writer with its own copy of the checks |

## With S9 (the automatic clock, `power-clock`)

- The contract is one setting with two forms: `fixed <MHz>` and `auto`. V1 offers `fixed` only;
  `auto` appears when S9's policy runs, in the same row.
- Proposed rule, to be agreed with `power-clock` before S9's policy mode exists: under `fixed` the
  policy's mode is `fixed` (0004's boot state: it writes nothing) and the launcher is the only
  writer of `pp_od_clk_voltage`; under `auto` the launcher writes nothing and the policy owns the
  clock. The question went to the `power-clock` session on 2026-12-15 (the message was held by its
  permission mode, not read); 0004 today writes no clock in any mode, so V1 does not touch it.
- S10's voltage per clock changes nothing here: the voltage stays out of the user's hands.
- Since Amendment 2 (version 2): `auto` obeys the user's temperature limit, applied inside the
  policy as a stepped ceiling ("Amendment 2", point 2); `power-clock` designs how it reaches the kernel.

## The contract for the UI track (no layout)

- **State** (`system_data/priv/arielos/gpu-clock`, one line `fixed <MHz>`; missing or refused =
  `fixed 1000`): the chosen value; the five values of 3A; whether the thermal latch is set this
  boot; the last answer of `gpu-clock-set` (ok or the refusal line).
- **Where it is written**: the advanced system area, as the WGP map (1A). Takes effect at the next
  title start (2A); the row says so. No row in the Home menu over a running title (2A).
- **The rules** (values, stepping, file, the latch) are this track's, in a header beside
  `wgp_map.h`, with a host test; the drawing is the UI track's.
- A short note for the row, the UI's words: higher clocks use more power and heat; above the limit (85 C by default) the
  board returns to 1000 MHz until it restarts.

## Safety

- Clock writes only in the envelope already allowed (1000-2000 MHz, 1000 mV), through the same
  checked tool; never a voltage.
- **One soak at 2000, a one-time measurement, not a gate** (the author, 2026-12-15): title F at
  2000 MHz for 30 minutes on the board, `temp1_input` and `Power[1]` logged each second, guarded by
  the launcher's own 85 C latch (option 4A, built in step 1: at 85 C it writes 1000 at once), the
  kernel log read after. It records the margin to 85 C and the mean and peak `Power[1]` beside S9's
  93 W budget, for the board facts and the row's note; it does not decide which values are offered
  (that is "To decide" 5). A ring timeout, a reset or a latch in it is reported to the author.
- A failed `gpu-clock-set` before a title: the title starts at whatever clock the board has (1000,
  the launcher's own) and the refusal is shown; never a retry with another value.

## Checks (each with a control that proves it sees the defect, rule 5)

1. Host test of the rules header: values outside the five refused; a missing / corrupt file reads
   `fixed 1000`; the latch set by 85 C (85000 m°C) and not by 84999 (controls: a header that accepts
   1100; one with the cutoff at > 85).
2. Launcher host test with a fake `gpu-clock-set` (answering as the real one does, the S11 lesson):
   the pair at start, 1000 at reap, 1000 at the launcher's own start; the latch writes 1000 at once
   and blocks the next start's value (controls: a launcher that skips the reap write; one that
   ignores the latch).
3. Board, the setting applied (unattended, the envelope): the launcher starts title F with
   `fixed 1750`; `gpu-clock-set`'s answer lines read `1750` at the start and `1000` at the end, and
   the calibration kernel's clock reading (S3's method) after the title is back at about 1015 MHz.
   Control: the same with the setting `fixed 1000` must read 1000 at both writes (the test sees a
   setting that is not applied). The clock during the title itself is not measured: no sensor reads
   it (`docs/BOARD-FACTS/machine-and-clock.md`); the answer lines and S3's reading after are the evidence.
4. Board, the latch (unattended): title F at `fixed 1750` with the latch's threshold lowered by a
   test-only variable to 1 C under the temperature read at start: the launcher must write 1000
   within 2 s and log the latch; the next title start must stay at 1000. Control: the same run with
   the threshold at 85 C must not latch.
5. Board, the soak (Safety; one time, a measurement): guarded by the launcher's latch; its control is check 4, the same
   latch path (reading, threshold, the write of 1000) seen to trip on the board first.

## The deviation row for `docs/PS5-ALIGNMENT.md` (draft, written with the code)

| Deviation | Why it was accepted | What it costs later |
|---|---|---|
| **The user can fix the GPU clock for titles** (1000-2000 MHz, 1000 mV, the advanced area; set at a title's start, 1000 at its end) | On the PS5 the system sets the clock from power and activity and nobody chooses it (level 3, `research/bc250-ps5-power-model.md` section 2); that model (S9) is not ready on the BC-250, and at 1000 MHz some titles run below their rate. The title still never sees or sets the clock | Titles behave differently with the setting (unlike a console, where every unit runs the same); replaced by "Automatic" when S9 runs |

## Steps

1. The rules header and its host test; the launcher's writes at start, reap and its own start
   through `gpu-clock-set` (its header comment updated); the thermal latch; checks 1 and 2.
2. Board: checks 3, 4 and the soak (5). The contract handed to the UI track.
3. Later: per title (1B / 1C) with S12's file; "Automatic" with S9.

## To decide

1. Scope: **1A** (one value for the board, per title in V2), 1B or 1C.
2. When: **2A** (at a title's start, 1000 at its end and at the launcher's start), 2B or 2C.
3. Values: **3A** (the five measured points), 3B (100 MHz steps after a run like S3).
4. Thermal: **4A** (the launcher's 85 C latch until the next boot), 4B or 4C.
5. **Clocks above 1000 MHz at 1000 mV as product states** (today only in test runs): up to 2000
   (recommended: every point ran on this board, the 85 C latch guards the unattended case), a lower
   top, or none. The 30-minute soak at 2000 is a one-time measurement, not a condition.
6. Writer: **5A** (`gpu-clock-set <pair file>` with the raised ceiling, as S11's 3d) or 5B.
7. Board runs of checks 3-5 unattended on the free board (the envelope, the board-using track asked
   first, one run at a time)? **Recommended: yes.**

## Step 1 as built (2026-12-15)

- `system/libs/gpu_clock.h` (header only): the rules (the five values, `fixed <MHz>` in
  `<root>/system_data/priv/arielos/gpu-clock`, missing or refused = 1000, `gclk_step`,
  `gclk_choice_save` written durably through `wgp_file.h`), the write through `gpu-clock-set <pair
  file>` with `ARIEL_GPU_CEIL=2000` (the pair in `/run/ariel/gpu-clock-pair`; the child closes every
  fd above 2, so the lease never reaches it), the hooks (`gclk_init`, `gclk_title_start`,
  `gclk_title_end`, `gclk_watch`) and the latch (`/run/ariel/gpu-clock-hot`; the test file
  `gpu-clock-hot-test-c`, 1..84 C, can only lower the threshold). Not managed with no script or
  `ARIEL_GPU_CLOCK=off`.
- The launcher: `gclk_init` after the root is known (1000 at its start), a detached watcher
  thread (one read a second; if it cannot start, titles stay at 1000), `gclk_title_start` just
  before `title_spawn`, `gclk_title_end` on a failed spawn and from `title.h`'s new `on_reaped`
  hook (called once after the reap, on every path that polls the title). One mutex around every
  call.
- Checks: `make -C system check-gpu-clock` (the image's real `gpu-clock-set` on a fake `/sys`
  through a wrapper that only restores the fake file and records the call; 10 controls, each
  caught); `shell/title_test` (on_reaped once after the child is gone; control: the call left
  out). Review PASS (2026-12-15); its points fixed after it: the mutex held over `title_spawn`
  (the watcher's setter never forks beside the title's spawn, so its pipe cannot leak into the
  title), a failed `pipe()` logged with the clock unknown, a case where the real script refuses
  (one call, the clock unknown, 1000 tried once at the reap). Not judged offline: the launcher's
  call sites (no host control: board check 3 is their proof), the hwmon vendor filter with several
  cards, the watcher's one-second timing and its no-thread fallback, anything on the board
  (checks 3-5, step 2), the UI row (the UI track's).

## Step 2, part 1: on the board without the author (2026-12-16)

Batch `board/2026-12-16-s13` (main of 2026-12-15 18:12 + `power` of 2026-12-15 17:58), EFI SHA-256 `0ede4d17...`;
`ARIEL_QEMU_TIMEOUT=300 os/build.sh test`: 0 failures. The board was then put back on main's EFI
`49dcae9c`.

- **The launcher's start writes 1000** (the call site at `gclk_init`, proven): with no setting
  file the launcher log reads `[clock] no /system_data/priv/arielos/gpu-clock: fixed 1000;
  temperature .../hwmon0/temp1_input` and `[clock] the launcher's start: 1000 MHz, gpu-clock-set
  exit 0: card1: vc 0 1000 1000 ok, c ok; read back OD_VDDC 993 mV`.
- **The clock beside the running launcher** (S3's method, `clk_test --blob clk_w1.asb --groups
  96 --loops 2000000 --reps 5`): median q = 10.154944 over 480 waves (min 10.153943, max
  10.155251), so 1015.5 MHz as `100 MHz x q` (S3: 10.153673). That is the baseline check 3's
  reading after a title is compared with. No ring timeout or reset in the kernel log.
- **The latch does not trip while the clock is already 1000**, by design (`gclk_watch` returns
  at once when the applied clock is 1000: there is nothing to lower). Observed: the test
  threshold set to 49 C at 50 C, no `gpu-clock-hot` and no log line within 4 s. So check 4 needs
  a title running above 1000.
- **Why the rest waits for the author:** the launcher starts a title only on a pad press (no
  socket, file or virtual pad; `--auto` is a second launcher, kms and sudo). `gclk_title_start`
  and `gclk_title_end` run only from that path.

The plan for the author (the session drives SSH, the author presses the pad; batch image first):

1. `echo "fixed 1750" > /system_data/priv/arielos/gpu-clock`; open a title, play ~1 min, close
   it. Expect `[clock] a title starts: 1750 ... exit 0` and `[clock] the title ended: 1000 ...
   exit 0`, then `clk_test` about 1015 MHz. Failure: no line, an exit other than 0, or a clock
   well above 1015 after the title.
2. Control: `fixed 1000`, the same; no write above 1000 may appear.
3. Check 4 (as amended, Amendment 1): `fixed 1750`, open the title, then `echo <temp - 1> >
   /run/ariel/gpu-clock-hot-test-c`; expect within 2 s `[clock] ... at or above ...: 1000 MHz
   until the board cools below ... m°C` and `/run/ariel/gpu-clock-hot`; then remove the test
   file: with the board 10 C below the limit (75 C at the default 85), within about 5 s `the temperature limit ends` and `the board
   cooled: 1750 ... exit 0`, the hot file gone.
4. The soak: reboot (clears the latch), `fixed 2000`, title F for 30 minutes, `temp1_input` and
   `Power[1]` logged each second over SSH; the kernel log read after.

## Amendment 1 (2026-12-18, the author)

The author, on reading the latch: "o clock deve voltar ao selecionado quando a temperatura baixar,
seria como um thermal throttling controlado", and the soak "já foi realizado inúmeras vezes nessa
trilha" (title F at custom clocks, many and long runs). So:

- **4A amended:** at the limit (85000 m°C by default; the user's, last bullet) or more with the clock above 1000, 1000 is written at once and
  `/run/ariel/gpu-clock-hot` created (as before). While limited, the watcher keeps reading; once
  `temp1_input` is below the threshold minus 10 C (75 C) for 5 reads in a row (one a second), the
  limit ends, the file is removed and, if a title runs, its chosen clock is written again (log
  `[clock] ... the temperature limit ends`, then `the board cooled: <MHz>`). A warm or unreadable
  read restarts the count. With no title the limit just ends; the next start writes the choice.
- **The two values are chosen, not sourced** (no source gives a recovery point; S9's 5B said so):
  75 C is just above the hottest `GfxTemperature` read at 2000 MHz on this board (S7, 74.75 C,
  `research/bc250-power-characterization/results.md:122`), so a board that cooled there was seen to hold 2000;
  5 reads of a 0.25 C-step reading keep one noisy read from moving the clock. A board at the edge
  can cycle 85 -> 1000 -> below 75 -> chosen; each cycle takes tens of seconds (heating and
  cooling, the same BOARD-FACTS entry), and each step is logged.
- The test file `gpu-clock-hot-test-c` (a C below the user's limit; 1..84 before the last bullet) lowers the threshold and the recovery point with it.
- The UI's `latched` now means "limited by temperature now"; the note: above the limit the board
  runs at 1000 MHz until it cools 10 C below it. One exception the UI may meet: a launcher whose watcher thread
  did not start sets `latched` at its start and it never ends (the safe side; logged).
- While limited and at or above the threshold, a failed write of 1000 is tried again each second
  (the review of the amendment: before, a failed write left the clock where it was). A test
  threshold of 10 C or below puts the recovery point at 0 C or below: the limit then holds until
  a reboot.
- Check 4 gains its second half: after the limit, remove the test file; the clock must return to
  the chosen value within about 5 s while the title runs. Check 5 (the soak) is dropped.
- Offline: `check-gpu-clock` gains the recovery cases and controls 11 (no hysteresis), 12 (the
  first cool read ends it), 13 (the clock not written back), 14 (a refused 1000 never retried);
  14 controls caught.
- **The limit is the user's** (the author, the same day: "Ajuste para que esse valor de segurança
  seja alterável pelo usuário com o valor padrão de 85 graus", then "Prefiro que o valor seja
  customizável com botão de + e - com mínimo de 65 até 100"): `system_data/priv/arielos/
  gpu-clock-limit`, one line `limit <C>`, C an integer 65..100, + and - one degree
  (`gclk_limit_step`); missing or other text reads as 85. Read at every watcher tick (a change
  holds within a second); the recovery point is the limit minus 10 C; `gclk_hot_mc` clamps to 100
  whatever the file says. **86..100 is the author's accepted risk**: 85 C is the cutoff of every
  test since 2026-11-06 and no source says this board is safe above it (it shows no `temp1_crit`;
  whether the firmware throttles on its own was never observed). **Below about 70 the clock may
  stay at 1000 until the title ends**: the recovery point then sits under a title's own reading at
  1000 MHz (idle up to 59.5 C, run 0c's `T_idle`; BOARD-FACTS's line 46.97 + 0.2492 P gives about
  59 C at 1000 MHz, up to 1.8 C more later in a run): the safe side. The test file lowers below the
  user's limit, never above. UI contract: `gclk_limit_load` / `gclk_limit_save` /
  `gclk_limit_step`, `GCLK_LIMIT_MIN` / `GCLK_LIMIT_MAX`. Controls 15 (the user's limit ignored) and
  16 (a limit outside 65..100 accepted); 16 controls caught.
- **Risk feedback for the UI** (the author: values for experienced users; "cor de risco conforme
  aumenta o valor"): the limit's row shows a risk colour that is neutral from 65 to 85 (the tested
  cutoff and default) and rises step by step from 86 to its strongest at 100; below about 70 a
  neutral hint that the clock may stay at 1000 MHz until the title ends. The colours are the UI
  track's (DESIGN.md); the rule is this track's (`TODO/power.md`, the GPU clock row).

## Step 2 on the board, as amended (2026-12-18, unattended through the launcher channel)

The author's go-ahead: "O sistema permite uma nova abordagem onde você consegue controlar o
Launcher, use isso se necessário para fechar a feature". Board on main's image of 2026-12-17; the
launcher swapped by `ariel hot --launcher` (built from the 2026-12-18 commit, SHA-256 `8ea8b4ec...`; stamped
"unknown" only because two docs changed during the build), restored after. `fixed 1750`, the
launcher channel opened by `touch /run/ariel/launcher-control`, the title on Home's first tile
(title B) opened with `press cross` and closed through the Home menu (Close title, Close title).

- **Check 3, PASS:** `[clock] a title starts: 1750 MHz, gpu-clock-set exit 0 ... vc 0 1750 1000
  ok`; `gpu-clock-pair` read `1750 1000` with the title running; at the close `[clock] the title
  ended: 1000 MHz, gpu-clock-set exit 0`, the pair `1000 1000`. Not judged: the clock reading
  (`clk_test`) after the close; the setter's answer is the record.
- **Check 4 with the amendment, PASS:** at 53 C the test file set to 52: within 3 s (the check's
  next read) `gpu-clock-hot` existed and the pair was `1000 1000`; log `55000 m°C at or above
  52000 m°C: 1000 MHz until the board cools below 42000 m°C` and `the temperature limit: 1000 MHz,
  exit 0`. The test file removed: within 8 s the hot file was gone and the pair `1750 1000`; log
  `50000 m°C, below 75000 m°C for 5 s: the temperature limit ends`, `the board cooled: 1750 MHz,
  exit 0`. The title kept running throughout.
- **Found:** the watcher's lines reached `launcher.log` only when the title ended (stdout's buffer:
  the watcher thread printed, nothing flushed while the title ran). Fixed: `gclk_logf` flushes
  after each line. Not judged on the board yet (the next image).
- Kernel log: only the known `Unsupported clock type` lines (one burst per `pp_od_clk_voltage`
  read, `docs/BOARD-FACTS/machine-and-clock.md`); no ring timeout or reset during the run (the one
  reset in the log is from 70 s after the boot, ~2 h before).
- The soak: dropped (Amendment 1).

## Amendment 2 (2026-12-18, the author): a stepped throttle, one limit for both modes (version 2)

**Approved 2026-12-18 for version 2** (the author: "Aprovo as recomendações. Documente tudo para
implementarmos futuramente na V2"). Version 1 keeps Amendment 1 as built and tested; nothing below
is code yet.

### Why (the theory, from measured facts; the times are estimates, not measurements)

- Facts: `GfxTemperature = 46.97 + 0.2492 P1` (C, W) on a cold start, later points up to 1.8 C
  above, 3.7 C after a 600 s soak at 2000; about 91-93 W at 2000 MHz (70-75 C); about 59 C at
  1000 MHz (the line at about 49 W, beside run 0c's idle 59.5 C, as Amendment 1 derives it); heating and cooling take tens of seconds, cooling about 30 s
  (`docs/BOARD-FACTS/machine-and-clock.md`). The default limit (85 C) was never reached on this
  board.
- With today's cooling the limit does not fire. It fires only on a hotter board (room, dust, a
  weaker fan). Example, +15 C over the measured: 2000 settles near 88 C, so Amendment 1 cycles
  85 -> 1000 -> below 75 for 5 s -> the chosen clock -> 85, each cycle tens of seconds with a
  large share at 1000 MHz: for a GPU-bound title the frame rate falls by up to half and comes back,
  periodic and visible (an estimate: no frame rate at 2000 against 1000 is judged here).
- With +17 C or more, 1000 MHz settles above the recovery point (75 C) and the clock stays at
  1000 until the title ends.
- The 10 C gap is a choice with no source (Amendment 1). It is not needed as a noise filter (the
  5 reads in a row already are one); it only widens the cycle and lowers the mean clock.

### 1. The stepped throttle (fixed mode, the launcher's watcher)

- **Down:** while `temp1_input` is at or above the user's limit, the applied clock goes down one
  step every **3 s** (3 reads), never below 1000.
- **Up:** one step every **10 s** (10 reads in a row) while the reading stays at least **3 C**
  below the limit, never above the user's chosen clock. Up slower than down, so the clock settles
  instead of swinging.
- **Between the two** (below the limit, less than 3 C under it) the clock holds; the up count resets.
- **The steps are the five measured points** (`GCLK_POINTS`: 1000 / 1250 / 1500 / 1750 / 2000,
  250 MHz). The author's example in the discussion was 100 MHz; the five points are kept because they are the only
  product states measured and approved (DECISIONS 2026-12-15). A finer grid is a later choice, after
  the points between are measured.
- **Emergency (only Amendment 1's "1000 at once" is kept; its trigger and recovery change):** 1000
  at once when the reading reaches the limit + 3 C. It then recovers by the same stepped rule, from
  1000. A "still rising after a step" trigger was weighed and left out: heating lags the clock by
  tens of seconds, so the reading normally keeps rising for a while after each 3 s step, and such a
  trigger would turn most throttles back into the drop of version 1. From 2000 the steps alone reach
  1000 in 12 s.
- A failed write is tried again each second (as in Amendment 1).
- **A change from version 1:** an unreadable read counts as hot for the way down and resets the up
  count (V1 only resets the cool count, `gpu_clock.h` `gclk_watch`). So a sensor that stays
  unreadable brings the clock down to 1000: the safe side, chosen.
- The step in effect is kept in `/run/ariel/gpu-clock-hot` (today the flag file), so a restarted
  launcher resumes from it instead of from the choice.
- The UI's state gains the clock in effect under the limit: "limited by temperature: <MHz>"
  instead of only `latched` (a change to `gpu_clock.h`, agreed with the UI track first).
- 3 s, 10 s and 3 C are chosen, not sourced: 3 s is about a tenth of the measured ~30 s cooling,
  3 C is twelve steps of the 0.25 C reading, 10 s keeps a step up from undoing the last step down.
  They are checked by the measurement below and may change with it.

### 2. Automatic obeys the user's limit

- One limit for both modes: `gpu-clock-limit` (65..100 C, default 85), the same file and the same
  UI row.
- Under `auto` the launcher writes nothing (the ownership rule in "With S9"): any launcher write
  would be overwritten at the policy's next commit, which comes whenever its choice changes (S9 1A:
  the policy writes the same `cyan_skillfish_user_settings` as sysfs). So **the limit is applied inside S9's policy**: the
  policy reads the limit and keeps a ceiling that moves by the same stepped rule (down at the limit,
  up below it, emergency to 1000 as in point 1), rising back at most to 2000, the policy's own top; its per-period choice `f_max` is capped by that
  ceiling. The effect equals a lower power budget, while the policy keeps choosing from the
  title's activity.
- This replaces S9's backstop (1), a latch at 85 C until the next boot (`sdk/PROPOSAL-power-policy.md`
  5A), for the temperature only; backstops (2) and (3) stay latches. How the limit reaches the
  kernel (a debugfs / sysfs value written by the launcher at start and on change) is `power-clock`'s
  design, proposed there.
- Phases: (a) the stepped rule in the watcher for `fixed`; (b) `auto` born with the limit in the
  kernel; (c) later, whether `fixed` also moves its thermal guard to the kernel (no process to die:
  safer), a proposal of its own.

### Against the PS5

The PS5 does not set its clock from temperature: the clock follows modelled power, and temperature
is only a shutdown backstop (`sdk/PROPOSAL-power-policy.md`, "What is closest to the PS5"). The
stepped limit is Ariel's backstop for boards cooled worse than the reference, a deviation recorded
in `docs/PS5-ALIGNMENT.md` (the GPU clock row). On a board within the measured cooling it never acts.

### Checks (written with the code, each with a control)

- Offline (`check-gpu-clock`): down one point per 3 hot reads; up one point per 10 cool reads, never
  past the choice; the hold between limit - 3 C and the limit; the emergency at limit + 3 C; an
  unreadable read steps down, never up. Controls: one step per read, up as fast as down, no emergency, a step past the
  choice, a step below 1000, a step inside the hold band, an unreadable read treated as in V1 (no
  step down).
- On the board (unattended, in the envelope): title F at fixed 2000 with the test file setting the
  limit near 70 C: the log of clock and temperature each second, to see where it settles, how often
  it moves and whether the emergency fires. This measures the 3 s / 10 s / 3 C; it does not gate them
  (the author's rule of 2026-12-15 for one-time measurements).
