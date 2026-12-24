# libkernel, import-coverage batch 3a: title H (2026-11-09)

Scope: the 106 libkernel rows title H's executable imports that nothing supplied
(`private/coverage/unbound4.tsv`, titles = H). H imports POSIX names under the library
`libkernel`, where A, B and C import them under `libScePosix`:

- **39 rows are the same functions** Ariel already had under `libScePosix` (`open`, `read`,
  `stat`, the pthread names, ...): one more table row each, the same C function (as batch 2 did
  for `pthread_mutex_lock` and others).
- **46 are new**, below.
- **21 are the sockets** (`socket` ... `socketpair`, `select`, `poll`, `fcntl`, `ioctl`,
  `__inet_ntop`, and `fyPeCKJ94Hg`): batch 2c (approved "loopback only"), not here. `ioctl` goes
  there because the requests AnyPS5 answers are a socket's (FIONBIO, FIONREAD).

Names: H's first trap `9JYNqN6jAKI` is `sceKernelDebugOutText` (the coverage named it; the hash
checks). The unnamed `fyPeCKJ94Hg` is `__inet_pton`, found by hashing the 7,221 `*_nid_postfix`
names of AnyPS5 and their `_` / `__` variants; the same search names libSceLibcInternal's
`5G2ONUzRgjY` `memrchr` and `yDnwZsMnX0Q` `__srget` (`system/libs/nid_names.tsv`).

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7` (paths under
`core/libs/prx/libkernel/` unless written in full), read, not copied; FreeBSD's structures and
numbering where AnyPS5 follows them. Nothing here was measured on a PS5. POSIX names return -1 with
the title's FreeBSD errno (the pthread names the bare errno); sce names `0x80020000 | errno`.

## System information (`system/libs/kernel_sysinfo.c`)

| Function | Behaviour | Source |
|---|---|---|
| `sceKernelDebugOutText(channel, text)` | negative channel EINVAL, null text EFAULT; the text as it is, after `[debug:<channel>] `, into the run log | `System/src/Notification.cpp:20-36` |
| `sceKernelSendNotificationRequest(dev, req, size, flags)` | the text at offset 45 of the 3120-byte request goes to the run log as `[notification] <text>`. EFAULT: no request. EINVAL: another size, a device below 0, a text with no NUL in its 1024 bytes. ENOTSUP: a device above 0, flags other than 0, a kind (i32 at 0) that is not 0 or 5, byte 44 set. The behaviour of record since 2026-12-20 is `research/clean-room/kernel_sysinfo.md` 2.1 | `Notification.cpp:38-90` |
| `sceKernelGetSystemSwVersion(v)` | `{u64 size; char string[0x1C]; u32 version}`: "01.000.000", 0x01000000; null answers 0 | `System/src/SystemConfiguration.cpp:707-719`, `include/Api.hpp:138` |
| `getuid`, `geteuid`, `getgid`, `getegid`, `issetugid` | 0 | `System/src/Process.cpp:684-702` |
| `seteuid(id)` | 0 for id 0; another id stops the run (AnyPS5 throws) | `Process.cpp:1285-1289` |
| `system(cmd)` | no shell: null 1, a command `127 << 8` | `Process.cpp:730-733` |
| `kill(pid, sig)` | the title can reach only itself, as its pid, 0 or minus its pid: any other pid ESRCH. Signals go up to 128, EINVAL outside, checked before the pid; 0 only tests the pid. A real signal stops the run (Ariel generates no title signal yet) | `System/src/Signals.cpp:703-708` |
| `getrlimit(res, lim)` | resources 0..14 else EINVAL, null EFAULT; DATA and NOFILE the host's, STACK 2 MiB, NPROC 1604, the rest INT64_MAX | `Process.cpp:246-300, 1142-1217` |
| `sysconf(name)` | `_SC_ARG_MAX` 262144, `_SC_CLK_TCK` 128, `_SC_PAGESIZE` 16384, `_SC_IOV_MAX` 1024, the CPU counts and physical pages the host's (pages of 16 KiB), CHILD_MAX / OPEN_MAX the limits getrlimit gives; the other names constants (`research/clean-room/kernel_sysinfo.md` 2.3 has them with their sources); 27 ENOENT, unknown EINVAL; errno untouched on success | `SystemConfiguration.cpp:228-244, 292-375` |
| `sysctl(mib, n, old, oldlen, new, newlen)` | below | `SystemConfiguration.cpp:39-90, 152-200, 376-570` |
| `sysctlbyname(name, ...)` | a trailing `.` dropped; a top-level node name EINVAL; the names of the table below; `kern.proc.pathname` (as MIB 1.14.12 with no pid: EINVAL), `kern.proc.proc`, `kern.boottime`, `vm.loadavg`, `kern.arandom`; any other name ENOENT (H asks `kern.cp_time` / `kern.cp_times`: AnyPS5 leaves them unanswered) | `:572-620` |

`sysctl` takes MIBs of 2 to 24 levels, EINVAL otherwise. With no buffer it reports the size of the
value; a buffer that is too small is filled and the answer is ENOMEM. A read-only node cannot be
written (EPERM). Answered:
`kern.ostype` "FreeBSD", `kern.osrelease` "0.0-prototype", `kern.version`
"FreeBSD 11.4-RELEASE\n", `kern.hostname` "", `hw.model` (a padded string), `hw.machine`
"amd64"; `kern.osrevision` 199506, `kern.argmax` 262144, `kern.ngroups` 1023, `kern.osreldate`
900000; `hw.pagesize` 16384, `hw.ncpu`, `hw.physmem` / `hw.realmem` (6.5 / 6.12, the host's
memory), `vm.loadavg` ({u32[3], i64 fscale 2048}), `kern.boottime` (realtime less boot time, a
timeval), `kern.arandom` (up to 256 random bytes), `kern.proc.pathname.<pid>` "/app0/eboot.bin",
`kern.proc.proc` / `kern.proc.pid.<pid>` (a 1088-byte `kinfo_proc`: size, pid @72, ppid @76,
comm "eboot.bin" @447). ENOENT: 1.6, 1.7, 1.12, 1.27, 1.32, 6.4, 6.11, a top-level node from 10
to 255 or negative. ENOTDIR below a leaf. Anything else stops the run naming the MIB (AnyPS5
throws).

## Signals (`system/libs/kernel_signal.c`)

- `sigaction(sig, act, oact)`: FreeBSD's 32-byte `struct sigaction` (handler, i32 flags, 128-bit
  mask); `oact` gets the action in force before. EINVAL for a signal that is not 1 to 128, for an
  action other than SIG_DFL on SIGKILL or SIGSTOP, and for a handler function with flags
  outside 0x7f (`Signals.cpp:656-674`). `signal()` sets the same actions, with
  SA_RESTART and an empty mask (`:644-655`). Recorded only: nothing raises a title signal yet.
- `sigemptyset`, `sigfillset`, `sigdelset`: the four 32-bit words; a null set EFAULT, sigdelset's
  signal outside 1..128 EINVAL (`System/src/SignalSets.cpp:35-58`).
- `sigaddset` (added 2026-11-19 for Hc; AnyPS5 5e58891 `SignalSets.cpp:46-53`): the same checks
  as `sigdelset`, sets bit `(sig - 1) & 31` of word `(sig - 1) >> 5`. glibc's refuses 65 and up
  (its 64 signals), the test's control.
- `sigaltstack` (added 2026-11-19 for Hb's crash handler; FreeBSD 11.0 `sys/kern/kern_sig.c`
  `kern_sigaltstack`, AnyPS5 5e58891 `Signals.cpp:618-620, 758-773`): a per-thread record in
  `struct ariel_thread`, a new thread disabled; a flag other than SS_DISABLE (4) EINVAL, a size
  under 2048 (`sys/x86/include/_limits.h` `__MINSIGSTKSZ` 512 * 4) ENOMEM, disabling keeps the
  address and size, the old record back with flags SS_DISABLE or 0. Recorded, never used: nothing
  delivers a signal to the title yet (so FreeBSD's EPERM and SS_ONSTACK never arise). Control:
  Linux's `sigaltstack` forgets the address and size on SS_DISABLE.
- `raise` (added 2026-11-19 for Hc, which raises SIGABRT after an uncaught exception; AnyPS5
  5e58891 `Signals.cpp:96-98, 710-735`): 0 answers 0, outside 1..128 EINVAL; SIG_IGN, or SIG_DFL
  on a signal FreeBSD ignores by default (16, 19, 20, 23, 28, 29), answers 0 with nothing done.
  Every other case ends the run naming it: SIG_DFL on the rest ends the process on the console
  too (SIGABRT named as abort; the stop of 17, 18, 21, 22 not modelled); a blocked signal (pending
  until an unblock) or a caught one (the title's handler) is not delivered yet. AnyPS5's kqueue
  EVFILT_SIGNAL notice is not sent (Ariel's equeue has no signal filter). Control: glibc's
  `raise(SIGABRT)` kills the process by the host signal with no report, which the check refuses.

## Memory (`system/libs/kernel_direct.c`)

- `mmap(addr, len, prot, flags, fd, off)` (`DirectMemory/PosixMemory.cpp:146-250`). EINVAL: no
  length, a prot bit outside 7, MAP_EXCL (0x4000) with no MAP_FIXED (0x10), both SHARED (1) and
  PRIVATE (2). ANON (0x1000) with neither of those two is private. Private anonymous memory, fixed
  or not, is a flexible map (the budget of `sceKernelMapFlexibleMemory`): fd -1 and offset 0 or
  EINVAL, a fixed address 16 KiB aligned; MAP_ALIGNED_SUPER (0x1000000) places it on 2 MiB. Refused:
  ENOMEM. MAP_FIXED | MAP_EXCL over a mapping is EINVAL (FreeBSD mmap(2), ERRORS: "Both MAP_FIXED
  and MAP_EXCL were specified, but the requested region is already used by a mapping"; Ariel passes
  it on as the no-overwrite flag 0x80, S4a). **Not yet:** a file or shared mapping stops the run
  naming it; a fixed map over memory in use outside a reservation is refused as the flexible map
  refuses it (inside one it replaces what it covers, as the flexible map does).
- `munmap` works on whole 16 KiB pages, every page the range touches; EINVAL for no length, for
  page 0 and for what `sceKernelMunmap` refuses (`:252-273`). `mprotect` is `sceKernelMprotect`
  for the defined protection bits; no length is a success, a null address or a range that wraps
  EINVAL (`:275-295`). `mlock` answers as `sceKernelMlock` (`:297-302`). `madvise` changes nothing:
  0 for advice 0 to 10, EINVAL for other advice or, except with advice 10, for a range beyond
  0x800000000000 (`:345-353`).

## Files (`system/libs/kernel_file.c`)

- `lstat`: stat without following the last link (`O_PATH | O_NOFOLLOW` through the mount);
  null sb EFAULT first (`File/src/Stdio.cpp:1271-1282`).
- `access(path, mode)`: mode outside 0..7 EINVAL, null EFAULT, "" ENOENT, then as stat finds the
  path (AnyPS5 `libc/src/Filesystem.cpp:43-56` asks the host). **Ariel's model:** the title is
  user 0 (getuid), so read and write pass and execute needs an x bit or a directory; a write check
  under `/app0` is EROFS, as an open for writing is.
- `pread`: `sceKernelPread`'s checks, -1 with the errno (`Stdio.cpp:1199-1212`).
- `_fstatfs(d, buf)`: FreeBSD's 472-byte `struct statfs`, version 0x20030518. The figures are the
  host's (`fstatvfs`), with its flags as MNT_RDONLY 1, MNT_NOEXEC 4 and MNT_NOSUID 8, and `/app0`
  always read only; a character device is given 2 blocks of 512 bytes and names of up to 255. The
  type and mount names are left zero. A pipe or a socket is EINVAL, a bad descriptor EBADF
  (`Stdio.cpp:621-627, 689-716, 1089-1098`, `File/include/KernelStatfs.hpp`).
- `pipe`: the host's pipe. **Deviation:** FreeBSD's pipes are bidirectional, Linux's are not
  (AnyPS5 the same) (`Stdio.cpp:722-737`).
- `tcgetattr` / `tcsetattr`: no terminals: bad descriptor EBADF, an open one ENOTTY; tcsetattr's
  action (TCSASOFT 0x10 masked) outside 0..2 EINVAL and a null pointer EFAULT first
  (`File/src/Terminal.cpp:72-104`). Sockets answer otherwise: done with batch 2c (`sockets.md`:
  internet EADDRNOTAVAIL, local EOPNOTSUPP).

## Context (`system/libs/kernel_context.c`)

`getcontext` / `setcontext` with FreeBSD amd64's `ucontext_t` (0x370 bytes, `mcontext_t` 0x320 at
0x10; the offsets checked by `_Static_assert`, AnyPS5 `System/include/UserContext.hpp`).
A context taken by getcontext resumes just after the call, as if it had answered 0: the title's
registers and stack pointer at that point, rax and rdx 0, carry clear. It also holds the thread's
signal mask and the floating-point state as an FXSAVE image, marked with the length 0x320, the
format `_MC_FPFMT_XMM` 0x10002 and the owner `_MC_FPOWNED_FPU` 0x20001. The link, stack and flags
fields are the title's and are not written. setcontext restores the mask too; MXCSR bits the CPU
does not have are dropped. EINVAL: a null context (both calls), and for setcontext another length
or a flag beyond the low three (`System/src/UserContext.cpp`). Ariel resumes with `iretq`, which
changes the stack and jumps in one instruction, so nothing is written below the target's rsp.
**Deviation:** only the arithmetic flags and DF (0xCD5) come from the context; FreeBSD's
sigreturn and AnyPS5 take PSL_USERCHANGE (0x254DD5, also TF, NT, RF, AC, ID).

## Threads and waits

- `pthread_attr_setdetachstate`: the sce call's checks, the bare errno (`Pthread/Posix/Attr.cpp:
  101-105`). `pthread_set_name_np(t, name)`: `scePthreadRename(t, name or "")`, nothing returned
  (`Posix/Thread.cpp:452-455`). `pthread_getcpuclockid(t, *id)`: null thread EINVAL, null output
  EFAULT, the id `0x80000000 | the thread id` (`Posix/Thread.cpp:469-475`, `Pthread.hpp:100`; AnyPS5
  numbers threads from its own counter, Ariel uses `scePthreadGetthreadid`'s id);
  `clock_gettime` reads that thread's CPU time (`kernel_time.c`).
- `pthread_mutex_timedlock(m, abstime)`: `abstime` is on the realtime clock and matters only when
  the mutex is held: ETIMEDOUT once it is past, EINVAL when it is not a valid time. Null waits
  without limit (`Posix/Mutex.cpp:76-83`).
- `pthread_barrier_init / wait / destroy`: the title's slot holds a pointer to Ariel's object. The
  count is 1 to INT_MAX, else EINVAL. Of each group, the thread that arrives last is the serial one
  (-1, PTHREAD_BARRIER_SERIAL_THREAD) and the rest get 0. Destroy is EBUSY for a barrier with
  threads waiting in it; once a group is let go it waits for all of them to leave, and the slot is
  null afterwards (`Posix/Barrier.cpp:63-112`).
- `usleep(us)`: the whole time, 0 (`Time/Time.cpp:406-409`; AnyPS5's sleep is cancellable,
  Ariel's is not).
- `_umtx_op(obj, op, val, uaddr1, uaddr2)` on `sync_on_address.c`'s waiter table
  (`SyncOnAddress/src/SyncOnAddress.cpp:27-48, 304-371, 817-889`): WAIT 2 (64-bit), WAIT_UINT 11,
  WAIT_UINT_PRIVATE 15 sleep only if the object still holds `val`, and answer 0 when it does not;
  ETIMEDOUT when the time runs out, EFAULT for a null object. WAKE 3 and WAKE_PRIVATE 16 wake at
  most `val` waiters, one if `val` is below 1; NWAKE_PRIVATE 21 does it for a list of addresses.
  Timeout: none for a null time; a null size reads a timespec (FreeBSD's rule; until the clean-room
  rewrite of 2026-12-20 Ariel read u32 microseconds as AnyPS5 does); size <= 16 a relative timespec;
  else `_umtx_time` {timespec, u32 flags, u32 clock}, flag 1 absolute (an unknown clock id EINVAL);
  a bad timespec EINVAL. op 0..1 EOPNOTSUPP, op outside 0..27 EINVAL; op 27 and the lock, condition,
  rwlock and semaphore operations stop the run naming the operation (op 27 answered EINVAL until
  2026-12-20). The behaviour of record is `research/clean-room/kernel_sync.md` section 6.

## Modules (`system/libs/kernel_module.c`)

`dlopen / dlsym / dlclose / dlerror` go through `sceKernelLoadStartModule` and `sceKernelDlsym`
(`Module/src/DynamicLoader.cpp:205-209, 439-560`; on the console the modules are what the sce
loader opens). The handle is opaque: a tag | the sce handle; `dlopen(NULL)`
is the default scope. Flags: RTLD_LAZY 1 or RTLD_NOW 2, plus RTLD_GLOBAL 0x100; anything else
fails. `dlsym` searches the default scope for NULL and for RTLD_DEFAULT (-2), and refuses RTLD_NEXT
and RTLD_SELF (AnyPS5 too). `dlclose` answers 0 for a good handle and unmaps nothing. After a
failure `dlerror` gives that thread the message, one time. H opens
`/system/common/lib/libSceAppInstUtil.sprx`: Ariel has no such library, so it gets NULL.

## Test

`system/test_kbatch3` (118 expectations, in `make -C system check`): the debug text and the
notification's checks; the version; ids, kill, system; getrlimit; sysconf (table, computed,
ENOENT, EINVAL, errno kept); sysctl (values, the size query, a short buffer, absent nodes, pid
checks) and by name; sigaction and the sets; getcontext / setcontext (a resume in the same frame, a
switch to another stack with rip, rsp and rdi from the context, the argument checks); `_umtx_op`
(a differing value, a 20 ms relative timeout, a 20 ms timespec with a null size (since 2026-12-20), a bad timespec, null objects,
op 1 and the op 27 stop, the 64-bit compare, a waiter woken by WAKE_PRIVATE); barriers over two generations
(one serial thread each) and destroy; the timed lock (free with a past deadline, held ETIMEDOUT,
invalid EINVAL); the dl* names. **Control:** a context whose saved rbx was changed resumes with
the changed value; the check compares against the unchanged one and must fail. Checked that it
sees the defect: with the rbx load removed from the restore, "setcontext loaded the changed rbx"
fails. `system/test_files` (249 with these): lstat on a link, access (EROFS under `/app0`, the
errnos), pread, `_fstatfs` (version, read only, a pipe), pipe, the terminal calls.

The memory names need the board's device: checked by the headless runs.

## Board

`20261109-174216-system`: run-h past `sceKernelDebugOutText` (H's `[debug:0]` line, then
`sceCommonDialogInitialize` and two `sceSysmoduleLoadModule`) to libSceKeyboard `wadT3QBCGY0`
(name not known, `eboot.bin+0xb683e`); H's unsupplied libkernel 106 -> 21 (the sockets); run-a and
run-b 45 s exit 0, run-c unchanged.

## Open

- Whether the PS5's `_umtx_op` reads u32 microseconds for a null size (AnyPS5) or a timespec
  (FreeBSD's kernel): Ariel reads a timespec since 2026-12-20 (`research/clean-room/kernel_sync.md`).
- What a console of a given firmware answers in `sceKernelGetSystemSwVersion`.
- File and shared `mmap`, a fixed anonymous map over memory in use.

# Batch 3b: title H's libSceLibcInternal and libSceKeyboard (2026-11-09)

Scope: the 16 libSceLibcInternal functions H's executable imports that its `libc.prx` does not
export, and the 4 libSceKeyboard functions behind run-h's trap at `wadT3QBCGY0`
(`sceKeyboardInit`). The NIDs are the names hashed (`check_nids.py`). Sources as above (AnyPS5
`6c1efc7`, level 3, read, not copied; FreeBSD's layouts).

| Function | Behaviour | Source |
|---|---|---|
| `sceKeyboardInit`, `Open`, `Close`, `Read` (`keyboard.c`) | a stub, "no keyboard connected", the mouse's model. The errors, the first that applies: NOT_INITIALIZED 0x80da0005; INVALID_ARG 0x80da0001 (a negative user, a type or index other than 0, a count that is not 1 to 16); INVALID_HANDLE 0x80da0003; ALREADY_OPENED 0x80da0004. Open gives handle 1 and queues one 96-byte record with connected = 0; reads after it return 0 | `libSceKeyboard/include/keyboard_structs.h:8-43`, `src/keyboard_impl.cpp:109-151`, `SceTypes.hpp:1232-1244` |
| `basename(path)` | the last component of the path: "." for null or "", "/" for a path of slashes only, slashes at the end not counted. The text is in a buffer of the thread, 1024 bytes (from a key: Ariel's static TLS must not grow); a component that does not fit is ENAMETOOLONG | `libc/src/StringExtensions.cpp:33-51` |
| `memrchr(s, c, n)` | the last byte equal to `(unsigned char)c` in the first n | `libc/src/Strings.cpp:473` |
| `getenv`, `setenv`, `unsetenv` | the process starts with an empty environment (never the host's); EINVAL for a bad name (null, "", or one that has `=`) and for setenv's null value; setenv replaces a value only when told to overwrite. A pointer `getenv` gave stays readable after a longer value replaces that text (AnyPS5 too) | `libc/src/Environment.cpp:60-104` |
| `gethostname(name, len)` | "" (no host name); null name 0; len 0 ENAMETOOLONG | `libc/src/Hostname.cpp:8-17` |
| `syslog(prio, fmt, ...)` | `[syslog] <prio & 7>: text` in the run log; errno kept; **deviation:** `%m` is "errno N" | `libc/src/Syslog.cpp:120-150` |
| `utime(path, times)` | `utimes` with whole seconds (`{int64 actime, modtime}`), null = now, errno kept on success | `libSceLibcInternal/FileTime.cpp:10-17` |
| `opendir`, `readdir`, `closedir` | over Ariel's `open(O_DIRECTORY)` and `getdents`: FreeBSD's 264-byte `struct dirent` (fileno, reclen, type, namlen, name). opendir fails as the open of the path does (a file is ENOTDIR), "" is ENOENT and null EFAULT. readdir answers NULL at the end and leaves errno as it was; it and closedir are EBADF for null | `libc/src/Directory.cpp:326-381`, `libc/include/GuestDirectory.hpp:7-15` |
| `realpath(path, resolved)` | every component must exist (ENOENT) and all but the last be folders (ENOTDIR); "." and ".." are removed as text; a relative path starts at "/" (no chdir in Ariel); a path or result of 1024 bytes or more is ENAMETOOLONG; null is EINVAL and "" ENOENT; with no buffer the result is in the title's heap (`ariel_app_malloc`, the application heap's malloc); **deviation:** links not expanded (the title's namespace has none) | `libc/src/RealPath.cpp:115-249` |
| `getifaddrs`, `freeifaddrs` | **Since 2026-11-17 the board's interfaces** (the network is real, `docs/DECISIONS.md` 2026-11-10; the loopback-only answer of 2026-11-09 is gone), as AnyPS5 lists the host's. Each interface, in the host's order, has a link entry (a FreeBSD `sockaddr_dl`, max(54, 24 + address length) rounded to 8: AF_LINK 18, the index, type Ethernet 6 / loopback 0x18 / PPP 0x17 / other 1, the name and the hardware address; its data FreeBSD's 152-byte `if_data`: type, address length, header 14 for Ethernet, link state 2 / 1 by IFF_UP for loopback and Linux's IFF_LOWER_UP otherwise, the MTU, sysfs speed x 1e6, ten counters from sysfs or the host's `rtnl_link_stats`), then its IPv4 (`sockaddr_in`) and IPv6 (`sockaddr_in6`, 28 bytes, family 28, scope at 24) addresses with their netmasks; the destination a point-to-point peer, or the IPv4 broadcast (the host's, or computed); flags translated (Linux MULTICAST 0x1000 as 0x8000); the host's ENOMEM / ENOBUFS / EMFILE / ENFILE as 12 / 55 / 24 / 23, anything else that cannot be answered stops the run, where AnyPS5 throws: another failure, a 16-byte name, an address with no netmask, an unknown MTU or missing counters. With no interface the list is NULL and the answer 0. The MTU from sysfs (the same `dev->mtu` as `SIOCGIFMTU`: linux `net-sysfs.c:511`, `dev_ioctl.c:158-159`). **Deviation:** the board's interface names, not a console's (no source); Ariel's own heap for the block (only `freeifaddrs` frees it) | AnyPS5 main, `core/libs/prx/libc/src/Interfaces.cpp:39-152, 239-472` (the file last changed in `bc2a71b`, 2026-11-01); `libc/include/Api.hpp:45-53` |
| `makecontext(ucp, fn, argc, ...)` (`kernel_context.c`) | resuming the context calls `fn` with up to six arguments on the context's own stack, aligned as the ABI asks; when `fn` returns, `uc_link` is resumed, or the process exits with 0 if there is none. A context whose len is not 0x320 is left alone. One that cannot be made (more than six arguments or a negative count, no stack, a stack below 2048 bytes) gets len 0, so setcontext refuses it. **Deviation:** that exit is `_exit` (AnyPS5's runs the atexit handlers) | `libSceLibcInternal/UserContext.cpp:71-101` |
| `__srget(fp)` | the `fgetc` of the `libc.prx` instance that serves libSceLibcInternal (the loader finds its export), as AnyPS5 answers it with fgetc | `libc/src/StandardStreams.cpp:170` |

**Test.** `system/test_libc_internal` (86 checks): the table above against a temporary `/app0` and
`/data`, 300 files listed over several getdents buffers, the times `utime` set read back on the
host, `__srget` through a stand-in fgetc. **Control:** a variable set in the host's environment
must not be seen by the title's `getenv`. `test_kbatch3` (130) adds makecontext: six arguments, an
aligned frame on the given stack, the return through `uc_link`, the refusals, the exit status 0
without a link (in a child). `test_pad` (151) adds the keyboard. Checked that the tests see the
defect: the arguments pointer moved by one word fails "its six arguments"; a stack top 8 bytes
off alignment crashes the test (139); the readdir buffer not reset fails "302 entries".
`make check` now also refuses an `ariel-run` with any TLS symbol other than `g_title_tls`: the
first board run of this batch (`20261109-180943-system`) refused every title at `[tls]` because
`basename` had a `__thread` buffer; the check was seen to fail with a mutant `__thread` variable.

**Board** `20261109-181256-system`: run-a and run-b 45 s exit 0, run-c unchanged; run-h past
`sceKeyboardInit` and a failed `dlopen` of `libSceAppInstUtil.sprx`, then its own allocator maps
128 MiB, calls libSceLibcInternal `sceLibcMspaceCreate` (NULL), unmaps, calls `malloc` (NULL) and
stops at `ud2` (`eboot.bin+0x1a9`, SIGILL). **The cause: H's `sce_module/libc.prx` is a stub
library**: 1,872 of its 1,874 function exports share one address, `0x50`, whose code is `pxor
xmm0, xmm0; xor eax, eax; ret` (a game's `libc.prx` has 1,806 distinct addresses); its process
parameters carry no `sceLibcParam`. On a console, libSceLibcInternal is the system's module, so a
title whose `libc.prx` is a stub still gets a working libc; in Ariel, the second instance of the
title's `libc.prx` (`docs/DECISIONS.md` 2026-11-07) is that stub. Run-h binds 162 executable
imports to it. What stands in for libSceLibcInternal in that case is open (an author decision).

# Coredump: title C's libSceCoredump (2026-11-09)

Title C's stop since `20261109-170530-system` (`run-c`). Four functions, `system/libs/coredump.c`,
from AnyPS5 `6c1efc7` `core/libs/prx/libkernel/System/src/Coredump.cpp` (level 3; rank 6, one
emulator alone, for all four answers: stated 2026-11-13, C5). The console
calls the registered handler on a crash so that it can write user data into the dump; Ariel makes
no core dump, so the handler is recorded and never called (as in AnyPS5).

| Function | Behaviour | Source |
|---|---|---|
| `sceCoredumpRegisterCoredumpHandler(handler, stack, context)` | 0 and a `[coredump]` log line; 0x81180002 when a handler is registered already, checked first; 0x81180000 for no handler or a stack size that is not 0x4000 or more and below 0x20000000 | `:27-37` |
| `sceCoredumpSetUserDataType(type)` | 0 | `:70-73` |
| `sceCoredumpWriteUserData(data, size)` | 0x81180003, as no handler is ever running; 0x81180000 for null data or a size over INT32_MAX | `:83-86` |
| `sceCoredumpWriteUserString(index, text, len)` | 0; 0x81180000 for a null text, a length that is not 0 to 256 or an index past 15 | `:98-101` |
| `sceCoredumpUnregisterCoredumpHandler()` (title E, 2026-11-25) | none registered 0x81180001; else the handler and its context forgotten, 0 | `:39-44` (`5e58891` `:41-46`) |

**Test:** `test_kbatch3` (143) the 13 answers above. **Board** `20261109-182436-system`: run-c
registers its handler and goes on to libSceRtc `sceRtcGetCurrentClockLocalTime`
(`eboot.bin+0x1afb4`, batch 3's Rtc); run-a, run-b 45 s exit 0; run-h unchanged (the stub libc).

**Title E's Unregister (2026-11-25).** NID `fFkhOgztiCA`, the name hashed (`tools/ps5scan`
`nid()`), imported by title E's `eboot.bin`. AnyPS5's tests
`core/libs/tests/GuestCoredumpUserData.cpp:64`, `:104-108` (`6c1efc7`) give the same answers:
0x81180001 with nothing registered, 0 once, 0x81180001 again. The sources give the value only;
Ariel calls it `COREDUMP_ERROR_NOT_REGISTERED`, its own label. Test: `test_kbatch3` 5 more checks (180 in all)
(unregister before any registration, unregister, again, a new registration taken after it and
refused a second time: a handler not forgotten fails that check). Not run on the board.
