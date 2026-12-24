<!-- SPDX-License-Identifier: MIT -->
# libkernel system information: getrlimit, sysconf, sysctl, sysctlbyname, notifications (clean-room specification)

Status: written 2026-12-20, step 1 of the clean-room rewrite of part of
`system/libs/kernel_sysinfo.c` (`research/clean-room/README.md`; the 2026-12-08 audit, row 9). This
file is the whole input of the implementer of step 2. It holds facts only: the title-visible
interface, each value with its source and rank (`docs/PS5-ALIGNMENT.md`, "Evidence levels", the
ranks 1-6 for library behaviour), and the points the main session decided on 2026-12-20 (section
3.3: every recommendation taken). Where no source says how something works inside, it is marked
**implementer's choice**.

Source labels used below:

- **FreeBSD 11.4** (rank 3): the public FreeBSD source at tag `release/11.4.0` (BSD licence), file
  and line given, e.g. `lib/libc/gen/sysconf.c`, `include/unistd.h`, `sys/kern/kern_sysctl.c`.
- **Console note** (rank 4): a measurement on a PS5 by a third party (a payload process, not a
  title), as AnyPS5's notes report it (`docs/dev/debt/libkernel.md` of AnyPS5 5e58891 / 1891347,
  "measured" or "firmware disassembly"). Facts, restated here so the source is not needed.
- **AnyPS5 only** (rank 6): what one emulator does with no measurement behind it.
- **Ariel**: a fact of Ariel's own environment, or a choice already approved.

## 0. Rules for the implementer

- Read this file, Ariel's own headers (`system/libs/process.h`), the parts of
  `system/libs/kernel_sysinfo.c` that remain after the cut, `system/test_kbatch3.c`,
  `system/Makefile`, `system/libs/nid_table.c`, and public documents: FreeBSD 11.4's source and
  manual pages (sysconf(3), sysctl(3), getrlimit(2)), POSIX.
- Do **not** read `private/references/` (AnyPS5, Kyty, shadPS4, prosper), the removed code, or its
  git history (`git log -p`, `git show`, `git blame` of the removed lines, older copies of
  `kernel_sysinfo.c`), nor `research/libkernel-spec/batch3.md` sections "System information"
  (it describes the old code's order of checks).
- Run the cut (section 1) before opening the file; it removes everything to be rewritten, the
  private types and comments included: **no hand deletion**. Then write a new comment above
  `struct kinfo_proc_ps5` citing the FreeBSD source of section 2.4 (its old one-line comment is
  cut); the text of its size assertion may be reworded to cite FreeBSD's `KINFO_PROC_SIZE`.
- The points of section 3.3 were decided by the main session on 2026-12-20: implement the
  decided values.

## 1. The cut list

```
python -I tools/clean_room_cut.py system/libs/kernel_sysinfo.c sceKernelSendNotificationRequest define:NOTIFY_SIZE define:NOTIFY_TEXT define:NOTIFY_CAP guest_limit read_rlimit ariel_getrlimit struct:sysconf_const SYSCONF sysconf_value ariel_sysconf lines:278-278 struct:sys_string SYS_STRINGS struct:sys_int SYS_INTS define:NELEM copy_out lines:315-315 do_sysctl ariel_sysctl ariel_sysctlbyname --spec research/clean-room/kernel_sysinfo.md
```

Line numbers are those of `main` at the 2026-12-20 15:23 commit (the file unchanged since the 2026-12-20 15:08 commit): 278 is the
section comment `---- sysctl (...) ----`, 315 the one-line comment above `struct kinfo_proc_ps5`.
`define:NOTIFY_SIZE` takes the comment block above it (it described the old checks), and
`struct:sysconf_const` the comment above it (the old sysconf summary). Checked on copies taken
from `HEAD` on 2026-12-20: exit 0, all 22 items found once; the surroundings of every cut looked
at: the kept code is intact.

Kept (not cut, Ariel's own or ABI): `posix_fail`, `sceKernelDebugOutText`,
`sceKernelGetSystemSwVersion` and `struct sw_version`, the identity functions, `ariel_kill`,
`ariel_system`, `ariel_seteuid`, `struct ps5_rlimit`, `RLIM_INF`, `PS5_PAGE`, the `BSD_*` /
`SCE_*` error macros, `struct kinfo_proc_ps5` and `mib_text` (formats a MIB as dotted text for log
and stop messages; use it or remove it, the build warns on an unused static function). The
notification's sizes and offsets are in section 2.1; name them as you like.

## 2. The functions

Common conventions (Ariel): every export begins with `ARIEL_CALL(fmt, ...)` (`process.h`). The
POSIX names (`getrlimit`, `sysconf`, `sysctl`, `sysctlbyname`) fail with -1 and the FreeBSD errno
stored in the calling thread's title errno (`ariel_thread()->errno_bsd`, what `posix_fail`
does); on success the errno is left as it was (POSIX, sysconf(3); `test_kbatch3` "errno left
alone"). sce names return `0x80020000 | errno`. FreeBSD errno numbers (`sys/sys/errno.h`):
EPERM 1, ENOENT 2, ESRCH 3, EIO 5, ENOMEM 12, EFAULT 14, ENOTDIR 20, EINVAL 22, ENOTSUP 45,
ENAMETOOLONG 63. A path the sources do not cover stops the run with `ariel_stop(why)` naming the
call and its argument (Ariel's rule: no invented answer; memory rule "no false-positive stubs").

### 2.1 `sceKernelSendNotificationRequest`

- Exported C name `sceKernelSendNotificationRequest`; NID `zl7hupSO0C0`, library libkernel
  (`nid_table.c`, the row near line 2391). Signature:
  `int sceKernelSendNotificationRequest(int device, const void *request, size_t size, int flags)`.
- Console (console note, firmware 13.42 disassembly): the request goes as it is to a notification
  descriptor. An interrupted write (EINTR) is tried again; any other failure is the answer, as
  `0x80020000 | errno`; success is 0. The request's size, kind and device are not inspected by the
  console's libkernel.
- Request layout (AnyPS5 only, rank 6; the sender is `sceSysUtilSendSystemNotificationWithText`):
  3120 bytes (0xC30); a 32-bit kind at offset 0 (0 or 5 from that sender); the text at offset 45
  (0x2D), NUL-terminated; byte 44 zero.
- On the console the system shows the notification. Ariel has no notification UI yet: it writes
  the text to the run log (stdout, one line). The log line's format is implementer's choice (the
  old `[notification] ` prefix was AnyPS5's own format; pick Ariel's own).
- What the old code refused (AnyPS5 only, rank 6; not console behaviour): size other than 3120 or
  a negative device EINVAL; null request EFAULT; device or flags non-zero ENOTSUP; kind other than
  0 or 5, or byte 44 non-zero, ENOTSUP; no NUL within 1024 bytes of the text EINVAL. None is kept
  (decision N1-B, section 3.3): Ariel returns 0 for any request, 0x8002000E for a null `request`,
  ignores device and flags, and logs the text at offset 45 when the request is at least 46 bytes
  and holds a NUL after offset 45, else logs the request's size.

### 2.2 `getrlimit` (C name `ariel_getrlimit`)

- NID `Wh7HbV7JFqc`, library libkernel (`nid_table.c`, near line 2362). Signature:
  `int ariel_getrlimit(int resource, struct ps5_rlimit *limit)`.
- `struct ps5_rlimit` = FreeBSD `struct rlimit` (`sys/sys/resource.h:149-152`): `rlim_cur` at 0,
  `rlim_max` at 8, both signed 64-bit (`rlim_t`), 16 bytes. Infinity is `RLIM_INFINITY`
  = 2^63 - 1 (`resource.h:121`), Ariel's `RLIM_INF`.
- Resources are FreeBSD's 0..14 (`resource.h:102-119`, `RLIM_NLIMITS` 15): CPU 0, FSIZE 1, DATA 2,
  STACK 3, CORE 4, RSS 5, MEMLOCK 6, NPROC 7, NOFILE 8, SBSIZE 9, VMEM/AS 10, NPTS 11, SWAP 12,
  KQUEUES 13, UMTXP 14.
- Errors, in this order (FreeBSD 11.4 `sys/kern/kern_resource.c:783-786`, `which` is unsigned):
  a resource outside 0..14 (negative included) EINVAL; then a null `limit` EFAULT.
- Values: section 3.2 (table R). Soft and hard limit as listed. 0 on success.
- Ariel internal: `sysconf` reads the NPROC and NOFILE soft limits from the same source
  (section 2.3), so both calls always agree.

### 2.3 `sysconf` (C name `ariel_sysconf`)

- NID `mkawd0NA9ts`, library libkernel (`nid_table.c`, near line 2401). Signature:
  `int64_t ariel_sysconf(int name)` (FreeBSD `long`, 64 bits on amd64).
- Name numbers are FreeBSD 11.4's `_SC_*` (`include/unistd.h:163-296`). FreeBSD's semantics
  (`lib/libc/gen/sysconf.c`, the function `sysconf`): a name it does not know returns -1 with
  EINVAL; a name whose option is unsupported returns -1 with errno unchanged; otherwise the value.
- Every name and its answer: section 3.1 (table S). The computed names:
  - `_SC_ARG_MAX` (1) 262144, `_SC_NGROUPS_MAX` (4) 1023, `_SC_IOV_MAX` (56) 1024: FreeBSD reads
    `kern.argmax`, `kern.ngroups`, `kern.iov_max`, whose values are `ARG_MAX` 262144, `NGROUPS_MAX`
    1023, `IOV_MAX` 1024 (`sys/sys/syslimits.h:49,58,65`); the console note reports
    `kern.argmax` 262144 and `kern.ngroups` 1023 read on a PS5.
  - `_SC_CLK_TCK` (3) 128: FreeBSD `CLK_TCK` (`include/time.h:53`); console note: 128.
  - `_SC_CHILD_MAX` (2) and `_SC_OPEN_MAX` (5): the soft limit of RLIMIT_NPROC and RLIMIT_NOFILE
    (FreeBSD sysconf.c; console note: CHILD_MAX followed a changed RLIMIT_NPROC, 1604 then 256;
    OPEN_MAX followed the NOFILE soft limit). FreeBSD answers -1 (errno unchanged) when the soft
    limit is infinite.
  - `_SC_STREAM_MAX` (26): the NOFILE soft limit, at most 32767 (`SHRT_MAX`; FreeBSD sysconf.c,
    "struct __sFILE ... signed short").
  - `_SC_PAGESIZE` (47, also `_SC_PAGE_SIZE`): 16384, the PS5's page (console note: `hw.pagesize`
    read 16384 by name and by MIB; Ariel's `PS5_PAGE`).
  - `_SC_NPROCESSORS_CONF` (57), `_SC_NPROCESSORS_ONLN` (58), `_SC_PHYS_PAGES` (121): console note
    16, 16 and 139888 on a base PS5 (12.70), 170220 pages on a PS5 Pro. Ariel answers the host's
    processor counts and the host's physical memory in 16 KiB pages (decision S3).
  - `_SC_TZNAME_MAX` (27): -1 with ENOENT. FreeBSD answers it with `pathconf` on the zoneinfo
    directory (`_PATH_ZONEINFO`), which fails with ENOENT when that directory is absent; the console
    note reports this answer (so the console has no zoneinfo directory for the process).
- A computed answer that cannot be obtained on the host (no count, a failed host call): decision
  S2.

### 2.4 `sysctl` (C name `ariel_sysctl`)

- NID `DFmMT80xcNI`, library libkernel (`nid_table.c`, near line 2402). Signature:
  `int ariel_sysctl(const int *name, unsigned namelen, void *old, size_t *oldlenp, const void *new, size_t newlen)`.
- Argument checks, in this order (FreeBSD 11.4 `sys/kern/kern_sysctl.c:1962-1967`,
  `sys___sysctl`): `namelen` greater than 24 (`CTL_MAXNAME`) or less than 2 EINVAL; then a null
  `name` EFAULT.
- Reading a value of N bytes (FreeBSD `userland_sysctl`, `kern_sysctl.c:2008-2053`, and the
  console note for strings, integers and kern.boottime):
  - `old` null: nothing copied; `*oldlenp` (when not null) set to N; 0.
  - `old` given, capacity C = `*oldlenp` (0 when `oldlenp` is null): min(C, N) bytes copied;
    `*oldlenp` (when not null) set to the bytes copied; 0 when C >= N, else -1 with ENOMEM (the
    copied prefix stays in the buffer).
  - Strings include their terminating NUL in N (FreeBSD `SYSCTL_STRING`; test: "FreeBSD" gives 8).
- Writing (`new` not null) to any node Ariel answers: -1 with EPERM, before anything is read
  (FreeBSD `sysctl_root`: a node without `CTLFLAG_WR`; console note for the strings, integers,
  hw.pagesize). Writing to an absent node: Ariel stops the run naming the MIB (Ariel's rule; FreeBSD
  would answer ENOENT; no console measurement of a write to an absent node).
- The nodes answered (MIB numbers from FreeBSD `sys/sys/sysctl.h:828-941`; values in section 3.2,
  table K):

| MIB | Name | Type, size | Answer |
|---|---|---|---|
| 1.1 | kern.ostype | string | table K |
| 1.2 | kern.osrelease | string | table K |
| 1.3 | kern.osrevision | int32, 4 | table K |
| 1.4 | kern.version | string | table K |
| 1.8 | kern.argmax | int32, 4 | table K |
| 1.10 | kern.hostname | string | table K |
| 1.18 | kern.ngroups | int32, 4 | table K |
| 1.24 | kern.osreldate | int32, 4 | table K |
| 1.21 | kern.boottime | FreeBSD `struct timeval` {int64 sec; int64 usec}, 16 | the wall-clock time of boot: realtime minus the time since boot (FreeBSD `sysctl_kern_boottime`; console note: `CLOCK_REALTIME` minus `CLOCK_UPTIME`, unchanged 2 s later). Which host clocks: implementer's choice; the value must not drift between reads |
| 1.37 | kern.arandom | bytes | min(`*oldlenp`, 256) random bytes (FreeBSD 11.4 `kern_mib.c:155-169`, a 256-byte buffer); `old` null reports that count; `oldlenp` null: 0 bytes, 0 |
| 1.14.12.pid | kern.proc.pathname | string | "/app0/eboot.bin" (decision K2). Exactly one level after 1.14.12, else EINVAL; pid -1 or the process's own pid, else ESRCH (FreeBSD `kern_proc.c:2049-2056`) |
| 1.14.1.pid | kern.proc.pid | `struct kinfo_proc`, 1088 | the record below. Exactly one level after 1.14.1, else EINVAL; only the process's own pid, any other (-1 included) ESRCH (FreeBSD `kern_proc.c:1433-1440`, `pget`; console note) |
| 1.14.8 [x] | kern.proc.proc | `struct kinfo_proc` | the one record of the calling process (Ariel runs one title process). Zero or one level after 1.14.8, else EINVAL (FreeBSD `kern_proc.c:1452-1454`); `old` null reports one record's size (decision K4) |
| 2.2 | vm.loadavg | FreeBSD `struct loadavg`, 24 | `ldavg[3]` uint32 at 0, 4, 8; 4 bytes padding; `fscale` int64 at 16 = 2048 (`FSCALE`, `FSHIFT` 11, `sys/sys/param.h:344-345`; `resource.h:161-164`). The averages are the host's 1, 5, 15 minute loads scaled by 2048, 0 when the host has none (decision K5) |
| 6.1 | hw.machine | string | table K |
| 6.2 | hw.model | string | table K |
| 6.3 | hw.ncpu | int32, 4 | the same count as `_SC_NPROCESSORS_ONLN` |
| 6.7 | hw.pagesize | int32, 4 | 16384 (console note, by name and by MIB) |

- `struct kinfo_proc` (FreeBSD 11.4 `sys/sys/user.h`, amd64 `KINFO_PROC_SIZE` 1088,
  `sys/amd64/include/proc.h:70`): `ki_structsize` int32 at 0 = 1088; `ki_layout` int32 at 4;
  `ki_pid` int32 at 72; `ki_ppid` int32 at 76; `ki_flag` int64 at 368 (0x170); `ki_comm` 20 bytes
  (`COMMLEN` 19 + 1) at 447. These offsets are what Ariel's `struct kinfo_proc_ps5` asserts.
  Filled: size, pid (Ariel's `ariel_getpid()`), ppid (the host's parent pid: Ariel's choice),
  comm "eboot.bin" (the base name of the pathname); every other byte 0, so `ki_flag`'s `P_TRACED`
  (0x800) is clear. Console note: a title looks for a debugger this way: it asks for
  the record of its own process (0x440 bytes) and uses nothing of it but `P_TRACED`. What the
  console fills otherwise is not known.
- Absent nodes, -1 with ENOENT, buffer and length untouched: {1,6} kern.maxproc, {1,7}
  kern.maxfiles, {1,12} kern.clockrate, {1,27} kern.maxfilesperproc, {1,32} kern.ps_strings,
  {6,4} hw.byteorder, {6,11} hw.machine_arch (console note: ENOENT by MIB on a PS5); {6,5}
  hw.physmem and {6,12} hw.realmem, also by name (console note; decision K6); a top-level
  number below 0 or from 10 to 255 (console note: {99,1} ENOENT, buffer and length untouched;
  FreeBSD's fixed top-level nodes are 0..9, `sysctl.h:828-837`).
- More levels below an answered leaf (for example {1,1,0} or {6,7,0}): -1 with ENOTDIR (FreeBSD
  `kern_sysctl.c:1833`, `sysctl_find_oid`). The old code applied this only to the kern leaves;
  applying it to every answered leaf is the FreeBSD rule (decision K7).
- Any other MIB: Ariel stops the run naming the MIB as dotted numbers (Ariel's rule). Console note:
  unknown nodes were ENOENT in a PS5 payload process, at the second level ({0,9999}, {1,9999},
  {6,9999}) and at the third ({1,14,9999,pid}); Ariel keeps the stop so an unknown query a title
  depends on is seen.

### 2.5 `sysctlbyname` (C name `ariel_sysctlbyname`)

- NID `MhC53TKmjVA`, library libkernel (`nid_table.c`, near line 2403). Signature:
  `int ariel_sysctlbyname(const char *name, void *old, size_t *oldlenp, const void *new, size_t newlen)`.
- FreeBSD 11.4 shape (`lib/libc/gen/sysctlbyname.c`, `kern_sysctl.c:1075-1125` `name2oid`):
  the name is turned into a MIB, then answered exactly as `sysctl` (section 2.4) answers that MIB.
  Observable consequences:
  - null `name`: -1 with EFAULT.
  - a name of 1024 bytes or more (`MAXPATHLEN`): -1 with ENAMETOOLONG (FreeBSD
    `kern_sysctl.c:1124-1125`; console note: measured for `kern` and `kern.`). The old code answered
    EINVAL here (decision B1).
  - a trailing `.` is ignored ("kern.osreldate." = "kern.osreldate": FreeBSD `name2oid` stops at an
    empty component; console note).
  - one of the ten top-level names `sysctl`, `kern`, `vm`, `vfs`, `net`, `debug`, `hw`, `machdep`,
    `user`, `p1003_1b` (FreeBSD `sysctl.h:828-837`, `CTL_UNSPEC`..`CTL_P1003_1B`; with or without
    the trailing dot) is a one-level MIB, so -1 with EINVAL (the `namelen < 2` rule; console note).
  - the names of the table in section 2.4 (strings, integers, `kern.boottime`, `vm.loadavg`,
    `kern.arandom`, `hw.ncpu`, `hw.pagesize`, `kern.proc.proc`) answer
    as their MIB. `kern.proc.pathname` by name is the MIB 1.14.12 with no pid level, so -1 with
    EINVAL (FreeBSD `kern_proc.c:2049-2050`); `kern.proc.pid` by name likewise EINVAL.
  - every other name: -1 with ENOENT (FreeBSD `name2oid`). The console note confirms it for these
    names: under `kern`, the limits `maxproc`, `maxfiles`, `maxfilesperproc` and `smp.maxcpus`, the
    clocks `clockrate`, `cp_time` and `timecounter.hardware`, and `ident`, `bootfile`, `ps_strings`,
    `stackprot`, `sched.name` and the made-up `anyps5.x`; under `hw`, `machine_arch`, `byteorder`,
    `floatingpoint`, `usermem` and `cacheline_size`. Title H asks `kern.cp_time` and
    `kern.cp_times` (`research/libkernel-spec/batch3.md`, the table's sysctlbyname row).
  - writing (`new` not null) to an unknown name: Ariel stops the run naming it (Ariel's rule).
  - Ariel logs an unanswered name once per call in the run log (one line naming it; format
    implementer's choice).
- Known gap, unchanged by this step: `kern.rng_pseudo` (console note: MIB {1,50}, 64 random bytes
  per read, ENOMEM below 64) answers ENOENT in Ariel, as before (the old file's "Deviation").

## 3. Constants and table values

### 3.1 Table S: `sysconf`

Columns: the FreeBSD 11.4 answer (`sysconf.c` with the constants of `include/unistd.h`,
`sys/sys/unistd.h`, `include/limits.h`, `sys/sys/limits.h`, `sys/sys/param.h`, `include/pthread.h`,
and the kernel's `p1003_1b` values set by `p31b_setcfg` in `sys/kern/*.c`), and Ariel's answer.
"=" means Ariel answers the FreeBSD value; the console note reports every value of the old table
as read on PS5 firmware 13.60 (AnyPS5 1891347, note "change sysconf": the values it does not single
out came out the same there), so "=" rows have ranks 3 and 4 agreeing. "EINVAL" = -1 with EINVAL.

| # | `_SC_` name | FreeBSD 11.4 | Ariel |
|---|---|---|---|
| 0, 53-55 | (no name) | EINVAL | = |
| 1-5, 26, 27, 47, 56-58, 121 | computed | section 2.3 | section 2.3 |
| 6 | JOB_CONTROL | 1 (`_POSIX_JOB_CONTROL`) | = |
| 7 | SAVED_IDS | -1 (`kern.saved_ids` is 0, `kern_mib.c:132-138`, `_POSIX_SAVED_IDS` not defined) | = |
| 8 | VERSION | 200112 (`kern.posix1version` = `_POSIX_VERSION`) | = |
| 9 | BC_BASE_MAX | 99 | = |
| 10 | BC_DIM_MAX | 2048 | = |
| 11 | BC_SCALE_MAX | 99 | = |
| 12 | BC_STRING_MAX | 1000 | = |
| 13 | COLL_WEIGHTS_MAX | 10 (`include/limits.h:68`) | 0 (S1-a) |
| 14 | EXPR_NEST_MAX | 32 | = |
| 15 | LINE_MAX | 2048 | = |
| 16 | RE_DUP_MAX | 255 | = |
| 17 | 2_VERSION | 199212 | = |
| 18 | 2_C_BIND | 200112 | = |
| 19 | 2_C_DEV | -1 | = |
| 20 | 2_CHAR_TERM | 1 | = |
| 21 | 2_FORT_DEV | -1 | = |
| 22 | 2_FORT_RUN | 200112 | = |
| 23 | 2_LOCALEDEF | -1 | = |
| 24 | 2_SW_DEV | -1 | = |
| 25 | 2_UPE | 200112 | = |
| 28 | ASYNCHRONOUS_IO | 200112 | = |
| 29 | MAPPED_FILES | 200112 | = |
| 30 | MEMLOCK | -1 | = |
| 31 | MEMLOCK_RANGE | 200112 | = |
| 32 | MEMORY_PROTECTION | 200112 | = |
| 33 | MESSAGE_PASSING | 200112 | = |
| 34 | PRIORITIZED_IO | -1 | = |
| 35 | PRIORITY_SCHEDULING | 200112 (`p1003_1b.c:105`) | = |
| 36 | REALTIME_SIGNALS | 200112 | = |
| 37 | SEMAPHORES | 200112 | = |
| 38 | FSYNC | 200112 | = |
| 39 | SHARED_MEMORY_OBJECTS | 200112 | = |
| 40 | SYNCHRONIZED_IO | -1 | = |
| 41 | TIMERS | 200112 | = |
| 42 | AIO_LISTIO_MAX | 256 (`vfs_aio.c:93,183-185`, `max_aio_queue_per_proc`) | 16 (S1-b) |
| 43 | AIO_MAX | 1024 (`vfs_aio.c:97,425`) | = |
| 44 | AIO_PRIO_DELTA_MAX | 0 (`vfs_aio.c:426`) | = |
| 45 | DELAYTIMER_MAX | 2147483647 (`kern_time.c:1094`, `INT_MAX`) | = |
| 46 | MQ_OPEN_MAX | -1 (never set, so 0, so the default -1) | = |
| 48 | RTSIG_MAX | 62 (`kern_sig.c:248`, 126 - 65 + 1) | = |
| 49 | SEM_NSEMS_MAX | -1 (sysconf.c returns -1 directly) | 30 (S1-c) |
| 50 | SEM_VALUE_MAX | 2147483647 (`include/semaphore.h:50`) | = |
| 51 | SIGQUEUE_MAX | 128 (`kern_sig.c:138,249`) | = |
| 52 | TIMER_MAX | 32 (`sys/sys/timers.h:86`) | = |
| 59-64 | 2_PBS, 2_PBS_* | -1 | = |
| 65 | ADVISORY_INFO | 200112 | = |
| 66 | BARRIERS | 200112 | = |
| 67 | CLOCK_SELECTION | -1 | = |
| 68 | CPUTIME | 200112 | = |
| 69 | FILE_LOCKING | EINVAL (no case) | = |
| 70 | GETGR_R_SIZE_MAX | -1 | EINVAL (S1-d) |
| 71 | GETPW_R_SIZE_MAX | -1 | EINVAL (S1-d) |
| 72 | HOST_NAME_MAX | 255 (`MAXHOSTNAMELEN` 256 - 1) | = |
| 73 | LOGIN_NAME_MAX | 33 (`MAXLOGNAME`) | = |
| 74 | MONOTONIC_CLOCK | 200112 | = |
| 75 | MQ_PRIO_MAX | 64 (`sys/sys/limits.h:97`) | = |
| 76 | READER_WRITER_LOCKS | 200112 | = |
| 77 | REGEXP | 1 | = |
| 78 | SHELL | 1 | = |
| 79 | SPAWN | 200112 | = |
| 80 | SPIN_LOCKS | 200112 | = |
| 81 | SPORADIC_SERVER | -1 | = |
| 82 | THREAD_ATTR_STACKADDR | 200112 | = |
| 83 | THREAD_ATTR_STACKSIZE | 200112 | = |
| 84 | THREAD_CPUTIME | 200112 | = |
| 85 | THREAD_DESTRUCTOR_ITERATIONS | 4 | = |
| 86 | THREAD_KEYS_MAX | 256 | = |
| 87 | THREAD_PRIO_INHERIT | 200112 | = |
| 88 | THREAD_PRIO_PROTECT | 200112 | = |
| 89 | THREAD_PRIORITY_SCHEDULING | 200112 | = |
| 90 | THREAD_PROCESS_SHARED | 200112 (`include/unistd.h:115`) | -1 (S1-e) |
| 91 | THREAD_SAFE_FUNCTIONS | -1 | = |
| 92 | THREAD_SPORADIC_SERVER | EINVAL (no case) | = |
| 93 | THREAD_STACK_MIN | 2048 (`__MINSIGSTKSZ`, `sys/x86/include/_limits.h:99`) | 16384 (S1-f) |
| 94 | THREAD_THREADS_MAX | -1 (`__ULONG_MAX` as a long) | = |
| 95 | TIMEOUTS | 200112 | = |
| 96 | THREADS | 200112 | = |
| 97 | TRACE | -1 | = |
| 98-100 | TRACE_EVENT_FILTER, _INHERIT, _LOG | EINVAL (no case when `_POSIX_TRACE` is -1) | = |
| 101 | TTY_NAME_MAX | `pathconf("/dev/")` NAME_MAX: 255 on devfs | 255 (console note) |
| 102 | TYPED_MEMORY_OBJECTS | -1 | = |
| 103 | V6_ILP32_OFF32 | -1 | = |
| 104 | V6_ILP32_OFFBIG | -1 (computed: amd64 long is 64 bits) | = |
| 105 | V6_LP64_OFF64 | 1 (computed) | = |
| 106 | V6_LPBIG_OFFBIG | -1 | = |
| 107 | ATEXIT_MAX | 32 (`lib/libc/stdlib/atexit.h:34`) | 64 (S1-g) |
| 108-112 | XOPEN_CRYPT, _ENH_I18N, _LEGACY, _REALTIME, _REALTIME_THREADS | -1 | = |
| 113 | XOPEN_SHM | 1 if `kern.ipc.shmmin` exists, else -1 | -1 (console note; the console has no SysV shared memory node) |
| 114 | XOPEN_STREAMS | -1 | = |
| 115 | XOPEN_UNIX | -1 | = |
| 116, 117 | XOPEN_VERSION, XOPEN_XCU_VERSION | EINVAL (not defined) | = |
| 118 | IPV6 | 200112 if an IPv6 datagram socket opens, else 0 | 200112 (console note) |
| 119 | RAW_SOCKETS | 200112 | = |
| 120 | SYMLOOP_MAX | 32 (`MAXSYMLINKS`) | = |
| 122 | CPUSET_SIZE | 32 (`kern.sched.cpusetsize`, `CPU_SETSIZE` 256 bits) | 8 (S1-h) |
| other | | EINVAL | = |

### 3.2 Table K (sysctl strings and integers) and table R (getrlimit)

| Node | Answer | Source |
|---|---|---|
| kern.ostype | "FreeBSD" | FreeBSD; console note |
| kern.osrelease | "0.0-prototype" | console note (firmware 13.60) |
| kern.osrevision | 199506 | FreeBSD `BSD` (`sys/sys/param.h:43`); console note |
| kern.version | Ariel's own string naming Ariel and its version (wording implementer's choice) | Ariel; decided K1 |
| kern.argmax | 262144 | FreeBSD `ARG_MAX`; console note |
| kern.hostname | "" (only the NUL) | console note (empty host name) |
| kern.ngroups | 1023 | FreeBSD `NGROUPS_MAX`; console note |
| kern.osreldate | 900000 | console note (FreeBSD 11.4's own would be 1104000; the console's is not) |
| hw.machine | "amd64" | FreeBSD amd64; console note |
| hw.model | "100-000001020" followed by spaces to 47 characters | console note (a base PS5; whether other models differ is unknown) |

| Resource | Soft = hard | Source |
|---|---|---|
| CPU 0, FSIZE 1, CORE 4, SBSIZE 9, VMEM 10, NPTS 11, SWAP 12, KQUEUES 13, UMTXP 14 | infinity | FreeBSD process-0 defaults (`sys/kern/init_main.c:~560-578`: every limit infinity except those it sets) |
| DATA 2 | 0x800000000 | console note (12.70); decided R1 |
| STACK 3 | 0x200000 (2 MiB) | console note (12.70); the payload's main thread stack was 2 MiB too |
| RSS 5, MEMLOCK 6 | infinity | console note (12.70) |
| NPROC 7 | 1604 | console note (12.70 and 11.60) |
| NOFILE 8 | the host's soft limit, as soft and hard | Ariel; decided R2 (console note: 13952) |

### 3.3 Needs a source or Ariel's own choice: decided by the main session on 2026-12-20

- **S1 (a-h), sysconf values where the console note and FreeBSD 11.4 disagree.** Old answers
  (console note, 13.60, rank 4): a 13 COLL_WEIGHTS_MAX 0; b 42 AIO_LISTIO_MAX 16 (FreeBSD's
  `AIO_LISTIO_MAX` constant, `sys/sys/aio.h:57`); c 49 SEM_NSEMS_MAX 30 (FreeBSD's kernel `SEM_MAX`,
  `uipc_sem.c:81,1022`); d 70 and 71 EINVAL; e 90 THREAD_PROCESS_SHARED -1; f 93 THREAD_STACK_MIN
  16384; g 107 ATEXIT_MAX 64; h 122 CPUSET_SIZE 8 (the console note: 8 on a 16-processor console,
  so it does not follow the count). FreeBSD 11.4 (rank 3) is the console kernel's ancestor, not the
  console's libc, which the notes show differs (kern.osreldate, CPUSET_SIZE).
  **Decided (2026-12-20): the console values (rank 4)**, so Ariel answers 13 0, 42 16, 49 30, 70 and 71 EINVAL, 90 -1, 93 16384, 107 64, 122 8: the question is what the console's libkernel
  answers, a value FreeBSD's source cannot give; each is a single fact, not AnyPS5's compilation.
- **S2, a computed sysconf value that cannot be obtained.** The old code answered -1 with EIO
  (AnyPS5 only; the note says never seen on a console). FreeBSD: -1 with errno unchanged for an
  infinite limit; a failed host query is Ariel's own concern. **Decided (2026-12-20):** FreeBSD's (-1,
  errno unchanged) for an infinite NPROC/NOFILE soft limit; stop the run naming the name when a host
  query Ariel depends on fails (Ariel's rule).
- **S3, processor count and physical pages (57, 58, 121, hw.ncpu).** Console 16, 16, 139888. Old:
  the host's. **Decided (2026-12-20):** the host's (Ariel's honest count; a title sizing thread pools
  to 16 on 12 host threads is not helped by a console number). Ariel's choice either way.
- **N1, notification checks.** Options: (A) keep the old refusals (AnyPS5 only); (B) the console
  shape (firmware note): 0 for any request; null `request` 0x8002000E (a write from an unreadable
  buffer fails with EFAULT, FreeBSD `write(2)`); log the text at offset 45 when the request is at
  least 46 bytes and holds a NUL after offset 45, else log the size; device and flags ignored.
  **Decided (2026-12-20): B** (closest to the console; nothing in a title can depend on refusals the
  console does not make).
- **R1, RLIMIT_DATA.** Console 0x800000000 (32 GiB) both. Old: the host's (usually infinity on the
  board). **Decided (2026-12-20):** the console value; Ariel enforces no data limit, so only the number
  a title reads changes.
- **R2, RLIMIT_NOFILE.** Console 13952 both (and `getdtablesize` 12555). Old: the host's soft and
  hard limits. **Decided (2026-12-20):** the host's soft limit as both values, since Ariel's descriptors
  are host descriptors and EMFILE comes at the host's limit (Ariel's choice).
- **K1, kern.version.** Console: the firmware's build string (13.60: "r229358/releases/13.60
  Jul 17 2026 02:16:29"). Old: "FreeBSD 11.4-RELEASE\n" (AnyPS5's choice). **Decided (2026-12-20):**
  Ariel's own string naming Ariel and its version (the console's names a Sony build; Ariel's
  firmware is not that).
- **K2, the pathname.** "/app0/eboot.bin" is unverified on retail consoles (console note: not
  measured). It is where Ariel mounts the title's executable. **Decided (2026-12-20):** keep it (Ariel).
- **K4, kern.proc.proc with `old` null.** FreeBSD 11.4 reports an estimate of five records; old
  code one record. **Decided (2026-12-20):** one record (the honest size of what is returned).
- **K5, vm.loadavg values.** The console's answer to an application is unmeasured.
  **Decided (2026-12-20):** the host's averages (Ariel's choice).
- **K6, hw.physmem / hw.realmem.** Console note: a payload process gets ENOENT for both (by name
  and by MIB 6.5, 6.12). Old: answered with `_SC_PHYS_PAGES` x 16384. FreeBSD answers them.
  **Decided (2026-12-20): ENOENT** for both, by name and by MIB, like the other absent nodes of
  section 2.4 (rank 4 over rank 6; closest to the console). This is a change from the old code.
- **kern.rng_pseudo** (section 2.5): unchanged, ENOENT; a known gap (decided 2026-12-20).
- **K7, ENOTDIR below every answered leaf** (FreeBSD) instead of only below the kern leaves.
  **Decided (2026-12-20):** FreeBSD's rule.
- **B1, sysctlbyname with a name of 1024 bytes or more.** FreeBSD and the console note:
  ENAMETOOLONG (63). Old: EINVAL. **Decided (2026-12-20):** ENAMETOOLONG.

## 4. Internal contract

- Exported symbols bound in `system/libs/nid_table.c` (declared there as `void name(void)`):
  `ariel_getrlimit`, `ariel_sysconf`, `ariel_sysctl`, `ariel_sysctlbyname`,
  `sceKernelSendNotificationRequest`. Names and NIDs must not change.
- `system/test_kbatch3.c` declares them with the signatures of section 2 and the type
  `struct ps5_rlimit { int64_t cur, max; }`. No other file in `system/` calls the cut functions or
  reads the cut tables (searched 2026-12-20).
- Uses from the rest of Ariel: `ariel_thread()->errno_bsd`, `ariel_stop`, `ARIEL_CALL`,
  `ariel_getpid` (declared in the file), `PS5_PAGE`.
- No global state is shared with other files. Any state the rewrite keeps (a cached boot time, a
  random source) is private, implementer's choice.
- Build: `KBATCH3` in `system/Makefile` builds `test_kbatch3` from this file; the file is also in
  `ariel-run`'s loader list.

## 5. Tests (`system/test_kbatch3.c`)

Stand as requirements (FreeBSD or the console note backs them):
"RLIMIT_STACK", "RLIMIT_NPROC", "RLIMIT_CPU infinite", "RLIMIT_NOFILE positive",
"resource 15 EINVAL", "null limit EFAULT", "_SC_PAGESIZE 16 KiB", "errno left alone",
"_SC_CLK_TCK 128", "_SC_ARG_MAX", "table: name 6", "_SC_NPROCESSORS_ONLN positive",
"name 27 ENOENT", "unknown name EINVAL", "hw.pagesize", "hw.pagesize write EPERM",
"kern.ostype", "size query", "short buffer ENOMEM", "1.6 absent ENOENT", "one-level name EINVAL",
"kern.proc.pathname", "pathname of another pid ESRCH", "top-level 50 ENOENT",
"by name kern.osreldate", "by name, trailing dot", "by name, a node EINVAL",
"by name kern.cp_time ENOENT", "by name null EFAULT", "notification" (accepted),
"notification null EFAULT".

"table: name 93" (16384) stands: S1-f took the console value.

Pin AnyPS5-only behaviour; rewritten with this step (decided 2026-12-20, N1-B):
- "notification size EINVAL" (size 100), "notification device 1 ENOTSUP", "notification type 3
  ENOTSUP", "notification without a NUL EINVAL": each becomes an accepted request (0); the size-100
  and no-NUL cases check that the run log names the size instead of a text.

To add with the rewrite (each with a control that must fail, `CLAUDE.md` rule 5): ENOTDIR below
an answered leaf other than kern's (K7); ENAMETOOLONG for a 1024-byte name (B1); `hw.physmem` and
`hw.realmem` ENOENT by name and by MIB (K6); `kern.proc.pid` with pid -1 ESRCH; the kinfo_proc
record (size 1088, pid at 72, ppid at 76, comm at 447, `ki_flag` 0); `vm.loadavg` size 24 with
fscale 2048; `kern.arandom` capped at 256; the S1 values (13 0, 42 16, 49 30, 70/71 EINVAL, 90 -1,
107 64, 122 8); RLIMIT_DATA 0x800000000 both (R1); RLIMIT_NOFILE soft = hard = the host's soft
limit (R2); `_SC_CHILD_MAX` / `_SC_OPEN_MAX` -1 with errno unchanged when that soft limit is
infinite (S2, testable only if the test can set the limit; else recorded as not tested).
