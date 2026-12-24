# TODO: Part III: queue, history, III.1-III.5, Optional

Part of the TODO index: [`TODO.md`](../TODO.md). Part III, the remaining queue (batches by library, smoke sessions), the done course history, III.1 to III.5, and the Optional section.

  - [ ] Batches by library, most-used first: spec, test with control, headless run of every title, commit;
        target 0 unsupplied A and B functions for the three titles
    - [x] Batch 1a, libSceAgc for title B (`research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md`, "Batch 1a"): 35 of 37 written, most
          against a console's words (prosper `agcbuild` rows); B's libSceAgc unbound 37 -> 2. Left: the shader
          fusion pair (`sceAgcFuseShaderHalves_0200`, `sceAgcGetFusedShaderSize_0080`, AnyPS5's reconstruction
          only). The submission does not take the new opcodes yet (it stops naming one)
    - [x] Batch 2a + 2b, libkernel + the POSIX thread names + AIO (`research/libkernel-spec/batch2.md`): 36 libkernel
          functions + `__progname`, 13 thread rows; `system/test_kbatch2` 54 + control. Unbound after it, by
          coverage: A 341, B 53, C 393 (492 in all, from 575); test_files 18 AIO checks. The POSIX
          sockets + `fcntl`: batch 2c below. Board `20261109-154555-system`: run-a 45 s with no
          trap (its start-up count 291 + 2 -> 248 + 1), run-b unchanged at `sceNgs2SystemQueryBufferSize`;
          title C headless since `20261109-170530-system` (`run-c`)
  - [ ] A smoke session per title (about 30 min, `tests/plans/shell-kms.tests` `launcher-play`): new game, save and
        load, options, a video, two or three areas
- [x] Course and steps 1 to 5 (2026-11-07 to 2026-11-08): Ariel's own loader (no relinker), one
      address for the CPU and the GPU, the title's TLS, `ariel-run` loading, `--until-trap` and the
      libraries in call order, the graphics libraries up to title A's first frame on the real
      display (`tests/loader/README.md`; full record: `docs/HISTORY/part3-steps-1-5.md`, "Part III, course and steps 1
      to 5"). Open items carried from them:
  - [ ] libScePad's open points at A's call sites (`research/libScePad-spec.md`, end): a second open, a
        disconnected pad's record, touch pad 0 x 0 (the record's size is settled: 28 bytes)
  - [ ] A real mouse on evdev (an SDK input proposal first) when a title needs one
  - [ ] `PSN.prx`'s 12 more libSceNpManager functions (state callbacks) when the module loads
  - [ ] `stat("/")` answers ENOENT; the PS5's answer for the root is open (AnyPS5's succeeds)
  - [ ] The scanout of the title's tiled DCC buffers (pixel format 0x8000000022000000, DCC control 0x48): a board
        test of what the display engine takes (AMD modifier with DCC), then the KMS path of VideoOut (author's window)
  - [x] The open register-default values (public CB_DCC_CONTROL / DB_EQAA, version 13's internal
        RSRC4_GS / _HS): closed 2026-12-22, every value has a source or a reason
        (`research/clean-room/agc-defaults.md`)
  - [ ] Module images GPU-visible on `sceKernelMprotect` with GPU bits (option 5A; today "0 mapping records")
  - [ ] Raised-exception deferral in pthread_sync.c and the other libraries' locked sections
        (exceptions.md, "Open"); deferred so far: kernel_sync.c, kernel_equeue.c, kernel_apr.c,
        agc_shader.c and, since 2026-12-02, kernel_direct.c's memory lock (test_kmem 13d); fault
        delivery (4, 8, 10, 11) to the title's handler
  - [ ] Writable mount `/savedata<N>` with libSceSaveData (Mount3 / Umount2, when a title calls them); `getdents` supplied 2026-11-08
  - [ ] The system settings a title reads (language, date and time formats) from the launcher's Settings
  - [ ] Shader code visible to the GPU where the title put it (option 5A; also module images)
  - [ ] Oracle rows to confirm two level-2 readings of `sceAgcDcbAcquireMem`: cbDbOp bits 7, 8, 11, 12 and
        size `~0` (prosper, when a console run is available)
  - [ ] Where `sceAgcDcbResetQueue`'s op and state go in its tag (one console row; level 3)
  - [ ] The submission's BO list for flexible userptr ranges (the walk stops on one now; title A's
        first buffer has none)
  - [ ] Whether the compute half of the system's preamble is needed (added before the GDS cause was
        found; not isolated). Whether the title's register state is expected to carry from one
        buffer to the next (each buffer starts from the preamble now; not measured on a console)
  - [ ] Title A played on the screen (`tests/plans/system-kms.tests` `run-a-play`, no time limit, the
        author at the controller; the `[pad]` lines show the input the title read): its next trap.
        `20261108-134428-system-kms`: splashes, ~1650 asset bundles opened behind a black screen,
        the pad read (cross, circle, triangle, square, d-pad, options), then
        `sceSaveDataMount3`: mounted save data supplied (`research/libSceSaveData-spec.md`).
        `20261108-135927-system-kms`: four RDONLY mounts of `savedata1..4` (NOT_FOUND, a new player),
        then `sceKernelConvertLocaltimeToUtc` (supplied with its pair, `kernel_tz.c`). The play plan
        now has no time limit, ends on PS held 2 s, and shows a status line every 10 s (`--log`).
        `20261108-141512-system-kms`: flips stop at ~135 s for ~50 s (the title forces suspend
        points), then `sceKernelMunmap` (supplied). A stall now lists each busy thread with its CPU
        share and code position (SIGPROF sample, frame chain, title addresses on the stack); the
        19 s start was partly Ariel's import lookup (now a sorted NID index), the rest the title's
        own C# start (Il2cppUserAssemblies.prx, one core at 99 %).
        `20261108-143635-system-kms` (the author: "y"): **the title's menu on the screen**. The
        ~50 s stall (135-185 s): the main thread at 94-99 % in the title's own code (eboot.bin and
        Il2cppUserAssemblies.prx, a scene load) and the "FMOD mixer thread" at 95-98 % in eboot.bin
        (`+0x1030cb7`, `+0x1b9c8cd`, `+0x1b84a77`: to look at, a mixer should not spin; AudioOut2 /
        Ajm answer at once). The menu then runs at about 17-19 flips per second (60 in the intro).
        Cross pressed: `SaveData.prx+0x2c75` calls NID `85zul--eGXs`, `sceSaveDataSetParam` by
        Kyty `LibSaveData.cpp:322`. Supplied with the plugin's group (parameters, icon, mount
        info, search, delete, commit, terminate; `test_savedata` 103; run-a headless
        `20261108-150849-system`); the 29 SaveData names in `nid_names.tsv`. Left to trap: Backup,
        TransferringMountPs4 (both supplied in lot 8, 2026-11-10), libSceSaveDataDialog (10).
        `20261108-164741-system-kms` (`--fps`): past the menu and the save, through the first
        level's load, to `sceAvPlayerSetLogCallback` (libSceAvPlayer, `eboot.bin+0x15c8cbb`). The
        author saw the menu at 19 fps, loads with no frame for 30-50 s, stuttering audio: all
        direct memory is VRAM, which the CPU reads at 107 MB/s against 13,607 for GTT
        (`bench-cpumem`, `20261108-165953-system`). `sdk/PROPOSAL-direct-memory-placement.md` A
        approved and implemented (GTT first, display pieces moved to VRAM; `test_direct` 49;
        headless run-a's first frame at once, `20261108-171238-system`).
        `20261108-171620-system-kms` (the author: "praticamente cravado em 60 FPS"): the menu at
        601 flips per 10 s, past an instruction screen into the first level's load, to
        `sceAvPlayerSetLogCallback`. `sdk/PROPOSAL-avplayer.md` (A: the player with the board's
        FFmpeg, software decode) approved and implemented: `system/libs/avplayer.c`, the 20 calls,
        `test_avplayer` 40 checks, run-a headless with FFmpeg linked (`20261108-173708-system`).
        `20261108-174220-system-kms`: the title made its player (6 buffers, its own file callbacks)
        and read the video through `sceKernelPread` (supplied, `test_files`; run-a headless
        `20261108-174647-system`).
        `20261108-175405-system-kms` (the author: "o vídeo reproduziu como esperado"): the intro
        video (1920x1080 30 fps with stereo AAC, 79.6 s) played at 60 flips
        per second; seconds before the first gameplay the title opened an AudioOut2 port of type 6,
        the controller's vibration: accepted (dropped until the pad has a haptics output; type 3,
        the pad's speaker, in the main mix), `test_audio_out2` 71. `20261108-174908-system-kms`
        stopped at once with the shared monitor on the PC's input: VideoOut now reports the
        system's 1920x1080 SDR output and runs headless when no monitor has a mode (the author: "o
        programa deve rodar mesmo sem o monitor conectado"; `test_videoout` 104). run-a headless
        `20261108-180136-system`.
        `20261108-180445-system-kms` (the author: "Chegamos in game!!!"): **title A's first
        gameplay on the screen**, the player moving it (pad bits 0xff00); after a few inputs
        `Il2cppUserAssemblies.prx+0x24a67e` calls libScePosix `write` (`FN4gaPmuFV8`, resolved with
        ps5scan names over AnyPS5's libkernel): the POSIX face of `sceKernelWrite`, supplied
        (`test_files` 133; run-a headless `20261108-181115-system`). Next: run-a-play by the author.
        `20261108-212001-system-kms`: about 15 minutes of play, then a trap at `sceKernelUuidCreate`
        on a checkpoint (supplied, `kernel_process.c`). **`20261109-123313-phase7-kms`** (from the
        launcher): past that checkpoint with no trap in 372 s; the title wrote its save
        (`savedata1` created, mode 0x21, `setParam` "Slot #1") and its checkpoints (`restorePoints1`),
        and after Home and a new start the menu showed the save (the author)
  - [ ] libScePosix imports of title A's Il2cppUserAssemblies.prx not supplied yet (ps5scan
        names): files `unlink`, `rename`, `rmdir`, `fsync`, `ftruncate`, `chmod`, `fchmod`,
        `utimes`, `futimes`; `getpid`; sockets (`socket`, `bind`, `listen`, `accept`, `connect`,
        `send`, `sendmsg`, `recvfrom`, `recvmsg`, `shutdown`, `get/setsockopt`, `getsockname`,
        `getpeername`, `inet_pton`). Each when the title reaches it
  - [ ] DualSense haptics and speaker: AudioOut2 port types 6 and 3 to the pad's USB audio
        interface (dropped / in the main mix today)
  - [x] Interpolant mapping open points, settled 2026-12-22 (`research/clean-room/agc-shader-facts.md` F18, F19):
        DEFAULT_VAL is the low default except for a high-only input; the offsets are the registers'
  - [ ] libSceNpTrophy2 second stage, the rest: the game / group queries and the icons over the
        package (read now for `GetTrophyInfo`); a local trophy store; UDS trophy events
        (`_UnlockTrophy`, `_UpdateTrophyProgress`) and `uds00.ucp`'s statistics into it.
        **Store done 2026-11-13** (session 86): `_UnlockTrophy` unlocks, the platinum follows,
        `<root>/user/trophy2/nobackup/<title id>/<user>_<label>.txt`, `GetTrophyInfo` reads it
        (`research/libSceNpTrophy2-spec.md`, "The trophy store"; board: not yet seen)
    - [x] The statistics (AnyPS5 `TitleTrophies.cpp` `ApplyStatRules`, `ReachedTrophies`,
          `TrophyPackage.cpp` `readStat` / `readRule`). **Done 2026-11-13** (session 88):
          `uds/udsNN.ucp` read with the package, every posted event but `_UnlockTrophy`
          flattened by np_uds.c into the rules, `latest` / `max` statistics in
          `<user>_<label>.stats.txt`, trophies unlocking at their target, `GetTrophyInfo`
          progress from the statistic; a text filter for title A's `$.statName` rules
          (Ariel's reading, `research/libSceNpTrophy2-spec.md`, "Statistics"; board: not yet seen)
    - [x] The game and group queries (AnyPS5 `GameInfo.cpp`, `GroupInfo.cpp`, `CountTrophies`,
          `Percentage`). **Done 2026-11-13** (session 89): `GetGameInfo` / `GetGroupInfo` over the
          package's groups (`groupMetadata` names) and the store, the progress in percent
          (gold 6, silver 2, bronze 1, the platinum out) (`research/libSceNpTrophy2-spec.md`,
          "The game and group queries"; board: not yet seen). The text filter of the statistics
          confirmed by the author the same day
    - [ ] The icons: `GetGameIcon`, `GetGroupIcon`, `GetTrophyIcon` (the package's PNGs)
    - [ ] **Showing trophies, after 0.1.0** (the author, 2026-12-22; a proposal first). Today no program
          of `shell/` reads the records. (1) The UI track: a notice over the title when a trophy unlocks
          (main gives the event: name, grade, icon), under the HUD's rule (it never costs the title).
          (2) The UI track: a trophies screen in the launcher (list, progress, hidden ones, icons) over
          the record of `research/clean-room/np.md` 3.1. First: an unlock seen on the board
    - [x] The old records are not migrated (the author, 2026-12-22, `docs/DECISIONS.md`): the clean-room
          code keeps one JSON file per user and label and starts from zero
    - [ ] Statistics of other aggregations (`count`, `collection`, `eachLatest`) and enum types:
          no source for their semantics; skipped with a load line (`docs/PS5-ALIGNMENT.md`).
          The title's unlock callback stays uncalled (no source for its signature)
  - [ ] **APR record sizes as the console's** (left by clean-room lot 5, decision A5 of
        `research/clean-room/lot5-ampr.md`, 2026-12-22; on the branch `cr-lot5` until it lands):
        `ReadFile` takes 32 bytes in Ariel; the stand-in module of title D's dump and a second emulator say 20, or 24 from an offset of 2^32.
        `WriteKernelEventQueue` takes 24; the stand-in says 20. `ReadFile`'s measure takes four arguments
        there, none in Ariel. A title that sizes its buffer for the console would stop by name on "does
        not fit", where the stand-in answers EBUSY. Also open: that `NopWithData`'s measure counts the
        head and its recording does not rests on the stand-in alone
  - [ ] **The ucontext layout** (left by clean-room lot 5, decision L4 of `research/clean-room/lot5.md`,
        2026-12-22; on the branch `cr-lot5` until it lands): one step for
        `getcontext`, `setcontext` and `makecontext` together. Ariel's is FreeBSD's (registers at 0x10, `mc_len` 0x320). Two homebrew ports on firmware 9.00, as AnyPS5
        reports them (rank 4), have the registers at 0x40, `rip` 0xE0, `rsp` 0xF8, `mc_len` 0x480 and the
        link at 0x4C0; the stack fields after it were not measured. Code that writes `rip` and `rsp`
        itself (fibers) would break on Ariel's layout
  - [ ] libSceJson2 for `libSceNpCppWebApi.prx` (37 imports: Parser, serialize, Array, more Value forms),
        when it is called
  - [ ] libSceAjm batches (A imports BatchJobDecode): the author chose silence for now (2026-11-07): the
        jobs answer with zeroed PCM of the right size and the codec info; a real ATRAC9 decoder later
        (license to check before any third-party code)
  - [ ] AudioOut2 open points: the console's queue level and non-blocking Push (Ariel: the level counts the
        grains advanced and not pushed since 2026-11-23, not what the device holds; Push waits); a blocking
        Push with no completed grain mixes one (AnyPS5 waits for the Advance);
        what 8 gains on a stereo port mean; port types 3 / 6 (controller speaker, vibration); type 1's meaning
  - [ ] Submission preamble: VGT_TF_MEMORY_BASE / _HI / VGT_TF_RING_SIZE and VGT_HS_OFFCHIP_PARAM from the
        title's values (mesa ac_emit_cp_tess_rings), before the first title buffer that uses tessellation
  - [ ] Board test (gfx-ok): a merged GS wave starts with `SPI_SHADER_PGM_LO/HI_GS` in s[6:7]? (the PS5's
        front / back geometry halves rely on it, AnyPS5's model; mesa calls s6-s7 "unused" on GFX10).
        A two-part shader: front half writes s[6:7] to memory and jumps there; back half writes a marker
  - [ ] RELEASE_MEM open points: AnyPS5's GL2 write-back added to a lone GL2 invalidate, and its event
        index 6 above PS_DONE (`research/libSceAgc-spec.md`)
  - [ ] TSC frequency against the kernel's "Refined TSC clocksource calibration" line (time_process.md board check)
  - [ ] Title A's sweep of imports not supplied (the author, 2026-11-08): files (`unlink`, `rename`, `rmdir`,
        `fsync`, `ftruncate`, `pwrite`, `fchmod`, `utimes`), sockets (offline), `sceNetCtlGetInfo`,
        `sceRandomGetRandomNumber`, ImeDialog, AudioIn, VideoOut extras. Done 2026-11-08: the file calls
        (`kernel_file.c`), `sceRandomGetRandomNumber` (`random.c`), `sceNetCtlGetInfo` offline (`net_ctl.c`),
        libSceRemoteplay Initialize / GetConnectionStatus (`remoteplay.c`), VideoOut DeleteFlipEvent and the two
        VRR calls, libSceAudioIn with no microphone (`audio_in.c`). Left as traps: ImeDialog (it needs a system
        keyboard on screen), VideoOut UnregisterBuffers / SubmitChangeBufferAttribute2 (they change the
        display), sceKernelStopUnloadModule (unloading a module), sendmsg / recvmsg
  - [ ] Thread stack margin (256 KiB now) measured; `scePthreadExit` on the main thread (ends the run now);
        the executables' `__tls_get_addr` module word without `DTPMOD64` (not called yet)
- [x] All 12 unnamed NIDs named (hash-confirmed): the last two `__stack_chk_fail`, `_is_signal_return`
- [x] The libkernel surface specified per function, with sources (`research/III-libkernel-spec.md`, 8 group
      files, 229 functions; a workflow of 8 writers + 1 checker: coverage complete, 104 citations checked,
      7 wrong ones fixed); 10 open questions listed there
- [x] The second title (the author's, 2D) through `ps5scan`: 294 of 309 imports named, 52 shaders all matched
      (`research/A-report.md`, title B); its disassembly rate and graphics shaders on the board still open
- [ ] III.1 Baseline, optional: unmodified AnyPS5 on Bazzite/RADV, only as a comparison of how far the title gets
- [~] III.2 Study of the AnyPS5 architecture (`research/III-anyps5-arch.md`): first pass done (relinker + NID-bound
      native libraries, no emulation; GPU = PM4 interpreter + RDNA->SPIR-V->Vulkan). Next: its libkernel memory
      (the VA ranges a PM4 passthrough needs) and `libSceAgcDriver/Submit`
- [x] ~~III.3 Fork with a BC-250 backend (native ISA + AGC → PM4)~~ and ~~III.4 The converted
      game as a title of the Phase 7 console shell~~: superseded 2026-11-07 by Ariel's own loader,
      no conversion on disk (`docs/DECISIONS.md` 2026-11-07); the SDK items it listed were met by
      NGG on screen (2026-11-05), the compute preamble and the placed display
- [ ] III.5 Final benchmark in three scenarios

## Optional
- [ ] Port of a GPL engine (Quake/Doom/dhewm3) to the SDK
- [ ] `tools/shaderc/board_cmp.py`, found 2026-11-16 (older than the relayout): its vertex-shader
  comparison still asks `ariel_shaderc` for `--control-radv-ring-offsets`, refused for an NGG VS
  since the 2026-11-05 commit, so a run stops after the five compute cases (all equal,
  `20261116-220727-tools-aco`); and `tests/plans/tools-aco.tests` lacks the 15 `radv_cmp` cases
  added after it (`board_cmp.py --emit` lists them). Both are CPU work plus one gfx-ok run.
