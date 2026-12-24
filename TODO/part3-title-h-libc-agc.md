# TODO: Part III: title H, libc batches and class A lots

Part of the TODO index: [`TODO.md`](../TODO.md). Part III, title H second part: libc internal batches, Lots 4 to 12 (class A rows: AgcDriver, VideoOut, Ampr, Json2, SaveData, Agc 12a-12d, Net class B).

    - [x] `sdk/PROPOSAL-libc-internal.md` **approved A** (2026-11-09): H's `libc.prx` is a stub
          (1,872 of 1,874 function exports at one `xor eax, eax; ret`); Ariel supplies its 158
          libSceLibcInternal functions
      - [x] Step 1: the loader recognises a stub `libc.prx` (`[check] libc.prx: N of M ...`),
            offers none of its functions, loads no second instance; the retail `libc.prx` files
            are not taken for stubs (coverage of the four titles)
      - [x] Batch "libc 1" (`research/libkernel-spec/libc1.md`): the heap on flexible memory,
            `sceLibcMspace*` (Ariel's allocator), 92 thin functions (70 bound to glibc's own);
            `test_libc_core` 96 + 2 controls. Board `20261109-190737-system`: run-a, run-b 45 s
            exit 0, run-c unchanged, run-h to `_init_env` at its entry (51 + 1 data left)
      - [x] Batch "libc 2" (`research/libkernel-spec/libc2.md`): stdio on Ariel's FILE (0x1c8
            bytes, FreeBSD's `__sFILE` head, a glibc cookie stream over Ariel's descriptors),
            the printf family, `strerror` (AnyPS5's console text), time, `setjmp` / `longjmp`
            (FreeBSD's `jmp_buf`), `exit` / `atexit` / `abort`, `__isthreaded` 1; `test_stdio`
            106 + 2 controls. Board `20261109-192952-system`: run-a, run-b 45 s exit 0, run-c
            unchanged, run-h through its start-up (log `freopen`, threads, its GL on AGC, four
            programs built) to libSceAgc `kW3GLb7QfPg` (`eboot.bin+0x27178a`, name not known)
    - [x] Batch 3, H's part (`research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md`, `libSceAgcDriver-spec/batch-3-and-lot-4.md`,
          `libSceVideoOut-spec.md`, "Batch 3"): `sceAgcInit(version)`, `sceAgcGetRegisterDefaults()`
          (version 11's table, 8-byte type entries; every table now carries its per-bank
          register counts at 0x20 and contiguous banks, which H walks), `sceAgcDcbSetIndexSize`,
          `sceAgcLinkShaders`; `sceAgcDriverGetTFRing`, the driver's rendering wait and its size;
          `sceVideoOutGetResolutionStatus`, `WaitVblank`, `UnregisterBuffers`, `Close`. test_agc
          54, test_agc_cb 217, test_agc_shader 72, test_agc_driver 48, test_videoout 131, each
          with controls. Board `20261109-213014-system`: run-h creates its shaders, links them,
          opens the port, registers two 3840 x 2160 buffers, draws and submits (done on the GPU
          in 156 us), then stops at libSceHttp `sceHttpInit` (class B). `20261109-213110-system`:
          run-a, run-b 45 s exit 0, run-c unchanged
    - [x] Lot 4, title A and C's job manager (`research/libSceAgcDriver-spec/batch-3-and-lot-4.md`, "Lot 4"):
          `sceAgcDriverSubmitMultiDcbs` / `AgrSubmitMultiDcbs` (one SubmitDcb per buffer), the
          debug side (validation, capture, trace: a retail system's answers), workload streams;
          libSceRazorCpu's 3 job-manager markers, ulobjmgr's 2 (`razor_cpu.c`, `ulobjmgr.c`).
          test_agc_driver 74, test_agc_submit 28 + control, test_kbatch3 154. Unbound 468 -> 447
          (A 303, C 341). Board `20261110-123906-system`: A's 45 s calls none of the lot (no
          MultiDcbs, Razor, ulobjmgr or `GetShaderDebuggingStatus`); C stops at
          `scePlayGoInitialize` first. Left: C past PlayGo; `SubmitAcb` / `SubmitMultiAcbs`
    - [x] Lot 5, libSceVideoOut's class A (`research/libSceVideoOut-spec.md`, "Lot 5"): the
          vblank event and status on the port's grid (C), the output options (C), gamma recorded
          but not applied (B), the DCC clear colour change (A; a layout change stops). Each read
          from the titles' own call sites; the status's flags 0x04 and third word from a
          console measurement (rank 4 over AnyPS5's zeros). test_videoout 178 + control.
          Unbound 447 -> 441 (A 302, B 21, C 338). Board `20261110-123906-system`: A and B call
          none of the lot in 45 s, no regression; C stops at PlayGo first. Left: C past PlayGo
    - [x] Lot 6, libSceAmpr's class A (`research/libkernel-spec/apr.md`, "Lot 6"): title C's 8,
          destructors, ClearBuffer, GetSize / GetCurrentOffset, the two record sizes (Ariel's
          own records, which C measures its free space against) and WriteKernelEventQueue, which
          the APR worker runs as an EVFILT_AMPR trigger. test_files 275 + control. Unbound
          441 -> 433 (C 330). Board `20261110-123906-system`: C stops at PlayGo before the APR;
          A's own APR reads run, no "[apr] event" line. Left: C past PlayGo (a "triggered again"
          line would mean C depends on AnyPS5's list of pending triggers)
    - [x] Lot 7, libSceJson2's class A (`research/libSceJson2-spec.md`, "Lot 7"): A and C's
          libSceNpCppWebApi.prx and C's eboot: Array (push_back, size, back), the Value
          constructors, set, getters, lookups, referArray / referObject, Object clear / copy,
          String (), = and length, Initializer::terminate, Parser::parse (the module's own
          decimal conversion) and Value::serialize. test_json2 103 + 3 controls. Unbound
          433 -> 405 (A 275, C 302). Board `20261110-123906-system`: A only initializes
          (Initializer, InitParameter2), no parse or serialize in 45 s. Left: C past PlayGo
    - [x] Lot 8, libSceSaveData_native's class A (`research/libSceSaveData-spec.md`, "Lot 8"):
          A's SaveData.prx Backup (event queued, nothing copied) and TransferringMountPs4
          (NOT_FOUND), C's Convert (NOT_FOUND without the save, else a type-5 event) and
          GetConvertProgress; GetEventResult now takes from a queue. test_savedata 131 + a
          control (queue order). Unbound 405 -> 401 (A 273, C 300). Board
          `20261110-123906-system`: A mounts savedata1-4 (NOT_FOUND, as before), no backup or
          transferringMountPs4 line. Left: C past PlayGo (a save that exists sends C to its
          conversion screen and the dialog)
    - [x] Lot 9, libSceLibcInternalExt's class A (`research/libkernel-spec/libc-ext.md`): a real
          libc.prx's sceLibcInternalBacktraceForGame (one line) and HeapErrorReportForGame (the
          console's lines, then the caller traps), read at A's call sites; the stub libc.prx's
          malloc / free / posix_memalign bound to Ariel's heap. test_libc_internal 92 + control
          2. Unbound 401 -> 396 (A 271, B 19, C 298, H 38). Nothing to see on the board unless
          a heap breaks
    - [x] Lot 10, libScePosix's class A (`research/libkernel-spec/sockets.md`, "Lot 10"):
          inet_pton = libkernel's __inet_pton; sendmsg / recvmsg rebuild FreeBSD's 48-byte
          msghdr (A's socket layer sends buffer lists); control data stops. test_ksocket 98 +
          control 2. Unbound 396 -> 393 (A 268, B 19, C 297, H 38). Not reached on the board
          yet
    - [x] Lot 11, the four single class A rows, each read at its call site: AudioOut2
          PortGetState (C reads flags bit 0), Pad bias correction (no sensor), UserService
          GetForegroundUser (the only user), SystemService LoadExec: "exit" ends the run
          with 0 (title H quits so), another executable stops, named. Unbound 393 -> 389
          (A 267, B 19, C 294, H 36)
    - Lot 12, libSceAgc's 86 class A rows (A and C) and AgcDriver SubmitAcb / SubmitMultiAcbs,
      split by the problem each group shares (2026-11-10):
      - [x] 12a, the 40 `*GetSize`: the console's sizes (prosper `agc_size_*` rows), each
            sibling Ariel has writes exactly that size (`research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md`, "Lot
            12a"). test_agc_cb 241. Unbound 389 -> 349 (A 232, B 19, C 254, H 36)
      - [x] 12b, Dcb / Cb register writes and flow: DcbSet{Cx,Sh,Uc}RegisterDirect,
            CbSetUcRegisterRangeDirect, CbSetUcRegistersDirect, CbCondWrite, CbBranch,
            DcbCopyData, DcbRewind: the console's words where prosper has rows, AnyPS5's packing
            for the rest (`research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md`, "Lot 12b"). The submission takes
            SET_CONTEXT_REG, COPY_DATA and COND_WRITE between GPU-visible memory and a valid
            REWIND; it stops, naming them, on CbBranch's COND_INDIRECT_BUFFER (buffers not
            followed, as DcbJump), a clear REWIND, and copies / conditional writes to or from
            registers. test_agc_cb 265, test_agc_submit 83. Unbound 349 -> 340 (A 223, C 245)
      - [ ] `sceAgcCbMemsetExclusive` (A, C; from libSceJobManager): not a packet. AnyPS5's note
            (`docs/dev/debt/libSceAgc.md`, a third party's disassembly of a later firmware, not
            measured) says the console dispatches an internal compute shader of its own (SH
            registers, 9 user-data registers with the 16-byte pattern, a 16x1x1 dispatch); its
            code is in no source Ariel has. Left unbound (a trap names it) until the shader's
            behaviour has a source, or a title's call site shows what the memset must leave
      - [ ] `sceAgcLinkShaders` (H), its own step: the order of the 34 context pairs and the third
            argument (Ariel refuses it; it may be the hull shader), `research/clean-room/agc-shader-facts.md`
            section 8
      - [x] The submission following DcbJump targets (INDIRECT_BUFFER, 2026-11-13,
            `sdk/PROPOSAL-dcb-jump.md` 1B: on the CPU, as AnyPS5; `test_agc_submit` +12)
      - [ ] The submission following CbBranch targets (COND_INDIRECT_BUFFER): its comparison
            and both buffers; no title has carried it yet
      - [ ] 12c, the compute queue (CopyData done, 12c-1; Acb: AcquireMem's kin, AtomicGds/Mem, CondExec,
            DispatchIndirect, Jump, MemSemaphore, markers, PrimeUtcl2, ResetQueue, Rewind,
            SetFlip, Workload*, WaitUntilSafeForRendering) and AgcDriver SubmitAcb /
            SubmitMultiAcbs: they need a compute queue in the submission. Proposed 2026-11-11,
            `sdk/PROPOSAL-compute-queue.md` (C submits on two compute queues; amended: a KFD
            queue per title queue after a board probe); approved 2026-11-11 (1A, 2A, 3A, 4A).
            Step 1 done: `ariel_cmd_compute_system_preamble()`, `tests/graphics/draw_ib_test` section 13
            against RADV (gfx1013 graphics preamble's block and navi10's compute queue). Question 5
            decided 2026-11-11 (Mesa disables the BC-250's compute queues, wrong results, cause
            unknown): 1A kept, the probe checks a dispatch's output. Step 2 run once 2026-11-12
            (`system/kfd_probe.c`, `20261112-091725-system`): ACQUIRE_VM yes, graphics after it
            yes, one queue yes, the second queue's CREATE_QUEUE EIO and the board hung (power
            cycle). 1B taken by the approved rule. Next: read the kernel log of that boot
            (`journalctl -k -b -1`, no GPU work) once the board is back; then step 3 with 1B.
            KFD and any compute-queue run on the board only with the author present
            (`tests/plans/system-kfd.tests`; 1B uses amdgpu's kernel compute queues, the ones Mesa
            turns off on this board). Steps 4 and 6 done 2026-11-12 offline: SubmitAcb /
            SubmitMultiAcbs bound (AnyPS5's queue ranges), the compute walk, a worker per title
            queue, the 2 s stop naming the queue and its waits; `test_agc_submit` 127 against
            fake `cq_*` ops (controls: the same draw passes with the flag off, a second buffer on
            the held queue waits). On the board the `cq_*` ops are null: C now stops at its first
            SubmitAcb by name ("the compute queue's GPU side is not written yet") until step 3.
            Steps 3 (1B: an amdgpu context per title queue, compute ring 0) and 5 (the
            COPY_DATA values of each queue's first four buffers) done 2026-11-12 offline,
            before the hung boot's log was read (author's choice); `test_agc_submit` 130.
            Left: read that log when the board is back (a probe fault reopens 1A); step 7,
            `tests/plans/system-cq.tests` (`run-c` moved there), then run-a / run-b, only with the
            author present
      - [x] Class A step 1 (2026-11-13, `research/libSceAgc-spec/class-a.md`, "Class A, step 1"): the
            Acb markers (Push, Pop, PushSpan, Set, SetSpan), ResetQueue, Jump, CondExec,
            DispatchIndirect, Rewind; the compute walk takes COND_EXEC and the compute
            DISPATCH_INDIRECT and follows the Acb jump on the CPU. test_agc_cb 344,
            test_agc_submit 204. Unbound 227 -> 217 (A 159, C 147). Not run on the board
      - [x] Class A step 2 (2026-11-14, `research/libSceAgc-spec/class-a.md`, "Class A, step 2"):
            AcbAtomicMem (the console's argument order, read in the job manager's thunk) and
            AcbMemSemaphore; the compute walk takes ATOMIC_MEM (address checked for the
            operation's width; a looping one stops) and stops on MEM_SEMAPHORE by name.
            test_agc_cb 353, test_agc_submit 208. Unbound 217 -> 215 (A 157, C 145). Not run
            on the board
      - [x] Class A step 3 (2026-11-14, `research/libSceAgc-spec/class-a.md`, "Class A, step 3"):
            AcbSetFlip and AcbWaitUntilSafeForRendering (null for a closed port, the Dcb forms'
            private NOPs for an open one), the three AcbSetWorkload* (the words measured on a
            PS5, firmware 13.60). The compute submission stops by name at a flip, a rendering
            wait, the workload tag's register write and the ATOMIC_MEM on the console's workload
            table. test_agc_cb 383, test_agc_submit 217. Unbound 215 -> 210 (A 152, C 140). Not
            run on the board
      - [x] Class A step 4 (no code): AcbAtomicGds_0900 and AcbPrimeUtcl2 stay unbound, each
            with the reason (`research/libSceAgc-spec/class-a.md`, "Class A, step 4"): dw1 bit 16 not
            settled by three rows; PrimeUtcl2's second argument never shown. The job manager's
            thunks confirm the fourth argument is a page count (`shr r8, 0xc` at `+0xa000`) and
            have no static callers. Closing them needs a PS5 probe or a trap line with arguments
      - [ ] Optional: the `[trap]` line logs the six integer argument registers (check first
            that the trap stub can keep them), so the first run that reaches an unbound function
            shows its arguments
      - [ ] Proposal: flips, rendering waits and the workload table on a compute queue (the
            compute worker has interrupt marks only; the table at 0xfe003a000 is the system's).
            Waits: no board log of A or C (271 logs) calls RegisterWorkloadStream or the Acb
            flip / wait / workload writers; write it when a run stops at one of them
      - [x] Class B step 1 (2026-11-14, `research/libSceNet-spec/class-b-steps-1-3.md`, "Class B, step 1"):
            libSceNet's Bind, Listen, Accept, Getsockname, Getsockopt (0x1105 / 0x1106 / 0x1109
            read back as microseconds), Sendto, Recvfrom on libkernel's calls; InetPton by the
            PS5's measured text rules (an IPv6 conversion into a null destination stops),
            InetNtop. test_net 414. Unbound 210 -> 201 (A 143, B 15, C 134). Not run on the board
      - [x] Class B step 2 (2026-11-14, `research/libSceNet-spec/class-b-steps-1-3.md`, "Class B, step 2"):
            libSceNet's epoll Create / Control / Wait / Destroy, one board kernel epoll per id
            (control checks in the module's order, prosper's reading; a destroy wakes a waiter
            with EBADF). test_net 466. Unbound 201 -> 197 (A 139, C 130). Not run on the board
      - [x] Class B step 3 (2026-11-14, `research/libSceNet-spec/class-b-steps-1-3.md`, "Class B, step 3"): the
            resolver's GetError (the last lookup's answer), StartAton (reverse lookup, a name
            required) and StartNtoaMultipleRecords (up to ten records); unknown flags and times
            and a name longer than len stop. test_net 521. Unbound 197 -> 194 (A 137, C 129).
            Not run on the board
      - [x] Class B step 4 (2026-11-15, `research/libSceNet-spec/class-b-steps-4-6.md`, "Class B, step 4"):
            GetSockInfo. A and C call it once each, s 0 or above, n 1, flags 0, and read only
            the receive queue (+0x2c); the sourced fields written, the others 0; the list
            (s below 0), a listening socket and a queued datagram stop. test_net 557. Unbound
            194 -> 193 (A 136, C 128). Not run on the board
      - [x] Class B step 5 (2026-11-15, `research/libSceNet-spec/class-b-steps-4-6.md`, "Class B, step 5"):
            SocketAbort (A), after `sdk/PROPOSAL-net-abort.md` (two steps below). Step 2:
            the calls blocked on the socket end with EINTR, the socket and its data kept,
            ENOTBLK with nothing blocked; flags other than 0 and a socket in a waited-on epoll
            stop. test_net 634, 4 planted defects fail. Unbound 193 -> 192 (A 135). The abort
            not reached on the board yet
      - [x] Class B step 6 (2026-11-15, `research/libSceNet-spec/class-b-steps-4-6.md`, "Class B, step 6"):
            the four unnamed NIDs are Htonl, Htons, Ntohl, Ntohs (shadPS4's table, hashes
            checked): bytes swapped, 16-bit answers zero-extended, errno kept. test_net 649.
            Unbound 192 -> 188 (A 133, C 124); libSceNet complete. coverage.py's candidates
            drop AnyPS5's `_nid_postfix` suffix (2 Videodec2 NIDs named too). Not run on the
            board. Next in class B: libSceHttp2 (18), libSceSsl (10)
      - [ ] Class B step 7, libSceHttp2's 18 (A 11, A and C 4, C 3): call sites read
            2026-11-15 (A synchronous, cookie box, SSL options and callback; C asynchronous,
            a user event on its own equeue, `WaitAsync` polled for `0x817B1079`) and proposed:
            `sdk/PROPOSAL-http2.md` (1A shared HTTP/1.x engine, 2A synchronous calls with the
            measured codes, 3A asynchronous operations on a thread, 4A cookie store, 5A SSL
            options / callback / auth). Approved 2026-11-15. Step 1a done the same day: the
            engine shared in `http_xfer.c` (`test_http` 225 unchanged, control caught). Step 1b
            done the same day: the 8 synchronous calls (`SendRequest`, `ReadData`,
            `GetStatusCode`, `GetResponseContentLength`, `GetAllResponseHeaders`,
            `SetRequest(No)ContentLength`, `AbortRequest`) with the measured codes, one connection
            per request, redirects up to 6; the engine's codes per wait phase, 0 = a named stop
            (`research/libSceHttp2-spec/sending-and-reading.md` "Sending and reading", `test_http2` 130 checks, 14 of
            14 planted defects caught). Unbound 18 -> 10 for libSceHttp2. Not run on the board.
            Step 2 done the same day: `SslEnableOption` / `SslDisableOption` (context too),
            `SetSslCallback`, `SetAuthEnabled`; `https://` with the checks read after the
            handshake, the seven measured handshake codes passed on, the callback after each
            handshake (a refusal stops), a challenge stopping only with authentication on
            (`research/libSceHttp2-spec/https.md` "https://", `test_http2` 191 checks, 17 of 17 planted
            defects caught). Unbound 10 -> 6. Not run on the board. Step 3 done the same day:
            `CreateCookieBox` (pool mapped as flexible memory), `SetCookieBox`, `CookieFlush`,
            AnyPS5's cookie store in `http2_cookie.c` (`Set-Cookie` per response and hop, one
            `cookie` field; `research/libSceHttp2-spec/cookies.md` "Cookies", `test_http2` 229 checks, 16
            of 16 planted defects caught). Unbound 6 -> 3 (C's asynchronous calls). Not run on
            the board. Step 4 done 2026-11-16: `SendRequestAsync` (chunks kept to the content
            length, sent with the last), `ReadDataAsync`, `WaitAsync` (`0x817B1079` when nothing
            is ready), results queued and the option's user event triggered, as C's code reads
            them over AnyPS5's module reading (`research/libSceHttp2-spec/async.md` "Asynchronous
            calls", `test_http2` 292 checks, 14 of 14 planted defects caught, AnyPS5's reading
            among them). Unbound 3 -> 0 (A 118, C 117 in all; class B 64). The redirect callback (C
            sets one on every request) is called before each redirect since 2026-11-16
            (`sdk/PROPOSAL-http2.md` amendment 1, 1A; `test_http2` 314 checks, 9 of 9 planted
            defects caught). Not run on the board
      - [x] The rest of libSceNet (4): the four unnamed NIDs (step 6). SocketAbort (A) read
            2026-11-15 (one call in A's PSN.prx, flags 0, then a close of the same socket) and proposed:
            `sdk/PROPOSAL-net-abort.md`, approved 2026-11-15 (1A 2A 3A 4A). Step 1 done
            2026-11-15: the eight blocking socket calls wait in ppoll on the socket and an
            eventfd (FreeBSD 11's timeout rules; accept and connect have none now), the test
            hook ariel_socket_wake ends them with EINTR; test_net 568 -> 606, the old code
            fails 20. Board: run-a, run-b, run-h PASS (20261115-122030-system; H 8 https 200).
            Step 2 done (above). Four unnamed NIDs (`iWQWrwiSt8A` is called in
            A's PSN.prx just before a sceNetBind, its 16-bit answer stored in the address:
            look for the name); then libSceHttp2 (18), libSceSsl (10)
      - [x] 12d-1, the shader / state functions JobManager imports: UpdatePrimState,
            GetGsPrimPayload, GetGsOversubscription, Get/SetShaderInstrumentation,
            UpdateInterpolantMapping_10000 (`research/libSceAgc-spec/lots-12c-12d.md`, "Lot 12d-1"); OpenAGC's
            and AnyPS5's oversubscription formulas differ (4 of 11 test vectors): OpenAGC's taken,
            every call counts where AnyPS5's differs. test_agc_shader 109. Unbound 340 -> 334
            (A 217, C 239)
      - [x] 12d-2, shader fusion: FuseShaderHalves_0200, GetFusedShaderSize_0080 (A, B, C; title
            eboots and JobManager; `research/libSceAgc-spec/lots-12c-12d.md`, "Lot 12d-2"). The halves stay in
            place (the size asks room for the back half's SH registers only): the back half's
            header, its registers merged (AnyPS5's rules, the only source), the front half's
            address in PGM_LO_ES / _LS. Sony's wrappers refuse null pointers (0x8a6c000a) and clear
            user_data after. test_agc_shader 151. Unbound 253 -> 251 (A 184, B 17, C 172). Not run
            on the board: the first fusion prints `[agc] fused halves 0`; the s[6:7] board test
            below still decides whether a fused geometry stage runs
      - [x] 12d-3, patches / semaphores: BranchPatchSetThenTarget_0300,
            JumpPatchSetTarget_0300, SetCxRegIndirectPatchSetNumRegisters, GetSemaphoreLabel,
            Set(Amm)SemaphoreMemory, SetNop, SetPacketPredication (`research/libSceAgc-spec/lots-12c-12d.md`,
            "Lot 12d-3"; AnyPS5 the only source). The callers' wrappers make the plain patch forms
            the `_0300` ones with policy 0; JobManager hands the label to `sceAgcAcbMemSemaphore`
            (still unbound). The semaphore registration skips the firmware's libkernel check and
            driver notice (refusals not known). A predicated Ariel flip / wait stops the walk.
            test_agc_cb 314, test_agc 92, test_agc_submit 136. Unbound 251 -> 243 (A 180, C 165). Not
            run on the board
