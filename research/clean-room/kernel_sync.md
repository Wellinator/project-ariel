# libkernel event flags, semaphores and `_umtx_op`: the behaviour a title sees (clean-room specification)

Status: written 2026-12-20 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of `system/libs/kernel_sync.c` (the whole file) and of `_umtx_op` in `system/libs/sync_on_address.c`.
The read-only audit of 2026-12-08 rates kernel_sync.c's event-flag and semaphore family H (close
paraphrase of a GPL-2.0-only emulator, check for check) and sync_on_address.c's `_umtx_op` and its
timeout reader M. This file is the whole input of the implementer of step 2. It holds facts only:
the title-visible interface, observed behaviour with its source and rank, Ariel's internal
contract, and the requirements in the tests. Where no source says how something works inside, it
is marked **implementer's choice**. Nothing here describes how another implementation is built.

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; Ariel's own headers (`system/libs/process.h`);
  the parts of `system/libs/sync_on_address.c` that remain after the cut (the address-wait table,
  `sceKernelSyncOnAddressWait*` and `sceKernelSyncOnAddressWake`); `system/libs/kernel_time.c`
  (`ariel_clock_gettime`), `system/libs/pthread_thread.c` (`scePthreadSelf`,
  `scePthreadGetschedparam`), `system/libs/kernel_exception.c` (its header comment, the deferral
  contract); `system/test_ksync.c`, `system/test_kbatch3.c`, `system/Makefile`,
  `system/libs/nid_table.c`; FreeBSD's public source and manual pages (`_umtx_op(2)`,
  `sys/sys/umtx.h`, `sys/sys/_umtx.h`, `sys/kern/kern_umtx.c`, `lib/libthr/thread/thr_umtx.c`, release
  11.0.0) and POSIX / glibc documentation.
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are
  evidence for the spec writer only); the removed code, in any form: `git log -p`, `git show`,
  `git blame`, `git diff` or an old checkout of `system/libs/kernel_sync.c` or of the lines of
  `system/libs/sync_on_address.c` the cut removes; `private/license-audit-20261208/`; and the
  sections "Event flags", "Semaphores" of `research/libkernel-spec/sync.md` and the `_umtx_op`
  bullet of `research/libkernel-spec/batch3.md` (they describe the old design step by step).
- Where a fact below is cited to an emulator, it is a fact that emulator reports about the
  console's interface, restated here so the source is not needed. Ranks are those of
  `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 3 FreeBSD's source; 4 a third party's
  measurement on a PS5 (here: payload processes on PS5 firmware 11.60 / 13.40 / 13.60 that
  AnyPS5's notes report as measured, and prosper's console oracle `kernel.golden.tsv`, captured
  2026-10-08); 5 two emulators that agree (AnyPS5 with Kyty or shadPS4; shadPS4 is a PS4 emulator,
  same libkernel names and NIDs); 6 one emulator alone.
- Nothing in this file was measured on a PS5 by the project, nor on the board.

## 1. The cut

### 1.1 `system/libs/kernel_sync.c`: the whole file

Every function in the file is in the audited family or exists only to serve it, so the whole file
goes. First, without opening the file:

    python -I tools/clean_room_cut.py system/libs/kernel_sync.c sce g_reg kobj_init kobj_get kobj_put kobj_delete deadline_after cond_wait usec_left evf_mode_ok evf_match evf_consume k_CreateEventFlag k_DeleteEventFlag k_SetEventFlag k_ClearEventFlag k_CancelEventFlag evf_enter k_PollEventFlag k_WaitEventFlag self_prio k_CreateSema k_DeleteSema k_SignalSema k_PollSema k_WaitSema k_CancelSema sceKernelCreateEventFlag sceKernelDeleteEventFlag sceKernelSetEventFlag sceKernelClearEventFlag sceKernelCancelEventFlag sceKernelPollEventFlag sceKernelWaitEventFlag sceKernelCreateSema sceKernelDeleteSema sceKernelSignalSema sceKernelPollSema sceKernelWaitSema sceKernelCancelSema --spec research/clean-room/kernel_sync.md

(40 names; tried on a copy 2026-12-20, exit 0.) The tool cannot cut what remains (the header
comment, macros, struct and enum definitions, a file-scope list head, prototypes): all of it is
the old design. Then empty the file without reading it (`: > system/libs/kernel_sync.c`) and write
the new file from scratch, keeping the file name and the SPDX line `// SPDX-License-Identifier: MIT`.

### 1.2 `system/libs/sync_on_address.c`: `_umtx_op` only

    python -I tools/clean_room_cut.py system/libs/sync_on_address.c umtx_timeout ariel_umtx_op --spec research/clean-room/kernel_sync.md

Then delete, without displaying it, the comment block between the line that starts
`/* ---- _umtx_op, batch 3` and the prototype `int ariel_clock_gettime(int id, void *tp);` (that
block describes the old steps), keeping the prototype line:

    sed -i '/^\/\* ---- _umtx_op, batch 3/,/^int ariel_clock_gettime(int id, void \*tp);$/{/^int ariel_clock_gettime/!d}' system/libs/sync_on_address.c

(Both tried on a copy 2026-12-20: exit 0, the two cut markers and the prototype remain.) The rest of
the file (the waiter table, the four `sceKernelSyncOnAddress*` waits, the wake, the 8- and 16-bit
waits) is not part of this step; the implementer may read it and must not change its behaviour.

## 2. Common facts

- **Calling convention.** SysV x86-64; every function below is reached from title code through
  `system/libs/nid_table.c`.
- **Error codes of the `sceKernel*` functions.** 0 is success; an error is `0x80020000 | errno`
  with the errno in **FreeBSD** numbering, returned directly; these functions do not set the
  title's errno. Values used here (FreeBSD `sys/sys/errno.h`, rank 3; the encoding: AnyPS5, Kyty,
  shadPS4 agree, rank 5, and prosper's oracle measured `0x80020003`, `0x80020010`, `0x80020016`,
  rank 4): EPERM 1 `0x80020001`, ESRCH 3 `0x80020003`, ENOMEM 12 `0x8002000C`, EACCES 13
  `0x8002000D`, EBUSY 16 `0x80020010`, EINVAL 22 `0x80020016`, ETIMEDOUT 60 `0x8002003C`,
  ENAMETOOLONG 63 `0x8002003F`, ECANCELED 85 `0x80020055`.
- **Handles.** An event flag and a semaphore are 8-byte opaque values the create call writes and
  the title passes back. The console hands out small integers (0x22 for the first event flag of a
  payload process, firmware 13.60, rank 4); what Ariel hands out is **implementer's choice**, but
  every call must recognise a handle that is not a live object of the right kind (never created,
  deleted, null, any other value) and answer ESRCH without touching memory through it (measured
  for event flags: deleted, null or bogus handle ESRCH, rank 4; for semaphores: poll, signal and
  second delete of a deleted one ESRCH, prosper's oracle, rank 4). An event-flag handle must not be
  accepted as a semaphore or the reverse (ESRCH).
- **Timeouts** (`KernelUseconds`, `unsigned int`, microseconds; AnyPS5, Kyty, shadPS4 agree, rank
  5): a pointer, null = wait forever; otherwise relative to the call, and in/out: when the call
  blocked, the pointee receives the time left on return (0 after a timeout). A call that is
  satisfied at once, or rejected by an argument check, leaves `*timeout` untouched (EINVAL cases
  measured, rank 4; the satisfied case AnyPS5 + shadPS4, rank 5). `*timeout == 0` with the
  condition not met: ETIMEDOUT at once. Which host clock measures the wait is **implementer's
  choice** (a clock that does not jump with wall-clock changes is expected).
- **Names.** Kept for debugging only; no title-visible effect beyond the event-flag length check.

## 3. Event flags

A 64-bit pattern with a queue of waiting threads. Constants (AnyPS5, Kyty, shadPS4 agree, rank 5):
attributes `TH_FIFO 0x01`, `TH_PRIO 0x02`, `SINGLE 0x10`, `MULTI 0x20`, `SHARED 0x100` (AnyPS5;
accepted by the console, see Create); wait modes `AND 0x01`, `OR 0x02`, `CLEAR_ALL 0x10`,
`CLEAR_PAT 0x20`.

Matching: AND is met when every bit of the waited pattern is set in the flag; OR when any is.
Clearing on success: CLEAR_ALL sets the flag's pattern to 0; CLEAR_PAT clears the waited bits;
neither leaves it. The result written to `*result_pat` on success is the pattern **before** the
clear (AnyPS5, shadPS4, rank 5; `test_ksync` "result = the pattern before the clear"). A null
`result_pat` is allowed everywhere and is simply not written.

A valid wait mode has exactly one of AND / OR and at most one of the two clear bits; any other bit
pattern is invalid (measured: modes 0x00, 0x03, 0x04, 0x31 EINVAL, firmware 11.60; both clear bits
EINVAL, rank 4).

### sceKernelCreateEventFlag (NID `BpFoboUJoZU`, libkernel)

`int sceKernelCreateEventFlag(void **out, const char *name, uint32_t attr, uint64_t init, const void *param)`

- Success: a new flag with pattern `init`, handle written to `*out`, returns 0.
- EINVAL: `out` or `name` null (AnyPS5, shadPS4, rank 5); `attr` with both SINGLE and MULTI, with
  both TH_FIFO and TH_PRIO, or with any bit outside 0x01|0x02|0x10|0x20|0x100 (measured: 0x3,
  0x30, 0x40, 0x200 EINVAL, firmware 13.60, rank 4).
- ENAMETOOLONG: `strlen(name) >= 32` (measured with a 32-byte name, rank 4; a 31-byte name is
  accepted, `test_ksync`).
- Order a title can observe: the attribute check comes **before** the name-length check (measured:
  attr 0x3 / 0x30 / 0x40 / 0x200 with a 32-byte name answer EINVAL; attr 0 and 0x100 with it answer
  ENAMETOOLONG, rank 4).
- ENOMEM: the object cannot be allocated.
- attr 0 is accepted and means single-waiter, arrival order (AnyPS5, shadPS4, rank 5). Titles seen
  pass 0x10, 0x21, 0x22 (AnyPS5's notes on 114 call sites in 12 titles, rank 4 as a title-call-site
  report); title A's IL2CPP creates `resumeEvent` (board run `20261107-171554-system`).
- SHARED (0x100): accepted; on the console it makes the flag openable by name with
  `sceKernelOpenEventFlag`, which Ariel does not supply (no title imports it). Ariel logs one line
  saying SHARED is recorded only (wording **implementer's choice**). AnyPS5 also refuses a second
  SHARED flag with the same name (EPERM, rank 6): not required.
- `param`: ignored (AnyPS5 rank 6; Kyty aborts and shadPS4 answers EINVAL on non-null, which do not
  agree): see section 6.

### sceKernelDeleteEventFlag (NID `8mql9OcQnd4`)

`int sceKernelDeleteEventFlag(void *h)`

- ESRCH for a handle that is not a live flag (second delete included, `test_ksync` "delete twice").
- Otherwise 0. Every thread blocked in `sceKernelWaitEventFlag` on it returns EACCES with
  `*result_pat` = 0 (AnyPS5, shadPS4, rank 5). From the delete's return on, the handle answers
  ESRCH to every call. The object's memory must outlive every waiter still inside a call (no
  use-after-free); whether the delete returns before or after those waiters have left is
  **implementer's choice** (both emulators return after).

### sceKernelSetEventFlag (NID `IOnSvHzqu6A`)

`int sceKernelSetEventFlag(void *h, uint64_t bits)`

- ESRCH for a handle that is not a live flag. Otherwise 0.
- The pattern becomes pattern | bits. Then the waiters are considered **in queue order, at set
  time**: each one whose condition is now met is released with result 0, its `*result_pat` is the
  pattern at the moment it was released, and its clear mode is applied at once, so a later waiter in
  the queue is tested against the pattern after that clear (AnyPS5 and shadPS4 agree, rank 5; Kyty
  lets each woken waiter re-test for itself, which makes the outcome depend on wake order: not
  followed). `test_ksync` "set-time ordering": two OR|CLEAR_ALL waiters on bit 1, one set of bit 1
  releases only the first; a second set releases the second.
- A waiter released by a set returns 0 with that result even if a cancel or delete happens before
  it resumes (AnyPS5, rank 6; follows from the release being decided at set time).
- Queue order: arrival order for TH_FIFO and attr 0; for TH_PRIO see section 6.

### sceKernelClearEventFlag (NID `7uhBFWRAS60`)

`int sceKernelClearEventFlag(void *h, uint64_t keep)`

- ESRCH for a handle that is not a live flag. Otherwise 0.
- The pattern becomes pattern & `keep`: the bits **given are the ones kept** (AnyPS5, Kyty,
  shadPS4 all agree, rank 5; `test_ksync` "clear kept 0x30" and its control). Releases nobody.
  Imported by title A's `Il2cppUserAssemblies.prx`.

### sceKernelCancelEventFlag (NID `PZku4ZrXJqg`)

`int sceKernelCancelEventFlag(void *h, uint64_t set, int *nwaiting)`

- ESRCH for a handle that is not a live flag. Otherwise 0.
- If `nwaiting` is not null it receives the number of threads waiting on the flag at that moment
  (AnyPS5, shadPS4, rank 5). The pattern becomes `set`. Every thread waiting at that moment returns
  ECANCELED; its `*result_pat`: see section 6 (open: 0 or `set`). A set after the cancel does not
  satisfy a cancelled waiter (rank 6). Threads that start waiting after the cancel are not affected.

### sceKernelPollEventFlag (NID `9lvj5DjHZiA`)

`int sceKernelPollEventFlag(void *h, uint64_t bits, uint32_t mode, uint64_t *result_pat)`

The non-blocking form of the wait.
- Order a title can observe: ESRCH (not a live flag) first; then EINVAL for `bits == 0` or an
  invalid mode, with `*result_pat` untouched (measured: "once the event flag is resolved", result
  untouched, rank 4); then EPERM, `*result_pat` = 0 (AnyPS5, rank 6 for the written 0; the EPERM
  itself AnyPS5 + shadPS4, rank 5) when the flag is single-waiter (not MULTI) and a thread is
  already waiting on it (`test_ksync` "poll on it EPERM too").
- Condition met: the result and the clear as in the matching rules above, returns 0.
- Not met: EBUSY, `*result_pat` = the current pattern (AnyPS5, shadPS4, rank 5; `test_ksync`
  "EBUSY reports the pattern"). Measured on a flag holding 0x5 for patterns 0x1, 0x3, 0x4 under
  AND / OR with and without each clear bit: answers as these rules give (rank 4).
- A flag in the middle of being deleted: EACCES with `*result_pat` = 0 (AnyPS5, rank 6; only
  reachable in a window **implementer's choice** may close by answering ESRCH instead).

### sceKernelWaitEventFlag (NID `JTvBflhYazQ`)

`int sceKernelWaitEventFlag(void *h, uint64_t bits, uint32_t mode, uint64_t *result_pat, unsigned *timeout)`

- The same checks, in the same order, as Poll (ESRCH, then EINVAL with result and timeout
  untouched, measured rank 4, then EPERM for a second waiter on a single-waiter flag,
  `test_ksync` "single flag, second waiter EPERM").
- Condition already met: result and clear as above, returns 0, `*timeout` untouched.
- Otherwise the thread joins the queue and blocks until one of:
  - a set releases it: 0, the result as in Set;
  - the timeout runs out: ETIMEDOUT, `*result_pat` = the current pattern, `*timeout` = 0 (AnyPS5,
    shadPS4, rank 5; `test_ksync` "ETIMEDOUT reports the pattern", "time left 0", waited at least
    the requested time);
  - a cancel: ECANCELED (result: section 6);
  - a delete: EACCES, `*result_pat` = 0 (rank 5).
  In every blocked case `*timeout` (when given) receives the time left.
- While blocked, the thread can receive a raised exception (section 5).

## 4. Semaphores

A counting semaphore with a maximum, waits that take several tokens, cancel and delete.
Attributes: `0x01` FIFO, `0x02` priority order (AnyPS5, shadPS4, Kyty for 0x01, rank 5); attr 0
queues in arrival order (AnyPS5, shadPS4, rank 5).

### sceKernelCreateSema (NID `188x57JYp0g`)

`int sceKernelCreateSema(void **out, const char *name, uint32_t attr, int init, int max, void *opt)`

- Success: count = `init`, maximum = `max`, the initial count remembered (Cancel uses it), handle
  written to `*out`, returns 0 (prosper's oracle, rank 4).
- EINVAL: `name` null; `init < 0`; `init > max`; `max <= 0` (each measured, prosper's oracle, rank
  4); `attr` with both 0x01 and 0x02, or with a bit outside 0x01|0x02|0x100 (attr 3 and attr above 2
  other than 0x100..0x102: AnyPS5 + shadPS4, rank 5).
- attr 0x100, 0x101, 0x102 are accepted and give a working semaphore; the meaning of 0x100 is
  unknown (measured, firmware 13.60, rank 4). Ariel ignores the bit. 0x103: section 6.
- `out` null: the console faults (measured, rank 4); Ariel answers EINVAL instead (Ariel's choice,
  `test_ksync` "sema null handle EINVAL").
- Names of any length are accepted (AnyPS5, rank 6). `opt` is ignored (AnyPS5, shadPS4, rank 5).
- Title A's IL2CPP creates its suspend / resume semaphores with it (board run
  `20261107-171554-system`).

### sceKernelDeleteSema (NID `R1Jvn8bSCW8`)

`int sceKernelDeleteSema(void *h)`

- ESRCH for a handle that is not a live semaphore (second delete measured, rank 4). Otherwise 0
  (prosper's oracle).
- Every blocked waiter returns EACCES (AnyPS5, shadPS4, rank 5; `test_ksync` "sema waiter
  EACCES"). Afterwards the handle answers ESRCH (measured, rank 4). Memory lifetime as for event
  flags (**implementer's choice** how).

### sceKernelSignalSema (NID `4czppHBiriw`)

`int sceKernelSignalSema(void *h, int count)`

- ESRCH for a handle that is not a live semaphore (measured on a deleted one, rank 4).
- EINVAL: `count <= 0` (0 measured, prosper's oracle; negative per AnyPS5's note of the
  same measurement, rank 4); the current count plus `count` would exceed the maximum (measured,
  prosper's oracle, rank 4). On EINVAL nothing changes.
- Otherwise 0: the count grows by `count`, then the queued waiters are served **in queue order**:
  each one whose need fits the current count takes its tokens and returns 0; one that needs more
  than is left is passed over and stays queued, and later waiters can still be served (AnyPS5,
  shadPS4 agree, rank 5; `test_ksync` "B released past A", "order B then A").

### sceKernelPollSema (NID `12wOHk8ywb0`)

`int sceKernelPollSema(void *h, int need)`

- ESRCH for a handle that is not a live semaphore (measured, rank 4).
- EINVAL: `need <= 0` or `need > max` (0 and a need past the maximum measured,
  prosper's oracle, rank 4).
- The count is at least `need`: it drops by `need`, returns 0. Otherwise EBUSY, nothing
  changes (both measured, prosper's oracle, rank 4). Takes tokens even when other threads are queued
  (AnyPS5, shadPS4, rank 5).

### sceKernelWaitSema (NID `Zxa0VhQVTsk`)

`int sceKernelWaitSema(void *h, int need, unsigned *timeout)`

- ESRCH for a handle that is not a live semaphore.
- EINVAL: `need <= 0` or `need > max`, `*timeout` untouched (measured for 0, -1 and above the
  maximum, firmware 11.60, rank 4; `test_ksync` "wait need 4 > max", "wait need 0").
- The count is at least `need`: take the tokens at once, return 0, `*timeout` untouched, even if
  other threads are queued (AnyPS5, shadPS4, rank 5).
- Otherwise the thread queues and blocks until: a signal serves it (0); the timeout runs out
  (ETIMEDOUT, `*timeout` = 0; `test_ksync` "sema time left 0"); a cancel (ECANCELED); a delete
  (EACCES). `*timeout` receives the time left whenever the thread blocked.
- Queue order: arrival order for attr 0 and 0x01; for 0x02 by the waiting thread's PS5 priority at
  the moment it starts to wait, the lower number first, arrival order among equal priorities
  (AnyPS5, shadPS4, rank 5; `test_ksync` "prio 300 released first", "order H then L"). A
  priority change while waiting does not move the thread (rank 6). The thread's PS5 priority is
  the one `scePthreadGetschedparam` reports for `scePthreadSelf()` (section 5); a thread Ariel did
  not create as a PS5 thread: **implementer's choice** (the old code used 0).
- While blocked, the thread can receive a raised exception (section 5).

### sceKernelCancelSema (NID `4DM06U2BNEY`)

`int sceKernelCancelSema(void *h, int count, int *nwaiting)`

- ESRCH for a handle that is not a live semaphore.
- EINVAL: `count > max` (AnyPS5, rank 6; shadPS4 has no such check), nothing changes.
- Otherwise 0: `*nwaiting` (if not null) = the number of queued waiters; every queued waiter
  returns ECANCELED; the count becomes `count`, or the initial count from Create when `count < 0`
  (AnyPS5, shadPS4, rank 5; `test_ksync` "count back to init 1"). No tokens are handed to the
  cancelled waiters.

## 5. Ariel's internal contract

- **Exports.** The 13 functions above, with exactly these names and signatures (C `int` returns),
  non-static: `sceKernelCreateEventFlag`, `sceKernelDeleteEventFlag`, `sceKernelSetEventFlag`,
  `sceKernelClearEventFlag`, `sceKernelCancelEventFlag`, `sceKernelPollEventFlag`,
  `sceKernelWaitEventFlag`, `sceKernelCreateSema`, `sceKernelDeleteSema`, `sceKernelSignalSema`,
  `sceKernelPollSema`, `sceKernelWaitSema`, `sceKernelCancelSema`. `nid_table.c` declares them
  `void name(void)` (lines 228-231) and binds them in the libkernel block (rows 864-876, the NIDs
  given above); `test_ksync.c` declares them with the real signatures. Nothing else in the tree
  uses anything from `kernel_sync.c`; every other symbol of the new file should be `static`.
- **Build.** `kernel_sync.c` is in `LOADER` (`system/Makefile` line 27) and in `test_ksync`
  (line 147, linked with `kernel_exception.c`, `pthread_thread.c`, `pthread_sync.c`). Compiles
  with the project's `CFLAGS` (warnings are errors).
- **Used from other files.** `struct ps5_thread *scePthreadSelf(void)` and
  `int scePthreadGetschedparam(struct ps5_thread *t, int *policy, struct sched_param_ps5 *p)` with
  `struct sched_param_ps5 { int prio; }` (`pthread_thread.c` lines 586, 1127, 1170; declare them
  locally, as `pthread_thread.c` has no header); `process.h`: `ARIEL_CALL`, `ARIEL_CALL_HOT`,
  `ariel_defer_begin/end/open/close`.
- **Call logging.** Each export logs its call with `ARIEL_CALL` (create, delete, cancel) or
  `ARIEL_CALL_HOT` (set, clear, poll, wait, signal: called often). Format **implementer's choice**.
- **Exceptions (`kernel_exception.c`, its header comment).** A raised exception
  (`sceKernelRaiseException`) must not run the title's handler while the thread holds any lock of
  this library: every stretch that holds one is inside `ariel_defer_begin` / `ariel_defer_end`.
  A blocking wait must stay interruptible: while blocked, the thread opens the bracket with
  `ariel_defer_open` and restores it with `ariel_defer_close`. The handler may call this library
  (`test_ksync`: the handler signals a semaphore while the thread it interrupted is blocked in
  `sceKernelWaitSema` on another one); after the handler the interrupted wait goes on and returns
  as it would have (`test_ksync` "its wait then returned 0").
- **No interplay** with the event queues (`kernel_equeue.c`) or with the address waits: these
  objects post no equeue events.
- **`sync_on_address.c` for `_umtx_op`.** The new `ariel_umtx_op` lives in that file and may use
  its `static int wait_on(const void *addr, uint64_t expected, unsigned width, unsigned *timeout)`
  (returns 0 when woken, `0x80020023` when the value differs, `0x8002003C` on timeout,
  `0x8002000E` for a null address; a pointed-to 0 timeout gives ETIMEDOUT before the value is read)
  and `int sceKernelSyncOnAddressWake(void *addr, int32_t count)` (wakes up to `count` waiters of
  any width on that address, at least one; returns how many). `ariel_umtx_op` is bound in
  `nid_table.c` (declaration line 163, row 2352: libkernel `04AjkP0jO9U` `_umtx_op`) and called by
  `test_kbatch3.c`. `int ariel_clock_gettime(int id, void *tp)` (`kernel_time.c`, the PS5 clock
  ids, `tp` a `{int64 tv_sec; int64 tv_nsec}`) returns 0, or -1 having set the title's errno.

## 6. `_umtx_op` (NID `04AjkP0jO9U`, libkernel)

`int ariel_umtx_op(void *obj, int op, uint64_t val, void *uaddr1, void *uaddr2)`

FreeBSD's `_umtx_op(2)` system call as the console's libkernel exports it (title H's executable
imports it, `research/libkernel-spec/batch3.md` "Board"). Result: 0, or -1 with the title's errno
(`ariel_thread()->errno_bsd`, FreeBSD numbers) set. Facts below are FreeBSD 11.0.0 (rank 3)
unless marked.

- **Operation numbers** (`sys/sys/umtx.h` lines 71-97): 0 RESERVED0, 1 RESERVED1, 2 WAIT, 3 WAKE,
  4-10 the umutex and condition operations, 11 WAIT_UINT, 12-14 rwlock, 15 WAIT_UINT_PRIVATE, 16
  WAKE_PRIVATE, 17-20 MUTEX_WAIT / MUTEX_WAKE / SEM_WAIT / SEM_WAKE, 21 NWAKE_PRIVATE, 22
  MUTEX_WAKE2, 23-24 SEM2_WAIT / SEM2_WAKE, 25 SHM, 26 ROBUST_LISTS. `UMTX_ABSTIME` 0x01 (line
  104). `struct _umtx_time { struct timespec _timeout; uint32 _flags; uint32 _clockid; }`
  (`sys/sys/_umtx.h` lines 71-75): 24 bytes, flags at offset 16, clock id at offset 20.
- **Op outside the table**: EINVAL; FreeBSD's table holds ops 0..26 and a negative op is rejected
  the same way (`kern_umtx.c` `sys__umtx_op`). Ops 0 and 1: EOPNOTSUPP (45) (`__umtx_op_unimpl`;
  also measured on the console, firmware 13.40, rank 4; `test_kbatch3` "op 1 EOPNOTSUPP"). Op 27:
  section 7.
- **WAIT (2), WAIT_UINT (11), WAIT_UINT_PRIVATE (15).** Compare the word at `obj` with `val`: 64
  bits for WAIT (`fueword`, the native long), 32 bits for the other two (`fueword32`, the word
  widened and compared with the whole `val`, so a `val` above `UINT32_MAX` never matches). Equal:
  sleep until woken (0) or until the timeout (ETIMEDOUT 60). Different: return 0 at once, **not**
  an error (`do_wait`; `test_kbatch3` "WAIT_UINT on a differing value: 0 at once", "64-bit WAIT
  compares all 64 bits"). A null `obj`: EFAULT 14 (`test_kbatch3` "null object EFAULT"). Wakes
  are FIFO per address.
- **The timeout** (`__umtx_op_wait*`, `umtx_copyin_umtx_time`): `uaddr2` null = no timeout. Else
  `uaddr1` is the **size** of what `uaddr2` points to: a size up to `sizeof(struct timespec)` (16)
  means a relative `struct timespec` on CLOCK_REALTIME with flags 0; a larger size means a
  `struct _umtx_time`, absolute on its `_clockid` when `_flags & UMTX_ABSTIME`, else relative.
  `tv_sec < 0`, `tv_nsec < 0` or `tv_nsec >= 1000000000`: EINVAL 22 (`test_kbatch3` "unnormalised
  timespec EINVAL"). The timeout is read and checked **before** the object (a bad timespec with a
  null object answers EINVAL). A zero or past timeout: ETIMEDOUT when the value is equal, 0 when it
  differs. Nothing is written back to the time. FreeBSD's own libthr passes size 0 with a
  `struct timespec *` (`lib/libthr/thread/thr_umtx.c` `_thr_umtx_wait`, `_thr_umtx_wait_uint`):
  a null size with a non-null time is a **timespec**, not microseconds (the old code read a u32 of
  microseconds there, an emulator's reading, rank 6: section 7).
- **WAKE (3), WAKE_PRIVATE (16).** Wake up to `val` threads waiting on `obj` (FIFO); when `val <=
  0`, one is still woken if any waits (`umtxq_signal_queue` stops only after the first wake).
  Returns 0, not the number woken. A null `obj`: WAKE answers EFAULT (the shared-key lookup of
  address 0 fails), WAKE_PRIVATE answers 0 (a private key needs no lookup) (`umtx_key_get`;
  `test_kbatch3` "WAKE null EFAULT", "WAKE_PRIVATE null 0"). Waiters of `sceKernelSyncOnAddress*`
  and of `_umtx_op` share one table in Ariel (one process: private and shared keys coincide).
- **NWAKE_PRIVATE (21).** `obj` is an array of `val` addresses (`val` as an int); each address has
  all its waiters woken. `val <= 0`: 0 without reading the array; a null array with `val > 0`:
  EFAULT (`__umtx_op_nwake_private`).
- **Every other operation in 2..26** (the umutex, condition, rwlock, semaphore, SHM and robust-list
  operations): not modelled; the run stops with `ariel_stop` naming the operation number (project
  rule: no answer without a source; wording **implementer's choice**). Measured but not required:
  op 7 on an object that is not a priority-protected umutex answers EINVAL (firmware 13.40, rank 4).
- No title-visible lock order; any lock taken must be released before `ariel_stop`.

## 7. Constants and choices: sources, and what needs a decision

Sourced (rank given above): the error values; the event-flag attribute and mode values; the 32-byte
name limit; the semaphore attributes 0x01 / 0x02 and the accepted 0x100..0x102; the `_umtx_op`
numbers, `UMTX_ABSTIME`, `struct _umtx_time`; `KernelUseconds` in microseconds.

**Implementer's choice** (no source; any answer is acceptable): the handle values; the host clock;
how delete keeps memory alive; log wording; the internal data structures; how a timeout longer than
the host wait can represent is handled (waiting forever is acceptable); the priority used for a
non-PS5 thread; `ENOMEM` on an allocation failure.

**Needs a source or Ariel's own choice** (the main session decides; recommendation first):

1. **`*result_pat` of a cancelled event-flag waiter.** AnyPS5 writes 0 (rank 6); Kyty writes the
   flag's pattern at return and shadPS4 the cancel's `set` value, which agree when nothing else
   happens in between (rank 5). Recommend `set` (rank 5 outranks rank 6). Changes
   `test_ksync` "ECANCELED result 0" (an AnyPS5-only pin).
2. **`_umtx_op` wait with `uaddr1` null and `uaddr2` non-null.** FreeBSD reads a `struct timespec`
   (rank 3, and its libthr calls it that way); AnyPS5 reads a u32 of microseconds (rank 6).
   Recommend FreeBSD. Changes `test_kbatch3` "u32 microseconds 0: ETIMEDOUT at once" (it passes a
   4-byte value, which a timespec reading would overrun: rewrite it with a zero timespec).
3. **`_umtx_op` op 27.** FreeBSD 11: outside the table, EINVAL (rank 3). The console answered 0 for
   op 27 with null arguments (firmware 13.40, rank 4); what it does with real arguments is
   unmeasured. Recommend stopping the run naming the operation (a console operation exists there;
   answering 0 or EINVAL would be a guess). Changes `test_kbatch3` "op 27 EINVAL" (keep EINVAL
   checked with op 28 and -1: FreeBSD and the console agree there, rank 3 / 4).
4. **`_umtx_op` WAKE with `val` above `INT32_MAX`.** FreeBSD passes it to an `int` parameter
   (truncation). Recommend treating it as "all waiters" (Ariel's choice; callers pass 1 or
   `INT_MAX`).
5. **`_umtx_op` absolute timeout with an unknown clock id.** No source read. Recommend EINVAL.
6. **Event-flag TH_PRIO (0x02) queue order.** AnyPS5 queues by arrival regardless (rank 6);
   shadPS4 orders by priority (rank 6, its comparison direction looks inverted for the PS
   convention). Recommend the semaphore rule (lower number first, arrival among equals): the
   attribute's meaning, as for semaphores. No test pins either.
7. **Event-flag `param` non-null.** AnyPS5 ignores it, shadPS4 EINVAL, Kyty aborts (no two agree).
   Recommend ignoring it (the old behaviour; no title is known to pass one).
8. **`*result_pat` on EPERM** (single-waiter flag already waited on). AnyPS5 writes 0 (rank 6);
   shadPS4 leaves it. Recommend leaving it untouched (as the measured EINVAL cases do).
9. **Semaphore attr 0x103** (both orders plus 0x100). AnyPS5 EINVAL (rank 6). Recommend EINVAL
   (both orders at once is the contradiction attr 3 already is).
10. **`sceKernelCancelSema` with `count > max`.** AnyPS5 EINVAL (rank 6), shadPS4 accepts. Recommend
    EINVAL (a count above the maximum is a state Create and Signal never allow); kept in
    `test_ksync` "cancel past max EINVAL".
11. **Unaligned `_umtx_op` object.** FreeBSD's word reads do not require alignment on amd64; AnyPS5
    stops. Recommend accepting it (the address-wait table already supports it).

## 8. Tests

`system/test_ksync.c` (board-free, `make -C system check`; audited clean as code; the AnyPS5 line
numbers in its comments should be re-cited to this file when the tests are touched):

- Stand as requirements: every event-flag creation check (null name, SINGLE|MULTI, FIFO|PRIO,
  unknown bit, 32-byte name, attr 0, 31-byte name with MULTI|FIFO); poll AND / OR, EBUSY with the
  pattern, result before the clear, CLEAR_PAT and CLEAR_ALL, the four EINVAL modes / zero pattern,
  "wait mode 0 EINVAL"; clear keeps the given bits and its **control** (the inverse reading must
  fail); the timeout (ETIMEDOUT, waited at least 20 ms, time left 0, pattern reported; satisfied at
  once leaves the time); set-time ordering with two CLEAR_ALL waiters; cancel counts the waiter,
  ECANCELED, pattern = set afterwards; single-waiter EPERM for wait and poll; delete with a
  waiter (EACCES), set and delete after delete ESRCH, a garbage handle ESRCH; every semaphore
  creation check; poll, EBUSY, signal past max, signal 0, wait need > max and need 0, wait at
  once, the 20 ms timeout; "B released past A" and "order B then A"; cancel (count 1, ECANCELED,
  count back to init, past max EINVAL); delete with a waiter (EACCES) then ESRCH; the priority
  order (300 before 700); the exception cases that use these calls (a handler signalling a
  semaphore while its thread is blocked in `sceKernelWaitSema`, the wait resuming and returning 0).
- Pin AnyPS5-only behaviour (change if section 7 decides so): "ECANCELED result 0" (item 1);
  "cancel past max EINVAL" (item 10, kept if recommended).
- Worth adding from rank-4 facts: the attribute-before-length order (attr 0x40 with a 32-byte name
  EINVAL; attr 0x100 with it ENAMETOOLONG); semaphore attr 0x100 accepted; signal on a deleted
  semaphore ESRCH after the delete returned; EINVAL leaves `*result_pat` and `*timeout` untouched.

`system/test_kbatch3.c`, `test_umtx` (audited clean as code; links `sync_on_address.c` through
`KBATCH3`):

- Stand as requirements: differing value 0 at once; relative 20 ms timespec ETIMEDOUT after at
  least 19 ms; unnormalised timespec EINVAL; null object EFAULT for a wait; WAKE null EFAULT;
  WAKE_PRIVATE null 0; op 1 EOPNOTSUPP; 64-bit compare; a WAIT_UINT_PRIVATE waiter woken by
  WAKE_PRIVATE that then sees the store.
- Pin AnyPS5-only behaviour: "u32 microseconds 0: ETIMEDOUT at once" (item 2); "op 27 EINVAL"
  (item 3).
- Worth adding: an absolute `_umtx_time` (size 24, flag 1) in the past answers ETIMEDOUT; NWAKE_PRIVATE
  with `val` 0 and a null array answers 0.

`system/test_soa.c` covers the address waits that stay; it must still pass unchanged.

**Decided 2026-12-20 (main session, under the author's "Comece a reescrita, abordagem A"):** every
recommendation of section 7 is taken: (1) a cancelled event-flag waiter's result is the cancel's
`set` value (two emulators against one); (2) `_umtx_op` with a null size reads a timespec,
FreeBSD's rule; (3) op 27 stops the run naming the operation (no source for its answer with real
arguments; a stop, not a guessed 0); (4) WAKE above INT32_MAX wakes all; an unknown clock id with
an absolute timeout EINVAL; event-flag TH_PRIO by priority; event-flag `param` ignored; the result
left untouched on EPERM; semaphore attr 0x103 EINVAL; CancelSema above the maximum EINVAL; an
unaligned `_umtx_op` address accepted. The event-flag checks follow the measured order (the
attribute before the name length). The tests the spec names change with these.
