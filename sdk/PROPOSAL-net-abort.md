# Proposal: libSceNet's socket abort, and a blocking call that can be interrupted (2026-11-15)

Status: **approved 2026-11-15, the recommended options** (the author: "Prossiga": 1A, 2A, 3A,
4A). Step 1 (the interruptible wait) done 2026-11-15 (`system/libs/kernel_socket.c`, "the wait of
a blocking call"; `research/libSceNet-spec/class-b-steps-4-6.md`, "Class B, step 5"), seen on the board
(`20261115-122030-system`); step 2 (`sceNetSocketAbort`, `system/libs/net.c`) done 2026-11-15,
not yet reached on the board. Class B, step 5 of the offline route
(`research/import-coverage/status.md`).

## Why

`sceNetSocketAbort` (NID `zJGf8xjFnQE`) is one of the five libSceNet imports left unbound
(`private/coverage/unbound38.tsv`); only title A imports it, from its `PSN.prx`. An abort on a
console cuts short a call another thread is blocked in on that socket. Every blocking socket call
of Ariel waits inside the board's kernel (`recv`, `send`, `accept`, `connect` in
`system/libs/kernel_socket.c`, or `poll` on the socket alone in `ariel_connect_within`), and
nothing can wake such a call short of changing the socket itself. Doing what the console does
changes how Ariel waits, so it is proposed first (`next_prompt.md`, the route's step 5).

## What title A does (read in its binary)

Method of the session of 2026-11-13: the flat image of `PSN.prx` by its `PT_LOAD` segments
(`tools/ps5scan/ps5scan.py`, `Elf`), the `R_X86_64_GLOB_DAT` relocation (type 7) of the NID to its
GOT slot `0x50528`, the one PLT stub that jumps through it (`0x3b420`), the direct calls to the
stub. There is **one call**, at `+0x1fea5`, in a plug-in entry point (`+0x1fe60`) that reads a
descriptor from its argument buffer and then:

- calls `sceNetSocketAbort(fd, 0)` and ignores the answer;
- calls `sceNetSocketClose(fd)` (stub `0x3b410`, NID `45ggEzakPJQ`) on the same descriptor at once;
- reports an error (line `0x54` of its own source) only when the close answers below 0.

So A uses flags 0 and only as "wake whoever waits on this socket, then close it". Whether another
of A's threads is blocked on the socket at that moment is not visible statically.

## Facts

| Fact | Level, source |
|---|---|
| `sceNetSocketAbort(int s, int flags)`: an unknown `s` EBADF; a blocked receive or send on the socket is interrupted and fails with **EINTR** (errno 4); data already queued is not touched; the socket stays open and usable | 3, shadPS4 `811bfcd` `src/core/net/guest_net.cpp:24-25` (`AbortedError = Error::Intr`; its comment says a close does the same to a blocked call), `:1028-1079`, `:1057` |
| Flags: `0x1` RCV_PRESERVATION, `0x2` SND_PRESERVATION, `0x4` SND_PRESERVATION_AGAIN. With `0x1` / `0x2` and no call blocked on that side, the abort is kept and the next call on that side fails with EINTR | 3, shadPS4 `src/core/libraries/net/net_types.h:68-71`, `guest_net.cpp:1059-1072`, `:308-311`, `:325-327` |
| An abort with nothing blocked, nothing preserved and no epoll waiting on the socket answers **ENOTBLK** (FreeBSD errno 15), "PS4 behaviour" | 3, shadPS4 `guest_net.cpp:1074-1077` (the comment names the PS4; no measurement is cited) |
| An aborted socket held by an epoll that a thread is waiting on is reported to that wait as a hang-up (`EPOLLHUP`) | 3, shadPS4 `guest_net.cpp:1031-1054` |
| shadPS4's blocking call: a non-blocking attempt, then a wait on the socket **and** a per-thread wake handle, until ready, woken (abort) or the socket's own `SO_RCVTIMEO` / `SO_SNDTIMEO` runs out (then EAGAIN, the BSD answer) | 3, shadPS4 `guest_net.cpp:371-408` (`RunBlocking`), `:40-44` |
| A close does not wake a call blocked on the socket on BSD; shadPS4 wakes it on purpose | 3, shadPS4 `guest_net.cpp:1086-1087` |
| AnyPS5's abort ignores the flags, marks the socket and calls the host's `shutdown(SHUT_RDWR)`: the woken call answers what the host answers (a stream receive returns 0), and the socket cannot be used again; it always answers 0 for a known socket | 3, AnyPS5 `5e58891` `core/libs/prx/libSceNet/Export.cpp:1324-1341` |
| On the board's kernel `shutdown` wakes every sleeper on any inet socket, even an unconnected datagram one (it then answers ENOTCONN); a listening socket and a connect in progress are disconnected | 1, Linux v6.12 `net/ipv4/af_inet.c:893-947` (`inet_shutdown`, "Hack to wake up other listeners") |
| Ariel's blocking socket calls are the board's kernel calls on the title's descriptor; the receive and send timeouts are the kernel's `SO_RCVTIMEO` / `SO_SNDTIMEO` (libSceNet's `0x1105` / `0x1106` set them); the connect timeout `0x1109` is Ariel's `poll` loop | 1, `system/libs/kernel_socket.c` (`ariel_recv`, `ariel_send`, `ariel_accept`, `ariel_connect_within`); `system/libs/net.c` (`sceNetSetsockopt`) |
| Ariel installs title signal handlers through `ariel_sigaction` (a title's own signals share the host's) | 1, `system/test_kbatch3.c:479-490` |

What is **not** known: anything measured on a PS5 (no source above measured the abort on a
console); what a console answers for an abort of a socket in `connect` or `accept` (shadPS4
interrupts the connect wait of its peer-to-peer streams the same way, the connect going on "in the
background, as on BSD", `guest_net.cpp:1205-1211`); and whether A has a thread blocked on the
socket when it aborts.

## Options

**1. What the abort does**

- **1A (recommended): shadPS4's model.** Only the calls blocked on the socket at that moment are
  woken; each fails with EINTR (`0x80410104` from libSceNet, errno 4); the socket, its queued
  data and its connection stay; nothing blocked answers ENOTBLK (`0x8041010F`). The closest to
  the console of the two sources: the flag names ("preservation") only make sense if the socket
  survives an abort, and the console's kernel interrupts the sleep, which is what EINTR reports.
- **1B: AnyPS5's model,** `shutdown(SHUT_RDWR)` on the socket, 0 always. No change to how Ariel
  waits, and it is enough for A's abort-then-close. But the woken call answers the board's value
  (0 bytes, a closed stream) and not EINTR, the socket is dead afterwards, and a title that aborts
  to cancel one receive and keeps the socket would break silently.

**2. How a blocking call is woken (1A only)**

- **2A (recommended): shadPS4's structure.** Each blocking call on a blocking socket (receive,
  send, `recvfrom`, `sendto`, `recvmsg`, `sendmsg`, `accept`, `connect`, from libSceNet or
  libkernel: they are one descriptor) becomes a non-blocking attempt plus a `poll` on the socket
  and the calling thread's `eventfd`, the call registered on the socket's row (`g_conn` in
  `net.c` is already kept by descriptor and inode). The deadline is the socket's own
  `SO_RCVTIMEO` / `SO_SNDTIMEO`, read from the kernel, so `0x1105` / `0x1106` keep working and
  expire with EAGAIN as now; the `0x1109` connect loop gains the `eventfd`. The abort writes to
  the `eventfd` of each call registered on that socket. No signal, no race: a wake that comes
  before the `poll` is still in the `eventfd`.
- **2B: a signal.** Ariel keeps one real-time signal for itself, installed without `SA_RESTART`;
  the abort sends it to each thread registered on the socket, and the kernel call returns
  EINTR. Fewer lines, but a signal sent just before the thread enters the call is lost (the call
  then blocks), and a title's own signal mask can hold it back.

**3. The flags**

- **3A (recommended): flags 0 only;** `0x1`, `0x2`, `0x4` and any other bit stop the run, named.
  A passes 0, and the preservation rules come from one unmeasured source; they are added when a
  title passes them (the rule: functions grow as titles reach them, no stub).
- **3B: all three of shadPS4's flags now,** with the per-side preserved state.

**4. An aborted socket in an epoll that is being waited on**

- **4A (recommended): stop, named.** No title has shown the two together (A and B called no
  epoll on the board, `docs/BOARD-FACTS/community-and-milestones.md`, run `20261115-103536-system`), and Ariel's epoll is
  the kernel's, so a hang-up the socket does not have would need a second wake path.
- **4B: report `EPOLLHUP` once,** through the `eventfd` Ariel's epoll already keeps for
  `sceNetEpollDestroy`.

## Recommendation

1A, 2A, 3A, 4A, in two steps, one session each, each with its spec section, test and control in
`make -C system check` (real sockets on the container's loopback) and a commit:

1. **The interruptible wait** (2A) with no abort yet: the eight blocking calls on the new loop.
   Test: every existing socket check in `test_net` and the libkernel socket tests still passes;
   the `0x1106` receive timeout still answers EAGAIN after its time; a blocked receive is woken
   by a test hook that writes the `eventfd`. Control: the old direct `recv` must fail the hook
   check (the receive is run with a 2 s guard so the control cannot hang the test).
2. **`sceNetSocketAbort`** (1A, 3A, 4A): EBADF, ENOTBLK, a blocked receive and a blocked send
   woken with EINTR, the queued bytes still read afterwards, the socket still usable, A's
   abort-then-close. Control: AnyPS5's `shutdown` model must fail the "still usable" and EINTR
   checks.

Then `run-a` on the board when the author says it is on (the new wait is on every socket call A,
B and H make: a CPU-only change, but not seen there).

## To decide

1. **Wake only the blocked calls, EINTR, socket kept, ENOTBLK when idle (1A)**, or AnyPS5's
   `shutdown` (1B)?
2. **Non-blocking attempt + `poll` on the socket and a per-thread `eventfd` (2A)**, or a
   real-time signal (2B)?
3. **Flags 0 only, the others stop (3A)**, or shadPS4's three flags now (3B)?
4. **An aborted socket in a waited-on epoll stops (4A)**, or `EPOLLHUP` once (4B)?
