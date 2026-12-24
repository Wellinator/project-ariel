# libSceNet specification: class B steps 1 to 3: the other socket calls, address text, epoll, resolver status and records

Part of [the libSceNet specification](../libSceNet-spec.md).

## Class B, step 1: the rest of the socket calls and the address text (2026-11-14)

Nine of the 22 libSceNet imports left in `private/coverage/unbound34.tsv` (titles A, B, C; from
their `eboot.bin`, `PSN.prx` and `Il2cppUserAssemblies.prx`). Code: `system/libs/net.c`. The
socket calls follow the approved design (1A): libkernel's call, a failure as `0x80410100 | errno`
in both errno cells. Before it, the checks AnyPS5's libSceNet makes where they differ from the
kernel's (AnyPS5 `5e58891` `core/libs/prx/libSceNet/Export.cpp`, level 3: its code, not a
measurement):

| Call | Library check before libkernel's | Source |
|---|---|---|
| `sceNetBind(s, addr, len)` | none (a bound socket EINVAL is the kernel's) | `:1343-1365` |
| `sceNetListen(s, backlog)` | none (a datagram socket EOPNOTSUPP 45 is the kernel's) | `:1367-1396` |
| `sceNetAccept(s, addr, addrlen)` | an address without a length EINVAL, before the wait | `:1407` |
| `sceNetGetsockname(s, addr, addrlen)` | either pointer null EINVAL (libkernel: EFAULT) | `:2206` |
| `sceNetSendto(s, buf, len, flags, to, tolen)` | no data with a length, a length without an address, EINVAL | `:1721`, `:1736` |
| `sceNetRecvfrom(s, buf, len, flags, from, fromlen)` | no buffer with a length, an address without a length, EINVAL | `:1651`, `:1653` |
| `sceNetGetsockopt(s, level, name, val, len)` | a null value or length EINVAL | `:2044` |

- **`sceNetGetsockopt`**: the library's own options read back as the `int` of microseconds they
  were set in (`:2134-2153`, `:677-681`): `0x1105` / `0x1106` from libkernel's
  `SO_SNDTIMEO` / `SO_RCVTIMEO` timeval (`tv_sec * 10^6 + tv_usec`, capped at `INT_MAX`), `0x1109`
  the library's connect timeout (0 when never set); a length below an `int` EINVAL, the length
  written back 4. Every other option is libkernel's table (`SO_ERROR` as FreeBSD's errno, as
  AnyPS5 gives it; an option no title has shown stops there, naming it). How a PS5
  rounds a timeout it reads back is not measured.
- **`sceNetInetPton(af, src, dst)`**. Measured on a PS5 (firmware 13.60) and a PS4 (10.71), AnyPS5's
  note `docs/dev/debt/libSceNet.md:121` (level 4):

  | Input | Answer |
  |---|---|
  | a dotted address, then one of the bytes 0x09 to 0x0D or 0x20, then anything | good: only the address counts |
  | a dotted address, then any other byte (`0x01` and `0xa0` were tried) | bad |
  | white space before the address | bad |
  | IPv6 that closes with a dotted part | the rules above for that part: `"::ffff:1.2.3.4 x"` good, `"::ffff:01.2.3.4"` bad |
  | IPv6 that closes with a hexadecimal group, then white space | bad |
  | IPv4 and a null `dst` | 1 or 0 as usual, nothing written |
  | IPv6 and a null `dst` | **the process crashed** (on that PS5): Ariel stops the run there, named |

  Bad text is 0, with `dst` and the errno cell as they were. A null `src` is EINVAL and a family
  other than 2 and 28 EAFNOSUPPORT, whatever the text (`Export.cpp:2803-2812`, level 3). The text
  forms are `inet_pton`'s (FreeBSD's and glibc's share the ISC code: four decimal parts, no
  leading zero). The looser forms of `inet_aton` (two parts, hex, octal), also in the note, are
  those of `sceNetInetPtonEx`, which no title imports. AnyPS5 looked at the executables of 53
  titles and found only family 2 in direct calls (note `:122`).
- **`sceNetInetNtop(af, src, dst, size)`** (`:2842-2875`, level 3): a null `src` or `dst` EINVAL,
  a family other than 2 and 28 EAFNOSUPPORT, text with its terminator longer than `size` ENOSPC 28;
  `NULL` with both errno cells set on a failure, else `dst`. The text is the host's (RFC 5952
  forms, as libkernel's `__inet_ntop`).
- Test (`test_net` 348 -> 414, below). Unbound 210 -> 201 (A 143, B 15, C 134, H 5; class B
  104 -> 95; `private/coverage/unbound35.tsv`). Not seen on the board.
- **Left in libSceNet** (13): the epoll calls (Create, Control, Wait, Destroy; A, C),
  `sceNetGetSockInfo` (A, C), `sceNetSocketAbort` (A), the resolver's `GetError`, `StartAton` (A)
  and `StartNtoaMultipleRecords` (C), and four NIDs with no known name (`9T2pDF2Ryqg`,
  `Rbvt+5Y2iEw`, `iWQWrwiSt8A`, `pQGpHYopAIY`).

## Class B, step 2: epoll (2026-11-14)

The four epoll calls (A's `Il2cppUserAssemblies.prx`, C's `eboot.bin`). Code: `system/libs/net.c`
(end of file). On the console the epoll is part of the network stack: an id that watches sockets
and reports the ready ones. Ariel's is **one epoll of the board's kernel per id**: the title's
sockets are the board's descriptors (1A), so readiness, a closed socket leaving the set and what a
registration is tied to are the kernel's (`epoll(7)`; AnyPS5 does the same, its note
`docs/dev/debt/libSceNet.md:109`). No new wait or abort model: a
wait is the kernel's `epoll_pwait2`, so no proposal was needed. Sources (AnyPS5 `5e58891`, level 3
unless said; nothing here is measured on a console):

| Item | Answer | Source |
|---|---|---|
| Event | 24 bytes: `u32 events, u32 reserved, u64 ident, u64 data` | `core/libs/SceTypes.hpp:1419-1431` |
| Bits | `0x1` IN, `0x2` OUT, `0x8` ERR, `0x10` HUP (Linux's OUT is `0x4`: translated) | `Export.cpp:170-171`, poll mapping `:2727-2735`, `:2777-2782` |
| Ids | from `0x4000` up, not reused (above the resolvers' 1024..) | `Export.cpp:441`, `:2486` |
| `sceNetEpollCreate(name, flags)` | a null name or flags other than 0 EINVAL | prosper's reading of the module, AnyPS5's note `:111` |
| `sceNetEpollControl(eid, op, id, event)` | op not 1 / 2 / 3 EINVAL; add or modify with a null event or an events mask of 0 EINVAL; **both before** the epoll id (EBADF); then not an open socket EBADF; added twice EADDRINUSE 48; modify / delete of one not registered ENOENT 2 | the order and the mask-0 check: prosper's reading of the module (note `:112`; AnyPS5 itself checks the id first and takes mask 0); the rest `Export.cpp:2616-2646`; a `socket()` socket counts (note `:110`) |
| `sceNetEpollWait(eid, events, maxevents, timeout)` | a null array or maxevents below 1 EINVAL, then the epoll EBADF; timeout in microseconds, 0 no wait, below 0 no limit; the count, 0 when the time ran out; each event: the ready bits (IN / OUT as asked, ERR / HUP always), reserved 0, ident = the socket, data = the registration's | `Export.cpp:2648-2661`, `:2783-2787` |
| `sceNetEpollDestroy(eid)` | an id not alive EBADF; a wait on it answers EBADF | `Export.cpp:2592-2603`, guest test `GuestSceNet.cpp:865-869` |

- **Stops, named** (no source): event bits other than the four, a resolver id in an epoll (Ariel's
  resolver answers synchronously; in AnyPS5 such an id becomes ready, with the bits `IN | 0x10000`,
  when its lookup ends), a descriptor past Ariel's table of 4096, more than 64 live epolls, an
  `epoll_ctl` failure with no mapped answer.
- **Deviations**: a duplicated descriptor keeps its registration while a copy is open (Linux's
  rule; AnyPS5 does not model it either); the order between competing waiters is the kernel's;
  `sceNetEpollAbort` is not imported by any title and not written.
- Test (`test_net` 414 -> 466, below). Unbound 201 -> 197 (A 139, C 130; class B 95 -> 91;
  `private/coverage/unbound36.tsv`). Not seen on the board.
- **Left in libSceNet** (9): `sceNetGetSockInfo` (A, C), `sceNetSocketAbort` (A), the resolver's
  `GetError`, `StartAton` (A), `StartNtoaMultipleRecords` (C), the four unnamed NIDs.

## Class B, step 3: the resolver's status, several addresses, a reverse lookup (2026-11-14)

Three resolver calls: `sceNetResolverGetError` (A's `eboot.bin`), `StartAton` (A's
`Il2cppUserAssemblies.prx`), `StartNtoaMultipleRecords` (C's `eboot.bin`). Code: `system/libs/net.c`
("the resolver"). Same model as `StartNtoa` (above): the board's resolver, synchronous, bounded by
the title's time on a thread of its own. Sources: AnyPS5 `5e58891`, level 3; nothing here is
measured on a console.

| Item | Answer | Source |
|---|---|---|
| A resolver's status | the answer of its last lookup (0, or the resolver code it returned); 0 for a new resolver; a refused call (EINVAL, EBADF) leaves it | `Export.cpp:430-438`, `:632-640` |
| `int sceNetResolverGetError(int rid, int *status)` | a null status EINVAL, **then** an id not alive EBADF; 0 and the status | `Export.cpp:3090-3097` |
| `SceNetResolverInfo` | 384 bytes: ten records of 32 (`u32 addr`, 12 bytes `addr6`, `i32 family`, 3 reserved words), `count` at 320, `count4` at 324, 14 reserved words | `include/Net.hpp:20-25`, `:238-243`; `static_assert` `Export.cpp:3020` |
| `int sceNetResolverStartNtoaMultipleRecords(rid, hostname, info, timeout, retry, flags)` | the name's IPv4 addresses, each once, at most ten; each record the address and family 2, `count` = `count4` = the number, every other byte 0 | `Export.cpp:2985-2994`, `:3022-3041` |
| `int sceNetResolverStartAton(rid, const SceNetInAddr *addr, char *hostname, int len, timeout, retry, flags)` | a reverse lookup with a name required (`NI_NAMEREQD`), the name and its end written | `Export.cpp:3048-3078`; the signature SharpProspero's (AnyPS5's note `:82`) |

- **Which answer wins.** In both calls a bad argument is EINVAL even when the id is bad too; a good
  call on an id not alive is EBADF. Bad arguments: for MultipleRecords a null name or info, for
  Aton a null address, a null name or a `len` below 1. What flags mean is not known, so a value
  other than 0 stops the run, named: in MultipleRecords before anything else, in Aton only once
  the call is otherwise good. AnyPS5 throws on them in the first and ignores them in the second;
  three titles pass 0 to MultipleRecords (its note `:120`).
- **The wait.** `StartNtoa`'s reading, `timeout` (0 = 1 s) times `retry + 1`. AnyPS5 uses neither
  here, and how a console checks them in these two calls is not known, so a value `StartNtoa` refuses
  (negative, 1 to 999999, a negative retry) stops the run, named, instead of a guessed EINVAL.
- **The failures** are `StartNtoa`'s by case (ETIMEDOUT / ENOHOST / ENODNS, the same Kyty-name
  reading, level 6); AnyPS5 answers ENODNS for all. The output is left untouched by a failure.
- **Stops, named** (no source): an Aton name that does not fit `len` with its end (AnyPS5 answers
  ENODNS; a console might truncate), the unknown flags and times above, an unmapped resolver
  failure.
- **Deviations**: the addresses' order is the board's resolver's (glibc's RFC 6724 sort), the
  console's is not known; `count4` equals `count` because Ariel asks for IPv4 only, as AnyPS5
  does (what `count` counts with IPv6 records is not known). `StartNtoa6`, `StartAton6`,
  `MultipleRecordsEx` and `Abort` are imported by no title and not written.
- Test (`test_net` 466 -> 521, below). Unbound 197 -> 194 (A 137, C 129; class B 91 -> 88;
  `private/coverage/unbound37.tsv`). Not seen on the board.
- **Left in libSceNet** (6): `sceNetGetSockInfo` (A, C: several of its record's fields, the name,
  pid, state and policy, have no source; the next step reads what the titles use),
  `sceNetSocketAbort` (A), the four unnamed NIDs.
