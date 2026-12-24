# libSceNet specification: the sockets (1A), the library timeouts and the resolver (3A)

Part of [the libSceNet specification](../libSceNet-spec.md).

## Sockets (title H, 2026-11-13; `sdk/PROPOSAL-net.md` step 1)

The approved design (1A): a libSceNet socket is the kernel's. libkernel exports
`__sys_socketex(name, family, type, protocol)`, `sceNetSocket`'s argument list (AnyPS5
`core/libs/prx/libkernel/include/Api.hpp:618`, level 3), so the socket is a descriptor of the
title's one table, and libkernel's calls work on it and the other way round (AnyPS5's note
`docs/dev/debt/libSceNet.md:86`, `:92`). Each call below is libkernel's
(`system/libs/kernel_socket.c`, `research/libkernel-spec/sockets.md`: FreeBSD values translated,
the board's network since step 2) with a failure turned into `0x80410100 | errno`.

- **The errno cell.** `int *sceNetErrnoLoc(void)`: the library's own cell, one per thread (AnyPS5
  `Export.cpp:423-426`, `:880`). A failure writes it and libkernel's errno both (`:441-444`).
- `int sceNetSocket(const char *name, int family, int type, int protocol)`: `AF_INET` (2) and
  `AF_INET6` (28) only, another family `EAFNOSUPPORT` (47); stream, datagram or raw, another type
  `EPROTONOSUPPORT` (43) (AnyPS5 `Export.cpp:1127-1133`). `AF_UNIX` and a type with flag bits
  (`SOCK_CLOEXEC`, `SOCK_NONBLOCK`) stop the run: AnyPS5 refuses them, what the console's
  socketex does is not known. A raw socket stops in libkernel's code (no title has one). The name
  is the console's label (shown by `sceNetGetSockInfo`); Ariel logs it.
- `int sceNetSocketClose(int s)`: a descriptor that is not an open socket answers `EBADF` (9);
  a socket made by `socket()` is closed too (AnyPS5 `Export.cpp:1166-1176`).
- `sceNetConnect`, `sceNetSend`, `sceNetRecv` (the last two `int64_t`), `sceNetSetsockopt`:
  libkernel's call with the same arguments. The send and receive flags pass to it (firmware
  13.42's libSceNet refuses no flag itself, AnyPS5's note `:96`); an option no title has shown
  stops in libkernel's table, naming it. A connect goes where the board's routes go; with no
  route the board's kernel answers `ENETUNREACH`, so `0x80410133`, errno 51 (until step 2 Ariel
  answered that itself for every address past loopback).

- **The library's two timeouts** (title H, 2026-11-13: `sceNetSetsockopt(s, 0xffff, 0x1105, .., 4)`
  right after its worker's socket, `20261113-193225-system`). SOL_SOCKET `0x1105` and `0x1106` are
  the send and receive timeouts given as an `int` of microseconds; libSceNet sets libkernel's
  `SO_SNDTIMEO` `0x1005` / `SO_RCVTIMEO` `0x1006` (a 16-byte `struct timeval`) to the same value
  (AnyPS5 `Export.cpp:190-191`, `timeout_option` `:604-608`, `:1793-1814`; its note
  `docs/dev/debt/libSceNet.md:72`; its guest test `GuestSceNet.cpp:1070-1085`, `:1250-1252`,
  level 3). A null value or one shorter than an `int` `EINVAL`, a negative one `EINVAL`
  (`:1794-1795`, `:1810-1811`), 0 no timeout. libkernel's own `setsockopt` keeps taking
  only the timeval (a 4-byte `0x1006` is `EINVAL` there, `GuestSceNet.cpp:1244`), and
  `0x1105` / `0x1106` stay unknown to it. Not measured on a console: whether the library refuses
  in that order. `sceNetGetsockopt` reads the same two back as microseconds (title A imports it:
  "Class B, step 1").

- **The connect timeout** (title H, read in its code 2026-11-13: after `0x1105` and `0x1106`, 30 s
  each, it sets SOL_SOCKET `0x1109` to 5 s, at its other call site 2 s, then connects to a
  local service on `127.0.0.1`; on a failed connect it logs, closes the socket and returns).
  `0x1109` is shadPS4's `ORBIS_NET_SO_CONNECTTIMEO` (`src/core/libraries/net/net_types.h`), an
  `int` of microseconds. The behaviour is AnyPS5's note at commit `2f9ad54`
  (`docs/dev/debt/libSceNet.md:89`; level 4, a PS5 payload process, firmware 13.60): it limits how
  long a blocking stream `sceNetConnect` may wait; 0 is no limit and a negative value `EINVAL`, as
  for `0x1105`. Tried with 200,000 and 1,500,000: a connect that runs out of time is `EAGAIN`
  (`0x80410123`) and leaves `SO_ERROR` at 0; connecting the same socket again fails immediately,
  `EADDRINUSE` (`0x80410130`). Ariel keeps the value per
  socket in the library (the kernel has no such option), the socket known by its descriptor and
  inode so a reused descriptor starts clean; the wait is a non-blocking connect polled for the
  time, the socket's blocking mode put back, the kernel's attempt left running (as AnyPS5 does).
  A non-blocking socket or a datagram one connects as before (`EINPROGRESS` for the first). Not
  measured, so they stop the run: a third connect after an expired one (AnyPS5 throws too), and
  a descriptor past Ariel's table of 4096. Not done: how a PS5 rounds the value (1 reads back as
  1000 there); `sceNetGetsockopt` reads it back ("Class B, step 1"). libkernel's `setsockopt` keeps
  `0x1109` unknown (it stops there).

Title H imports these six and the three resolver calls below.

## The resolver (title H, 2026-11-13; `sdk/PROPOSAL-net.md` step 2, option 3A)

A name is looked up by the board's resolver, `getaddrinfo` over the board's DNS, as AnyPS5 does
(`Export.cpp:2701-2735`, level 3), but within the title's time, which AnyPS5 ignores.

| What | Value | Source |
|---|---|---|
| First resolver id, then the lowest free | 1024 | AnyPS5 `Export.cpp:416`, `:2686-2687` |
| Live resolvers | 64 in Ariel (more stop, named) | AnyPS5 allows `0x4000 - 1024`; the console's limit is not known |
| `RESOLVER_ENODNS` / `ETIMEDOUT` / `ENOHOST` | `0x804101E1` / `0x804101E2` / `0x804101E6` | Kyty `4733b7e` `source/emulator/include/Emulator/Libs/Errno.h:508-513` (level 6, names); AnyPS5 `Export.cpp:136` (E1) |
| `StartNtoa` flags | `0x1` asynchronous, `0x10000` IP literals off | AnyPS5 `Export.cpp:160` and its note `docs/dev/debt/libSceNet.md:105` (shadPS4's names) |
| Smallest timeout | 1000000 (microseconds); 0 counts as it | AnyPS5's note `:105` (a firmware 13.42 run of the module) |

- `int sceNetResolverCreate(const char *name, int memid, int flags)`: flags other than 0 EINVAL
  (`0x80410116`); the name and the pool are not checked; the lowest free id from 1024 (AnyPS5
  `Export.cpp:2681-2690`).
- `int sceNetResolverDestroy(int rid)`: an id not alive EBADF (`0x80410109`) (`:2693-2699`).
- `int sceNetResolverStartNtoa(int rid, const char *hostname, SceNetInAddr *addr, int timeout,
  int retry, int flags)`: the first IPv4 address of the name, 4 bytes in network order. The
  checks in AnyPS5's order (`:2747-2752`, its note `:105`, from prosper's reading of the module
  and a firmware 13.42 run): a negative timeout or retry, a timeout of 1 to 999999, a flag bit
  other than `0x1` and `0x10000` EINVAL; a null name or result EINVAL; then an id not alive
  EBADF. The asynchronous flag and the literal switch stop the run, named (no title shown yet;
  AnyPS5's titles pass 0 or 1). The wait is `timeout` (0 = 1 s) times `retry + 1`: Ariel's
  reading of the two arguments as one try and its retries (an inference; the console's resend
  timing is not known). The host call cannot be interrupted, so it runs on a thread of its own
  and the title stops waiting at its time.
- **The failures, by case (3A).** No answer in time, or the resolver's "try again"
  (`EAI_AGAIN`): `RESOLVER_ETIMEDOUT`, errno `ETIMEDOUT` 60. No such name or no address for it
  (`EAI_NONAME`, `EAI_NODATA`): `RESOLVER_ENOHOST`, errno `ENOENT` 2. Either of those with no
  `nameserver` line in the board's `/etc/resolv.conf`: `RESOLVER_ENODNS`, errno 2. Kyty's names
  read as their meaning, an inference (level 6): which code a console answers for which failure
  is not measured. The errno values are AnyPS5's (`:2707`, `:2718`); the code returned is the
  resolver's own, not `0x80410100 | errno`. Any other failure stops the run, named with the
  host's reason. AnyPS5 answers `ENODNS` for every failure (option 3B, not taken).
- `sceNetResolverGetError`, `StartAton` (title A) and `StartNtoaMultipleRecords` (title C):
  "Class B, step 3" below. Not supplied: `StartNtoa6`, `Abort` (no title imports them).
