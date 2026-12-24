# Title E's libkernel lot 2 (2026-11-23)

Part III import coverage, track `title-e`. Seven libkernel functions title E imports and nothing
supplied, plus one error-code fix in `mprotect` (`posix-title-e.md`, "Open" 3). Claims held by the
track: the seven NIDs below and `YQOfxL4QfeU` (`mprotect`).

Source: AnyPS5 5e58891 (evidence level 3, read, not copied; paths under `core/libs/prx/libkernel/`
unless said, its tests under `core/libs/tests/`). Nothing was measured on a PS5 by this project, and
title E's call sites were not read: the rows follow the reference, not the title. No board run.

## The rows

| Function | NID | Ariel | Test |
|---|---|---|---|
| `sceKernelAddReadEvent` | `VHCS3rCd0PM` | `system/libs/kernel_equeue.c` | `test_equeue`, `test_files` |
| `sceKernelAddWriteEvent` | `R-tyYMpYaxY` | `kernel_equeue.c` | `test_equeue`, `test_files` |
| `sceKernelDeleteReadEvent` | `JxJ4tfgKlXA` | `kernel_equeue.c` | `test_equeue`, `test_files` |
| `sceKernelDeleteWriteEvent` | `cBGTk8S92XM` | `kernel_equeue.c` | `test_equeue`, `test_files` |
| `sceKernelGetEventUserData` | `vz+pg2zdopI` | `kernel_equeue.c` | `test_equeue` |
| `sceKernelSync` | `uvT2iYBBnkY` | `system/libs/kernel_file.c` | `test_files` |
| `sceKernelCheckReachability` | `uWyW3v98sU4` | `kernel_file.c` | `test_files` |
| `mprotect` (fix) | `YQOfxL4QfeU` | `system/libs/kernel_direct.c` | `test_kmem` case 9 |

Rows in `system/libs/nid_table.c` (library `libkernel`) and `system/libs/nid_names.tsv`; each NID
is the hash of its name (`check_nids.py`, `test_nid`).

## Read and write events

**Reference.** `Equeue/Equeue.cpp:894-913` (`AddDescriptorEvent`), `:915-929` (the four entry
points), helpers `:20-70` (`UnreadFileBytes`, `RegularFile`, `FileEvent`), `:933-958`
(`EqueueDescriptorEvent`), readiness `Socket/src/Udp.cpp:1207-1281` (`Ready`, `PipeReadState`).

- The kind of descriptor decides the event: a socket; the read end of a pipe (read events only); a
  regular file. Descriptors 0-2 open at the start are the host's streams and none of these
  (`File/src/HostStreams.cpp:19-37`).
- Order of the checks (`:900-910`): an open descriptor of another kind is `NotImplemented` (`:901`);
  a low watermark (`size > 1`) on anything but a pipe is `NotImplemented` (`:904`); a descriptor of
  no kind (closed) is EBADF; a bad queue EBADF (`EqueueAddEvent`, `:666-672`).
- The event: ident the descriptor, filter READ -1 / WRITE -2 (`Equeue.hpp:21-22`), flags EV_ADD,
  the given udata; level-triggered (reset after each report and asked again, `:955-957`).
- Readiness and `data`: a regular file is readable unless no byte is left past the position
  (only 0 is refused, `:59-62`: a position past the end is readable with a negative count), data
  that count; always writable, data 0 (`:52-55`). A pipe's read end is readable with bytes queued or the
  writer gone, data the bytes, EV_EOF 0x8000 (`Equeue.hpp:41`) when the writer is gone. A socket:
  shut for reading by the title (`shutdown` SHUT_RD / SHUT_RDWR sets `receiveShut`, `:1904`) and
  not listening, readable at once with data 0 and EV_EOF (`:1220-1224`); else by poll; EV_EOF on a
  hang-up or an error; a read's data the bytes queued (`FIONREAD`) or, on a listener, the
  connections waiting (`TCP_INFO.tcpi_unacked`; 1 when TCP_INFO cannot say, `:1195-1205`); a
  write's data the send buffer less what is queued (`SO_SNDBUF`, `SIOCOUTQ`).
- Delete: EBADF for a bad queue, ENOENT when (fd, filter) is not in the queue (`:682-688`,
  `KernelEqueuePrivate::DeleteEvent` `:608-620`).
- A closed descriptor's READ / WRITE events leave every queue (`RemoveDescriptorEvents`,
  `:630-648`): from close before the host's close (`File/src/Stdio.cpp:955-975`, `:964`, a line
  shared by both host branches); from dup2 only after the host's dup2 succeeded (the Linux branch,
  `:1066-1084`: a failed dup2 returns at `:1074`, the events go at `:1077`; `:1047` is the Windows
  branch, which drops them first); and from a stream's close: `fclose` and `freopen` with a
  path drop the stream's descriptor's events before closing it, standard streams too (libc's
  `ClosingDescriptor`, `libc/include/FileStream.hpp:300, 479-481`, registered by
  `File/src/Open.cpp:363-385`).
- A pipe the host cannot query (`poll` or `FIONREAD` failing) throws (`Udp.cpp:1275-1276`); a
  descriptor that is no longer the read end of a pipe is not ready (`:1272`).
- The reference's tests: `GuestSocketEvents.cpp:31-76` (pipe), `:78-120` (file), `:183-295`
  (sockets).

**Ariel.** The title's descriptors are the host's (`kernel_file.c`, `kernel_socket.c`), so the kind
comes from the host descriptor (`fstat`, `fcntl(F_GETFL)`) and the readiness from non-blocking host
calls (`fstat` + `lseek`, `poll`, `FIONREAD`, `getsockopt`, `SIOCOUTQ`) made at every
`sceKernelWaitEqueue`, under the queue's lock. A queue that holds a descriptor event wakes every
1 ms to ask again (the reference's `FileRepollNs`, `Equeue.cpp:18`); adding one wakes a waiter
already blocked (`GuestSocketEvents.cpp:270-279`). `sceKernelClose` calls
`ariel_equeue_descriptor_closed` before the host's `close`, as the reference orders it (so a
number the host hands out again at once cannot lose an event just added for it); `fcntl(F_DUP2FD)`
calls it on the target only after the host's `dup2` succeeded, as the reference's Linux branch
does, so a refused dup2 keeps the target's events. It drops the descriptor's READ / WRITE events
from every queue and its "shut for reading" mark.
`shutdown` (`kernel_socket.c`) with SHUT_RD or SHUT_RDWR, once the host accepted it, sets that
mark (`ariel_equeue_receive_shut`, a byte per descriptor in `kernel_equeue.c`). `fclose` and
`freopen` with a path (`libc_stdio.c`) call `ariel_equeue_descriptor_closed` before the stream's
close, as `ClosingDescriptor` does (the descriptor's own close then calls it again, harmless).
Descriptors 0-2 are treated as the host's streams whenever they are open.

**Stops** (the reference does not support these either; `ariel_stop`, the run ends naming them):

- `sceKernelAddReadEvent: descriptor N is neither a socket, the read end of a pipe nor a regular
  file (not supported yet)` (`Equeue.cpp:901`); the write form says "neither a socket nor a regular
  file". Seen in the test for a character device (`/dev/null`), a pipe's write end, descriptor 0.
- `sceKernelAdd{Read,Write}Event: descriptor N with a low watermark of S bytes (not supported yet)`
  (`Equeue.cpp:904`): `size > 1` on a socket or a file; the stop comes before EBADF, as in the
  reference.
- `kevent: querying pipe descriptor N failed (Linux errno E; AnyPS5 Udp.cpp:1275-1276 throws; not
  supported)`: at a wait, `poll` or `FIONREAD` failed on a descriptor that is still the read end
  of a pipe. Untested: neither call fails on a valid pipe descriptor (`poll` only on EINTR / ENOMEM,
  `FIONREAD` never on a pipe), and the descriptor is checked to be one just before, so no test can
  make it happen deterministically.

## sceKernelGetEventUserData

**Reference.** `Equeue/src/EventAccessors.cpp:43-45`: the event's `udata`; a null event throws
(`:10-14`; `GuestEqueueEvents.cpp:550`, `RejectsNull`). **Ariel**: `udata`; a null event is a
named stop, `sceKernelGetEventUserData: a null event (the reference throws, AnyPS5
EventAccessors.cpp:10-14; not supported)`: no source gives the console's answer.

## sceKernelSync

**Reference.** `System/src/Process.cpp:984-986` calls `SyncWrittenPaths` (`libc/src/General.cpp:
765-801`): every path the title wrote since the last sync, and its changed parents, are flushed to
disk. No result. **Ariel**: the title's files are host files, so the host's `sync(2)` writes them
(and every other filesystem's dirty data). No result.

## sceKernelCheckReachability

**Reference.** `File/src/Stdio.cpp:1369-1387`: null EINVAL; an unreadable path EFAULT; "" ENOENT;
a path longer than 255 bytes ENAMETOOLONG; then `ResolvePathError` (`libc/include/
FilesystemError.hpp:109-118`, its errno table `:11-28`, anything else EIO 5) over `Resolve`
(`libc/src/General.cpp:389-430`), whose own errors are: a ".." after a prefix, or a final ".",
needs that prefix to be a directory (`RequireHostDirectory`, `:357-375`, called at `:419`, `:425`:
the prefix's status error, else ENOTDIR); a trailing slash on an existing non-directory is ENOTDIR
(`RejectNonDirectory`, `:376-383`, at `:428`); a blocked mount ENOENT (`:307`); a path of 1024
bytes or a name over 255 ENAMETOOLONG (`:392-401`, already covered by the 255-byte check). Then
`std::filesystem::exists(native, error)`, the overload that never throws: 0 when it exists, else
ENOENT, whatever stat would answer (a file's child, EACCES, ELOOP); no stop is needed. Tests:
`GuestFilesystem.cpp:141` inside `checkInvalid` with its cases at `:173-175` (parent traversal:
"missing/.." ENOENT, "file/.." and "file/child/../.." ENOTDIR), `:289-302` and `:322`, `:540-542`
(created, then unlinked: 0, then ENOENT), `:780`, `:1505` ("" ENOENT);
`GuestKernelAppArchive.cpp:412-413` (`/app0` file 0, missing ENOENT).

**Ariel**: the three checks; the walk of `Resolve` over the guest names, each prefix checked with
`do_stat` (the resolver `sceKernelStat` uses: mounts, `/app0`'s case-insensitive match, the sandbox
alias), its error through the reference's table; then `do_stat` of the path as that walk made it
(`exists()` runs on `Resolve`'s result: ".." taken by name, `General.cpp:418-421`, a ".." above
the root dropped, a relative path from the working directory, "/" in Ariel as `getcwd` answers):
0, or ENOENT for any failure. So "/app0/../app0/Data/Level0.txt" is 0 here while `sceKernelStat`
refuses it (its resolver keeps "..": not changed, it is shared with the other file calls). Nothing is opened for reading. The reference's app-archive case (`AppArchiveOnly`, `Stdio.cpp:1378`,
0 for a file only in the package) has no counterpart: Ariel's `/app0` is a host folder.

## mprotect

**Reference.** `DirectMemory/PosixMemory.cpp:275-295`: len 0 is 0; a null address or an overflow
EINVAL; a host refusal with EACCES or EPERM is EACCES 13 (`:288-290`); any other refusal EINVAL.

**Ariel** (before: EINVAL for every refusal): `sceKernelMprotect` and `mprotect` share one
internal function that also hands back the host's errno of a refusal (not a `__thread`: the
loader's only TLS is the title's block, `make check`'s TLS rule); `mprotect` answers EACCES 13 for
a host EACCES / EPERM, EINVAL otherwise.
`sceKernelMprotect`'s own answer is unchanged (EINVAL).

## Tests and their controls

`make -C system check`, 2026-11-23: every test passed (see the report of the step).

- `test_equeue`, `descriptor_events()`: the reference's pipe, file and socket sequences
  (data, udata, flags, EV_EOF, ETIMEDOUT when not ready, woken by a write / append from another
  thread, a waiter woken by an add, delete and ENOENT, a closed descriptor's events gone, EBADF);
  a position past the end (data -7), a socket shut for reading with bytes queued (data 0,
  EV_EOF), a local (AF_UNIX) listener TCP_INFO cannot measure (data 1 with two connections
  waiting); the eight stops, each in a child that must exit with `ariel_stop`'s status 9; two
  adds the reference accepts must not stop. `GetEventUserData` on a user event and on a
  descriptor event; a null event in a child must exit 9. Controls (each a wrong expectation that
  must fail): GetEventUserData answering the data field (the pipe event's data 3 differs from its
  udata); a valid event to GetEventUserData ending in a stop; a drained pipe reported readable; a
  read event at the end of the file reported; a position past the end not ready; a file's write
  data as its size; a socket's write data 0; DeleteRead / DeleteWriteEvent of an added event
  answering ENOENT and of a deleted one answering 0; the shut socket answering its queued bytes;
  the local listener answering its 2 connections; the peer's close without EV_EOF; a supported
  add ending in a stop.
- `test_files`: CheckReachability on `/app0` (exact, case-insensitive, a folder, missing), a
  file's child ENOENT (control: stat's ENOTDIR must fail, while stat itself answers ENOTDIR
  there), "missing/.." ENOENT, "file/..", "file/child/../..", "file/." and "file/" ENOTDIR,
  "missing/" ENOENT, "folder/../folder/file" and "folder/" 0, an unmounted prefix, "", null, 256
  against 255 bytes, a `/data` file created then unlinked; control: a missing file answered as
  reachable must fail; a 256-byte path is
  ENOENT for stat, so ENAMETOOLONG is the 255-byte rule's. `sceKernelSync`: the link wraps
  `sync` (`-Wl,--wrap=sync`) and the count must rise by one; control: a stat counted as a sync
  must fail. Close wiring: `sceKernelClose` drops the descriptor's read and write events (ENOENT
  after), while another open descriptor's event still deletes (0); control: the closed one's event
  deleting must fail. dup2 wiring: `fcntl(F_DUP2FD)` onto a watched descriptor drops its event;
  onto itself keeps it (control: dropped must fail); a dup2 the host refuses (in a child, the
  target's number at the descriptor limit: EBADF) keeps the target's event (control: gone must
  fail). Shutdown wiring: `shutdown(SHUT_RD)` on a
  socket pair end with 4 bytes queued turns its read event into data 0 + EV_EOF (control: 4 must
  fail).
- `test_stdio`: `fclose` and `freopen` with a path hand the stream's descriptor to
  `ariel_equeue_descriptor_closed` while it is still open (a stand-in records the call); control
  6: a stream left open (an `fflush`) drops nothing.
- `test_kmem` case 9: a shared map of a file opened read only, asked to write: `mprotect` -1,
  errno 13; read only accepted; an unmapped range -1, errno 22; null 22; len 0 is 0. Control: the
  host refuses that input with EACCES itself, and `sceKernelMprotect` answers EINVAL for it, the
  code the old `mprotect` turned into errno 22.

## Open

1. No run of title E yet: which of these it reaches, with what descriptors and sizes, is not
   known.
2. The 1 ms repoll of a queue holding a descriptor event is the reference's cost, not the
   console's (FreeBSD's kqueue is woken by the descriptor itself); a host `poll` / `epoll` on the
   descriptors would wake at once (`docs/OPTIMIZATION-BACKLOG.md`).
3. Closed 2026-11-23 (review of the 2026-11-23 commit): a socket shut for reading answers data 0 with EV_EOF as
   the reference does. The mark is per descriptor: a `dup` of a shut socket is not marked (the
   reference's mark is on the socket, `Udp.cpp:1904-1910`, its aliases too), and a `shutdown` the
   host refuses sets no mark (the reference marks an unconnected or already shut one, `:1903`).
4. An unreadable path pointer faults in `sceKernelCheckReachability` (as in `sceKernelStat`);
   the reference answers EFAULT (`GuestKernelSys.cpp:388`).
5. Descriptors 0-2 count as host streams whenever open; the reference counts only those open at
   its start.
6. `sceKernelSync` flushes every host filesystem, more than the title wrote.
7. The other event accessors (`sceKernelGetEventData`, `GetEventId`, `GetEventFilter`) answer 0
   for a null event (Ariel's null rule of 2026-11-07, `sync.md`); the reference throws for them
   too (`EventAccessors.cpp:10-14`). Kept as they are; to be decided.
8. CheckReachability resolves ".." by name and a relative path from "/" (`General.cpp:409,
   418-421`), as the reference; Ariel's other path calls (stat, open, ...) keep ".." to their
   resolver (which refuses a climb out of a mount) and answer ENOENT for a relative path. Changing
   that shared resolution is outside this step.
9. The pipe-query stop is untested (see "Stops").
