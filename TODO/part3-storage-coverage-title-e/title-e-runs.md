# TODO: Part III, title E: its runs on the board, the direct-memory churn and frame drops, the tooling they needed

Part of [the index](../part3-storage-coverage-title-e.md); legend in [`TODO.md`](../../TODO.md).

## Part III: AnyPS5 → Ariel mini system

  - Title E, continued from [its imports](title-e-imports.md)
        - [x] Title E on the screen from the launcher (2026-12-01, main of the same day, the author): the
              image up to its main menu, amendments 1 and 2 board PASS (the first commit
              plane-only in 41.4 ms, its event 22 ms; one away of 1 s, back in 515 ms;
              `docs/BOARD-FACTS/input-and-display.md`, "The title's first flip"). The title then
              stops at `sceTextToSpeech2Speak` (TTS2 step 2; passed on 2026-12-02, step 3). The display
              buffers were made without VRAM_CONTIGUOUS (refused); titles D and A on this build
              and a MsgDialog type 9 on the screen not yet checked by this track
        - [x] The direct allocation's clear, one kept view per BO (2026-12-02, CPU only): a 180 s
              board run of title E with per-function timers measured sceKernelAllocateMainDirectMemory
              at 116 us a call, 104 of them `pool_zero_reused` (the memset 80 us, mostly page faults
              on a view made for each clear over 192 KiB; the munmap 24 us), under the memory lock the
              GPU worker takes; the author's interactive session made 183,000 allocations and
              stuttered. Now each pool BO (and each moved range's VRAM BO) has one CPU view, made at
              its first clear and kept; a moved range's view is unmapped before its BO is freed. Same
              zeroing semantics. `test_kmem` 433 (405 before), case 10k; controls m5 (no memset),
              m6 (a view per clear), m7 (the moved range's view left mapped) each fail. Board,
              2026-12-02 (headless 180 s, the same run as before, build of the same day,
              `run-20261202-kzero1.log`): 9,885 allocations at 40.3 us on average (116 before);
              sceKernelMapDirectMemory 51.6 us (42 before, one run each, not explained). Not
              measured yet: the author's interactive session (the stutters)
        - [x] Direct-memory churn, titles D and E (2026-12-02, S0 + S1, CPU only): both stutter and
              lose frame rate as the churn rises. The author's session of title E (about 10k live
              entries): sceKernelAllocateMainDirectMemory 179,059 calls at 110 us,
              sceKernelMapDirectMemory 176,475 at 84.9, sceKernelReserveVirtualRange 177,498 at
              72.6, sceKernelReleaseDirectMemory 179,168 at 60.4: about 58 s under the memory lock
              the GPU worker takes, 5,000-8,000 calls a second in bursts, nearly one `[memory]` line
              (a write under the lock) each. Done: the routine lines capped at 256 a kind, then one
              aggregate line a second and one at the run's end (`ARIEL_MEMORY_LOG=all` prints all;
              errors never capped), the lines written after the unlock; per-phase timers in the
              run's summary (lock wait, lookups, clear, kernel, log, rest; about 0.1 us a call on
              the PC); the release's overlay loop tests the range first
              (`sdk/PROPOSAL-direct-memory-pool.md`, note of 2026-12-02). `test_kmem` case 13,
              controls m8-m10. S2 tree built (2026-12-02, CPU only; review PASS 2026-12-03, its
              fixes in, re-review pending): the ordered tree of FreeBSD's vm_map shape, red-black
              instead of splay (`system/libs/kd_rbtree.h`, intrusive, augmented with the gap and
              max_free; `system/test_rbtree`, 10^6 random ops against a sorted array, first fit
              with alignment by division, cost in node visits; controls m1-m7 each fail; note in
              `sdk/PROPOSAL-direct-memory-pool.md`). S3 landed (2026-12-03, CPU only, review PASS;
              titles D and E both use it): the allocations (`g_blocks`) on the tree
              (`system/libs/kd_blocks.h`; every block walk O(log n + k); the same first fit,
              exact at coarse alignment; the overflow fixed: len > limit and a wrapping alignment
              EAGAIN at entry); `system/test_kd_blocks`, 10^6 random ops identical to the old
              array kept verbatim (`kd_linear.h`, test only), cost by visits, controls m1-m5;
              `test_kmem` case 14, control m17. S4 landed (2026-12-03, review PASS;
              titles D, E direct maps, F flexible): `g_maps` (index `g_by_va` deleted) on VA and
              direct-view interval trees, a ring per map call (`system/libs/kd_maps.h`; O(log n + k)
              but choose_va's list, GetPageTableStats O(n)); `system/test_kd_maps` (10^6 ops equal
              to `kd_maps_linear.h`, m1-m5); test_kmem m1 / m2 now KMR_MUTATION 4 / 5 (run
              under timeout 300). Board, title E headless 180 s (run-20261203-s4base / -s4): per
              call lookups map 15.1 -> 10.8 us, release 3.1 -> 1.7, reserve 4.9 -> 1.8; same calls,
              no new refused line, dmesg clean; the S4 run's start-up I/O was slowed by another
              session's copy benchmark on the same disk (reads 235 s vs 25 s): rerun E clean, and
              D and F not rerun yet. Review nits: test_kd_maps checks copies of kernel_direct.c's
              unmap / release / move sequences (can drift); "records never overlap" is relied on,
              not checked at run time; the cost check does not cover kmr_dv_next over aliasing
              views nor kmr_extent; BSS ~12 MiB for the records. Next: S5, the
              reservations on a tree and one tree of busy VA ranges (or another design) for
              `choose_va` (its first fit is over the union of maps, reservations and the hole;
              MAP_ALIGNED_SUPER asks 2 MiB). S5 landed (2026-12-03, CPU only, review PASS; board, title E headless 180 s, run-20261203-s5 on the 2026-12-03 11:26 commit against
              run-20261203-s4base on the 2026-12-03 02:06 commit: per call lookups map 15.1 -> 1.15 us, release 3.1 ->
              1.4, reserve 4.9 -> 1.2, allocate 0.9 -> 0.8; map 50.2 -> 36.9 us in all; 9349 flips
              against 8950, first flips in the first 5 s (the S4 run's slow start was the disk
              shared with another track's copy: reads 24.9 s here, 25.7 s base); same calls, the
              same one not-supported line, dmesg empty; titles D and F not rerun): the VA tree gains a gap augment (`va_min`, `va_max_gap`, from the
              subtree alone, so no neighbour field to keep); `kmr_choose_va` (`kd_maps.h`) finds
              the lowest candidate free of records by descent, then checks the sorted, merged
              other ranges (reservations, low 64 KiB, hole; reservations stay a small array) and
              moves past one it meets; inputs whose sums could wrap take an exact emulation of
              `va_first_fit`. The old busy list is the test-only reference
              (`kd_choose_va_linear.h`); `system/test_kd_choose_va`: 10^6 ops, every search's
              address or error identical; worst cost at 16 KiB 41 -> 54 visits for 1k -> 16k records (ratio 1.32);
              controls m6 (gap fields at a cut: aug), m7 (collision ignored: diff), m8 (O(n)
              walk: cost only). Open (older, kept exactly): an alignment above 2^63 wraps the
              alignment sum, so choose_va returns 0 or never returns (the emulation keeps it; the
              test stays at or below 2^63): an EINVAL at entry needs a source. Review nits: 395 of 1.1M searches took the wrap
              emulation (a targeted sweep of huge alignments / lengths would firm it up); the
              differential holds ~2,000 live records (the 16k run checks cost only); a zero-length
              record would block in kmr_fit_sub (no caller makes one). Then a board run of titles D and E for the phase table
              (the S3 "lookups" phase now includes the allocation's insert: not like-for-like with
              the earlier table; also log how often they ask an alignment above 16 KiB, where a
              first fit may visit up to n nodes). Open (older, same in the old code):
              `sceKernelAvailableDirectMemorySize` with alignment 2^63 casts it negative and
              overflows `best_size` (`kd_blocks.h` ~:402). S4a (2026-12-03, CPU only, (this
              step)): a fixed flexible map inside a reservation over a mapping replaces it as
              `map_direct` does (ENOMEM with 0x80) instead of leaving two records, keeping the
              reservations in the range; CPU-only flexible mappings can be cut; mmap
              FIXED | EXCL over a mapping EINVAL; range names die with their mappings (title F's
              stale name); `test_kmem` case 15, controls m18-m22 (`TODO/part3-title-d.md`). Only
              a map placed inside a reservation keeps the reservations it covers; a fixed direct
              map outside any replaces them as MAP_FIXED (15o, the reviewer's p4, with a control).
              Review: FAIL, FAIL, then the fix. Open: FIXED | EXCL across a reservation's edge
              with no mapping answers ENOMEM (choose_va's arena rule; on FreeBSD a PROT_NONE
              reservation is itself a mapping, so EINVAL may be the answer: unsettled)
              S6 gate: Title E in the world, headless, 2026-12-04 (run-20261204-nav6 on the 2026-12-04 commit,
              342 s, exit 0 by `end` in run-20261204-nav6.exit, dmesg empty in
              run-20261204-nav6.dmesg, the same one not-supported line as nav5 and pc4; status every 5 s in run-20261204-nav6.status, the moves
              in .walk): per 10 s, flips / s and allocations / s (from the `[memory]` 1 s lines):
              menu t 10-70 s 54.1-54.2, 0-56; world load t 70-120 s 33.0-53.7, 1020-2939 (up to
              4086 MiB / s allocated); world idle t 120-200 s 53.3-54.1, 87-153; left stick on the
              ground t 200-240 s 53.0-54.1, 405-954; in the air t 250-330 s 52.7-53.9, 103-176.
              Per 5 s (the summary's vblank-clock line), flips 268-272 in the menu, 264-272 in the
              world, 232 / 184 / 180 at the load then 256-263 for 20 s (status gave 160 / 170 there).
              Last 960 flips: nav6 53.5 fps, p99 116.67 ms, 18 held 4+ vblanks (118 in all);
              pc4 (menu only, 7,694 allocations in the whole run) 54.0 fps, 17 (107); nav5 17
              (109). Phases: nav6 allocate 156,841 at 83.98 us (lock wait 43.51, clear 38.29), map
              55.41 (kernel 49.38), reserve 47.22 (kernel 35.04); pc4 allocate 61.38 (lock 25.05,
              clear 35.19). Reading: the steady long holds (about one a second, ~6.5 vblanks
              each: 18 in ~18 s, the 54-against-60 fps gap) are the same in the menu (t 30-75 s
              with no `[memory]` line at all) as in the world: those are not the memory lock or the
              zeroing; their cause is not traced. The load dip (33 fps at 2675-2939 allocations /
              s, about 116 ms / s of summed lock wait at the run's average) stays a possible S6
              case: the lock wait per window and per thread was not measured. The world runs
              0.1-1.2 fps below the menu, not attributed. Not judged: the holds per window (only
              the last 960 flips). Measured 2026-12-04 (the 1 s `[memory]` line now carries t=,
              the lock wait by thread and the time held; `test_kmem` 13w, control m23; runs
              run-20261204-lock1 / -lock2, the route script, exit 0, dmesg empty): the dip (161-169
              flips per 5 s at 65-75 s) is not the memory lock: 75-90 s has as much or more wait
              (863-2,325 ms per 5 s) at 249-262 flips; the main thread waits at most 89 ms per 5 s.
              S6 moved to the optimization backlog. Profiled 2026-12-04 (`--profile` with the route
              script, runs run-20261204-prof1 / -prof2, exit 0, dmesg empty): with a warm page
              cache the dip is not storage (0 bytes read) and not a full CPU (it starts at
              2.35-2.50 cores busy); in both dip intervals and not after: the 7,100-7,250 files
              opened; in the second only: `scePthreadMutexLock` at 16.3-16.5 s summed per
              interval (8.8-9.8 us a call, against 2.1-3.7 after), so not where the dip starts;
              the main thread's CPU stays 76-89%, sampled spinning in `scePthreadYield`
              (`eboot.bin+0x1119905`) in the menu and in title code in the dip (3 samples: a
              lead). Not run: a cold cache. Main thread observed every 100 ms with its own Ariel
              time (2026-12-05, runs run-20261205-main1 / -main2, exit 0): in the dip it neither
              opens the files nor waits on a mutex (its own lock time 0.135-0.153 s per interval);
              it yields less (16-24 of 50 at the yield site, 37-40 in the menu) and runs more
              title code. Lead: `scePadReadState` 1.95-2.05 ms a call, longest 138-142 ms: with no
              controller the SDK pad rescans `/dev/input` every 1 s inside the call (~120 ms for
              the board's 5 devices, measured), the size of the menu's ~1/s holds. Next: check
              the holds against the scans, then the rescan off the title's thread.
              `research/title-e-load-stalls.md`.
              Closed 2026-12-07 for title E: S0-S5 and the clear after the unlock landed;
              the author's walk with a controller at 60.0 fps over the last 960 flips
              (`research/title-e-movement-drops/board-image-and-clear.md`). The streaming bursts'
              45-47 fps windows are in `docs/OPTIMIZATION-BACKLOG.md`; title D's side stays with its
              track.
        - [x] Title E world drops: the reused pool pages' clear after the memory lock's unlock
              (2026-12-07, landed the same day, review 2 PASS): only whole 64 KiB
              chunks of the block wait for the unlock (a display buffer's move copies the chunks
              its range touches); `test_kmem` 10l, controls m28 / m29. Board (2026-12-07): the lock's
              wait in the busy seconds 277-309 -> 100-105 ms a second; the 2026-12-07 commit not run on the
              board yet (next image). `research/title-e-movement-drops.md`.
        - [~] `ariel-run --pad-control`, step 1 of `sdk/PROPOSAL-scripted-input.md` (approved
              2026-12-02; libScePad claimed): built 2026-12-02, CPU only. The channel
              `/tmp/ariel-ctl-<pid>/sock` (0700, one client, `busy`), the commands press / hold /
              release / stick / status / end (`frame` answers `error not yet`), the hook before
              `ariel_pad_widen` at both read sites, "held until the title read it" with `ok read
              record N t=` / `not-read` after 2 s, the 30 s idle rest, `ariel-run --send`
              (`system/libs/pad_control.c`, `research/libScePad-spec.md`). test_pad 234 checks;
              controls m1 (hook disabled), m2 (no idle timeout), m3 (time only) each fail.
              `--pad-script` not built (the derived mode, later). Step 1 landed 2026-12-02 (review
              PASS on the second round; nits left: the listener fd on start's failure paths, no
              control for the "server first" busy check, a half-closing client gets no reply).
              Step 2 built 2026-12-03, CPU only: `frame` (the flip worker copies the shown buffer
              into a staging copy, a writer thread writes frame-<n>.bin / .txt into the channel's
              directory, the reply names the file and copy_ms; one request at a time), `texc
              --scale` (box filter), `tools/ariel.py frame <sock>`. test_videoout: the file is the
              shown buffer byte for byte, control "next buffer copied" fails; detile_check.py:
              --scale at 4x4 and uneven, control "rows dropped" fails; test_pad: frame via a stub.
              Board: the copy 0.54-0.63 ms per request (5.05 ms the first: first-touch page faults), flips steady
              through five requests, dmesg empty (run-20261203-pc2; the proposal's status line).
              Review PASS (2026-12-03) with fixes: the run-end cleanup repeats its pass while the
              frame writer is still writing (up to 3 s; test_pad 241, control m4). Nits open: a
              failed write leaves a partial frame until the run ends; frames asked with a bare
              --send and never fetched stay in tmpfs until then; the write-failure, malloc-failure
              and linear-copy paths untested; frame pacing around a request not compared.
              Step 3 built 2026-12-03, CPU only: status's `sig` (FNV-1a 64 over the 4096
              samples' colour bytes), test_videoout 543 with control VO_SIG_MUTATION 1 (over the count);
              landed 2026-12-04 (review PASS; nits fixed with step 4: one lock for lit and sig, the
              stored sample tested, control VO_SIG_MUTATION 2; test_videoout 546). Step 4 passed on the
              board 2026-12-04 (run-20261204-pc4): `press cross` read (record 2966; the bit 0x4000 line at the first read, 2938, the stray press), the menu
              left for Settings (opens +112, lit 3741 to 3966, a still signature after); two presses
              reached the title (a stopped driver script still ran), one press alone not isolated.
              The menu animates: two statuses with no press differ in sig. Step 5 on the board
              2026-12-04 (run-20261204-nav5, one driver): main menu to gameplay in four presses, each
              read once: `press up`, `press cross` (worlds list), `press down` (the saved world),
              `press cross` (in the world by t=65 s); no system dialog. In the world the right stick
              turned the camera, `hold cross` raised the player, the left stick moved it forward
              while airborne. Exit 0 by `end`, dmesg empty, no new refused line; 53.9 fps, p99
              116.67 ms over the last 960 flips. Measured in the world 2026-12-04
              (run-20261204-nav6, the same route, records 3055 / 3413 / 4041 / 4304, in the world by
              t=88 s, the opens jumping at 83.4 s; numbers under "Direct-memory churn" above). Open:
              Handed to `main` (the SDK tooling) when the title E track closed, 2026-12-07.
            - [x] the left stick on the ground moved nothing visible, also after 90 s in the world
                  (nav6: `stick L 128 0 3000` at t=181 s, status left=128,0 at 184.1 s; frames 6
                  and 7 the same view by eye, this session, navigation only; their signatures
                  differ, the sky animates); in the air it moved the player in nav5, no control in
                  nav6 (frame 9, air, not judged; the 50 s ground walk at t 203-253 s has no frame
                  and raised allocations to 405-954 / s, unexplained: movement or the right
                  stick's turns). Since 2026-12-04 `pad.c` `note()` logs `[pad] sticks L x,y R x,y
                  (record N) t=` at each change the title read (at most 256 lines; test_pad with
                  control PAD_CONTROL_MUTATION 5). run-20261204-nav7 (the same route, exit 0 by
                  `end`, dmesg empty, the refused / not-supported lines the same as nav6): on the
                  ground about 95 s in the world the title read L 128,0 from record 10218 (t=19844.84)
                  to 128,128 at record 10377 (3.0 s later); frames 6 and 7 the same view by eye
                  (navigation only). The air phase in the same run: `hold cross` 1.5 s raised the
                  view (frame 7 to 8), then L 128,0 read at record 10946 and L 255,128 at 11365, and
                  frames 8, 9 and 10 show the same view (clouds only; review, 2026-12-04): the stick
                  read moved nothing visible in the air either, so this run has no working control
                  (nav5's air movement not reproduced). So Ariel gives the title the stick values;
                  what the title does with them is not known (the stick's dead zone / range, record
                  timing, game state: not checked). Next: a control that moves the player on a read
                  stick, or the title's use of the value traced. The stick log step passed its review
                  (2nd round, 2026-12-04); open nits: the 256-line bound and its closing suffix not
                  tested, the first record's line outside the test's capture. The grass step sounds the title opened during the push
                  are not evidence of walking: it opened them before it too (mobs' steps).
                  run-20261204-nav8 (the same route, exit 0 by `end`, dmesg empty with its provenance
                  header, the refused / not-supported set the same as nav7), on the ground about
                  95 s in the world, one state, a frame before and one after or during each command:
                  the control works: `stick R 255 128 1500` read as R 255,128 at record 10180
                  (t=21101.67, back to 128 at 10266) and the view turned (frames 6 to 7, a different
                  scene by eye; frame 7 was taken just after the turn ended, right=128,128 in its
                  status, its note "1 s into the turn" is wrong: each frame lands about 1 s after
                  its command is sent; frames 7 and 8, both with no input, differ on the left, water
                  and lit grass in 8 only, unexplained, likely chunks or light; the review,
                  2026-12-04, PASS with these nits); then `stick L 128 0 3000` read as L 128,0 at record 10629 (to
                  128,128 at 10790, 3.0 s) and `stick L 0 128 3000` read as L 0,128 at 11184 (to
                  11344, 3.0 s): frames 8 and 9, and 10 and 11, the same view (the foreground
                  flowers in place, only the clouds drift; navigation only, by eye). So both sticks
                  reach the title through the same record and the title acts on R; the left stick
                  read does not move the player in this state. Not known: why (game state, e.g. the
                  movement waiting on something the world simulation lacks, or a record field the
                  movement path reads that the camera path does not); not checked. The air movement
                  of nav5 stays unreproduced (nav7's air phase moved nothing).
                  **Why, found 2026-12-04**: the controller information's dead zones. The
                  title's left stick goes through a per-axis dead zone, `(|v| >= dz ? (|v| - dz) * v /
                  |v| : 0) / (1 - dz)` (eboot.bin+0x9755560, zone from the info's byte 8), 0 / 0 for a
                  centred axis at Ariel's 0; the right stick's radial zone (+0x97555a0) guards it.
                  libScePad now reports the PS5's 13 / 13 (the SDK still reports 0). Runs nav9 to
                  nav11 (exit 0, dmesg empty, the same refused / not-supported set): the main menu
                  now opens on Play, not Settings (nav8's route `press up` was compensating the NaN
                  stick), the world list needs two downs, the left stick moves the menu focus
                  (nav9), and on the ground the left stick walks: nav11 frames 6 to 8 (forward,
                  records 7062-7262) and 9 to 10 (sideways, 7944-8107), a different place by eye.
                  The route is now: `press cross`, `press down`, `press down`, `press cross`
                  (private/work/titleE/nav11.sh + nav11-cmd.sh, driven by hand). Not rerun: the other
                  titles that read the controller information (the value a PS5 gives them). The
                  review, 2026-12-04, PASS; its should-fix done (the evidence level, 3, in
                  PS5-ALIGNMENT and the spec). Open nits: 13 rests on one third-party PS5
                  measurement (verify on a PS5 if ever possible); the indirect calls at
                  +0x9754c70 / +0x9754d05 tied to 0x9755560 / 0x97555a0 by signature, not by a vtable
                  read; the float constants (1/128, -1, 1) outside text.bin not read; nav11's walk
                  has no deployed commit and no `end -> ok end` line (`end` sent by hand, exit 0)
                  Closed 2026-12-07: the author walked far with a controller on main of the same day (a
                  scripted-stick question, if any, goes with `--pad-control` to `main`).
            - [x] `ariel frame`'s capture rotation (2026-12-04, review nits): no control for a rotation
                  that follows or deletes a link, the junction case tested only by hand (Windows refuses
                  the test's symlink), the rotation orders by folder mtime (a reused `--run` or a
                  repeated `ctl-<pid>` after a reboot counts as the newest)
                  Handed to `main` (the bench tooling) when the title E track closed, 2026-12-07.
                  Done on `main` 2026-12-07 (`tools/ariel_test.py`): the link case is a junction where
                  Windows refuses the symlink (a check that the case had a link), and a control that
                  follows a link and deletes its folder is seen; the mtime order kept on purpose (the
                  newest is the last written; the current run is never counted).
            - [x] `--pad-script` (the derived mode) and the route above saved as one, for repeat
                  measurement runs: built the 2026-12-04 commit (one parser with the channel, `wait` script only,
                  stop on a reply other than ok with the pad at rest, frames kept, `ariel frames`;
                  controls 7, 8 and 9), review PASS; run-20261204-script1 (title E headless 300 s, the title-e tree at the 2026-12-04 commit built and put on the board by drive-script.sh at 18:16-18:20, the deployed commit not printed in the log; the 24-line route script `private/work/titleE/route-world.pad` put as /tmp/route.pad): all 24 lines answered ok with no intervention, the four presses read once each (records 2800, 3117, 3393, 3672), `wait opens 7000` met 6.98 s after the last cross (the world loaded), the stick reads `L 128,0` (record 5439) and `L 0,128` (5762), `end -> ok end` at 113 s, exit 0, dmesg empty, the same refused / not-supported set as nav11 (the trophy2 statistics line only); six frames fetched by `ariel frames` (looked at for navigation only: the menu, the worlds list with the world focused, in the world, after the forward and the sideways stick).
                  Nits left: the run log does not print the deployed commit or the script's hash (the
                  copy to /tmp/route.pad not proven identical, the line count and numbers match); the
                  parser keeps at most 6 tokens (every command takes at most 5: not stated in the
                  spec); `ariel_test.py`'s "ArielOS build: out of tree" fails on the host since
                  the 2026-11-23 commit (not this step); a plain `--pad-control` board run after the parser's
                  refactor not made (test_pad covers the channel, the script run used the same
                  execute path)
        - [~] `test_videoout` on a virtual clock (2026-12-02, the author: "Prossiga com as
              recomendações"; libSceVideoOut claimed): its wall-clock bounds failed about one run
              in two on the dev PC (host scheduler stalls of 200-280 ms, a different timing check
              each run; `main`'s tree the same), so the logic moves to virtual time and real timing
              is judged on the board only. S1 done (seam, review PASS): `system/libs/clock_seam.h`,
              every time read, sleep, condvar wait / wake and thread start of `videoout.c` and
              `kernel_equeue.c` through it, production the same calls, the raw names poisoned.
              S2 built (2026-12-02, review PASS with two should-fixes, fixed: a baton, one registered
              thread at a time in a FIFO of wake events, so ties after a broadcast are ordered too;
              the stuck report names a mutex held across a park): `system/libs/vclock.c` (time
              moves only when the baton is free and nobody is ready; deadlock / stuck / runaway /
              unregistered / watched-mutex aborts; fork reset; rules in `tools/README.md`, "The
              virtual clock"), `system/test_vclock` (42 checks with controls; VCLOCK_MUTATION 1-5
              each fail their check), `clk_tsc` / `clk_thread_join` in the seam (videoout.c's rdtsc
              through it). S3 landed (review PASS, 2026-12-02): `system/test_videoout` on the virtual clock
              (every threshold unchanged; its waits, polls and the fake display's waits through the
              seam; the process time and counter at `CLK_VTSC_HZ`; `g_lock`, `g_held_mu`, `g_reg`
              and each queue's mutex watched by `ARIEL_VCLOCK`-only hooks; a 60 s `alarm` per child;
              the fake's page flip event at the next 60 Hz vblank, a zero-time event livelocking the
              loops bounded by time). 522 checks (517 + the stall proof's 5: a real 300 ms stall of
              the flip worker leaves the ebusy case's log byte-identical, the same stall through the
              seam changes it); 8 runs (5 plain, 3 under 16 busy loops) byte-identical after
              removing the `[call]` lines with a stack pointer and the frame dump's `mkdtemp` lines;
              `make check` runs it twice and diffs. About 66 s a run before, 1.1 s after. Next: S4
              the slack bounds made exact; S5 the prose mutations as builds in the check
              Handed to `main` (the test bench) when the title E track closed, 2026-12-07.
        - [x] The first launcher run with the screen (2026-11-30, AR-203 after 3.87 s: buffer 0
              "still on the screen or in a flip after 2 s"): `sdk/PROPOSAL-display-hotplug.md`
              amendment 1, M-A (approved 2026-11-30, `libSceVideoOut` claimed). Built 2026-11-30 on
              the CPU: the placed display's first flip a plane-only `NONBLOCK | PAGE_FLIP_EVENT`
              commit (once with `ALLOW_MODESET` on `EINVAL`), the screen's return bounded the same
              way, the flip worker's stages timed on the first flip and each return
              (`system/test_videoout`: away within the bound, buffer 0 released, the bound-off
              control; the SDK's real `ariel_display_flip()` with libdrm's commit wrapped).
              A wedged plane (an event never coming, or EBUSY on the return) recovers by one
              blocking modeset on a system thread apart (the author, 2026-11-30); nine reviews,
              the ninth PASS (test_videoout 493 checks). Open: the board (title E from the
              launcher; D and A as the regression); a stall outside the commit (hold or monitor
              look) is a step of its own once the board shows it; two low gaps of the ninth review
              (a pending return's event racing the look's own dispatch: an extra return counted;
              flip N+1 submitted during N's event wait, then a uevent: up to ~2 s, rare faults
              together)
              Board 2026-11-30 (launcher-20261130-ma1): the plane-only first commit accepted in
              0.2 ms, its event never came (AR-203 again): the implicit-sync cycle (every CS fences
              the VM's shared reservation as WRITE; the commit waited for a gated job of the title).
              Amendment 2, N-A (approved 2026-12-01, built, review PASS): a signalled IN_FENCE_FD
              on every commit of a title's buffer, the display buffers VRAM_CONTIGUOUS, the flip
              published before the worker's CPU sample (and the close waits for that sample).
              Open: the board (title E, then D and A); a CPU flip of a buffer whose GPU work the
              title did not wait for is no longer held by the kernel (the PS5's order, unproven on
              a title); the create ioctl may silently fall back to GTT for a contiguous request
              Closed 2026-12-07: title E runs from the launcher on the screen (the author, main
              of the same day, 89.7 s, exit 0 by Home, no AR-203). Titles D and A on the board and the GTT
              fallback of a contiguous create stay with `main`.
        - [x] First headless `--until-trap` run on the board (the author present): not done; the
              static list does not say which import is reached first
              Closed 2026-12-07: superseded by the headless runs below and the author's runs from
              the launcher.
        - [x] The first headless run stopped at `sceAgcGetRegisterDefaults2(12)`: version 12 is
              answered with the version 10 tables (the getters of the module in title D's dump send 12 to 10's case;
              title E's 128 / 28 keys are version 10's), the context-state list of 12 built (487
              pairs since 2026-12-22, the module's trinity rule for 12 applied, a no-op on the base
              console);
              `research/libSceAgc-spec/sources-and-init.md`, "Version 12". Review PASS with fixes
              (2026-11-29); next: the headless run. Open: version 10's list still
              not built (the same rule now applies)
        - [x] The board run that stopped at 9 frames (2026-11-30): title E waits with no timeout
              on its queue-0 graphics-core event after each DCB, which asks for no interrupt; the
              worker now raises it once per graphics buffer after its fence (an inference from title
              E, no source either way; `research/libSceAgcDriver-spec/end-of-submission.md`); a
              title release's pending context is kept; test_agc_submit and test_agc_driver "end of
              submission" + controls `AGC_EOS_MUTATION=1`, `=2`. Open: compute queues, an empty
              DCB, two pending interrupts on the console, title A not rerun; next: the board run
        - [ ] **Title E's newer version (SDK 12.00), first runs from the launcher (2026-12-24, image of the same day, the
              author)**: it loads the saved world and plays; opening its settings stopped it twice at
              `libSceNpAuth` `IDX0S5EsEh4` (AR-201). That NID is `sceNpAuthGetAuthorizedAppCode`, there since the
              older version under `libSceNpAuthAuthorizedApp`: bound under both library names now, the same
              function (signed out). Not yet run on the board. Four more imports have nothing behind them:
              `libSceHttp` `yuO2H2Uvnos`, `libSceHttp2` `-MU9L6S3Fj4` and `YfaXPnc8PJE`, `libSceVideoOut`
              `eb-gvTYQcoY`; none was reached
