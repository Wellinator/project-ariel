# Course review of 2026-11-12: the code audits C4 to C6 (done)

[Back to the index](../REVIEW-2026-11-12.md). The table of audits and C1 to C3 are in [audits-c1-c3](audits-c1-c3.md).

### C4, done 2026-11-13 (session 84)

Read: every error return of `pthread_sync.c`, `pthread_thread.c`, `kernel_sync.c`,
`kernel_signal.c`, `kernel_exception.c`; the trap handler, the fault handler and `ariel_stop`
(`trap.c`); every other writer of the title's errno (`errno_bsd`) and every helper that turns a
variable into `0x80020000 | e` or a POSIX `-1` in `system/libs`. Controls: 19 new checks in
`system/test_trap` (30 in all) and one in `system/test_threads` (144), run first against the
code before the fixes, where 15 and 1 of them failed (each fix below seen); `make -C system
check` green after.

- **Linux errno leaking into `0x80020000 | errno`: none found.** Every glibc result in the five
  files goes through a FreeBSD table first (`pthread_sync.c` `map_linux()`, unmapped values
  printed and answered `EINVAL`; `pthread_create`'s failure mapped at the call); the event flags,
  semaphores, signal calls and exception calls build their errors from FreeBSD constants only.
  The other writers checked the same way: `kernel_file.c` and `kernel_socket.c` convert through
  `bsd_errno()`, `kernel_time.c`, `kernel_sysinfo.c`, `kernel_apr.c`, `kernel_direct.c`'s POSIX
  `mmap` and `sync_on_address.c` set FreeBSD constants. Where Linux and FreeBSD share a number
  below 35 (`EPERM` 1, `ESRCH` 3, `ENOMEM` 12, `EBUSY` 16, `EINVAL` 22) a leak would not have
  shown; none was taken on trust, each path was read.
- **Fixed: a divide by zero or an `int3` ended the run with no report.** The fault handler took
  `SIGSEGV`, `SIGILL` and `SIGBUS` only; a title's integer divide by zero (`SIGFPE`) or a
  breakpoint instruction (`SIGTRAP`) killed the process by the signal's default action, no
  `[fault]` line and no exit 8. Both now get the same report. Check: a divide by zero in a child
  exits 8 with `[fault] SIGFPE at` (before: killed by the signal).
- **Fixed: a stack overflow ended the run with no report.** The handler ran on the faulting
  thread's own stack; on an overflow it faulted again at once and the kernel killed the process
  silently. Every title thread now has a 64 KiB alternate stack (`ariel_altstack_on()`,
  `process.h`; set in `thread_start` and kept for the main thread from
  `ariel_threads_init_main`, `sigaltstack` being per thread, `man 2 sigaltstack`), and the fault
  handler is installed with `SA_ONSTACK`. Ariel's own worker threads have none (no deep
  recursion there). Checks: an unbounded recursion on the main thread and on a second thread each
  exit 8 with their `[fault]` line (before: killed); a title thread created by `scePthreadCreate`
  has the alternate stack set (`test_threads`).
- **Fixed: a raised exception could park a thread inside its stop.** The fault handler ran with
  only its own signal blocked, the trap handler and `ariel_stop` with none: a
  `sceKernelRaiseException` (host `SIGUSR1`) from another title thread, title A's garbage
  collector's stop-the-world, arriving during the report ran the title's handler there, which
  parks the thread on its semaphores, and the run never exited. The fault handler now blocks
  every signal (`sa_mask` full), the trap handler and `ariel_stop` block them first
  (`sigprocmask`, async-signal safe, `man 7 signal-safety`). Check: the `SIGSEGV` action read
  back has `SA_ONSTACK` and `SIGUSR1` in its mask (before: neither). The race itself is not
  reproducible on demand.
- **Fixed: the stopping thread was not named.** The trap, stop and fault lines now end with the
  thread: a title thread by its PS5 name (`ariel_thread_name()`, the main thread "main"), one of
  Ariel's own by its host name (`prctl(PR_GET_NAME)`), so a stop in the submission or flip worker
  reads as Ariel's. Checks: a trap, an `ariel_stop` and a fault each name the thread (before:
  none did).
- **The title's own fault handlers: recorded, not delivered (unchanged, now named).** A title may
  install a handler for 4, 8, 10 and 11 (`kernel_exception.c`); on the console that handler runs
  on the fault, here the run ends. The fault report now says so when the title installed one for
  that signal (FreeBSD numbers, `sys/sys/signal.h`), so a stop the console would not make is not
  read as the title's defect. Check: with a handler for 8 recorded, the `SIGFPE` report names it;
  with none for 11, the `SIGSEGV` report does not. Delivery stays in `TODO/part3-queue-history-optional.md` (exceptions,
  "fault delivery").
- **The raised exception's own path: no defect found.** `on_raise` runs on the thread's own stack
  (the title's handler reads the interrupted stack pointer from the context, not its own frame),
  saves and restores both errnos, and defers inside Ariel's locked sections; the raiser blocks its
  own copy while it holds the target's lock. The deferral covers `kernel_sync.c` only, as recorded
  (`TODO/part3-queue-history-optional.md`).

### C5, done 2026-11-13 (session 85)

Read: every exported function of the service libraries in `system/libs` (the NP and network
libraries, `np_*.c`, `net.c`, `net_ctl.c`, `http.c`, `http2.c`, `ssl.c`, `voice_qos.c`,
`remoteplay.c`; the system and user libraries, `savedata.c`, `user_service.c`,
`system_service.c`, `app_content.c`, `game_update.c`, `playgo.c`, `common_dialog.c`, `ime.c`,
`share.c`, `call_time.c`, `ulobjmgr.c`, `sysmodule.c`, `coredump.c`, `razor_cpu.c`, `random.c`;
the input and media libraries, `pad.c`, `keyboard.c`, `mouse.c`, `audio_in.c`, `audio_out.c`,
`audio_out2.c`, `rtc.c`, `ajm.c`, `avplayer.c` and `json2.c`'s entry points), each success path
against its spec and this file's known deviations; the spec's sources against the ranks of
`docs/PS5-ALIGNMENT.md`. Not read again: `ngs2.c`, `videoout.c`, the `agc*` and `kernel_*` files
(C1-C4). `avplayer.c`'s decoder internals and `json2.c`'s parser were skimmed only. Controls: the
new checks of `test_savedata` (134 in all), `test_net` (209), `test_ajm` (31) and
`test_avplayer` (54) run against the code before the fixes, where 2, 2, 1 and 1 of them failed
(each fix below seen); `make -C system check` green after.

- **Fixed: a save-data delete naming another title removed this title's save.**
  `sceSaveDataDelete` did not read the record's title id (AnyPS5 does not either); a delete of
  another title's `NAME` removed this title's `NAME` and answered 0. It now stops the run, named:
  the console's answer is not known, and AnyPS5 stops a mount of another title's save
  (`Export.cpp:2094`). Check: the delete stops and this title's save is still there (before: 0
  and the save gone); the title's own id and none still delete.
- **Fixed: the web API's bound of 16 contexts counted every id.** `sceNpWebApi2Initialize` took
  the shared counter (user contexts, push handles, filters, callbacks) as its bound, so a library
  context made after 16 ids of any kind stopped the run. The bound now counts the live library
  contexts. Checks: a library context after 20 more ids, and 16 live, go on (before: both
  stopped); a 17th live one stops.
- **Fixed: AvPlayer answered a code no source gives.** `sceAvPlayerChangeStream` while playing
  answered OPERATION_FAILED; AnyPS5 switches decoders there. It now stops the run, named, until
  the switch is written. Check, on a second test clip with two audio streams made at build time:
  the switch works before Start and stops while playing (before: the code answered).
- **Fixed: an Ajm instance id could repeat a live one.** The slot counter wraps at 0x4000 and did
  not skip ids still live. Check: 0x4010 creates past the wrap never hand out a live instance's
  id (before: one did).
- **Recorded: successes that drop the behaviour.** Now rows of `docs/PS5-ALIGNMENT.md`'s known
  deviations: trophy events logged, not recorded (`np_uds.c`; libSceNpTrophy2 has no store yet;
  stopping would end title A's play at its first trophy, the store is in `TODO/part3-queue-history-optional.md`);
  libSceAudioIn with no microphone; system screens a title asks for answering 0 with nothing
  shown, and `SetNoticeScreenSkipFlag` not kept. Recorded in the specs: the save-data memory's
  icon dropped (AnyPS5 does the same), `GetEventResult` not filtering by user or type, mount3's
  resource and system blocks logged only. The AudioOut2 deviation line and its row now say what
  the code does (the controller's speaker in the main mix, the vibration dropped, not a stop).
- **Recorded: the rank of the sources.** 21 specs now say which rank decides their answers (17
  with a "Rank" paragraph above their sources; AvPlayer, whose "level 2" was level 3; coredump;
  RazorCpu and ulobjmgr; sysmodule, where AnyPS5 and Kyty disagree and Kyty's 0 is kept), most
  of them rank 6, one emulator alone; `remoteplay.c` and `audio_in.c`, with no spec, say it in
  their header. `import-coverage/table.md` no longer calls RazorCpu's 0 the console's answer.
- **Stale text fixed:** the save-data spec's first-lot paths, its "no `.blocks` file" and "left
  to trap" lines; the network spec's "nothing reaches a network"; the UDS spec's "until
  libSceNpTrophy2 exists".
- **Not fixed, noted:** `json2.c`'s `Parser::parse` before `initialize` answers the allocation
  error where `serialize` checks the initialisation first; the console's answer is not known
  (no source), so it stays as it is. `pad.c` logs "kept" for a vibration on a special handle,
  where nothing is kept (log text only).

### C6, done 2026-11-13 (session 86)

Read: every file of `sdk/src` with its header, in three groups (the packets and graphics:
`pm4.h`, `cmdbuf.c`, `ring.c`, `gfx.c`, `draw.c`; compute, descriptors and the blob loaders:
`compute.c`, `desc.c`, `shader.c`, `texture.c`, `heap.c`, `device.c`; the devices: `display.c`,
`audio.c`, `pad.c`). Checked against Mesa 26.2.6 (`sid.h`, `gfx10.json`, `gfx10-rsrc.json`),
the kernel's `nvd.h` and libdrm's `xf86drmMode.c`. Controls: the new `tests/graphics/sdk_bounds_test`
(20 checks) and one new refusal in `tests/graphics/texture_test` (86 checks) run against the SDK at
`HEAD` before the fixes, where 9 and 1 of them failed (each fix below seen; the NULL block as a
crash in a child process); `make check` in `phase3`, `system` and `phase7` green after.

- **Clean: the packets and the registers.** Every type-3 header count matches the dwords
  written (24 emit sites in the graphics files, 7 in compute; the NOP pad's header-only form
  included). The 19 opcodes match `sid.h`; the context, SH and uconfig bases and the
  `(reg - base) >> 2` offsets match `sid.h` and `nvd.h`; 196 register addresses (every `R_*`, the
  preamble, initial-context and fixed-state tables) and every field position used match
  `gfx10.json`, the descriptors' fields and enums match `gfx10-rsrc.json`. DB_DEPTH_INFO 0x2803C
  is `DB_RESERVED_REG_2` there, as `draw.h` already says.
- **Clean: the `.asb` loader before its CRCs.** The size is checked before the magic, the
  version's own header size before its fields and the header CRC (a constant range per
  version); the code range is checked in 64 bits, after the header and 256-aligned, before the
  code CRC; user and resource counts are bounded before indexing. No crafted file found that
  reads out of bounds.
- **Fixed: a short `.atx` blob read past its end.** A blob of 432..511 bytes (the header and
  part of the gap before the data at 512) made `bytes - data_offset` wrap, so any data size
  passed and the data CRC read past the blob. Check: a 480-byte cut is refused (before: parsed,
  the CRC read the bytes beyond the cut).
- **Fixed: four wrapped sums that passed a room check.** `ariel_cmd_set_scissor()` (`x + w`),
  `ariel_frame_alloc()` (the align-up and `off + size`), `ariel_pm4_fill_dw()` (the chunk count
  times 7 in 32 bits; the fill and copy then wrote past the command buffer, at sizes from about
  585 TiB, never reached by the callers). Checks: each wrapped request refused, its valid
  neighbour taken (before: the four taken, a fill count of 7 dwords for 2^32 + 1 chunks).
- **Fixed: `ariel_cmd_set_sh_regs()` had no end bound.** A run past 0xC000 went into the
  uconfig range; it now stays below `ARIEL_SH_REG_END` (moved to `compute.h`, `sid.h`
  `SI_SH_REG_END`) and its count inside COUNT[29:16]. Check: 0xBFFC + 2 and 0xC000 refused.
- **Fixed: COMPUTE_PGM_HI was not masked.** It is DATA[7:0]; a compute shader in a va32 heap
  (high bits 0xFFFF8000) set the reserved bits. Masked as the graphics stages already were.
  Check: PGM_HI is 0x80 for such an address (before: 0xFFFF80).
- **Fixed: a NULL argument block was copied.** `ariel_frame_dispatch()` copied `args` into the
  kernarg before the table's check refused `arg_bytes && !args`. Check: refused (before: crash).
- **Fixed: the flip's EBUSY bound counted the display's whole life.** `ariel_display_flip()`
  compared the lifetime statistic `flip_ebusy` with 1000, so after 1000 EBUSYs in a long run
  any later one stopped the run (`videoout.c`: "the modeset or the flip was refused"). It now
  counts the call's own EBUSYs, and a failed dispatch ends the loop. Not testable offline (no
  DRM device); `run-b-away` covers it. **Open:** a time bound (the worst case is still about
  17 s in one call, outside the worker's 1 s bound, which starts after the flip returns)
  changed the call's contract: **done 2026-11-13** (`sdk/PROPOSAL-display-flip-bound.md` A).
- **Citations added:** `ARIEL_CONTEXT_REG_END` (`nvd.h`, 0xa400 dwords; Mesa's `SI_` end is
  wider) and `ARIEL_UCONFIG_REG_END` (`sid.h`); `display.h`'s libdrm line said version 4 for
  `page_flip_handler2`, which `drmHandleEvent` calls from version 3.
- **Not changed, noted:** limits that are Ariel's own choices and say so nowhere (the `.asb`
  block of 1024, `ARIEL_CS_MAX_ARG_BYTES`, the resource table's 64 KiB, the audio open's 16
  retries, the pad's 1 s rescan and 256 event nodes, the uevent buffer of 4096 bytes); the
  helpers' `vgprs > 256` and the 16384 viewport limit without a source line; `shader.h`'s
  header text describing only v1 / v2 and calling graphics blobs "v3" (v3..v6 now); the audio
  close's DRAIN without a time bound; `ariel_cmd_end()` with a `pad_dw` of 0 (the device gives
  8). Polish, not defects.

