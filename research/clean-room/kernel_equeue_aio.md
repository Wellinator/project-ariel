# libkernel descriptor events and AIO: the behaviour a title sees (clean-room specification)

Status: written 2026-12-20; the choices of section 4 decided by the main session the same day
(every recommendation taken). Step 1 of the clean-room rewrite of the descriptor-event part of
`system/libs/kernel_equeue.c` and of the whole of `system/libs/kernel_aio.c` (the method:
`research/clean-room/README.md`; the audit rows 12 and 14 of the local, read-only
`private/license-audit-20261208/gpl-audit.md`). This file is the whole input of the implementer
of step 2. It holds facts with their sources, Ariel's internal contract, the open choices and the
test requirements. Where no source says how something works inside, it is marked
**implementer's choice**; this file does not describe how any other implementation is built.

Evidence ranks are the behaviour ranks of `docs/PS5-ALIGNMENT.md`, "When the sources disagree":
rank 2 a title's own call site, rank 3 FreeBSD's source, rank 5 two emulators that agree, rank 6
one emulator alone. FreeBSD citations are releng/11.4 (`sys/kern/...`), read 2026-12-20.

## 0. Rules for the implementer

- Read this file, `research/clean-room/README.md`, Ariel's own headers (`system/libs/process.h`,
  `system/libs/clock_seam.h`), the parts of `system/libs/kernel_equeue.c` that remain after the cut
  (the core queue: it is clean and stays), what remains of `system/libs/kernel_aio.c` (the SPDX
  line, the includes, the three request structs and their size asserts), `system/libs/kernel_file.c`
  (`sceKernelPread`, `sceKernelPwrite`, `bsd_errno`, `do_close`),
  `system/libs/kernel_socket.c` (`ariel_shutdown`, `ariel_fcntl`'s `F_DUP2FD` case), `system/libs/libc_stdio.c`,
  `system/libs/nid_table.c`, `system/Makefile`, `system/test_equeue.c`, `system/test_files.c`,
  `system/test_stdio.c`, and public documents: FreeBSD's source and manual pages (`kqueue(2)`,
  `sys/event.h`, `sys/kern/kern_event.c`, `vfs_subr.c`, `uipc_socket.c`, `sys_pipe.c`), POSIX,
  Linux manual pages (`poll(2)`, `ioctl` FIONREAD / SIOCOUTQ, `socket(7)`, `tcp(7)`).
- Do **not** read `private/references/` (AnyPS5 is GPL-2.0, shadPS4 GPL-2.0-or-later, Kyty,
  prosper), the removed code, or its history (`git log -p`, `git show`, `git blame` of these two
  files or of the lines that held the cut code), or `private/license-audit-20261208/`.
- Do not read `research/libkernel-spec/title-e-lot2.md`, "Read and write events" (its "Ariel"
  paragraph and "Stops" list describe the old design) or `research/libkernel-spec/batch2.md`,
  "AIO" (same). Every title-visible fact they hold is restated below.
- Where a fact below is cited to AnyPS5 or shadPS4, it is what that emulator documents about the
  console's interface (a code, a layout, a limit), restated so the source is not needed.
- Before writing, run the two cut commands of section 2 without opening the files first; they
  remove everything to be removed (no hand deletion).
- The choices of section 4 are decided (the main session, 2026-12-20): implement them as written
  there; they override any "old code" description elsewhere in this file.

## 1. Scope

Two parts of libkernel, both on `main`:

- **Descriptor events**: `sceKernelAddReadEvent`, `sceKernelAddWriteEvent` and the readiness of a
  descriptor's READ / WRITE event as `sceKernelWaitEqueue` reports it; Ariel's two internal hooks
  `ariel_equeue_descriptor_closed` and `ariel_equeue_receive_shut`. The deletes
  (`sceKernelDeleteReadEvent`, `sceKernelDeleteWriteEvent`), the queue, the wait, user events and
  the accessors are the clean core and stay as they are.
- **AIO**: the seven calls title C imports: `sceKernelAioInitializeImpl`,
  `sceKernelAioInitializeParam`, `sceKernelAioSubmitReadCommands`,
  `sceKernelAioSubmitWriteCommands`, `sceKernelAioPollRequests`, `sceKernelAioWaitRequest`,
  `sceKernelAioDeleteRequest` (`private/coverage/unbound.tsv` rows 493-499: title C's
  `eboot.bin`). The other AIO exports of the console (the `...Multiple` submits, `PollRequest`,
  `WaitRequests`, `DeleteRequests`, `Cancel...`, `SetParam`) are not imported by any title in the
  coverage and stay out of scope.

## 2. The cut lists

Run from the repository root against the files at `main` HEAD (2026-12-20; line ranges are of the
files as they are before the run). Verified 2026-12-20 on copies in a temp folder: both exit 0,
every name found once, and the copies were read around each cut. **No hand deletion**: these two
commands remove everything to be removed.

```
python -I tools/clean_room_cut.py system/libs/kernel_equeue.c fd_kind_of set_eof file_readable file_writable pipe_readable g_receive_shut ariel_equeue_receive_shut receive_shut listening_socket socket_ready socket_readable socket_writable ariel_equeue_descriptor_closed add_descriptor_event sceKernelAddReadEvent sceKernelAddWriteEvent define:FD_REPOLL_US lines:563-576 --spec research/clean-room/kernel_equeue_aio.md

python -I tools/clean_room_cut.py system/libs/kernel_aio.c find report sceKernelAioInitializeImpl sceKernelAioInitializeParam run submit sceKernelAioSubmitReadCommands sceKernelAioSubmitWriteCommands sceKernelAioPollRequests sceKernelAioWaitRequest sceKernelAioDeleteRequest g_lk g_req g_next define:AIO_COMPLETED define:AIO_REPORTED define:AIO_SLOTS define:AIO_MAX lines:2-14 --spec research/clean-room/kernel_equeue_aio.md
```

Why these: `kernel_equeue.c` loses the audit's H block (the readiness functions, the descriptor
classification, the EOF flag helper, the add path) plus every helper only they use (the listener
test, the shut-for-reading table and its two accessors, the two socket wrappers), the close hook
(it lives in the same block and writes the cut table), the two thin exports (so the implementer
is free in how the add path is split), the old re-poll constant (`define:FD_REPOLL_US`) and the
block's head comment with its private kind type (`lines:563-576`). `kernel_aio.c` loses every
function, every file-scope variable, the four `AIO_*` defines (the old model's private constants)
and its header comment (`lines:2-14`, it described the old model): the audit rates the whole file
H. What stays in `kernel_aio.c`: the SPDX line, the includes, the `SCE_E*` defines, the two
`sceKernelPread` / `sceKernelPwrite` prototypes and the three structs with their
`_Static_assert`s (errno values and ABI layouts, section 3.2). The core's wait in
`kernel_equeue.c` still names `FD_REPOLL_US`: the implementer defines it again (section 4, item 1).

## 3. The functions

All use the SysV x86-64 ABI. An error code is `0x80020000 | the FreeBSD errno` (EBADF 9 →
`0x80020009`, ENOENT 2, ESRCH 3, EIO 5, ENOMEM 12, EFAULT 14, EISDIR 21, EINVAL 22, ETIMEDOUT
60); none of these calls sets the title's errno (the convention of the file's header and of
`kernel_file.c`'s `sce_fail`). Every export starts with Ariel's `ARIEL_CALL` / `ARIEL_CALL_HOT`
(`process.h`); the per-frame ones use the HOT form (the AIO submit / poll / wait / delete, as
today).

### 3.1 Descriptor events (`kernel_equeue.c`)

| NID | Function | `nid_table.c` |
|---|---|---|
| `VHCS3rCd0PM` | `int sceKernelAddReadEvent(uint64_t eq, int fd, size_t size, void *udata)` | row 2467, declared at 579 |
| `R-tyYMpYaxY` | `int sceKernelAddWriteEvent(uint64_t eq, int fd, size_t size, void *udata)` | row 2468, declared at 579 |

Both are deferred sections like their siblings in the file: the body runs between
`ariel_defer_begin()` and `ariel_defer_end()` (`kernel_exception.c`; the file's header).

**Callers seen.** Title F (board log `private/logs/board-titleF-20261202-first.log`, 2026-12-02):
`sceKernelAddReadEvent(eq 3, fd 15, size 1, udata NULL)` right after `socket(AF_INET6 28,
SOCK_DGRAM 2, 0)` gave fd 15, and again on fd 37 after `socket(AF_INET 2, SOCK_DGRAM 2, 0)`
(rank 2: what the title passes). Title E imports both (no run). No other caller is known.

**The event a title reads** (`struct ariel_kevent`, `process.h`: FreeBSD 11's `struct kevent`, 32
bytes: `ident` @0, `filter` i16 @8, `flags` u16 @10, `fflags` u32 @12, `data` intptr @16, `udata`
@24; `_Static_assert`s in the core stay):

- `ident` the descriptor; `filter` EVFILT_READ −1 or EVFILT_WRITE −2 (FreeBSD `sys/event.h`;
  rank 3); `udata` the add's `udata`.
- `flags` EV_ADD 0x1, plus EV_EOF 0x8000 (FreeBSD `sys/event.h`) while the end-of-file condition
  holds, cleared again when it does not (each report reflects the descriptor at that wait).
  `test_equeue`: a pipe event reads `flags == 0x1` exactly when not at EOF.
- `fflags`: FreeBSD sets the socket's pending error number when it sets EV_EOF on a socket
  (`filt_soread`, `filt_sowrite`: `kn_fflags = so->so_error`; rank 3). Decided (section 4,
  item 5): at a socket's EV_EOF, `fflags` = the pending error as a FreeBSD errno, else 0; on
  files and pipes 0.
- `data` and readiness by kind, below. The event is level-triggered: it is reported at every wait
  while the descriptor is ready, never consumed by a report (FreeBSD: EV_ADD without EV_CLEAR;
  the core keeps a descriptor event's flags at EV_ADD and re-asks readiness at each wait).

**Which descriptors** (the kinds Ariel supports; the old scope, kept):

| Kind (host descriptor) | READ | WRITE |
|---|---|---|
| a socket (any family and type) | yes | yes |
| a pipe or FIFO opened for reading (read end) | yes | not supported |
| a regular file | yes | yes |
| descriptors 0, 1, 2 while open (the host's stdin/stdout/stderr in Ariel) | not supported | not supported |
| anything else open (character device such as `/dev/null`, a pipe's write end for READ, a directory) | not supported | not supported |
| not open | EBADF | EBADF |

"Not supported" is a named stop (`ariel_stop`, the run ends with `[stop] <text>`): no source gives
the console's answer for these kinds in Ariel's host model (Ariel's rule "no false-positive
stubs"). The text is implementer's choice; it must name the function, the descriptor and why.
FreeBSD itself supports more (a pipe's write end: `filt_pipewrite`, data = free space, ready when
at least PIPE_BUF bytes are free, EV_EOF when the reader is gone; rank 3); decided (section 4,
item 3): not now, a pipe's write end stays a named stop.
Descriptors 0-2 count as host streams whenever open (Ariel's choice, `title-e-lot2.md` "Open" 5).

**`size`.** Its meaning on the console is not in any source we hold (a low watermark is the
natural FreeBSD reading, `NOTE_LOWAT`; unconfirmed). Title F passes 1 (rank 2). Rules:
`size` 0 or 1 means no watermark on every supported kind; any `size` on a pipe's read end is
accepted and has no effect (FreeBSD's `filt_piperead` never reads a watermark; rank 3); `size > 1`
on a socket or a regular file is a named stop (no source for its effect). Decided (section 4,
item 10): no meaning is assumed beyond these rules.

**Answers** (decided, section 4, item 4): a descriptor that is not open is EBADF whatever `size`
is (FreeBSD looks the descriptor up before any filter logic, rank 3); an open descriptor of an
unsupported kind is a stop; `size > 1` on an open socket or regular file is a stop; a queue handle
that is not live is EBADF (the core's add answers it); otherwise the event is added with EV_ADD
and `udata` and the call answers 0 (ENOMEM if the core cannot allocate). (The old code stopped on
`size > 1` before answering EBADF for a closed descriptor: AnyPS5's order, rank 6, dropped.)

**Adding again** the same (fd, filter) to a queue replaces it in place: the new `udata`, flags
EV_ADD, not triggered (the core's add; FreeBSD `kqueue_register` updates `udata` of an existing
knote, rank 3). Adding wakes a waiter already blocked on that queue so it asks the new descriptor
(`test_equeue`, "blocked"; the core does this when the add carries a readiness callback).

**Readiness and `data`**, asked without blocking at each wait:

- **Regular file, READ.** `data` = the file's current size minus the descriptor's current
  position, as a signed number; ready when `data != 0`. So a position past the end is ready with
  a negative `data` (FreeBSD `vfs_subr.c` `filt_vfsread`: `kn_data = va_size - f_offset`, ready
  when nonzero; rank 3, AnyPS5 agrees). If the size or the position cannot be read: not ready.
- **Regular file, WRITE.** Always ready, `data` 0 (FreeBSD `filt_vfswrite`; rank 3).
- **Pipe read end, READ.** `data` = the bytes buffered in the pipe; EV_EOF when no writer is left;
  ready when `data > 0` or at EOF (FreeBSD `sys_pipe.c` `filt_piperead`; rank 3). At EOF `data`
  still counts the bytes not yet read (test: writer gone with 1 byte left → data 1 + EV_EOF; after
  reading it → data 0 + EV_EOF). A descriptor that is no longer the read end of a pipe at the wait
  is not ready. A host query that fails on a descriptor that is still a pipe has no console
  answer: a named stop (implementer's choice of text; not reachable deterministically, so
  untested).
- **Socket, READ, listening** (accepting connections). `data` = how many connections are complete
  and still wait for an accept; ready from one up (FreeBSD `uipc_socket.c` `soo_kqfilter` picks
  `filt_solisten` for SO_ACCEPTCONN: `kn_data = so_qlen`, ready when `so_comp` is not empty; rank
  3). The shut-for-reading rule below does not apply to a listener (its filter ignores the receive
  buffer). Decided (section 4, item 6): the real count for every family, an AF_UNIX listener
  included (test: 2 with two connections waiting); how the host count is obtained is implementer's
  choice.
- **Socket, READ, other.** `data` = the bytes waiting in the receive buffer (FreeBSD
  `filt_soread`: `sbavail - sb_ctl`); ready when at least the receive low watermark is there
  (FreeBSD default 1 byte), or when the read side can receive no more (EOF), or when the socket
  has a pending error (FreeBSD: "temporary udp error": ready, no EV_EOF); EV_EOF (and `fflags` the
  error) when the read side can receive no more: the peer closed or shut its write side, or the
  title shut its own read side (rank 3). On a datagram socket FreeBSD's `data` counts the receive
  buffer while Linux's FIONREAD answers the next datagram's size. Decided (section 4, item 11):
  Ariel answers the next datagram's size, a recorded deviation from FreeBSD (title F waits on
  datagram sockets; what it reads in `data` is unknown).
- **Socket shut for reading by the title.** After the title's `shutdown` with SHUT_RD (0) or
  SHUT_RDWR (2) succeeds, the socket's READ event is ready at once with `data` 0 and EV_EOF, even
  with bytes queued (FreeBSD `soshutdown` calls `sorflush`, which discards the receive buffer, and
  marks the side unable to receive; rank 3; AnyPS5 agrees). Linux keeps the bytes, so Ariel needs
  its own mark (`ariel_equeue_receive_shut`, section 5). FreeBSD marks the socket object, so every
  descriptor that refers to it (a `dup`) sees the shut; the old code marked only the descriptor
  number (`title-e-lot2.md` "Open" 3): either is acceptable, the socket-wide form is closer to
  FreeBSD (implementer's choice).
- **Socket, WRITE.** `data` = the free space in the send buffer; ready when at least the send low
  watermark is free, or at EOF, or with a pending error; not ready on a connection-oriented socket
  that is not connected; EV_EOF (and `fflags` the error) when the write side can send no more
  (FreeBSD `filt_sowrite`; rank 3). Tests require `data > 0` on a connected loopback TCP socket;
  how the host's free space and readiness are measured is implementer's choice.
- **Closed descriptor.** Its READ and WRITE events are gone from every queue (section 5,
  `ariel_equeue_descriptor_closed`), so the title's delete of them answers ENOENT.

### 3.2 AIO (`kernel_aio.c`)

| NID | Function | `nid_table.c` |
|---|---|---|
| `vYU8P9Td2Zo` | `int sceKernelAioInitializeImpl(void *param, int size)` | row 2303 |
| `nu4a0-arQis` | `void sceKernelAioInitializeParam(struct aio_sched_param *param)` | row 2304 |
| `HgX7+AORI58` | `int sceKernelAioSubmitReadCommands(struct aio_rw_request *req, int size, int prio, int32_t *id)` | row 2305 |
| `XQ8C8y+de+E` | `int sceKernelAioSubmitWriteCommands(struct aio_rw_request *req, int size, int prio, int32_t *id)` | row 2306 |
| `o7O4z3jwKzo` | `int sceKernelAioPollRequests(const int32_t *ids, int num, int32_t *states)` | row 2307 |
| `KOF-oJbQVvc` | `int sceKernelAioWaitRequest(int32_t id, int32_t *state, uint32_t *usec)` | row 2308 |
| `5TgME6AYty4` | `int sceKernelAioDeleteRequest(int32_t id, int32_t *ret)` | row 2309 |

All declared `void name(void)` at `nid_table.c` line 120. Only title C imports them (no run that
reached them is recorded). They are not deferred sections today (implementer's choice to keep).

**Shared layouts** (ABI; AnyPS5 `SceTypes.hpp` and shadPS4 `aio.h` agree on the first two, rank 5,
independence not known; the third AnyPS5 alone, rank 6):

- result, 16 bytes: `int64_t` return value @0, `uint32_t` state @8, 4 bytes padding.
- request, 0x28 bytes: `int64_t` offset @0, `size_t` byte count @8, buffer pointer @16, result
  pointer @24, `int32_t` descriptor @32, 4 bytes padding.
- scheduling parameter, 20 bytes: `int32_t` window @0, `int32_t` delayed-count limit @4,
  `uint32_t` split enable @8, `uint32_t` split size @12, `uint32_t` split chunk size @16.

**States** a title reads (in a result and from poll / wait): 1 submitted, 2 processing, 3
completed, 4 aborted (shadPS4 names all four, AnyPS5 uses 2 and 3: rank 5 for 2 and 3, rank 6 for
1 and 4). A request's state as reported by poll or wait carries the "reported" bit 0x10000 once it
has been reported before (AnyPS5, rank 6): the first poll or wait of a completed request reads 3,
every later one 0x10003. Ariel only ever shows 3 (and 0x10003).

**Model** (Ariel's design of import-coverage batch 2b, `research/libkernel-spec/batch2.md`; also AnyPS5's): a submit
performs its requests at once on the caller's thread, each as a positioned read or write through
the file layer (`sceKernelPread` / `sceKernelPwrite`, `kernel_file.c`), so the batch is completed
before the submit returns and a title never sees 1, 2 or 4. Any other model (a worker) is a new
proposal, not part of this rewrite.

**`sceKernelAioInitializeImpl`**: answers 0 and changes nothing (AnyPS5, rank 6).

**`sceKernelAioInitializeParam`**: writes three consecutive scheduling-parameter records (60
bytes) at `param`: the first two {window 32, delayed limit 32, split 1, split size 0x100000,
chunk 0x100000}, the third {32, 32, 0, 0, 0} (AnyPS5, rank 6; section 4, item 9). Nothing in
Ariel reads them. A null `param`: the console's answer is unknown (AnyPS5 throws); Ariel writes
nothing and logs a warning line (Ariel's choice; kept).

**Submit (read and write alike).** Answers, in this order:

1. `req` null or `id` null: EFAULT.
2. `size` outside 1..128, or `prio` outside 1..3: EINVAL (AnyPS5, rank 6).
3. Any of the `size` requests with a null result pointer: EFAULT, and no request is performed.
4. All 512 request ids live (or the id counter past INT32_MAX): a named stop (decided, section 4,
   item 7).
5. Otherwise 0: each request, in array order, moves up to its byte count between its buffer and
   its descriptor at its offset; its result gets the byte count moved (0 at end of file for a
   read) or an error code, and state 3. A failing request does not stop the others and does not
   change the call's answer. One id is written to `*id` for the whole batch, after every result
   is written; ids start at 1 and grow by one per batch (AnyPS5, rank 6; test: `id >= 1`).

A failed request's code (decided, section 4, item 8): the file layer's answer unchanged;
`sceKernelPread` / `Pwrite` already answer `0x80020000 | FreeBSD errno` sign-extended to 64 bits,
and that value is the result's return value.

**`sceKernelAioPollRequests`**: `ids` or `states` null: EFAULT; `num` outside 1..128: EINVAL
(AnyPS5, rank 6). Otherwise for each id in order, `states[i]` = its state as defined above, then
the request is marked reported; an id that is not live (never given, or deleted) gives ESRCH
(`0x80020003`) in its slot and marks nothing; the call answers 0.

**`sceKernelAioWaitRequest`**: `state` null: EFAULT. Otherwise the call answers 0 at once, since
nothing is ever in progress. `*state` receives the request's state, and the request is then marked
reported; when no live request has the id, `*state` receives ESRCH and nothing is marked. `usec` may
be null; it is neither read for a timeout nor written (AnyPS5 does not write it either, rank 6). A
wait that could block does not exist in this model.

**`sceKernelAioDeleteRequest`**: `ret` null: EFAULT. Otherwise the id is freed and `*ret` = 0, or
`*ret` = ESRCH when the id is not live; the call answers 0. A deleted id is never live again
(ids are not reused while the counter grows).

Locking: the id table is shared by every title thread (submit, poll, wait, delete may run at once
from different threads); the requests themselves run outside any lock that poll / wait / delete
need. Structure and lock are implementer's choice.

## 4. Constants and decisions

Console or FreeBSD facts (keep): the error values (FreeBSD `sys/errno.h` + `0x80020000`); EV_ADD
0x1, EV_EOF 0x8000, EVFILT_READ −1, EVFILT_WRITE −2 (FreeBSD `sys/event.h`); the kevent and AIO
layouts above; the shutdown `how` values 0/1/2 (FreeBSD `sys/socket.h`).

**Decided 2026-12-20 by the main session** (each item had no console source, or the old answer
was only AnyPS5's; the item numbers are the ones the rest of this file cites):

1. **`FD_REPOLL_US`** (the core's wait wakes this often while a descriptor event is enabled, so
   readiness that no producer signals is seen). AnyPS5's tuning constant was copied; it is not a
   console fact (FreeBSD's kqueue is woken by the descriptor itself). **Decided: Ariel's own
   value, chosen by the implementer and written next to the macro with its own derivation** (for
   example from the frame budget: at 60 Hz a frame is 16.7 ms, so a period well under 1/10 of a
   frame keeps the added latency out of a title's per-frame check, against that many wake-ups per
   second per blocked waiter). The macro must be named `FD_REPOLL_US` (unsigned, microseconds):
   the core's `k_WaitEqueue` uses that name. A host `poll` / `epoll` wake instead is in
   `docs/OPTIMIZATION-BACKLOG.md` (not this step).
2. **The stop scope** (which kinds stop): **decided: as in section 3.1.**
3. **A pipe's write end for WRITE** (FreeBSD defines it, section 3.1): **decided: not now; a
   named stop if a title asks.**
4. **A descriptor that is not open, with `size > 1`**: **decided: EBADF, as FreeBSD** (it looks
   the descriptor up before any filter logic; rank 3 over AnyPS5's rank 6, which stopped first).
   So: an open unsupported kind stops; `size > 1` on an open socket or file stops; a descriptor
   that is not open answers EBADF whatever `size` is.
5. **`fflags` at EV_EOF on a socket**: **decided: the socket's pending error as a FreeBSD errno
   (`bsd_errno`, `kernel_file.c`), 0 when there is none**, as FreeBSD's `filt_soread` /
   `filt_sowrite`. A pending socket error without EOF makes READ and WRITE ready without EV_EOF,
   as FreeBSD (the old code set EV_EOF on any host error report: AnyPS5's choice, dropped).
6. **Listener count the host cannot measure** (Linux AF_UNIX): **decided: the real number of
   connections waiting**, as FreeBSD's `so_qlen` (2 in the test). How the host count is obtained
   is implementer's choice; if a family truly offers no way, record it in the file and in this
   spec as a deviation (ready stays correct).
7. **The AIO id limit**: AnyPS5 keeps 511 live ids, shadPS4 names 512 (`ORBIS_KERNEL_AIO_MAX_QUEUES`);
   no console source for the limit or for the answer when full. **Decided: 512 live ids; a
   submit when all 512 are live is a named stop** (Ariel's rule: no invented code); the id
   counter passing INT32_MAX is a named stop too.
8. **A failed request's code**: **decided: the file layer's own code passed through unchanged**
   (whatever `sceKernelPread` / `sceKernelPwrite` answered, as FreeBSD's `aio_return` reports the
   I/O's own error), not AnyPS5's filter to four codes plus EIO.
9. **InitializeParam's values** (32, 32, 1, 1 MiB, 1 MiB; the third record without split) and
   the limits 1..128 requests, 1..128 ids, priority 1..3: **decided: kept as single-emulator
   facts** (AnyPS5, rank 6), cited as such in the new file.
10. **`size` on the console**: **decided: what title F passes (1) is accepted; no meaning is
    assumed beyond the facts of section 3.1** (0 and 1 accepted everywhere, any size on a pipe's
    read end, `size > 1` on a socket or file a named stop).
11. **`data` on a datagram socket's READ event**: **decided: Linux's answer, the size of the next
    datagram** (FIONREAD), **recorded as a deviation from FreeBSD** (whose `filt_soread` counts
    the whole receive buffer). The new file says so next to that code.

## 5. Internal contract

**Exported symbols other Ariel files use** (`process.h:242-247`; signatures must not change):

- `void ariel_equeue_descriptor_closed(int fd)`: the descriptor's READ and WRITE events leave
  every live queue (user events and other filters with the same ident stay), and its
  shut-for-reading mark is cleared. Called by `kernel_file.c` `do_close` before the host `close`
  (line 691), by `ariel_fcntl`'s `F_DUP2FD` case (`kernel_socket.c` line 1219) on the target only after the
  host `dup2` succeeded, by `libc_stdio.c` `fclose` / `freopen` with a path (380,
  411) while the descriptor is still open; a second call for the same number is harmless.
  Semantics: FreeBSD `kern_event.c` `knote_fdclose` (drops every knote on the descriptor, rank 3).
  May be called from any title thread, with no queue lock held, any fd value (negative or huge
  ones do nothing).
- `void ariel_equeue_receive_shut(int fd)`: called by `kernel_socket.c` `ariel_shutdown` (562)
  after the host accepted SHUT_RD or SHUT_RDWR; afterwards that socket's READ readiness follows
  the "shut for reading" rule of 3.1 until `ariel_equeue_descriptor_closed(fd)`. Any thread, no
  lock held. The test calls both directly.
- The seven AIO exports and the two add exports: only through `nid_table.c` and the tests.

**What the descriptor part gets from the clean core** (in the same file, above the cut):

- `static int eq_add(uint64_t eq, uintptr_t ident, int16_t filter, uint16_t flags, void *udata,
  unsigned opts, bool (*ready)(struct kevent_ps5 *ev))` (forward-declared near
  `ariel_equeue_add_opts`): EBADF for a queue that is not live, ENOMEM, else adds or replaces the
  (ident, filter) event with `flags | EV_ADD`, `fflags` 0, `data` 0, the `udata`, and, when
  `ready` is not NULL, wakes the queue's waiters. Pass `opts` 0.
- The readiness callback contract (the core's `collect` and `has_descriptor_event`): for each
  enabled event with a non-NULL callback, every wait calls it with that queue's mutex held and the
  event's record; the callback answers whether the event is ready now and may write the record's
  `data`, `flags` (only the EV_EOF bit) and `fflags`; a ready event is copied to the title as the
  record stands. The callback must not block, must not call any `ariel_equeue_*` or `sce*` queue
  function, must not take `g_reg` (lock order is `g_reg` then a queue's mutex), and may call
  `ariel_stop` only for a condition no console answer exists for. While any such event is enabled
  the wait wakes every `FD_REPOLL_US` microseconds.
- The core's registry (`g_reg`, `g_queues`, `struct equeue`, `struct eq_event`) is the clean
  core's; `ariel_equeue_descriptor_closed` needs to visit every queue, so it may use them under
  the lock order above (implementer's choice how).
- The clock seam: the file poisons raw time and wait calls (`#pragma GCC poison` list near the
  top); the descriptor part needs none of them (its host queries do not block).
- The socket `fflags` (section 4, item 5) needs `bsd_errno` (`int bsd_errno(int linux_errno)`,
  `kernel_file.c`); `test_equeue` links only `kernel_equeue.c`, so anything from another file must
  be declared weak or kept out of that test's link (check `system/Makefile` line 191-192; adding a
  file to that rule is allowed).

**AIO** uses only `sceKernelPread` / `sceKernelPwrite` (`kernel_file.c`, prototypes kept in the
file) and `process.h` (`ARIEL_CALL*`, `ariel_stop`). Its globals are its own.

## 6. Tests

`make -C system check` builds `test_equeue` (Makefile 191-192), `test_files` (121-122), `test_stdio`.

**Stand as requirements** (behaviour from FreeBSD, the core, or a rank-5/6 console fact restated
above; re-cite their comments to this file or FreeBSD instead of AnyPS5 line numbers):

- `test_equeue` `descriptor_events()`: the pipe sequence (empty ETIMEDOUT; data 3, ident, filter
  −1, udata, flags 0x1; drained ETIMEDOUT; woken by a write within the wait; writer gone data 1 +
  EV_EOF, then data 0 + EV_EOF; delete, delete again ENOENT, with their controls); the file
  sequence (data 8; at the end ETIMEDOUT; woken by an append, data 3; past the end ready with
  data −7, now cited to `filt_vfsread`; write ready with data 0 and its control; deletes; a closed
  descriptor's event gone, EBADF on add; bad queue EBADF); TCP (listener data 1 with one
  connection; client WRITE data > 0 and its control; accepted data 6 no EV_EOF; drained; shut for
  reading data 0 + EV_EOF and its control, now cited to `sorflush`; peer closed data 0 + EV_EOF
  and its control); the blocked waiter woken by an add; the stops for `/dev/null`, a pipe's write
  end (READ and WRITE), descriptor 0, `size 64` on a socket and on a file (READ and WRITE); "size 1
  on a file answers", "size 64 on a pipe's read end answers" and the control "a supported add ends
  in a stop".
- `test_files`: the close, dup2 (onto itself, refused by the host) and shutdown wiring checks with
  their controls; the AIO block (submit two reads, data, offset, state 3, poll 3 and an unknown
  id's ESRCH, wait 0x10003, delete then ESRCH, bad descriptor EBADF in the result with the call 0,
  priority 4 EINVAL, 129 requests EINVAL, null result EFAULT).
- `test_stdio`: `fclose` / `freopen` hand the descriptor to the hook while open (a stand-in).

**Pin AnyPS5-only behaviour; rewrite from this spec**:

- `test_equeue` comment block above `descriptor_events` ("the expected answers are AnyPS5
  5e58891 core/libs/tests/GuestSocketEvents.cpp's") and the per-check line references to
  `GuestSocketEvents.cpp`, `Equeue.cpp`, `Udp.cpp`: replace by FreeBSD / this file.
- "unix: data 1, the reference's fallback" and its control "a local listener answers its two
  connections": rewrite per section 4, item 6: the expectation is 2 (FreeBSD's count), the
  control a wrong answer of 1.
- "stop: low watermark on a closed fd, before EBADF": per section 4, item 4 the add answers
  EBADF (the child exits 0, printing `0x80020009`), no stop; add a control that wants the stop.
- "aio 129 requests EINVAL" etc. stand; nothing in the AIO block pinned the 511 limit or the EIO
  filter, so no AIO check is rewritten.
- "stop: read event on descriptor 0, a host stream (:289)": keep the check, re-cite it to Ariel's
  choice (section 3.1).

**Missing, to add with the rewrite**: a control in the AIO block (it has none of its own; for
example a check that wants 3 from the second report of the same id must fail); a write-commands
submit (bytes reach the file at the offset); InitializeParam's three records; the id limit (item
7: 512 submits without delete answer 0, the 513th stops, in a child that must exit with
`ariel_stop`'s status); a failed request's code passed through (item 8: an error other than the
old four, for example a read from a socket descriptor or a directory as the file layer answers
it, appears unchanged in the result); `fflags` 0 at a clean peer close (item 5; a pending-error
case only if the host can produce one deterministically); a datagram socket READ event (title F's
case, item 11: ready with two datagrams queued, `data` the first one's size, ETIMEDOUT when
empty).

## 7. Step 2: the implementer's choices (2026-12-20)

- `FD_REPOLL_US` 1000 (derivation next to the macro: under a tenth of a 60 Hz frame).
- The add looks the queue up first (EBADF), then the descriptor, as FreeBSD's `kevent` looks the
  kqueue up before it registers a change; an unsupported kind with a dead queue answers EBADF.
- The shut-for-reading mark is socket-wide (keyed by the host inode; it moves to another descriptor
  of the socket when the marked one closes, found through `/proc/self/fd`).
- Listener counts: TCP through `TCP_INFO` (`tcpi_unacked` on a listener), AF_UNIX through
  `sock_diag(7)` (`UDIAG_SHOW_RQLEN`). When the host cannot count (the board image's kernel has
  no `CONFIG_UNIX_DIAG` / `CONFIG_INET_DIAG`, or another family), readiness stays correct from
  `poll` (POLLIN on a listener with a connection to accept) and `data` is 1 when ready, the lowest
  count known true: a recorded gap, logged once per run (review fix, 2026-12-20).
- `FD_REPOLL_US`'s cost (about 5 us per wake-up, under 1 % of one core) is an estimate, not measured.
- Deviations recorded in the file: Linux has no non-destructive read of a socket's pending error,
  so the error is read (`SO_ERROR`, which clears it) only when EV_EOF is reported with POLLERR, and
  the title's next call on that socket no longer sees it; a non-TCP socket shut for writing only is
  not seen as EV_EOF on its WRITE event (it stays ready).
- AIO: a fixed table of 512 live ids; poll, wait and delete scan it under one mutex.
