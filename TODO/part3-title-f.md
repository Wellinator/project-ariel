# TODO: Part III: title F

Part of the TODO index: [`TODO.md`](../TODO.md). Part III, title F (a third-person action title on
a proprietary engine, the author's own dump, added 2026-11-24): its import coverage, its track and
its first steps.

**Track paused 2026-12-16** (the author: land on `main`, come back to test with ray tracing on
after title G's corrections): landed on `main`; its claims released (libSceAgcDriver, libSceAjm,
libSceNpWebApi2, libSceSaveDataDialog); the open items below stay here for when it resumes.
**Resumed 2026-12-18** for two steps (the author): libSceAgcDriver claimed again.

- [ ] **AR-203 at a house's cutscene, the 16-cut bound** (the author's runs of 2026-12-18 on image
      of 2026-12-17, 40 CUs, twice at the same place; `private/` log
      `titleF-logs/run-20261218/launcher.log`; the same stop ended the runs of 2026-12-11,
      `run-20261211-author-perf*.log`, never recorded until now): `sceAgcDriverSubmitAcb (queue 0x20):
      more than 16 flips, rendering waits, interrupt releases and waits carried on the CPU in one
      buffer` at dword 260 (a WAIT_REG_MEM64, title thread "Renderer::DelayEndTask"). Ariel's own
      bound (`AGC_MAX_MARKS`), not the console's: the buffer's opening waits, carried on the CPU,
      each took one of 16 slots per buffer. **Fixed 2026-12-18**: the system's slots (marks, gates,
      labels, stamps, DCC pass) are per part (the part between two waits carried on the CPU), each
      part writing a value of its own; a buffer holds up to 256 cuts (`AGC_MAX_CUTS`), one part up
      to 16 marks; both bounds stop by name; one part's IBs are checked against the kernel's limit
      (192 for a GFX job, 125 for a compute job: linux v6.18 `amdgpu_ring.c:57-70`).
      Test group `parts` (`test_agc_submit`), controls m40 (slots by the buffer's cut) and m41 (the
      serial in every part). Review PASS (2026-12-18); its fixes: a test of two gates and a flip with
      its DCC pass in later parts (slots, opening values, gate stamps, the pass's time), the runs
      past 64 on the heap as the cuts (the census on the title's stack 36,672 bytes again), the
      compute bound, the tables' memory in `docs/MINI-SYSTEM.md`. **Not yet run on the board**; the number of opening waits that buffer
      has is not known (it stopped at the 17th).
- [ ] **The PS5's flat apertures, open items** (`sdk/PROPOSAL-ps5-apertures.md`, option A, kernel
      patch 0007, written 2026-12-23, on the board since 2026-12-24, image 0.1.0-dev at the 2026-12-24 commit):
  - [x] check 1, the gate: not run on an image with Linux's values; closed by check 2's mutant,
        which shows that it refuses (exit 3, case c not run);
  - [x] check 2 (2026-12-24, `20261224-131402-compute-ldsaperture` and
        `20261224-131426-compute-ldsaperture`): both lines PASS, case c lands in LDS 64 of 64, no
        new kernel line;
  - [ ] check 2's rollback on the board: with `ps5-apertures-off` and a reboot, the test exits 3
        with Linux's values and the `wgp` marker says `amdgpu.ariel_ps5_apertures=0`;
  - [ ] case (d), a flat store into the private aperture at `0x7000...` (check 3): needs raw PM4
        with scratch set up (`SCRATCH_EN`, `COMPUTE_TMPRING_SIZE`), not written yet;
  - [ ] check 4, the bases read back after a gfx queue reset and after a compute queue reset
        (announced, may hang), not written yet;
  - [x] the `docs/PS5-ALIGNMENT.md` row (2026-12-24).

## What the dump is (read 2026-11-24, offline)

- An application folder of about 85 GB: `eboot.bin` (decrypted, it links), the engine's packages,
  `sce_sys/` and one shipped module, `sce_module/libc.prx`. No `fakelib/` stand-ins (unlike title
  D), no `sce_sys/playgo-chunk.dat` (as title D: PlayGo answers from its defaults).
- `sce_sys/param.json`: `sdkVersion` 0x05000000..., `requiredSystemSoftwareVersion`
  0x06020000... (SDK 5.00, system 6.02), content version 01.000.000.
- Local paths only under `private/` (the folder name is the title id; never in a versioned file).

## Import coverage (2026-11-24, `main` of the same day)

`ariel-run --coverage` (the loader's own linking, every module the title ships) and
`tools/coverage.py F=<folder>`; rows in `private/coverage/unbound-titleF.tsv` (NID table names
only) and `private/coverage/unbound-titleF-named.tsv` (with `--candidates private/references`).

- 1,656 import slots: 846 bound to the title's own modules, 632 to Ariel.
- **176 functions and 2 data objects nothing provides**, in 35 libraries; 175 of the 176 named
  (63 from `system/libs/nid_names.tsv`, the rest by hashing the candidate names; one libScePad
  NID has no name yet).
- By class (`tools/coverage.py` defaults, `docs/DECISIONS.md` 2026-11-09): A 40, B 38, C 36,
  D 5, not classified 57.

| Class | Library: functions |
|---|---|
| A | libSceJson2 23, libScePad 7, libkernel 4, libSceAmpr 2, libSceAudioOut2 1, libSceRtc 1, libSceSaveData_native 1, libSceVideoOut 1 |
| B | libSceNpWebApi2 12, libSceSsl 7, libSceNpCommerce 6, libSceNpManager 4, libSceShare 4, libSceGameLiveStreaming 2, libSceHttp2 1, libSceNetCtl 1, libScePlayGo 1, libSceNet 0 + 2 data |
| C | libSceMsgDialog.native 8, libSceSaveDataDialog.native 7, libSceImeDialog 6, libSceErrorDialog 5, libScePlayerInvitationDialog 5, libSceVrSetupDialog 5 |
| D | libSceAvPlayer 3, libSceAcm 1, libSceAjm 1 |
| ? | libSceHmd2 25, libSceSystemGesture 9, libSceVrTracker2 9, libSceIme 5, libSceSharePlay 3, libSceContentExport 2, libSceConvertKeycode 2, libSceNpSessionSignaling 2 |

**Measured again on 2026-12-02** (`main` of the same day, the same command, without `--candidates`; rows in
`private/coverage/unbound-titleF-20261202.tsv`): 125 functions and 2 data objects unbound in 26
libraries; the dialogs (Msg, SaveData, Ime, Error), libSceIme and libSceNpCommerce landed from the
other tracks. After libSceJson2 (below): 102 functions.

| Class | Library: functions (2026-12-02, after libSceJson2; libSceAmpr since done) |
|---|---|
| A | libScePad 7, libkernel 4, libSceAmpr 2, libSceConvertKeycode 2, libSceAudioOut2 1, libSceRtc 1, libSceVideoOut 1 |
| B | libSceSsl 7, libSceNpManager 4, libSceShare 4, libSceGameLiveStreaming 2, libSceNpWebApi2 2, libSceHttp2 1, libScePlayGo 1, libSceNet 0 + 2 data |
| C | libScePlayerInvitationDialog 5, libSceVrSetupDialog 5 |
| D | libSceAvPlayer 2, libSceAjm 1 |
| ? | libSceHmd2 25, libSceSystemGesture 9, libSceVrTracker2 9, libSceSharePlay 3, libSceContentExport 2, libSceNpSessionSignaling 2 |

**Classed on 2026-12-03** (`docs/DECISIONS.md`): libSceSystemGesture A; libSceHmd2,
libSceVrTracker2, libSceSharePlay, libSceContentExport, libSceNpSessionSignaling B.

Claims on 2026-12-02: libScePad, libkernel and libSceVideoOut held by `title-e`, libSceAjm by
`title-d`; the rest free.

The coverage says what is linked, not what runs: which of these the title calls, and in what
order, only a board run shows (an unbound import is a named stop when called).

### Shared with other tracks (same NIDs, 2026-11-24)

Compared NID by NID with title E's list (`private/coverage/unbound-titleE.tsv`, 2026-11-24) and
title D's (its coverage log of 2026-11-22 under `private/games/`):

- 43 also missing for title E: libSceNpWebApi2 10, libSceNpCommerce 6, libSceImeDialog 6,
  libSceMsgDialog.native 6, libSceSaveDataDialog.native 6, libSceIme 5, libSceNetCtl 1,
  libSceSaveData_native 1, libSceAcm 1, libSceAjm 1. Whichever track does them first lands them;
  the other takes `main`.
- 25 also missing for title D: libSceNpWebApi2 7, libSceImeDialog 5, libSceMsgDialog.native 5,
  libSceSaveDataDialog.native 4, libSceAvPlayer 2, libScePad 1, libkernel 1.
- The other rows are in neither list, among them every row of libSceJson2, libSceSsl,
  libSceHmd2, libSceVrTracker2, libSceSystemGesture, libSceErrorDialog,
  libScePlayerInvitationDialog and libSceVrSetupDialog.
- `tools/claims.py check` (2026-11-24, after the track opened): every library free except
  libSceAjm (its one row, held by `title-d`) and libSceNpCommerce (its 6 rows, held by `title-e`:
  wait for it to land). Claims change at any time: run the check again before each lot.

## Track

- [x] Coverage read and recorded (2026-11-24, this file)
- [x] Track `title-f` opened (2026-11-24): `D:\BC-250\Project Ariel-title-f`, branch `title-f`,
      hand-off `next_prompt-title-f.md` there; `docs/WORKFLOW/parallel-tracks.md` "Parallel tracks"
- [x] First run on the board (2026-12-02, the author, from the launcher on the image's
      ariel-run, `--until-trap`): stops after 3.96 s at libkernel `IWIBBdTHit4`
      (sceKernelMapFlexibleMemory, named by Kyty 4733b7e `LibKernel.cpp:523` and shadPS4), called
      from `eboot.bin+0x65fde06` on the main thread; exit 0, no kernel message; the log in
      `private/games/titleF-logs/run-20261202-first.log`
- [x] Title F's 4 libkernel rows (2026-12-02; title-e narrowed its libkernel claim to
      its 11 NIDs): sceKernelMapFlexibleMemory (the run's stop; title F maps 0x40000 bytes, prot 3,
      flags 0, as an mspace heap), sceKernelReleaseFlexibleMemory (pages stay mapped, PS5 13.60;
      budget effect and length 0 stop), sceKernelDeleteAmprEvent (answers 0), sceKernelGetGPI (0
      until a SetGPO bit; title F has no SetGPO); `research/libkernel-spec/memory-map.md`,
      `time_process.md`, `apr.md` "Title F"; test_kmem 436, test_kbatch2 69; review passed
- [x] Second board run (2026-12-02, unattended, `ariel hot` of the 2026-12-02 commit, restored after): past
      sceKernelMapFlexibleMemory (0x40000 bytes, prot 3, flags 0, answered), 249 calls, stops at
      libSceShare `Sygnk9dr5WQ` sceShareRegisterContentEventCallback (eboot+0x65adfe4, main
      thread) right after sceShareInitialize; exit 0, no kernel message, no refused line;
      `private/games/titleF-logs/run-20261202-second.log`
- [x] libSceShare's 4 rows (2026-12-03): RegisterContentEventCallback (the run's stop) and
      UnregisterContentEventCallback keep / drop title F's callback (six arguments, event 2 = a
      screenshot's result), SetScreenshotOverlayImage keeps an image that opens (a missing one
      stops: title F then tries a second path, no source for the console's error);
      CaptureScreenshot stays a named stop (no capture; AnyPS5's NOT_SUPPORTED is level 6), the
      author's decision if a run reaches it; `research/libSceShare-spec.md` "Title F's rows";
      test_share 67, mutants m1-m3; review passed (open: the overlay folder is not in the
      installed files, a stop if that method runs; both teardowns running would stop)
- [x] Third board run (2026-12-03, unattended, `ariel hot` of the 2026-12-03 commit, restored after): past
      sceShareRegisterContentEventCallback, 250 calls (the second run's 249 plus it, same set),
      stops at libSceGameLiveStreaming `kvYEw2lBndk` sceGameLiveStreamingInitialize
      (eboot+0x65adfee, main thread; argument 0x4000 read statically); exit 0, no kernel message,
      no refused line; `private/games/titleF-logs/run-20261203-third.log`
- [x] libSceGameLiveStreaming's 2 rows (2026-12-03): Initialize (the run's stop; heap 0x4000
      only, 0x80A00002 / 0x80A00003) and Terminate (0x80A00004 before Initialize), the module's
      answers as AnyPS5 1891347 reads it (rank 4); title F ignores both results; no broadcast;
      `research/libSceGameLiveStreaming-spec.md`; test_game_live_streaming 16, mutants m1-m3
      (by hand, not in `make check`); review passed; confirmed by the fourth run
- [x] libSceSharePlay's 3 rows (2026-12-03): Initialize (title F: NULL heap, 0x1800, result
      ignored), Terminate, GetCurrentConnectionInfoA (polled every frame; 72 bytes, zero, user
      ids -1 at 0x40/0x44, the offsets title F reads); the module's answers as AnyPS5 1891347
      reads it (rank 4); shadPS4's PS4 layout not used; `research/libSceSharePlay-spec.md`;
      test_share_play 28, mutants m1-m5 (by hand); review 1 FAIL (a null pointer after
      Initialize answered AnyPS5's host fallback as the module's: now a named stop; the PS5
      measurement before Initialize cited), review 2 passed (open: the answer after Initialize
      with no connection rests on rank 4 alone); confirmed by the fourth run
- [x] libSceContentExport's 2 rows (2026-12-03): Init2 (title F's 0x30-byte block, allocators
      set, the rest 0: answered 0, the allocator kept and never called; paths with no PS5 answer
      stop) and Term (0x809D3004 before Init, the module's); `research/libSceContentExport-spec.md`;
      test_content_export 18, mutants m1-m4 (by hand); review passed (ranks reworded after it:
      Term's and Init2's answers rest on two emulators agreeing); confirmed by the fourth run
- [x] Fourth board run (2026-12-03, unattended, `ariel hot` of the 2026-12-03 commit, restored after): past
      GameLiveStreaming, SharePlay and ContentExport (Init2 with the allocators set, as read
      statically) and the user service (Initialize, GetInitialUser, GetEvent, GetUserName), 259
      calls (the third run's 250 set plus 7 new names, none gone); stops at libSceNpManager
      `XDncXQIJUSk` sceNpGetOnlineId (eboot+0x65cf4a5, main thread); exit 0, no kernel message;
      `private/games/titleF-logs/run-20261203-fourth.log`
- [x] libSceNpManager's 4 rows (2026-12-03): GetOnlineId (the fourth run's stop; signed out,
      nothing written; title F keeps an empty online id and goes on), CreateAsyncRequest,
      PollAsync, AbortRequest (the PS Plus check, online only: CheckPremium's SIGNED_OUT ends it
      before any poll); CreateRequest / DeleteRequest moved to one pool with them (ids from
      0x20000001, 32 live, id <= 0 refused: firmware 13.42 run in an emulator, rank 4); a live
      PollAsync stops, named (the sources disagree); `research/libSceNpManager-spec.md` "Title F";
      test_user 127 (the title F section, a control), mutants m1-m9 (by hand); review 1 FAIL (Poll's
      null-result check tested only with id 0, which hid it: fixed), review 2 FAIL (title E's
      control stand-in keyed on request id 1, made toothless by the new ids: now looks the
      request up for real; Abort -1 and a 64-bit size added), review 3 passed
- [x] libScePlayGo's 1 row, SetToDoList (2026-12-05): the next unbound import on the start path
  (read statically: StartResourceManager's `PlayGo` thread, after Open and GetChunkId). Checked
  and dropped, every chunk installed; the checks pgo_stub, rps5e and AnyPS5 share; a repeated id
  and a reserved byte stop the run (only pgo_stub refuses them). test_playgo 106, control and 10
  mutants. **Not reached yet:** the package has no chunk table, so GetChunkId stops the run first
  (the existing named stop); what to answer there is the author's decision (no console source).
- [x] Fifth board run (2026-12-05, unattended, the board freed by title E, `ariel hot` of
  the 2026-12-05 commit, restored after, dmesg empty): past sceNpGetOnlineId, the UDS context and the renderer's
  VideoOut start; 309 calls. **Ends in a fault, not a trap**: after
  `sceKernelAvailableDirectMemorySize(0, 0x332e30000, align 0)` the title asks
  `sceKernelAllocateDirectMemory(0, 0x332e30000, 0x285400000, align 0x400000, type 12)`, the free
  tail rounded down to 4 MiB; the tail starts at 0xada00000, not 4 MiB aligned, so the aligned
  request is 1.8 MiB short (arithmetic from the log's allocations; the call's result is not
  logged). The title then maps from direct offset 0 with sceKernelBatchMap2 and faults in the gap
  at 0x281c000 (libc.prx+0x10844). The board's direct size (13102 MiB + 192 KiB) is not the
  PS5's: open, libkernel direct memory is held by title-e. PlayGo not reached;
  `sce_sys/` on the board confirmed with no playgo-* file.
- [x] Sixth board run (2026-12-05, unattended, asked title E first, `ariel hot` of the 2026-12-05 15:58 commit =
  main of 2026-12-05 15:58 merged, restored after, dmesg empty): title E's direct-memory fix (main of 2026-12-05 15:58:
  the told size rounded down to 512 MiB, 12,800 MiB here) carries the title past the fifth run's
  fault: its direct allocations, the BatchMap2 batches, the StreamingSST thread, pad, IME keyboard
  and mouse init; 439 calls. **Ends at a trap**: libSceSystemGesture `3pcAvmwKCvM`
  (sceSystemGestureInitializePrimitiveTouchRecognizer by the hashed names, class A) from
  eboot.bin+0x6c19da5, thread "main". PlayGo still not reached.
- [x] libSceSystemGesture's 9 rows (2026-12-05): Open, Close, Initialize / Finalize / Update
  PrimitiveTouchRecognizer, GetPrimitiveTouchEvents, Create / UpdateTouchRecognizer,
  GetTouchEvents; Ariel's pad has no touch pad, so zero touches and zero events; checks and
  codes AnyPS5's (rank 4, 8 slots and 0x80890001/3/6 rank 3); a touch, a parameter to
  Initialize, a type outside title F's six bits and GetTouchEvents' null arguments stop, named;
  `research/libSceSystemGesture-spec.md`; test_system_gesture 189, control, 18 mutants + 4 from review 1.
  PlayGo: the named stop stays (the author, 2026-12-05, `docs/DECISIONS.md`).
- [x] Seventh board run (2026-12-07, asked title E first, `ariel hot` of the 2026-12-07 commit = main, restored
  after, dmesg empty; no controller connected): past SystemGesture's Initialize (Open and the
  recognizers not reached: the title binds them to a connected pad), the first AudioOut2
  context (11 ports) and its port pushes; 645 calls. **Ends at Ariel's own stop**: a second
  `sceAudioOut2ContextCreate` (5 ports) on thread "GameThread", "a second context (the SDK
  gives a process one port)": an Ariel limit, not a PS5 answer. Next: the console's rule for
  several contexts, then mix them into the SDK's one port (libSceAudioOut2 is free to claim).
- [x] libSceAudioOut2 several contexts (2026-12-07): up to 32 (the module's table, AnyPS5's 4.03
  note, rank 3; a 33rd stops); the first holds the SDK port, another keeps time on its own clock
  with vibration ports only (title F's second context is its controller haptics, read
  statically: type 6 ports per connected pad); a playing port there stops (no source for the
  console's mix of contexts). test_audio_out2 153, control, 7 mutants; review PASS (10 mutants).
- [x] libSceAudioOut2 PortSetAttributes in title F's form (2026-12-07, found by the review):
  title F's main sound puts the buffer address in an 8-byte slot and the buffer's size (32768) in
  `value_size`; Ariel took only 8 and ignored it, so its main sound was silent. Now 8 or the
  grain's bytes (rank 5, title F's code at eboot.bin+0x68054e0), another size stops. Attribute 1
  needed nothing (8 floats). test_audio_out2 157, control, mutants.
- [x] Eighth board run (2026-12-07, headless, asked title E first, `ariel hot` of the 2026-12-07 11:46 commit =
  main, restored after, dmesg empty; no controller): past both AudioOut2 contexts; 667 calls;
  **ends at the PlayGo named stop** (no chunk table; kept by the author's decision of
  2026-12-05) on thread "PlayGo". The author's manual run with a screen the same evening (hot
  of main of 2026-12-07 12:10, not captured) stopped earlier, at the display set-up: title F registers its
  display buffers with pixel format 0x8100000000000000 (B8G8R8A8 with bit 56, the 10-bit
  variant by AnyPS5's DisplayTenBit), which `ariel_videoout_drm_format` does not map
  (system/libs/videoout.c:1014-1019). libSceVideoOut is claimed by title-e (an implementing
  row, stale): ask the author before touching it.
- [~] Title F's 10-bit display format 0x8100000000000000 on the screen (2026-12-07; the author
  then gave it to title F, title E closing): mapped, not yet on a screen. Bit 56 maps to DRM
  XRGB2101010 / XBGR2101010 with the plane's 64K_R_X modifier (AnyPS5 DisplayFormat.cpp, rank 4;
  kernel amdgpu_dm_plane.c at master), the run's sampling reads 30 bits, texc --detile converts
  the frames; test_videoout and detile_check with controls, 6 mutants. On the board (2026-12-07,
  the author's screen runs, `run-20261207-screen1/2.log`): the plane took XR30 with 64K_R_X
  (framebuffers 84, 89, 90, pitch 15360, modifier 0x200000000801b02) and title F's flips went to
  them; the author saw a frame start, colours not judged yet (the run then crashed, PlayGo). Done
  when the author's run shows the picture with the right colours.
- [x] libSceHttp2 sceHttp2SetAutoRedirect (2026-12-07, class B): kept on a template or request,
  a context or cookie box `0x817B1100`; off, a 3xx is the response and the redirect callback is not
  called (AnyPS5, rank 4); `research/libSceHttp2-spec/sending-and-reading.md`; test_http2 541, control,
  5 mutants.
- [x] PlayGo without a chunk table (2026-12-07, after the screen test): the author's run with a
  screen got past the 10-bit display set-up (three XR30 framebuffers, modifier 0x200000000801b02)
  and stopped 2.5 s later at PlayGo's stop, before its first flip. **The author decided: fully
  installed** (class B), first with 1000 chunks (pgo_stub's default; not AnyPS5's, which lists
  chunk 0 alone, the review of 2026-12-07): the second screen run showed a
  frame, then black: title F opened re_chunk_000..160.pak and overwrote one of its own rwlocks
  (Ariel faulted in rw_lock; `run-20261207-screen2.log`, headless `-ninth`). **Then chunk 0
  only** (the author; AnyPS5's listing, both versions): headless (`-tenth`) title F goes past PlayGo, 3
  frames, to the next stop (a playing port on a third AudioOut2 context, Wwise's).
- [~] AudioOut2: several contexts that play (title F's Wwise context 3: 16 ports, 128 object
  ports, grain 512, a main port 0x880 = 8-channel float with bit 7). The author's decisions of
  2026-12-07: **one mixer** (the library holds the SDK port, a ring per context, Push waits for
  room, a mixer thread sums at unity + clamp, blocks of 256) and **bit 7 = plain 8 channels**;
  object ports in their own pool (AnyPS5 AudioOut2Low.cpp). test_audio_out2 179, 6 mutants;
  after the reviews: a closing state, set before the last Destroy waits for the device's write (a
  ContextCreate waits for the close), 184 checks, 5 more mutants. The SDK port's block is now 256 frames (AO2_BLOCK) with the SDK's 4
  periods (sdk/include/ariel/audio.h:86): a 1024-frame (21 ms) device buffer, down from 4096 for
  title F's grain-1024 context and 2048 for title D; underruns and silent blocks to be counted on
  the board. In progress until the headless board run and the author's screen run.
- [x] PlayGo's stop, now the headless run's end: **kept** (the author, 2026-12-07, again): no
  source gives the console's answer. Title F goes on offline with the class B imports.
  (Superseded the same day: chunk 0 only, the row above.)
- [x] Classify the unclassified rows (57 on 2026-11-24, 50 on 2026-12-02): done 2026-12-03, the author delegated it ("Você deve classificar da melhor forma"); SystemGesture A, Hmd2, VrTracker2, SharePlay, ContentExport, NpSessionSignaling B (`docs/DECISIONS.md`).
      What the hashed names show (`unbound-titleF-named.tsv`), not yet a proposal:
      - libSceHmd2 (25: Initialize, Open, GetDeviceInformation, the Reprojection* set, gaze,
        vibration) and libSceVrTracker2 (9: Initialize, RegisterDevice, GetResult, ...): the PS VR2
        headset and its tracker, which the board does not have; a candidate for class B, the
        console's answer with no headset connected (that answer still needs a source)
      - libSceSystemGesture (9: Open, Create / Update TouchRecognizer, GetTouchEvents, the
        primitive recognizer): the controller's touch pad gestures; a candidate for class A
      - libSceIme (5: Open, Close, ParamInit, SetCaret, SetText) and libSceConvertKeycode (2:
        GetCharacter, GetImeKeyboardType): the on-screen keyboard without its dialog; drawing is
        the UI track's (`docs/WORKFLOW/parallel-tracks.md` "Rules for every track" 3)
      - libSceSharePlay (3: Initialize, Terminate, GetCurrentConnectionInfoA),
        libSceNpSessionSignaling (2), libSceContentExport (2: Init2, Term): network and sharing
        services; candidates for class B
      - libScePad `n3kSX62fgNo` is the one row no candidate names
- [x] libSceJson2's 23 rows (2026-12-02): the per-Value handlers, Value set / construct
      by type, Array, getValue, count; `research/libSceJson2-spec.md` "Title F's rows"; test_json2
      177; review passed; title F's procparam read: +0x10 0x09590001, +0x14 0x05000033 (the
      handler model of SDK 6.00 and later applies)
- [x] libSceAmpr's 2 rows (2026-12-02): the AMM command buffer constructor and
      destructor; an AMM buffer submitted to APR and an 8193rd live one are named stops;
      `research/libkernel-spec/apr.md` "Title F"; test_files 599; review passed; 100 functions left
- [x] libSceConvertKeycode's 2 rows (2026-12-02): GetCharacter (type 4 from
      Chromium's US printable map; other layouts, AltGr and 12 disputed key codes stop) and
      GetImeKeyboardType (4 for Ariel's user); title F's keyboard setup asks 110 key codes, five
      disputed (0x28 Enter first): stops kept by the author's decision until the board shows
      whether the loop runs (`docs/DECISIONS.md` 2026-12-02); test_convert_keycode 890; review
      passed; 98 functions + 2 data left (`private/coverage/unbound-titleF-20261202b.tsv`).
      The stops were replaced on 2026-12-22 (`docs/DECISIONS.md`, "libSceConvertKeycode after the
      licence sweep"): GetCharacter answers the US 104 keys and stops outside them, on AltGr and on
      the six control-code keys; Enter 0x28 still stops
- [x] libSceRtc's 1 row (2026-12-02): sceRtcGetCurrentNetworkTick answers the offline PS5's
      0x80B50001 (null 0x80B50002), class B; title F falls back to sceRtcGetCurrentTick on any
      error (eboot+0x704a085); `research/libSceRtc-spec.md`; test_rtc 76
- [x] libSceAudioOut2's 1 row, sceAudioOut2UserGetSupportedAttributes (2026-12-07): no source gives
      the console's masks, so the answer is this device's (`docs/DECISIONS.md` 2026-12-07, a known
      deviation): port 0x3 (ids 0 and 1, the ones PortSetAttributes applies), context 0; handles
      0 / -1 answer 0x80268010 before two null outputs' 0x80268001 (AnyPS5 1891347's note,
      libSceAudioOut.md:105, rank 3). Title F's one call (eboot va 0x7930bce) reads only port bit
      0x100 (id 8): clear. `research/libSceAudioOut2-spec.md`; test_audio_out2 201, 5 hand mutants
- [x] **The cross-queue wait of the twelfth run** (2026-12-07, diagnosis; the board froze after
      it, `private/games/titleF-logs/run-20261207-twelfth.log`): graphics buffer #186 wrote 0x63
      to the label 0x203240a2e0 with sceAgcDcbWriteData(dst 0x4 = TC_L2, policy 0, 2 dwords,
      writeConfirm 1) and then waited on the GPU for compute queue 0x20's buffer #1, whose opening
      wait on that label W-A carries on the CPU (`agc_submit.c` hold_poll, plain loads every
      50 us); the CPU kept reading the old value, #186 hit the 2 s stop. Hypothesis: the write
      stays dirty in the GL2 (title memory is MTYPE_NC) until the job's end-of-job fence writes
      it back, which never comes while the job waits (`research/label-visibility-to-the-cpu.md`;
      amendment 2's "Not observed" row). The probe: `system/label_vis_probe.c`,
      `tests/plans/system-labelvis.tests` (gfx-ok; controls `uc`, `end`; the suspect `l2`; the
      write-back from queue 0x20 `l2wb`, `l2job`; `mem`, `bypass`). **Cause found 2026-12-07**
      (`captures/20261207-2231*-system-labelvis`, 20 iterations each, controls seen): the write
      stays hidden in the GL2 while its job waits (`l2` 20 of 20); a compute job on queue 0x20
      shows it 0.11-0.29 ms after its hand-over (`l2wb`, `l2job` 20 of 20). **Fix built**
      (`sdk/PROPOSAL-compute-queue/amendment-3.md`, approved "Prossiga"): while a wait carried on
      the CPU misses, the held queue hands over a GL2 write-back job (first miss, then every 1 ms,
      one at a time); test_agc_submit 477 (16 new), control `test_agc_submit_m7`. **Passed on
      the board**: the author's screen run from the launcher (2026-12-08, main of 2026-12-07 by `ariel hot`, `private/games/titleF-logs/run-20261208-screen1.launcher.log` and `.dmesg`): title F went past #186 to graphics buffer #436, showed frames and a cutscene's start; 845 waits carried on the CPU, 632 held, all 632 ended after a write-back (2792 handed over, 0 failed); queue 0x28's held about 0-2 ms (1-2 write-backs), queue 0x20's 7-12 ms (7-11); no kernel GPU message; the run ended at 15.64 s, exit 0, at the next trap (AR-201 sceAvPlayerGetStreamInfo). Open: why the earlier 0x63 writes of #186
      were seen within 1 ms (the GCR bits of its releases, not decoded).
- [x] **libSceAvPlayer's 2 rows, sceAvPlayerGetStreamInfo and sceAvPlayerDisableStream**
      (2026-12-08, the commit "libSceAvPlayer: GetStreamInfo and DisableStream for title F"; run
      screen1's stop, thread "AvPlayer control", after InitEx x2, PostInit, AddSource of a 2160p
      cutscene, SetLooping, StreamCount): the 32-byte non-Ex record (AnyPS5 1891347
      `SceTypes.hpp:742-748`; title F's caller at eboot+0x6e46af3 has 32 bytes below its stack
      guard, so not shadPS4's 40-byte PS4 record) and DisableStream, which the same loop calls
      next (AnyPS5 `Source.cpp:258-264`); `research/libSceAvPlayer-spec.md` "Where title F meets
      it"; test_avplayer 124 (76 before), controls 3 and 4 fail as they must. Landed on
      `main` 2026-12-16
- [x] **libSceAvPlayer rewritten clean-room** (2026-12-08, the author's decision; spec commit
      of the same day): the old `system/libs/avplayer.c`, a translation of a GPL-2.0 player, removed unread;
      the new one written from `research/libSceAvPlayer-spec/behaviour.md` alone by an implementer
      who saw neither AnyPS5 nor the old file (one title-kind worker per player for demux, decode,
      seeks and events; the title's buffer count of NV12 buffers, the last two handed out kept;
      32 audio chunks of 1,024 samples; a wall clock from the first decoded frame, held by Pause).
      test_avplayer 124 checks, 0 bad (the one check tied to the old design restated: at least the
      title's 4 texture buffers, all freed); controls 1-4 fail as they must. Not yet on the board:
      title F's and title D's video runs are the check. The review's fixes (2026-12-08, a new
      commit): a looping pass's length is the file's, also after a JumpToTime; the start position
      used by one Start only; Enable / Disable / ChangeStream refused while Start opens the
      decoders; Pause and Resume deliver their event after the call returns. test_avplayer 167
      (43 new, `play` part), controls m5-m7 added (`AVPLAYER_PLAY_MUTATION` 1-3), all seven fail as
      they must. Known limit: a mid-stream channel / rate change ends playback
- [ ] **Run screen2's stop, AR-203** (2026-12-08, the author's second screen run from the
      launcher, `private/games/titleF-logs/run-20261208-screen2.launcher.log` and `.dmesg`):
      graphics buffer #37 not at its cut in 2 s at its wait at dword 643; queue 0x20's buffer #23
      held 2 s on 0x2032402ba0 for == 0x63, reading 0x1 (#37 writes 0x63 there at dword 420). The
      write-backs of amendment 3 stopped in that hold, inferred from the counts (not seen: that
      build's log named a hold's write-backs only at its end): one handed over, its fence never
      seen signaled (one outstanding); only `gfx_0.0.0`'s timeout in the kernel's messages.
      Inference: the kernel held the write-back behind a dependency on the title's VM
      (`sdk/PROPOSAL-compute-queue/amendment-3.md`, "Run screen2"). Logging built (the held line
      and the stop's queue line name the write-backs of the hold, the outstanding one's fence and
      age, the longest hand-over; `[pending]` writes decode their cache path); test_agc_submit
      485 (488 since the review's fixes: a write-back left outstanding by an earlier hold named
      so, never counted seen in the next). The board probe of a write-back from a VM of its own,
      `labelvis-l2vm`, `labelvis-l2vmblk` (`label_vis_probe --selftest` 33), **run 2026-12-08:
      VISIBLE 20 of 20 each**, 0.115-0.169 ms after the second VM's hand-over, its fence before the
      gate's open (`captures/20261208-172637-system-labelvis`, `-172702`;
      `research/label-visibility-to-the-cpu.md`, "Results of the second VM's write-back"). The fix
      proposed: `sdk/PROPOSAL-compute-queue/amendment-4.md` (G4-A, the write-back from a VM of the
      system's own). Side finding recorded there and in `docs/PS5-ALIGNMENT.md`: a flip waits for
      all of the title's GPU work in flight (inference; its own measurement and proposal later).
      **Amendment 4 built 2026-12-08** (approved "Prossiga"; the commit "Compute-queue amendment 4
      built"): every write-back from a VM of the system's own (the render node opened again, one
      context, COMPUTE ring 0 for every hold), made at the first write-back; if it cannot be made,
      named once and amendment 3's path taken. test_agc_submit 496 (8 new, `wb_vm_tests`), control
      `test_agc_submit_m8` (5 bad, as it must). **Board run pending, with the author**: title F
      from the launcher as screen1 / screen2; look for the VM's line (or its failure: whether the
      render node resolves from the launcher's lease fd is not checked) and the write-back counts
- [~] **libSceAjm's ATRAC9 decoder** (2026-12-08; run fourteenth's stop,
      `private/games/titleF-logs/run-20261208-fourteenth.log`: Wwise's first ATRAC9 initialize
      job in "AK::EventManager"): `sdk/PROPOSAL-ajm-atrac9.md` approved ("Prossiga": B, whole frames
      per job, synthetic streams only) and **built**: the jobs' own numbers on the log (step 1),
      LibAtrac9 `946e05a` vendored in `system/libs/libatrac9/` (MIT, `THIRD-PARTY.md`) with six
      Ariel guards, codec 1 in `ajm.c` sharing the Opus path's machinery;
      `research/libSceAjm-spec.md` "ATRAC9"; test_ajm 230 (65 new), 7 controls in the test and 11
      mutant builds (`test_ajm_m1`-`m6`, `test_ajm_g1`-`g5`) that fail it. Landed on
      `main`, the claim released 2026-12-16. On the board on 2026-12-11 title F's ATRAC9 streams of
      block configurations 0 and 2 decoded ("A new mark" below); the sound is the author's to hear.
      **2026-12-08: `ajm.c` rewritten clean-room** from `research/libSceAjm-spec/behaviour*.md`
      (the old, GPL-derived file removed unread): Start accepts any priority and an empty
      batch (the third-party 20..100 range, adopted and reversed the same day: shipped titles pass
      priority 10; control `test_ajm_m8`); a refused ATRAC9
      frame consumes its superframe; linear resampler; test_ajm 235, the 11 mutant builds fail it.
      Review fixes (same day): the libopus family-1 table's licence (`THIRD-PARTY.md`), the spec
      files brought to the adopted decisions, a malformed batch record stops the run (control
      `test_ajm_m7`), the interpolation bound 0.5 step: test_ajm
      239, 12 mutant builds; after the priority reversal 234 checks, 13 mutant builds. Known limit: after a fractional resampler position, ratio 1 / change 0
      never returns to pass-through until Initialize / ClearContext (behaviour.md, review L1)
- [ ] **A title stopped at a trap with GPU work pending can still freeze the board minutes
      later** (run fourteenth 2026-12-08: gfx ring reset, 10 CPG permission faults on vmid 1, then
      silent; run twelfth 2026-12-07 alike): make a stop leave no title job on a ring. Analysis:
      `research/teardown-freeze.md`. **Fix A built 2026-12-08; held on the board the same day (run seventeenth: settled in 7.4 ms, 2 buffers finished, 0 left; no timeout, reset or fault in 648 s of live dmesg)** (every stop, fault and title exit
      settles the queues, at most 3 s, one `[settle]` line; review fixes: no TLS, gates opened
      during the settle, a worker's own last fence waited for, the title exits tested; test_agc_submit
      505, test_trap 99, controls m9-m12 fail it, not yet in `make check`: their Makefile lines wait
      for the Makefile edit in progress); open: the board run of a stop with the kernel log streamed
      (the analysis' section 5) and fix D (the kernel patch's backstop, main's). **Fix B built
      2026-12-08** (title D's tess3: a graphics job hung on the GPU, the settle ended with it on the
      ring, the board froze): a settle that ends with a title job unsignaled keeps the process, its
      VM alive, until the kernel times the job out (10 s default + 2 s, re-armed once after a reset
      for a second hung job on one ring, then the exit regardless), one more `[settle]` line;
      review fixes the same day: a submission in flight waited for, 100 ms after a reset;
      second review: a refused submission clears its in-flight mark; test_agc_submit 519, controls
      m13 (6 bad), m14 (the race), m15 (the fast path), m16 (the re-arm), all in check-agc-submit's
      loop; open: the board run of tess3's stop with the kernel log streamed
- [ ] **libSceSaveDataDialog modes 1, 3 and 5 as titles D, E and F build them** (run seventeenth's
      stop: `Mount3` RDONLY NOT_FOUND, then mode 3 type 1 NODATA; F's save, load and delete open a
      list and a bar). `sdk/PROPOSAL-ime-dialog-channel-amendment4.md` (13A-17A, approved
      2026-12-08) and `-amendment5.md` (19A-25A, approved 2026-12-09). Library side of amendment 4
      built 2026-12-08 (interim: its own record, refused by the launcher); the UI track's step
      landed 2026-12-09 (the page's kind 5 fields, `dialog_host.h`'s modes 1, 3,
      5, the drawing). **Library side of amendments 4 and 5 built 2026-12-09**
      (`system/libs/savedata_dialog.c`): every kind 5 request through
      `ariel_dialog_request_save_fields` (`disp_type` 1..3 always), the interim record and
      `ariel_savedata_dialog_sys_request` removed; 19A's sub-parameters on modes 1 and 5 (back 1 on a
      list a stop), 20A `new_item`, 21A focus 0 and 6 (the save name rule), 22A `item_style`, a
      bar's NULL `dirName` = no names, 24A the list's `param` from the chosen `.param` (the answered
      name checked by the save name rule), 25A OVERWRITE (YES/NO) and `newItem` on mode 3; 17A
      unchanged. test_savedata_dialog 1124 checks on the launcher's real rules (no
      `DLG_CTL_SAVE_ANY_MODE`), mutants 1..100 fail it. Open: the review; then the board (after the
      landing on `main`, with the author: F past NODATA, F's save, load and delete, D's NOSPACE, E's
      for 14's arbitration); the UI track can drop the launcher's `disp_type` 0 interim (the library
      never sends 0 now); F's list and bar do not set `sysMsgParam` (settled statically, 2026-12-09)
- [ ] **The flat slot's 3A stop in the first screen run past the save dialog** (2026-12-09: the
      pixel shader at 0x20f4c32800, 3748 bytes, attributes 2 3 "flat at its first draw and smooth
      now", at a DRAW_INDIRECT; the log could not tell a truly smooth input from a default one,
      OFFSET 0x20 | DEFAULT_VAL with FLAT_SHADE clear). **Diagnosis built 2026-12-09** (no behaviour
      change, the run stops where it stopped): the stop now logs the packet that set
      `SPI_SHADER_PGM_LO_PS` (SET_SH_REG or LOAD_SH_REG_INDEX, its dword), each read input's
      `SPI_PS_INPUT_CNTL` now and at the first draw decoded (smooth / flat / default / passthrough),
      every P10 / P20 read with its original slot and channel, the program's s_getpc / s_setpc /
      s_swappc, and writes the original program to `/tmp/ariel-flat-slot-<pid>-<va>.bin`
      (`research/libSceAgcDriver-spec/registry-and-flat-slot.md`, "What the 3A stop records");
      test_agc_submit 538 checks, control m21 (4 bad). Open: the review; one screen run from
      the launcher with the author (`ariel hot`), then fetch the /tmp file; if the stopping inputs are default with a 0
      channel, an amendment of `sdk/PROPOSAL-flat-slot.md` classifying per read (and the latent
      passthrough 0x420 case); a copy of the program only if a truly smooth read appears
- [x] **MIMG opcode 0xa0 on gfx1013, attended board run** (2026-12-10; done 2026-12-11: gfx1013
      executes 0xa0 as image_sample, the 3 cases pass, no hang; `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`,
      "Shader compilers"; one form measured, the title's own form untested: an unlikely cause of
      title F's freeze, not ruled out): title F's pixel shaders
      use MIMG 0xa0 (image_sample with op bit 7), which LLVM / ACO / AMD's ISA XML do not define;
      third parties (level 3, unverified) read it as image_sample with an "adjust" flag, the same
      texels on gfx1036. Built: `tex_test --mimg-patch a0` and the control `--control mimg-dmask1`,
      `tests/plans/graphics-mimga0.tests` (`#!attended`: the draw may freeze the board). Open: the
      review; the run with the author at the board, in the next batch.
- [ ] **`ariel-dialog-host`, headless runs past system dialogs** (2026-12-11, a development aid,
      no library change, 17A unchanged): `shell/ariel_dialog_host.c` gives a run with no launcher
      the launcher's page and answers (`research/libSceCommonDialog-spec.md`, "`ariel-dialog-host`");
      `shell/dialog_host_run_test`, plan `shell-dialog-host` (CPU only, deploys it). Open: the
      review; the first board use (the plan, then a headless title F run wrapped in it).
- [ ] **`ARIEL_AGC_NOP_DRAWS="LO:HI[:MIN_DWORDS]"`, bisecting a buffer's draws** (2026-12-11, a
      diagnostic aid, off by default): the draws at dwords LO..HI of each large graphics buffer become
      NOPs before the submission (`research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md`,
      "Diagnostic aids"; `test_agc_submit` "nop draws", control m36). Open: the review; the board
      bisection of title F's fixed-function hang (44 draws, dwords 9808..11590 of a 34,353-dword DCB).
- [x] **The freeze of the first 3D frame: Z_ORDER RE_Z** (2026-12-11): the draws with
      DB_SHADER_CONTROL 0x60 (RE_Z, KILL_ENABLE) never finish on the BC-250; ruled out GE_CNTL,
      the culling draw, HTILE, DFSM, the null export. Temporary correction of 2026-12-11
      (`sdk/PROPOSAL-db-shader-control-rez.md`; reviewed PASS, full check EXIT=0). Open: the cause
      (first lead: `PA_SC_MODE_CNTL_1`, FORCE_EOV_REZ_ENABLE, which Mesa always sets and
      Ariel leaves 0), a test of `ARIEL_AGC_REZ=keep` with the public defaults' values.
- [ ] **The author's screen run of 2026-12-11 (hot of the same day), the furthest so far**: the terms
      accepted (7 message dialogs answered), the main loading started. Two ends
      (`private/` log `run-20261211-author-launcher.log`, stop dump `author-20261211/`):
  - [x] **A tessellated draw, the deliberate stop** (done 2026-12-11: the author's next run with
        `--allow-tess` reached the first cutscene, and tessellation is on by default since,
        `research/libSceAgc-tessellation-notes.md` Amendment A2-1) (second start, straight to a new game,
        before the game's first frame; graphics buffer after #4252,
        dword 23464, VGT_SHADER_STAGES_EN 0x200210d: HS_EN): `sceAgcDriverSubmitDcb` stops a
        title's first tessellated draw unless `ariel-run --allow-tess`
        (the deviation of 2026-11-22, removed 2026-12-11). Tessellation is the title D
        track's work in progress (`TODO/part3-title-d.md`); that track's answer of 2026-12-11:
        with `--allow-tess` its title ran thousands of tessellated draws clean (its own hang is a
        compute dispatch, not tessellation). Next here: one run of title F with `--allow-tess`
        to a new game (it may freeze the board), headless by the pad socket or from the launcher.
  - [x] **A stall with ray tracing switched on in the title's settings, recovered by the kernel**
        **Closed 2026-12-24**: the cause is the flat apertures (the title's traversal shader writes to
        the PS5's, Linux had others; the item at the top of this file). With kernel patch 0007 the
        author played it by hand with ray tracing on: "worked perfectly". 222.6 s, 7183 graphics
        buffers, no trap, no ring timeout or GPU reset; the last 960 flips, with the frame rate cap at
        30 fps: 30.2 fps, screen time p50 33.34 ms, 1% low 30.0 fps, the title's GPU time p50
        18.71 ms, p99 24.47. The record of the search:
        (first start, 113 s in; the author: it was a test of the settings entry that enables
        path / ray tracing, not the game's first frame): graphics buffer #7273 (40,826 dwords) stops between its waits at dwords 30294 and
        30894: the end-of-pipe RELEASE_MEM at 30882 never writes its label. The span holds 16
        DISPATCH_DIRECT, 5 DISPATCH_INDIRECT and 1 DRAW_INDIRECT. Compute queue 0x38 buffer #7268
        waits at dword 56 on a label the graphics buffer writes only at dword 31018, so it is a
        consequence. dmesg: comp_1.3.0 then gfx_0.0.0 timed out, **both ring resets succeeded**
        and the board stayed up, unlike the RE_Z freeze (a wave that does not end, not fixed
        function, is the reading to test; with ray tracing on, look first for the BVH
        instructions in the stuck program and for the acceleration structures it reads). Next: the wave watcher on a headless run to that
        point (it needs the 7 dialogs answered by the pad socket), the stuck wave's program and
        the DISPATCH_INDIRECT arguments at the stop. (Not needed in the end: the cause was found in
        the title's traversal shader, and the item closed without the wave watcher.)
    - [x] **Offline, 2026-12-16**: the dump cannot name the stuck program: it took 5.8 s and
          skipped 260 files past its 2.5 s bound, among them the window's two programs
          (`0x212efe6b00` compute, `0x2060e99000` the draw's), and its index called them "again".
          Fixed: the stop dump writes the stopped window's programs and indirect arguments first,
          a file not written is said skipped (2026-12-16; review PASS: test
          `sd_window_test`, controls m38 / m39). Not yet replayed on a board stop.
    - [x] **gfx1013 executes `image_bvh_intersect_ray`** (32-bit node pointer) as Mesa and LLVM
          define it, sent by Ariel (`tests/plans/graphics-bvh.tests`, 2026-12-16;
          review PASS; `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`); ray tracing also works
          under Bazzite (RADV) on this board (the author, 2026-12-16). So the instruction alone
          does not explain the stall. Not exercised: the 64-bit form, a16, NSA, box16, instance
          and AABB nodes, a non-zero descriptor base.
    - [x] **Replayed on the board, 2026-12-18** (the author's run, ray tracing on, "Resolution"
          mode, image of 2026-12-17, 41 s; `private/` `run-20261218/`, dump `801-20261218T112554Z`):
          graphics buffer #1115 stops; the kernel's ring resets succeeded, the board stayed up.
          The dump's window was dwords 18066-21634, but every RELEASE_MEM up to dword 21034
          landed: the stop lies in 21034-21634, about 20 DISPATCH_DIRECT, 6 DISPATCH_INDIRECT and
          1 DRAW_INDIRECT on the graphics queue (the shape of #7273). Their programs
          (`0x216c2...`) were skipped past the time bound, spent on 18066-21034, which had
          finished; the programs it wrote hold no 0xe6 / 0xe7 MIMG word (a raw scan, not a
          disassembly). Compute queue 0x38 waits on a label the graphics buffer writes at dword
          21770 (a consequence) and writes a header reading "PSR_BVHL": the title builds its
          acceleration structure on compute.
    - [x] **The narrowed window first** (2026-12-18): the window pass runs first from the last
          RELEASE_MEM before E whose label has landed, then from S (`agc_dump.c` sd_window,
          "Narrowed first"; test `sd_narrow_test`, control m42). Not yet replayed on a board stop.
          Known limit (review of the 2026-12-18 commit): S, M and E come only from the waits and label writes
          the walk keeps (AGC_MAX_WAITS 16, AGC_MAX_WRITES 24 distinct addresses, the last write
          to each); #1115 had 74 waits and 66 write locations not kept, so a stop late in such a
          buffer gets the fallback window. A label still holding last frame's value looks landed
          (M, like E, too late; the second pass covers it).
    - Title G (opened 2026-12-16) is the second ray-traced title; its tracing turned out to be
      ordinary shader code (its own track, not on `main`).
    - The run of 2026-12-18 (author, image of the same day; stop dump `905-20261218T160539Z`): the
      graphics queue stopped first, buffer #34086, window dwords 21016-21616, the same stretch
      as #1115; queue 0x38 only waited for a label #34086 writes later (dword 21752). The rings
      were reset, no VM fault. In the window one DRAW_INDIRECT (dword 21111, offset 0xdd7b0)
      follows a compute-type SET_BASE (dword 20986, header 0xc0021102) after draws from the
      graphics-type base 0x2565e0000. Ruled out on the board: the CP keeps the two bases apart
      (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, `20261218-165803-compute-setbase`).
      Ariel's own walk and dump keep one base (`agc_submit.c` `indirect_base`, `agc_dump.c`
      `ibase`): the dump's "args 21111 ... not readable" is its own error, and the walk would
      read a tessellated multi-draw's arguments from the wrong base after a compute-type one.
      The dump wrote 12 of the window's ~27 programs before its 2.5 s bound.
    - [x] One base per shader type in the walk and the dump (the compute engine's 4-dword
          DISPATCH_INDIRECT's address taken from the packet in the dump too; control m43), and
          the window's files written without their own fsync, one syncfs after the window
          (control m44).
- [ ] **A new mark, 2026-12-11: a new game loads and its first real-time cutscene is drawn**
      (the author's screen run, hot of the same day with `--allow-tess` by a wrapper; tessellated draws
      of title F ran on the board for the first time, 62 log lines about them and no stop).
      The run then ends at **`sceAjmBatchStart`: an ATRAC9 initialize job with block
      configuration 7 (dual mono vibration, ATRAC9 v3.03), instance 0x4001, thread
      "AudioDecodeThread"** (`system/libs/ajm.c` `at9_initialize`, the stop by name of
      `research/libSceAjm-spec/behaviour-codecs.md`, "Initialize" 3): LibAtrac9 decodes neither 6
      nor 7. It is the pad's haptics stream, not the game's sound: the other ATRAC9 instances of
      the run (block configurations 0 and 2) and two Opus ones decode. libSceAjm is this track's
      (claim landed on 2026-12-08). Log in `private/` `run-20261211-author-launcher2.log`.
  - [ ] **Built 2026-12-11 (the author: "prossiga com a recomendação")**: configurations 6 / 7
        decode through vgmstream's ISC decoder (cd98dc3, `system/libs/vgm_atrac9/`, reversed by
        vgmstream from Sony's libSceSnds; LibAtrac9 keeps 0-5); `test_ajm` 254 checks, control
        m9 (17 bad). The PCM and the console's error codes are not measured; the PCM goes to the
        pad's vibration port as every type 6 output does (dropped: no audio to the pad yet).
        Reviewed PASS; the review's should-fixes in (262 checks, control m9 24 bad).
- [x] **IN GAME, 2026-12-11** (the author's screen run, hot of the same day, 216 s, left by Home): past
      the first cutscene into play; the pad's controls worked and the picture was right by the
      author's eye. Frame rate 24 to 40 fps (the author's HUD), the next step. Log in `private/`
      `run-20261211-author-ingame.log` (the run ended by Home: no end-of-run summary).
- [ ] **The frame rate in game (24-40 fps)**: measure first (the frame telemetry's CSV: CPU
      submit vs GPU time per frame; `--profile`), with the GPU clock read at the same time (the
      power track's), and the RE_Z rule against the cause's correction (remote6 8.9 ms against
      remote8 20.7 ms of GPU per frame in the menu). Seen in this log: the two async compute
      queues' buffers wait on the CPU for the graphics queue's labels, 12,353 holds averaging
      3.4 ms in the play part; whether they stall a frame is not measured.
  - [x] **Measured 2026-12-11** (the author's run to the first interaction with the scene, hot
        of the same day with `--perf-csv` by a wrapper, 7,496 frames in 200 s; `private/`
        `perf-ingame-20261211.csv`, `run-20261211-author-perf.log`): **GPU-bound**. Menus and
        light scenes: 60 fps, GPU 6.5-11 ms a frame. Play: 25-32 fps, the frame interval 35-40
        ms and the title's GPU time 31-38 ms a frame (0.85-0.96 of the interval); Ariel's extra
        GPU pass 0.1 ms. So the async compute holds on the CPU are not the limit; the GPU's
        work is. Open, in order: the GPU clock during play (asked of the power track); the cost
        of the RE_Z rule against the cause's correction (`PA_SC_MODE_CNTL_1`) in the same scene;
        then where the GPU time goes (per pass), against the PS5's GPU (36 CUs) and the
        BC-250's (24 CUs active, `docs/BOARD-FACTS`).
  - [x] **The clock found, 2026-12-11**: the ArielOS image sets 1000 MHz once at boot and never
        raises it (no governor; the power track, `os/README/hardware.md` "The GPU clock"; the SMU
        read 0x3e8 during the first run). Second run at 2000 MHz (`gpu-clock-set` with
        `ARIEL_GPU_CEIL=2000`, 1000 mV, the author's approval; 226 samples of the SMU set point
        all 0x7d0; `private/` `perf-ingame-2000-20261211.csv`, `clk-2000-20261211.log`): the
        same play part's GPU time 19-20 ms a frame against 31-38 at 1000 MHz (it scales with the
        clock); 40 fps, flips half at 1 vblank and half at 2 (a 20 ms frame misses 16.7 ms).
        Restored to 1000 MHz after the run. Open: the clock a title runs at is the power track's
        (the PS5's clock model); the remaining 20 ms against 16.7 for 60 fps: the RE_Z rule's
        cost against the cause's correction, then per-pass GPU time; 24 CUs here against 36.
  - [ ] **Headless measurements, 2026-12-11 evening** (pad control to a fixed spot: new game,
        cutscene skipped, standing at the start of the path; 2000 MHz; `private/`
        `perf-nav*.csv`, `run-nav*.log`, diagnostic build with an uncommitted
        `ARIEL_AGC_DIAG_CX` preamble override). GPU time a frame, p50 of 25 s:
        RE_Z rule (as shipped) 20.1 ms; RE_Z kept + `PA_SC_MODE_CNTL_1` with Mesa's three
        "always 1" bits 18.8-19.4 ms; + the default table's DB/CB GL2 cache policies 19.2; + its
        binner 19.5; all 16 public defaults that differed that day: the run stopped at load ("the
        GPU did not reach a cut in 2 s"). The register defaults are not the lever (within 1.3 ms).
        (The table was replaced on 2026-12-22, `PA_SC_MODE_CNTL_1` and the binner's value among
        the changes: the new ones wait for the board, `research/clean-room/agc-defaults.md`
        section 10.)
        **RE_Z kept + PA_SC_MODE_CNTL_1 stopped the same way twice more** in long runs (one
        during my debugfs wave reads, which then forced a GPU mode1 reset and a power cycle;
        one with nothing else running, after about 6 min): the cause's correction alone is not
        yet stable; the RE_Z rule ran clean in every run.
        GRBM_STATUS sampled at ~800k reads/s (Mesa gfx10.json fields; control: launcher idle 93 %
        GUI idle): in play the GPU is idle 19-20 % of the time, and while active the shaders
        are busy ~97 %. The frames come at a steady 23.3 ms (p10 22.8, p90 24.2), not at the
        19.3 ms of GPU work: about 4 ms a frame of GPU idle between frames. `--profile`:
        `sceAgcDriverSubmitDcb` takes 3.8 ms a call on average (176 calls in 5 s), Ariel's own
        cost in the title's submitting thread (the console's submit is a handover); the compute
        queues' CPU-carried waits hold about 4 ms each. Next: find which of the two delays the
        next frame (the submit's CPU walk of a 70k-dword buffer, or the CPU-carried waits) and
        measure it; removing it would give about 19.3 ms a frame (~50 fps); 60 fps needs the GPU
        work itself under 16.7 ms (the hardware: 24 CUs at 2.0 GHz against the PS5's 36 at up
        to 2.23).
  - [ ] **The title's dynamic resolution, 2026-12-11 night** (the author: on the PS5 the
        performance mode, ray tracing off, holds 60 fps with dynamic resolution). Temporary
        diagnostics, not committed (scratchpad `diag-stamps.patch`):
        - The title times its GPU work with 4 `COPY_DATA` from the GPU clock (src_sel 9) a
          graphics buffer, not with RELEASE_MEM timestamps. Read back: first to last of a frame
          2,213,536 ticks against Ariel's 22.25 ms for the part (99.5 MHz), frame to frame
          23.9 ms: the 100 MHz reference counter, right on this board. The PS5's rate is not
          established (AnyPS5 uses 100 MHz, an emulator's choice); the kernel reads Cyan
          Skillfish's SMUIO TSC at 100 MHz (`gfx_v10_0.c` `gfx_v10_0_get_gpu_clock_counter`).
        - The viewport scissors the title writes (`PA_SC_VPORT_SCISSOR_0_BR`, gfx10.json
          0x28254): from the title screen on, the scene passes are 1717x965 (and 1717x1931),
          constant through menus, loading and play: 0.894 (the square root of 0.8) of the
          1920x1080 output Ariel reports, not of the 3840x2160 display buffers. No change seen
          with load: the resolution does not move (at its floor, or not dynamic in this state).
          GPU time histograms (the author's runs): no pile-up under 16.7 ms; 1000 MHz exactly
          twice 2000 MHz.
        - So the frame's GPU work at an already low resolution is 19-20 ms at 2000 MHz.
        - **The stop "the GPU did not reach a cut in 2 s" also happened with the RE_Z rule as
          shipped** (nav12, buffer #10857 of 100,404 dwords, ARIEL_DIAG_STAMPS only): it is not
          the RE_Z-kept configuration's; 4 of 12 headless runs today, none of the author's 3.
        - **The output-resolution theory refuted** (the author asked how to prove it): with
          `sceVideoOutGetOutputStatus` answering class 2 (2160) instead of 1 (a temporary
          override; both values measured on a PS5, AnyPS5 PR 7814), the scene passes stay
          1717x965 / 1717x1931 at the title screen and at the play spot (nav16, 1000 MHz): the
          title's resolution does not follow the output class (1717x965 is also 0.447 of its
          3840x2160 display buffers). A 720p answer would very likely change nothing either; its
          value is not established anyway (no console measurement; Sony's guide lists Automatic,
          1440p, 2160p only). The first try of this run at 2000 MHz froze the whole board at the
          title screen (log ends at buffer ~1344; power cycle); cause unknown.
        - Seen on the way: on a measured PS5, `sceVideoOutGetResolutionStatus` gave 3840x2160
          at the 1080p setting too (AnyPS5 PR 7814, second-hand); Ariel answers 1920x1080 for
          class 1. Title F does not call it; to check in `research/libSceVideoOut-spec.md`.
  - [x] **A system FPS cap, proven 2026-12-11** (the author's idea; per title, chosen by the
        user, in an advanced area and the overlay, together with the CU control; owners: the
        power track for the mechanism, proposal and PS5-ALIGNMENT deviation, the UI track for the
        setting; both told). Temporary override forcing the console's own
        `sceVideoOutSetFlipRate` rate 1 (Ariel's flip worker, `videoout.c` ~2469): at 2000 MHz
        700 of 700 frames held exactly 2 vblanks, every flip 33.33 ms apart, the title's GPU
        19.8 ms a frame (nav18); at 1000 MHz the heavy part is ~39 ms of GPU: 24 fps, 2 and 3
        vblanks alternating (nav17). Power and temperature not judged (instantaneous readings
        swing 80-157 W).
  - [x] **36 CUs against 24, 2026-12-12, the same binary** (`ariel-run` of 2026-12-11 plus the
        diagnostic below; 36: the power track's batch image of the same day, WGP mask
        0x1f,0x0f,0x1f,0x0f; 24: main's image; the same headless spot, every run's frame looked
        at; p50 of the last 25 s, one run per point; `private/` `perf-`, `tele-`
        `cu24-1000`, `cu36b-1000`, `cu24c-2000`, `cu36-2000`):
        | CUs, clock | GPU ms a frame | frame interval | fps | hottest, mean power |
        |---|---|---|---|---|
        | 24, 1000 MHz | 34.8 | 37.6 ms | 25.9 | 64 C, 86 W |
        | 36, 1000 MHz | 25.5 | 28.3 ms | 33.8 | 63 C, 92 W |
        | 24, 2000 MHz | 20.1 | 22.9 ms | 40.5 | 74 C, 129 W |
        | 36, 2000 MHz | 16.1 (p90 16.9) | 18.9 ms | 49.6 | 76 C, 141 W |
        GPU time -27 % at 1000 MHz and -20 % at 2000; fps +30 % and +22 %. Limit: the launcher
        was running in the 24-CU runs only (it does not start at 36 CUs) and used 3 % of the GPU
        (its `drm-engine-gfx` time over 71 s), so up to about 3 points of each gain may be its.
        The gain is smaller at 2000 MHz: part of the frame does not scale with the CUs or the
        clock (memory is the guess, not shown). The 2026-12-11 commit itself: the interval at 24 CUs, 2000 MHz
        went from 24.1-24.2 ms (nav9, 10, 13) to 22.9 with the same GPU time. 60 fps still needs
        the ~2.8 ms between the GPU time and the interval, and margin under 16.7 ms.
        Not used: `cu24-2000` stopped before the spot ("the GPU did not reach a cut in 2 s",
        buffer #11001, the known stop: 24 CUs, 2000 MHz; 1 of 6 runs that passed the load today,
        none of the 2 at 36 CUs, too few to compare), and `cu24b-2000` stayed in the game mode
        menu (22.1-22.6 ms there): a headless run's frame must be looked at before its numbers
        are used. nav11 and nav14 (22.2-22.3 ms) may be that menu too, not checked.
  - [x] **The NGG blobs' late alloc at 36 CUs**: Ariel's own blobs carried the 24-CU value
        (RSRC4_GS 0x0018ffff; 36 CUs give 0x0020ffff) and `ariel_vs_init()` refused them: title F
        stopped at load (the DCC decompress pass, buffer #10) and the launcher did not start. The
        comparison above used a diagnostic, not committed. Corrected by the power track
        (`sdk/PROPOSAL-ngg-late-alloc.md`, 2026-12-12; not on `main` yet).
  - [x] **Title F with that correction at 36 CUs, no diagnostic and no hot swap, 2026-12-12**
        (batch image of 2026-12-12 16:16 = main + power + title-f of 2026-12-12 14:50; the launcher running, as in the
        24-CU runs; frames looked at; `private/` `smoke36b-1000`, `smoke36-2000`): past the load,
        the picture right at the spot, no stop in the 3 runs. GPU 26.7 ms a frame and 32.2 fps at
        1000 MHz (64 C, 93 W); 16.1 ms and 48.4 fps at 2000 (75 C, 115 W). **With the launcher
        running on both sides, 36 CUs against 24: GPU time -23 % and fps +24 % at 1000 MHz, -20 %
        and +20 % at 2000.** The launcher used 3.6-3.8 % of the GPU.
        Not used: `smoke36-1000`, which stayed in the game mode menu (the fourth Cross is
        sometimes lost; the screen is now checked before the cutscene).
- [ ] Class A lots in the order the board run shows them
