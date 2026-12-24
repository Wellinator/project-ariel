# Title E's libScePosix rows (2026-11-22)

Part III import coverage, class A (`research/import-coverage/functions-class-a.md`). Title E (the label of the
`title-e` track, `docs/WORKFLOW/parallel-tracks.md` "Parallel tracks") imports 16 functions from libScePosix that
nothing supplied: 7 from its executable, 9 from its UI middleware module
(`private/coverage/unbound-titleE.tsv`). Each was checked against `nid_table.c` and the
function behind it, not assumed:

- **14 are functions libkernel already supplies** under the same name and NID (a NID is the hash
  of the name, so it is the same in both libraries). They get a libScePosix row pointing at the
  same function, as `inet_pton` did in lot 10 (`sockets.md`).
- **1 is new**: `pthread_rwlock_tryrdlock`.
- **1 is a second name of a supplied function**: `inet_ntop` is libkernel's `__inet_ntop`. Reading
  the newer reference for it showed a difference in what Ariel's function wrote, fixed here.

Source: AnyPS5 5e58891 (evidence level 3, read, not copied; paths under
`core/libs/prx/libkernel/` unless said). Nothing was measured on a PS5 by this project, and the
title's call sites were not read (which family it asks `inet_ntop` for, how it uses the
semaphores): the rows follow the reference, not the title.

## The rows

| Function | NID | Imported by | Behaviour: where it is specified |
|---|---|---|---|
| `inet_ntop` | `5jRCs2axtr4` | executable | `__inet_ntop` (`Socket/src/Socket.cpp:148-150`); below |
| `mprotect` | `YQOfxL4QfeU` | UI middleware | `batch3.md` (`DirectMemory/PosixMemory.cpp:274-295`) |
| `munmap` | `UqDGjXA5yUM` | UI middleware | `batch3.md` (`DirectMemory/PosixMemory.cpp:251-272`) |
| `pthread_attr_setdetachstate` | `E+tyo3lp5Lw` | executable | `batch3.md` (`Pthread/Posix/Attr.cpp:118-124`) |
| `pthread_condattr_destroy` | `dJcuQVn6-Iw` | executable | `threads-hb2.md` |
| `pthread_condattr_init` | `mKoTx03HRWA` | executable | `threads-hb2.md` |
| `pthread_condattr_setclock` | `EjllaAqAPZo` | executable | `threads-hb2.md` |
| `pthread_rwlock_tryrdlock` | `SFxTMOfuCkE` | UI middleware | new; below |
| `sched_get_priority_max` | `CBNtXOoef-E` | executable | `threads-hb2.md` |
| `sched_get_priority_min` | `m0iS6jNsXds` | executable | `threads-hb2.md` |
| `sem_destroy` | `cDW233RAwWo` | UI middleware | `threads-hb2.md` |
| `sem_init` | `pDuPEf3m4fI` | UI middleware | `threads-hb2.md` |
| `sem_post` | `IKP8typ0QUk` | UI middleware | `threads-hb2.md` |
| `sem_timedwait` | `w5IHyvahg-o` | UI middleware | `threads-hb2.md` |
| `sem_wait` | `YCV5dGGBcCo` | UI middleware | `threads-hb2.md` |
| `usleep` | `QcteRwbsnV0` | UI middleware | `batch3.md` (`Time/Time.cpp:410-413`) |

Each NID is the hash of its name (`system/check_nids.py`, `test_nid`) and equal to the import in
the coverage list.

## `pthread_rwlock_tryrdlock`

`int pthread_rwlock_tryrdlock(pthread_rwlock_t *rwlock)`
(`include/Api.hpp:480`, `Pthread/Posix/Rwlock.cpp:146-149`): `scePthreadRwlockTryrdlock` with
the bare FreeBSD errno instead of the `0x8002xxxx` code.

- A zero slot (a static initialiser) gets its object first (`Rwlock.cpp:27-35`).
- The caller holding the write lock: EBUSY 16 (`Pthread/src/Rwlock.cpp:108-114`; the blocking
  `rdlock` answers EDEADLK there).
- A writer holding or waiting: EBUSY, unless the caller already holds a read lock (recursive
  reads pass a waiting writer; the rule of `threads_sync_objects.md`, "Read/write locks").
- A destroyed slot: EINVAL 22.

Ariel's own answers, in the rwlock object every read path shares (none has a source):

- **A null pointer: EINVAL 22.** AnyPS5 throws in both the POSIX and the sce call
  (`Posix/Rwlock.cpp:28`, `src/Rwlock.cpp:31`), its own diagnostic; what the console answers is
  not known.

"Already holds a read lock" was counted per lock in this lot, with EAGAIN 35 past 64 reading
threads. Both went on 2026-11-22 (`main`, the rwlock step): one count per thread across all
rwlocks, as AnyPS5 (`src/Rwlock.cpp:48-52`), and no limit; a thread holding a read on lock A
passes a writer waiting on lock B (`threads_sync_objects.md`, "Read/write locks").

Ariel: `ariel_pthread_rwlock_tryrdlock` in `system/libs/pthread_sync.c`, the try path of the
rwlock object the other rwlock rows use. Only the libScePosix row is added (the one imported);
libkernel exports the same name, not bound until a title imports it.

## `inet_ntop` and the rest of the buffer

`const char *inet_ntop(int af, const void *src, char *dst, uint32_t size)`: the same function as
`__inet_ntop` (`4pYihoPggn8`, `sockets.md`): families 2 and 28 only (else null, EAFNOSUPPORT
47), a text that does not fit null with ENOSPC 28.

What the sockets lot missed (`Socket/src/AddressConversion.cpp:213-226`, the fill at `:224`, and
the byte images `core/libs/tests/GuestAddressConversion.cpp:174-429` holds in tables named
"Console"; the older reference 6c1efc7 has the same fill at its `:219`, inside the range
`sockets.md` cites):

- **Family 28: the rest of `dst` is zeroed up to `size`**, whatever the size (the tables go to
  65536 bytes, under both names).
- **Family 2: only the text and its terminator are written**; the rest of `dst` is untouched.

Ariel's function wrote the text only for both. It now zeroes the tail for family 28
(`system/libs/kernel_socket.c`, `ariel_inet_ntop`), so `__inet_ntop` changes with it. Not known:
whether the tables are a console capture (the reference names them so; this project has no
measurement), and sizes above 65536.

The text forms are still the host's (`sockets.md`). The 217 rows of the reference's table were
compared with glibc's rules (the first longest zero run, a single zero group not compressed, the
dotted quad for the v4-mapped and v4-compatible forms) by a model of them, not by running glibc:
no row differs. A refused call leaves `dst` untouched in the table, as here.

## Tests and controls

- `test_sync`: `pthread_rwlock_tryrdlock` on a zero slot (the object made), recursive, by a second
  reader, both reads counted (two unlocks, the third EPERM), the bare EBUSY under the caller's own
  write lock and under another thread's, EINVAL on a destroyed slot and on null. Control: in the
  same state the sce form answers `0x80020010`, which is not 16 (the check tells the two forms
  apart). The test calls the function, not the row: the row's binding is held by
  `check_nids.py`'s name rule. A writer waiting is tested since 2026-11-22 (the sce form, and
  the posix form by a thread with no read held).
- `test_ksocket`: family 28 into 46 bytes of an 80-byte buffer filled with `Z` (bytes 4..45 zero,
  46..79 untouched), into exactly 4, into 3 (ENOSPC, `dst` untouched); family 2 into 64 (bytes
  12..79 untouched).
  Control: the host's `inet_ntop` on the same input leaves byte 4 as `Z`, so the zero check sees
  a missing fill.
- `check_nids.py`, `test_nid`: the 16 names hash to the 16 NIDs.

## Open

1. No run of title E yet: which of these rows it reaches, and with what arguments, is not known.
2. Closed 2026-11-22: the per-thread read count of the reference replaced Ariel's per-lock one
   for all the rwlock rows, with a test that has a writer waiting (`threads_sync_objects.md`).
3. Fixed 2026-11-23 (`title-e-lot2.md`, "mprotect"): `mprotect` answered EINVAL for every
   refusal; it now maps a host EACCES / EPERM to EACCES 13 as the reference does
   (`DirectMemory/PosixMemory.cpp:288-290`), other refusals stay EINVAL (test `test_kmem` case 9).
4. `sem_timedwait`'s clock, `pthread_condattr_setclock`'s ids 1 and 2 and the other open points
   of the functions shared with libkernel stay as their own files list them.
