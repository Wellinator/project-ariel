# History: Part III, course and steps 1 to 5 (2026-11-07 to 2026-11-08)

Part of the history record: see [`docs/HISTORY.md`](../HISTORY.md) (the index).

## Part III, course and steps 1 to 5 (2026-11-07 to 2026-11-08)

- [x] Course: Ariel's own loader opens the executable (no relinker), `docs/DECISIONS.md` 2026-11-07
- [x] Step 1: one address for the CPU and the GPU, anywhere in the user space (`tests/loader/same_va`,
      **`20261107-131942-part3` 12/12**); the SDK compiled `-fPIE`
- [x] Proposal step 2: the title's TLS fits the loader's own static block (`tests/loader/tls_layout`, PC and
      **`20261107-134034-part3`**, control seen)
- [x] `sdk/PROPOSAL-title-loader.md` approved 2026-11-07 (all recommended options)
- [x] Step 3: `ariel-run` loading only (`system/loader/`): both titles load, relocate and bind,
      **`20261107-140524-system` 4/4**, wrong-base control seen; libSceLibcInternal (35 + 3 data) is Ariel's too
- [~] Step 4: `ariel-run --until-trap` runs each title's `libc.prx` init on the board, stopping at the first
      missing function (**`20261107-141340-system` 8/8**). Written since, in call order: the application heap
      API, the sanitizer replace tables, `sceKernelIsAddressSanitizerEnabled`, the `__stack_chk_guard` object
      (`system/check_nids.py` checks every NID against its name). Now stopping at: A `sceLibcHeapGetTraceInfo`,
      B `scePthreadMutexattrInit` (the pthread object model next, from the spec). Then `sceLibcHeapGetTraceInfo`
      and `sceKernelGetDirectMemorySize` (9,459 MiB, `20261107-142506-system`); direct memory allocate / map /
      range names (`system/libs/kernel_direct.c`: BO runs, VRAM then GTT, the same VA for CPU and GPU):
      **title A's executable maps its 256 MiB heap at 0x200000000 for the CPU and the GPU and names it
      `dlmalloc_extra`** (`20261107-142839-system`). Then the whole pthread sync-object group, 55 exports
      (`system/libs/pthread_sync.c`: mutexes / attrs, conds, rwlocks, keys, once, both spellings; board-free
      `system/test_sync`, 75 expectations + control, in `make -C system check`): A now stops at `clock_gettime`
      (`libc.prx+0x6e93a`), B at `sceKernelMapNamedFlexibleMemory` (`libc.prx+0xb119`) (`20261107-143704-system`).
      Then `__error` (a per-thread FreeBSD errno at the bottom of the loader's TLS block), `clock_gettime` /
      `sceKernelClockGettime` / `gettimeofday` / `sceKernelGettimeofday` (`system/libs/kernel_time.c`), flexible
      memory (`sceKernelMapNamedFlexibleMemory` / `...Internal`; B maps its 20 MiB `SceLibcHeap`), and a loader fix
      (protections per page as the union of the segments touching it: A's read-only dynamic data shared the last
      `.bss` page). **`20261107-144409-system` 8/8**: both titles' `libc.prx` init now ends at the first thread
      call, `scePthreadAttrInit` (A `libc.prx+0xca018`, B `+0xbed58`). Then the threads group, 37 functions
      (`system/libs/pthread_thread.c`: attributes, create / join / detach / exit, names, affinity applied,
      priority recorded, the thread-exit destructor hooks, `__tls_get_addr`; board-free `system/test_threads`,
      89 expectations + control). **`20261107-151344-system`**: both titles' `libc.prx` init returns; A stops in
      `libSceNpCppWebApi.prx`'s `DT_INIT` at `__cxa_atexit` (libSceLibcInternal), **B enters its executable's
      entry** and stops at `sceAudioOutInit` (`eboot.bin+0x15cfb57`). Then libSceLibcInternal as a second
      instance of the title's `libc.prx` (`docs/DECISIONS.md`): **`20261107-152002-system` 8/8, every `DT_INIT` of
      title A returns and A enters its entry**, stopping at `sceSysmoduleLoadModule` (`eboot.bin+0x64`)
  - [x] One title at a time (the author, 2026-11-07): title A first, B parked at `sceAudioOutInit`
  - [~] Title A's executable: `sceSysmoduleLoadModule` / `IsLoaded` / `UnloadModule`, `sceKernelReserveVirtualRange`,
        `sceKernelVirtualQuery` (**`20261107-152544-system`**); `sceKernelDirectMemoryQuery`, process time (TSC
        3.194 GHz measured), sleeps, `_write`, operation mode / Trinity / GPO: **title A prints its first output**
        (`20261107-153323-system`); files (mounts, `/app0` read only, open / close / read / lseek / stat, board-free
        `system/test_files` 40 + control), `sceKernelLoadStartModule` (runtime load with rebinding): **A loads
        `PS5Util.prx` and `Il2CppUserAssemblies.prx`, maps its pools and creates its first thread**
        (`20261107-154220-system`); `sceKernelSyncOnAddressWait` / `Wait32` / `Wait64` / `Wake` (board-free
        `system/test_soa` 14 + control): **13 helper threads run** (`20261107-154533-system`); now stopping at
        `scePadInit` (libScePad, the first library outside libkernel)
  - [x] libScePad for title A: the specification (`research/libScePad-spec.md`, 20 functions of A and B, the
        unnamed `6ncge5+l5Qs` is `scePadClose`; 7 served from the SDK pad, 13 stubs with AnyPS5's checks);
        `system/libs/pad.c` (board-free `system/test_pad`, 111 checks + control): **`20261107-160755-system`**,
        `scePadInit` returns; A stops at `sceMouseInit` (libSceMouse, `eboot.bin+0x16a8303`)
  - [ ] libScePad's open points at A's call sites (`research/libScePad-spec.md`, end): a second open, a
        disconnected pad's record, touch pad 0 x 0 (the record's size is settled: 28 bytes)
  - [x] libSceMouse as a stub, no mouse (the author, 2026-11-07; `research/libSceMouse-stub.md`, `system/libs/mouse.c`):
        **`20261107-161405-system`**, A stops at `sceUserServiceInitialize` (`eboot.bin+0x16a8311`)
  - [ ] A real mouse on evdev (an SDK input proposal first) when a title needs one
  - [x] libSceUserService (`research/libSceUserService-spec.md`, `system/libs/user_service.c`, board-free
        `system/test_user` 48 + control): one user `0x10000000` "Player", the PS5's measured defaults;
        **`20261107-161916-system`**, A calls 12 of the 14 and stops at `sceNpGetAccountIdA`
        (libSceNpManager, `eboot.bin+0x16a81f6`)
  - [x] libSceNpManager offline (`research/libSceNpManager-spec.md`, `system/libs/np_manager.c`): the
        executable's 4; **`20261107-162520-system`**: A opens the pad (handle 1) and the special port,
        settles the pad information record at 28 bytes, stops at `sceKernelMkdir` (`eboot.bin+0x16b0b6a`)
  - [ ] `PSN.prx`'s 12 more libSceNpManager functions (state callbacks) when the module loads
  - [x] `sceKernelMkdir` / `mkdir` and the writable `/data` (and `/download0` when declared), outside the
        dump: **`20261107-163246-system`**, A's mkdir is for `/devlog/app/debug.log` (a dev log; it goes on
        without it) and A stops at `sceAppContentInitialize` (`eboot.bin+0x1697c99`)
  - [ ] `stat("/")` answers ENOENT; the PS5's answer for the root is open (AnyPS5's succeeds)
  - [x] libSceAppContent (`research/libSceAppContent-spec.md`, `system/libs/app_content.c`): no add-ons,
        `/temp0` beside `/data`; **`20261107-163912-system`**, A mounts `/temp0` and stops at
        `sceCommonDialogInitialize` (libSceCommonDialog, `eboot.bin+0x1697ec6`)
  - [x] libSceCommonDialog (`sceCommonDialogInitialize`: 0, then `0x80B80002`, per a PS5 log):
        **`20261107-164333-system`**, A stops at libScePosix `fstat` (`mqQMh1zPPT8`, unnamed in the tables,
        hash-confirmed) from `Il2cppUserAssemblies.prx+0x249f70`
  - [x] POSIX `fstat` and `lseek` under libScePosix: **`20261107-164635-system`**, IL2CPP reads
        `global-metadata.dat` whole and stops at libkernel `Ru36fiTtJzA` (unnamed) from
        `Il2cppUserAssemblies.prx+0x2b6926`
  - [x] Threads: `scePthreadAttrGetstackaddr`/`Getstacksize` (+ `Getstack`, `Getguardsize`), POSIX
        `pthread_attr_init`/`destroy`/`setstacksize`, `pthread_detach`, `scePthreadGetthreadid`; sync:
        `scePthreadCondattrInit`/`Destroy`, POSIX `pthread_mutex_trylock` (test_threads 123, test_sync 86):
        **`20261107-170511-system`**, IL2CPP reads the main thread's stack bounds and stops at
        `sceKernelDlsym` from `Il2cppUserAssemblies.prx+0x2b6fa8`
  - [x] `sceKernelDlsym` (name -> NID by Ariel's SHA-1, `test_nid` 969 rows): **`20261107-171041-system`**,
        `scriptingGetMem` is exported by nothing (ESRCH, IL2CPP keeps its default); IL2CPP makes its
        `suspendCond` with a condattr and stops at `sceKernelCreateEventFlag` (`Il2cppUserAssemblies.prx+0x2b6a50`)
  - [x] Event flags and semaphores (`kernel_sync.c`, test_ksync 86): **`20261107-171554-system`**, IL2CPP
        creates `resumeEvent` and its suspend/resume semaphores and stops at `libkernel_unity:WkwEd3N7w0Y`
        (unnamed) from `PS5Util.prx+0x1f3`
  - [x] Exception handlers (`libkernel_unity` Install/Raise + Remove, `kernel_exception.c`,
        `research/libkernel-spec/exceptions.md`; test_ksync 113): **`20261107-172349-system`**, the GC
        installs its signal-30 handler and `libc.prx+0x53f6b` stops at `_sigprocmask` (`6xVpy0Fdq+I`)
  - [x] `_sigprocmask` / `sigprocmask` / `pthread_sigmask` (per-thread FreeBSD mask, recorded;
        `kernel_signal.c`, test_threads 137): **`20261107-173019-system`**, IL2CPP finishes its start, the Unity
        player creates 45 threads (job workers, `Loading.AsyncRead`, `BatchDeleteObjects`...), opens
        `/app0/Media/RuntimeInitializeOnLoads.json` and stops at `sceKernelAprResolveFilepathsToIdsAndFileSizes`
        (`eboot.bin+0x39d14e`)
  - [x] APR file ids (`kernel_apr.c`, `research/libkernel-spec/apr.md`, test_files 102):
        **`20261107-173358-system`**, `RuntimeInitializeOnLoads.json` resolved to id 0, stops at libSceAmpr
        `sceAmprCommandBufferConstructor` (`eboot.bin+0x39d0ee`)
  - [x] libSceAmpr (5 functions) + APR submission and wait (`ampr.c`, `kernel_apr.c`; test_files 121):
        **`20261107-173800-system`**, A binds a 1 MiB command buffer and stops at `sceKernelIsStack`
        (`eboot.bin+0x16b00f2`) before its first submission
  - [x] `sceKernelIsStack` (pthread_thread.c, test_threads 143): **`20261107-174007-system`**, APR runs on the
        board (RuntimeInitializeOnLoads.json and ScriptingAssemblies.json read by command buffer, ids 1-2) and A
        stops at `sceKernelMprotect` (`eboot.bin+0x3a4921`)
  - [x] `sceKernelMprotect` (kernel_direct.c): **`20261107-174200-system`**, two calls on a loaded module's image
        (0x12 then 0x11: read/write and read-only, both with GPU read) and A reaches the GPU: libSceAgc
        `sceAgcInit_0090` (`eboot.bin+0x3a495e`). The end of step 4 is near
  - [~] Step 5, the graphics libraries up to the first frame: **approved 2026-11-07** (`sdk/PROPOSAL-agc-runtime.md`:
        libSceAgc writing real gfx10 packets, the title's buffers submitted at their own addresses, eq events at
        fences, VideoOut over the SDK's display, module images on mprotect; `research/libSceAgc-spec.md`)
    - [x] `sceAgcInit_0090`, `GetRegisterDefaults2` / `...Internal` (version 13 = the v11 tables,
          `agc.c`; the data rewritten 2026-12-22, `research/clean-room/agc-defaults.md`; test_agc
          27), `GetIsTrinityMode`: **`20261107-180322-system`**, A stops at libSceVideoOut
          `sceVideoOutOpen` (`eboot.bin+0xadc9f9`)
    - [x] libSceVideoOut `sceVideoOutOpen` (handle = bus + 1) and `sceVideoOutGetOutputStatus` (the board's monitor read
          without taking the display: 2560x1080 -> resolution 1, SDR; `videoout.c`, test_videoout 23,
          `research/libSceVideoOut-spec.md`): **`20261107-181117-system`**, A stops at `sceKernelCreateEqueue`
          (`eboot.bin+0xadd511`): the equeue group (sync.md) is next, as the order in the proposal has it
    - [x] `sceVideoOutAddFlipEvent`, `IsOutputSupported`, `IsFlipPending`, `GetFlipStatus`, `SetFlipRate` (test_videoout 63):
          **`20261107-182421-system`**, A submits a flip before registering buffers: `sceVideoOutSubmitFlip`
          (`eboot.bin+0x1719d2b`)
    - [x] `SubmitFlip` (a flip queue per port, the headless vblank clock), `SetBufferAttribute2`, `RegisterBuffers2`,
          `ConfigureOutput` (test_videoout 96): **`20261107-183107-system`**, A registers 3 tiled DCC 1920x1080
          buffers and stops at libSceSaveData `sceSaveDataInitialize3` (`eboot.bin+0x1721d94`)
    - [ ] The scanout of the title's tiled DCC buffers (pixel format 0x8000000022000000, DCC control 0x48): a board
          test of what the display engine takes (AMD modifier with DCC), then the KMS path of VideoOut (author's window)
    - [x] The open register-default values (public CB_DCC_CONTROL / DB_EQAA, version 13's internal
          RSRC4_GS / _HS): closed 2026-12-22, every value has a source or a reason
          (`research/clean-room/agc-defaults.md`)
    - [ ] Module images GPU-visible on `sceKernelMprotect` with GPU bits (option 5A; today "0 mapping records")
  - [ ] Raised-exception deferral in pthread_sync.c and the other libraries' locked sections
        (exceptions.md, "Open"); fault delivery (4, 8, 10, 11) to the title's handler
  - [x] Event queues and user events (sync.md; `kernel_equeue.c`, test_equeue 55, with an internal API for
        Ariel's producers): **`20261107-181539-system`**, A creates "eq to wait flip" and stops at
        libSceVideoOut `sceVideoOutAddFlipEvent` (`eboot.bin+0xadd548`)
  - [x] libSceSaveData `sceSaveDataInitialize3` and the save-data memory (Setup / Get / Set / Sync, `savedata.c`,
        test_savedata 29, `research/libSceSaveData-spec.md`): **`20261107-183724-system`**, A sets up a 4,096,000-byte
        blob and stops at libSceSystemService `sceSystemServiceGetHdrToneMapLuminance` (`eboot.bin+0x1719f38`)
  - [ ] Writable mount `/savedata<N>` with libSceSaveData (Mount3 / Umount2, when a title calls them); `getdents` supplied 2026-11-08
  - [x] libSceSystemService, 19 of the 20 imports (`system_service.c`, test_system_service 33,
        `research/libSceSystemService-spec.md`; LoadExec stays a trap): **`20261107-184109-system`**, A creates
        "Eop Event Queue GfxDeviceAgc" and stops at libSceAgcDriver `sceAgcDriverAddEqEvent` (`eboot.bin+0x11e57a7`)
  - [ ] The system settings a title reads (language, date and time formats) from the launcher's Settings
  - [x] libSceAgcDriver end-of-pipe events (AddEqEvent / DeleteEqEvent / GetEqContextId / GetEqEventType,
        `agc_driver.c`, test_agc_driver 15, `research/libSceAgcDriver-spec/events-and-rings.md`) and VideoOut window margins:
        **`20261107-184505-system`**, A writes its first packet: libSceAgc `sceAgcCbReleaseMem` (`eboot.bin+0x3a5825`)
  - [x] libSceAgc command buffer allocation (cursors, reserved dwords, the title's callback) and
        `sceAgcCbReleaseMem` (`agc_cb.c`, test_agc_cb 34 against a console's words, prosper's oracle):
        **`20261107-185458-system`**, A goes on to `sceAgcDcbAcquireMem` (`eboot.bin+0x3ac9e1`)
  - [x] `sceAgcDcbAcquireMem` (`agc_cb.c`, test_agc_cb 51, against a console's words):
        **`20261107-190125-system`**, A goes on to `sceAgcCreateShader` (`eboot.bin+0x11b5faa`), its first shader
  - [x] `sceAgcCreateShader` (`agc_shader.c`, test_agc_shader 22): **`20261107-190618-system`**, A's first
        shader (type 2, 288 bytes) is created; A goes on to `sceAgcCreatePrimState` (`eboot.bin+0x11ea485`)
  - [ ] Shader code visible to the GPU where the title put it (option 5A; also module images)
  - [x] `sceAgcCreatePrimState` and the shader halves (types 4-7) (`agc_shader.c`, test_agc_shader 44):
        **`20261107-191530-system`**, 52 shaders and 3 primitive states; A goes on to libSceAgcDriver
        `sceAgcDriverSetTFRing` (`eboot.bin+0x11aed39`)
  - [x] libSceAgcDriver `sceAgcDriverSetTFRing` and `sceAgcDriverSetHsOffchipParam` (recorded; test_agc_driver 24):
        **`20261107-192200-system`**, A goes on to audio: libSceAjm `sceAjmInitialize` (`eboot.bin+0x1bea45b`)
  - [x] libSceAjm contexts, modules, instances (`ajm.c`, test_ajm 25, `research/libSceAjm-spec.md`):
        **`20261107-192604-system`**, A registers ATRAC9 and goes on to libSceAudioOut2 `sceAudioOut2Initialize`
        (`eboot.bin+0x1bfe56a`)
  - [x] libSceAudioOut2 over the SDK's audio port (`audio_out2.c`, test_audio_out2 62,
        `research/libSceAudioOut2-spec.md`; no SDK API change, the author's choice 2026-11-07):
        **`20261107-194718-system`** (`run-a` now takes the device from PipeWire with `with_audio_device.sh`):
        A's FMOD thread pushes 256-frame grains from a stereo float port to the SDK port on `0,3`, and A goes
        on to libSceRtc `18B2NS1y9UU` (name not known) from `Il2cppUserAssemblies.prx+0x299db0`
  - [x] libSceRtc `18B2NS1y9UU` = `sceRtcGetCurrentTick` (hash-named; `rtc.c`, test_rtc 5,
        `research/libSceRtc-spec.md`): **`20261107-195359-system`**, A goes on to libkernel
        `sceKernelGetModuleInfoForUnwind` from `libc.prx+0x3715c` (a C++ exception being unwound)
  - [x] The exception's cause: a fixed `sceKernelReserveVirtualRange` over the title's own mapping was
        refused (A's heap gives a block's pages back that way). Now it replaces the mappings, as FreeBSD's
        MAP_FIXED and AnyPS5 do (`kernel_direct.c`, board test `direct` 13/13 with a control):
        **`20261107-195901-system`**, no exception; A goes on to `sceKernelCheckedReleaseDirectMemory`
        (`eboot.bin+0x1b18003`)
  - [x] C++ exceptions (IL2CPP throws managed ones as C++): `sceKernelGetModuleInfoForUnwind`,
        `sceSysmoduleGetModuleInfoForUnwind`, `_is_signal_return` (`kernel_unwind.c`, test_unwind 23; Ariel's
        own frames answered with the host image's call-frame information, empty name as the console's
        system modules), and a lock over libkernel's memory tables (two threads' allocations raced,
        `20261107-200635-system`): **`20261107-201605-system`**, A's exception is caught; A goes on to load
        system modules for its `PSN.prx` plug-in and stops at libSceJson2 `cK6bYHf-Q5E` (name not known)
  - [x] libSceJson2, the 27 functions PSN.prx imports (`json2.c`, test_json2 48,
        `research/libSceJson2-spec.md`; C++ objects in the title's memory, sizes from AnyPS5's firmware
        reading, memory from the title's MemAllocator): **`20261107-202913-system`**, PSN.prx builds its
        Initializer / MemAllocator / InitParameter2 and stops at libSceNet `sceNetPoolCreate`
        (`PSN.prx+0x2ed01`), before `initialize`
  - [x] PSN.prx's network initialisers, NP offline (author's decision): `sceNetPoolCreate`, `sceSslInit`,
        `sceHttp2Init`, `sceNpWebApi2Initialize` (`net.c`, `ssl.c`, `http2.c`, `np_web_api2.c`, test_net 15,
        `research/libSce{Net,Ssl,Http2,NpWebApi2}-spec.md`; ids from 1, Http2's measured refusals):
        **`20261107-203606-system`**, the title's `libSceNpCppWebApi.prx` initialises libSceJson2 on the board;
        A goes on to libSceNpGameIntent `sceNpGameIntentInitialize` (`PSN.prx+0x5ff1`)
  - [x] libSceNpGameIntent, the 4 PSN.prx imports (`np_game_intent.c`, test_np_game_intent 17,
        `research/libSceNpGameIntent-spec.md`; offline no intent arrives; 13.42 traces for the refusals):
        **`20261107-204445-system`**, A goes on to libSceGameUpdate `YJtKLttI9fM` (`PSN.prx+0xc3ec`)
  - [x] libSceGameUpdate, the 6 PSN.prx imports (`game_update.c`, test_game_update 29,
        `research/libSceGameUpdate-spec.md`; offline every check answers "no update"):
        **`20261107-204729-system`**, A goes on to libSceNpEntitlementAccess
        `sceNpEntitlementAccessInitialize` (`PSN.prx+0x5832`)
  - [x] libSceNpEntitlementAccess, the 19 PSN.prx imports (`np_entitlement_access.c`,
        test_np_entitlement_access 20, `research/libSceNpEntitlementAccess-spec.md`; SKU full, no add-on
        installed, server requests signed out): **`20261107-205016-system`**, A goes on to
        libSceNpSessionSignaling `ysmw6J-P8Ak` (`PSN.prx+0x1edd2`)
  - [x] libSceNpSessionSignaling, the 11 PSN.prx imports (`np_session_signaling.c`,
        test_np_session_signaling 27, `research/libSceNpSessionSignaling-spec.md`; contexts, no connection
        offline): **`20261107-205307-system`**, `PSN_PrxInitialize` returns; A starts its plug-ins' event
        handlers and save-data threads and stops at libSceNpUniversalDataSystem
        `sceNpUniversalDataSystemInitialize` (`PSN.prx+0x28bac`)
  - [x] libSceNpUniversalDataSystem, the 39 PSN.prx imports (`np_uds.c`, test_np_uds 32,
        `research/libSceNpUniversalDataSystem-spec.md`; AnyPS5's event model, posted events logged, trophy
        events recognised): **`20261107-205846-system`**, A goes on to libSceNpTrophy2 `sUXGfNMalIo`
        (`PSN.prx+0x26947`)
  - [x] libSceNpTrophy2 first stage, the 15 PSN.prx imports (`np_trophy2.c`, test_np_trophy2 15,
        `research/libSceNpTrophy2-spec.md`; contexts, handles, callback, list; the data queries stop the run):
        **`20261107-210156-system`**, PSN.prx done; A loads `CommonDialog.prx`, configures video out, calls
        `sceSystemServiceHideSplashScreen` and stops at libSceIme `sceImeKeyboardOpen` (`eboot.bin+0x171c9a1`)
  - [x] libSceIme, the 5 keyboard calls of A's eboot (`ime.c`, test_ime 18, `research/libSceIme-spec.md`; no
        keyboard device: open, no resource, no events): **`20261107-210449-system`**, A reads pads and mouse
        each frame, loads its Addressables catalog and stops at libSceNpManager `sceNpCheckCallback`
        (`Il2cppUserAssemblies.prx+0x2ea019c`)
  - [x] libSceNpManager, PSN.prx's 12 (`np_manager.c`, in test_user 87, `research/libSceNpManager-spec.md`;
        state callbacks delivered once by sceNpCheckCallback, signed out): **`20261107-210910-system`**, A creates
        55 shaders and stops at libSceAgc `sceAgcCreateInterpolantMapping_10000` (`eboot.bin+0x11b0f87`)
  - [x] `sceAgcCreateInterpolantMapping_10000` (`agc_shader.c`, test_agc_shader 56; OpenAGC's rules and
        offsets `0x10000000 + n`, AnyPS5's differences recorded in `research/libSceAgc-spec.md`):
        **`20261107-212036-system`**, A's first mapping (one input, slot 0); A goes on to libSceAgc
        `sceAgcDcbSetCxRegistersIndirect` (`eboot.bin+0x11d6d8a`)
  - [x] `sceAgcDcbSetCxRegistersIndirect` = LOAD_CONTEXT_REG_INDEX offset_and_data (AMD PAL; the console's
        words, prosper; test_agc_cb 60), measured on the board first (`tri_uv_test --load-pairs`,
        **`20261107-213039-phase3`**, the control seen); the interpolant offsets moved to `0x191 + n` (the
        board's CP reads the array as it lies): **`20261107-213522-system`**, A goes on to
        `sceAgcDcbSetShRegistersIndirect` (`eboot.bin+0x11d7216`)
  - [x] `sceAgcDcbSetShRegistersIndirect` / `SetUcRegistersIndirect` = LOAD_SH_REG_INDEX / LOAD_UCONFIG_REG_INDEX
        offset_and_data (test_agc_cb 62), each measured first (`tri_uv_test --load-sh-pairs`,
        **`20261107-213931-phase3`**; `--load-uc-pairs`, VGT_PRIMITIVE_TYPE, **`20261107-214309-phase3`**):
        **`20261107-214418-system`**, A goes on to `sceAgcCbSetShRegisterRangeDirect` (`eboot.bin+0x3a5702`)
  - [x] `sceAgcCbSetShRegisterRangeDirect` = SET_SH_REG (test_agc_cb 68, the console's row): **`20261107-214735-system`**,
        A sets COMPUTE_USER_DATA_0-7 and goes on to `sceAgcCbDispatch` (`eboot.bin+0x11d7628`), its first dispatch
  - [x] `sceAgcCbDispatch` = DISPATCH_DIRECT as the console (no SHADER_TYPE bit; test_agc_cb 72), measured first
        (`agc_cs --console-dispatch`, **`20261107-215103-part2`**; USE_THREAD_DIMENSIONS counts threads):
        **`20261107-215225-system`**, A records its first dispatch and goes on to `sceAgcDcbPushMarker`
        (`eboot.bin+0x11d7253`)
  - [x] `sceAgcDcbPushMarker` (a NOP with the text: the console's words not known) / `sceAgcDcbPopMarker` (the
        console's SET_UCONFIG_REG of SQ_THREAD_TRACE_USERDATA_2, harmless on the board, **`20261107-215626-part2`**;
        test_agc_cb 79): **`20261107-215652-system`**, A pushes "Sync" and goes on to `sceAgcDcbEventWrite`
        (`eboot.bin+0x3ad9e1`)
  - [x] `sceAgcDcbEventWrite` (the console's two dwords; index 4 on the partial flushes, mesa and AnyPS5;
        0x38/0x39 stop; test_agc_cb 89): **`20261107-220844-system`**, A writes PS_PARTIAL_FLUSH and stops
        in `sceAgcDcbAcquireMem` on cbDbOp `0x7fc0` (bits no console row covers)
  - [x] `sceAgcDcbAcquireMem` with CB0-7 + DB DEST_BASE_ENA (`0x7fc0`; CB1, 2, 5, 6 untried by the oracle,
        kept as PAL groups them) and size `~0` from `0x100` (the console's whole-range words), board
        `agc_cs --title-sync` **`20261107-221221-part2`**; test_agc_cb 95: **`20261107-221359-system`**, A
        records two more dispatches and its graphics state, stops at `sceAgcDcbSetIndexSize_0600`
        (`eboot.bin+0x11d6f29`)
  - [ ] Oracle rows to confirm two level-2 readings of `sceAgcDcbAcquireMem`: cbDbOp bits 7, 8, 11, 12 and
        size `~0` (prosper, when a console run is available)
  - [x] `sceAgcDcbSetIndexSize_0600` (the console's SET_UCONFIG_REG_INDEX of VGT_INDEX_TYPE; object id
        and type 3 stop; test_agc_cb 100): **`20261107-221736-system`**, A sets 16-bit indices and goes on
        to `sceAgcDcbSetNumInstances` (`eboot.bin+0x11d757d`). Open: the console's REQ_PATH (bit 10),
        which RADV does not write, is judged at the first indexed draw
  - [x] `sceAgcDcbSetNumInstances` (the console's NUM_INSTANCES, RADV's packet; test_agc_cb 104):
        **`20261107-221950-system`**, A sets 1 instance and goes on to `sceAgcDcbDrawIndex`
        (`eboot.bin+0x11d711a`), its first draw
  - [x] `sceAgcDcbDrawIndex` (the console's DRAW_INDEX_2, RADV's order; NOT_EOP from modifier bit 8,
        AnyPS5; bits above 31 stop; test_agc_cb 110): **`20261107-222229-system`**, A records its first
        draw (6 indices), syncs (CS/PS_PARTIAL_FLUSH, FLUSH_AND_INV_CB_META) and calls libSceAgc
        `LtTouSCZjHM` (name not known, `eboot.bin+0x3addf5`)
  - [x] `sceAgcCbNop` (`LtTouSCZjHM`; size 1 the console's PKT3_NOP_PAD, n a NOP of n dwords; test_agc_cb
        116): **`20261107-222505-system`**, A pads 10 dwords and goes on to `sceAgcDcbWriteData`
        (`eboot.bin+0x3ade24`)
  - [x] `sceAgcDcbWriteData` (no console words; PAL's layout, AnyPS5's mapping; dst_sel TC_L2 measured,
        `agc_cs --label-write` / `--label-control` **`20261107-223021-part2`**; test_agc_cb 128):
        **`20261107-223137-system`**, A builds its fence (label write, release, wait, null addresses)
        and goes on to `sceAgcDcbWaitRegMem` (`eboot.bin+0x3ade7c`)
  - [x] `sceAgcDcbWaitRegMem` (the console's 16-dword frame for size 1; size 0 AnyPS5's, level 2;
        test_agc_cb 139): **`20261107-223458-system`**, A's 32-bit wait for its label, then
        `sceAgcGetDataPacketPayloadAddress_0090` (`eboot.bin+0x3adec2`)
  - [x] `sceAgcGetDataPacketPayloadAddress_0090` (type 0 at `cmd + 2`, prosper's measured reading,
        level 2; AnyPS5 says `cmd + 1`) and the three fence patches
        (`WriteDataPatchSetAddressOrOffset`, `WaitRegMemPatchAddress`,
        `QueueEndOfPipeActionPatchAddress`; test_agc_cb 156):
        **`20261108-062605-system`**, A's fence patched, then another dispatch and
        `sceAgcSuspendPoint` (`eboot.bin+0x11b3e38`)
  - [x] `sceAgcSuspendPoint` (answers 0, no suspend in Ariel): **`20261108-062906-system`**, a
        timestamp release, then `sceAgcDcbSetFlip` (`eboot.bin+0x11b3f8a`)
  - [x] `sceAgcDcbSetFlip` (Ariel's 7-dword NOP, `agc_private.h`; a closed port's null as the
        console; test_agc_cb 170): **`20261108-063307-system`**, buffer 0 mode 3, then
        `sceAgcDriverSubmitDcb` (`eboot.bin+0x3a539f`), the first submission
  - [x] `sceAgcDriverSubmitDcb`, first step: walk and check (address 0, GPU visibility of the
        buffer, arrays and index buffer, register offsets, opcodes, the flip; `agc_submit.c`,
        test_agc_submit 11): **`20261108-063906-system`**, title A's first buffer (298 dwords,
        49 packets) passes
  - [x] An IB at 16 mod 32 bytes, 7 dwords, as the second IB of a submission runs to its last dword
        (`agc_cs --odd-ib` / `--odd-ib-control`, **`20261108-064341-part2`**)
  - [x] `sdk/PROPOSAL-title-submit.md` (approved 2026-11-08, "prossiga": 1A, 2A, 3A):
        `ariel_cmd_gfx_system_preamble()` in the SDK, `ariel_cmd_gfx_default_state()` unchanged word
        for word
  - [x] `sceAgcDriverSubmitDcb`, the GPU (`agc_submit.c`, `agc_submit_gpu.c`; test_agc_submit 15,
        board `submit` 20, **`20261108-072039-system`**): one submission per buffer, the preamble,
        the runs where they lie, a mark after each flip and interrupt release, the flip and the eq
        event at the marks; the compute half of RADV's preamble; the whole GDS in the BO list;
        the trace (`run-a-trace`). **`20261108-074607-system`: title A's first buffer ran on the
        GPU** (6 IBs, 214 us, no kernel message), then `sceAgcDcbResetQueue` (`eboot.bin+0x11b412d`)
  - [x] libSceAgc `sceAgcDcbResetQueue` (`agc_cb.c`, the console's 13 dwords; test_agc_cb 177;
        `agc_cs --reset-queue` **`20261108-080230-part2`**): **`20261108-080302-system`**, the
        title enters its main loop, then libSceVideoOut `sceVideoOutGetEventId`
        (`eboot.bin+0x11e5420`)
  - [x] libSceVideoOut `sceVideoOutGetEventId` (`videoout.c`; test_videoout 101):
        **`20261108-080748-system`**, the main loop reads the user service events, the IME and the
        pad, then libSceNpWebApi2 `sceNpWebApi2CreateUserContext` (`PSN.prx+0x2ef57`)
  - [x] libSceNpWebApi2 `sceNpWebApi2CreateUserContext` (`np_web_api2.c`; test_net 21):
        **`20261108-081035-system`**, the main loop creates its UDS and Trophy2 contexts, then
        stops at `sceNpTrophy2GetTrophyInfo` (the title's trophy data is not read yet)
  - [x] libSceNpTrophy2 `sceNpTrophy2GetTrophyInfo` (`np_trophy2.c` reads `trophyNN.ucp`,
        `json_read.c`; test_np_trophy2 47): **`20261108-081927-system`**, 34 trophies (`en-GB`);
        the title loads its asset bundles, records its next frame, then
        `sceAgcDcbWaitUntilSafeForRendering` (`eboot.bin+0x11d76d9`)
  - [x] libSceAgc `sceAgcDcbWaitUntilSafeForRendering` (`agc_cb.c` private NOP; the submission's
        gate, uncached label, `agc_submit.c` / `agc_submit_gpu.c`; test_agc_cb 185,
        test_agc_submit 19, board `submit` 27 **`20261108-083022-system`**):
        **`20261108-083053-system`, three of title A's buffers ran**, 4 flips; then
        `sceAgcDcbDrawIndexAuto` (`eboot.bin+0x11d733f`)
  - [x] libSceAgc `sceAgcDcbDrawIndexAuto` (the console's three dwords; the walk takes 0x2D;
        test_agc_cb 188): **`20261108-084155-system`, title A runs its frame loop with no trap**:
        45 s, 644 buffers, 644 flips (`ariel-run --run-for 45`; a heartbeat every 64 buffers)
  - [x] Title A on the real display (`sdk/PROPOSAL-agc-runtime.md` 4A and amendment 1)
    - [x] The display's modifiers (`tests/agc/scanout --formats`, `20261108-103916-part2`) and the
          title's color target (`20261108-104231-system`): 64K_R_X both; the title's DCC
          (pipe-aligned, 256B) is not one the display takes (docs/BOARD-FACTS.md)
    - [x] A 64K_R_X framebuffer on screen, CRTC CRC = the linear picture's
          (`20261108-105812-part2-kms`, `tests/plans/agc-kms.tests` `scanout-tiled`)
    - [x] The title's DCC: decompressed in place before each flip (amendment 1, the author's
          choice; `20261108-112446-system`)
    - [x] **Title A on the real display** (`20261108-115726-system-kms`, `tests/plans/system-kms.tests`
          `run-a-screen`): 4883 flips in 120 s, the author saw its screens, text legible
  - [x] The screen path's time (`20261108-121132-system`, docs/BOARD-FACTS.md): the decompress
        pass 25.9 us of GPU time; the slow first 30 s are the title's load, headless too
        (flips per 5 s in the summary)
  - [x] The flip rate on the screen: a flip held until half a period past vblank last + rate
        (`videoout.c`; title A sets 0, so the screen run checks only that rate 0 is unchanged)
  - [x] The title's buffer on the monitor's own mode (`sdk/PROPOSAL-display-plane.md` A):
        `20261108-131256-part2-kms` (CRC = reference, control differs) and
        `20261108-131556-system-kms` (title A at x 320 in 2560x1080, no blank at its start)
  - [ ] Where `sceAgcDcbResetQueue`'s op and state go in its tag (one console row; level 3)
  - [ ] The submission's BO list for flexible userptr ranges (the walk stops on one now; title A's
        first buffer has none)
  - [ ] Whether the compute half of the system's preamble is needed (added before the GDS cause was
        found; not isolated). Whether the title's register state is expected to carry from one
        buffer to the next (each buffer starts from the preamble now; not measured on a console)
  - [x] The flip on the real display (`20261108-115726-system-kms`; placed in the monitor's mode
        since `20261108-131556-system-kms`)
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
  - [ ] Interpolant mapping open points: DEFAULT_VAL with a low f16 half (high default, OpenAGC, or low,
        AnyPS5); a board check once A draws: an input that takes its default, read back. Whether the
        console writes `0x10000000 + n` (OpenAGC) and what its CP makes of it: not knowable here
  - [ ] libSceNpTrophy2 second stage, the rest: the game / group queries and the icons over the
        package (read now for `GetTrophyInfo`); a local trophy store; UDS trophy events
        (`_UnlockTrophy`, `_UpdateTrophyProgress`) and `uds00.ucp`'s statistics into it
  - [ ] libSceJson2 for `libSceNpCppWebApi.prx` (37 imports: Parser, serialize, Array, more Value forms),
        when it is called
  - [ ] libSceAjm batches (A imports BatchJobDecode): the author chose silence for now (2026-11-07): the
        jobs answer with zeroed PCM of the right size and the codec info; a real ATRAC9 decoder later
        (license to check before any third-party code)
  - [ ] AudioOut2 open points: the console's queue level and non-blocking Push (Ariel: level 0, Push waits);
        what 8 gains on a stereo port mean; port types 3 / 6 (controller speaker, vibration); type 1's meaning
  - [ ] Submission preamble: VGT_TF_MEMORY_BASE / _HI / VGT_TF_RING_SIZE and VGT_HS_OFFCHIP_PARAM from the
        title's values (mesa ac_emit_cp_tess_rings), before the first title buffer that uses tessellation
  - [ ] Board test (gfx-ok): a merged GS wave starts with `SPI_SHADER_PGM_LO/HI_GS` in s[6:7]? (the PS5's
        front / back geometry halves rely on it, AnyPS5's model; mesa calls s6-s7 "unused" on GFX10).
        A two-part shader: front half writes s[6:7] to memory and jumps there; back half writes a marker
  - [ ] RELEASE_MEM open points: AnyPS5's GL2 write-back added to a lone GL2 invalidate, and its event
        index 6 above PS_DONE (`research/libSceAgc-spec.md`)
  - [ ] TSC frequency against the kernel's "Refined TSC clocksource calibration" line (time_process.md board check)
  - [x] libSceAudioOut specification (the author, 2026-11-07) and the 7 imports of both titles
        (`research/libSceAudioOut-spec.md`, `audio_out.c`, test_audio_out 41): **`20261108-215626-system`**, B past
        its audio and stops at libScePosix `getpid` (supplied, `kernel_process.c`); then B opens `/app0/res.pak`,
        not on the board yet (the author copies it), and faults in its own code (`20261108-215854-system`)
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
