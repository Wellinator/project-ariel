# libSceNet specification: the test plan (`system/test_net.c`) and the board runs

Part of [the libSceNet specification](../libSceNet-spec.md).

## Test (`system/test_net.c`, in `make -C system check`)

Size 0 and -1 refused with errno 22 and no id used; the first pool is 1, the next 2. Control: a
refused call's answer must not pass a check that wants an id. Pool stats of pool 2 (size, 4 and
4, a fourth word untouched), a null pointer EINVAL, no pool before a null pointer EBADF, destroy
twice, ids not reused. MAC: flags 1, 0x10000, -1 and a null address refused with the address
untouched; the interface choice on fake `/sys/class/net` trees (the container's interfaces are not
a board's): the lowest ifindex among wired adapters, a five-byte address skipped. Control: a tree
with only a bridge, a wireless and a non-Ethernet link must give no address.
Sockets (29 checks, real sockets on the container's loopback): a `sceNetSocket` client connects
to a listener made with libkernel's calls, its bytes read by libkernel's `recv` and the answer by
`sceNetRecv`; the non-blocking switch and an empty receive `0x80410123` with both errno cells 35;
a connect past loopback `0x80410133`, errno 51; family 99 and type 5 refused; `AF_UNIX` and a
type with flag bits stop (in a fork, exit 7); each library closes the other's socket, a second
close and a file `EBADF`. Control: libkernel's own answer to the same connect (-1) must not pass
the libSceNet check. `test_net` 209 -> 239.
Step 2 (`test_net` 239 -> 297): the connect past loopback is now a UDP connect to 192.0.2.1
(TEST-NET-1, no packet sent) that must answer what the host answers, 0 with a default route and
`0x80410133` / 51 without one (both seen: the container's bridge, and `docker run --network none`,
298 checks); the error-base control moved to an 8-byte address (`0x80410116`, errno 22). Control:
the test built against the previous `kernel_socket.c` fails the connect check. The resolver: the
create / destroy ids and refusals, the argument checks in order with the result untouched, the
asynchronous flag and an unmapped failure (`EAI_FAIL`) stop; the host's own lookups of
`"127.0.0.1"` and `"localhost"`; then a fake lookup and fake `resolv.conf` files: found, ENOHOST
with errno 2, ETIMEDOUT with errno 60, ENODNS with no server; a 1.5 s lookup answers ETIMEDOUT
after 1 s (timeout 1 s, no retry; 900-1400 ms accepted) and is found with one retry
(1400-1900 ms). Control: AnyPS5's single answer (ENODNS for a missing name with a DNS server)
must not pass.
The library's timeouts (`test_net` 302 -> 319): `0x1106` 100 ms and `0x1105` 2.5 s read back
by libkernel's `getsockopt` as `{0, 100000}` and `{2, 500000}` (whole 20 ms, so Linux's jiffies
give them back exactly); a 2-byte value, a null one and -1 refused `0x80410116`, errno 22, the
timeouts left; a blocking receive with nothing sent answers `0x80410123` after 101 ms
(80-600 ms accepted); 0 clears it. Planted defects, each failing the test: no translation (the
run stops, exit 7), send and receive swapped (6 checks), milliseconds for microseconds (5), a
negative value taken (1), a 2-byte value taken (4).
The connect timeout (`test_net` 319 -> 348): a 2-byte, a null and a -1 value `0x80410116`, a file
`ENOTSOCK` `0x80410126`, a closed descriptor `EBADF`; 1 s and 0 connect to a listener that
accepts; against a loopback listener with backlog 0 and a full queue (Linux drops the SYN) 200 ms
answers `0x80410123`, errno 35, after 200 ms (180-1000 ms accepted), `SO_ERROR` 0, the socket
still blocking; the next connect `0x80410130`, errno 48, in under 100 ms; a third stops the run
(exit 7); a new socket on the same descriptor connects; a non-blocking socket answers
`EINPROGRESS` `0x80410124` at once. Planted defects, each failing the test: no expired state (3
checks), milliseconds for microseconds (1), `ETIMEDOUT` for `EAGAIN` (2), the state kept by
descriptor only (the reused descriptor stops the run, exit 7), the blocking mode not put back
(1), a negative value taken (1).
Class B, step 1 (`test_net` 348 -> 414, 66 checks, real sockets on the container's loopback): a
listener made with `sceNetBind` / `sceNetListen`, bound twice `0x80410116`, its name by
`sceNetGetsockname` (16 bytes, family 2, a port, 127.0.0.1; null address or length `0x80410116`),
`sceNetAccept` with an address and no length `0x80410116` at once, then a client accepted with
its peer address, bytes both ways; `0x1109` 0 on a fresh socket, `0x1106` 100 ms, `0x1105` 2.5 s
and `0x1109` 5 s read back as ints with length 4, a 2-byte length and null pointers `0x80410116`,
`SO_TYPE` through libkernel's table; listen on a datagram socket `0x8041012D`; a datagram by
`sceNetSendto` read by `sceNetRecvfrom` with the sender's address, the four null-pointer
refusals; the PS5's pton cases (the white space ends, leading space, `0x01`, `0xa0`, a leading
zero, the destination and the errno cell left on a failure, null destinations, the dotted IPv6
tail, space after hex IPv6) and the IPv6 null destination stopping (exit 7); ntop with 8 and 7
bytes (ENOSPC 28), a null destination, family 99, `::1`. Controls, each showing what the answer
would be without the library's rule: libkernel's `getsockopt` has no `0x1106` (it stops),
libkernel's `getsockname` answers EFAULT 14 to a null address, and the host's `inet_pton` fails
`"1.2.3.4 x"`.
Class B, step 2 (`test_net` 414 -> 466, 52 checks, real datagram sockets on the container's
loopback): create with a null name or flags 1 `0x80410116` and no id used, ids `0x4000`,
`0x4001`, not reused after a destroy; control's order (op 4, a null event, mask 0 on an epoll
that does not exist answer EINVAL, a delete there EBADF), a file, a closed descriptor and -1
EBADF; event bit `0x4` and a resolver id stop (forks, exit 7; IN|OUT|ERR|HUP does not); a wait
with nothing ready 0 at once and after 100 ms (80-600 ms accepted); a datagram gives one event
IN with reserved 0, the socket as ident, the registration's 64-bit data, the next slot untouched;
another epoll sees nothing; modify to OUT reports OUT only with the new data; added twice
`0x80410130`, modify or delete of one not registered `0x80410102`; maxevents 1 caps two ready
sockets at 1; a closed socket leaves the set; a thread waiting with no limit answers
`0x80410109` within 2 s of the destroy. Control: Linux's own `0x2` is not OUT. Planted defects,
each failing the test: OUT passed untranslated (6 checks), the epoll id checked before the op
(3), mask 0 taken (5), no wake on destroy (2), the data not kept (3), the timeout read as
nanoseconds (1).
Class B, step 3 (`test_net` 466 -> 521, 55 checks, fake lookups and the container's
`/etc/hosts`): GetError of a new resolver 0, a null status `0x80410116` before an unknown id, id 5
`0x80410109` with the status untouched; the status after a missing name `0x804101E6`, another
resolver's still 0, a refused call leaves it, 0 after a found name, `0x804101E2` after no answer,
a destroyed id EBADF, the id created again 0. MultipleRecords: 3 addresses give count and count4
3, each record the address, family 2 and zeros, records 4 to 10 and the reserved words 0; 12
addresses capped at 10 with the tenth in place; null name, null info, id 5 and a missing name
(status set) refused with info untouched; flags 1 and timeout -1 stop (forks, exit 7). Aton: the
fake name written with its end and the bytes after it untouched, len 18 (the name and its end)
taken and len 17 stopping; null address, null name, len 0 and -1 EINVAL, id 5 EBADF; no name
`0x804101E6` with errno 2 and `0x804101E1` with no DNS server, the name untouched; flags 1 and
timeout 999999 stop; a 1.5 s reverse lookup answers ETIMEDOUT after 1 s (900-1400 ms). The
board's own lookups: MultipleRecords of `"localhost"` gives 127.0.0.1, family 2; Aton of
127.0.0.1 gives a name starting `"localhost"`. Control: the address's numeric text (a lookup
without a name required) does not pass the name check. Planted defects, each failing the test:
a failure not stored as the status (3 checks), the status not reset on create (1), count4 not
written (2), only the first address (2), no family (2), the name without its end (1), a name
truncated to `len` (1), GetError checking the id before the null status (1).
Class B, step 4 (`test_net` 521 -> 557, 36 checks, real sockets on the container's loopback): a
listener made with libkernel's calls, a `sceNetSocket` client and the accepted end. Flags 1 and
0x80 EINVAL with the errno cell 22, flags 0x41 on a closed descriptor EINVAL (flags first), a
null info EINVAL, `n` 0 answers 0 with the buffer untouched, `n` -1 EINVAL, a closed descriptor
and a file EBADF, an AF_INET6 and an AF_UNIX socket EAFNOSUPPORT; `s` -1 and the listener stop
(forks, exit 7). The accepted end with `n` 2: 1, the second slot untouched, s, type 1, priority
0x10, queue 0, flags 1, local and remote 127.0.0.1 with the listener's and the client's ports in
network order, the buffers libkernel's `getsockopt` reads, every field without a source 0; 10
bytes sent: queue 10 (flags 0x40), 6 after reading 4; after the non-blocking switch (`0x1200`)
flags `0x200001`; the client end's ports the other way round. A bound datagram socket: type 2,
queue 0, no peer, its port; a datagram queued stops. Control: the board's `FIONREAD` on that
datagram socket is not the console's 26 (10 + 16). Planted defects, each failing the test:
priority 0, no NONBLOCK bit, `n` 0 EINVAL, a listening socket read, a datagram queue read, the
list not stopping, an IPv6 socket described, a port in host order, the queue not read, flags
checked after the null info.
Class B, step 5, step 1 of `sdk/PROPOSAL-net-abort.md` (`test_net` 568 -> 606, 38 checks, real
sockets on the container's loopback; `check_net_wait`): each blocked call runs in a thread with a
2 s guard (a call the wake does not end is freed by `shutdown`, so a defect cannot hang the
test). A wake with nothing waiting and of a closed descriptor wakes 0. A receive blocked 150 ms:
one call woken, `0x80410104`, errno cell 4; the same socket then receives 3 bytes. With a 1 s
`0x1106` the wake still answers EINTR, in under 900 ms; a 100 ms `0x1106` still answers
`0x80410123` after 80-600 ms. MSG_WAITALL gets 30 bytes from three pieces 50 ms apart; a 4 MiB
blocking stream send to a slow reader sends it all. A send blocked with nobody reading answers
the bytes it had sent (some, not all). An accept with the listener's `SO_RCVTIMEO` at 100 ms is
still waiting after 400 ms, then woken: -1, errno 4. A connect to a backlog-0 listener with a full
queue, woken: `0x80410104`, the socket still blocking, the next connect EALREADY `0x80410125`.
Control: the test built against the previous `kernel_socket.c` (with a `ariel_socket_wake` that
wakes nothing) fails 20 checks, the accept's 400 ms among them (Linux applied `SO_RCVTIMEO`), and
the guard ends every blocked call.
Step 2 of `sdk/PROPOSAL-net-abort.md` (`test_net` 606 -> 634, 28 checks; `check_net_abort`, the
same guarded threads): a closed descriptor, a file and -1 EBADF; nothing blocked ENOTBLK
`0x8041010F` with errno cell 15, the socket still sending; a receive blocked 150 ms: the abort 0,
the receive `0x80410104` with errno 4, then 5 bytes sent by the peer received on the same socket
and 4 sent back; a second abort ENOTBLK; a send blocked with nobody reading answers some of its
bytes; A's sequence: the close after the abort 0, the receive EINTR. In forks: flags 1 stops
(exit 7), flags 0 with nothing blocked does not; a socket in an epoll a thread waits on stops,
another socket in that epoll does not. Planted defects, each failing the test: AnyPS5's model
(`shutdown`, 0 always: 14 checks, the socket dead afterwards), no ENOTBLK (3), flags taken (1),
no epoll check (1).

## On the board

- `20261107-203606-system` (`run-a`): PSN.prx creates pool 1 (`"WebApiUserProfile"`, 0x4000 bytes),
  SSL context 1 (0x60000), HTTP/2 context 1 (0x80000, one request) and web API library context 1
  (0x80000); its `libSceNpCppWebApi.prx` maps 0x80000 bytes of flexible memory and initialises
  libSceJson2, then the title stops at libSceNpGameIntent `sceNpGameIntentInitialize` from
  `PSN.prx+0x5ff1`.
- `20261111-165406-system` (`run-c`): C makes pools 1 (`"simple"`, 0xa000) and 2 (0x4000), asks
  the MAC address with flags 0 and gets the board's `enp4s0`; it stops next at libSceShare
  `sceShareInitialize` (`eboot.bin+0x6882471`). Neither pool call was reached.
