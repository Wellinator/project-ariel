# libkernel and libScePosix, import-coverage batch 2a (2026-11-09)

Scope: the libkernel functions and POSIX thread names that `research/import-coverage/table.md` listed as
supplied by nothing, batch 2 ("libkernel + libScePosix"), less the AIO group and the sockets
(their own steps; the sockets: `sockets.md`, batch 2c). 30 libkernel rows (29 functions, 1 data
object) and 13 libScePosix / libkernel thread rows. Title C stopped first at
`sceKernelConfiguredFlexibleMemorySize`; most of the rest are imported by the titles' `libc.prx`
(all three) and not yet called on the board.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7` (paths below are
under `core/libs/prx/libkernel/` unless written in full; structures in `core/libs/SceTypes.hpp`);
**Kyty** `4733b7e` (the PS4) where it has the function. Read, not copied. Nothing here was measured
on a PS5 by this project. Errors are `0x80020000 | the FreeBSD errno`; POSIX names return the bare
errno (`Pthread/Posix/Common.hpp:19-21`) or -1 with the title's errno.

## Memory (`system/libs/kernel_direct.c`)

| Function | Behaviour | Source |
|---|---|---|
| `sceKernelConfiguredFlexibleMemorySize(size_t *)` | the flexible budget (param.json `kernel.flexibleMemorySize`, else 448 MiB); null EINVAL | `DirectMemory/Export.cpp:531-536, 48-60` |
| `sceKernelAvailableFlexibleMemorySize(size_t *)` | budget less what is mapped, floored at 0; null EINVAL. **Deviation:** AnyPS5 also charges the loaded images' segments; Ariel does not yet (as `map_flexible`) | `Export.cpp:521-529` |
| `sceKernelAvailableDirectMemorySize(start, end, align, *start_out, *size_out)` | the largest free run in `[start, min(end, size))`, its start aligned up (alignment a power of two, at least 16 KiB); none: ENOMEM; both outputs optional | `Export.cpp:254-262`, `DirectMemory/MemoryPool.cpp:156-189` |
| `sceKernelMlock(addr, len)` | an overflowing range EINVAL, else 0. Ariel pins nothing (the PS5 never pages a title out; the board's memory is not swapped under a run) | `Export.cpp:879-886` |
| `sceKernelMtypeprotect(addr, len, type, prot)` | len 0 is 0; mprotect, then the memory type of the mappings in the range. Ariel retypes its mapping records (what VirtualQuery reports); the BOs keep their placement | `Export.cpp:490-497` |
| `sceKernelGetPageTableStats(*ct, *ca, *gt, *ga)` | totals 8192, available 8192 less the 2 MiB granules mapped; any null EFAULT. Ariel counts granules per mapping record, the same for CPU and GPU | `Export.cpp:562-577` |
| `sceKernelSetPrtAperture(index, addr, len)` | three slots recorded, nothing mapped; index outside 0..2 EINVAL | `Export.cpp:587-600` |
| `sceKernelBatchMap2(entries, n, *n_out, flags)` | entries of 0x20 bytes (`start` in/out @0, `offset` @8, `length` @0x10, `prot` u8 @0x18, `type` u8 @0x19, `op` i32 @0x1C) run in order; op 0 map direct, 1 unmap, 2 protect, 3 map flexible, 4 type-protect; length 0 or another op EINVAL; stops at the first error, the count done in `*n_out` | `Export.cpp:603-640`, `SceTypes.hpp:106` |

## Time and process

| Function | Behaviour | Source |
|---|---|---|
| `sceKernelReadTsc()` | the raw TSC | `Time/Time.cpp:854` |
| `sceKernelGetTscFrequency()` | the TSC rate, measured once (the process time counter's) | `Time.cpp:858-877` |
| `sceKernelSleep(seconds)` | the whole time, not cancellable, 0 | `Time.cpp:880`; Kyty `Pthread.cpp:2443` |
| `_nanosleep` | the POSIX `nanosleep` already written (`kernel_time.c`) | `Time.cpp:395-402` |
| `getrusage(who, ru)` | who -1 children (zeros), 0 process, 1 thread, else -1/EINVAL; null -1/EFAULT. FreeBSD's 0x90-byte struct equals Linux x86-64's field for field; the host's figures copied | `System/src/Process.cpp:1074-1100`, `include/Api.hpp:63` |
| `_exit(code)` | ends the process at once; the run ends with the title's code (`[exit]` line) | `Process.cpp:726` |
| `__stack_chk_fail()` | the console aborts; Ariel stops the run naming it | `libc/src/Process.cpp:248`; Kyty `LibKernel.cpp:118` |
| `__progname` (data) | a `const char *` to `"eboot.bin"` | `Process.cpp:580`; Kyty `LibKernel.cpp:100-108` (the real name) |
| `signal(sig, h)` | 1..128, SIGKILL 9 / SIGSTOP 17 only with SIG_DFL; else EINVAL and SIG_ERR; the previous handler returned. Recorded only: nothing generates a title signal yet (as the mask, `kernel_signal.c`) | `System/src/Signals.cpp:644-660` |
| `sceKernelDebugRaiseException`, `...OnReleaseMode` | log the two codes, raise nothing | `System/src/Exception.cpp:1472-1479` |
| `sceKernelDebugWriteCppExceptionInfo` | print the type and `what()`, 0 | `System/src/Coredump.cpp:46-52` |

## Modules (`system/libs/kernel_module.c`)

- `sceKernelGetModuleInfoFromAddr(addr, flags, info)`: flags other than 1 or 2 zero `*info` and
  answer EINVAL; null `info` EFAULT; an address in none of the title's modules zeroes it, ESRCH.
  `ModuleInfoEx`, 0x1A8 bytes (`SceTypes.hpp:251`): `st_size` @0, `name[256]` @8, `id` @0x108,
  `tls_index` @0x10C, TLS image address / sizes / align @0x110-0x127, DT_INIT / DT_FINI addresses
  @0x128 / 0x130, `.eh_frame_hdr` / `.eh_frame` addresses and sizes @0x148-0x15F (the frame size
  with its terminator), four segments of {u64 address, u32 size, i32 prot R 1 W 2 X 4} @0x160,
  `segment_count` @0x1A0, `ref_count` @0x1A4 (1). `Module/src/ModuleInfo.cpp:281-313, 557-593`.
  **Ariel's choice:** `st_size` is set to 0x1A8 (AnyPS5 leaves it; `__elf_phdr_match_addr` tells
  the structure by it). The name is the module's file name (`eboot.bin`, `libc.prx`); AnyPS5
  strips its own host suffix, not a PS5 one. The loader now keeps each module's PT_LOADs and
  DT_INIT / DT_FINI for this (`system/loader/module.c`).
- `__elf_phdr_match_addr(info, addr)`: 1 when the 8 bytes at `addr` lie in an executable segment
  of the module described, else 0; a `ModuleInfoEx` is told by `st_size`, anything else is read
  as a `dl_phdr_info` (`Module/src/Module.cpp:330-352`).
- `sceKernelInternalMemoryGetModuleSegmentInfo(out)`: the executable's first segment, {u64
  address, u64 size} (`ModuleInfo.cpp:615-640`, `SceTypes.hpp:288`).
- `sceKernelStopUnloadModule(handle, ...)`: AnyPS5 closes the module, `*res` 0, ESRCH for an
  unknown handle (`Module.cpp:317-326`). **Deviation:** Ariel answers 0 for a handle it gave and
  keeps the module mapped (the slots bound to it would dangle).

## Synchronisation and events

- `sceKernelSyncOnAddressWait8 / Wait16`: the same wait as Wait32 / Wait64 at their width
  (`SyncOnAddress/src/SyncOnAddress.cpp:788-810`; `sync.md`).
- `sceKernelAddUserEvent(eq, id)`: EVFILT_USER, EV_ADD without EV_CLEAR (level); EBADF for a bad
  queue (`Equeue/Equeue.cpp:752-760`).
- `sceKernelGetEventData(ev)`: the event's `data` (`Equeue/src/EventAccessors.cpp:19`).
- `sceKernelAddAmprEvent(eq, id, udata)`: EVFILT_AMPR (-25), EV_ADD | EV_CLEAR, the udata; 0
  always (`Equeue.cpp:845-860`). Nothing triggers it until libSceAmpr's kernel-event command
  (batch 3).
- `scePthreadGetaffinity(t, *mask)`: the thread's mask; null EINVAL, a gone thread ESRCH
  (`Pthread/src/Thread.cpp:1469-1475`).

## POSIX thread names (`pthread_thread.c`, `pthread_sync.c`)

`pthread_create_name_np`, `pthread_exit`, `pthread_getschedparam`, `pthread_setschedparam`,
`pthread_attr_setsolosched_np`, `pthread_once`, `pthread_rwlock_init / destroy / rdlock / wrlock
/ trywrlock / unlock`: the sce call with its result as the bare errno (`Pthread/Posix/Thread.cpp:
235-244, 262-265, 499-502`, `Posix/Attr.cpp:154-157`, `Posix/Once.cpp:26-33`,
`Posix/Rwlock.cpp:43-51, 139-142`). `scePthreadAttrSetsolosched` (new): 0 or 16, else
EOPNOTSUPP; recorded (`Pthread/src/Attr.cpp:227-235`).

## Test (`system/test_kbatch2.c`, 54 expectations, in `make -C system check`)

getrusage's who values and errnos; signal's ranges and previous handler; Wait8 / Wait16 timeout,
EFAULT, EAGAIN (a 16-bit word differing in its high byte) and timeout; the level user event
reported at two waits with its data; module information on a fake two-segment image (flags,
EFAULT, ESRCH, name, id, segments and prot bits, init address, ref count); `__elf_phdr_match_addr`
on that structure (the text's last 8 bytes in, 7 bytes before its end out, the data out) and on the
test program's own `dl_phdr_info`; the TSC pair. **Control:** an address one past the fake module
must not be found (the bounds check sees an off-by-one). The memory calls need the board's device
(`kernel_direct.c`): checked by the headless runs.

## Open

- What "solo scheduling" (16) changes on the PS5's scheduler: not in the sources.
- Whether the console sets `st_size` in `sceKernelGetModuleInfoFromAddr`.
- The flexible budget's charge for the loaded images (both Available calls).

## AIO, batch 2b (`system/libs/kernel_aio.c`)

Title C imports seven: InitializeImpl, InitializeParam, SubmitReadCommands, SubmitWriteCommands,
PollRequests, WaitRequest, DeleteRequest. AnyPS5 runs them synchronously (`Aio/src/Aio.cpp`), and
so does Ariel: a submit runs its requests at once, in order, on the caller's thread, with the
file layer's `sceKernelPread` / `sceKernelPwrite`, then registers one id for the batch, Completed.

- Structures (`SceTypes.hpp:85-104`): the result {i64 return value, u32 state} (16 bytes); the
  request {i64 offset, size_t nbyte, buf, result pointer, i32 fd} (0x28 bytes); the scheduling
  parameter {i32 window, i32 delayed limit, u32 split enable, u32 split size, u32 chunk size}.
- States: Processing 2 (never seen here), Completed 3, the reported flag 0x10000 set by a poll or
  a wait (`Aio.cpp:32-34, 132-136`).
- InitializeImpl: 0. InitializeParam: three sets, two with split (32, 32, 1, 1 MiB, 1 MiB), the
  third without (`:324-337`).
- Submit: null requests or id EFAULT; 1..128 requests and priority 1..3, else EINVAL; a null
  result pointer EFAULT. Each result gets the bytes moved, or EBADF / EFAULT / EINVAL / EISDIR /
  EIO (`:201-224, 229-236`). Ids count from 1; 511 live ids (Ariel answers ENOMEM past them: the
  console's answer is not in the sources).
- PollRequests: null EFAULT, 1..128 ids; each state written and marked reported; an unknown id's
  state is ESRCH while the call answers 0 (`:446-448, 251-268`).
- WaitRequest: null state EFAULT; the state at once (nothing is ever processing); the timeout
  is not updated (`:416-444`).
- DeleteRequest: null EFAULT; 0 or ESRCH in `*ret`, the call 0 (`:294-302`).

Test: 18 expectations in `system/test_files` (two reads in one batch, the data and offsets, the
states before and after reporting, an unknown id, delete twice, a bad descriptor's EBADF in the
result, the argument errors); `test_files`' control covers the file layer under it.
