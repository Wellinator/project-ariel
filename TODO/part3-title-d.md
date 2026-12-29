# TODO: Part III: title D

Part of the TODO index: [`TODO.md`](../TODO.md). Part III, title D (a large open-world title): its run, imports and findings.

  - [~] Title D (a large open-world title, the author's dump on the USB drive, 177.8 GB on exFAT;
        a dump whose libraries had been replaced: `fakelib/`, `ampr_emu.index`, SDK version 11.00 in `param.json`), first
        runs on the board, on the image, 2026-11-22. Logs local (`private/games/`).
        - [x] From the launcher it ended in 1.84 s with AR-101: `[tls] refused`, its executable asks
              for 0x10fdf1 bytes of static TLS (about 1.06 MiB) and the loader's block was 64 KiB.
              `ARIEL_TLS_BLOCK` is 2 MiB since the 2026-11-22 commit (resident cost measured in `ariel-dev`,
              glibc 2.43, 64 idle threads: 12.0 kB a thread before and after; not measured on the
              image's glibc 2.41). The system updated by `ariel-update` and rebooted
        - [x] Headless `--until-trap` on the 2026-11-22 11:53 commit (the image, launcher idle): the TLS accepted, both
              modules' `DT_INIT` run, then `sceKernelBatchMap2` asked for direct [0, +0x10000),
              fixed, at 0x1000000000, where its own `sceKernelMapDirectMemory` had put 0x4000 bytes
              of another allocation a call before (inside its 64 GiB reservation); Ariel refused
              (the kernel: `bo ... conflict with ...`), the title does not look at the answer and
              faulted at 0x1000000030. Fixed in the 2026-11-22 12:14 commit: a fixed direct map unmaps what it covers
              first, as AnyPS5 `6c1efc7` does (`DirectMemory.cpp:1144-1149`, `:1182`;
              `research/libkernel-spec/memory-map.md`, "A fixed map over mappings"); `test_kmem` case 3,
              50 checks. Flexible maps unchanged (a fixed one over memory in use is still refused)
        - [x] Headless `--until-trap` on the 2026-11-22 12:14 commit (only `ariel-run` built by the image's toolchain
              and run from the board's `/tmp`; the system on the pendrive is still the 2026-11-22 11:53 commit): past
              the batch map, 216 calls, its own allocator at work in a second reservation
              (0x2000000000: 38 direct maps, most of 64 KiB, some of 0x80000 to 0x380000). It
              gives single 64 KiB pages back: a fixed `sceKernelReserveVirtualRange` of 0x10000
              over the page, then `sceKernelCheckedReleaseDirectMemory` of its 0x10000. Four such
              pages were whole mappings and passed; the fifth, 0x20007a0000, lay inside a 0x80000
              mapping and Ariel stopped by name. Done 2026-11-22: a direct mapping is cut at the
              range's edge (fixed reservation, munmap, fixed map, release), the part leaves the
              GPU VM by `AMDGPU_VA_OP_CLEAR`, and part of an allocation is released (the blocks
              left share its BOs); `research/libkernel-spec/memory-map.md`, "Cuts"; `test_kmem`
              cases 3d and 5, 115 checks, the code before stops at 3d
        - [x] Headless `--until-trap` with the cuts (again only `ariel-run` from `/tmp`): 700
              calls, 163 direct allocations, 29 pages given back (12 of them cut from a larger
              allocation, all accepted by the board's GPU VM, no kernel message; 320 KiB released
              but held in shared BOs at the stop), its semaphores made, then the first import
              nothing provides: libSceRtc `M1TvFst-jrM` (name not known), from
              `eboot.bin+0x2d1531c`, right after `sceRtcGetCurrentTick`
        - [x] Ariel answered ENOMEM to the title's second batch map (direct [0x10000, +0x10000)
              of its 3.5 GiB allocation, fixed at 0x1000010000 in its 64 GiB reservation), where
              the console maps; the title went on through another path of its allocator (small
              blocks at 0x2000000000, given back page by page: the two items above were on that
              path). Cause, seen on the board (errno 22) and in the source: the host refuses a
              CPU `mmap` of a BO that does not start at the BO's first page (`drm_gem_mmap`'s
              exact lookup, linux v6.18 `drm_gem.c:1217`). Done 2026-11-22: the BO's head is
              mapped at an address the host picks and the part moved to its place with `mremap`
              (`bo_cpu_map`; `research/libkernel-spec/memory-map.md`, "A CPU map from inside a BO"); `test_kmem` case 6, 133
              checks, the code before fails 12
        - [x] Headless `--until-trap` with that (only `ariel-run` from `/tmp`): 547 calls, 51
              direct allocations, 243 direct maps (192 from inside a BO, all accepted, no kernel
              message), no release at all, the title's allocator working at 0x1000000000, its
              semaphores made, then the first import nothing provided: libSceRtc `M1TvFst-jrM`
              from `eboot.bin+0x2d1531c`, right after `sceRtcGetCurrentTick`. The NID is
              `sceRtcConvertUtcToLocalTime` (hashed from the references' names); supplied with
              its inverse 2026-11-22 (`rtc.c`, AnyPS5 `5e58891` `Export.cpp:550-570`;
              `research/libSceRtc-spec.md`; `test_rtc` 60 checks, the control a one-step
              conversion after a daylight-saving change)
        - [x] Headless `--until-trap` with that: 577 calls; the title makes its log file under
              `/temp0`, reads `/app0/packages/meta/0.paver`, maps 20 more blocks, then
              `scePlayGoInitialize`, `scePlayGoOpen` and `scePlayGoGetChunkId(1, ...)`, where
              Ariel stops by name: `sce_sys/playgo-chunk.dat` is missing (the dump has no
              `playgo*` file in `sce_sys/`; it has `disc_info.dat`, `pfs-version.dat`,
              `keystone`). Done 2026-11-22 (CPU): its `fakelib/libScePlayGo.sprx` read statically is
              pgo_stub 0.5 (`b26083f`), which without `/app0/playgo_stub.dat` answers 1000
              chunks, all installed; Ariel answers the same for such a package and still stops
              for one with neither a table nor that module (`research/libScePlayGo-spec.md`, "A
              package with the pgo_stub stand-in"; `test_playgo` 76 checks, the control a module
              that is not the stand-in)
        - [x] Headless `--until-trap` with that (2026-11-22, only `ariel-run` from `/tmp`; the
              drive's root has no `playgo_stub.dat`): past `scePlayGoGetChunkId` (1000 chunks)
              and `scePlayGoGetLocus` of 64 ids, then libScePlayGo `Nn7zKwnA5q0` =
              `scePlayGoGetToDoList` (hashed from pgo_stub's `library.h`). Supplied (2026-11-22):
              nothing left to fetch
        - [x] The same run with that: 1313 calls, its engine start (net pool, SSL, Http2,
              NpWebApi2, Json), then libSceNpManager `Ec63y59l9tw` = `sceNpSetNpTitleId` (Kyty
              `LibNet.cpp:152`). Supplied: 0, nothing kept, signed out
        - [x] With that: its service threads made, then libkernel `BQQniolj9tQ` =
              `sceKernelMapDirectMemory2` (hashed; `eboot.bin+0x2bf440d`: type 12, prot 0xf2,
              alignment 0x4000). Supplied: maps as `sceKernelMapDirectMemory`, the type not used
              (AnyPS5)
        - [x] With that (1335 calls, no `refused` line, no kernel message): the title builds
              its first APR command buffer and stops at libSceAmpr `j0+3uJMxYJY` =
              `sceAmprCommandBufferWriteAddress_04_00`. Done 2026-11-22: the 47
              libSceAmpr functions it adds, record sizes from the dump's stand-in module
              (`research/libkernel-spec/apr.md`, "Lot 7"; `test_files` 517). All 200 unbound
              imports have a name since (hashed from AnyPS5 and Kyty)
        - [x] With that (2026-11-22, 1558 calls): its APR reads run, then a version 3 request
              over `https://` to its publisher's configuration service, a named stop. Done
              2026-11-22: HTTP/2 on nghttp2 (`sdk/PROPOSAL-http2.md` amendment 2,
              2A, the author's choice); on the board ALPN `h2`, status 200, the body read
        - [x] `sceHttp2WaitAsync` waits for its timeout (2026-11-22: the title sends with no
              event and waits 5 s once; Ariel answered at once and the title aborted the
              request); `sceVideoOutAllowOutputResolutionWqhdDetection` (2026-11-22);
              `sceAjmInitialize` accepts its reserved word 0x300000000 (2026-11-22)
        - [ ] With those (240 s, headless, no `refused` line, no kernel message): the title
              runs 60 s and more without a stop: its packages read through APR, `sceAgcInit`,
              4 shaders created, 15 command buffers submitted to the GPU (136 us each to
              the fence), video out open with its buffers registered, no flip yet, save data
              and trophies asked; then `sceAudioOut2Initialize`, `sceAjmInitialize` and the
              first import nothing provides: libSceAjm `MmpF1XsQiHw` `sceAjmBatchInitialize`
              (`eboot.bin+0xc1c017`). Done 2026-11-22: the 12 batch functions (Opus
              decoded through FFmpeg; `research/libSceAjm-spec.md`, "Batches"; `test_ajm` 153)
              and libSceAudioOut2's 6 (`test_audio_out2` 139)
        - [x] With that (2026-11-22, headless): `sceAjmBatchInitialize` passes, then libSceAcm
              `ZIXln2K3XMk` `sceAcmContextCreate`. Done 2026-11-22: its four
              libSceAcm functions (`research/libSceAcm-spec.md`; `test_acm` 88). A batch that
              held panner jobs stopped the run by name until 2026-12-28: no source says what the panner
              computes (AnyPS5 runs it as a silent no-op). The title sends a mix there only
              above a size threshold of its sound engine and reads the result back as the
              bus's sound; smaller mixes are mixed on the CPU. Accepted by the author 2026-12-28 as a
              recorded deviation (`docs/DECISIONS.md`)
        - [x] The panner's jobs computed on a system thread (2026-12-28): in play the title
              stopped after 927 s at its first mix over the threshold (168 sources to 8
              channels). The arithmetic is the title's own CPU mix's
              (`research/libSceAcm-spec.md`, "What the panner computes"). Reviewed; full system check 88 of 88. The
              author played 2623 s with no trap (2026-12-29). Still welcome: a PS5 measurement by a collaborator
              (`research/libSceAcm-console-check.md`)
        - [x] With that (2026-11-22, headless, 240 s, no `refused` line, no kernel message): its
              sound engine's threads start and the first import nothing provides is
              libScePosix `QcteRwbsnV0` `usleep` (`eboot.bin+0xb736e3`, thread
              "AK::Suspended"). libScePosix was claimed by the `title-e` track
              (`tools/claims.py`); it landed on `main` 2026-11-22 (merge of the same day)
              and the title passes `usleep`
        - [x] With libScePosix: the title ran without a stop and without a flip. Cause
              (board runs `diag1` to `diag3`): its main thread waited for ever in
              `scePthreadRwlockWrlock`. Two readers waiting behind one writer picked the same
              free entry of the lock's reader table before the wait and reused that index
              after it, so one entry counted two reads, the other thread's unlock answered
              EPERM and its read was never given back. Fixed 2026-11-22: a reader
              takes its entry again after waiting; `test_sync`, three readers let in together
              behind a writer, control `trywrlock` EBUSY while they hold. Board, headless,
              120 s (`rwfix`): 14 more packages, pad init and reads, a save file, then
              libkernel `30Rh4ixbKy4` `sceKernelFdatasync` (`eboot.bin+0x5f64dde`)
        - [x] `sceKernelFdatasync` (2026-11-22): fsync's checks and error mapping over
              `fdatasync(2)` (AnyPS5 `6c1efc7` `Stdio.cpp:1341-1353`); `test_files` 520, nid
              1572 rows
        - [x] With that (2026-11-22, headless, 240 s, run `fdatasync`, 2484 calls, no `refused`
              line, no kernel message, still 0 flips): the title reopens its save, repeats
              its HTTP/2 request and reaches an existing named stop,
              `sceAgcCreatePrimState` with a hull shader (thread "PWorker_4"): the first
              title that uses tessellation. Study:
              `research/libSceAgc-tessellation-notes.md` (the title's call path, where
              OpenAGC and AnyPS5 differ, what Ariel already has for the rings and the hull
              stage, options)
        - [x] The hull branch of `sceAgcCreatePrimState` (the notes' option A, 2026-11-22,
              offline: the board was off): OpenAGC's order (`game_compat.c:1188-1251`, the
              firmware reconstruction): `cx[1]` chosen from the geometry shader's own
              stages before the hull's are OR-ed into `cx[0]`, the hull's pair when the
              OR-ed stages have no GS_EN, `uc[1]` the hull's GE_USER_VGPR_EN. The calls
              where AnyPS5's order would give another `cx[1]` are counted (`[agc] prim
              state N with a hull shader`, `[run] sceAgcCreatePrimState` in the summary).
              Named stops: no geometry shader or specials, a hull shader without specials.
              `test_agc_shader` 185 (control: AnyPS5's order as expected is one mismatch)
        - [x] The walk names a tessellated draw (option A2, 2026-11-22, offline): a draw
              whose buffer wrote HS_EN in VGT_SHADER_STAGES_EN stops the run by name
              unless `ariel-run --allow-tess` was given (a deviation row in
              `docs/PS5-ALIGNMENT.md`); with the option only a title with no factor ring
              stops, and the draws are counted and the first 8 logged (hull program,
              VGT_LS_HS_CONFIG, VGT_TF_PARAM). `test_agc_submit` 312
        - [x] On the board (headless, 240 s, without `--allow-tess`, run `hull` of
              2026-11-23, 2487 calls): the hull branch ran, 5 prim states with a hull shader,
              all primType 9, **0 of 5 differ from AnyPS5's order** (the two orders give the
              same `cx[1]` for what this title links so far). No tessellated draw reached the
              walker: the title filled Ariel's table of 16,384 mapping records first, got
              ENOMEM from `sceKernelMapDirectMemory2` and faulted on the null address
              (thread "PWorker_6"). Still not checked on the board: the hull shader's header
              (its SH and CX registers), how many hull shaders the title links, whether the
              fused-halves form occurs; the notes' diagnostic run dumps a hull shader's code
              for point 3 of their section 4 (who gives the shaders the ring addresses)
        - [x] **The dump for point 3: `ariel-run --dump-shaders DIR`** (2026-12-02, offline, review PASS;
              replaces the temporary logging): every type 2-7 shader the title creates is
              written as the header as passed (`.hdr`), its code (`.code`) and the fields
              after creation (`.txt`: registers with the program address, specials, user data,
              semantics), once per header address, at most 256. `test_agc_shader` 185 -> 201,
              mutation 1 (the relocated header dumped) fails 2 checks. Board: test 2 of the
              hand-off, headless without `--allow-tess` (the walker stops the first
              tessellated draw before the GPU), then the disassembly with --mcpu=gfx1013
              Open (review): types 4-7, the write-failure path and the 256 cap not tested;
              a shader stopped by `shader_stop` after the copy is not dumped; dedupe by address
              Board run `dump1` (2026-12-07, 240 s headless, exit 0, dmesg only stack-depth
              lines, board /tmp left with resolv.conf only): 5 hull shaders (type 3) and 251
              type 2 dumped (the cap of 256 reached; later shaders not written). Review PASS. Point 3 answered: the title supplies the
              factor ring's and the off-chip buffer's V#s (loaded from user SGPRs 10-11 at +0x20
              / +0x30); Ariel adds nothing for the shaders
              (`research/libSceAgc-tessellation-notes.md` section 4 point 3). Next: the first
              tessellated draw with `--allow-tess`, the author at the board (possible GPU hang)
              Board run `tess1` (2026-12-08, headless 300 s, `--allow-tess`, main of 2026-12-08 15:09): exit 0,
              5312 flips, dmesg only stack-depth lines, but **no tessellated draw** in 300 s (the
              tessellation is still untested). A 1500 s rerun was stopped at its start (the author
              was remote). Author's launcher run `d1` (2026-12-08, ariel hot of the 2026-12-08 19:42 commit, no
              `--allow-tess`): Ariel stopped the title at its first tessellated draw (AR-203, dword
              2505, 0x260210d) after **209.1 s** (h2 on 2026-12-01: 1415.8 s with 1,403 "still
              queued after 2 s" waits; d1: none). The author saw a much faster loading. Not
              explained: why the headless run did not reach the draw in 300 s while the screen run
              did in 209 s. Next: the first tessellated draw on the screen (`--display
              --allow-tess`), the author at the board
              **Author's screen run `tess3` (2026-12-08, ariel hot of the 2026-12-08 20:24 commit plus a temporary
              wrapper adding `--allow-tess`, cleared by the reboot): the first tessellated draws
              ran on gfx1013.** Logged draws 0-7 at dwords 2595 / 2505, stages 0x260210d, the hull
              as one LS program (HS not written), VGT_LS_HS_CONFIG 0xc355, VGT_TF_PARAM 0x40049,
              factor ring 0x20015bc000 0x3fff8 bytes. The dynamic loading screen kept going for
              about 6,400 graphics buffers (#17098 to #23557, about 77 s). Then a GPU hang inside
              graphics buffer #23557: its RELEASE_MEM at dword 1643 landed (0x2212db0140 = 0xf29),
              the next one at dword 1693 did not (0x2212db0160 = 0xf28), so the GPU stopped on work
              between those dwords. Whether that work is a tessellated draw is **not known** (only
              the first 8 are logged). Compute queue 0x45 waited on graphics #23560, queued behind
              it (a consequence). Ariel stopped the title at 286.07 s (AR-203, "did not reach a
              cut"); the settle left 8 buffers on the stopping worker's own graphics queue (title
              F's fix B, libSceAgcDriver held by title F); the launcher came back, its first frame's
              fence never signalled, it exited with code 2 and restarted (the author saw the text
              console, then black); the board stopped answering and was power-cycled. No kernel
              log: not streamed, no pstore, and `ariel logs` fails on ArielOS ("bash: not found").
              Log: private/games/titleD-logs/launcher-20261208-tess3.log. Next: after title F's
              fix B lands, a rerun with dmesg streamed from the PC and every tessellated draw of a
              buffer that does not finish logged
              **Run `tess5` (2026-12-09, headless 1500 s, `--allow-tess`, `--pad-script` pressing
              cross about every 10 s: the title needs X at its main menu, the reason headless runs
              never reached the draw; the author remote with the smart plug):** 15 presses read,
              tessellated draws from about 3 min (dwords 2364 / 2454 / 2505 / 2527 / 2595, the same
              registers as tess3), then graphics buffer #24044 did not reach a cut (a second stop on
              queue 0x3d #22669). Title F's fix B held its premise: the exit waited 5133.9 ms, the
              kernel timed #24044 out (-62 ETIME) with the VM alive, "Ring gfx_0.0.0 reset
              succeeded". 15 us later a burst of CPG page faults (vmid 1, pages 0x10c691000 on,
              GCVM_L2_PROTECTION_FAULT_STATUS 0x00140C51), a second gfx ring timeout, "reset failed",
              a full GPU reset ("VRAM is lost") stuck at "PSP is resuming"; the board froze and was
              power-cycled. No line of the title's log names 0x10c69xxxx (its memory is at
              0x2000000000 and above); it looks like a VA of Ariel's own BOs (libdrm's general range),
              not verified: Ariel does not log its own GPU allocations. Frames lost (kept in the
              board's /tmp). Logs: private/games/titleD-logs/run-20261209-tess5.log and
              run-20261209-tess4-5.dmesg-live (live dmesg, first kept one). Next: log Ariel's own GPU
              allocations (VA, size, purpose) and every tessellated draw of a buffer that does not
              finish; fetch frames as they are written; a full GPU reset is fatal on this board
              (main's backstop, title F's note)
              **Logging done (2026-12-09, logging only):** one `[gpu-alloc]` line per GPU
              allocation of Ariel's own (`system/libs/gpu_alloc_log.h`; the two submission heaps,
              the gate labels, the GDS, the code heap, the write-back VM's IB, the `--fps`
              overlay); a graphics buffer that does not finish lists all its tessellated draws
              (`print_tess`, at most 32). Read from the code, not the board: in a headless run every
              Ariel BO in the title's VM is in the high 32-bit window (`ariel_heap_create_va32`,
              the gate BO `AMDGPU_VA_RANGE_HIGH`); only the write-back VM's 4 KiB IB (its own VM)
              and the `--fps` overlay take a low general VA. The next run's `[gpu-alloc]` lines
              decide whether 0x10c691000 is Ariel's. Since the 2026-12-09 commit the "fence wait failed" stops
              print the list (`fence_failed`) before `job_stop` opens the gates: up to 34 lines
              more before the gates open, a small delay on a path that ends the run anyway
        - [ ] The `[gpu-alloc]` calls at the real sites have no host test (the line's format
              has: `test_agc_submit`); the next board run of title D is their check. Expected in
              its log, once each, in this order of appearance (VAs as the board gives them):
              `made [..) 0x200000 bytes GTT: the system's IB heap agc-system-ibs ...`,
              `made [..) 0x200000 bytes GTT: the system's label heap agc-labels ...`,
              `made [..) 0x1000 bytes GTT: the gates' labels ...`,
              `made (no GPU address) 0x10000 bytes GDS: the title's global data share ...`,
              `made [..) 0x100000 bytes VRAM: the system's code heap agc-system-code ...` (at the
              first DCC decompress pass, if any), `made in the system's own VM [..) 0x1000 bytes
              GTT: the GL2 write-back IB ...` (at the first write-back, if any); with `--fps` on a
              screen two `0x... bytes VRAM: the frame-rate counter's overlay buffer 0 / 1`. The
              heaps' and gates' VAs must have the high half the `address32_hi` window gives; a
              missing or doubled line is a defect
        - [ ] Objects the kernel itself maps into the title's VM (the CSA, the seq64 area:
              `amdgpu_csa.c`, `amdgpu_seq64.c`, at its reserved VAs) are not logged by Ariel: a
              fault address no `[gpu-alloc]` or `[memory]` line names is not "not Ariel's" by
              default; compare it with the kernel's reserved ranges before concluding
              **Run `tess6` (2026-12-09, the author at the board, the launcher, title-d at the 2026-12-09 10:58 commit by
              `ariel hot` plus a board wrapper adding `--allow-tess` and a frame dump; before the
              logging above):** tessellated draws from about 4.5 min (dwords 2359 / 2449 / ... /
              2595), then graphics buffer #26882 (3338 dwords, the size of tess5's #24044) did not
              reach cut 0 at dword 1639 (a second stop: queue 0x3d #24854). Fix B held fully: the
              exit waited 5463.2 ms, the kernel timed both out (-62 ETIME), the comp_1.2.0 and
              gfx_0.0.0 ring resets succeeded ("device wedged, but recovered through reset"), no
              page fault, no full GPU reset; the title ended at 309 s (exit 0), the board stayed up.
              Whether #26882 holds a tessellated draw before dword 1639 is not known (the walk's
              lines do not name their buffer); the logging above answers it on the next run. Six
              frames kept (60 to 270 s, fetched during the run). Logs:
              private/games/titleD-logs/run-20261209-tess6.log, .dmesg-live, frames-tess6/
              **Run `tess7` (2026-12-09, the author at the board, the launcher, title-d at the 2026-12-09 15:50 commit
              with the logging, the same wrapper):** the same hang: graphics buffer #35857 (3329
              dwords) did not reach cut 0 at dword 1786 (a second stop: queue 0x3d #32174). Its list:
              1 tessellated draw, at dword 971 of a jump target (0x229a9d0050); where the jump sits
              in the buffer is not logged, so whether the GPU stopped at that draw is still open. Its
              waits' labels: those up to dword 1756 read the reference, those from 1859 one less.
              Fix B held again (both ring resets succeeded, no page fault, the board stayed up; the
              title ended at 373 s, exit 0). The `[gpu-alloc]` lines came out as listed below
              (both launches): every Ariel BO in the title's VM is at 0xffff8000xxxxxxxx (heaps,
              code) and 0xffff800100000000 (gates), the write-back IB at 0x100000000 in its own
              VM; so tess5's fault range 0x10c69xxxx is none of Ariel's logged BOs (the kernel's
              own mappings stay unlogged). Eight frames kept (60 to 360 s). Logs:
              private/games/titleD-logs/run-20261209-tess7.log, .dmesg-live, frames-tess7/
              **Logging after tess7 (2026-12-09, no behaviour change):** a stopped graphics buffer
              now lists every jump (its dword, the buffer it lies in, chain or call, target, size,
              the cut it lies before), each listed tessellated draw names the cut it lies before
              and the dword of the jump in the buffer handed over that leads to it, and a cut in a
              jump target names that target. The run's first tessellated draw (with
              `--allow-tess`) prints once every context / SH register its buffer wrote, the
              uconfig ones (64 kept), the HS / LS / GS user SGPRs 0-31, and the 0x40 bytes at HS
              user SGPRs 10-11 (SPI_SHADER_USER_DATA_HS_10/11, 0xb458/0xb45c) as four V# (base,
              stride, num_records: mesa gfx10-rsrc.json). Each tessellated draw's line (the walk's,
              the stop's, the dump's `state:`) also carries the registers
              research/libSceAgc-tessellation-gfx10-state.md ranks (GE_CNTL, RSRC2_HS, RSRC3_HS,
              VGT_GS_ONCHIP_CNTL, VGT_PRIMITIVEID_EN, VGT_TESS_DISTRIBUTION, or "not written") and,
              for DRAW_INDEX_INDIRECT_MULTI / DRAW_INDIRECT_MULTI, SET_BASE, offset, control,
              count, and the count in memory and the first draw's arguments: "at walk time" read
              only for the run's first tessellated draw, "now" read again at the stop (no read
              on the submit thread for the other draws; the record in one read). Not done: the
              hull program's shader header (nothing maps a program address back to its header).
              `test_agc_submit`: tess jumps 10 checks (the call on the cut, fence and failed-wait
              stops; control m28: 6 bad), tess dump 12 checks (controls m26: 4 bad, m27: 2 bad).
              m24 / m25 are title F's.
              Next: a board run (the author at the board, `--allow-tess`) to read whether the cut
              not reached lies after the tessellated draw's jump, and the table's V# against the
              expected bases 0x20015bc000 (factor ring) and 0x2042000000 (off-chip).
        - [x] The allocation and mapping tables hold 65,536 records (2026-11-23; not console
              limits, the references keep growing containers; a full table is said by name;
              `test_kmem` 153, with the old size 10 checks fail). Board, headless, 240 s (run
              `maptable`, 2494 calls): past the old limit, the same 5 prim states, then
              `sceAgcDriverSubmitDcb` buffer #57 refused by the kernel (-12;
              `amdgpu_vm_validate() failed.`, `Not enough memory for command submission!`)
        - [x] The GTT ceiling, decided 2026-11-23 (the author: "Prossiga com a abordagem
              mais próxima ao PS5"; `sdk/PROPOSAL-direct-memory-placement.md`, "Amendment:
              the GTT ceiling"): the target is 1C (small carve-out, `ttm.pages_limit`
              raised), 1A first, 1B / 1C as one author-run step, 1D not now,
              `vm.max_map_count` left. At the old stop 5,272 MiB of direct memory were live,
              every BO in GTT, and the board's GTT holds 4,824 MiB; read in linux v6.18.62,
              a creation over the ceiling succeeds by evicting another of the VM's
              always-valid BOs and the next submission cannot bring it back
        - [x] 1A (2026-11-23): `kernel_direct.c` `place_of()` asks the kernel for the
              device's GTT and VRAM usage before each BO: GTT while it has room under the
              usable size less the flexible budget (448 MiB, the recommendation taken),
              then VRAM, then ENOMEM by name; decided for each BO; VRAM counted too (a
              "VRAM" BO over the VRAM is made in GTT by the kernel, `amdgpu_gem.c:474-483`);
              the display move asks first. `test_kmem` 208 (case 8: 55 checks, against
              the 2026-11-23 commit 30 fail; control: the fake reports no usage, two creations over the
              GTT counted). Board, headless, 240 s (run `gtt1a`, 2,821 calls): **no refused
              submission, the kernel log empty**; first VRAM BO with the GTT at 4,359 of
              4,815 MiB; at the stop 4,129 MiB of direct BOs in GTT and 1,961 MiB in VRAM
              (25,756 of 26,235 allocations in VRAM: the 3,584 MiB taken at the start fill
              the GTT, the allocator's later blocks are read uncached)
        - [x] `sceAudioOut2ContextAdvance`: 16 grains advanced and not pushed (Ariel's own stop,
              thread "AK::AudioMgr", run `gtt1a`). Cause: `sceAudioOut2ContextGetQueueLevel`
              answered level 0, available = the depth, always. The title's Wwise sink advances
              `available` grains and signals a semaphore for each (`eboot.bin+0xc1ada0`,
              `+0xc1ae70`), and "AK::AudioOutThread" pushes one per signal, blocking
              (`+0xc1ad20`), so every poll added 4 grains, 10.67 ms of pushes behind. Done
              2026-11-23: the level counts the grains advanced and not pushed plus the ones a
              Push is handing to the device, up to the depth (AnyPS5 `5e58891`
              `AudioOut2Context.cpp:438`, its note `libSceAudioOut.md:233`, which names this
              pattern; whether the console counts them is not known). The 16-grain stop stays
              for a title that does not read the level. `test_audio_out2` 148 (9 new, the
              title's two-thread pattern among them; control: 17 advances without a push
              stop). Not a starved thread: the title's own loop outran the pushes
        - [ ] **Next stop (run `ao2q`, 3,208 calls): `sceAgcDriverSubmitAcb`, queue 0x3d,
              buffer #7 (64 dwords): the GPU did not reach cut 0 in 2 s**; its wait at dword 12
              is on memory 0x200002c000 (the title's direct memory, mapped early in the run),
              function 5, reference 1, the value 0 at the stop. The kernel: `ring comp_1.1.0
              timeout`, ring reset succeeded, "device wedged, but recovered through reset".
              Buffers #1 to #3 of the queue finished in under 600 us. Read offline
              2026-11-23 (the log and the title's code; no board run, no code change;
              `research/libSceAgcDriver-spec/batch-3-and-lot-4.md`, "A wait across queues"):
              - [x] Who writes it: the GPU only. The address is label2 of the fence of the
                    engine's queue index 0 (three fences made in a row at its device's start,
                    log lines 5987 to 5999; index 1's label1 0x2000030000 is the one queue
                    0x3d's first buffer acquires, and the graphics context waits on its label2
                    0x2000034000). A list of that queue ends with two `sceAgcCbReleaseMem`
                    (BOTTOM_OF_PIPE_TS, 64-bit data, interrupt context 0xcafe), one per label
                    (`eboot.bin+0x60a6c30`); function 5 is greater or equal (mesa `sid.h:93`),
                    reference 1 its first list ever. Queue index 0 is not a compute queue
                    (inferred: one would share 0x3d with index 1 and the wait could never end
                    on the console either), so the release comes in a buffer handed to
                    `sceAgcDriverSubmitDcb`. No CPU write besides the 0 at creation, no flip
                    and no event involved
              - [x] Why it was not written (2026-11-23, runs `holdw`, `qz1`, `qz2`, headless,
                    240 s, `--hold-waits`; kernel log empty in all three): **Ariel held the
                    title's render thread.** While queue 0x3d's buffer waits for the first
                    list of queue index 0, "RenderThread" maps over its own mappings
                    (`sceKernelMapDirectMemory`, fixed), and each such map waited the full
                    2 s for an idle GPU (`kernel_direct.c` `wait_if_replacing` ->
                    `ariel_agc_submit_idle`): 9 and 10 lines "fixed map over a mapping: 1
                    title GPU buffer(s) still queued after 2 s" in the 20 s of the hold, and
                    the thread sampled inside that wait at the stop (run `qz1`, a temporary
                    dump of every title thread, reverted: main in `scePthreadCondWait`,
                    "Submission" in `sceKernelWaitSema`, one loading thread busy). The
                    console has no such wait (it is Ariel's own
                    guard, as Kyty waits for an idle GPU). Not candidate 1, 2 or 3 below
                    as written: nothing that releases the label was ever handed over (run
                    `qz1` with the probe's bounds lifted, every buffer printed: 275
                    graphics buffers release the fences of three other queues,
                    0x2001814000 / 0x2001f44000 / 0x2062258000 with 0x2001f34000, queue
                    0x3d's six release index 1's 0x2000030000 / 034000 with their own
                    number, queue 0x45's one releases index 2's 0x2000038000 / 03c000;
                    none 0x2000028000 / 02c000), no graphics buffer was pending, and the
                    present path was not reached. The engine, read further: a queue's
                    `Signal(fence, value)` (`eboot.bin+0x65365c0`) is carried by the next
                    list that queue executes (`+0x60a6c30`), a queue's `Wait(fence,
                    value)` (`+0x60a7230`) by the next list begun on it (`+0x6094f43`),
                    each queue's own fence is made with the queue (`+0x653408a`), so the
                    wait names a list of queue index 0 that was begun and not executed
                    yet. Which kind queue index 0 is was not read (still inferred: not
                    compute). The earlier candidates, for the record: (1) the title had not submitted
                    that list yet when the 2 s ran out: its engine writes the wait for a list
                    still being recorded, the console does not bound it (3A of
                    `sdk/PROPOSAL-compute-queue/proposal.md` is the deviation), every graphics buffer
                    seen so far is a 55 to 86 dword fence buffer (no draw has reached the
                    walk), and the title's CPU work is slower since most of its memory is in
                    VRAM; (2) the list was submitted and sits behind another graphics buffer
                    or at its own wait (the graphics context waits for value 4 of queue index
                    1's fence, twice in the log); (3) the thread that submits it is held: the
                    device's present path spins on the CPU until a GPU-written label changes
                    (`eboot.bin+0x73e1160`)
              - [x] The probe, built 2026-11-23 as a diagnosis, off by default: `ariel-run
                    --hold-waits` (`system/libs/agc_submit.c`, "The held waits"). One line per buffer of every queue that holds a wait on memory or a
                    write of data to memory (waits: address, function, reference, mask, the
                    value now; its last releases with data and `WRITE_DATA`s: address,
                    value); 256 lines in full, then each 64th buffer whose first wait does
                    not hold. A buffer whose first wait on memory does not hold is kept by
                    its queue's worker, which polls the label on the CPU and submits the
                    buffer whole and unchanged once it holds, or once a buffer that releases
                    that label with a value meeting the wait has finished (the log says
                    which: whether the CPU sees at once a release made with cache policy 0
                    is not observed on this board). After 20 s held the run stops by name:
                    every queue's state (pending, the first one's state, last handed over
                    and finished, title threads blocked handing over), the label's value,
                    its last release handed over and finished, the label released with it;
                    nothing of the buffer on the ring. A buffer that writes the label itself
                    before the wait is never held. `test_agc_submit` 339 (27 new; controls: a
                    label that already holds, a release that does not meet the wait, the
                    option off = today's submission word for word). Not the console's order
                    (the buffer is not cut: what precedes the wait runs after it) and only
                    the first wait: W-A's precursor, not W-A
              - [x] The run with the probe (2026-11-23, `holdw`): queue 0x3d's buffer #6 held
                    20 s, the stop by name, no ring reset. Two bounds of the probe made its
                    report weaker than it reads, found on that log: after 256 lines a
                    buffer whose first wait holds is not printed (queue 0x3d's #1, #2, #4,
                    #5 and queue 0x45's #1 were not), and the table of labels keeps 64,
                    while every buffer releases a label of its own besides the fences, so
                    "no buffer handed over so far releases it" could come from a dropped
                    record. Run `qz1` repeated it with both lifted (temporary): the answer
                    stands. **Open: the two bounds are still in the code** (the per-buffer
                    labels could be left out of the table; not done, one fix a step)
              - [x] Fixed 2026-11-23 (the wait itself removed 2026-12-07, PROPOSAL-vm-unmap-sync
                    Amendment 1): with `--hold-waits` the wait for an idle GPU before a
                    change of the title's memory (`ariel_agc_submit_idle`: `sceKernelMunmap`,
                    a fixed map over a mapping, a batch unmap, a display buffer's move) does
                    not wait for the buffers of a queue whose first buffer is held at its
                    wait: nothing of them is on the GPU and none can run before the title
                    goes on. The end of a run (`ariel_agc_submit_settle`) is unchanged.
                    `test_agc_submit` 344 (5 new; against the code before, "left 1 after
                    100 ms"; control: a buffer on the GPU and not held is waited for the
                    whole time). Without the option nothing changes: there the buffer is on
                    the ring and the same 2 s waits come first (amendment 2 has to carry
                    this rule). Board, run `qz2`: no "still queued" line, the title goes on
                    to record its first draws
              - [x] **Next stop (run `qz2`, 3,253 calls): `sceAgcDcbContextStateOp_0100`,
                    operation 3**, Ariel's own stop ("only 1 has the console's words",
                    `agc_cb.c`), title thread "PWorker_4", after its first
                    `sceAgcDcbDrawIndexOffset`, `DrawIndexIndirectMulti`, `DrawIndirect` and
                    `DispatchIndirect` calls. Queue 0x3d's buffer #6 was still held when it
                    came (queue index 0's first list not handed over yet: whether it comes
                    is not seen). libSceAgc is claimed by `main`
                    - [x] What the four operations write, read 2026-11-23 (no board run, no
                          change in what Ariel writes; `research/libSceAgc-spec/context-state-op-and-board.md`,
                          "sceAgcDcbContextStateOp_0100, the four operations"): the
                          libSceAgc module in title D's `fakelib/` has the `_0100` form and
                          the plain one; its plain form is the console's measured rows word
                          for word; OpenAGC `3c7e807` gives the same `_0100` words, AnyPS5
                          the same sizes. Operation 3 = 32 dwords: a 22-dword block on an
                          8-byte label of the library's (COND_EXEC, a RELEASE_MEM that
                          interrupts, ATOMIC_MEM), CONTEXT_CONTROL `0 0x80018001`,
                          CLEAR_STATE `1` (the CP's `push_state`, Mesa's gfx11 CP table) and
                          a `0x9f` packet on the library's flat list of context defaults;
                          operation 2 (the title's other one, after the pass's draws) ends
                          in CLEAR_STATE `2` (`pop_state`). `test_agc_cb` 384 (1 new:
                          operation 3 stops)
                    - [x] **C-A implemented** (2026-11-24, review PASS offline): the
                          four operations word for word, each CONTEXT_CONTROL a same-size NOP
                          (the deviation in `docs/PS5-ALIGNMENT.md`); the first sceAgcInit*
                          sets up the label {0, 1} and the context defaults list (version
                          13: 487 pairs since 2026-12-22); the walker takes exactly these packets,
                          tracks the label across buffers (a push in a push, a pop with no push stop
                          by name), stops CLEAR_STATE past 3 and CONTEXT_CONTROL with shadow
                          enables. test_agc_cb 443, test_agc_submit 360, test_agc 107, 0 bad.
                          Open: title D on the board (author present, `--hold-waits`); title
                          B rerun (it imports the function; no log shows a call); versions
                          10 and 12 have no list (the module's 0x212 patch, import unknown)
                    - [x] **Board, 2026-11-24 (ArielOS, headless, `--hold-waits`,
                          review PASS)**: runs `ca2` (480 s) and `ca3` (240 s) call
                          operation 3 then 2 twice (buffers 0x201a063998, 0x201a066198) and
                          end at their time with no trap: `ca3` 541 command buffers, 45
                          flips; `ca2` 5,561 and 881 (a 71.7 s gap after the first flip, then
                          about 3.4 flips/s, each held 4+ vblanks; performance, deferred). No
                          push/pop stop, every .dmesg empty, no `refused` line; `ca2` makes
                          every function `qz2` made, 7 new (DrawIndexAuto, DrawIndirectMulti,
                          DcbJump, SetFlip, WaitUntilSafeForRendering,
                          GetDataPacketPayloadAddress_0090). `ca1` (240 s, the first run after
                          the boot) was still loading at its end (no ContextStateOp, 268
                          buffers): load-time variance, `ca3` at the same budget gets there.
                          Open: operations 0 and 1 not called by title D; no check that the
                          pop restores the right registers (only "kept running"); all with
                          `--hold-waits`; the logs carry no build commit
                    - [x] **On the screen, 2026-11-24** (image of the same day, ArielOS safe mode, run
                          `dscreen1`: `--display --hold-waits`, 300 s, run by the author): the
                          author saw the title's own loading screen. 215 flips on the screen
                          from about 245 s (each flip held 4+ vblanks, ~4 per second; an
                          80.8 s gap after the first flip), the same 3 then 2 operations, no
                          trap, no refused line; kernel log: only "Failed to add display
                          topology, DTM TA is not initialized" at each modeset (as at boot).
                          Open: whether the loading ends (300 s); performance, deferred
                    - [x] **From the launcher, 2026-11-24** (run `launcher1`, no `--hold-waits`, the
                          author): no loading screen seen, the HUD showed a frame time past 9999;
                          at 269 s Ariel stopped the run in SubmitAcb (queue 0x3d buffer #7, the
                          GPU did not reach a cut in 2 s) and the kernel reset ring comp_1.1.0
                          ("device wedged, but recovered through reset"); the launcher back on the
                          display. The known cross-queue wait: the launcher path needs
                          amendment 2 (sdk/PROPOSAL-compute-queue/amendment-2.md, waiting for
                          the author); until then title D only with `--hold-waits`
                    - [x] **Decided 2026-11-23: C-A** (was: how Ariel carries the push and the pop). The words
                          need a GPU-visible label and defaults list owned by the library,
                          the walker taught these packets (it refuses an ATOMIC_MEM in a
                          graphics buffer and lets any CLEAR_STATE / CONTEXT_CONTROL pass
                          unread) and the CP's `push_state` / `pop_state` on gfx1013 under
                          amdgpu, never measured (Mesa only writes CLEAR_STATE 0): a board
                          test with the author present. The other way, the submission
                          keeping the saved context state itself, is not the console's.
                          **Proposed 2026-11-23: `sdk/PROPOSAL-context-state.md`** (C-A the
                          console's words carried out by the CP, C-B the save and restore by
                          Ariel's submission, C-C the stop; measure first). Its measurement
                          is written, not run, author present only: `tests/core/ctxstate_probe.c`,
                          plan `tests/plans/core-ctxstate.tests` (12 cases, one per command;
                          `make -C tests/core check` builds every case's IB off the board)
                    - [x] (2026-11-24: operation 1 is now the `_0100` form) **Operation 1 as written was the plain form's 5 dwords**, 22
                          short of the `_0100` form, and its CLEAR_STATE `1` is a
                          `push_state` nothing pops. Title B imports the function: look up
                          whether a buffer of its carried it to the GPU, and decide with
                          the item above
              - [~] **Built 2026-11-24 (review PASS offline: agc_submit 397 checks, about 60 new with
                    controls), board pending (author present, `ariel hot`): title D from the
                    launcher (the holds end, no ring timeout in dmesg), `run-c` (four waits now
                    jobs), `run-a`, `run-b`, `cq_probe` part 2 (a release with cache policy 0 seen
                    by the CPU in time: not observed; read in
                    `research/label-visibility-to-the-cpu.md`: seen at the latest at the end of
                    the releasing job, the kernel's fence writes L2 back). The review's gaps closed
                    (2026-11-24, review PASS, agc_submit 412): function 7 stops by name in
                    every position; the 10 s repeat line tested; a cut buffer's frame GPU time is
                    the parts' sum, not the hold
                    Board 2026-11-24, run `wa1` (hot of the same day, headless, 483 s, no `--hold-waits`,
                    the launcher on the screen): no trap, 5,748 buffers, 913 flips (ca2 with the
                    diagnosis: 5,561 / 881), .dmesg empty, no refused line. 7,298 opening waits on
                    the CPU, 1,825 held and released; the last, queue 0x3d #4566 on 0x200002c000,
                    held 3.1 s when the run ended (reads 0x11d0, wants 0x11d1). 212,611 waits after
                    state left on the GPU, none stopped. Still to do: title D from the launcher
                    (the author), titles A-C, `cq_probe` part 2
              - [x] **Title D's load, ~150 s to the first flip (the author's question, 2026-11-24):
                    measure, not optimize.** Read from the logs: cold cache (`ca1`, first run after
                    boot) `sceKernelAprWaitCommandBuffer` 118 s over 39,049 calls, warm (`ca2`)
                    5.7 s over 39,532: the cold load is mostly storage; the warm ~150 s is not, and
                    the log has no time line to say what it is. Built: `ariel-run --profile`
                    (2026-11-24, review PASS, test_call_time 34 checks): every 5 s the
                    process CPU, storage bytes (/proc/self/io), faults, busy threads with a sample
                    of where they are, and the Ariel functions with the most time. Board run
                    `prof1` (warm, headless, 240 s, dmesg empty): storage read 0 bytes in every
                    interval; the CPU is the title's own code (1-2 cores to 145 s, 12 cores at
                    165-215 s, first flip 160 s); the loader thread in one container shift loop
                    in 26 of 29 samples (80-225 s); Ariel's non-wait functions under 10% of the busy CPU.
                    `research/title-d-load-profile.md`. Open: the PS5's load time for comparison
                    (the author: 45-65 s from the UI on an SSD, cold boot), the cold run `prof2`.
                    Run `prof3` (registers in the samples, 2026-11-24): the loop's containers hold
                    826 to 14,473 elements, a normal size, and every sampled array lies in a VRAM
                    BO the CPU reads uncached (107 MB/s against 13,710 cached): the load is bound
                    by the known deviation "direct memory past the GTT's edge is VRAM"; the fix
                    is "Step 2 of the GTT ceiling" below (M1, M2, then T1-T6, the author's).
                    **Closed 2026-11-25** (`sdk/PROPOSAL-direct-memory-pool.md`): the first flip at
                    60 s (warm, `t2`) and 60-70 s cold, every allocation in cached GTT
              - [x] **Approved 2026-11-24: `sdk/PROPOSAL-compute-queue/amendment-2.md`, "Amendment 2: a wait on
                    memory across queues"** (W-A, W2-a, W3 on the GPU, W4-a; "Concretely" 1-6): W-A the wait carried out
                    on the CPU by the queue's worker, the buffer cut at the wait
                    (recommended; W2-a the waits of a buffer's opening only, W4-a no limit
                    on a held buffer), W-B the kernel's compute timeout off, W-C today's.
                    Under amdgpu a job at a wait past the scheduler's timeout (10 s for
                    every ring, linux v6.18.62 `amdgpu_device.c:4370`) is taken for a hang
                    and its ring reset (`amdgpu_job.c:88-149`)
              - [ ] Not protected today: the 2 s limit ends the run but the job stays on the
                    ring (the gates of a rendering wait are opened at a stop, a title's own
                    wait is not), so the kernel's reset follows. The CPU cannot release it
                    by writing the label: the CP sees a CPU write only through a GPU mapping
                    made `AMDGPU_VM_MTYPE_UC` (`docs/BOARD-FACTS.md` 2026-11-08), which the
                    title's memory is not; and nothing takes a job off a ring (the
                    amendment's facts). Without `--hold-waits`, do not repeat run `ao2q`
        - [x] **Step 2 of the GTT ceiling, the author's run** (done 2026-11-25 as
              `sdk/PROPOSAL-direct-memory-pool.md` S1-S4, T1-T6 passed; the amendment, "Step 2: the
              raised limit and the small carve-out"): measurements M1 (RAM outside GTT
              under a title) and M2 (what VRAM must hold) first, no sudo; then T1 to T6 one
              at a time (`ttm.pages_limit` in `os/kernel/arielos.fragment`, then
              `bc250memcfg UMA_SIZE` 512 or 1,024). Listed under Phase 6, "Remove the direct
              memory limit"
        - [ ] The board case of `test_direct` for 1A (direct memory past the usable GTT and
              one empty submission, with a control): not written; the account has no
              switch. The observation so far is the pair of title D runs
        - [x] **Title D reaches its main menu** (2026-11-25, run `f2`, 300 s headless with
              `ARIEL_FRAME_DUMP_AT=95,100,110,120`): the author looked at the four frames and
              confirmed the main menu, drawn right. The player's new log (2026-11-25) shows the title
              taking ~30 frames a second (titleview_01 73, _02 108, _03 looping past 2,400), luma
              mean 16.0-17.6 of 16 = black: a dark video, as the screen shows (~2% of sampled
              pixels non-black). No fault in `f2`, empty kernel log; the pad read 10,689 times with
              no button (headless). Next on the screen: W-A through the launcher with the author
        - [x] **The menu's frame rate: the address lookups of the DCB submission** (2026-11-25,
              moved ahead of G4 at the author's request: the menu ran at ~14 fps headless and at
              times under 1 fps through the launcher). Run `p1` (`--profile`): the title's
              "Submission" thread at 98-99% CPU, 38 of 40 samples in `ariel_gpu_range` under
              `sceAgcDriverSubmitDcb` (~10 ms per DCB, 6 DCBs a frame): a scan of ~16,000 mapping
              records for each address a command buffer references. Now an index ordered by
              address (`kernel_direct.c` map_at; AnyPS5 6c1efc7 `DirectMemory.cpp:546-552` keeps the
              records in a `std::map`), rebuilt from the records when a lookup misses, each hit
              checked against its record. `test_kmem` case 11: 20 checks of 17,000 records 14 ms
              (the scan: 3.1 s); controls m1/m2 fail. Run `p2` (300 s headless, `--profile`, 2026-11-25):
              the menu 14.3 -> 22.4 fps (screen time p50 66.67 -> 50.00 ms), "Submission" 99% ->
              4% CPU, no sample in `ariel_gpu_range`; the title's GPU p50 40.0 ms is the bound now;
              no trap, dmesg empty. Not yet on the screen through the launcher
        - [x] Fixed (S4a, 2026-12-03, (this step); found by the index's review, older than it): a
              fixed flexible map inside a reservation (`choose_va` in_resv, `kernel_direct.c`
              `map_flexible_aligned`) skipped the overlap check, mapped MAP_FIXED over a direct
              mapping there and left that record in `g_maps` (two records over one range). Now
              `map_direct`'s rule (AnyPS5 5e58891 DirectMemory.cpp:1150-1158): without 0x80 the
              mappings in the range are unmapped first by `munmap_locked` in its replace mode
              (every reservation in the range kept, one covered exactly included: the review of
              the 2026-12-03 commit found the exactly covered one deleted, for `map_direct` too), with 0x80 over
              a mapping ENOMEM. A CPU-only flexible mapping reaching past the range is cut (a
              GPU-visible one or a module's image still stops by name). mmap MAP_FIXED | MAP_EXCL
              is the no-overwrite map: over a mapping EINVAL (FreeBSD mmap(2)). Range names now die
              with their mappings (`name_drop`: munmap, fixed map / reservation over memory in use,
              a direct release's views): title F's stale VirtualQuery name (2026-12-02) was this, a
              separate cause (`g_names` kept by address). `test_kmem` case 15, controls m18 (the
              skip), m19 (the names kept), m20 (the covered reservation removed), m21 (every
              flexible cut stops), m22 (MAP_EXCL dropped)
        - [x] **Through the launcher (run wa2, 2026-11-25, the author at the screen)**: menu at ~24
              fps, terms accepted, difficulty chosen, then a loading screen that never ended: the
              first launcher run had trapped at `sceSaveDataSaveIconByPath` while writing its first
              save and left an empty `slot0`; the boot mount of it is kept (no `*.save`), the save
              mount after the difficulty got BUSY (as AnyPS5) and the title gave up (spec, "SaveIcon
              ByPath"). Done: `sceSaveDataSaveIconByPath` (Z7z6HXWORJY, AnyPS5 5e58891
              `Export.cpp:1393-1400`, review PASS, test_savedata 151), the empty `slot0` removed
              from the board with the author's ok. Next: the launcher run again (new game, save)
        - [ ] **What the menu's 40 ms of GPU a frame is made of** (the author, 2026-11-25: on the
              PS5 the title aims at 60 fps in its performance mode, 40 balanced, 30 quality). Known:
              Ariel adds no GPU work by default (the DCC pass 0 ms, HTILE as the title sets it); the
              title draws for a 3840x2160 output; the image holds the GPU at 1000 MHz (the board's
              fast state is 2000; `docs/BOARD-FACTS/machine-and-clock.md`). Done offline: the GPU
              time per graphics buffer by its place in the frame and the compute queues' wall time
              in the run's report (`agc_submit.c` place_add; test_agc_submit, control m1). Run `p3`
              (300 s headless, 2026-11-25; 21.8 fps, frame GPU p50 42.5 ms): six graphics buffers a
              frame, #3 5.7 ms (5,973 dwords), #4 12.5 ms (3,365), #5 24.1 ms (5,615), the rest
              under 0.3 ms; compute queue 0x45 one submission a frame, 17.4 ms wall p50 (beside the
              graphics work), 0x3d 53,048 short ones (0.4 ms p50). Run `p4` (2026-11-26, the same
              300 s headless on the 2026-11-25 commit, the author at the board; `vc 0 2000 1000` + `c`, proved by
              the ALU calibration judged against R / 2: p50 9177.2 us, 0 of 20 outside 1 %; at
              1000 before and after: p50 18188.4 us, 0 of 20 outside): frame GPU p50 21.4 ms
              (0.50x of 42.5); #3 2.84 ms (0.50x), #4 6.74 (0.54x), #5 11.67 (0.49x), #2 0.15
              (0.53x). So the menu is bound by the GPU's clock: the image's 1000 MHz lock is the
              main factor. At 2000 the menu holds 30.0 fps (960 of 960 flips 2 vblanks, 1 % low
              30.0): the title asks `sceVideoOutSetFlipRate(1, 1)` (30 fps) itself, so 30 is its
              own cap here, not Ariel's. Compute queue 0x45: 7.96 ms wall p50 (17.4 at 1000).
              `libSceAcm` (title E's rewrite, 2026-11-25): context 1 created, no stop, as in `p3`.
              The board back at 1000 MHz after the run (calibration p50 within -0.05 %). Next:
              what buffer #5 draws (its packets: draws, dispatches, targets); the image's clock
              choice is the main track's (`sdk/PROPOSAL-gpu-clock.md`, voltage never touched)
        - [ ] **New: a GPU wait that never ends, graphics against compute queue 0x45** (launcher
              run `s1`, 2026-11-26, the 2026-11-26 07:53 commit by `ariel.py hot`, 1000 MHz; log
              `launcher-20261126-s1.log`): at 294 s, one button press (bit 0x4000) after the menu,
              before any save call (only `DirNameSearch` at boot), Ariel stops the title (AR-203):
              graphics buffer #29871 (3,333 dwords) waits at dword 486 for 0x2000034000 >= 0x6076
              (reads 0x6075), 44 more waits on 0x22143e0xxx for 0x1345 (read 0x1344); queue 0x45
              buffer #4934 held on the CPU at its opening wait, 0x200002c000 >= 0x6058 (reads
              0x6057); queue 0x3d moving. Just before: 3 `fixed map over a mapping: 14 title GPU
              buffer(s) still queued after 2 s`. The kernel: gfx ring timeout on ariel-run, ring
              reset succeeded, the launcher back. Not seen in the headless runs `p3`/`p4` (no
              input). Offline reading (the log names no writer: `[call]` lines stop after 4 per
              function): label 0x2000034000 is queue 0x3d's own count (0x6075 = its last finished
              #24693; its #24694 was running); 0x200002c000 is engine fence index 0's, released by
              graphics lists (`research/libSceAgcDriver-spec/batch-3-and-lot-4.md`; which one, not seen); the
              0x22143e0xxx array likely queue 0x45's (not seen). Suspected: index 0's list 24664
              queued behind #29871 in Ariel's one in-order graphics queue (8 deep, full, a ninth
              submission blocked), a cycle only if on the console those lists run on another
              queue (not sourced). Done offline: at a stop, `[pending]` lines name every pending
              buffer of every queue, its opening waits held on the CPU, its waits left on the
              GPU, and each location it writes (WRITE_DATA, RELEASE_MEM, COPY_DATA, COND_WRITE,
              ATOMIC_MEM) with its last value and the value there now (`agc_submit.c`
              ariel_agc_submit_report_pending, note_write; test_agc_submit 429 checks, control
              m1). Next: the same launcher run with it, to see where the 0x6058 release sits.
              **Run `s2`** (2026-11-26, the 2026-11-26 12:04 commit by `ariel.py hot`, the boot's 1000 MHz written
              again by `gpu-clock-set` first; `launcher-20261126-s2.log` and `.dmesg`): the
              loading never reached the menu; AR-203 at 239.10 s. Read from its `[pending]` lines:
              graphics #24183 (3,333 dwords, as `s1`'s #29871) stops at the same dword 486, label
              0x2000034000 >= 0x4ddf (reads 0x4dde). The label's pending writers are queue 0x3d's
              #19936 (0x4de0) and #19939 (0x4de3); 0x4ddf is not among the kept writes, so
              probably 0x3d's head #19935, whose last 3 writes were not kept (inferred from
              #19936's same pattern at its end). **#19935 never started on the GPU**: "cut 0 of 5
              (dword 16) not reached in 2 s", its first RELEASE_MEM (dword 97) unwritten, although
              its opening wait (0x200002c000 >= 0x4dd2, reads 0x4dd3) was met on the CPU. Queue
              0x45 #3986 is held on the CPU (0x200002c000 >= 0x4dd4); that label's only pending
              writer is graphics #24186 (0x4dd6), three behind #24183. So graphics waits on 0x3d,
              and 0x3d's head was handed to the kernel but did not begin. The kernel: gfx ring
              timeout (seq 1229853 / 1229854, ariel-run), ring reset succeeded, the launcher
              back.
              **Why #19935 did not start (offline, 2026-11-29, the image's linux 6.18.62 tree from
              the `ariel-os-build` volume, its two patches pm only).** Ruled out, with sources:
              (a) the shared GDS BO list: a BO's fences are synced with AMDGPU_SYNC_NE_OWNER,
              owner the file's VM, and the job's fence owner is that VM too (amdgpu_cs.c:311,
              1242-1246; amdgpu_sync.c:87-97, 210-214), so none of the title's own jobs is waited
              for through it; (b) VMIDs: concurrent_flush is on for Cyan Skillfish (amdgpu_vm.c:
              2853-2855, only Navi10/14 and pre-Vega off) and one process reuses its VMID
              (amdgpu_ids.c:346-400, 409-470); (c) a shared hardware queue: compute entities are
              load-balanced over the compute rings (amdgpu_ctx.c:37, 230-253), so 0x3d and 0x45
              may share one, but a job stuck on a hardware ring times out after 10 s
              (amdgpu_device.c:4370, compute as graphics) and the `.dmesg` has only the gfx ring's
              timeout, so #19935 was probably not on a ring behind a stuck job (weak, inferred:
              the timer runs only for jobs on a hardware ring, and the log does not say when the
              `.dmesg` was read after the gfx ring reset; the review of 2026-11-29 marks this
              exclusion uncertain). **What holds it, sourced:** Ariel
              removes title mappings from the GPU VM while title work is in flight (`kernel_direct.c`
              reserve_over and munmap, gpu_unmap: UNMAP / CLEAR; their comments say "the GPU is
              not waited for"); `s2` has 43,813 `over memory in use: 1 mapping piece(s) removed`
              lines, 112 in the 330 lines before the stall, each followed by a new map. The kernel
              clears a freed mapping's page-table entries only after syncing to every command
              submission of the same VM, AMDGPU_SYNC_EQ_OWNER on the root reservation ("Implicitly
              sync to command submissions in the same VM before unmapping", amdgpu_vm.c:1568-1585
              amdgpu_vm_clear_freed; called by the GEM_VA ioctl, amdgpu_gem.c:765, and by every
              CS, amdgpu_cs.c:1151). That update is a job on the VM's one delayed SDMA entity
              (amdgpu_vm_sdma.c:45-48, 58), so the next map's update runs after it, and every
              later submission depends on the VM's last update (amdgpu_cs.c:1167-1205, sync to
              bo_va->last_pt_update and vm->last_update). So: graphics #24183 runs and waits on
              the GPU for 0x3d's label; a mapping is removed and a new one made (the map's update
              becomes vm->last_update for always-valid BOs, amdgpu_vm.c:1350-1351); 0x3d's #19935
              is handed over and waits in the scheduler for that map's update, which runs after
              the clear, which waits for #24183: a cycle the GPU cannot leave. An unmap alone does
              not hold a later submission: the clear's fence goes only to the root reservation as
              BOOKKEEP (amdgpu_vm_sdma.c:131-132), which the CS's walk skips, and the CS's own
              clear_freed drops its fence (amdgpu_cs.c:1151). Not traced: that a map came between
              #24183's start and #19935's hand-over (the log's maps follow its removals, the last
              three just before the stall report; submissions are not logged one by one). The
              image's command line sets no amdgpu.vm_update_mode (os/kernel/arielos.fragment:40),
              so a graphics VM's tables are updated by SDMA (amdgpu_vm.c:2603, 2870-2883). The agc_submit_gpu.c comment on option 1B (the GDS list adds
              no order) is right but misses this path. The user API has no way out: the 6.18
              GEM_VA flags are DELAY_UPDATE, the page bits and MTYPE, no explicit sync
              (include/uapi/drm/amdgpu_drm.h:877-931); REPLACE frees the old pieces the same way.
              Not seen on the console: whether its unmap waits for GPU work (no source; Kyty, an
              emulator, waits for idle). **Seen on the board (2026-12-01, stock 6.18.62,
              `vm_unmap_probe`, docs/BOARD-FACTS/hardware-ngg-cp-shaders.md):** `map` HELD,
              `unmap` and `none` FREE, as pre-registered. The cycle is proven, with no hang.
              The fix (proposal approved 2026-12-01, 1A + 2A) is in the 2026-12-01 commit: kernel patch 0003,
              amdgpu.vm_unmap_explicit_sync=1 on the image, and a quarantine for flexible memory.
              On the board with it, all three cases FREE. **Title D headless on the patched
              image (run `u1`, 2026-12-01, 300 s):**
              - It ran the whole time with no trap and no stop.
              - 27,365 command buffers; 4,515 flips (about 22 fps once rendering starts at about
                85 s); 50,357 unmaps over memory in use (`s2` stalled at 43,822).
              - The dmesg has no ring timeout (`s2` had two), only a stack-depth line.
              - No quarantine use.
              - Still open: Ariel's own CPU wait on a fixed map over a mapping and on
                sceKernelMunmap ("N title GPU buffer(s) still queued after 2 s", 91 times;
                sceKernelMunmap 19.3 s in all, longest 2.0 s; the longest gap between the
                title's submissions is 24.3 s). With the kernel fix and the quarantine it may
                no longer be needed: to study (proposal option D, the wait that cannot drain).
                Removed 2026-12-07 (Amendment 1; run `w1` below).
              **Why the first steady frames come at about 87 s (run `p1`, 2026-12-01, 150 s,
              --profile):**
              - Before the steady flips the process read about 2.2 GB from storage
                (/proc/self/io read_bytes): 239 MB in the first 5 s, then 15-344 MB in each 5 s.
                That is 25 MB/s on average, 69 MB/s at most.
              - In most of those 5 s windows the CPU kept 0.3-1.8 cores busy, and 4-5 cores at
                71-76 s (the title's LWorker/PWorker threads).
              - From 93 s the title reads almost nothing (under 5 MB in each 5 s) and flips
                about 26 a second.
              - So the loading is bound by the USB disk's read pattern and latency, not by
                Ariel's CPU work. The same 2.2 GB is under a second at the PS5 SSD's rate.
              - Not measured: the disk's own rate for this pattern; a run from a faster disk (the
                NVMe or a USB SSD) would show how much of the 87 s is storage.
              **The launcher run `h1` (2026-12-01, author at the screen, ariel-run hot swap of
              the 2026-12-01 17:16 commit, patched kernel):** the title passed its menu (further than ever) and
              was OOM-killed in the loading after it (dmesg `Out of memory: Killed process
              (ariel-run)`, from `mincore` in PWorker_5). At the kill: free about 85 MB, shmem
              about 586 MB, anon about 1.28 GB. The direct pool takes 13.2 GB of GTT at start and
              leaves a 512 MiB RAM floor; the launcher's log, /run/ariel/launcher.log on the RAM
              root, had grown to 569 MB, eating the floor. Headless runs send their output to the
              PC, so they never hit this. 497 MB of it were `[diag]` lines (every ReleaseMem,
              untimed WaitEqueue, cond wait) from three sources instrumented in the build volume
              on 2026-11-30 and never committed: Buildroot's `rsync -au` kept them in every build
              since (os/README/packages.md). Fixed in os/build.sh (dirclean first); `[memory]`
              lines were 72 MB.
              **Run `h2` (2026-12-01, launcher, clean ariel-run of the 2026-12-01 19:36 commit):** no OOM kill. The
              dynamic loading screen showed with 3D objects (author). The title ran 1415.8 s and
              Ariel stopped it at its first tessellated draw (`sceAgcDriverSubmitDcb`: HS_EN in
              VGT_SHADER_STAGES_EN, dword 2459, 0x260210d, thread "Submission"; AR-203); the
              board stayed up, nothing new in dmesg. The log still reached 835 MB in RAM (free
              memory went down to about 104 MB mid-run): mostly `[memory] reserved/released`
              lines; 1,403 "still queued after 2 s" waits (Ariel's own unmap wait, the long black
              screen). Next: (1) tessellation on gfx1013, never run on this board: a proposal and
              a board test with the author present (never --allow-tess unattended); (2) a
              proposal on main for a fixed-size launcher log with an optional network copy;
              (3) remove the 2 s unmap wait now that the kernel fix and the quarantine exist. Proposed 2026-12-07: `sdk/PROPOSAL-vm-unmap-sync/proposal.md`
              Amendment 1 (no wait on munmap / fixed map, a named stop for a range still named by queued
              work, the display move judged by the mark under the lock); approved 2026-12-07 (A1, B1, C1),
              implemented in the 2026-12-07 commit (review 1 FAIL on docs only; fixes in the next commit).
              B1 checks sceKernelReleaseDirectMemory and `reserve_over` too since 2026-12-09 (case
              17d, controls m33/m34; review PASS; not tested: a view starting inside the released range, the
              under-lock count for these two callers; `reserve_over`'s ENOMEM for a held range is
              unreachable, the caller refuses a full table first). The stop and fence reports read
              labels through `ariel_mem_peek` since 2026-12-09 (pread on /proc/self/mem: no fault on
              one the title unmapped, BO mappings readable; "peek" checks, control m17; board
              `test_direct` checks GTT and VRAM BO mappings; review PASS. Not tested: a report line
              itself on a label munmapped (only ariel_mem_peek is); trace mode's timeout report
              still reads the title's command buffer directly, agc_submit.c trace_report/add_run). Open: B1 does not check a buffer walked but not queued yet, nor labels of
              waits left on the GPU; display buffers left in GTT are
              never moved later. Board run `w1` (2026-12-07, 300 s headless): 0 "still
              queued" lines (`u1` 91), sceKernelMunmap 0.19 ms per call (`u1` 23.7 ms), 5,190
              flips (`u1` 4,515), steady from about 55 s (`u1` about 85 s), dmesg as `u1`.
              Before the probe: the author picks the fix (options in the hand-off:
              a kernel patch making the clear of a title VM's freed mappings not wait for its own
              submissions, or Ariel keeping GPU mappings until the work handed before them has
              finished), then a board test with a control that sees the cycle without a hang
              (graphics waits for a label, a mapping removed and a new one made, compute writes
              the label and a second one; the CPU writes the first label after 1 s and the test
              reads whether compute had already run; a second case with the unmap and no map must
              not hold compute)
        - [ ] **Next: a SIGSEGV in the "AvPlayer control" thread** (run `f1` 2026-11-25, c2's run
              with frame dumps; not repeated in `f2`): `eboot.bin+0x23e895e`, address 0x9e, inside
              the title's code called from Ariel's controller thread, right after `EnableStream`
              of the titleview_04 player, after another player's Close and the titleview_03
              player's Start + SetLooping(1); `c2` and `f2` did not fault (a race). Compare the
              controller's event delivery with AnyPS5 5e58891 `src/Player.cpp` before any change
        - [ ] **Then: `clock_gettime` clock id 0x14 (20)**, asked 313 times in run `c2` (first at
              line 179630, after `/dev/urandom` reads and `getpid`, while the second intro video
              plays); Ariel knows FreeBSD's ids 0-15 (`system/libs/kernel_time.c` read_clock) and
              answers EINVAL with a `[warn] ... not supported` line, a value no source gives. Find
              what the PS5 answers for id 20 (AnyPS5 5e58891 libkernel Time.cpp, the
              `research/libkernel-spec` time notes), claim libkernel, then the cycle
        - [x] **Title D's trap `libSceAvPlayer:sceAvPlayerAddSource`** (`KMcEa+rHsIo`, done
              2026-11-25, the 2026-11-25 commit + the name-length fix, review PASS): AnyPS5 5e58891
              `Export.cpp:89-92`, `Player.cpp:51-63, 198-224`: null player or name INVALID_PARAMS,
              then AddSourceEx's path with type 0 found from the name (`.mp4 .m4v .m3d .m4a .mov` MP4,
              `.m3u8` HLS = a named stop, for AddSourceEx type 8 too); the name whole, AddSourceEx's
              URI limit 65,536 (INVALID_PARAMS above; Ariel cut at 4,095 before). test_avplayer
              54 -> 76, mutations 1 and 2, the code before the fix fails the 4 length checks. Board
              run `c2` (300 s headless): no trap, title D plays `ui/media/titleview_01` to `_04`
              (H.264 3840x2160 30 fps) through its file callbacks, 2,888 flips (14 fps at the end,
              the title's GPU ~40 ms a frame), non-black pictures from ~85 s, empty kernel log; new:
              the clock id 0x14 warnings (item above). Not rerun: title A (AddSourceEx with `.mp4`
              type 1, the same path, covered by the CPU test). Not seen: the video on a screen
        - [x] **Title D's trap `libkernel:qBDmpCyGssE` = `scePthreadCancel`** (done 2026-11-25,
              review PASS; `research/libkernel-spec/threads-cancel.md`, AnyPS5
              5e58891): deferred cancellation at AnyPS5's cancellation points (cond waits, join,
              POSIX sem waits, POSIX sleeps woken above 1 ms, the sce sleeps checked before and
              after), exit value 1, ESRCH for a joined or detached-and-finished thread; the cond now
              waits on its own lock (AnyPS5's WaitLock). test_threads 238 -> 315, mutations 1 (29
              bad) and 2 (17 bad). Board run `c1` (300 s headless): the call cancels the already
              joined "AsycGameDtaLoad" (ESRCH, ignored by the title); title D reaches
              sceAvPlayerAddSource, 1,056 graphics buffers (268 in `t6`), no refused line, kernel
              log only the known stack-depth note. Title A headless 150 s (`a-c1` against `a-base`
              from main of 2026-11-25): no trap, 7,770 flips against 7,433, 55.1 fps against 54.6.
              Open: socket / epoll waits are not cancellation points (AnyPS5; FreeBSD's are); no
              title imports setcancelstate, testcancel or the cleanup handlers
        - [ ] **Then the first tessellated submission, only with the author at the board**
              (`--allow-tess`; no tessellated draw has run on gfx1013 in this project, a
              wave that never finishes can freeze it). libSceAgc is claimed by `main`
        - [x] `scePthreadRwlockUnlock` answered EPERM when the caller had no read entry in
              that lock. AnyPS5 `5e58891` (`Pthread/src/Rwlock.cpp:165-179`) releases one
              reader whenever the lock has readers and no other thread holds the write
              lock, and keeps the count of reads per thread across locks, not per lock;
              FreeBSD release/11.0.0 libthr does the same (`thr_rwlock.c:153-169`,
              `340-349`, `thr_umtx.h:243-268`). Done 2026-11-22, offline (the board was
              off, no title run): the lock only counts its readers (the 64-entry reader
              table and its EAGAIN are gone), `rdlock_count` in `struct ariel_thread` says
              whether the thread holds a read on any rwlock, unlock gives back one read
              whoever took it, EPERM with no reader or under another thread's write lock.
              `test_sync` 215 (178 before): the foreign unlock, nothing held, under
              another's write lock, the posix forms, a recursive read and a read by a
              thread holding another rwlock past a waiting writer; the 10 that differ fail
              on the code before. The spec's unlock section and its open questions 3, 6, 7,
              8 (`research/libkernel-spec/threads_sync_objects.md`: destroy while held,
              EDEADLK for the writer, unlock on a zero slot, the count's guard at 0 are
              where AnyPS5 and FreeBSD differ or Ariel has no source; unchanged)
        - [ ] Open in libSceAjm, each a named stop: an ATRAC9 instance (the author decides
              the decoder), codec 14, `BatchJobGetStatistics`. Open in libSceAcm: the panner's other
              modes and the reverb. Open: the image build,
              selftest and QEMU test not rerun with nghttp2; the board's system is still
              the 2026-11-22 commit (the runs carry `libnghttp2.so.14` in `/tmp`)
        - [ ] The other seven modules of `fakelib/`
              (Agc, AgcDriver, Ampr, Psml, three Vdec) are not read yet: read each one before
              the library it replaces is extended
        - [ ] Coverage (CPU, `ariel-run --coverage`): 200 functions and 0 data unbound, 42 named:
              libSceAgc 62, libSceAmpr 47, libSceAjm 12, libSceAgcDriver 11, libScePsml_mfsr2 9
              (a library Ariel has nothing of), libSceNpWebApi2 8, libSceAudioOut2 6, libkernel 6,
              MsgDialog 5, ImeDialog 5, SaveDataDialog 4, libSceAcm 4, AvPlayer 3, 14 more
              libraries with 1 or 2 each (199 since the Rtc conversion, by count, not run again; libSceRtc's other one is
              `sceRtcFormatRFC2822LocalTime`). Which of them its start reaches: only the runs tell
        - [ ] No test of its own for the larger TLS block: a made-up title with a TLS above
              64 KiB, and the refusal above 2 MiB as its control
        - [ ] Not measured: the read speed of the USB drive under the title's loading
        - [~] Retroactive review gate (`docs/SESSION-CONTROL.md` section 5) of the steps committed
              2026-11-22/23 before the rule, 2026-11-23, one skeptical reviewer per step, `make -C
              system check` at the 2026-11-23 commit clean:
              - PASS 2026-11-22 (rwlock). Open: the `rwfix` run was the interim table
                re-pick build, not the 2026-11-22 commit (the later runs show no rwlock EPERM); the old code
                fails 16 of the new checks, not the 11 the commit says; title E not rerun; no test
                for an unlock by a thread with no read leaving the holder's count above 0
              - PASS 2026-11-22 (sceKernelFdatasync), after a first FAIL on its board criterion (in
                `fdatasync` the title opened the save `rwfix` left, read-only, and never called
                it). Run `fdsync2` (2026-11-23, the save moved aside first): open 0x602, two writes,
                `sceKernelFdatasync(35)`, the same final stop as `qz2`, no refused line, empty
                .dmesg, the new save byte-identical to the old. Open: the 0 answer is inferred
                (the call log prints no return values), not logged
              - FAIL 2026-11-22 (hull shader / `--allow-tess`), board criterion only: registers
                (Mesa gfx10.json) and OpenAGC order hold, tests with controls pass; no run reaches
                a tessellated draw (`hull` died at the old map table, later runs stop earlier in
                the frame), so the walker's HS_EN stop is unproven on real buffers (one with
                HS_EN inherited, not written, would pass unseen). To close: a run that reaches it
              - PASS 2026-11-23 (65,536 records, placement 1A). Open: titles A-C not rerun
                after the per-BO placement (not recorded before); more than 16,384 live records
                inferred, not counted; VRAM-full overflow to GTT read in the kernel, not observed
              - PASS 2026-11-23 (AudioOut2 queue level). Open: title A covered by test only, not
                rerun; the writer of the label at 0x200002c000 not traced; the comp_1.1.0 reset of
                `ao2q` tied to the SubmitAcb stop by thread name only
              - PASS 2026-11-23 (`--hold-waits` idle wait). Open: the held buffer's release not yet
                seen on the board; no test of a release during a map's window
        - [~] The context-state measurement (`sdk/PROPOSAL-context-state.md`, plan `core-ctxstate`),
              2026-11-23 on ArielOS (`ariel test` runs gfx-ok plans there since the 2026-11-23 commit): readback,
              clear, cond-exec, push-pop, pushclear-pop pass (push and pop work from a user IB);
              `cc` (CONTEXT_CONTROL shadow enables, no shadow memory) hung the whole board.
              Open: the hung boot's kernel log; the cases without that packet (atomic, block,
              block-int; op3-op2 and full rewritten without it) before the author decides
        - [x] libSceAgcDriver's 11 resource-registry imports (2026-11-23, offline): each
              answers RESOURCE_REGISTRATION_UNAVAILABLE 0x8A6C9018 and writes nothing (AnyPS5
              6c1efc7 Registration.cpp:62-154; the dump's stand-in, read only: each export
              only returns that code); level 3. test_agc_driver 102 with its control; review
              PASS. Title D's unbound count by NID against nid_table.c: 124 -> 113 (Agc 62,
              Psml_mfsr2 9, NpWebApi2 8, dialogs 14, libkernel 4, others 16)
        - [x] libSceAgc lot 12e, its 22 `sceAgcDcb*GetSize` imports (2026-11-23, review PASS): the
              console's sizes (prosper golden, level 3), confirmed by the dump's stand-in (read
              only); BeginOcclusionQuery and ContextStateOp read their argument (AnyPS5 and the
              stand-in, level 2); `research/libSceAgc-spec/lots-12c-12d.md`, "Lot 12e". Open:
              ContextStateOp_0100 writes 20 bytes for operation 1, its size is 108. Unbound: 113 -> 91
        - [x] libSceAgc lot 12f, four patches (2026-11-23, review PASS): BranchPatchSetElseTarget_0300,
              BranchPatchSetCompareAddress, Set{Sh,Uc}RegIndirectPatchSetNumRegisters (AnyPS5 and the
              dump's stand-in agree on every word); `lots-12c-12d.md`, "Lot 12f". Open: the
              stand-in answers 0x8a6c000c on a foreign packet where Ariel stops (also lot 12d-3);
              a null else target stops. Unbound: 91 -> 87
        - [x] libSceAgc lot 12g, seven patches (2026-11-24, review PASS): {,Async}CondExecPatch
              {SetCommandAddress,SetEnd}, {,Async}RewindPatchSetRewindState,
              DmaDataPatchSetSrcAddressOrOffsetOrImmediate (AnyPS5 and the stand-in agree on every
              word); `lots-12c-12d.md`, "Lot 12g". Open: as 12f, the stand-in's 0x8a6c000c on a
              foreign packet; title D not rerun, its call sites not read; a COND_EXEC or
              REWIND with the PREDICATE bit (sceAgcSetPacketPredication) stops where the stand-in
              takes it. Unbound by NID: 88 -> 81 (libSceAgc 29)
        - [x] libSceAgc lot 12h, ten patches and one writer (offline): {,Async}WriteDataPatch
              {SetDst,SetCachePolicy}, AsyncWriteDataPatchSetAddressOrOffset, WaitRegMemPatch
              {Reference,CompareFunction}, QueueEndOfPipeActionPatch{GcrCntl,Data,Type},
              DcbSetIndexIndirectArgs (the console's rows, level 3); `lots-12c-12d.md`, "Lot 12h".
              Where AnyPS5 and the stand-in differ, or differ from Ariel's writer, the patch stops:
              GCR with GL2_INV alone, actions 0x31-0x3f, data on a GDS or INT_SEL 4 release. Open:
              `sceAgcCbReleaseMem` differs from both sources' writers on those two GCR / action
              cases (no console row); INDEX_ATTRIBUTES_INDIRECT on gfx1013's CP (mesa has it for
              GFX11+ only; a board test when the submission takes it); title D not rerun.
              Unbound by NID: 60 -> 49 (libSceAgc 18)
        - [x] **In game for the first time (2026-12-24)**, by the author's hand, image 0.1.0-dev at
              the 2026-12-24 commit, the PS5's flat apertures on (`sdk/PROPOSAL-ps5-apertures.md`): 807 s, over
              113,000 buffers on compute queue 0x3d, 128,576 numbered in the driver, no ring timeout
              or GPU reset. It had stopped since 2026-12-10. An offline scan (2026-12-24) found that
              two programs in that stop's buffer hard-code the same apertures as title F's. That the
              apertures were the cause is strongly suggested by this run, not proven apart: the image
              changed in other ways since then
        - [x] **The frame rate in game** (2026-12-28): the main thread spent 90 % of its samples in
              `sceKernelGetPageTableStats`, which walked every mapping record (about 50,000) under the
              memory lock. The table keeps the count now (`kd_maps.h` `kmr_blocks_own`; same answers;
              `test_kd_maps`, controls 9 and 10; review PASS). Board, headless, 1500 MHz, render-scale
              59 %, the title's Performance preset (1920x1080): 60.2 fps in the menu. **Corrected the
              same day:** the figures first written here as "in the world" were the loading screens (the
              frames show it), so no frame rate in the world is known with this change. At the title's default 3840x2160 / 30
              preset, the loading with and without the walk: main thread 84 % -> 10 % of a core,
              allocation's lock wait 938 -> 31 us, 24.1 / 29.1 / 22.0 -> 19.0 / 29.5 / 25.4 fps (one
              run each; the GPU, 32-34 ms a frame, is the limit there). Not measured: moving, sound.
              The author found the sound normal in the plays of 2026-12-28 (heard, not measured)
        - [ ] **The loading takes about 400 s from a USB hard disk** (2026-12-28, headless, 1500 MHz, cold
              cache, X to the world, seen in the frames; one run): 6 GB read by the title, 9.2 GB from the
              drive. The pauses first noted here as "in the world" were in this loading too. Found: its
              worker threads waited for urgent reads behind up to 480 background ones in APR's one
              queue. A queue per priority, bounded (`research/libkernel-spec/apr.md`). Without the bound
              the loading stopped (2 runs of 2). With it the title
              reached the world in 2 runs of 2 that passed the menu (349-364 and 354-369 s after X; the
              one queue 385-400 and 365-380 s, so a small gain at most, not proven), 762 of 1024 places
              free at the lowest sample. Those runs used a build from before the last fix of the waits;
              the final code has run only in the tests. The author stopped the measuring here
              (2026-12-28) and tests by play. The final code played by the author the same day (one
              session of 792 s at 1500 MHz, the three presets, ray tracing and sharpness varied): no stop, no
              kernel error, "a huge gain", 30 fps steady; only the performance preset goes past 30 (the
              title's own flip rate). Which of the fixes gave the gain was not measured apart. The drive
              delivers 1.5 to 1.8 times what the title reads (its read-ahead is 64 MiB; not tried smaller)
        - [x] **The controller about 1 s late in game** (the author's play, 2026-12-28): the title asks
              `scePadRead` for one record every 25 ms, and got the oldest of a queue of 64. Fixed: the
              newest for a read of one record (`research/clean-room/pad.md` 4.6). Played the same
              day: "much better" (the author)
        - [x] **Played on the joined tree** (the author, 2026-12-29, image `v0.1.1-15-g4095911`, titles I and D): "everything
              worked perfectly". Title D: 2623 s until the author closed it, no trap, 86,686 flips
        - [x] **Stopped at a talk with an NPC** (the author's play, 2026-12-28, 490 s into the run): AR-203
              `sceAgcDriverSubmitDcb`: "the pixel shader at 0x22162ec100: no end within 65536 bytes". The
              flat-slot scan (`agc_flat_slot.c`) reads a program to its end; its 64 KiB (`SCAN_MAX`) is
              Ariel's own bound, not the chip's. This title has needed no rewrite in the logs of three
              sessions. Two causes were possible (the stop kept none of the program): a program
              larger than 64 KiB, or memory still empty when the walk read it (zeros read as valid
              instructions). Done the same day, with the author's ok (title F's claim): no fixed bound,
              and empty memory has its own stop, which says whether the code came later and keeps the
              program in `/tmp`. Played the same day for 1566 s with no stop and no kernel error; the
              same talk, many others, cutscenes and quick-time events passed (the author), so the program
              was longer than 64 KiB, not missing. If it ever stops as empty, the
              bound was not the cause: a walk too early, a read not finished, code the GPU writes, or a
              wrong address are left
        - [x] **A raised handler with an equeue's or a sync object's lock held** (noted 2026-12-28 on the
              track's older base; not true of this tree): both waits sleep through `ariel_wait_sleep`
              (`process.h`), which frees the object's lock before it opens the deferred-exception bracket.
              The old order is left only under `ARIEL_VCLOCK`, a test build
        - [ ] **An APR wait that a handler ends the thread in** leaks a little (the review of 2026-12-28, by
              reading): `kernel_apr.c` never takes that waiter off its count (a needless wake at each later
              change), and a submitter's copied buffer stays. No deadlock, no wrong answer. Fix: register
              the wait with an abandon callback, as the equeue does
        - [ ] **A crash in the menu, seen twice** (2026-12-28; once in the first five headless runs, once in
              the nine kept of the later ones): SIGSEGV at `eboot.bin+0x23e896b`,
              address 0x18, thread "AvPlayer", inside the title's own code right after
              `sceAvPlayerEnableStream` in the player's ready event (`titleview_04.mp4`): an object it
              looks up has no component. A race with its main thread is suspected, not proven; the
              run had the new count (no run without it crashed so, two seen)
              The second one: `eboot.bin+0x6ea417a`, address 0x7c, at the same step (`titleview_03.mp4`).
              Both addresses are in one lookup of the title (0x23e88b0 region: a component of an entity
              by its type; the second is the helper it calls): the first time the component was null,
              the second the whole component array. So the listener meets an entity not complete yet, or
              being changed. Ariel gives the ready event as soon as `sceAvPlayerAddSource` returns
              (`avplayer.c`); when a console gives it is not known. Next: which thread builds the entity,
              and how long after AddSource
        - [ ] **It does not end within 2 s of SIGTERM** (2026-12-24, Close title from the Home menu):
              the launcher killed it (SIGKILL), so its end-of-run summary is lost. Cause not known
