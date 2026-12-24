# libSceNet specification: class B steps 4 to 6: the socket record, the socket abort, byte order

Part of [the libSceNet specification](../libSceNet-spec.md).

## Class B, step 4: a socket's record (2026-11-15)

`sceNetGetSockInfo(int s, SceNetSockInfo *info, int n, int flags)` (A's
`Il2cppUserAssemblies.prx`, C's `eboot.bin`). Code: `system/libs/net.c` (end of file).

**What the titles read** (method of the session of 2026-11-13: the flat image by the `PT_LOAD`
segments with `ps5scan.Elf`, the relocation of NID `hLuXdjHnhiI` to its GOT slot, the PLT stub
that jumps through it, the direct calls to the stub). Each title has one call:
- A (`+0x29855e`): inside A's own `ioctl` for `FIONREAD` (`0x4004667f`, FreeBSD's
  `_IOR('f', 127, int)`): `sceNetGetSockInfo(fd, &record, 1, 0)` into a 0xA0-byte stack buffer;
  an answer of 0 or less gives -1, else the int at `+0x2c` is the ioctl's answer.
- C (`+0x8dccee`): a bytes-waiting check on a socket object (`fd` at object `+0x38`): the same
  call, an answer below 0 gives false, else the int at `+0x2c` is stored and "not zero" returned.
- Both pass `n` 1 and `flags` 0, `s` 0 or above, and read only `+0x2c`, the receive queue. No
  title lists the sockets or reads the name, pid, state or policy.

| Item | Answer | Source |
|---|---|---|
| Record | 0xA0 bytes: name[32], pid, s (`0x24`), type, policy, priority (bytes), receive and send queues (`0x2c`, `0x30`), local / remote address (`0x34`, `0x38`), ports and virtual ports (`0x3c`..), state, flags, six rates, the two buffer sizes (`0x64`, `0x68`), drops, waits | AnyPS5 `5e58891` `Export.cpp:2244-2277` (its `static_assert`), level 3 |
| Written | s; the type; the addresses and ports as the kernel keeps them (network order); flags SELF `0x1`, NONBLOCK `0x200000` for a non-blocking socket; the buffer sizes libkernel's `getsockopt` reads; the receive queue | `Export.cpp:2317-2355` |
| Priority | `0x10` | obSCEne, measured on a PS5 (12.40) on UDP sockets, new ones and bound ones, and on new TCP sockets (AnyPS5's note `:102`; level 4) |
| Receive queue, stream | the bytes waiting (`FIONREAD`) | `Export.cpp:2347-2350`; FreeBSD's `so_rcv` count |
| Receive queue, datagram | empty: 0; one or more datagrams: **stops, named** | on a PS4 Pro (10.71) every datagram waiting adds 16 bytes to its own payload in the count, the rule of FreeBSD 11.4's receive buffer (note `:107`); the board's kernel gives only the first datagram's size, so the sum cannot be made |
| Order | flags other than `0x40` EINVAL; `s` below 0 stops; a null info EINVAL; `n` 0 answers 0 with nothing written; `n` below 0 EINVAL; no open socket EBADF; a family other than AF_INET EAFNOSUPPORT; then 1 | `Export.cpp:2366-2390`; `n` 0: the PS4 Pro (note `:107`; AnyPS5 says EINVAL) |

- **Zero, no source** (AnyPS5's answer; not read by A or C): the name (the console's is
  probably `sceNetSocket`'s label, not measured), pid (the PS4 Pro gave `0x87`), policy, state
  (the PS4 Pro gave 2 for a bound UDP socket), send queue, virtual ports, rates, drops, waits.
- **Stops, named**: `s` below 0 (the list of the process's sockets: no title asks, and the board
  resolver's own sockets share the descriptor table, so the list would not be the title's), a
  listening stream socket (the board answers `FIONREAD` there with EINVAL; the console's queue is
  not known), a datagram queued (above).
- **Deviations**: the buffer sizes are the board kernel's (Linux reports twice a size that was
  set; the console's FreeBSD reports the size), as AnyPS5 reports its host's; `0x40` (sockets in
  TIME_WAIT, SharpProspero's name) adds nothing for one socket; an IPv6 socket answers
  EAFNOSUPPORT, as AnyPS5 does (shadPS4 describes it with zero addresses).
- Test (`test_net` 521 -> 557, below). Unbound 194 -> 193 (A 136, C 128; class B 88 -> 87;
  `private/coverage/unbound38.tsv`). Not seen on the board.
- **Left in libSceNet** (5): `sceNetSocketAbort` (A), the four unnamed NIDs.

## Class B, step 5 (read, proposed): the socket abort (2026-11-15)

`sceNetSocketAbort(int s, int flags)` (A's `PSN.prx`). A calls it once (`+0x1fea5`, a plug-in
entry point at `+0x1fe60`): `sceNetSocketAbort(fd, 0)`, the answer ignored, then
`sceNetSocketClose(fd)` at once. The sources disagree on what an abort does: shadPS4 `811bfcd`
(`src/core/net/guest_net.cpp:1028-1079`) wakes only the calls blocked on the socket, with EINTR,
keeps the socket and its data, and answers ENOTBLK when nothing is blocked; AnyPS5 `5e58891`
(`Export.cpp:1324-1341`) shuts the host socket down and answers 0. Following shadPS4 changes how
Ariel waits (every blocking call waits in the board's kernel today), so it is proposed:
`sdk/PROPOSAL-net-abort.md` (facts, options, what A does), approved 2026-11-15 (1A, 2A, 3A, 4A).

**Step 1 done (2026-11-15): the interruptible wait** (`system/libs/kernel_socket.c`, "the wait of
a blocking call"). The eight blocking calls (receive, send, `recvfrom`, `sendto`, `recvmsg`,
`sendmsg`, `accept`, `connect`), from libSceNet or libkernel, on a blocking socket: registered on
the socket (by descriptor and inode), tried with `MSG_DONTWAIT`, then a `ppoll` on the socket and
an `eventfd` made only when the call waits; `ariel_socket_wake(d)` ends every wait on `d` with
EINTR (`0x80410104` from libSceNet). The rules are FreeBSD 11's (release/11.0.0):

| Rule | Source |
|---|---|
| Receive / send: the socket's `SO_RCVTIMEO` / `SO_SNDTIMEO` per sleep, then EAGAIN | `sys/kern/uipc_sockbuf.c:259-267` (`sbwait` sleeps `sb_timeo`) |
| `accept`, `connect`: no timeout (Linux applied the socket's timeouts there until now) | `sys/kern/uipc_syscalls.c:375-376`, `:577-578` (`msleep` with 0) |
| Cut short or timed out after moving bytes: the count | `uipc_syscalls.c:850`, `:1045` (`kern_sendit`, `kern_recvit`) |
| An interrupted connect goes on: the socket stays connecting, the next connect EALREADY | `uipc_syscalls.c:552-554`, `:593-596` |
| A blocking stream send sends all; MSG_WAITALL on a stream receive fills the buffer or stops at the end | `sosend_generic`, `soreceive_generic` (`uipc_socket.c`) |

`0x1109` (the connect timeout) keeps its total time, measured on a PS5 (above). Not
interruptible: `read` / `write` on a socket (`kernel_file.c`); an `accept` that loses a
connection to another thread's accept between the `ppoll` and the call. A host signal during a
wait does not end it. MSG_WAITALL with MSG_PEEK on a blocking stream, and MSG_WAITALL in
`recvmsg` on one, stop named. Not seen on the board.

**Step 2 done (2026-11-15): `sceNetSocketAbort`** (`system/libs/net.c`, after the epoll):

| Case | Answer | Source |
|---|---|---|
| Not an open socket (a closed descriptor, a file, -1) | EBADF `0x80410109` | shadPS4 `guest_net.cpp:1029-1031` |
| Calls blocked on the socket | each ends with EINTR (`0x80410104`); the abort answers 0; the socket, its connection and its queued data stay | `:24-25`, `:1056-1058` |
| Nothing blocked | ENOTBLK `0x8041010F` (errno 15), the socket untouched | `:1074-1077` ("PS4 behaviour", not measured) |
| Flags other than 0 | **stop, named** (shadPS4's preservation flags 0x1 / 0x2 / 0x4, `net_types.h:68-71`; no title passes them) | 3A |
| The socket in an epoll of Ariel's that a thread waits on | **stop, named** (shadPS4 reports a hang-up to that wait, `:1031-1054`) | 4A |

Which epolls hold the socket is read from the kernel's own list (`/proc/self/fdinfo` of each
waited-on epoll, "tfd ... ino", Linux v6.12 `fs/eventpoll.c:1053-1058`): no table of Ariel's.
A call that has not yet registered its wait when the abort comes is not woken (ENOTBLK), as in
shadPS4, where the call registers on entry. Title A's sequence (Abort, then SocketClose) closes
with 0 and its blocked receive ends with EINTR. Test (`test_net` 606 -> 634, below). Unbound
193 -> 192 (A 135; class B 87 -> 86; `private/coverage/unbound39.tsv`). Not seen on the board (no
run has reached A's call).
- **Left in libSceNet** (4): the four unnamed NIDs (step 6).
Found on the way: the unnamed NID `iWQWrwiSt8A` is called in A's `PSN.prx` (`+0x1fd8b`) just
before a `sceNetBind`, and its 16-bit answer is stored at `+8` of the address, the virtual port
(`sin_vport`, network order) of shadPS4's `OrbisNetSockaddrIn`
(`src/core/libraries/net/net_types.h:136-143`). It looks like a byte-order call, but that is a
guess until a name is found (item d of the step). Named in step 6: it is `sceNetHtons`.

## Class B, step 6: byte order (2026-11-15)

The four unnamed NIDs are the byte-order calls. Names: shadPS4 `811bfcd`
`src/core/libraries/net/net.cpp:2968-2986` registers them, and each NID is the hash of its name
(`tools/ps5scan` `nid()`, checked here): `9T2pDF2Ryqg` `sceNetHtonl` (C), `iWQWrwiSt8A`
`sceNetHtons` (A, C), `pQGpHYopAIY` `sceNetNtohl` (C), `Rbvt+5Y2iEw` `sceNetNtohs` (A, C).
`tools/coverage.py --candidates` had missed them: AnyPS5 spells them with a suffix after the
console's name (`sceNetHtons_nid_postfix`, its `core/libs/nid/include/nid/NidPatcherUtils.hpp`),
and the whole identifier was hashed. The tool now drops `_nid_postfix` and `_nid_disambig<N>`
before hashing (control: without it, none of the four is found in AnyPS5's libSceNet); the same
recount named two libSceVideodec2 NIDs (`NtXRa3dRzU0` `sceVideodec2GetPictureInfo`,
`jwImxXRGSKA` `sceVideodec2DeleteDecoder`), so every unbound import has a name now.

Behaviour (`system/libs/net.c`, after `sceNetInetNtop`): the console is little-endian x86-64 and
network order is big-endian, so each call answers its argument with the bytes swapped and touches
nothing else (the errno cell neither). AnyPS5 `5e58891`
`core/libs/prx/libSceNet/Export.cpp:2795-2801` (`swap16` / `swap32`) and its test `core/libs/tests/GuestSceNet.cpp:590-606`, shadPS4
`net.cpp:1752-1762`, `1900-1910` (level 3; the same as POSIX `htons` on any little-endian host).
The 16-bit pair is `uint16_t` on the console; the x86-64 psABI leaves the upper bits of a 16-bit
argument and of a 16-bit answer unspecified, so Ariel's reads only the low 16 bits and answers
them zero-extended, right for a caller that relies on either side to extend. Test (`test_net`
634 -> 649): AnyPS5's values and round trips, the host's `htons` / `htonl`, upper bits of the
argument ignored and the answer zero-extended, the errno cell kept; controls: no swap, and a
16-bit swap that keeps the upper bits, both fail the checks. Unbound 192 -> 188 (A 133, C 124;
class B 86 -> 82; `private/coverage/unbound40.tsv`). Not seen on the board.
- **libSceNet is complete** for the four titles (nothing of it left unbound).
