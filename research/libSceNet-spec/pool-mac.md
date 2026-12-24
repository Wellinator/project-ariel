# libSceNet specification: the scope and sources, the memory pool calls and the MAC address

Part of [the libSceNet specification](../libSceNet-spec.md).

Scope: the libSceNet functions titles A and C call, as Ariel supplies them (`system/libs/net.c`).
Title A's `PSN.prx` imports 10 libSceNet functions (sockets, `sceNetInetNtop`, three not named
yet); it calls `sceNetPoolCreate` first, in its initialisation (`PSN.prx+0x2ecfc`). Title C asks
the MAC address in its engine start (`eboot.bin+0x19557`).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone, for `sceNetPoolCreate` and the MAC flags; rank 4 for the pool statistics (marked there).

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceNet/Export.cpp`, its note `docs/dev/debt/libSceNet.md`). Kyty `4733b7e` has
none of these
functions. Nothing here was measured on a PS5 by this project.

The NP is offline (the author's decision, 2026-11-07): what a title creates locally works. The
network itself is real since `docs/DECISIONS.md` 2026-11-10 (only PSN stays signed out); the
sockets reach it since 2026-11-13 (`sdk/PROPOSAL-net.md` step 2, the switch).

## sceNetPoolCreate

- `int f(const char *name, int size, int flags)`: a numbered memory pool the library's later calls
  draw from. Ids count up from 1 (AnyPS5 Export.cpp:415); the size is kept, the name and flags are
  not checked. A size of 0 or less sets the title's errno to EINVAL (22) and answers `0x80410116`,
  the library's error base `0x80410100` with the errno in the low byte (Export.cpp:110, :135,
  :446-449).
- Ariel's network calls take memory from the host: the pool is only its number and size. Pool ids count
  up and are not reused (AnyPS5 Export.cpp:415); more than 64 live pools stop the run (the
  console's limit is not known). Until 2026-11-15 the 65th id stopped, destroyed pools
  included: title H makes and destroys a pool per request (`20261115-103536-system`).

## sceNetPoolDestroy and sceNetGetMemoryPoolStats (title C, 2026-11-11)

- `int sceNetPoolDestroy(int memid)`: a pool that does not exist sets errno EBADF (9) and answers
  `0x80410109` (AnyPS5 Export.cpp:1122-1125). The id is not given out again: ids keep counting.
- `int sceNetGetMemoryPoolStats(int memid, SceNetMemoryPoolStats *stats)`: three `size_t`, the
  pool's size, its peak use and its current use (AnyPS5 `include/Net.hpp:192-196`,
  Export.cpp:2354-2365). The pool is checked first (EBADF), then the pointer (EINVAL). AnyPS5's
  note (`docs/dev/debt/libSceNet.md:36`) gives a PS5 of firmware 13.60 as the source of the layout
  and the codes, and says that console reports 4 bytes in use for a new Net pool, where AnyPS5
  answers 0. Ariel answers 4 for the current use and 4 for the peak: the peak is at least the
  current use, its own value was not given (level 4 for the 4, the peak inferred).
- C calls the stats from a statistics routine (`eboot.bin+0x13f4ad9`, after the Ssl and Http2
  stats into 24-byte buffers) and does not test the answer. It destroys pools at five sites.

## sceNetGetMacAddress (title C, 2026-11-11)

- `int sceNetGetMacAddress(SceNetEtherAddr *addr, int flags)`: six bytes. A null address or flags
  other than 0 set EINVAL and answer `0x80410116`, the address untouched (AnyPS5
  Export.cpp:2670-2678, its test `core/libs/tests/GuestSceNet.cpp:900-911`). What another flags
  value means on the console is not known.
- **The address is the board's** (the decision of 2026-11-10, `docs/DECISIONS.md`: the network is
  real): the console answers its own Ethernet adapter's. Ariel takes, under `/sys/class/net`, the
  interfaces with a device behind them (not a bridge, veth or tunnel), of type 1 (`ARPHRD_ETHER`,
  `linux/if_arp.h`) and not wireless (no `wireless` or `phy80211` entry), and the lowest ifindex
  of those. It is read once. A host with none stops the run, named (a PS5 always has one).
  AnyPS5 answers a made-up address (`02:50:53:35:00:01`, "without exposing the host adapter"):
  Ariel departs from AnyPS5 there, not from the console.
- An address the title cannot write faults in the title (Ariel's trap names it); AnyPS5 answers
  EFAULT; the console's answer is not measured (its note, line 57).
- The log names the interface and only the address's vendor half (the address identifies the
  board).
- C's call site (`eboot.bin+0x19557`, flags 0): on 0 it copies the 6 bytes into a byte array of 6;
  on an error it keeps the array empty and goes on.
