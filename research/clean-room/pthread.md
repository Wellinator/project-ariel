# libkernel threads: barriers, POSIX semaphores, join and cancellation (clean-room specification)

Status: written 2026-12-20, step 1 of the clean-room rewrite of parts of
`system/libs/pthread_sync.c` and `system/libs/pthread_thread.c` (`research/clean-room/README.md`;
the read-only audit of 2026-12-08, rows 22 and 23). This file is the whole input of the
implementer of step 2 for the functions in section 2. It holds facts only: the title-visible
behaviour with its sources and evidence ranks (`docs/PS5-ALIGNMENT.md`, "When the sources
disagree"), Ariel's internal contract, and the tests. Where no source gives a mechanism, it is
marked **implementer's choice**; this file does not describe how any other implementation is
built.

## 0. Rules for the implementer

- Read: this file; Ariel's own headers (`system/libs/process.h`); what is left of
  `system/libs/pthread_sync.c` and `system/libs/pthread_thread.c` after the cut of section 2;
  `system/libs/kernel_time.c` (a caller); `system/test_sync.c`, `system/test_threads.c`,
  `system/test_kbatch3.c`, `system/test_no_cancel.h`, `system/Makefile`, `system/libs/nid_table.c`;
  `research/libkernel-spec/threads_sync_objects.md` and `threads_lifecycle_tls-*.md` (the rest of
  these files' model); POSIX; FreeBSD 11's `lib/libthr` and `lib/libc/gen/sem_new.c` (BSD licence,
  rank 3 for libkernel's POSIX layer); glibc and Linux manuals.
- Do **not** read: `private/references/` (AnyPS5, Kyty, shadPS4, prosper), anything under
  `private/license-audit-20261208/` (it quotes the old code), the removed functions, their git
  history (`git log -p`, `git show`, `git blame` of those lines or of older versions of the two
  files), `research/libkernel-spec/threads-cancel.md` (its "Waking" row and "Ariel's model"
  describe the old mechanism; its facts are restated below), and the section "Ariel's model and
  its deviations" of `research/libkernel-spec/threads-hb2.md`.
- A fact cited "rank 6" comes from one emulator (AnyPS5) and is restated here as what the console
  answers, so that source is not needed. A fact cited "FreeBSD" is from FreeBSD `stable/11`
  (read 2026-12-20 on GitHub, `freebsd/freebsd-src`), the base of the console's libkernel (rank 3).
- Everything written is EN-US; every export keeps Ariel's `ARIEL_CALL` / `ARIEL_CALL_HOT` first
  line (as the kept neighbours do: `ARIEL_CALL_HOT` for barrier wait and every semaphore call,
  `ARIEL_CALL` for barrier init / destroy, join and cancel).

## 1. Before the implementer starts

The whole removal is in the two commands of section 2: functions by name, the private structs and
constants as `struct:NAME` / `define:NAME` (each with the comment block right above), and a field
block and loose statements as `lines:A-B` (line numbers of `main` at the 2026-12-20 commit, the files as they
are before the run; the tool computes every span on the original text, so ranges do not shift). If
either file has changed since that commit, the main session re-derives the `lines:` ranges first
(they are listed with what they hold in section 2) and runs the commands again on a copy.

## 2. The cut list

Run each from the repository root before reading the file:

```
python -I tools/clean_room_cut.py system/libs/pthread_sync.c struct:ariel_barrier ariel_pthread_barrier_init ariel_pthread_barrier_wait ariel_pthread_barrier_destroy define:SEM_MAGIC lines:1315-1315 struct:ariel_sem sem_fail sem_of sem_take ariel_sem_init ariel_sem_destroy ariel_sem_wait ariel_sem_trywait ariel_sem_timedwait ariel_sem_post ariel_sem_getvalue --spec research/clean-room/pthread.md
python -I tools/clean_room_cut.py system/libs/pthread_thread.c lines:37-40 lines:141-149 lines:231-231 cancel_record_init cancel_requested ariel_cancel_exit ariel_cancel_check ariel_cancel_wait_begin ariel_cancel_wait_end sleep_whole ariel_cancel_sleep lines:768-771 scePthreadJoin scePthreadCancel --spec research/clean-room/pthread.md
```

Tried on copies in a temporary folder, 2026-12-20, against the 2026-12-20 commit: both exit 0, every name
found once (pthread_sync.c 17 cuts, 249 lines; pthread_thread.c 14 cuts, 185 lines); the copies
were read around every marker: only the listed items went, the neighbouring code (the section
headers, `cond` code, `PTHREAD_CANCEL_MUTATION`, `PS5_PTHREAD_CANCELED`, the struct's `dtv` and
`next`, the rest of `thread_exit_work`, `scePthreadExit`, `scePthreadDetach`, `scePthreadSelf`)
is intact.

What the non-function items are:

- `struct:ariel_barrier`: the barrier object and the comment above it (the section's behaviour
  note). `define:SEM_MAGIC`: the semaphore section's comment block and the `SEM_MAGIC` line.
  `lines:1315-1315`: the `PS5_SEM_VALUE_MAX` line (`define:PS5_SEM_VALUE_MAX` cannot be used:
  the tool takes the line above as its "comment block" because that line ends in a trailing
  comment, so it overlaps `define:SEM_MAGIC`). `struct:ariel_sem`: the semaphore object.
- `lines:37-40`: the "Cancellation" bullet of the file's header comment (it names the old cancel
  fields; the implementer writes a new bullet, what a title sees). `lines:141-149`: the
  cancel-record comment and fields of `struct ps5_thread` (from the comment to the field before
  `next`). `lines:231-231`: the `SLEEP_WAKEABLE_NS` line (`define:SLEEP_WAKEABLE_NS` would also
  take the `PS5_PTHREAD_CANCELED` line above it, for the same trailing-comment reason: seen on a
  copy, 2 lines removed instead of 1). `lines:768-771`: the comment and the three statements at
  the start of `thread_exit_work` that mark the thread as exiting (section 5, "the exiting mark").
- Tool note for the main session: `define:` and `struct:` treat a previous line ending in a
  trailing `/* ... */` as a comment block above and take that line too; worth a fix in
  `tools/clean_room_cut.py` (take a comment only when the line starts with `/*`, `*` or `//`).

Why these functions:

- Barriers (audit H): the three exports.
- Semaphores (audit L-M): **cut, all of them** with their three private helpers. Why, although the
  rating is low: the `sem_t` content is the emulator's private format, the order of steps of
  several calls is its order, and the wait is built on the cancellation interface that is itself
  rewritten here, so the code would change anyway; about 170 lines, cheap to rewrite from
  FreeBSD's semantics, which cover every behaviour the tests check but four (section 4, decision 4).
- Cancellation (audit H and M): the scePthreadCancel export, the whole cancel record group
  (`cancel_record_init`, `cancel_requested`, the five `ariel_cancel_*` functions of `process.h`)
  and `sleep_whole`, used only by `ariel_cancel_sleep`.
- Join (audit M-L): `scePthreadJoin`. `ariel_pthread_join` (the POSIX name, `& 0xFFFF`) stays.
- Constants `ADAPTIVE_SPINS` and `KEYS_MAX` belong to kept code (mutex lock, keys) and are not
  cut; section 4 re-sources them.

## 3. The functions: what a title observes

Conventions (kept code, `threads_sync_objects.md` "Error convention"): FreeBSD errno numbers
(EINVAL 22, EBUSY 16, ENOMEM 12, ESRCH 3, EDEADLK 11, EAGAIN 35, ETIMEDOUT 60, EOVERFLOW 84,
EOPNOTSUPP = ENOTSUP 45); an `sce*` call returns 0 or `0x80020000 | errno` (the file's `sce()`),
a POSIX `pthread_*` call the bare errno, neither sets errno; the `sem_*` calls follow POSIX: 0, or
-1 with the title's errno (`ariel_thread()->errno_bsd`, `process.h`), errno untouched on success.

### 3.1 pthread_barrier_init / wait / destroy

Role: libkernel's POSIX barriers (lot "batch 3", `research/libkernel-spec/batch3.md`). NIDs
(`nid_table.c`, libkernel): `ZsXLFtd2jqQ` init, `CawZgCYqXWk` wait, `+Pqub9HZCPo` destroy. No `sce`
form. Called only by titles (and `test_kbatch3`).

Signatures (names fixed; the pointee type is the implementer's):
`int ariel_pthread_barrier_init(<T> **slot, const void *attr, unsigned count)`,
`int ariel_pthread_barrier_wait(<T> **slot)`, `int ariel_pthread_barrier_destroy(<T> **slot)`.

- **Layout (ABI).** `pthread_barrier_t` is one pointer, 8 bytes, in the title's memory (FreeBSD
  `sys/sys/_pthreadtypes.h`: `typedef struct pthread_barrier *pthread_barrier_t`). Init stores a
  handle there; destroy writes NULL.
- **init.** A null slot, a count of 0 or a count above `INT_MAX`: EINVAL (FreeBSD
  `thr_barrier.c` `_pthread_barrier_init`); out of memory: ENOMEM (same). The attribute is not
  read: one process, every barrier process-private (FreeBSD supports process-shared barriers;
  Ariel runs one process; Ariel's model, `batch3.md`). Init on a slot that already holds a
  barrier: not checked in FreeBSD (it overwrites); implementer's choice.
- **wait.** A null slot or a slot holding NULL (never initialised, or destroyed): EINVAL (FreeBSD
  `_pthread_barrier_wait`). The call blocks until `count` threads have called wait on the barrier
  since the last release; then all of them return: exactly one gets `-1`
  (`PTHREAD_BARRIER_SERIAL_THREAD`, FreeBSD `include/pthread.h`), the others 0 (FreeBSD; POSIX).
  Which thread is the serial one: FreeBSD's is the one whose arrival completes the count; POSIX
  leaves it unspecified; the test needs only "one per round".
  **Reuse:** the barrier is ready for the next round as soon as a round is released; a thread that
  arrives for the next round while threads released from the previous one have not yet returned
  counts toward the next round and is not released by the old one (FreeBSD's cycle counter;
  POSIX "the barrier is reset to the state it had as a result of the most recent init").
  **Not a cancellation point** (POSIX's list does not have it; FreeBSD's wait does not enter one):
  it never consults the cancellation interface.
- **destroy.** A null slot or a slot holding NULL: EINVAL. While at least one thread has arrived in
  the current round and not been released: EBUSY, the barrier unchanged. Threads already released
  but still inside wait: destroy waits for them to leave, then frees the object and writes NULL to
  the slot, 0 (FreeBSD `_pthread_barrier_destroy`: EBUSY on waiters, waits on the released ones'
  reference count). A second destroy racing the first: EBUSY in FreeBSD; implementer's choice
  (recommend FreeBSD's).

### 3.2 POSIX semaphores (unnamed)

Role: lot hb2 (`threads-hb2.md`, the N64 recompilation app Hc stopped at `sem_init`); also used by
the cancellation tests. NIDs, libkernel: `pDuPEf3m4fI` sem_init, `cDW233RAwWo` sem_destroy,
`YCV5dGGBcCo` sem_wait, `WBWzsRifCEA` sem_trywait, `w5IHyvahg-o` sem_timedwait, `IKP8typ0QUk`
sem_post, `Bq+LRV-N6Hk` sem_getvalue; libScePosix binds the same functions for init, destroy, post,
timedwait, wait. Named semaphores (`sem_open` and the rest) are not in scope.

Signatures: `int ariel_sem_init(void *sem, int pshared, unsigned value)`,
`int ariel_sem_destroy(void *sem)`, `int ariel_sem_wait(void *sem)`,
`int ariel_sem_trywait(void *sem)`,
`int ariel_sem_timedwait(void *sem, const struct ps5_timespec *abstime)` (the file's own
`struct ps5_timespec { int64_t tv_sec, tv_nsec; }`), `int ariel_sem_post(void *sem)`,
`int ariel_sem_getvalue(void *sem, int *value)`.

- **The title's sem_t (ABI, open).** Its size on the PS5 has no source of rank 1-4. FreeBSD 11's
  is 16 bytes (`include/semaphore.h` `struct _sem`: `_magic` u32, `struct _usem2 _kern` {u32
  count, u32 flags}, `_padding` u32; the comment "Preserve structure size"); the emulator writes
  only the first 8 bytes (rank 6). Requirement (section 4, decision 3): Ariel writes only bytes
  0..7 of the title's `sem_t` and never reads or writes bytes 8 and above. What those 8 bytes hold
  is the **implementer's choice**, with two constraints: a slot whose 8 bytes are all zero is
  never a valid semaphore, and after destroy bytes 0..7 are zero (rank 6; FreeBSD zeroes the magic
  word, bytes 0..3, which is also covered).
- **Validity.** Every call except init first checks the semaphore; one never initialised (zero
  slot) or destroyed: -1 / EINVAL (FreeBSD `sem_check_validity`). A non-zero garbage slot: no
  source requires detection; implementer's choice (must not crash on a zero slot).
- **sem_init.** A null `sem` (rank 6; FreeBSD would fault) or `value` above `0x7fffffff`
  (`SEM_VALUE_MAX` = `INT_MAX`, FreeBSD `semaphore.h`; FreeBSD `_sem_init`): -1 / EINVAL, the
  slot untouched. `pshared` is accepted and ignored (one process). Out of memory, if the
  implementation allocates: -1 / ENOMEM (Ariel's own). Otherwise the count is `value`, 0.
- **sem_destroy.** Invalid: -1 / EINVAL; otherwise the semaphore becomes invalid (later calls
  EINVAL), bytes 0..7 zero, 0. With threads still blocked in it the result is undefined in POSIX;
  Ariel's own answer (`threads-hb2.md`, kept): 0, the blocked threads stay blocked and never touch
  freed memory, and a `[warn] sem_destroy <sem>: <n> thread(s) still waiting; ...` line is printed
  (wording implementer's choice).
- **sem_wait.** Invalid: -1 / EINVAL, without acting on a pending cancel. Then a cancellation
  point (below). Then it takes one count if there is one, otherwise blocks until it can take one;
  0. It returns only with a count taken (no spurious return). Signals do not end it (Ariel's
  choice; FreeBSD can return EINTR; no title has needed it).
- **sem_trywait.** Invalid: EINVAL. A count of 0: -1 / EAGAIN 35 (FreeBSD `_sem_trywait`), never
  Linux's 11. Otherwise takes one, 0. Not a cancellation point (FreeBSD; POSIX).
- **sem_timedwait.** Invalid: EINVAL. Then a cancellation point. Then, in this order (FreeBSD
  `_sem_clockwait_np`): a count already there is taken and 0 is returned **before the time is
  looked at** (an invalid time with a count available succeeds); otherwise a `tv_nsec` outside
  0..999999999: -1 / EINVAL; otherwise it blocks until a count can be taken (0) or the absolute
  deadline on the realtime clock passes (-1 / ETIMEDOUT 60, never Linux's 110). A deadline already
  past ends at once with ETIMEDOUT. The clock: realtime (FreeBSD `_sem_timedwait` passes
  `CLOCK_REALTIME`, `TIMER_ABSTIME`; the guest's clock 0 is the host's `CLOCK_REALTIME`,
  `kernel_time.c` `read_clock`). A null `abstime`: waits with no deadline (rank 6; FreeBSD not
  checked).
- **sem_post.** Invalid: EINVAL. At a count of `0x7fffffff`: -1 / EOVERFLOW 84, count unchanged
  (FreeBSD `_sem_post`). Otherwise the count goes up by one and, if threads are blocked, at least
  one of them is woken and takes it; 0. Which waiter: implementer's choice (no source).
- **sem_getvalue.** Invalid or a null `value`: -1 / EINVAL (the null output is rank 6; FreeBSD
  does not check it). Otherwise `*value` = the count, never negative (blocked threads are not
  counted, FreeBSD `USEM_COUNT`), 0.
- **Cancellation in sem_wait / sem_timedwait** (FreeBSD: `_pthread_testcancel()` after the validity
  check, and the blocking wait inside a cancellation point; rank 6 agrees): a pending cancel is acted
  on before the count is looked at; a thread blocked in the wait that is cancelled ends with
  `PTHREAD_CANCELED` and **takes no count**; a post that happens around the same time is not lost
  (the count stays for the next taker, or wakes another waiter). Test: `test_threads`
  "the count is still there (trywait 0)".

### 3.3 scePthreadJoin (and pthread_join)

Role: libkernel's join; also called by Ariel's own libraries that start title-kind threads
(`avplayer.c`). NIDs: libkernel `onNY9Byn-W8` scePthreadJoin; `h9CcP3J0oVM` pthread_join in
libkernel and libScePosix, bound to the kept `ariel_pthread_join` (bare errno).

Signature: `int scePthreadJoin(struct ps5_thread *t, void **value)`.

Results, checked in this order (FreeBSD `thr_join.c` `join_common`; the console's codes, rank 6,
agree):
1. `t` null: EINVAL.
2. `t` not a handle Ariel made (`thread_known`): ESRCH. (FreeBSD checks "self" before "not
   found"; the order is invisible, since the caller's own handle is always known.)
3. `t` is the caller: EDEADLK.
4. `t` detached: EINVAL. `t` already joined: ESRCH (FreeBSD: the joined thread is reclaimed, so
   the lookup fails; Ariel keeps joined threads registered so this is an answer, not freed memory,
   `threads_lifecycle_tls-model.md`). Another thread is currently joining `t`: EOPNOTSUPP 45
   (FreeBSD: `ENOTSUP`, "Multiple joiners are not supported"; 45 on FreeBSD).
5. Otherwise the call is a cancellation point (FreeBSD: `_thr_cancel_enter` after the checks, and
   tested again while waiting): a pending cancel on the caller is acted on before waiting, and a
   cancel arriving while it waits ends the wait promptly; in both cases the caller ends with
   `PTHREAD_CANCELED` and `t` is left joinable by anyone, including the "being joined" mark
   cleared (FreeBSD's `backout_join` cleanup). Test: "the target joins again (mark cleared)".
6. It waits until `t` has finished **and its return value is published** (the kept
   `thread_publish`, which runs only after the thread has left a title-supplied stack: a joiner may
   free that stack as soon as join returns). Then `t` is marked joined (every later join, detach,
   cancel, setprio, AttrGet on it answers ESRCH, tests in `test_threads`), its host thread is
   reaped (not for the main thread's object, which has no joinable host thread), and, if `value`
   is not null, `*value` = `t`'s value: its entry's return, the argument of `scePthreadExit`, or
   `(void *)1` when it ended by cancellation. 0. On any error `*value` is untouched.

**Deliberate change (record it in the step's commit):** the old code acted on a pending cancel
before answering EOPNOTSUPP (a second joiner). FreeBSD answers every error of step 4 before the
cancellation point, so a join that fails is never a cancellation point. Rank 3 decides; no test
covers it today (add one, section 6).

Detach (kept) depends on the "being joined" state: detaching a thread another thread is joining
answers EINVAL (FreeBSD `thr_detach.c`: detached flag or a joiner present).

### 3.4 scePthreadCancel

Role: title D calls it from a destructor on a thread it already joined (`c1`, 2026-11-25:
ESRCH, ignored, the title goes on). NID: libkernel `qBDmpCyGssE`. No POSIX name is bound.

Signature: `int scePthreadCancel(struct ps5_thread *t)`.

- **Results** (FreeBSD `thr_cancel.c` `_pthread_cancel` through `_thr_find_thread` with dead
  threads included; rank 6 agrees): `t` null: EINVAL. Not a handle Ariel made: ESRCH. Already
  joined, or detached and finished: ESRCH (FreeBSD has reclaimed both). Otherwise 0: a running
  thread, a thread that has finished but is not joined (no effect: its join value stays its own),
  and the caller itself (acted on at its own next cancellation point; the call returns 0 and the
  caller runs on). A second cancel of the same thread: 0, nothing more.
- **What the target observes.** The cancel is pending from the moment the call is made. The target
  acts on it at its next cancellation point (3.5) by ending exactly as
  `scePthreadExit(PTHREAD_CANCELED)` with `PTHREAD_CANCELED` = `(void *)1` (FreeBSD
  `include/pthread.h`): the exit work (thread_local destructors, key destructors, each exactly
  once, `test_threads` "key destructors once each") runs, its join value is 1. No cleanup handler
  can be pushed (those NIDs are not bound) and the cancel state is always enabled (no title imports
  `scePthreadSetcancelstate`); the recorded cancel type changes nothing (`threads-hb2.md`;
  FreeBSD would interrupt an asynchronous-type thread with a signal; no title sets the type to 2).
  Code with no cancellation point runs on (`test_threads` "a spinning thread ... still running
  100 ms later").
- **Waking.** A target already blocked at a cancellation point that can be woken (a cond wait, a
  join, `sem_wait` / `sem_timedwait`, `sleep` / `usleep` / `nanosleep`) leaves it promptly, well
  within the tests' bound (2,000 ms; FreeBSD sends `SIGCANCEL`, which interrupts the wait). A cancel
  made at any moment while the target is entering such a wait must not be lost.
- **Returning.** FreeBSD returns as soon as the target is marked and signalled; it never waits for
  the target to end. Required: scePthreadCancel returns even when the caller holds a mutex the
  target needs once it leaves its wait (`test_threads`, the cond test: the canceller holds the
  title's mutex while it cancels), and returns even when the target is in its exit work, blocked
  in a wait made there. Whether it waits for anything at all: implementer's choice within these.
- **Once exiting, never again.** From the moment a thread begins its exit work (its entry returned,
  `scePthreadExit`, or it is acting on a cancel), no cancel acts on it any more, including at
  cancellation points inside its destructors (FreeBSD `_pthread_exit_mask` sets `no_cancel` first;
  rank 6 agrees: "exiting first, so a cancel never acts twice").
- **Log (Ariel's own, `threads-cancel.md` "The log", read by board runs):** on a 0 answer one line
  `[thread] cancel <handle> "<name>": pending (running | finished, no effect)`; when a target acts
  on it, `[thread] <handle> "<name>" ends by cancellation in <point>`. EINVAL / ESRCH print only
  the `[call]` line.

### 3.5 The cancellation points (Ariel's internal interface, section 5)

| Point | Behaviour | Source |
|---|---|---|
| `scePthreadCondWait` / `Timedwait` and the POSIX forms (`cond_wait`) | woken; ends holding the title's mutex. A thread already given a wakeup (Signal, Broadcast, Signalto) returns 0 and the cancel stays pending; a cancelled one had none to pass on | POSIX (mutex re-acquired before cleanup); FreeBSD `thr_cond.c:182-188` (`title-i-libkernel.md` D1, 2026-12-23) |
| `scePthreadJoin`, `pthread_join` | before the wait and woken in it | FreeBSD `thr_join.c` |
| `sem_wait`, `sem_timedwait` | before (after validity) and woken in the wait | FreeBSD `sem_new.c` |
| `sleep`, `usleep`, `nanosleep`, `_nanosleep` (kernel_time.c, through `ariel_cancel_sleep`) | checked before, woken during, checked after | FreeBSD `thr_syscalls.c` `__thr_nanosleep` (`_thr_cancel_enter` / `_thr_cancel_leave(.., 1)`) |
| `sceKernelUsleep`, `sceKernelNanosleep`, `sceKernelSleep` (kernel_time.c, through `ariel_cancel_check`) | checked before and after only, never woken | rank 6 only (outside this step) |
| Not points: mutex lock, barrier wait, `sem_trywait`, `sem_post`, event flags, equeue waits, sockets | | POSIX lists; rank 6 for the sce ones |

## 4. Constants

| Constant | Value | Source |
|---|---|---|
| `PTHREAD_CANCELED` (`PS5_PTHREAD_CANCELED`, kept) | `(void *)1` | FreeBSD `include/pthread.h`; re-cite the kept comment to it |
| `PTHREAD_BARRIER_SERIAL_THREAD` | -1 | FreeBSD `include/pthread.h` |
| Barrier count limit | 1..`INT_MAX` | FreeBSD `thr_barrier.c` |
| `SEM_VALUE_MAX` | `0x7fffffff` | FreeBSD `include/semaphore.h` (`__INT_MAX`) |
| `pthread_barrier_t` size | 8 (a pointer) | FreeBSD `sys/sys/_pthreadtypes.h` |
| `ENOTSUP` = `EOPNOTSUPP` | 45 | FreeBSD `sys/sys/errno.h` |
| `ADAPTIVE_SPINS` (kept, `mutex_lock`) | 2000 | FreeBSD `lib/libthr/thread/thr_mutex.c` `MUTEX_ADAPTIVE_SPINS` 2000 ("how many times to spin doing trylock2 before entering the kernel to block"): a FreeBSD fact, not only the emulator's; re-cite the comment, value unchanged |

### To decide: decided by the main session, 2026-12-20

1. **The wakeable-sleep threshold, 1 ms (`SLEEP_WAKEABLE_NS`): dropped, FreeBSD's rule.** The 1 ms
   was the emulator's own tuning (sleeps of at most 1 ms only checked before and after). FreeBSD
   (rank 3, `thr_syscalls.c` `__thr_nanosleep` inside `_thr_cancel_enter` / `_thr_cancel_leave`)
   wakes a cancelled `nanosleep` of any length, so `ariel_cancel_sleep` is woken by a cancel
   whatever the length. No test depends on the old threshold (`t_cspin`'s `usleep(500)` passes
   either way: the check before the sleep acts).
2. **`KEYS_MAX`: 256 (FreeBSD `PTHREAD_KEYS_MAX`, `include/pthread.h`, rank 3), replacing the
   emulator's 512 (rank 6).** Searched 2026-12-20: Ariel prints `[tsd] key <n> created (highest so
   far <h>)` on every successful `scePthreadKeyCreate`; in the 196 run logs under `captures/`
   that carry the line (2026-11-07 to 2026-11-22: titles A, C and H through `ariel-run`, and the
   launcher's title runs), the highest key ever reached is **33**. No run log of titles D, E, F or
   G with the line was found locally (`private/logs` has none; the track worktrees' `captures/`
   none), so those titles are not covered by this check: a run of each after the change shows its
   highest key in the same line, and a title that would need more than 256 now gets EAGAIN
   (visible in the run). `PTHREAD_DESTRUCTOR_ITERATIONS` 4 matches the kept `KEY_DTOR_PASSES`;
   numbering from 1 is FreeBSD's too. This is a one-constant change in kept code
   (`key_create`'s cap), listed in the step's commit, with `threads_sync_objects.md` open
   question 2 closed.
3. **`sem_t`: only bytes 0..7 written, their content the implementer's choice.** Rank 6 says 8
   bytes, FreeBSD 11 says 16; writing 8 is safe under both (the test's sentinel pins it). Revisit
   if a rank-2 source appears (a title's own `sem_t` allocation or a system module's use).
4. **The four rank-6 answers are kept:** `sem_getvalue` with a null output EINVAL, `sem_init` with a
   null `sem_t` EINVAL, `sem_timedwait` with a null time waits with no deadline, bytes 0..7 zero
   after destroy (FreeBSD faults or does not say; harmless, tested).
5. **Join error order: FreeBSD's** (3.3): every error (detached EINVAL, joined ESRCH, another
   joiner EOPNOTSUPP) is answered before the cancellation point. **Change for the commit:** a
   second joiner with a cancel pending now gets EOPNOTSUPP and runs on; before, it was ended by
   the cancel.
6. **Tests:** the `test_kbatch3` barrier checks get a control (section 6); `test_sync`'s "slot
   holds a pointer" is renamed and rewritten to the requirement (bytes 0..7 set by init,
   non-zero), since the content is the implementer's choice.
7. **sem_destroy with waiters** (Ariel's own, kept): see 3.2.

## 5. Internal contract

Symbols other files use (keep names and signatures; `process.h` declares them and its comment is
the contract):

| Symbol | Used by | Contract |
|---|---|---|
| `bool ariel_cancel_wait_begin(struct ariel_wait *w)` (a `pthread_cond_t *` until 2026-12-23) | `pthread_sync.c` `cond_wait` (kept), the new semaphore wait, the new join | Called by a thread about to sleep on its wait's record `w` (`process.h`, "Waits"), with the wait's own mutex held and the raise deferred. `true`: a cancel is already pending, act on it (nothing is waited); `false`: the thread may wait, and a cancel arriving from now on must wake that wait |
| `bool ariel_cancel_wait_end(struct ariel_wait *w)` | the same | Called right after the wait returns (mutex held again). `true`: act on a cancel now. Ends the registration made by begin |
| `void ariel_cancel_check(const char *point)` | `kernel_time.c` (sce sleeps, nanosleep 0), the semaphore waits, join | Acts on a pending cancel (does not return then); otherwise returns |
| `noreturn void ariel_cancel_exit(const char *point)` | `cond_wait` (kept) and the new waits | Prints the "ends by cancellation in <point>" line and ends the thread as `scePthreadExit((void *)1)`; the caller releases its own locks first, except the title's mutex in a cond wait |
| `void ariel_cancel_sleep(uint64_t ns, const char *point)` | `kernel_time.c` (`usleep`, `sleep`, `nanosleep`) | Sleeps `ns` nanoseconds of monotonic time, the whole time unless cancelled (signals do not shorten it); a cancellation point before, during and after |
| `static void cancel_record_init(struct ps5_thread *t)` (`pthread_thread.c`) | `scePthreadCreate`, `ariel_threads_init_main` (kept) | Sets up a new thread object's cancellation state; called before the thread can be named by a handle. Name and signature kept, or change the two call sites |
| the "exiting" mark | `thread_exit_work` (kept; its old lines removed in section 1) | The implementer puts back a call or statement there, first thing in the exit work, after which no cancel acts on the thread |

- On a thread Ariel did not start (`ariel_thread()->self` null): every call above is a no-op
  (begin / end answer `false`, check returns, sleep sleeps), as `process.h` says;
  `test_no_cancel.h` is the stand-in for tests that do not link `pthread_thread.c` and must still
  compile against the same five declarations.
- The test switch `PTHREAD_CANCEL_MUTATION` (kept `#ifndef` in `pthread_thread.c`, built by the
  Makefile as `test_threads_m1` / `_m2`, both required to fail `test_threads cancel`): 1 = a
  pending cancel is never acted on; 2 = scePthreadCancel marks the target but never wakes it. The
  new code honours both.
- Locking: callers of begin / end hold the mutex of the condition they wait on (a title's cond's
  inner lock, the thread object's `lk` for join, the semaphore's own lock). Whatever lock the
  cancellation state uses must never be held while taking another lock that a waiter may hold
  (it is a leaf), and scePthreadCancel must not need any lock a blocked target holds. Waking must
  stay safe when the waiter leaves its wait and the object it waited on is then destroyed
  (a semaphore destroyed, a cond freed, a joined thread's object): implementer's choice how.
- Kept state join relies on (Ariel's own, in `struct ps5_thread`): `lk`, `joiner` (the
  joining thread's wait, woken by `thread_publish` when `state` becomes `T_FINISHED`), `detached`, `joining`, `joined`, `retval`,
  `host`, `is_main`; helpers `thread_known`, `self_obj`, `sce`, the `BSD_*` numbers, and
  `scePthreadExit`. `scePthreadDetach` reads `joining`; `thread_live`, `scePthreadSetprio` and
  others read `joined`.
- Globals: none new are required. The semaphore and barrier objects are private to
  `pthread_sync.c`.

## 6. Tests

Stand as requirements (each backed by FreeBSD or POSIX unless marked):

- `test_kbatch3` barriers: count 0 EINVAL; init; two rounds of three threads, one serial thread
  each; destroy 0; slot cleared; wait on a destroyed slot EINVAL. **No control today** (rule 5):
  the step adds one, e.g. a compile-time mutation (two serial threads, or a round released one
  thread early) that `make check` requires to fail; and a check of destroy's EBUSY while a thread
  is waiting.
- `test_sync` semaphores: init above `0x7fffffff` EINVAL, slot untouched; wait before init EINVAL;
  getvalue 2, trywait, wait, getvalue 0; trywait at 0 EAGAIN 35; timedwait 50 ms ETIMEDOUT 60
  after about 50 ms; past deadline ETIMEDOUT; `tv_nsec` 1e9 at 0 EINVAL; "timedwait bad time with a
  count: taken first"; a wait woken by a post; a timed wait woken before its deadline; post to a
  waiter; destroy, destroy again EINVAL, post after destroy -1; post at the maximum EOVERFLOW 84,
  value kept; control 2 (glibc's EAGAIN 11).
- `test_threads` join: null EINVAL, unknown ESRCH, self EDEADLK, join again ESRCH (also the POSIX
  form's bare 3), detach joined ESRCH, "second concurrent join EOPNOTSUPP", "detach while joined by
  another EINVAL", "join detached EINVAL", the join values of returned / exited threads, the title
  stack's join (controls 3).
- `test_threads cancel` (all of `cancel_tests`) with the controls `test_threads_m1` / `_m2`:
  cancel NULL EINVAL, unknown ESRCH, finished-not-joined 0 with its own value 7, joined ESRCH,
  detached-and-finished ESRCH; the cond waiter (ends holding the mutex, the other waiter
  unaffected); the joiner (mark cleared, target joinable again, within the bound); sem_wait (count
  kept); usleep and nanosleep woken; the spinner; the self-cancel; destructors once each.

Pin emulator-only (rank 6) behaviour; keep them, marked as such in their comments when the step
touches them:

- `test_sync`: "sem_init null: -1", "getvalue null out: -1", "bytes 8.. untouched" (the 8-byte
  `sem_t`, section 4 decision 3), "the first 8 bytes are 0" after destroy. "slot holds a pointer"
  pins the old private content: rename it to what the spec requires ("bytes 0..7 set by init",
  non-zero), since the content is the implementer's choice.
- `test_threads cancel`: "cancel in sceKernelUsleep ... not woken" and "nothing past
  sceKernelNanosleep(0) ran" (the sce sleeps, `kernel_time.c`, outside this step).

To add with the rewrite: a second joiner that has a cancel pending gets EOPNOTSUPP and keeps
running (section 3.3, the FreeBSD order); a cancel of a thread blocked in a wait inside its own
exit work (a key destructor waiting on a cond) returns and does not end the destructor early.

After the rewrite the main session updates `research/libkernel-spec/threads-cancel.md` ("Ariel's
model") and `threads-hb2.md` (the semaphore object), which describe the old design.

**Evidence added by the review (2026-12-20):** title F's run log (`private/logs/board-titleF-20261202-first.log`) has a highest pthread key of 14 and 4 `sem_init` with no `sem_destroy`; with the 196 earlier logs (highest key 33) no title seen comes near KEYS_MAX 256. Key 257 answers EAGAIN through the kept `key_create` path (FreeBSD `PTHREAD_KEYS_MAX`). The exit-work case of the cancel log reads "exiting, no effect".
