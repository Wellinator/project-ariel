# libSceNet specification (Part III step 5, 2026-11-07)

The libSceNet functions titles A, C and H call, as Ariel supplies them (`system/libs/net.c`): the memory pool,
the MAC address, sockets on the kernel's own (1A), the resolver (3A), epoll, the socket record and abort and
byte order, with their sources, evidence levels, tests and board runs. Split by subject (`docs/DOC-RULES.md`).

- [pool-mac](libSceNet-spec/pool-mac.md): The scope and sources, the memory pool calls and the MAC address.
- [sockets-resolver](libSceNet-spec/sockets-resolver.md): The sockets (1A), the library timeouts and the resolver (3A).
- [class-b-steps-1-3](libSceNet-spec/class-b-steps-1-3.md): Class B steps 1 to 3: the other socket calls, address text, epoll, resolver status and records.
- [class-b-steps-4-6](libSceNet-spec/class-b-steps-4-6.md): Class B steps 4 to 6: the socket record, the socket abort, byte order.
- [title-e](libSceNet-spec/title-e.md): Title E's lot: `sceNetShutdown`, `sceNetEtherNtostr`, the `in6addr_any` / `in6addr_loopback` data objects.
- [test-board](libSceNet-spec/test-board.md): The test plan (`system/test_net.c`) and the board runs.
