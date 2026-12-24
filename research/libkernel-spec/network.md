# libkernel spec: network

Scope: the 15 BSD socket functions the two titles import from `libScePosix` (all from the
executable, none from the title's `libc.prx`; NIDs and importers in `functions.json`): `socket`,
`bind`, `listen`, `accept`, `connect`, `send`, `sendto`, `recv`, `recvfrom`, `setsockopt`,
`shutdown`, `getsockname`, `getpeername`, `select`, `inet_pton`. `close`, `fcntl` and `ioctl` on a
socket belong to the file group. Sources, both evidence level 3 (`docs/PS5-ALIGNMENT.md`): AnyPS5
commit `6c1efc7` (GPL-2.0-only, described here, not copied), which implements all 15 in its
libkernel module (`core/libs/prx/libkernel/Socket/`), and Kyty commit `4733b7e`, which maps the
`Posix` library onto libkernel (`Kyty source/emulator/src/Kernel/Pthread.cpp:2572`) but implements
none of these 15 (no hit for any of the 15 NIDs or names in its tree); Kyty only contributes the
errno and SCE error tables and its libSceNet/NetCtl stubs. Behaviour attributed "to the PS5" below
is the AnyPS5 model, not a hardware observation.

## Cross-cutting facts

**Return convention.** These are plain POSIX entry points: failure returns -1 (or a null pointer)
and stores a FreeBSD errno number in the thread's errno (AnyPS5 `core/libs/prx/libkernel/Socket/src/Udp.cpp:77`;
errno cell `core/libs/prx/libc/src/Process.cpp:244`; Kyty `source/emulator/include/Emulator/Libs/Errno.h:11-34`,
thread-local cell `source/emulator/src/Libs/Errno.cpp:7-12`). They do **not** return SCE codes. For
contrast, the SCE forms of the same errno are `0x80020000 + errno` for libkernel `sceKernel*`
calls (Kyty `Errno.h:192-197`) and `0x80410100 + errno` for libSceNet `sceNet*` calls (Kyty
`Errno.h:400-459`, e.g. `NET_ERROR_EBADF = 0x80410109`).

**errno values are FreeBSD's, not Linux's.** AnyPS5's host-to-guest table (Linux branch,
`Socket/include/SocketError.hpp:50-93`) and Kyty's `POSIX_E*` constants (`Errno.h:67-133`) agree:
EPERM 1, EINTR 4, EIO 5, EBADF 9, ENOMEM 12, EACCES 13, EFAULT 14, EINVAL 22, ENFILE 23, EMFILE 24,
EPIPE 32, EAGAIN/EWOULDBLOCK 35, EINPROGRESS 36, EALREADY 37, ENOTSOCK 38, EDESTADDRREQ 39,
EMSGSIZE 40, EPROTOTYPE 41, ENOPROTOOPT 42, EPROTONOSUPPORT 43, ESOCKTNOSUPPORT 44, EOPNOTSUPP 45,
EPFNOSUPPORT 46, EAFNOSUPPORT 47, EADDRINUSE 48, EADDRNOTAVAIL 49, ENETDOWN 50, ENETUNREACH 51,
ENETRESET 52, ECONNABORTED 53, ECONNRESET 54, ENOBUFS 55, EISCONN 56, ENOTCONN 57, ESHUTDOWN 58,
ETOOMANYREFS 59, ETIMEDOUT 60, ECONNREFUSED 61, ENAMETOOLONG 63 (`Udp.cpp:300`), EHOSTDOWN 64,
EHOSTUNREACH 65, EPROTO 92. Unknown host errors become EIO 5 (`SocketError.hpp:95`). One internal
disagreement: AnyPS5's Windows branch maps WSAESHUTDOWN to 32 (`SocketError.hpp:44`), its Linux
branch ESHUTDOWN to 58 (`:87`); Kyty `POSIX_ESHUTDOWN = 58` (`Errno.h:126`). Linux numbers differ
for most of these (EAGAIN is 11 on Linux), so Ariel needs a Linux-to-FreeBSD table built from the
Linux symbolic names, never numbers copied across.

**sockaddr layout (FreeBSD, with `sa_len`).** Byte 0 is the length, byte 1 the family (one byte);
Linux has no length byte and a 16-bit family at offset 0. AnyPS5 `Udp.cpp:304-330` (in) and
`:516-534` (out):

| Guest struct | Size | Bytes |
|---|---|---|
| `sockaddr_in` | 16 | `[0]`=16, `[1]`=AF_INET 2, `[2..3]` port (network order), `[4..7]` address, rest zero |
| `sockaddr_in6` | 28 | `[0]`=28, `[1]`=AF_INET6 28, `[2..3]` port, `[4..7]` flowinfo, `[8..23]` address, `[24..27]` scope id |

Input checks (`Udp.cpp:299-303`, `:304-330`): null pointer EFAULT, length < 2 EINVAL, length > 255
ENAMETOOLONG; for an inet socket the length must be exactly 16 / 28 (EINVAL) and byte 1 must match
the socket's family (EAFNOSUPPORT). Output: the guest form is copied truncated to the caller's
capacity and the length cell is set to the copied size (`Udp.cpp:530-533`, `:1815-1822`).

**Constants (guest values, AnyPS5).**

| Kind | Values | Source |
|---|---|---|
| Families | AF_UNIX 1, AF_INET 2, AF_INET6 28 | `Udp.cpp:881`, `AddressConversion.cpp:10-11` |
| Types | SOCK_STREAM 1, SOCK_DGRAM 2, 3 (raw: refused), 5 (seqpacket, socketpair only) | `Udp.cpp:1497-1500`, `:1548` |
| Type flags | SOCK_CLOEXEC 0x10000000, SOCK_NONBLOCK 0x20000000 | `Udp.cpp:882-883` |
| Protocols / levels | IPPROTO_IP 0, IPPROTO_TCP 6, IPPROTO_UDP 17, IPPROTO_IPV6 41, SOL_SOCKET 0xffff | `Udp.cpp:1462`, `:1498`, `:2053` |
| MSG_* | MSG_PEEK 0x2, MSG_WAITALL 0x40, MSG_DONTWAIT 0x80, MSG_NOSIGNAL 0x20000 | `Udp.cpp:79-82` |
| SOL_SOCKET options | SO_ACCEPTCONN 0x2, SO_REUSEADDR 0x4, SO_KEEPALIVE 0x8, SO_DONTROUTE 0x10, SO_BROADCAST 0x20, SO_LINGER 0x80, SO_OOBINLINE 0x100, SO_REUSEPORT 0x200, SO_NOSIGPIPE 0x800, SO_ACCEPTFILTER 0x1000, SO_SNDBUF 0x1001, SO_RCVBUF 0x1002, SO_SNDLOWAT 0x1003, SO_RCVLOWAT 0x1004, SO_SNDTIMEO 0x1005, SO_RCVTIMEO 0x1006, SO_ERROR 0x1007, SO_TYPE 0x1008, **SO_NBIO 0x1200** (Sony-specific: non-blocking by option) | `Socket/src/SocketOptions.cpp:25-46` |
| IP options | IP_TOS 3, IP_TTL 4, IP_RECVDSTADDR 7, IP_MULTICAST_IF 9, IP_MULTICAST_TTL 10, IP_MULTICAST_LOOP 11, IP_ADD_MEMBERSHIP 12, IP_DROP_MEMBERSHIP 13, IP_RECVIF 20, IP_RECVTTL 65, IPV6_V6ONLY 27 | `SocketOptions.cpp:62-72` |
| TCP options | TCP_NODELAY 1, TCP_MAXSEG 2, TCP_NOPUSH 4, TCP_NOOPT 8, TCP_KEEPIDLE 0x100, TCP_KEEPINTVL 0x200, TCP_KEEPCNT 0x400 | `SocketOptions.cpp:45-55` |
| Option structs | `linger` = {int32 l_onoff, int32 l_linger}; `timeval` = {int64 sec, int64 usec} | `SocketOptions.cpp:88-96`, `Socket.cpp:35-38` |

Linux equivalents differ for every SOL_SOCKET, MSG_* and type-flag value; Ariel translates by name
using the host headers.

**Descriptors.** A socket is a file descriptor in the same namespace as files: AnyPS5 on Linux
gives the guest the number of a duplicate of the host socket (`Udp.cpp:243-244`), and `close`,
`fcntl`, `ioctl` and `select` accept it. libSceNet sockets (`sceNetSocket`) are a separate layer
that AnyPS5 lets these POSIX calls reach through hooks (`Socket.cpp:154-210`; `setsockopt`
`Udp.cpp:1457-1459`, `bind`/`sendto`/`recvfrom` via `ForwardsFor`). Title A also imports libSceNet
(26 symbols, `research/A-report.md`), so the two layers may share descriptors there. A non-socket
descriptor gives ENOTSOCK, a closed one EBADF (`Udp.cpp:292-298`).

**Network policy for these titles.** Option 6 of `sdk/PROPOSAL-title-loader.md` stubs network
*services* (NP, web, commerce) as "offline"; BSD sockets are a kernel facility, not a service. The
"is the console online" question a title asks goes through libSceNetCtl (Kyty answers
`sceNetCtlGetState` with 0 = disconnected, `source/emulator/src/Network.cpp:1399-1408`), not through
these calls. Title A is a Unity title that also imports libSceNet, libSceHttp2, libSceSsl and
libSceNpWebApi2 (`research/A-report.md`), so its sockets plausibly serve the engine's own
networking or HTTP stack; title B imports `bind`/`listen`/`accept`, so it plausibly opens a
listening socket (a debug or player-connection server is a guess, not observed). Neither needs the
internet to start as far as the import list shows. Proposed Ariel policy: real Linux sockets with
loopback working (so in-process listener/client pairs behave), and every outbound
`connect`/`sendto` to a non-loopback address refused while Ariel is offline. Which errno a PS5 with
no link returns is not in the sources (open question below).

## Summary

| Function | Library | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| socket | libScePosix | A, B (exe) | adapt | Linux `socket` with AF/type/flag translation; IPv6 sockets get `IPV6_V6ONLY`=1; per-socket state (no-sigpipe, timeouts) |
| bind | libScePosix | B (exe) | host | Guest sockaddr to Linux sockaddr, Linux `bind`, errno to FreeBSD |
| listen | libScePosix | B (exe) | host | Linux `listen`; non-stream EOPNOTSUPP; host EISCONN reported as EINVAL |
| accept | libScePosix | B (exe) | adapt | Linux `accept4`; new socket inherits the listener's Ariel state; peer address in guest form |
| connect | libScePosix | A, B (exe) | adapt | Guest sockaddr to Linux, offline gate for non-loopback, Linux `connect`, errno map |
| getpeername | libScePosix | B (exe) | host | Linux `getpeername`, result rewritten to guest sockaddr |
| getsockname | libScePosix | B (exe) | host | Linux `getsockname`, result rewritten to guest sockaddr |
| inet_pton | libScePosix | A (exe) | host | Linux `inet_pton` with AF 2/28 to AF_INET/AF_INET6; bytes are identical |
| recv | libScePosix | A, B (exe) | host | Linux `recv`, MSG_* translated, unknown flags EOPNOTSUPP, errno map |
| recvfrom | libScePosix | B (exe) | host | Linux `recvfrom`, MSG_* translated, source address in guest form |
| select | libScePosix | A, B (exe) | adapt | Linux `select`/`poll` on the same descriptor numbers; fd_set and timeval layouts match; non-host descriptors handled by Ariel |
| send | libScePosix | A, B (exe) | adapt | Linux `send`, MSG_NOSIGNAL added when SO_NOSIGPIPE is set, errno map |
| sendto | libScePosix | B (exe) | adapt | As send, plus guest sockaddr and the offline gate |
| setsockopt | libScePosix | A, B (exe) | adapt | Option table guest to Linux; SO_NOSIGPIPE and SO_NBIO handled by Ariel |
| shutdown | libScePosix | A, B (exe) | host | Linux `shutdown` (how 0..2 is the same); unconnected datagram reports ENOTCONN |

### socket

- **Signature:** `int socket(int family, int type, int protocol)` (AnyPS5 `include/Api.hpp:617`).
- **On the PS5:** only AF_INET 2 and AF_INET6 28 are accepted (EAFNOSUPPORT otherwise; AF_UNIX
  only through `socketpair`). Type may carry SOCK_CLOEXEC / SOCK_NONBLOCK; base type 1 maps to
  stream, 2 to datagram; type 0 or 3 gives EPROTONOSUPPORT, any other base type EPROTOTYPE when
  protocol is 0; protocol must be 0 or the type's own (6 TCP, 17 UDP), else EPROTONOSUPPORT.
  IPv6 sockets are created v6-only. Default option state includes TTL 64, multicast TTL 1, TCP
  MSS 536 (1220 for IPv6) (`Socket/include/SocketOptions.hpp:17-21`; `Udp.cpp:1522`).
- **Errors:** EAFNOSUPPORT, EPROTOTYPE, EPROTONOSUPPORT, EMFILE, ENOMEM, host errors mapped.
- **Ariel on Linux:** translate family (2 to `AF_INET`, 28 to `AF_INET6`), type and the two flag
  bits to `SOCK_CLOEXEC`/`SOCK_NONBLOCK`, call `socket`, set `IPV6_V6ONLY` on IPv6 (Linux default
  differs), create Ariel's per-descriptor record (no-sigpipe flag, guest family/type).
- **Sources:** AnyPS5 `core/libs/prx/libkernel/Socket/src/Udp.cpp:1493-1533`, `:881-883`.
- **Open questions:** whether v6-only is really the PS5 default (FreeBSD semantics: the
  `net.inet6.ip6.v6only` default is 1; not checked in a source).

### bind

- **Signature:** `int bind(int s, const struct sockaddr *addr, socklen_t len)` with `socklen_t`
  = `uint32_t` (AnyPS5 `include/Api.hpp:625`).
- **On the PS5:** validates the guest sockaddr (cross-cutting rules), refuses a multicast address
  on a stream socket (EAFNOSUPPORT), then binds. An IPv6 datagram socket given a longer v4-mapped
  address is accepted when not v6-only (`Udp.cpp:331-340`).
- **Errors:** EFAULT, EINVAL, ENAMETOOLONG, EAFNOSUPPORT, EBADF, ENOTSOCK, EADDRINUSE,
  EADDRNOTAVAIL, EACCES (mapped from host).
- **Ariel on Linux:** convert the sockaddr, `bind`, map errno. Binding to any local address is
  allowed offline (it does not leave the machine).
- **Sources:** AnyPS5 `Udp.cpp:1751-1773`, `:299-330`.

### listen

- **Signature:** `int listen(int s, int backlog)` (AnyPS5 `include/Api.hpp:621`).
- **On the PS5:** stream sockets only (EOPNOTSUPP otherwise); a host EISCONN is reported as
  EINVAL.
- **Errors:** EBADF, ENOTSOCK, EOPNOTSUPP, EINVAL.
- **Ariel on Linux:** `listen` with the same backlog; same two rewrites.
- **Sources:** AnyPS5 `Udp.cpp:1665-1672`.

### accept

- **Signature:** `int accept(int s, struct sockaddr *addr, socklen_t *addrlen)` (AnyPS5
  `include/Api.hpp:622`).
- **On the PS5:** stream listener only; `addr` without `addrlen` is EINVAL. The new socket
  inherits the listener's non-blocking mode, no-sigpipe flag, timeouts, buffer sizes, low-water
  marks, TTL/TOS, keep-alive settings and some socket flags; the peer is returned in guest form.
- **Errors:** EINVAL, EBADF, ENOTSOCK, EAGAIN (non-blocking), ECONNABORTED, EMFILE, ENOMEM.
- **Ariel on Linux:** `accept4` (Linux does not inherit O_NONBLOCK on accept, so pass
  `SOCK_NONBLOCK` when the listener is non-blocking), copy Ariel's per-socket state, convert the
  peer address.
- **Sources:** AnyPS5 `Udp.cpp:1673-1715`.

### connect

- **Signature:** `int connect(int s, const struct sockaddr *name, socklen_t namelen)` (AnyPS5
  `include/Api.hpp:620`).
- **On the PS5:** address checked as for `bind`. On a datagram socket a family byte of 0
  (AF_UNSPEC) disconnects. A listening stream socket gives EOPNOTSUPP. An all-zero IPv6 address
  is replaced by loopback. A stream connect to a multicast address is EAFNOSUPPORT. A non-blocking
  stream connect reports EINPROGRESS (36).
- **Errors:** EFAULT, EINVAL, ENAMETOOLONG, EAFNOSUPPORT, EOPNOTSUPP, EINPROGRESS, EALREADY,
  EISCONN, ECONNREFUSED, ETIMEDOUT, ENETUNREACH, EHOSTUNREACH (mapped).
- **Ariel on Linux:** convert the address (AF_UNSPEC disconnect becomes a Linux connect with
  `AF_UNSPEC`), apply the zero-IPv6-to-loopback rewrite, apply the offline gate (non-loopback
  destination refused while offline), `connect`, map errno.
- **Sources:** AnyPS5 `Udp.cpp:1621-1664`.
- **Open questions:** the errno a PS5 without a link returns for an outbound connect (ENETUNREACH
  51 or ENETDOWN 50 are the candidates; not in the sources).

### getpeername

- **Signature:** `int getpeername(int s, struct sockaddr *name, socklen_t *namelen)` (AnyPS5
  `include/Api.hpp:628`).
- **On the PS5:** host peer address rewritten to guest form, truncated to the capacity; the length
  cell receives the copied size.
- **Errors:** EFAULT, EBADF, ENOTSOCK, ENOTCONN.
- **Ariel on Linux:** `getpeername` into a `sockaddr_storage`, convert, map errno.
- **Sources:** AnyPS5 `Udp.cpp:1850-1861`, `:1815-1822`.

### getsockname

- **Signature:** `int getsockname(int s, struct sockaddr *name, socklen_t *namelen)` (AnyPS5
  `include/Api.hpp:627`).
- **On the PS5:** as `getpeername` for the local address; after a datagram disconnect the local
  address is reported with the IP part cleared (`Udp.cpp:372-380`).
- **Errors:** EFAULT, EBADF, ENOTSOCK.
- **Ariel on Linux:** `getsockname`, convert. Linux already reports the wildcard after an
  `AF_UNSPEC` disconnect on UDP (FreeBSD semantics comparison not checked in a source).
- **Sources:** AnyPS5 `Udp.cpp:1824-1849`, `:372-380`.

### inet_pton

- **Signature:** `int inet_pton(int af, const char *src, void *dst)` (AnyPS5 `include/Api.hpp:611`).
- **On the PS5:** AF 2 parses a strict four-part dotted decimal into 4 bytes, AF 28 an IPv6 text
  (with an optional trailing dotted quad) into 16 bytes; returns 1 on success, 0 on bad text,
  -1 with EAFNOSUPPORT for another family. Kyty has only the libSceNet variant
  `sceNetInetPton` (NID `8Kcp5d-q1Uo`), not this NID, and it only accepts `"127.0.0.1"`
  (`source/emulator/src/Network.cpp:836-850`, `Libs/LibNet.cpp:70`).
- **Errors:** EAFNOSUPPORT.
- **Ariel on Linux:** glibc `inet_pton` with the family translated; the output bytes are the same
  network-order bytes.
- **Sources:** AnyPS5 `Socket/src/AddressConversion.cpp:191-206`, `:28-39`, `Socket.cpp:150-152`.

### recv

- **Signature:** `ssize_t recv(int s, void *buf, size_t len, int flags)` (AnyPS5
  `include/Api.hpp:624`, returns `int64`).
- **On the PS5:** accepted flags are MSG_PEEK, MSG_WAITALL, MSG_DONTWAIT; anything else is
  EOPNOTSUPP. Length above INT_MAX is EMSGSIZE; null buffer with a length is EFAULT. MSG_WAITALL
  only applies to stream sockets. SO_RCVTIMEO expiry gives EAGAIN. After `shutdown` of the read
  side it returns 0.
- **Errors:** EBADF, ENOTSOCK, EOPNOTSUPP, EMSGSIZE, EFAULT, EAGAIN, ECONNRESET, ENOTCONN.
- **Ariel on Linux:** translate the three flags to Linux `MSG_PEEK`/`MSG_WAITALL`/`MSG_DONTWAIT`,
  reject others, `recv`, map errno. Linux honours `SO_RCVTIMEO` natively with the same timeval
  layout, so no emulation is needed if the option is passed through.
- **Sources:** AnyPS5 `Udp.cpp:1730-1750`, `:79-100`, `:969-1000`.

### recvfrom

- **Signature:** `ssize_t recvfrom(int s, void *buf, size_t len, int flags, struct sockaddr *from,
  socklen_t *fromlen)` (AnyPS5 `include/Api.hpp:632`).
- **On the PS5:** as `recv`; `from` without `fromlen` is EFAULT; the source address is written in
  guest form and truncated to the capacity. With `from` null and `fromlen` set, the length cell is
  left at the caller's capacity.
- **Errors:** as `recv`, plus EFAULT for the address cells.
- **Ariel on Linux:** `recvfrom` into a `sockaddr_storage`, convert.
- **Sources:** AnyPS5 `Udp.cpp:1970-2035`.

### select

- **Signature:** `int select(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
  struct timeval *timeout)` (AnyPS5 `include/Api.hpp:612`).
- **On the PS5:** `nfds` 0..1024, the sets are bit arrays in 64-bit words (descriptor d is bit
  d%64 of word d/64), `timeval` is {int64 sec, int64 usec}; negative or out-of-range timeout is
  EINVAL. Works on sockets, kqueues, files, pipes and the random device. On return the bits not
  ready are cleared and the count of ready bits (summed over the three sets) is returned; timeout
  returns 0 with all requested bits cleared; a null timeout waits forever. An unknown descriptor is
  EBADF.
- **Errors:** EINVAL, EBADF, EINTR (mapped).
- **Ariel on Linux:** the fd_set and timeval layouts equal glibc's on x86-64 (1024 bits, 16-byte
  timeval), so when every requested descriptor is a real Linux descriptor at the same number,
  Linux `select` can be called on the guest's sets directly, with errno mapped. Descriptors that
  Ariel emulates (kqueue, any libSceNet layer) need a poll split as AnyPS5 does.
- **Sources:** AnyPS5 `Socket/src/Socket.cpp:28-62`, `:212-359`.
- **Open questions:** whether Ariel's descriptor model (file group) keeps guest numbers equal to
  Linux numbers; the passthrough depends on it.

### send

- **Signature:** `ssize_t send(int s, const void *msg, size_t len, int flags)` (AnyPS5
  `include/Api.hpp:623`).
- **On the PS5:** accepted flags are MSG_NOSIGNAL and MSG_DONTWAIT (anything else EOPNOTSUPP);
  length above INT_MAX EMSGSIZE; a stream socket never connected gives ENOTCONN; null buffer with a
  length EFAULT; SO_NOSIGPIPE on the socket adds MSG_NOSIGNAL; SO_SNDTIMEO expiry gives EAGAIN.
- **Errors:** EBADF, ENOTSOCK, EOPNOTSUPP, EMSGSIZE, ENOTCONN, EFAULT, EAGAIN, EPIPE, ECONNRESET.
- **Ariel on Linux:** translate flags, OR in `MSG_NOSIGNAL` when the socket's no-sigpipe flag is
  set, `send`, map errno.
- **Sources:** AnyPS5 `Udp.cpp:1716-1729`, `:952-960`.

### sendto

- **Signature:** `ssize_t sendto(int s, const void *msg, size_t len, int flags,
  const struct sockaddr *to, socklen_t tolen)` (AnyPS5 `include/Api.hpp:631`).
- **On the PS5:** as `send`; with an address it is validated and converted, on a connected stream
  socket the address is ignored; no address with a non-zero length is EINVAL.
- **Errors:** as `send`, plus the sockaddr errors.
- **Ariel on Linux:** convert the address, apply the offline gate to non-loopback destinations
  (including broadcast and multicast), `sendto`, map errno.
- **Sources:** AnyPS5 `Udp.cpp:1921-1969`.

### setsockopt

- **Signature:** `int setsockopt(int s, int level, int optname, const void *optval,
  socklen_t optlen)` (AnyPS5 `include/Api.hpp:615`).
- **On the PS5:** null value with a length is EFAULT, a negative length EINVAL, a level other than
  SOL_SOCKET 0xffff, IP 0, TCP 6, IPv6 41 EINVAL. SO_SNDTIMEO/SO_RCVTIMEO take a 16-byte timeval
  (out of range EDOM 33); SO_LINGER takes {int32,int32} with 0..65535 seconds (EDOM otherwise);
  SO_NOSIGPIPE is per-socket state; SO_NBIO switches non-blocking mode; SO_ACCEPTFILTER on a
  listening socket is not implemented in AnyPS5.
- **Errors:** EFAULT, EINVAL, EDOM, ENOPROTOOPT, EBADF, ENOTSOCK.
- **Ariel on Linux:** a name table from the guest values above to Linux `SOL_SOCKET`/`SO_*`,
  `IPPROTO_*`, `IP_*`, `IPV6_*`, `TCP_*` constants, values passed through (int, linger and
  timeval layouts match x86-64 Linux); SO_NOSIGPIPE sets Ariel's flag (Linux has no such option);
  SO_NBIO becomes `fcntl(O_NONBLOCK)`. Unknown options are logged and answered ENOPROTOOPT.
- **Sources:** AnyPS5 `Udp.cpp:1452-1470`, `Socket/src/SocketOptions.cpp:25-96`, `:173-230`.
- **Open questions:** which options the titles actually set (to be logged by `ariel-run`).

### shutdown

- **Signature:** `int shutdown(int s, int how)` (AnyPS5 `include/Api.hpp:626`).
- **On the PS5:** `how` 0, 1, 2 (read, write, both), else EINVAL. On an unconnected datagram
  socket the side is still marked shut but the call returns ENOTCONN. Shutting the read side wakes
  readers and kqueue watchers.
- **Errors:** EINVAL, ENOTCONN, EBADF, ENOTSOCK.
- **Ariel on Linux:** `shutdown` (`SHUT_RD`/`WR`/`RDWR` are 0/1/2 on Linux too), map errno.
- **Sources:** AnyPS5 `Udp.cpp:1793-1813`.
