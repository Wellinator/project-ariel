# libkernel, import-coverage batch 2c: the POSIX sockets (2026-11-09; on the network 2026-11-13)

Scope: the socket rows nothing supplied, by `private/coverage/unbound4.tsv`: title H's 21 under
`libkernel` (`socket` ... `socketpair`, `select`, `poll`, `fcntl`, `ioctl`, `__inet_ntop`,
`__inet_pton` = `fyPeCKJ94Hg`) and the 16 that titles A, B and C import under `libScePosix` (the
"left in the batch" of `batch2.md`). The decision: `docs/DECISIONS.md` 2026-11-09, "loopback only".
Code: `system/libs/kernel_socket.c`; test: `system/test_ksocket.c`.

Sources, read for this batch: **FreeBSD release/11.0.0** (the PS5's kernel family) headers
`sys/sys/socket.h`, `sys/netinet/in.h`, `tcp.h`, `sys/netinet6/in6.h`, `sys/sys/un.h`, `filio.h`,
`ioccom.h`, `poll.h`, `fcntl.h`, `select.h`, `errno.h` and kernel files `sys/kern/uipc_socket.c`,
`uipc_syscalls.c`, `uipc_usrreq.c`, `sys_generic.c`, `sys_socket.c` (level 3 per
`docs/PS5-ALIGNMENT.md`: the console's kernel is FreeBSD-derived, not this source); **AnyPS5**
`6c1efc7` `core/libs/prx/libkernel/Socket` (level 3, read, not copied). Nothing here was measured on
a PS5.

## The model

- **Descriptors are the host's** (`files-model.md`): a socket is a Linux socket; `read`, `write`,
  `close` and the file calls work on it unchanged. AnyPS5 keeps a descriptor table of its own; the
  answers below are FreeBSD's, not its table's.
- **Every value is translated by name**, never passed by number: families (`AF_UNIX` 1, `AF_INET`
  2, `AF_INET6` 28), types (`SOCK_STREAM` 1, `DGRAM` 2, `SEQPACKET` 5) and their flags
  (`SOCK_CLOEXEC` 0x10000000, `SOCK_NONBLOCK` 0x20000000), addresses, options, message flags,
  poll events, fcntl commands and flags, ioctl requests, and errno back (`kernel_file.c`
  `bsd_errno`, now with the network's 33 numbers).
- **Addresses**: FreeBSD's start with a length byte, `{u8 len, u8 family, ...}`; the rest of
  `sockaddr_in` (16 bytes) and `sockaddr_in6` (28) lies at Linux's offsets. In: a null address
  EFAULT, a length past 255 ENAMETOOLONG (`SOCK_MAXADDRLEN`), shorter than the family's struct
  EINVAL. Out: `min(*len, sa_len)` bytes copied and answered (`uipc_syscalls.c:1553-1554`); an
  unnamed local socket is FreeBSD's `sun_noname`, `{16, AF_LOCAL}` (`uipc_usrreq.c:128`). An
  AF_UNIX path (bind or connect to a file name) stops: no title has shown one, and a path needs
  the title's mount table.
- **The board's network** (since 2026-11-13, `sdk/PROPOSAL-net.md` step 2, the switch; the
  network is real by `docs/DECISIONS.md` 2026-11-10): addresses go to the host as asked.
  `connect` and `sendto` reach what the board's routes reach; a bind to 0.0.0.0 or `::` stays on
  every interface (`getsockname` shows it); a failure is the board's kernel's, translated
  (ENETUNREACH 51 with no route, EADDRNOTAVAIL 49 for an address the board does not have).
  Until then (the decision of 2026-11-09, "loopback only") Ariel answered ENETUNREACH itself past
  127/8 and `::1` and made every bind on loopback.
- **IPv6 sockets start V6ONLY**, FreeBSD's default (`net.inet6.ip6.v6only` 1; AnyPS5
  `Udp.cpp:1511` the same); Linux's default is dual-stack.
- **No SIGPIPE in Ariel's process**: every send carries `MSG_NOSIGNAL`, a closed peer answers EPIPE
  (or ECONNRESET). FreeBSD would signal the title unless `SO_NOSIGPIPE` or `MSG_NOSIGNAL`.

## The functions

| Function | Behaviour |
|---|---|
| `socket(f, t, p)` | the three families, else EAFNOSUPPORT 47; an unknown type EPROTONOSUPPORT 43 (`socreate` finds no protocol); a raw socket stops |
| `socketpair(f, t, p, sv)` | AF_UNIX only; AF_INET / AF_INET6 EOPNOTSUPP 45 (TCP and UDP have no `pru_connect2`), another family EAFNOSUPPORT, a protocol EPROTONOSUPPORT, a null result EFAULT. Title H asks `(1, 1, 0)` and `(1, 0x30000001, 0)` |
| `bind`, `connect`, `listen`, `accept`, `shutdown`, `getsockname`, `getpeername` | the host's, with the addresses translated as above; `shutdown`'s 0-2 are the same |
| `send`, `recv`, `sendto`, `recvfrom` | flags `OOB` 1, `PEEK` 2, `DONTROUTE` 4, `EOR` 8, `TRUNC` 0x10, `CTRUNC` 0x20, `WAITALL` 0x40, `DONTWAIT` 0x80, `NOSIGNAL` 0x20000 (`socket.h:417-425`); any other bit stops. A stream's `recvfrom` with no address answers length 0 |
| `setsockopt` / `getsockopt` | the table below; any other level / name stops naming itself. A value shorter than its kind EINVAL, a null value EFAULT; setting `SO_ACCEPTCONN`, `SO_ERROR` or `SO_TYPE` ENOPROTOOPT 42 (`sosetopt`'s SOL_SOCKET default, `uipc_socket.c:2681-2686`); a read copies `min(*len, size)` and answers it |
| `select(n, r, w, x, tv)` | n below 0 EINVAL; the sets the same bitmaps; a timeval `{i64, i64}` with microseconds out of 0..999999 EINVAL, left unchanged (Linux writes it back: a copy goes down). FreeBSD trims n to the highest open descriptor + 1, Ariel to 1024 (`kern_select`, `sys_generic.c:1013-1019`) |
| `poll(fds, n, ms)` | `{int, short, short}` on both; events 1-0x80 the same bits, `WRBAND` 0x100 = Linux's 0x200, Linux's `WRNORM` folds into `OUT` 4; `POLLINIGNEOF` 0x2000 and other bits stop; a timeout below -1 EINVAL (`sys_poll`, `sys_generic.c:1333-1336`; Linux takes any negative as infinite); n past 1024 EINVAL |
| `fcntl(d, cmd, arg)` | any descriptor, files too. `F_DUPFD` 0, `F_GETFD` 1, `F_SETFD` 2 (`FD_CLOEXEC` 1), `F_GETFL` 3, `F_SETFL` 4, `F_DUP2FD` 10, `F_DUPFD_CLOEXEC` 17 (`fcntl.h:218-249`). Status flags by name: `O_ACCMODE` 3, `O_NONBLOCK` 4, `O_APPEND` 8, `O_ASYNC` 0x40, `O_FSYNC` 0x80, `O_DIRECT` 0x10000; `F_SETFL` takes only those, as FreeBSD's `FCNTLFLAGS`. Owner and lock commands (5-9, 11-13) stop; others EINVAL. AnyPS5 answers `F_DUPFD_CLOEXEC` on a socket with EOPNOTSUPP (`Udp.cpp:1404`); FreeBSD 11 duplicates any descriptor, and so does Ariel |
| `ioctl(d, req, arg)` | `FIONBIO` 0x8004667e and `FIONREAD` 0x4004667f (`_IOW` / `_IOR('f', 126 / 127, int)`, `filio.h:46-47`, `ioccom.h:49-50`), the two AnyPS5 answers (`Udp.cpp:1862-1916`); any other request stops. Title H also sends three requests of group `'c'` (0x80046366, 0xc0306367, 0xc0006364) to a device it opens: they stop when it gets there |
| `__inet_ntop`, `__inet_pton` | families 2 and 28 only, else EAFNOSUPPORT (ntop null, pton -1); ntop's text too long for the buffer ENOSPC 28 (AnyPS5 `AddressConversion.cpp:191-221`); the text is the host's |
| `tcgetattr` / `tcsetattr` on a socket | an internet socket EADDRNOTAVAIL 49, a local one EOPNOTSUPP 45: FreeBSD hands a socket's ioctl it does not know to the protocol's `pru_control` (`sys_socket.c:240-258`); AnyPS5 `File/src/Terminal.cpp:72-77` the same (revisits `batch3.md`) |

### Options

| Level | Option (FreeBSD) | Linux | Note |
|---|---|---|---|
| SOL_SOCKET 0xffff | `SO_REUSEADDR` 4, `SO_KEEPALIVE` 8, `SO_DONTROUTE` 0x10, `SO_BROADCAST` 0x20, `SO_OOBINLINE` 0x100, `SO_REUSEPORT` 0x200 | the same names | `socket.h:121-131` |
| | `SO_LINGER` 0x80 | `SO_LINGER` | `{int, int}` on both |
| | `SO_SNDBUF` 0x1001, `SO_RCVBUF` 0x1002, `SO_RCVLOWAT` 0x1004 | the same | Linux reads back twice the size set (a deviation) |
| | `SO_SNDTIMEO` 0x1005, `SO_RCVTIMEO` 0x1006 | the same | `{i64, i64}` on both |
| | `SO_ERROR` 0x1007, `SO_TYPE` 0x1008 | the same | read only; the error translated |
| | `SO_ACCEPTCONN` 2 | the same name | `socket.h:120`; read only (not in `sosetopt`'s switch: its default, ENOPROTOOPT); a read answers FreeBSD's bit, 0x2 while listening, not Linux's 1 (`sogetopt`, `uipc_socket.c:2768-2772`, `so_options & name`). Title E sets it (2026-11-29, below). Matched at SOL_SOCKET only: `TCP_MAXSEG` is 2 too (the first version also refused and rewrote it; fixed the same day) |
| | `SO_NOSIGPIPE` 0x800 | none | taken: Ariel never raises SIGPIPE; reading it back stops |
| | 0x1200 | `FIONBIO` | the console's non-blocking switch, an int (AnyPS5 `SocketOptions.cpp:42, 206-221`; not in FreeBSD's header) |
| IPPROTO_TCP 6 | `TCP_NODELAY` 1, `TCP_MAXSEG` 2, `TCP_KEEPIDLE` 0x100, `TCP_KEEPINTVL` 0x200, `TCP_KEEPCNT` 0x400 | the same names | `tcp.h:160-172`; seconds on both |
| IPPROTO_IP 0 | `IP_TOS` 3, `IP_TTL` 4 | the same names | `in.h:409-410` |
| | `IP_RECVDSTADDR` 7 | none | taken: it asks for control data only `recvmsg` delivers; title A's `recvmsg` offers no control buffer (lot 10) |
| | `IP_HDRINCL` 2 | none | raw IP's alone (`in.h:408`; `rip_ctloutput`, `raw_ip.c:583, 636`); Ariel makes no raw socket, so set and read are refused as UDP and TCP refuse them, the value not read: AF_INET ENOPROTOOPT 42 (`ip_ctloutput`'s defaults, `ip_output.c:1211-1212`, `:1371-1372`), AF_INET6 EINVAL 22 (`ip6_ctloutput` refuses the IP level, `ip6_output.c:1395-1396`); another family stops |
| | `IP_DONTFRAG` 67 | `IP_MTU_DISCOVER` | on: `IP_PMTUDISC_DO` (the DF bit, no local fragmentation, a datagram past the path's MTU EMSGSIZE); off: `IP_PMTUDISC_WANT`, Linux's default (`ip(7)`); since 2026-11-13 (before, taken with no effect on loopback). Read back: stops |
| IPPROTO_IPV6 41 | `IPV6_V6ONLY` 27, `IPV6_DONTFRAG` 62 | the same names | `in6.h:430, 487` |
| | `IPV6_RECVPKTINFO` 36 | none | taken, as `IP_RECVDSTADDR` |
| | `IPV6_MULTICAST_IF` 9, `IPV6_MULTICAST_LOOP` 11 | `IPV6_MULTICAST_IF` 17, `IPV6_MULTICAST_LOOP` 19 | `in6.h:411, 413`, a `u_int` (Linux an int). Exactly 4 bytes, else EINVAL (`in6_mcast.c:2340-2341`, `:2601-2602`; Linux takes more); LOOP 0 or 1, else EINVAL (`:2608-2609`), starts 1 (`in6.h:521`, `in6_mcast.c:171`). IF is an interface index, 0 none named (`:2348-2349`): 0 is passed, any other index stops (no title has shown where it takes one) |
| | `IPV6_JOIN_GROUP` 12 | `IPV6_ADD_MEMBERSHIP` 20 | `in6.h:414`; `struct ipv6_mreq {in6_addr, index}` 20 bytes on both (`in6.h:541-544`; Linux `include/uapi/linux/in6.h:60-66`, v6.18), fewer EINVAL (`sooptcopyin`). The group not multicast (`s6_addr[0]` 0xff, `in6.h:302`) EINVAL (`in6_mcast.c:1901-1902`, Linux the same, first); index 0: the route to the group picks the interface on both (`in6p_lookup_mcast_ifp`, `:1773-1792`; Linux `ip6_mc_find_dev`), none EADDRNOTAVAIL 49 (`:1904-1905`; Linux ENODEV, translated); a group the socket already joined EINVAL (`:1969`; Linux EADDRINUSE, translated); another index stops. Read: ENOPROTOOPT (not in `ip6_ctloutput`'s get list, `ip6_output.c:2083-2087`, its default `:2121-2122`) |

The three multicast options on an AF_INET socket EINVAL (its protocol hands the IPv6 level to
`ip_ctloutput`, which refuses another level: `udp_usrreq.c:993-1007`, `tcp_usrreq.c:1388-1401`,
`ip_output.c:947-948`), on an AF_UNIX socket EINVAL too (`uipc_ctloutput` takes level 0 only,
`uipc_usrreq.c:1208-1209`); on an AF_INET6 stream EOPNOTSUPP 45 (`ip6_setmoptions`
`in6_mcast.c:2561-2565`, `ip6_getmoptions` `:1697-1704`), where Linux takes LOOP on TCP. On a set
these come right after the null value (EFAULT) and the descriptor (EBADF / ENOTSOCK), before any
length check, as FreeBSD orders them; a JOIN's nonzero index stops before the group is looked at
(the index is FreeBSD's first check, `in6_mcast.c:1844-1849`). Sources:
FreeBSD release/11.0.0 `sys/netinet6/in6.h`, `in6_mcast.c`, `ip6_output.c`,
`sys/netinet/ip_output.c`, `udp_usrreq.c`, `tcp_usrreq.c`, `raw_ip.c`, `sys/kern/uipc_usrreq.c`;
Linux v6.18
`net/ipv6/mcast.c` (`__ipv6_sock_mc_join`), `net/ipv6/ipv6_sockglue.c`.

Title H sets `SO_REUSEADDR`, `SO_KEEPALIVE`, `SO_NOSIGPIPE`, 0x1200, both timeouts,
`TCP_NODELAY` and the three keepalive options, `IP_RECVDSTADDR`, `IP_DONTFRAG`, `IPV6_V6ONLY`,
`IPV6_DONTFRAG` and `IPV6_RECVPKTINFO` (`eboot.bin+0x8ded2` ... `+0xd51614`), and reads
`SO_ERROR`, `SO_TYPE` and both timeouts. Title E's second board run (2026-11-29): a thread named
`SceLibc_Thr`, called from outside the title's code, opens an AF_INET6 datagram socket, sets it
non-blocking (`F_SETFL` 0x6) and sets `SO_ACCEPTCONN` with an int: FreeBSD answers ENOPROTOOPT,
and so does Ariel, whatever the length (the default never reads the value). The answer assumes no
socket-option hook is registered (`hhook_run_socket` otherwise, `uipc_socket.c:2682-2684`).
Title E's third run (2026-11-29) stopped at `IPV6_JOIN_GROUP` on the same socket. Its
executable, read ahead (conclusions only): one socket class maps its own option numbers to
FreeBSD's in one table, and every option it can set or read with 4 bytes is there: `SO_RCVBUF`,
`SO_SNDBUF`, `SO_KEEPALIVE`, `SO_BROADCAST`, `TCP_NODELAY`, the three keepalive options,
`IPV6_V6ONLY`, `IPV6_JOIN_GROUP` (set with 20 bytes, interface 0), `IPV6_MULTICAST_LOOP` and
`IPV6_MULTICAST_IF`; the table refuses four more of its own numbers itself, with no call. The
class also sets `SO_ACCEPTCONN` and reads `SO_TYPE` and `SO_ERROR`; it receives with `recv`
(flags 0 or `MSG_PEEK`) and `recvfrom` (0), and names sockets with `getsockname` /
`getpeername`. Two other socket users in the executable: a TCP server (AF_INET; `SO_RCVBUF`,
`SO_LINGER`, `SO_SNDBUF`, `O_NONBLOCK`, bind 16 bytes, listen, accept, select, send) and an
AF_INET datagram sender (the same three options, `O_NONBLOCK`, `SO_BROADCAST`, `IP_HDRINCL` 2 with
an int, `IP_TTL` read and set around one `sendto` of 16 bytes). No send call of the IPv6 class
was found next to it. The rest of the table no title has used yet: FreeBSD's common options with a Linux option of the same
meaning and value layout, taken on the same terms.

Open (recorded 2026-11-29, not fixed):
- Order of a set's refusals: Ariel answers a read-only option's ENOPROTOOPT (and a short value's
  EINVAL) before FreeBSD's own checks: a null value with a length EFAULT (`kern_setsockopt`,
  `uipc_syscalls.c:1375-1376`), then a bad descriptor EBADF or a non-socket ENOTSOCK
  (`getsock_cap`, `:1397`, `:101-106`), both ahead of `sosetopt`.
- The other on/off options (`SO_REUSEADDR`, `SO_KEEPALIVE`, `SO_DONTROUTE`, `SO_BROADCAST`,
  `SO_OOBINLINE`, `SO_REUSEPORT`) read back Linux's 1, not FreeBSD's bit (`so_options & name`,
  `uipc_socket.c:2762-2772`); only `SO_ACCEPTCONN` is translated.
- IP-level options on an AF_INET6 socket: FreeBSD EINVAL (`ip6_output.c:1395-1396`); Ariel passes
  `IP_TOS`, `IP_TTL` and `IP_DONTFRAG` to Linux there (only `IP_HDRINCL` answers FreeBSD's way).
  The IPv6 rows older than 2026-11-29 (`IPV6_V6ONLY`, `IPV6_DONTFRAG`) on an AF_INET socket go to
  Linux too (FreeBSD EINVAL, `ip_output.c:947-948`).
- `IPV6_JOIN_GROUP`'s success and the repeated-join EINVAL are not exercised by `make check`: the
  container has no IPv6 route to ff02::/16 (the host answers ENODEV, Ariel EADDRNOTAVAIL, checked).
  Three answers are Linux's too, so no check or mutation can tell Ariel's branch apart: the JOIN
  read's ENOPROTOOPT, LOOP above 1 EINVAL, and a JOIN of a group that is not multicast EINVAL.
- On the board: ArielOS has IPv6 with a link-local route, so title E's join of an ff02 group on
  interface 0 likely succeeds there (Linux picks the interface by that route). FreeBSD's own
  answer for an ff02 group with scope id 0 (`in6_splitscope` then `fib6_lookup_nh_basic`,
  `in6_mcast.c:1786-1789`) is not verified.

## Blocking calls (2026-11-15)

Since `sdk/PROPOSAL-net-abort.md` step 1, a blocking `recv`, `send`, `recvfrom`, `sendto`,
`recvmsg`, `sendmsg`, `accept` or `connect` waits in Ariel (a non-blocking attempt, then `ppoll`
on the socket and an `eventfd`), so libSceNet's abort can end it with EINTR. FreeBSD 11's rules
replace Linux's: the receive / send timeout counts per sleep, `accept` and `connect` have none,
a cut-short call that moved bytes answers the count. Sources and the test:
`research/libSceNet-spec/class-b-steps-4-6.md`, "Class B, step 5". `read` / `write` on a socket still wait in the
kernel.

## Test and board

- `test_ksocket.c` (82 checks, real sockets on the container's loopback): families and types,
  V6ONLY, the type flags read back through fcntl; a TCP round trip (bind 0.0.0.0 named 127.0.0.1,
  short name copies, connect, accept, the peer, NODELAY, KEEPIDLE, PEEK, DONTWAIT EAGAIN, FIONREAD,
  select and its untouched timeout, poll's bits, the terminal answers, shutdown, EPIPE without a
  signal); the loopback rule (10.0.0.1, 255.255.255.255 ENETUNREACH, 192.168.0.5 EADDRNOTAVAIL,
  short, null, long addresses, ECONNREFUSED); UDP with the sender back; socketpair with H's flags
  and its refusals; fcntl on a file (flags by name, F_DUPFD_CLOEXEC, EINVAL); FIONBIO and the 0x1200
  switch; read-only options; timeouts back; the address text; six stops. Control: a connect to
  8.8.8.8 expected to succeed is seen to fail.
- Since the switch (2026-11-13, 102 checks): the bind to 0.0.0.0 named 0.0.0.0; a UDP connect to
  192.0.2.1 (TEST-NET-1, no packet sent) answers what the host answers (0 with a default route,
  ENETUNREACH 51 without: both seen, the container's bridge and `--network none`); bind
  192.0.2.5 the host's EADDRNOTAVAIL; `sendto` and `sendmsg` to the host's own address reach the
  socket bound on 0.0.0.0 (skipped with no address past loopback); `IP_DONTFRAG` on and off read
  back as `IP_PMTUDISC_DO` / `WANT`. Control: the UDP connect expected to answer the other way
  must fail; built against the previous `kernel_socket.c` the test fails 7 checks.
- Board `20261109-214844-system`: run-a, run-b 45 s exit 0, run-c unchanged; nothing the titles
  import left unbound in libkernel / libScePosix sockets: unbound functions at start-up A 247 ->
  240, B 38 -> 23, C 386 -> 370, H 64 -> 43 (its libkernel 21 -> 0). H stops at libSceNet
  `sceNetSocket` (its store worker; class B, the next family).

## Lot 10: `inet_pton`, `sendmsg`, `recvmsg` under libScePosix (2026-11-10)

Scope: the three class A rows of `private/coverage/unbound10.tsv`: `inet_pton` (`4n51s0zEf0c`,
titles A and C), `recvmsg` (`hI7oVeOluPM`) and `sendmsg` (`aNeavPDNKzA`, title A). Read offline at
the call sites; nothing measured on a PS5.

- **`inet_pton`** is libkernel's `__inet_pton` under its own name and NID: the same function
  (`ariel_inet_pton`). Every call site asks family 2: title A's `Il2cppUserAssemblies.prx`
  (`+0x24697d`, `+0x2469bb`, `+0x2469dc`, `+0x2975b2`, `+0x297697`, `+0x2985b9`, through its stub
  at `+0x2b8a70`) and title C's `eboot.bin+0x8e233b` (stub `+0x6db8890`), which tests the answer
  for 0.
- **`sendmsg` / `recvmsg`**: title A's socket layer sends and receives a list of buffers through
  them (`Il2cppUserAssemblies.prx+0x248549` and `+0x248774`): it builds a zeroed 0x40-byte frame,
  stores the iovec array at +16 and its count at +24, no name and no control data, and passes
  `(fd, &header, flags)`. The send's flags are the title's own `& 6` (PEEK, DONTROUTE) with
  `MSG_NOSIGNAL` 0x20000 always ORed in; both retry on -1 with errno EINTR 4.
- **The header**: FreeBSD's `msghdr` (`socket.h:407-415`) is 48 bytes, `name` +0, `namelen` u32
  +8, `iov` +16, `iovlen` int +24, `control` +32, `controllen` u32 +40, `flags` int +44 (AnyPS5's
  `GuestMsghdr`, `Api.hpp:37-45`, the same). Linux's has `size_t` `iovlen` and `controllen` (56
  bytes), so Ariel rebuilds it; the iovec `{base, size_t len}` is the same on both and is passed as
  it is.
- **Refusals** (`sys_sendmsg` / `sys_recvmsg`, `kern_sendit` / `kern_recvit`,
  `uipc_syscalls.c`): a null header EFAULT 14; an `iovlen` past `UIO_MAXIOV` 1024, or below 0
  (`copyiniov` takes it unsigned), EMSGSIZE 40 (AnyPS5 `Udp.cpp:2305` the same); a total length
  past `SSIZE_MAX` EINVAL 22. A destination name follows `sendto`'s rules (the address checks and
  the loopback rule above). Message flags as `send` / `recv`.
- **The header back** (`sys_recvmsg` copies the whole header out): `namelen` the bytes of the
  sender copied, `min(namelen, sa_len)`, 0 for a connected stream; `controllen` 0; `flags` the
  call's flags with what the receive found ORed in (`soreceive`'s `*flagsp |= flags`): EOR 8,
  TRUNC 0x10, CTRUNC 0x20, OOB 1. A datagram longer than the buffers is cut and marks TRUNC.
- **Control data stops**: a send with control bytes, or a receive offering a control buffer,
  stops naming itself. No title has shown one; on an internet socket the console would deliver
  only what `IP_RECVDSTADDR` / `IPV6_RECVPKTINFO` ask for, and those are taken with no effect;
  descriptor passing on a local socket (AnyPS5 implements `SCM_RIGHTS`) has no caller yet.
- Test: `test_ksocket.c` 82 -> 98 checks: two buffers sent, received scattered over 2 + 8 bytes
  with the sender back; a 7-byte datagram into 4 (TRUNC with DONTWAIT kept in the flags, no
  name); 1025 and -1 buffers EMSGSIZE; past `SSIZE_MAX` EINVAL; 10.0.0.1 ENETUNREACH; a null
  header EFAULT; a stream's `namelen` 0; the two control-data stops. Control 2: the flags read at
  Linux's offset (+48 of a 56-byte header) must not show TRUNC, and do not.
- Count: unbound 396 -> 393 (A 268, B 19, C 297, H 38; `private/coverage/unbound11.tsv`). On the
  board: title A reaches neither call in its 45 s today (lots 4-8 were not reached either).
