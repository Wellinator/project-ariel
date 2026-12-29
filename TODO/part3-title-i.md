# TODO: Part III: title I, coverage and first steps

Part of the TODO index: [`TODO.md`](../TODO.md). Title I is a platform game built with SDK 1.00, the author's own
dump, added on 2026-12-23 for the ray tracing question (which game it is: `private/` only). Its track:
`docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks".

## What is known (2026-12-23)

- **First run** (the author, from the launcher, image of 2026-12-23): it loads, its entry runs, and it stops after 2 s,
  before the first frame, at libkernel `scePthreadAttrSetstack` (NID `Bvn74vj6oLo`; the name's SHA-1 gives the NID, with
  `scePthreadAttrInit` as the control). The POSIX `pthread_attr_setstack` exists in Ariel, the `sce` name does not.
- **Coverage** (`tools/coverage.py`): 160 functions in 21 libraries with nothing behind them; which of them the title
  calls is not known. libSceFont 52, libSceVoiceChat 19, libSceRudp 13, libSceAmpr 13, libSceJson2 12, libSceJobManager 7,
  libScePlayerInvitationDialog 6, libkernel 5, libSceFiber 5, libScePngDec 5, libSceJpegDec, libSceJpegEnc and
  libScePngEnc 4 each, libSceAudioIn, libSceAvPlayer and libSceFontFt 2 each, libSceAgc, libSceNetCtl,
  libSceNpSessionSignaling, libSceRemoteplay and libSceRtc 1 each.
- **Hardware ray tracing:** 54 aligned dwords in the executable have the form of `image_bvh_intersect_ray` or
  `image_bvh64_intersect_ray` (under one is expected by chance in its 73 MB; title G has none). Presence only: a
  disassembly of the programs that hold them, and whether they run in play, are open.

## Steps

- [x] The track opened, the first stop named (2026-12-23)
- [x] From title G's track (2026-12-23): the classes and `tools/shader_bvh_scan.py`; 160 functions left. Its libkernel
      code is not here (pre-clean-room, `TODO/part3-title-g-closed.md`)
- [x] libkernel `scePthreadRwlockattrInit` and `Destroy` (2026-12-28), by the clean-room method
      (`research/clean-room/title-i-rwlockattr.md`), 158 left; not run on the board yet in this form
- [x] libkernel `scePthreadAttrSetstack`, the first stop (2026-12-23; review PASS, `test_threads` 396 / 0);
      not run on the board yet
- [x] libkernel `sceKernelAprGetFileStat` (2026-12-23; second review PASS, `test_files` 678 / 0),
      and /app0's read-only mark, which stayed on a descriptor's number for whatever opened it next (every title)
- [x] libkernel `scePthreadCondSignalto` (`research/clean-room/title-i-libkernel.md` section 2) and a title's exception
      handler that ends its thread inside a wait: the 2026-12-23 commits (one wait mechanism, `process.h` "Waits"),
      the 2026-12-23 17:58 commit (a wake is not spent on a thread in its handler) and the 2026-12-23 18:26 commit (a semaphore's tokens stay in the count).
      Review PASS (the semaphore case, which main has too, in a review of its own)
- [ ] The waits outside that mechanism: `kernel_apr.c` (a handler may not end its thread there); audio_out2,
      system_audio, http2, net, avplayer, agc_submit and videoout are not analysed. A handler that ends its thread
      before its entry is called or after it returned is not handled either
- [ ] The mark's leftovers (the review, not blocking): a thread test that guards the clear before `close` in `do_close`;
      known limit: `F_DUP2FD` replaces the file before it copies the mark, so threads racing on one number can read
      the other file's mode, and two such calls at once could leave it wrong
- [x] Second board run (2026-12-23, headless, the 2026-12-23 commit by `ariel hot`, restored): past `scePthreadAttrSetstack`, the
      service thread made on the title's own 32 KiB stack; it stops after 1 s at libSceFiber `_sceFiberInitializeImpl`
      (NID `hVYD7Ou2pCQ`), called by the main thread; no new kernel message
- [x] libSceFiber (5 functions, class A), the second stop: the 2026-12-23 commit, run by the title on the board; the sampler's signals
      (2026-12-23) and the declared limits: review PASS
- [x] Third board run (2026-12-23, headless, the 2026-12-23 17:16 commit by `ariel hot` on image of 2026-12-23 17:03, restored): past libSceFiber; it
      stops after 2 s at `sceAudioOut2ContextCreate`, 18 ports and 256 object ports, above the 128 that Ariel has a
      source for; no new kernel message
- [x] libSceAudioOut2: 256 object ports, the third stop (2026-12-23, passed by the title on the board; review PASS).
      Not carried out: an object port's position (attribute 3), so it plays at the centre
- [x] Fourth board run (2026-12-23, headless, restored): past the audio, VideoOut open, 2 GiB mapped for the
      GPU; it stops after 4 s at `sceAgcGetRegisterDefaults2(7)`; no new kernel message
- [x] libSceAgc register defaults version 7, the fourth stop (2026-12-23; `test_agc` 194 / 0): the keys are the title's own
      look-ups; that the values equal the other versions' is Ariel's assumption. Review PASS; no GPU work has used them
- [x] Fifth board run (2026-12-23, headless, draws replaced by NOPs, restored): shaders created, two display
      buffers registered; it stops at `sceAgcFuseShaderHalves` before any GPU submission; no new kernel message
- [ ] libSceAgc `sceAgcFuseShaderHalves` (2026-12-23) and the occlusion event PIXEL_PIPE_STAT_DUMP with its control word in
      every title's preamble (2026-12-23): `research/libSceAgc-spec/fusion-and-pixel-pipe-stat.md`. Review PASS.
      The event is measured on the board (2026-12-24, 12 of 12 cases: without the control word the dumps write
      nothing). Open: a title that already works run with it before the preamble's control word lands on main; a log line when a render backend is off (title I's query would never be ready)
- [x] The switch for a first run in which no draw or dispatch of the title executes: `ARIEL_AGC_NOP_WORK=1`
      (2026-12-23 and its corrections; third review PASS for one diagnostic run; `docs/WORKFLOW/development-aids.md`)
- [x] Sixth board run (2026-12-24, headless, `ARIEL_AGC_NOP_WORK=1`, restored), after the 12 cases of
      `graphics-pixelpipe` (all passed): eight shader fusions pass; it stops after 4 s in the title's own assert, before
      any GPU submission: 6544 MB of direct memory refused, 6364 MiB free of 13312; no new kernel message
- [x] The title's own heap was made twice (1366 MiB lost, the cause of the sixth stop): the second copy of its `libc.prx`,
      which stands in for libSceLibcInternal (`docs/DECISIONS.md` 2026-11-07), calls the title's malloc initialiser again and
      maps the new heap over the first. Fixed on 2026-12-24 (the copy sees none of the title's heap settings; review PASS;
      `research/libkernel-spec/libc-heap-params.md`). Proved by the seventh run
- [ ] A run of title A past its loading, into its network and save features, before the heap fix above lands on main (memory made by
      one copy and freed by the other cannot be excluded by reading)
- [x] Seventh board run (2026-12-24, headless, that day's merge of main on that day's image, `ARIEL_AGC_NOP_WORK=1`, restored): one heap, the
      6544 MB of textures accepted, the draw threads made; it stops after 2 s at libSceNetCtl `sceNetCtlInit` (NID
      `gky0+oaNM4k`), before any GPU submission; no new kernel message
- [x] libSceNetCtl `sceNetCtlInit`, the seventh stop, with the next two on the start-up path: libSceRudp's start and six
      libSceJson2 functions (2026-12-24, review PASS); passed on the board by the eighth run
- [x] Eighth board run (2026-12-26, headless, the font build of that day on image 0.1.0, `ARIEL_AGC_NOP_WORK=1`, the font files in
      the board's RAM, restored): past libSceNetCtl, libSceRudp, libSceJson2 and libSceFont's start; one system set and one font of
      the title's own opened; it stops after 3 s at `sceFontOpenFontSet` of 0x1a0835d7, a `JG2` set (Asian, JP04UH, bold), before any
      GPU submission; no new kernel message
- [x] The `JG2` sets, the eighth stop (2026-12-26): all 32 open with Noto, `NotoSansCJK-Light.ttc` added (57.7 MB of CJK files in all, main's part in
      `os/`); the title's settings file names seven sets and only neutral effects. Passed on the board by the ninth run; the review open
- [x] libSceJobManager, seven functions (2026-12-26, review PASS): title I does not call it by default, nor in the ninth run
  - [ ] Its test misses a lost wake-up, a missing join at shutdown and a removed wait gate
- [x] Ninth board run (2026-12-26, headless, on image 0.1.0, `ARIEL_AGC_NOP_WORK=1`, restored): every start-up font opened, the first
      text drawn, the first frame's command buffers in recording; it stops after 4 s at `sceAgcCreatePrimState` with primitive
      type 17 (rectangle list), on two threads, before any GPU submission; no new kernel message
- [x] libSceAgc `sceAgcCreatePrimState` for a rectangle list, the ninth stop (2026-12-26, review PASS): output 3 with
      PRIMGEN_EN, as RADV; what the console's library writes is not known (`docs/PS5-ALIGNMENT.md`)
- [x] Tenth board run (2026-12-26, headless, on image 0.1.0, `ARIEL_AGC_NOP_WORK=1`, restored): past the rectangle list, the
      first command buffers submitted to the GPU (four graphics, one compute) and all finished; it stops after 1 s at the fifth
      graphics buffer: more than 16 flips, rendering waits and interrupt releases between two waits on the CPU; no new kernel message
- [x] libSceAgcDriver: a buffer with more than 16 such cuts in one part, the tenth stop (2026-12-26, review PASS at the fourth):
      any number now; past the kernel's IB limit a graphics part calls its runs from one IB, a compute part goes on in a
      further job. `system-cuts`, 7 of 7 on the board (`research/libSceAgcDriver-spec/submit-dcb.md`)
- [x] Eleventh board run (2026-12-26, headless, on image 0.1.0, `ARIEL_AGC_NOP_WORK=1`, restored): frames in sequence, 1531 graphics and
      383 compute buffers all finished; it stops while it loads characters and animations, at libSceJson2 `Value::toString`
      (NID `Ncel8t2Rrpc`); no new kernel message
- [x] libSceJson2: `Value::toString` for strings and the Array iterators, the eleventh stop (2026-12-26, review PASS); passed on
      the board by the twelfth run. `toString` of any other type stops by name: no source gives its text
- [x] Twelfth board run (2026-12-26, headless, `ARIEL_AGC_NOP_WORK=1`, restored): the level's data loading; it ends after 8 s in the
      title's own assert: every file named by an APR id stays open in Ariel, and the host's 1024 descriptors ran out
- [x] libkernel APR: an id holds no descriptor, the twelfth stop (2026-12-26): passed on the board by the fourteenth run;
      review PASS at the 2026-12-26 commit (low: the replaced-after-eviction check covers `/app0` only)
- [x] Thirteenth board run (2026-12-26, headless, the first with the title's draws and dispatches executed, restored): three graphics
      and two compute buffers finished on the GPU, no kernel message; the fourth graphics buffer, past the one-job limit, stops
      by name at `LOAD_SH_REG_INDEX` in a called IB (not measured there). No flip yet
- [x] A board test of the title's packets inside a called IB, then the allow-list (`agc_submit.c` `shown_in_called_ib`):
      fifteen runs of twelve cases on 2026-12-26, all passed; the packets, register pairs, a rendering wait's gate, the
      occlusion dump and the colour cache flush are let in by form (2026-12-26); review PASS. A flip with a DCC pass still stops
- [x] Fourteenth board run (2026-12-26, headless, `ARIEL_AGC_NOP_WORK=1`, restored): 27 s, about 3000 files read, 5072 graphics
      buffers finished; it stops at libSceAvPlayer `sceAvPlayerInit` (NID `aS66RI0gGgo`), a video; no new kernel message
- [x] libSceAvPlayer: `sceAvPlayerInit` and `sceAvPlayerSetTrickSpeed`, the fourteenth stop (2026-12-26): a
      4K video played whole on the board, 510 frames; review PASS; a speed other than 100 stops by name
- [x] **The first drawn frames** (2026-12-26, runs 15 and 16 at the 2026-12-26 commit, headless, real draws, restored): 60 s with no
      trap, 12819 graphics buffers, 3203 flips, GPU 5.8 ms a frame, no new kernel message; eight of ten dumped frames
      hold a varied picture (statistics only, nobody has looked at them yet)
- [x] libSceAudioIn `sceAudioInHqOpen` (NID `nya-R5gDYhM`), the sixteenth run's stop, on the title's microphone thread
      (2026-12-26): timed silence, only the title's arguments; review PASS; passed on the board in run 17
- [x] libSceAudioIn `sceAudioInIsPadEmbeddedMic` (NID `X+4jdIS75P0`), called in levels with a microphone object
      (2026-12-27): 0 for an open port, the handle rule for any other. Decided by the author: the pad's microphone is
      reported as off / not available; the 0 is inferred from the name, not observed on a console. Implemented, not run
      on the board. A pad's real microphone comes with another pad, in a track of its own
- [x] Seventeenth board run (2026-12-26, headless, real draws, no pad, restored): 240 s with no trap, 48987
      graphics buffers, 12245 flips, about 50 a second, GPU 13.6 ms a frame on average, no new kernel message; eleven of
      its fourteen dumped frames, 64 to 235 s, hold one lit scene (statistics only)
- [x] Eighteenth board run (2026-12-26, headless, real draws, restored): 240 s with no trap, 11978 flips, no new
      kernel message; in the lit scene GPU 17.2 ms a frame (p50), over the 16.7 ms of 60 Hz: about 48 flips a second
- [x] The author's test on the screen, with a pad, from the launcher (2026-12-27, commit of 2026-12-26, 36 CUs, 1500 MHz): 479 s, 26539
      flips, no stop, no GPU error in the kernel log. The author: almost perfect, no graphical glitch; 60 fps most of
      the time, down to about 40 in open areas; the 30 cap slows the game down
- [x] What holds the frame rate in the open areas (2026-12-27): the GPU's time, 17.3 ms (p50) and 21.6 (p99) of the last 960 flips
      against 16.7. Measured on the title's still scene, headless, GPU ms a frame (p50) by clock: 16.8 at 1000 MHz, 12.3 at
      1500 (twice), 10.1 at 2000: about 3.2 ms do not follow the clock. The marks' cache flush: no difference (buffer 4:
      11.36 and 11.39 ms with, 11.51 and 11.27 without). The wait for the compute queue: 0.6 ms a frame, the same with the write-back
      period at 0.2 ms as at 1 ms. Not measured: both of these in the open areas themselves
- [x] The open areas at 2000 MHz, by the author (2026-12-27, 36 CUs, 453 s): 50 fps and more; under 58 fps 24 % of the time (32 % at
      1500 MHz), under 50 fps 1 % (15 %)
- [x] Where the title's 4K comes from (2026-12-27): it draws the scene at 3840x2160. Its 72 scene files asking for 1920x1080 (copies in RAM,
      headless, 1500 MHz) changed nothing: the same targets, 12.25 ms a frame against 12.3. By a static reading, not run: the size
      is a constant of its start-up code; its variable resolution belongs to a headset mode; no answer of Ariel's libraries holds it at 4K
- [x] A lower render resolution tried once, headless (2026-12-27, approved by the author; seven bytes of the title's code changed in a copy in the
      board's RAM, the disk untouched; not the PS5's behaviour): the scene's targets at 1920x1080, the display buffers still 3840x2160;
      84 s at 1500 MHz, 36 CUs, no trap, no new kernel message; GPU 4.16 ms a frame (p50) and 5.76 (p99) against 12.25 and 13.58
      in the same still scene. Two earlier tries stopped in the title's own code, at places that expect the 4K pipeline
- [x] The same by the author on the screen (2026-12-27, 1500 MHz, 302 s): "praticamente perfeita"; under 58 fps 6.8 % of the samples
      (32.2 % at 4K), under 50 fps 0.4 % (15.0 %), not the same route; no stop, closed well; the board's title files restored
- [ ] Speed options in titles, off by default (`sdk/PROPOSAL-title-speed-options.md`, approved 2026-12-27):
  - [x] 1. title I by code changes alone (2026-12-27, headless, 1500 MHz): GPU 12.21 ms a frame at 4K, 6.29 at 1440p, 4.16 at 1080p
  - [x] The author plays at 1440p (2026-12-27, 1500 MHz, 36 CUs, 559 s): "a perfeição entre FPS e qualidade"; no stop; under 58 fps 13.5 %
    of the samples, under 50 fps 0.6 %. What is left: one level load (181 to 196 s, 566 files opened, mean 51.8 fps; the 1080p play
    has the same dip in a load) and open areas with no file opened (267 to 290 s, mean 54.7 fps). Not measured: whether the GPU
    holds those, as the run's summary was lost
  - [x] The author plays at 1440p and 2000 MHz (2026-12-27, 36 CUs, 262 s, closed well): under 58 fps 5.0 % of the samples, under 50 fps
    0.3 %; almost all of them (35 of 37) in one level load of 12 s (437 files opened, mean 55 fps), none in a longer open stretch;
    the last 960 frames GPU 12.1 ms (p50), 13.6 (p99). Not the same route as before
  - [ ] What holds the frame rate while a level loads (the three plays below 4K have it): the CPU, the disk or the GPU, not measured
  - [x] 2. the file's reader, the checker `tools/title_options.py` and title I's file (2026-12-27): 286 files read the same by both,
    13 controls; the file gives the two executables tested on the board; review PASS, its four remarks go into step 3
  - [x] 3b. the versions a patch covers (`game`: lists, ranges, `x`) and several executables in one entry (approved 2026-12-27)
  - [ ] Later: finding the place by a digest of the code around it, with two versions of one title to test; the UI marks it "Not tested on
    this version"
  - [x] 3. the loader: the hash and the writes, no fixed number of patches (2026-12-27): title I's memory differs in 22 bytes at 1440p, 11 at
    1080p, 0 at the default; 5000 patches load in 0.4 s on the PC; review PASS. On the board
    (2026-12-27, headless, 1500 MHz, 84 s): `render-size=1440p` applied from the file, GPU 6.33 ms a frame (p50), targets at 2560x1440,
    the hash of 73 MB in 50 ms, no trap
  - [x] The image and `ariel hot` carry `system/title-options/` beside `ariel-run` (2026-12-28; `ariel-run.mk`,
    `check-image.py`; its board check: `TODO/part1-phase6-image.md`)
  - [x] 4. the stored choice and the launcher's argument (2026-12-27, review PASS); used from the launcher on the board 2026-12-28
  - [ ] 4b. what the last start did with each option reaches the launcher, and an updated title told from a new option file (2026-12-27,
    review PASS); on the board 2026-12-28 the answer "applied" arrived; a refusal and an updated title: open
  - [x] 5. the contract for the UI track (`sdk/CONTRACT-title-options-ui.md`, 2026-12-27; its functions are step 4)
  - [x] The rows on the title's page and in the Home menu, on `main` since 2026-12-28: the UI track (look approved by the author 2026-12-27; connected on `ui`,
    used on the board 2026-12-28: the title page could not keep the last value, fixed in `ui` of the same day, installed the same day)
  - [x] 720p for title I, and the first files of titles D and F, only with the values the author played (2026-12-28, 1500 MHz, 36 CUs);
    title D's play ended after 927 s at the known audio stop (a panner job, title D's track). The feature approved by the author, 2026-12-28
  - [ ] test_ksync on an overloaded PC (22 busy threads on 8 CPUs, 2026-12-28): "given: semaphore, its place" fails about 1 run in 3. The
    test gives the next token 30 ms after the handler goes on; the first thread is not back in the queue yet and the last one has
    the token (49 of 49 failures), so none is lost. The test should wait for the first to be back. Once in the full check
    test_agc_submit's control 28 gave 9 bad lines for 6; not seen again in 69 runs, cause not known
  - [ ] Titles D and F: the size drawn and the GPU's time against Original, the same scene; then the values not played yet
  - [x] 6. title I's file on the board with the final runtime (2026-12-27, headless, 84 s, 1500 MHz, 1000 mV, 36 CUs, still
    scene): both sizes applied (15 writes), rc 0, no trap, no new kernel message. GPU p50 / p99: 1440p 6.33 / 7.68 ms, 1080p
    4.13 / 5.36 ms. The last 960 flips averaged 56.5 and 56.3 fps with the longest frames at 100 and 83 ms: not the GPU's time; cause
    not measured. The code of 3b and 4b ran only through the command line: no launcher was in these runs
  - [ ] A check for a value changed between the start and its answer (`last_value`; the code is right, a mutant survives)
  - [ ] 7. the deviation's row, the log, error reports
  - [ ] 8. a second title with a new file and nothing else; 9. `live` options
- [ ] "Close title" ends in SIGKILL, 2.0 s after SIGTERM, in two of the author's four plays (2026-12-27: 2000 MHz at 4K, 1500 MHz at 1440p);
      the run's summary is lost. Cause, shown in run 18's log and inferred for these two: the end of a run closes the queues
      and waits up to 3 s for a compute buffer whose label only a graphics buffer it now refuses would write. Fixed (2026-12-27): the wait ends when no GPU
      work left can release what is held, 5 ms in the test of this shape; 1026 checks, 7 controls, review PASS
  - [x] On the board (2026-12-27, headless, SIGTERM as the menu sends it, 13 s into the title): 15 of 15 ended by themselves in
    0.04 to 0.24 s, two of them in the held case (the `[settle] held buffer(s)` line); no new kernel message
  - [ ] The same from the launcher's menu, by the author
  - [ ] A job that never ends on the GPU, or write-backs refused, still takes longer than the launcher's 2 s
- [ ] libSceFont and libSceFontFt, 54 functions (`sdk/PROPOSAL-font.md`, approved 2026-12-24), six steps:
  - [x] 1. start-up (6): `test_font` 46 / 0 (`research/libSceFont-spec.md`; 2026-12-24, review PASS); passed on the board by the eighth run
  - [x] 2. opening the sets (9), with FreeType 2.15.0 and 14 Noto files: `test_font_open` 292 / 0, 4 controls (2026-12-24, review PASS); not run on the board.
    Main's part, in `os/`: built 2026-12-28 (`sdk/PROPOSAL-font.md`, Amendment 1): both About entries, the 12 small files in the image, the CJK
    files on the boot partition, brought by the `.efi` (Amendment 2). Checked in QEMU; left: its review, and a title opening a CJK set on the board
  - [x] 3. metrics (9): `test_font_metrics` 144 / 0, 6 controls (2026-12-24, review PASS); not run on the board
  - [x] 4. drawing (5): `test_font_draw` 120 / 0, 6 controls, review PASS; the first text's picture
    (`make -C system font-picture`) approved by the author on 2026-12-26; not run on the board
  - [ ] 5 and 6. text and writing (25), after the title's first screens
  - [ ] Values that stop by name: a slant other than 0, a weight other than 1.0 x 1.0 in mode 0, a scale of 0. No source gives their meaning
  - [ ] One text component of the scenes enters the traps of steps 5 and 6, first `sceFontTextSourceInit`; whether the first screen has one
    is not known (`research/libSceFont-spec.md`, "Title I up to its first screen")
- [ ] One mspace id mask per copy of `libc.prx` (the same document, "Shared diagnostics"; only error reports are affected)
- [x] Does title I use the PS5's fixed flat apertures, which hang title F's traversal? No (2026-12-23, title F's track,
      offline): 0 of the 2368 unique programs in the executable has a flat access; the 18 with BVH instructions (3 each)
      have no LDS, flat or scratch access either, so their stack seems to stay in VGPRs (an inference). Control: title
      F's traversal shader is flagged. Programs in the asset files were not scanned
- [x] Every pixel shader of the executable checked offline for a path with no export (2026-12-26, `tools/shader_export_scan.py`, review
      PASS): 1773 unique programs, 1772 clean, 1 with a jump table read by hand and clean. The title's data files were not scanned
- [x] The board test of an empty `exp mrtN off done vm` from a wave with no live lane, which ends 1059 of those programs
      (2026-12-26, `graphics-nolane`, review PASS): 23 cases run, all passed (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`)
- [ ] Proposal: a submit check that stops a pixel shader with a path to `s_endpgm` and no export by name, for every
      title (its cost per new shader measured)
- [ ] The programs that hold the ray tracing instructions: which they are, their node format and descriptor (T#) as the
      executable builds them, against Mesa's gfx10.3 BVH encoding
- [ ] The classes of the libraries without one (libSceVoiceChat, libSceRudp, libSceJobManager, libSceRemoteplay, the PNG
      and JPEG encoders), in `docs/DECISIONS.md` and `tools/coverage.py`
- [ ] The libraries in the order the runs show them
- [ ] Ray tracing on the board: the first BVH dispatch alone, with its fence and the kernel log read (title F's stall
      with ray tracing on was the flat apertures, closed 2026-12-24 with kernel patch 0007,
      `TODO/part3-title-f.md`; the scan found no flat store into them in this title's programs)
