# Part III, step 4: the title's code runs, up to the first missing function

Part of [Part III](../README.md).

## Step 4: the title's code runs, up to the first missing function (2026-11-07, started)

`ariel-run --until-trap [--run-for SECONDS]` loads as in step 3, then: the title's TLS image copied to the top of the
loader's only TLS block (its end checked against `%fs:0` at every run); each shipped module's
`DT_INIT` called as `init(0, NULL, NULL)`, `libc.prx` first (Kyty `4733b7e` `RuntimeLinker.cpp`
`StartAllModules`, level 3: a PS4 emulator; the PS5's own order and arguments are not measured);
then the entry with `rdi` = `{u64 argc = 1, argv[0], NULL}` and `rsi` = an exit handler (Kyty
`run_entry`; AnyPS5 `6c1efc7` `docs/dev/ARCHITECTURE.md` "Main-module entry registers": the
same block shape, "not measured" on the console). The run ends at the first import nothing
provides, printed with library, NID, name (`system/libs/nid_names.tsv`, from `ps5scan.py names
--tsv`) and caller (module+offset); a fault prints the faulting code the same way. Ariel's
functions log every call while the run is brought up.

The first functions, written in the order the titles call them (`system/libs/kernel_rtld.c`):
`sceKernelGetProcParam`, `_sceKernelSetThreadDtors`, `_sceKernelSetThreadAtexitCount`,
`_sceKernelSetThreadAtexitReport`. The last three were among the 12 NIDs AnyPS5's identifiers did
not name; hashing Kyty's identifiers with the `sce` / `_sce` prefixes named 10 of the 12 (the
hash confirms each name); the specification work named the last two from AnyPS5's `Api.hpp`
(`__stack_chk_fail`, `_is_signal_return`; `research/III-libkernel-spec.md`).

**`20261107-141340-system`, 8/8 on the board** (the step-3 cases again, and):

| | Title A | Title B |
|---|---|---|
| Code that ran | `libc.prx`'s `DT_INIT` (Sony's code) | `libc.prx`'s `DT_INIT` |
| Calls into Ariel | `sceKernelGetProcParam` | the three `_sceKernelSetThread*` registrations, `sceKernelGetProcParam` |
| Stop | `_sceKernelRtldSetApplicationHeapAPI`, called from `libc.prx+0x6183` | `sceKernelGetSanitizerMallocReplaceExternal`, from `libc.prx+0x625e` |

Control (`--control data-entry`: jump to the process parameters, a non-executable page): the run
ends in a fault (SIGSEGV at `eboot.bin+0x20d1088` / `+0x1a40ac8`) and the check sees it. A first
control, entering one byte past the entry, still ran valid code and ended at a clean trap: replaced.
From here, each missing function is written in the order the titles ask for it, from the
specification in `research/III-libkernel-spec.md`.

**The pthread synchronisation objects** (`system/libs/pthread_sync.c`, from
`research/libkernel-spec/threads_sync_objects.md`): all 55 exports of the group the two titles
import, the `scePthread*` names and the POSIX `pthread_*` ones (in `libScePosix`, and the few the
titles import from `libkernel`). The title's 8-byte slot holds a pointer to an Ariel object; zero
and the adaptive initializer `1` are created on first use by a compare-and-swap; destroy writes
the sentinel (mutex 2, cond / rwlock 1). Each function computes a FreeBSD errno; the `sce` name
returns `0x80020000 | errno`, the POSIX name the bare number, and no glibc result is passed
through (Linux numbers differ). Mutexes keep the PS5 type, owner and recursion count over a glibc
NORMAL mutex; the rwlock is Ariel's own (writer preference, recursive reads); keys are glibc keys
+ 1, at most 512; once is a futex state machine on the title's word (0 / 2 / 1). Where the two
references disagree the code follows AnyPS5 and says so (the spec's open questions 1-5). Hot
functions log only their first 4 calls (`ARIEL_CALL_HOT`), every other function its first 256
(`ARIEL_CALL`, then one line that the rest are only counted); both also time each call, and the
`--run-for` summary lists the 20 functions with the most wall-clock time inside them
(`system/libs/call_time.c`, `system/test_call_time`). `system/test_sync` (run by
`make -C system check`, no board) pins 75 expectations from the spec (relock EDEADLK, non-owner
EPERM, recursive counts, static initializers, sentinels, cond wait releasing a recursive mutex at
every level, timeouts, writer exclusion, key numbering, once with 4 threads); its control feeds a
Linux-numbered ETIMEDOUT and must be caught. **`20261107-143704-system`**: title A's executable
takes its first mutex and runs on to `clock_gettime` (`libc.prx+0x6e93a`); B's `libc.prx` creates
its heap mutex and stops at `sceKernelMapNamedFlexibleMemory` (`libc.prx+0xb119`).

**Errno, clocks, flexible memory, and a loader fix** (`20261107-144409-system`, 8/8). `__error`
returns a per-thread int of FreeBSD numbers kept at the bottom of the loader's only TLS block
(`struct ariel_thread`, 256 bytes below the title's TLS, which could then use at most 64 KiB - 256; 2 MiB - 256 since 2026-11-22):
the spec's first placement, with no call per access (`research/libkernel-spec/time_process.md`,
`__error`). `clock_gettime` translates the FreeBSD clock id (13 SECOND: coarse realtime, whole
seconds, AnyPS5's reading); its `sce` twin and `gettimeofday` / `sceKernelGettimeofday` follow
(`system/libs/kernel_time.c`). Flexible memory (`sceKernelMapNamedFlexibleMemory`, `...Internal`):
anonymous private memory placed as a direct map, within the 448 MiB budget, named; with GPU bits a
userptr BO at the same GPU address. Not yet: a fixed flexible map over existing memory, and the
budget does not charge the loaded images as AnyPS5 does (both logged). The address of every map
and reservation is a first fit over the occupied ranges, sorted and merged, jumping past the one
in the way (`system/libs/va_fit.h`; `system/test_va_fit` checks it against the old page-by-page
walk, which cost title B 45.6 s of its load). Title B maps its 20 MiB
`SceLibcHeap` at 0x200000000. The loader fix: title A faulted writing its own `.bss` in
`libc.prx`'s init, because the read-only dynamic-data segment (flags 0, at `0x19cf40`) starts
inside the last 4 KiB page of the writable segment before it, and the final protections were
applied segment by segment; they are now the union of every segment touching each page. Both
titles' `libc.prx` init now runs to its first thread call, `scePthreadAttrInit`.

**Threads, thread-exit destructors, module TLS** (`system/libs/pthread_thread.c`, from
`research/libkernel-spec/threads_lifecycle_tls.md`; `20261107-151344-system`): all 37 functions of
the group. A PS5 thread is a glibc thread plus an Ariel object (name of 31 bytes, PS5 priority /
policy / inherit / affinity, join state, the `thread_local` destructor list, per-module TLS
blocks); handles and attribute objects are validated against registries of what Ariel made, and
joined threads stay registered so a stale handle answers ESRCH. Priority and policy are recorded,
not applied; affinity is applied (PS5 bit i = Linux CPU i, ANDed with the CPUs the process may
use). glibc maps each stack at the title's size + Ariel's margin (256 KiB, a first value: the
spec's open question 2, to be measured) + the static TLS glibc carves from it; the title is told
its own size below the start routine. The start routine sets the thread's object in
`struct ariel_thread` (the loader block's bottom area, now `errno` and `self`), checks that the
block ends at the thread pointer, copies the executable's `.tdata` to `tp - round(memsz, align)`
and zeroes the rest, sets the x87 control word 0x037f, names the Linux thread (15 bytes), and
records the return point `scePthreadExit` longjmps to (no glibc forced unwind through title
frames). Exit work in the spec's order: libc's thread-dtors callback, Ariel's `thread_local` list,
the key destructors (now run by Ariel, `pthread_sync.c`, so they come before the value is
published), publish and wake joiners, free the dynamic TLS. `__tls_get_addr`: module 1 is the
executable's block, modules 2.. get a lazily allocated per-thread block; module 0 or an id without
TLS stops the run naming it. The main thread's object (named `main`, Ariel's choice) is made before
the first `DT_INIT`; `scePthreadExit` on it ends the run (the PS5's behaviour is open).
`system/test_threads` (in `make -C system check`, no board): 89 expectations (attribute ranges and
codes, ENAMETOOLONG writing 0, `.tdata` / `.tbss` per thread, both TLS module kinds, x87 word,
join / detach / concurrent join codes, the exit order `C21K` from a frame five calls deep, prio /
errno, rename, affinity on the Linux thread, the rtld hooks, the forced destructor pass); its
control reads the title's TLS 8 bytes off and must be caught. **On the board, 2/2**: both titles'
`libc.prx` init now **returns** (A asks for its affinity through `scePthreadAttrGet` twice, B
once). Title A runs the next modules' `DT_INIT` (`libSceFontGsm`, `libSceJobManager`) and stops in
`libSceNpCppWebApi.prx`'s at `__cxa_atexit` (`libSceLibcInternal`, `+0x4001eb`); **title B enters
its executable's entry** (`eboot.bin+0x70`), creates a cond `TrophyManagerRequestQueue`, and stops
at `sceAudioOutInit` (`eboot.bin+0x15cfb57`). No thread has been created yet and `__tls_get_addr`
was not called (the spec's open question 4 stays open).

**libSceLibcInternal: a second instance of `libc.prx`** (`docs/DECISIONS.md` 2026-11-07, the
author's choice; `20261107-152002-system`, 8/8). Title A's shipped modules import 38 symbols from
`libSceLibcInternal`, a PS5 system library the dump does not hold; the title's `libc.prx` exports
37 of them under the same NIDs (library `libc`). When a module imports it, `ariel-run` loads
`sce_module/libc.prx` a second time as `libSceLibcInternal=libc.prx` (its own module id and TLS,
here 7); that instance answers imports of `libSceLibcInternal` only, by NID in any of its export
libraries (`struct module.serves`), and its `DT_INIT` runs right after the title's `libc.prx` (the
PS5's order is not measured). Its start-up maps a second 256 MiB `dlmalloc_extra` (at
0x210000000; no longer since 2026-12-24, `research/libkernel-spec/libc-heap-params.md`) and registers a
second heap API, which Ariel ignores (the title's stays). The one
symbol it does not export, an unnamed data object (`ZT4ODD2Ts9o`), stays a data trap. Title B
imports nothing from `libSceLibcInternal`, so nothing changes for it. **Every module's `DT_INIT`
of title A now returns** (`libSceNpCppWebApi.prx`'s `__cxa_atexit` included) and **title A enters
its executable's entry**, stopping at once at `sceSysmoduleLoadModule` (`eboot.bin+0x64`, the
entry stub loading a system module). Both titles are now in their executables.

**One title at a time** (the author, 2026-11-07): the bring-up follows title A, the one further
along; title B waits at `sceAudioOutInit` (its libSceAudioOut specification comes when it is B's
turn). *Amended 2026-11-09* (`docs/DECISIONS.md`, "Import coverage before play"): the work
goes by library across all titles, from the import coverage of every title
(`research/import-coverage.md`), with a short smoke session per title instead of a full
playthrough. **Title A's executable, first calls** (`20261107-152544-system`): `sceSysmoduleLoadModule`
(`system/libs/sysmodule.c`: a count per id and a log line, the libraries being linked already;
id 0xba = `libSceRandom`, AnyPS5 `ModuleTable.hpp:76`); `sceKernelReserveVirtualRange` (1 MiB at
0x220000000: a PROT_NONE `MAP_NORESERVE` mapping plus the range in libdrm's VA manager; a later map
whose address lies inside a reservation lands there as fixed, over its pages);
`sceKernelVirtualQuery` (Ariel's mappings, then reservations, then `/proc/self/maps`; flag 1 =
the next mapping above). Title A reserves, queries, allocates 1 MiB of direct memory, maps it fixed
into the reservation, walks the address space with find-next queries, and stops at
`sceKernelDirectMemoryQuery` (`eboot.bin+0x1693972`).

Then (`20261107-153323-system`): `sceKernelDirectMemoryQuery` (the allocation holding an offset,
or the next one with flag 1; title A walks its three blocks and ends at EACCES above the last);
process time (`sceKernelGetProcessTime`, `...Counter`, `...CounterFrequency`: the TSC, invariant on
Zen 2, measured once against `CLOCK_MONOTONIC_RAW` over 20 ms: **3,194,058,000-3,194,063,000 Hz**
on the board in two runs; the kernel's own calibration line not compared yet, the spec's board
check) and the sleeps of the same spec (`sceKernelUsleep`, `sceKernelNanosleep`, `nanosleep`);
`_write` / `sceKernelWrite` (`system/libs/kernel_file.c`: Linux descriptors, errno translated by
symbol); the fixed process flags (`sceKernelGetOperationMode` 2 / 0, `sceKernelIsTrinityMode` 0,
`sceKernelSetGPO` kept). **Title A prints its first output** into the run log through its
`libc.prx`: its argument count and argument (`eboot.bin`), a "LAUNCHER CONTROL" block (file
system root, launcher path and arguments: none specified) and `sceKernelGetOperationMode mode=2
submode=0`; then it stops at its first file open, `_open` (`libc.prx+0x10967`).

**Files, and modules loaded while the title runs** (`20261107-154220-system`). The title's whole
folder is now on the board (`Media/` and `sce_sys/`, 7.9 GB, copied by hand into
`~/ariel-lab/private/gameA/title/` next to the executable the runs already used, which is the
application's own, not a replaced one). `system/libs/kernel_file.c` (files-model.md): a fixed mount table
(`/app0` = the folder `ariel-run` is given, read only, writes EROFS; `/dev/null`, `/dev/random`,
`/dev/urandom`; any other prefix ENOENT, logged), `openat2(RESOLVE_BENEATH)` on the mount root so
`..` cannot leave it, an exact lookup then an ASCII case-insensitive one (logged), FreeBSD open
flags translated by name; `open` / `_open` / `sceKernelOpen`, `close` / `_close` /
`sceKernelClose`, `read` / `_read` / `sceKernelRead`, `lseek` / `sceKernelLseek`, `stat` /
`sceKernelStat` / `sceKernelFstat` (the FreeBSD `struct stat`, offsets asserted; write bits cleared
under `/app0`). `system/test_files` (no board): 40 expectations; its control is a `..` path out of
`/app0`, which must not open. `sceKernelLoadStartModule` (`system/libs/kernel_module.c`, modules.md):
an `/app0` module goes through the loader while the title runs (`ariel_load_runtime`: load, link,
check, protect, then the earlier modules' import slots it exports are rebound to it, its TLS
published, `DT_INIT(args, argp, NULL)`); trap stubs can now be added after the start (their page
opened for the write). **On the board**: title A reads `/app0/Media/boot.config` (Unity's), loads
`Media/Modules/PS5Util.prx` (2 of the executable's slots rebound) and
`Media/Modules/Il2CppUserAssemblies.prx` (the game's C# code compiled by IL2CPP: 481,380 RELATIVE
relocations, all checked; asked as `Il2CppUserAssemblies`, found as `Il2cppUserAssemblies` by the
case-insensitive lookup; 5 executable slots rebound, `DT_INIT` returns 0), maps five direct-memory
pools of 4-16 MiB inside reservations, reads 16 bytes of `/dev/urandom`, and **creates its first
thread, `AssetGarbageCollectorHelper`** (stack 128 KiB, policy RR, explicit, affinity 0x1ffb then
0x1fff). The run stops at an unnamed function of a new library, `libkernel_sync_on_address`
(`Hc4CaR6JBL0`, `eboot.bin+0x1b1a255`).

That NID is `sceKernelSyncOnAddressWait` (`research/libkernel-spec/functions.json`; `libc.prx`
imports the four wait / wake functions from `libkernel`, `PS5Util.prx` two of them from
`libkernel_sync_on_address`). `system/libs/sync_on_address.c` (sync.md): one table of waiters
keyed by address in 256 mutex buckets, the value compared under the bucket mutex every waker takes,
one monotonic condvar per waiter, no spurious wakes, unaligned addresses and full 64-bit compares
(which a Linux futex cannot do), the in/out timeout. `system/test_soa` (no board): 14
expectations; its control is a 64-bit word that differs only in its high half, which must answer
EAGAIN. **On the board (`20261107-154533-system`)**: the threads wait and wake on addresses (8
calls), and title A creates **13 `AssetGarbageCollectorHelper` threads**, each mapping its own
64 KiB direct-memory pool from its own stack, then stops at its first call outside libkernel,
`scePadInit` (`libScePad`, `eboot.bin+0x16a82eb`).

libScePad was specified first (`research/libScePad-spec.md`: the 20 functions the two titles
import, A 18 and B 9; the unnamed `6ncge5+l5Qs` is `scePadClose`, hash-confirmed).
`system/libs/pad.c` serves seven of them from the SDK's pad (`ariel/pad.h`: one pad per process,
opened at the initial user's first standard `scePadOpen`, handle 1) and widens its state to the
PS5's 120-byte record (`system/libs/pad_ps5.h`, offsets asserted: motion at rest, no touch, the
timestamp moved to process time); the other 13 keep AnyPS5's argument checks and have no effect
on the board's controller. `ScePadControllerInformation` is written for its first 20 bytes only,
the part both sources agree on. The initial user is `ARIEL_INITIAL_USER` (`0x10000000`, AnyPS5's
value), which libSceUserService will answer. `system/test_pad` (no board, no gamepad): 111
checks of the layout by raw offsets, the error codes and their order, special and remote
ports, close and reopen; its control is a record whose timestamp was not converted, which
must fail. **On the board (`20261107-160755-system`)**: `scePadInit` returns, title A loads
system module `0xa9` and stops at `sceMouseInit` (`libSceMouse`, `eboot.bin+0x16a8303`).

libSceMouse is a **stub** for now (the author's decision; `research/libSceMouse-stub.md`):
`system/libs/mouse.c` keeps AnyPS5's checks for the four functions title A imports (init, open,
close, read) and reports no mouse: open queues one record with `connected` 0, later reads return
none. `system/test_pad` checks it too (127 checks in all). **On the board
(`20261107-161405-system`)**: `sceMouseInit` returns and title A stops at
`sceUserServiceInitialize` (`libSceUserService`, `eboot.bin+0x16a8311`).

libSceUserService (`research/libSceUserService-spec.md`, `system/libs/user_service.c`): the 14
functions title A imports, with one user, the initial one (`ARIEL_INITIAL_USER` `0x10000000`,
the id libScePad maps to pad port 0), named "Player", always logged in, one login event after
`Initialize`; its age level and six accessibility settings are the values a PS5 reports with no
parental restriction and default settings (measured on firmware 13.60, per AnyPS5's notes).
`system/test_user` (no board): 48 checks; its control is a second user's age level, which must
answer NOT_LOGGED_IN. **On the board (`20261107-161916-system`)**: title A initialises the
service, reads its initial user, the login list, the name, the age level, the presets and the
six accessibility settings (12 of the 14), then stops at `sceNpGetAccountIdA`
(`libSceNpManager`, `eboot.bin+0x16a81f6`).

libSceNpManager answers **offline** (the author's choice; `research/libSceNpManager-spec.md`,
`system/libs/np_manager.c`): signed out, PSN unreachable, no account id, no country, for the
four functions the executable imports (`system/test_user`, now 59 checks). The twelve more of
the Unity `PSN.prx` plugin wait for that module to load. **On the board
(`20261107-162520-system`)**: title A loads `libSceNpCppWebApi.prx`, gets SIGNED_OUT for its
account id, then **opens the pad** (`scePadOpen` of the initial user: handle 1) and the special
port (handle 0x20), reads both controller informations and extended informations, and stops at
`sceKernelMkdir` (libkernel, `eboot.bin+0x16b0b6a`). Those calls settle the pad specification's
first open point: the title keeps each `ScePadControllerInformation` 28 bytes before the record
it reads next, so the PS5 record is AnyPS5's 28-byte form, and `pad.c` now writes all 28.

`sceKernelMkdir` and the POSIX `mkdir` (files.md) come with the first writable mount. `/data` is
a folder outside the dump, one per title (`$XDG_DATA_HOME/ariel/<title id>/data`, default
`~/.local/share`), made at the first file call when the title has `sce_sys/param.json` or
`param.sfo`, as AnyPS5 does; `/download0` likewise only when `param.json` declares a nonzero
`downloadDataSize` (title A does not). Open, stat and mkdir resolve inside them with
`openat2(RESOLVE_BENEATH)`; mkdir: EEXIST for an existing path or a mount root, ENOENT for a
missing parent, trailing slashes ignored, EROFS under `/app0`, `mode & 07777`. `system/test_files`
now 57 expectations (a `/data` round trip, mkdir's answers, nothing made outside the mount).
**On the board (`20261107-163246-system`)**: `/data` is made; title A's only mkdir is part of
making `/devlog/app/debug.log`, a development log: it stats `/devlog` and `/` (both ENOENT here),
then `././`, calls `sceKernelMkdir("././")` (ENOENT), fails to open the log and carries on to
`sceAppContentInitialize` (`libSceAppContent`, `eboot.bin+0x1697c99`). `/devlog` is not a mount
in the sources; what a PS5 answers for `stat("/")` is open (AnyPS5's root is a host folder, so
it succeeds there).

libSceAppContent (`research/libSceAppContent-spec.md`, `system/libs/app_content.c`): the 8
functions title A imports. No add-on is installed (NOT_FOUND), the SKU is the full game,
`userDefinedParam1..4` come from `param.json`, and `/temp0` is a writable folder beside `/data`,
made and mounted by `sceAppContentTemporaryDataMount2` (option 1 empties it). The SDK gate
AnyPS5 applies from `0x01500000` reads the PS5 SDK version at `PT_SCE_PROCPARAM` +0x14 (AnyPS5
reads +0x10, the PS4 one; both titles pass in both fields). `system/test_files`: 81 expectations.
**On the board (`20261107-163912-system`)**: title A initialises the service, mounts `/temp0`
with format, and stops at `sceCommonDialogInitialize` (`libSceCommonDialog`, `eboot.bin+0x1697ec6`).

`sceCommonDialogInitialize` (`research/libSceCommonDialog-spec.md`, `system/libs/common_dialog.c`):
0 the first time, `0x80B80002` (ALREADY_SYSTEM_INITIALIZED) after, the two answers a PS5 log
records; no dialog is drawn yet (each dialog library is its own step). **On the board
(`20261107-164333-system`)**: title A goes on into its IL2CPP code and stops at an unnamed
`libScePosix` import, `mqQMh1zPPT8`, from `Il2cppUserAssemblies.prx+0x249f70`: the NID is the
hash of `fstat`. `fstat` joins the POSIX file functions (`kernel_file.c`, EBADF before EFAULT as
AnyPS5's) and `lseek` is also registered under `libScePosix`, where this module imports it.
**On the board (`20261107-164635-system`)**: IL2CPP opens
`/app0/Media/Metadata/global-metadata.dat`, stats it, reads all of it (0x10caf38 bytes) and stops
at an unnamed libkernel import, `Ru36fiTtJzA`, from `Il2cppUserAssemblies.prx+0x2b6926`.
That NID is `scePthreadAttrGetstackaddr`: IL2CPP's garbage collector asks for the thread's stack
bounds. The threads group gets the attribute's stack and guard getters, the POSIX attribute calls
and `pthread_detach` that `Il2cppUserAssemblies.prx` imports, and `scePthreadGetthreadid` (ids in
FreeBSD's lwp id range, from 100001); the sync group gets the condattr object and POSIX
`pthread_mutex_trylock` (all hash-confirmed names; `research/libkernel-spec/threads_*.md`).
**On the board (`20261107-170511-system`)**: IL2CPP reads the main thread's stack address and
size and stops at `sceKernelDlsym` from `Il2cppUserAssemblies.prx+0x2b6fa8`. The call is
`sceKernelDlsym(0, "scriptingGetMem", &p)`, with a default already in `p`. Ariel hashes the name to
its NID (`system/libs/nid.c`, its own SHA-1, checked against every row of `nid_names.tsv` by
`test_nid`) and looks in the title's export tables, then in its own libraries: nothing exports it,
so `ESRCH`. **On the board (`20261107-171041-system`)**: IL2CPP keeps its default allocator, makes
its `suspendCond` with a condattr, and stops at `sceKernelCreateEventFlag` from
`Il2cppUserAssemblies.prx+0x2b6a50`. Event flags and semaphores come in together
(`system/libs/kernel_sync.c`, as `research/libkernel-spec/sync.md` specifies: set-time
satisfaction in arrival order, cancel generations, priority-ordered semaphore queues from the PS5
thread priority, every handle checked). **On the board (`20261107-171554-system`)**: IL2CPP creates
the event flag `resumeEvent` (attr 0x21) and the semaphores `SuspendSemaphore` and
`ResumeSemaphore` (0 of 256), then `PS5Util.prx+0x1f3` calls `libkernel_unity:WkwEd3N7w0Y`, a
library and NID no table names. The NID is `sceKernelInstallExceptionHandler` (its neighbour
`il03nluKfMk` is `sceKernelRaiseException`): the garbage collector's stop-the-world, which raises
signal 30 on each thread and reads the stopped stack pointer at ctx+0xf8 in its handler
(`research/libkernel-spec/exceptions.md`). Ariel delivers it with a host signal and the PS5
ucontext layout (mcontext at +0x40, as the title's own read confirms), deferring delivery while a
thread holds a lock of Ariel's. **On the board (`20261107-172349-system`)**: the handler is
installed and `libc.prx+0x53f6b` stops at `_sigprocmask` (`6xVpy0Fdq+I`). The title's signal mask
is kept per thread as a FreeBSD signal set, inherited by new threads and never applied to the Linux
mask (`system/libs/kernel_signal.c`; AnyPS5 models title signals in user space the same way).
**On the board (`20261107-173019-system`)**: IL2CPP finishes its start-up and the Unity player
runs: 45 threads (job workers, `Loading.AsyncRead`, `BatchDeleteObjects`...), and it opens
`/app0/Media/RuntimeInitializeOnLoads.json`, then stops at
`sceKernelAprResolveFilepathsToIdsAndFileSizes` from `eboot.bin+0x39d14e`: the PS5's file I/O
path (APR). Its first half, path to file id and size, is `system/libs/kernel_apr.c`
(`research/libkernel-spec/apr.md`): the same mounts as `sceKernelOpen`, ids from 0, one id per file.
**On the board (`20261107-173358-system`)**: the JSON file resolves to id 0 and the executable
goes on to record its read: `libSceAmpr` `sceAmprCommandBufferConstructor` from
`eboot.bin+0x39d0ee`. The five libSceAmpr functions it imports (`system/libs/ampr.c`) record into
the title's own memory in a format private to Ariel's two system libraries, and the kernel side
runs submissions asynchronously on one worker, in order, as the console's APR unit does
(`research/libkernel-spec/apr.md`). **On the board (`20261107-173800-system`)**: the executable
binds a 1 MiB command buffer and stops at `sceKernelIsStack` from `eboot.bin+0x16b00f2`, before its
first submission. `sceKernelIsStack` answers a live thread's stack bounds, 0 / 0 for other mapped
memory and EACCES for a hole (AnyPS5 `DirectMemory/Export.cpp:507-519`). **On the board
(`20261107-174007-system`)**: APR runs: `RuntimeInitializeOnLoads.json` and
`ScriptingAssemblies.json` are read through command buffers (submissions 1 and 2, waited), and the
executable stops at `sceKernelMprotect` from `eboot.bin+0x3a4921`. `sceKernelMprotect`
(`kernel_direct.c`, `memory.md`) rounds to the 16 KiB page inside Ariel's own mappings and to the
host page elsewhere, translates the bits as the maps do and records them for VirtualQuery.
**On the board (`20261107-174200-system`)**: the two calls land on a loaded module's image
(prot 0x12 then 0x11: read/write and read-only, both with GPU read: the GPU will read memory inside
the module images, which the loader maps for the CPU only so far), and the executable reaches the
graphics library: `libSceAgc` `sceAgcInit_0090` from `eboot.bin+0x3a495e`.
