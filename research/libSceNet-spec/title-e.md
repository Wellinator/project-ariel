# libSceNet specification: title E's lot (2026-11-25)

Part of [the libSceNet specification](../libSceNet-spec.md).

Four imports title E's modules have and nothing supplied: `sceNetShutdown` (its `libfmod.prx`),
`sceNetEtherNtostr`, `in6addr_any` and `in6addr_loopback` (its `eboot.bin`). Each NID is the hash
of its name (`tools/ps5scan` `nid()`, checked): `TSM6whtekok`, `v6M4txecCuo`, `ZRAJo-A-ukc`,
`XCuA-GqjA-k`. Code: `system/libs/net.c` (`sceNetShutdown` after `sceNetAccept`, the rest after the
byte-order calls). Sources level 3 (AnyPS5, `docs/PS5-ALIGNMENT.md`); nothing here was measured on
a console. Not run on the board.

## sceNetShutdown

`int sceNetShutdown(int s, int how)`:

- `how` outside 0..2 (`SHUT_RD`, `SHUT_WR`, `SHUT_RDWR`) `EINVAL` (`0x80410116`) before the
  descriptor is looked at.
- A descriptor that is not an open socket `EBADF` (`0x80410109`): AnyPS5 looks the socket up in its
  own table, which holds only sockets, as `sceNetSocketClose` already answers here.
- Else libkernel's `shutdown` on the same descriptor (1A, one socket table): its failure as
  `0x80410100 | errno` (an unconnected stream `ENOTCONN` 57); shutting the read side wakes the
  calls waiting to read (`kernel_socket.c`, as AnyPS5 marks the socket and notifies).

Source: AnyPS5 `5e58891` `core/libs/prx/libSceNet/Export.cpp:1877-1900` (`6c1efc7` `:1703-1726`),
its tests `core/libs/tests/GuestNetSocketState.cpp:37-38` (how -1 and 3 errno 22, a closed socket
9) and `GuestNetKernelForwards.cpp:188` (`SHUT_WR` answers 0). One difference from AnyPS5 that
Ariel does not copy: it marks the read side shut even when the host's `shutdown` failed; Ariel's
kernel call marks it only on success (the console's bookkeeping is not known either way).

## sceNetEtherNtostr

`int sceNetEtherNtostr(const SceNetEtherAddr *n, char *str, size_t len)`: the six bytes (AnyPS5
`core/libs/SceTypes.hpp:1417`, `uint8_t data[6]`) as `xx:xx:xx:xx:xx:xx`, lower-case hexadecimal,
17 characters and the terminator, 18 bytes whatever `len` is. A null address or text, or `len`
under 18, `EINVAL` with nothing written; a success leaves the errno cells alone. Source: AnyPS5
`5e58891` `Export.cpp:2878-2889` (`6c1efc7` `:2640-2646`, the same answers).

## in6addr_any, in6addr_loopback

Two data objects: a data import binds to the object's address (`nid_table.c`, "data objects", as
libkernel's `__stack_chk_guard`). Each is a `struct in6_addr`, the 128-bit address as 16 bytes in
network order (RFC 4291 section 2): `in6addr_any` `::` (all zero, 2.5.2), `in6addr_loopback` `::1`
(2.5.3). AnyPS5 `5e58891` `Export.cpp:3150-3151` (`6c1efc7` `:2900-2901`) exports both under these
names (its `_nid_postfix` suffix is dropped before hashing) with these 16 bytes; the 4-byte
alignment is the one it gives its `sce_net_` copies of the same constants (`:972-976`). The C
names are `ariel_in6addr_any` / `ariel_in6addr_loopback`, so they never meet the host's own
(`system/check_nids.py` accepts the `ariel_` prefix for a data object). Read-only, as `const`.

## Test (`system/test_net.c`, `check_net_title_e`; `test_net` 683 checks in all)

Shutdown on a loopback pair: how -1 and 3 `EINVAL` with errno cell 22, `EINVAL` checked before a
bad descriptor, -1 and a file `EBADF`, an unconnected stream `ENOTCONN`, `SHUT_WR` (the peer reads
the end, the other way still carries data), `SHUT_RD` (a read answers the end at once), `SHUT_RDWR`,
a closed socket `EBADF`. EtherNtostr: the text, 18 bytes written and the 19th untouched, `len` 18,
`len` 17 and the two null pointers `EINVAL` with nothing written, the errno cell untouched on a
success. The constants: equal to the host's `in6addr_any` / `in6addr_loopback`, read back as
`::` and `::1` by `inet_ntop`, 4-byte aligned. Controls: upper-case digits fail the text check;
`::1` with its last word in host (little-endian) order fails the loopback check.
