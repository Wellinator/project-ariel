# Title I, libkernel: three missing functions, clean-room specification

Status: written 2026-12-23 (role 1 of `research/clean-room/README.md`). The main
session took the three recommendations of section 6 (D1, D2, D3) on 2026-12-23. Implemented: sections 1, 3 and 2;
beyond section 2, a thread that exits inside a wait (from a title's handler) takes itself off the cond.

| Function | NID | Library | Work |
|---|---|---|---|
| `scePthreadAttrSetstack` | `Bvn74vj6oLo` | libkernel | a table row and a name; the C function exists |
| `scePthreadCondSignalto` | `o69RpYO-Mu0` | libkernel | new, and a change to how a condition variable wakes its waiters |
| `sceKernelAprGetFileStat` | `ApkYaHb8Sek` | libkernel | new, small |

Each NID is the hash of its name (recomputed for this file; `scePthreadAttrInit` as the control).

## 0. Rules for the implementer

- Read this file, Ariel's files it names, and public documents (FreeBSD release/11.0.0, POSIX,
  glibc, the Linux manual pages).
- Do **not** read `private/references/`, nor follow the line numbers into other projects that
  this file or older Ariel comments cite: they are evidence for the reviewer.
- There is no cut list: nothing is removed first. Where this file says **implementer's choice**,
  choose your own structure and your own names.
- **Named stop** means: stop the run with a message naming the case (`ariel_stop`), never a
  success.

Evidence ranks are those of `docs/PS5-ALIGNMENT.md` ("When the sources disagree"): 2 the title's
own code, 3 FreeBSD, 4 a third party's measurement, 5 two emulators agreeing, 6 one emulator.
Nothing here was measured by us.

Source names:

- **T**: title I's executable, read in disassembly (offsets into its first segment).
- **F**: FreeBSD release/11.0.0; `thr_*.c` are in `lib/libthr/thread/`.
- **A**: AnyPS5 1891347; its library files under `core/libs/prx/libkernel/`, its tests under
  `core/libs/tests/`, its notes in `docs/dev/debt/libkernel.md` ("A notes").
- **S**: shadPS4 8317cf4, `src/core/libraries/kernel/threads/` (a PS4 emulator).
- **K**: Kyty 4733b7e, `source/emulator/src/Kernel/Pthread.cpp` (a PS4 emulator).

Whether A and S are independent of each other is not known, so rank 5 below is "at best 5".

## 1. scePthreadAttrSetstack

### 1.1 Interface

`int scePthreadAttrSetstack(ScePthreadAttr *attr, void *addr, size_t size)`

`addr` is the lowest byte of the stack, `size` its length in bytes.

| Case | Result | Source |
|---|---|---|
| success | 0 | F `thr_attr.c:521-527` (3) |
| `attr` NULL, or the handle in it NULL | `0x80020016` (EINVAL 22) | F `thr_attr.c:518-520` (3); measured for the attribute setters as a group, A notes :113 (4) |
| `addr` NULL | `0x80020016` | F `thr_attr.c:518-520` (3) |
| `size` below the minimum | `0x80020016` | F `thr_attr.c:519-520` (3) |

- **Return form.** The `sce` name returns 0 or `0x80020000 | errno`, as the other
  `scePthreadAttr*` calls do; the POSIX name returns the bare errno. S registers this NID as the
  POSIX function with that conversion (`pthread_attr.cpp:412`), A returns the same form
  (`Pthread/src/Attr.cpp:238-245`): at best rank 5. The title's errno is not written.
- **Order.** Every error is EINVAL, so the order of the checks cannot be observed.
- **The minimum is 16384.** FreeBSD's own constant on amd64 is 2048 (`include/pthread.h:54`,
  `sys/x86/include/_limits.h:99`). A PS5 (firmware 13.60) refused a size below 16384 in
  `scePthreadAttrSetstacksize` (A notes :113, rank 4); FreeBSD uses one constant for both calls
  (`thr_attr.c:519`, `:556`), and A and S use 16384 for both. K refuses only 0
  (`Pthread.cpp:1281`). For Setstack itself the value is an inference from Setstacksize.
- **No other check.** No alignment, no overflow and no "is it mapped" check exists in F. An
  unmapped buffer is found only when the thread runs.
- **On an error nothing is recorded**: the address and size set before stay.

### 1.2 Side effects

- The attribute holds the address and the size; `scePthreadAttrGetstack`, `Getstackaddr` and
  `Getstacksize` read them back unrounded (F `thr_attr.c:523-524`).
- The attribute's guard size is **not** changed by the call. A thread created from the attribute
  gets guard size 0 and its stack is marked as the user's (F `thr_create.c`, `create_stack`,
  :241-244), so no guard page is made, nothing in the buffer is protected, and the library never
  unmaps or reuses it (F `thr_stack.c:299`).
- A later `scePthreadAttrSetstacksize` changes only the size and keeps the address
  (F `thr_attr.c:551-564`).
- The buffer belongs to the title. It may free it once a join has returned.

### 1.3 What title I does (T, rank 2)

One function, from `0x1b3d590`, makes a service thread. In order:

1. `scePthreadAttrInit`; `scePthreadAttrSetdetachstate(&attr, 0)`;
   `scePthreadAttrSetschedpolicy(&attr, 1)`; `scePthreadAttrSetaffinity(&attr, mask)`, the mask
   checked to be below `0x2000`.
2. `sceKernelMapNamedFlexibleMemory(&base, size + 0x4000, 2, 0, name)`.
3. `sceKernelMprotect(base, 0x4000, 0)` and `sceKernelSetVirtualRangeName(base, 0x4000, ...)`:
   the title's own guard page, the lowest 16 KiB.
4. **`scePthreadAttrSetstack(&attr, base + 0x4000, size)`** at `0x1b3d697`; `size` is a signed
   32-bit field, sign extended. Its value is a parameter of the function and was not traced.
5. For a priority other than 700: `scePthreadAttrSetinheritsched(&attr, 0)` and
   `scePthreadAttrSetschedparam`. Then `scePthreadCreate` and `scePthreadAttrDestroy`.

- It does **not** call `scePthreadAttrSetguardsize` before or after the Setstack in this function.
- It tests the result for non-zero and goes to an error path that reports a source line. It does
  not compare specific codes, so only 0 against non-zero matters here.
- The whole executable has one call of this function.

### 1.4 Ariel's contract

- `scePthreadAttrSetstack` exists at `system/libs/pthread_thread.c:785` and already answers
  sections 1.1 and 1.2: 0 or `0x80020016`, the minimum `STACK_MIN` 16384. A handle Ariel did not
  make is EINVAL (Ariel's own validation, `attr_of`). `ariel_pthread_attr_setstack` (:1528) calls
  it and keeps the bare errno. Neither changes.
- `scePthreadCreate` (:950-954) honours it: `stack_given`, the thread's guard size 0. The model
  is `docs/DECISIONS.md` 2026-11-18, `research/libkernel-spec/threads-hb2.md`.
- `system/libs/nid_table.c`: one row, library `libkernel`, beside the other `scePthreadAttr*`
  rows (:918-927), pointing at `scePthreadAttrSetstack`, and its declaration beside the others
  (:191-194). `system/libs/nid_names.tsv`: one line, NID, library, name, tab separated.
- The function's comment should also cite F `thr_attr.c:509-528`.

### 1.5 Tests

In `system/test_threads.c`. The POSIX form is covered at :984-992 and the thread on a title
stack at :994-1040. Add:

1. **The `sce` name's results**: NULL attribute pointer, NULL handle, NULL address, size 16383:
   `0x80020016`; size 16384: 0, address and size read back by `scePthreadAttrGetstack`; after a
   refused call the earlier values still read back. *Defect the control must catch*: the bare 22
   returned by the `sce` name.
2. **The title's own guard page**, the shape of section 1.3: a mapping of 16 KiB + size with the
   lowest 16 KiB `PROT_NONE`, Setstack on the rest, a thread that writes near both ends of its
   stack and is joined. The guard is still `PROT_NONE` in `/proc/self/maps` afterwards, and the
   guard size `scePthreadAttrGet` reports for the running thread is 0, while the
   attribute's own is not (0x1000, the default). *Defect*: the attribute's guard size kept for a
   thread on a title stack.
3. **The row**: `system/check_nids.py` (in `make check`) checks that the NID is the name's hash
   and that the C function has the row's name. *Defect*: the row pointing at the POSIX form; see
   it fail once on a copy.

## 2. scePthreadCondSignalto

### 2.1 Interface

`int scePthreadCondSignalto(ScePthreadCond *cond, ScePthread thread)`

Wakes `thread`, and only it, if it waits on `cond`. FreeBSD 11.0.0 has no such function; its
condition variable and sleep queue are cited for what a wake means.

| # | Case | errno | Returned | Source |
|---|---|---|---|---|
| 1 | `cond` NULL | EINVAL 22 | `0x80020016` | K `:1821-1824` (6); console **unknown** (F would fault). Ariel's other cond calls answer it |
| 2 | `cond` destroyed (slot value 1) | EINVAL 22 | `0x80020016` | F `thr_cond.c:132` on, the check every cond call makes (3); A test `GuestCondTimedwait.cpp:207` |
| 3 | `thread` NULL | EINVAL 22 | `0x80020016` | measured, PS5 13.60, A notes :378 (4) |
| 4 | `thread` is not a thread | ESRCH 3 | `0x80020003` | measured with the handle `0x12345`, same note (4) |
| 5 | `thread` has finished, joined or not | ESRCH 3 | `0x80020003` | F `thr_list.c:339-362`, the lookup without dead threads (3); A and S agree; not measured |
| 6 | `thread` lives and does not wait on `cond` | EPERM 1 | `0x80020001` | measured, same note (4) |
| 7 | `thread` waits on `cond` | 0 | 0 | measured, same note (4) |

- **Order.** The cond (1, 2), then the thread (3, 4, 5), then whether it waits (6). A and S agree
  (at best 5). It shows in one pair only: a destroyed cond with an unknown or idle thread is
  EINVAL, not ESRCH or EPERM.
- **A disagreement, decided.** S treats a NULL thread as a plain signal and returns 0
  (`condvar.cpp:236-262`). The console measurement (EINVAL, rank 4) wins over it.
- **A slot of 0** (the static initializer) is a valid cond: the object is made as in the other
  calls (F `thr_cond.c:132` on), it has no waiters, and a live thread gets EPERM.
- **The caller need not hold the mutex**; no source checks it, and there is no EPERM for that.
- The title's errno is not written. The call is not a cancellation point and does not block
  beyond Ariel's own short locks.
- **The POSIX name** `pthread_cond_signalto_np` (NID `CI6Qy73ae10`) answers the same cases with
  the bare errno. Title I does not import it: outside this step.

### 2.2 What a wake means

- **Only the target wakes.** On a PS5 (13.60), of two threads waiting on one cond, the target woke
  and the other timed out (A notes :378, rank 4). The others must not return from their wait, not
  even as a "spurious" wakeup. (A wakes them all and lists that as its own defect: not the model.)
- **What the target sees.** Its wait returns 0, holding the title's mutex again. A woken target
  cannot return before it has the mutex, so a caller that holds it sees the target leave only
  after unlocking.
- **Waiting on another cond.** The target counts as not waiting on this one: EPERM, and it stays
  asleep on the other (A and S; at best 5).
- **The caller names itself**: it is not waiting, EPERM (A test, same file, `:187-191`).
- **When a thread starts to count as waiting.** Before its wait releases the title's mutex. So a
  caller that takes the mutex and learns there that the target went to wait always finds it.
- **When it stops.** At the moment a wake is given to it, or it gives up (deadline, cancel); not
  later, when it runs again or gets the mutex back (F `thr_sleepq.c:140-156`: removal by the
  waker; `thr_cond.c:299-317`: removal by the waiter that gives up, before it takes the mutex).
  The rest of this section follows from it. These are rank 3 by inheritance: FreeBSD's rule for
  its own signal, taken for Signalto; S follows it for Signalto, no console measurement exists.
- **Already woken, not yet running.** A second Signalto, or a Signalto after a Signal or Broadcast
  that picked the same thread, is EPERM and is not remembered for its next wait. (A answers 0
  until the thread has run; not followed: rank 6 against rank 3.)
- **Deadline.** Wake first: the wait returns 0, even if the deadline passes while the target waits
  for the mutex. Deadline first: ETIMEDOUT (`0x8002003C`), and a later Signalto is EPERM, also
  while the target still waits for the mutex. Never both, and never a 0 from Signalto with
  ETIMEDOUT from the wait.
- **Cancellation.** F's rule (`thr_cond.c:182-188`): a thread cancelled in the wait got no wakeup,
  and a wakeup is never lost to a cancel. Wake first: the wait returns 0, the cancel stays pending
  and acts at the thread's next cancellation point. Cancel first: the thread ends by cancellation
  holding the mutex, and Signalto is EPERM while it still lives. **A targeted wake is never passed
  to another waiter.**
- **A recursive mutex.** The wait releases every level and restores the same count before it
  returns, however it was woken (A test, same file, `:211-237`; Ariel's `cond_wait` already does it). Signalto
  neither reads nor changes the count.
- **Signal and Broadcast stay as they are for the title**: Signal wakes one waiter if there is
  one, Broadcast all, 0 with no waiter. Which waiter Signal picks is not specified (F's order is a
  tunable, `thr_sleepq.c:133-136`): **implementer's choice**; arrival order recommended.

### 2.3 What title I does (T, rank 2)

One call, at `0x18b176c`, in a method of a condition-variable class whose cond is a member (offset
0x18). It gets the thread handle from another object through a virtual call, calls Signalto, hands
the result with a source line to the same reporting routine its Signal and Broadcast methods use,
and returns the result. Which threads and which mutex type it uses is not known. That an EPERM
would be fatal to it is not known either.

### 2.4 Ariel's contract

Files: `system/libs/pthread_sync.c` (conds, :542-815), `system/libs/pthread_thread.c` (threads,
cancellation), `system/libs/process.h` (what they share).

**Why a change is needed.** `struct ariel_cond` (:552) holds one glibc condition for all its
waiters, and `cond_wait` (:729) returns on any wake of it. glibc cannot wake a chosen thread, so
Ariel must know each waiter and give each its own wakeup. How (a list, what each waiter blocks on)
is the **implementer's choice** within these rules:

- **The cond's lock `lk`** covers the set of waiters and each waiter's outcome. A waiter takes
  `lk` before it releases the title's mutex (:751-752), and leaves the set and settles its
  outcome (woken, timed out, cancelled) in one hold of `lk`. It takes the title's mutex back only
  after releasing `lk`; no path takes the title's mutex while holding `lk`.
- **A waiter with no outcome goes back to sleep** on the same deadline and clock.
- **Lifetime.** If the thing a waiter blocks on dies with its wait (on its stack, say), the waker
  must be finished with it before it releases `lk`.
- **`waiters`** (:556) counts from before the wait until the mutex is held again; `cond_destroy`
  (:695) answers EBUSY from it. Keep that. It is **not** the test for case 6: it still counts
  threads already woken.
- **Who a waiter is.** `ariel_thread()->self`, the `struct ps5_thread *` that is also the title's
  handle; the main thread has one. It is NULL on a thread Ariel did not start, which must still
  wait and be woken by Signal and Broadcast but can never be a target.
- `cond_get` (:579) resolves the slot: NULL for a destroyed one, the object made for 0.
  `cond_signal` (:713) shows the NULL-slot answer. `sce()` makes the returned code. The entry
  logs with `ARIEL_CALL_HOT`, as its neighbours (:767-786) do.

**Is the thread alive.** `thread_live` (`pthread_thread.c:183`) answers cases 4 and 5 exactly
(known to the registry, running, not joined) but is `static`. A new non-static function declared in
`process.h` must expose it; its name is the implementer's choice.

- It takes `g_reg` and then the thread's `lk`. Call it **before** taking the cond's lock, so no
  new lock order appears. The target ending between the two steps gives EPERM; FreeBSD's lookup
  has the same window, and thread objects that ran are never freed.
- `test_sync` and `test_kbatch3` link `pthread_sync.c` without `pthread_thread.c`; both include
  `system/test_no_cancel.h`, which therefore needs the same function, answering "not alive".
  `test_threads`, `test_ksync` and `ariel-run` link both files.

**The cancellation hooks** (`process.h`, `pthread_thread.c`; brought up to the mechanism of
2026-12-23, where a wait sleeps on a futex in its own record, `struct ariel_wait`):

- `bool ariel_cancel_wait_begin(struct ariel_wait *w)`: called with the object's lock held and the
  raise deferred, before blocking. True: a cancel is pending, nothing is registered. False: `w` is
  registered; a cancel from now on wakes it, and the wake stays in the record's word if it comes
  before the sleep. After a wakeup that does not end the wait it **must be called again** before
  blocking again: the canceller waits until the waiter has passed begin or end.
- `bool ariel_cancel_wait_end(struct ariel_wait *w)`: ends the registration; true means a cancel is
  pending. It does not clear the cancel: a caller that ignores the true leaves it for the next
  cancellation point, which is what "wake first" needs.
- The canceller touches `w` only while the registration stands, so the record may die once end (or a
  begin that returned true) has returned.
- The hooks take `cancel_lk`, a leaf lock; calling them with the cond's `lk` held is the correct order.
- `noreturn void ariel_cancel_exit(const char *point)`: called after the title's mutex is held
  again and its owner and count restored, with no Ariel lock held (:762-767).

Before this change a cancel broadcast the shared condition, so every waiter of that cond returned early, and a
cancelled waiter passed one wakeup on (:759-760). With a wakeup per waiter both go away: only the
cancelled thread wakes, and it holds no wakeup to pass on (decision D1, section 6).

**The table**: a row and a declaration beside `scePthreadCondSignal` (`nid_table.c:741`, :131), a
line in `nid_names.tsv`. **Comments** at :547-551 and :726-728 describe the old model: rewrite
them to the new one.

**Cost.** Signal and Broadcast with no waiter stay one lock and one check; a wait allocates
nothing.

### 2.5 Tests

**`system/test_sync.c`** (no PS5 threads there):

1. Signalto on a destroyed cond and on a NULL cond: `0x80020016`; on a live cond with NULL:
   `0x80020016`. On a zero slot with NULL: the same.
2. The existing cond checks stand unchanged (:686-740). Add: three waiters, one Signal wakes
   exactly one; then one Broadcast wakes the other two. *Defect*: Signal waking every waiter.

**`system/test_threads.c`** (real PS5 threads), with a selector of its own as `cancel` and `guard`
have, so that broken builds run only this part. Every wait is bounded, so a lost wakeup fails and
does not hang. The thread that signals holds the title's mutex unless said otherwise, which makes
the order of events certain.

| # | Check | Defect its control must catch |
|---|---|---|
| 1 | A, B, C wait on one cond; Signalto(B) is 0; B returns 0; A and C are still inside their first wait 100 ms later; then Broadcast frees them | every waiter woken |
| 2 | the same with the target not the first to arrive, then the last | the first waiter woken, whoever was named |
| 3 | `0x12345`, a finished unjoined thread, a joined one: ESRCH; the caller itself and a live thread not waiting: EPERM; destroyed cond with `0x12345`: EINVAL | an unknown thread answered as EPERM |
| 4 | the target waits on cond X, Signalto on cond Y: EPERM, and it stays asleep until signalled on X | a wait looked up without its cond |
| 5 | two Signalto in a row, mutex held: 0 then EPERM; the target's next timed wait runs to ETIMEDOUT | the target counted as waiting until it runs |
| 6 | a timed wait whose deadline passes with the mutex held: Signalto is EPERM and the wait ETIMEDOUT; Signalto before the deadline, mutex held past it: the wait returns 0 | the deadline judged after the mutex is taken |
| 7 | Signalto(A) then `scePthreadCancel`(A), B waiting too: A's wait returns 0, A ends at its next cancellation point, B sleeps on | a cancelled target passing its wake on |
| 8 | `scePthreadCancel`(A) then Signalto(A), mutex held: EPERM, A ends by cancellation holding the mutex, B sleeps on | (covered by 7) |
| 9 | a recursive mutex locked twice: after Signalto the target unlocks twice with 0, a third unlock is refused | (existing check in `test_sync`, repeated for this path) |
| 10 | 200 rounds of wait and Signalto between two threads, normal and recursive mutex, each wait bounded at 2 s, none timing out | a waiter entering the set after the mutex is released |

- The defects of rows 1, 3, 5 and 7 are each built as a broken library (a macro in the style of
  `PTHREAD_CANCEL_MUTATION`) and required to fail by `make check`. For the others one failing run
  on a copy, reported with the step, is enough.
- The existing `cancel` part of `test_threads` must pass unchanged, with its two broken builds
  still failing.
- `test_ksync` and `test_kbatch3` are built and run once: they link the changed file.

## 3. sceKernelAprGetFileStat

### 3.1 Interface

`int sceKernelAprGetFileStat(uint32_t id, SceKernelStat *stat)`

`id` comes from the `sceKernelAprResolveFilepaths*` calls. `stat` is the 120-byte structure
`sceKernelStat` fills. Success is 0. Failure is **-1 with the title's errno set**, not an
`0x8002....` code: the title's wrapper at `0x1b7b360` turns a negative result into
`0x80020000 | *__error()` (T, rank 2), exactly as its wrapper of `sceKernelAprGetFileSize` does.

| Order | Case | Result | Source |
|---|---|---|---|
| 1 | `id` was never resolved, whatever `stat` is | -1, errno 45; `*stat` unchanged | measured, PS5 11.60, A notes :356: ids 0, `0xFFFFFFFF`, `0x7FFFFFFF`, each with a valid, a NULL, a `PROT_NONE` and a `PROT_READ` output (4) |
| 2 | known `id`, `stat` NULL | -1, errno 22 | A `Apr/src/Apr.cpp:1130` and its test `GuestAprRead.cpp:353` (6); console **unknown**: decision D2 |
| 3 | known `id`, `stat` not writable | console **unknown**; A answers -1, errno 14 (host only, 6): decision D3 | A notes :356 |
| 4 | known `id`, writable `stat` | 0, all 120 bytes written | A tests `GuestAprRead.cpp:135`, `:354` (6) |

- Id 0 is unknown only until a first file is resolved: Ariel's ids start at 0. The measuring
  program had resolved nothing.
- S and K do not implement the call (S has only the name in its NID list).

### 3.2 The fields

The result describes the file behind the id **as `sceKernelStat` describes the same path**: every
field equal, when nothing touched the file in between. A checks two of them: the size, and
permission bits 0444 for a read-only application file (`GuestAprArchive.cpp:69`). The other fields
are rank 6 by A filling the same structure through the same path as its `sceKernelStat`.

What that is in Ariel (`to_ps5`, `system/libs/kernel_file.c:811`; layout `struct ps5_stat`,
:790-804):

- `st_mode`: a regular file; 0444 under `/app0`, the file's own bits elsewhere.
- `st_size`, `st_blocks`, `st_blksize`, `st_nlink`, `st_uid`, `st_gid`, `st_rdev`, `st_dev`,
  `st_ino`: the file's, the ids cut to 32 bits, `st_nlink` to 16.
- `st_atim`, `st_mtim`, `st_ctim` with nanoseconds; `st_birthtim` equals `st_ctim`.
- `st_flags`, `st_gen`, `st_lspare`: 0.

An id always names a regular file: the resolve refuses anything else (`kernel_apr.c:98` on).

**When the values are read.** At the call. For a file that changed after it was resolved,
`st_size` is then the present size, while `sceKernelAprGetFileSize` answers the size kept when it
was resolved (`kernel_apr.c:129`). What the console does is **unknown**. It cannot show under
`/app0`, which is read only. The id's own file is the source of the values; for one renamed or
deleted since, see `research/libkernel-spec/apr.md`, "The files behind the ids" (2026-12-26).

**Side effects**: none. No descriptor is given to the title, no read position moves.

### 3.3 What title I does (T, rank 2)

One call, at `0x1b7b364`, in a wrapper that passes both arguments on unchanged, with no NULL check,
and converts the failure as in 3.1. The neighbouring wrappers of the resolve calls answer
`0x8002000E` (EFAULT) themselves for a NULL pointer, without calling libkernel. That says how the
wrapper's authors name a NULL pointer, not what libkernel answers.

### 3.4 Ariel's contract

- `system/libs/kernel_apr.c`: `sceKernelAprGetFileSize` (:279) is the neighbour: the same error
  order, `fail(errno)` (:91) for -1 and errno, `ARIEL_CALL_HOT` with both arguments. An id is
  known when it is below `g_nfiles`, read under `g_lk`. The id's Linux descriptor is held
  between `file_use(id)` and `file_done(id)` (since 2026-12-26; before, `ariel_apr_fd`, open for the
  whole run).
- `system/libs/kernel_file.c`: `do_fstat` (:832) and `to_ps5` are `static`. The descriptor was
  opened by `ariel_file_open_ro` (:653), which goes through `do_open` and records `/app0`
  descriptors in `g_fd_app0`; filling the structure from the descriptor therefore already gives the
  `/app0` mode (the mark is cleared before a number is given back and follows a duplicate, 2026-12-23). A new non-static function there must offer that fill to `kernel_apr.c`; name and
  signature are the implementer's choice. Do not copy the structure or the conversion into
  `kernel_apr.c`, and do not call `sceKernelFstat` or `ariel_fstat`: they would log a call the
  title did not make.
- Every program that links `kernel_apr.c` links `kernel_file.c` too (`system/Makefile`): no stub.
- A failing `fstat` of the held descriptor (an I/O error): -1 with the FreeBSD errno `bsd_errno`
  gives, `*stat` unchanged.
- Fill a local structure and copy it out once, so a failure never leaves a partial result.
- The table: a row and a declaration beside `sceKernelAprGetFileSize` (`nid_table.c:782`, :202).
  The name is already in `nid_names.tsv` (:1564).

### 3.5 Tests

**`system/test_files.c`**, in the APR part (after :1648), where `struct ps5_stat` is declared:

1. For a file under `/app0`: `sceKernelStat` on the path and the APR stat of its id give 120 equal
   bytes; the size is the file's 20 bytes and the mode `0100444`. The output is filled with `0xFF`
   first. *Defect*: the write bits not cleared (the `/app0` rule missed), and a field left unwritten.
2. A second file with another size, by its own id. *Defect*: the id ignored.
3. A file under `/data`: equal to `sceKernelStat` again, its own mode bits. *Defect*: 0444 forced
   on every file.

**`system/test_ampr.c`**, beside the file size checks (:1120, :1179-1193):

4. Before any file is resolved: id 0 is -1 with errno 45. After: ids 2, `0x7FFFFFFF` and
   `0xFFFFFFFF`, with a valid and a NULL output: -1, errno 45, and a valid output unchanged.
   *Defect*: the pointer looked at first (errno 22 for an unknown id with NULL).
5. A known id with NULL: -1, errno 22 (or as D2 decides). *Defect*: the case not checked at all.

The defect of check 4 is built as a broken library through `APR_PATH_MUTATION` (the next free
number is 7; the list in the file's header and the `Makefile` loop grow with it) and required to
fail by `make check`. For the others one failing run on a copy is enough.

## 4. What is unknown

| # | Unknown | Until known |
|---|---|---|
| U1 | the minimum size of Setstack itself (measured only for Setstacksize) | 16384 |
| U2 | Signalto and the other cond calls with a NULL cond on the console | EINVAL, as Ariel's others |
| U3 | Signalto on a finished, unjoined thread | ESRCH (F) |
| U4 | Signalto on a thread already woken and not yet running; against a deadline or a cancel | section 2.2 (F's rule) |
| U5 | which waiter Signal picks on the console | implementer's choice |
| U6 | how the console's library finds a waiter whose policy is not "other": F 11.0.0 leaves those waits to the kernel (`thr_cond.c:349-352`), which cannot be asked for one thread, and PS5 threads use policies 1 and 3 | nothing depends on it |
| U7 | APR stat of a known id with a NULL or unwritable output | D2, D3 |
| U8 | APR stat and size of a file changed after its resolve | section 3.2 |

None of these needs a named stop: each has an answer that is either inherited from FreeBSD or the
one Ariel's neighbouring call already gives. A run in which title I gets a non-zero result from
Signalto or from the APR stat is worth recording here.

## 5. Order of work

Three steps, each built, tested and reviewed alone: section 1 (it is the title's present stop),
section 3, section 2 (the only one that changes code other titles run through on every wait).

## 6. To decide (recommendation first)

- **D1. A cancel that meets a wakeup.** Today a thread that was signalled and cancelled ends by
  cancellation and passes the wakeup to another waiter. FreeBSD lets the wait return 0 and keeps
  the cancel pending. For Signalto passing it on is wrong in any case. **Recommend FreeBSD's rule
  for Signal, Broadcast and Signalto alike**: one rule, rank 3 over rank 6. A title could notice
  only by cancelling a thread it has just signalled. It changes one line of
  `research/clean-room/pthread.md` 3.5.
- **D2. APR stat, known id, NULL output.** **Recommend errno 22**, as `sceKernelAprGetFileSize`
  answers (decided 2026-12-22, `lot5-ampr.md` A3). The alternative is 14, what a FreeBSD system
  call answers for any bad output address. If a source appears, change both calls together.
- **D3. APR stat, unwritable output.** **Recommend no check**: the write faults and the fault
  report names it, as `sceKernelStat` and `sceKernelAprGetFileSize` do in Ariel. Answering 14 would
  need a probe of the title's memory that no neighbouring call makes, for an answer nobody measured.
