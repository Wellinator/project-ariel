# libSceNetCtl specification (Part III, title C, 2026-11-11)

Scope: the libSceNetCtl functions Ariel supplies (`system/libs/net_ctl.c`): `sceNetCtlGetInfo`
(since batch 3, title A) and the six title C needed next, `sceNetCtlRegisterCallback`,
`sceNetCtlUnregisterCallback`, `sceNetCtlCheckCallback`, `sceNetCtlGetState`,
`sceNetCtlGetNatInfo`, `sceNetCtlTerm`, title E's `sceNetCtlGetResult` (2026-11-25) and title E's
`GetInfo` codes 14 and 15 (2026-11-30), title I's `sceNetCtlInit` (2026-12-24). The
library is the title's view of the console's network connection: whether it has an IP address,
the connection's details, the NAT type, and callbacks that report a change. Class B of the coverage table (`docs/DECISIONS.md`, 2026-11-09).

## The state Ariel answers: the board's (since 2026-11-13)

Since `sdk/PROPOSAL-net.md` step 2 (option 2A, the switch, with the sockets and the resolver):
the console has an IP address when the board has a default route (`/proc/net/route`: destination
and mask 0, flag `RTF_UP`; `net/ipv4/fib_trie.c` `fib_route_seq_show`, `include/uapi/linux/
route.h`) whose interface is up, not loopback and holds an IPv4 address (`getifaddrs`); of
several, the lowest metric. Read at every call, so a pulled cable shows at the next check. With
no such route the answers below are the "no link" ones, the console with its cable out; with one
they are IP obtained:

- `GetState` 3 (IPOBTAINED), the callbacks hear event 3, and 1 again when the route goes.
- `GetInfo(1)` device: 0 wired, 1 wireless (the route's interface has a `wireless` or
  `phy80211` entry under `/sys/class/net`): title C's reading (it stores kind 7 for 0, 4 for 1)
  and AnyPS5's `NET_CTL_DEVICE_WIRED` 0. `GetInfo(4)` link: 1, connected (AnyPS5
  `Export.cpp:104`, level 3). The value is a 32-bit word at the start of the 256-byte info, the
  rest untouched (AnyPS5 `WriteInfoWord`, `:847-849`). `GetInfo(14)` IP address and
  `GetInfo(15)` netmask (since 2026-11-30, title E): the route's interface's IPv4 address and
  netmask as dotted text in the whole 16-byte member at the start of the info, zero bytes after
  the text, bytes 16 to 255 untouched (below, "Title E: GetInfo 14 and 15"). Another code stops
  the run, named: no title has asked one on a connected console (A's code is not recorded;
  AnyPS5 answers the host's address, mask, route and DNS as text, `:851-856`, `:1048-1076`).
- `GetNatInfo` stops, named: the console's STUN probe has no source (AnyPS5's own probe is its
  design, not a reading of the module).

The history: until 2026-11-13 Ariel answered as a console with no network link (the author's
choice, 2026-11-11). The network
decision of 2026-11-10 makes the network real, but Ariel's sockets still reach loopback only
(`system/libs/kernel_socket.c`, `ENETUNREACH` past it). A console that says "IP obtained" while
its sockets cannot leave the board would send a title down an online path that fails in a way no
console shows. So the state, the info and the NAT type all answer "no link", from one function
(`net_ctl_connected()`), and the real-network batch (`TODO/part3-title-h-runs.md`, "The real network") turns that
function into the board's state together with the sockets. A connected answer to `GetInfo` or
`GetNatInfo` stops the run, named, until that batch gives them a value.

A console with its cable out answers exactly this, so this is a console state, not a stub.

## Sources

None of them was measured on a PS5 by this project. Evidence levels per `docs/PS5-ALIGNMENT.md`,
"When the sources disagree".

- **AnyPS5** `6c1efc7` `core/libs/prx/libSceNetCtl/Export.cpp` and
  `docs/dev/debt/libSceNetCtl.md` (GPL-2.0: read, no code copied). The error codes, the callback
  table and the initialization note are its reading of the console's module (level 3); its
  answers on a connected host (the host interface, STUN probes) are its own and not used here.
- **AnyPS5** following **KytyPS5**'s state model (its debt note, "Functional"): each callback
  receives one event per change of state, the first on the first check after it registers.
  Level 5 (two emulators); the console's timing is unverified.
- **Kyty** `4733b7e` `source/emulator/src/Network.cpp:1366-1420`: `GetState` answers 0
  (disconnected), `Term` does nothing, agreeing with AnyPS5. It answers id 1 to every
  registration and success with STUN failed and NAT type 3 to `GetNatInfo`, which AnyPS5's
  module reading does not support; not followed.
- **Title C's eboot.bin**: the call sites, read statically (below).
- **Homebrew headers, for the info codes and the info union** (read for facts only, GPL-3.0, no
  code or table copied): the OpenOrbis PS4 toolchain `0a1aaf9` `include/orbis/NetCtl.h`
  (`ORBIS_NET_CTL_INFO_*` 1 to 21, 22 and 23 reserved, `:10-32`; `union OrbisNetCtlInfo`), and
  the PS5 payload header of onionHEN (`github.com/aydencharles/onionHEN`, `2e8fe6a`)
  `source/include/ps5/net_ctl.h` (`SCE_NET_CTL_INFO_IP_ADDRESS` 14,
  `SCE_NET_CTL_IPV4_ADDR_STR_LEN` 16, `union SceNetCtlInfo`). Level 2 (the API's names and call
  shapes as open-source homebrew declares them, not verified); the two agree with each other and
  with AnyPS5's text answers above. The form (dotted IPv4 text at offset 0) is decided by title
  E's own call sites, rank 2 of "When the sources disagree" (below); the code numbers rest on the
  two headers.

## Values

| What | Value | Source |
|---|---|---|
| `SCE_NET_CTL_ERROR_CALLBACK_MAX` | `0x80412103` | AnyPS5, level 3 |
| `SCE_NET_CTL_ERROR_ID_NOT_FOUND` | `0x80412104` | AnyPS5, level 3 |
| `SCE_NET_CTL_ERROR_INVALID_ID` | `0x80412105` | AnyPS5, level 3 |
| `SCE_NET_CTL_ERROR_INVALID_CODE` | `0x80412106` | AnyPS5, level 3 |
| `SCE_NET_CTL_ERROR_INVALID_ADDR` | `0x80412107` | AnyPS5, level 3 |
| `SCE_NET_CTL_ERROR_NOT_CONNECTED` | `0x80412108` | AnyPS5, level 3 |
| `SCE_NET_CTL_ERROR_INVALID_SIZE` | `0x80412111` | AnyPS5, level 3 |
| State DISCONNECTED / IPOBTAINED | 0 / 3 | AnyPS5, Kyty (0) |
| Event DISCONNECTED / IPOBTAINED | 1 / 3 | AnyPS5 |
| Callback slots | 8, the id is the slot (lowest free) | AnyPS5 |
| `SceNetCtlNatInfo` | 16 bytes: size, stun_status, nat_type, mapped_addr | AnyPS5 `SceTypes.hpp:1433` |
| Info code IP_ADDRESS / NETMASK | 14 / 15 | OpenOrbis `NetCtl.h:23-24`; onionHEN `net_ctl.h:34` (14) |
| Their member of the info union | `char[16]` at offset 0 (a union: every member at 0) | OpenOrbis `NetCtl.h:34`, `:48-49`; onionHEN `net_ctl.h:31`, `:49`, `:63-64` |

## The functions

- `int sceNetCtlRegisterCallback(void (*func)(int event, void *arg), void *arg, int *cid)`: a
  null `func` or `cid` answers `INVALID_ADDR`; the callback takes the lowest free of eight slots
  and `*cid` is that slot; nine answer `CALLBACK_MAX`, `*cid` untouched. Nothing runs at
  registration.
- `int sceNetCtlUnregisterCallback(int cid)`: outside 0..7 `INVALID_ID`; an empty slot
  `ID_NOT_FOUND`; else the slot is freed (a later callback in it starts with no event seen).
- `int sceNetCtlCheckCallback(void)`: for every registered callback whose last event is not the
  current state's event (1 with no link), records it and calls `func(event, arg)` on the
  caller's thread, inside this call, outside the library's lock, so a callback may call
  `GetState` or unregister itself. Answers 0.
- `int sceNetCtlGetState(int *state)`: null `INVALID_ADDR`; else writes 0 (DISCONNECTED) or 3
  (IPOBTAINED), the board's state above.
- `int sceNetCtlGetInfo(int code, void *info)`: null `INVALID_ADDR`; a code outside 1..21
  `INVALID_CODE`; with no link `NOT_CONNECTED`, the 256-byte info untouched; with a link, the
  device, link, IP address and netmask codes above (another code stops; code 15 also stops when
  the interface has no netmask, which a Linux interface with an IPv4 address always has).
- `int sceNetCtlGetNatInfo(SceNetCtlNatInfo *info)`: null `INVALID_ADDR`; a size word other than
  16 `INVALID_SIZE`; with no link `NOT_CONNECTED`, the rest untouched; with a link it stops.
- `int sceNetCtlInit(void)` (title I, NID `gky0+oaNM4k`, below): 0; a second one with no Term
  between stops the run, named.
- `void sceNetCtlTerm(void)`: nothing a title sees; the callbacks stay. AnyPS5's note: a no-op in
  the module it read. In Ariel it also clears the mark that names a second Init.
- `int sceNetCtlGetResult(int eventType, int *errorCode)` (title E, NID `0cBgduPRR+M`, below): a
  null `errorCode` `INVALID_ADDR`, before the event type is read; event types 1 to 3
  (DISCONNECTED to IPOBTAINED, the numbering the callbacks receive) write 0 and answer 0; any
  other type stops the run, named.

The library is found initialized, Init or not: title C imports no `sceNetCtlInit` (AnyPS5's note lists five
other titles that register and check callbacks without it), so no call answers
`NOT_INITIALIZED` (`0x80412101`).

## Title C's calls

- `eboot.bin+0x50f5e2`: its network object registers callback `eboot.bin+0x517820` with the
  object as `arg` and the id at `+0x40`; the result is ignored.
- The callback (`+0x517820`) calls `sceNetCtlGetState`; on success it queues the event (with a
  flag for event 3), else it logs; it sets a "state changed" byte.
- The object's worker thread (`+0x517930`) calls `sceNetCtlCheckCallback` after draining another
  queue; when the byte is set it asks `sceNetCtlGetInfo(4)` (link) and, linked, `GetInfo(1)`
  (device: 0 wired, 1 wireless) and stores a connection kind (7 wired, 4 wireless, 0 none).
- The destructor (`+0x517cd0`) unregisters the id; the network shutdown (`+0x8dcef0`) destroys
  its pools and calls `sceNetCtlTerm`.
- `sceNetCtlGetNatInfo` at `+0x683a0e9`: the size word 16, the rest zeroed; an error is logged,
  success reads `nat_type`.

## Title E: sceNetCtlGetResult (2026-11-25)

- **Source.** AnyPS5 `5e58891` `core/libs/prx/libSceNetCtl/Export.cpp:1161-1169` (`6c1efc7`
  `:1114-1122`, the same code) and its note `docs/dev/debt/libSceNetCtl.md:11` (both commits): the
  initialization check, then a null `errorCode` `INVALID_ADDR`, then 0 written for event types 1
  to 3; AnyPS5 throws on other types, for which no console error code is known. Level 3, rank 6 (Kyty
  has no `GetResult`); the error a console reports for an event, a disconnection's cause in
  particular, is unmeasured (the note). The library is found initialized (above), so
  `NOT_INITIALIZED` is never answered.
- **Ariel.** `system/libs/net_ctl.c`: as above. No error behind an event is kept: Ariel's events
  come from the board's route table, which gives no cause, and AnyPS5's model writes 0 for all
  three. An event type outside 1 to 3 has no source, so the run stops with
  `sceNetCtlGetResult: event type N`.
- **Title E's call** (`eboot.bin`, read statically): one call site, `eboot.bin+0x3db06db`, inside
  the NetCtl callback it registers at `+0x3da09dc` (`sceNetCtlRegisterCallback(+0x3db06a0, its
  object, &id)`). The callback tests its event: only when the event is 0 does it call
  `sceNetCtlGetResult(0, &code)`, and it reads neither the answer nor the code (the stack slot
  is reused right after). Ariel delivers events 1 and 3 only, so with Ariel's state model the call
  is not reached; if it is, the event type 0 stops, named. Why title E tests for an event 0 is
  not known: either the console delivers an event 0 that AnyPS5's and KytyPS5's numbering does
  not have, or the branch is dead. Open.
- **Test** (`check_net_ctl`): the null code before the event (event 0 too), events 1, 2 and 3
  writing 0, events 0, 4 and -1 stopping in a fork, a control fork with event 1 not stopping;
  the same checks as one fault count, run on `sceNetCtlGetResult` (0 faults) and, as the control,
  on two defective stand-ins: one that leaves the code unwritten, one that answers event 0 (both
  must show faults).

## Title E: GetInfo 14 and 15 (2026-11-30)

- **The stop.** Title E's fourth headless run stopped on its main thread at
  `sceNetCtlGetInfo: info code 14 on a connected console`: the board had a default route, so the
  library answered as a connected console and code 14 had no answer yet.
- **Title E's calls** (`eboot.bin`, read statically; the import's only stub `+0xb7b30d0`, seven
  call sites): codes 14 and 15 only, no other code. `+0x30a2e1` / `+0x30a320`, one function that
  builds an interface record: `GetInfo(14)`, a negative answer fails the function; then
  `sceNetInetPton(AF_INET 2, info, &addr)`, an answer of 1 or more kept; then the same with
  `GetInfo(15)` for the netmask; the two addresses go into two 16-byte `sockaddr_in`
  (`sin_len` 16, `sin_family` 2). `+0xb797f99`, `+0xb7984b2`, `+0xb7987ec`, `+0xb7989e0`
  (code 14) and `+0xb798884` (code 15), in an address-query layer (it tests ioctl-style requests
  `0x8912`, `0x891b`): an answer other than 0, or an empty text (first byte 0), falls back to
  127.0.0.1; else `inet_pton(AF_INET, info, &addr)` must answer 1. So the title reads both codes
  as dotted IPv4 text at the start of the info.
- **Ariel.** `system/libs/net_ctl.c`: the address and the netmask of the interface the default
  route picked (`net_ctl_connected()`'s route, the same as codes 1 and 4), from `getifaddrs`'s
  `ifa_addr` and `ifa_netmask`, formatted by `inet_ntop(AF_INET)` into a zeroed 16-byte buffer
  and written whole: the `a.b.c.d` text, then zero bytes up to byte 15 (a 15-character address
  has its NUL at byte 15). Bytes 16 to 255 are untouched. The rule is the member's size, as for
  codes 1 and 4's 32-bit word: AnyPS5's text answer fills the 16-byte member the same way, the
  text then zeros up to 16, the rest of the info untouched (`Export.cpp:851-856`, level 3; the
  word, `:847-849`).
- **Not known.** The console's answer for an address with no netmask: no source, so it stops,
  named.

## Title I: sceNetCtlInit (2026-12-24)

- **Title I's calls** (`eboot.bin`, SDK 1.00, read statically; its three NetCtl imports are Init,
  Term and GetInfo, one call site each):
  1. `+0x1894bc4`, in the start-up on the main thread: `sceNetCtlInit()`, no argument set up, the
     answer not read. The next call, by tail jump, starts libSceRudp: `sceSysmoduleLoadModule(0x21)`,
     `sceRudpInit(buffer, 0x400)`, `sceRudpSetEventHandler`, `sceRudpEnableInternalIOThread(0x4000,
     500)`; a negative answer of any of these is logged.
  2. `+0x1894c0f`: `sceNetCtlGetInfo(14, info)`, the answer not read: the info's text, when its first
     byte is not 0, becomes a string that goes to `sceNetInetPton(AF_INET)`. With no link the info
     is untouched, so the title then reads its own uninitialized stack; that is the title's code.
  3. `+0x1894bda`, at shutdown: `sceNetCtlTerm()`, after libSceRudp's end.
  It registers no callback and never asks the state.
- **The answer 0.** Kyty `4733b7e` `source/emulator/src/Network.cpp:1366-1371`: no parameter, answers
  0, does nothing else. Rank 6 (one emulator alone), so weak. The call site (rank 2) agrees on the
  shape (no argument) and gives no evidence on the answer. No console error code for Init is known.
- **What Init starts in Ariel: nothing.** The callback slots are static, and every function reads the
  board's link when it is called; there is no service, memory or thread to make ready. The
  functions answer the same before Init (titles that never call it rely on that, above), so Init
  has nothing a title could observe but its answer. A callback registered before Init stays.
- **A second Init with no Term between**: no source (Kyty keeps no state, so its 0 there is
  not evidence), so it stops, named. After a Term, Init answers 0 again (Kyty, rank 6).
  Term without Init: as before, nothing.
- **Test** (`check_net_ctl_init`, at the end of `check_net_ctl`, which ran the rest without Init):
  a callback registered before Init kept and not run by it, Init 0, a second one stopping in a
  fork, `GetInfo(14)` with no link and with one, Term, Init after Term 0. Control:
  `NET_CTL_MUTATION=2` (`test_net_m6`), a second Init answering 0, must fail that one check.

## Test

`system/test_net.c` (`check_net_ctl`, run by `make -C system check`): the state, title C's
register-and-check shape with `GetState` from inside the callback, one event per change, the
eight slots and the ninth refused, unregister errors and slot reuse, a callback that unregisters
itself during the check, the NAT info's size word, `Term` keeping the callbacks. Control: a
callback run twice for one event must be seen by the "one event" check.
Since step 2 (`check_net_ctl_link`), on fake inputs (route tables in the kernel's format, an
interface list, a sysfs tree): no file, a header only, eth0's default route (wired, its
address), the lowest metric among interfaces with an address (a tunnel with none skipped; wlan0,
wireless), the interface down; the library on a connected console (state 3, the first event 3,
`GetInfo` 4 and 1, wireless 1, code 16 and the NAT info stop), the route removed (event 1,
`NOT_CONNECTED`) and back (event 3). Control: a host with no default route expected IP obtained
must fail.
Since 2026-11-30: codes 14 and 15 on wlan0 (`10.0.0.7`, `255.255.0.0`: the 16-byte member with
zero padding, byte 16 untouched) and on eth0 as one fault count (`addr_faults`, three cases: 14,
15 with a /24 netmask, 15 with `255.255.255.255`, the 15-character boundary with the NUL at byte
15). Each case checks the answer 0, the exact text with its NUL, zero bytes up to byte 15, bytes
16 to 255 as they were, and `inet_pton(AF_INET)` reading back the interface's value (title E's
reading); 0 faults for `sceNetCtlGetInfo`. Control: five defective stand-ins must each show faults
(8, 6, 4, 2, 3): the address as a 32-bit word, the text without its NUL, the netmask answered with
the address, the text and NUL only (padding left as it was), and the whole 256-byte info cleared
first. Code 15 with no netmask stops, code 14 still answers.

## Board

`20261111-173848-system` (`run-c`, headless, PASS, 1 s): C registered its callback, checked,
its callback read the state, its worker asked `GetInfo(4)` and got `NOT_CONNECTED`; C went on to
its first GPU submission and stopped at libSceAgc `sceAgcAcbCopyData` (`eboot.bin+0x5e60109`),
the compute-queue group (lot 12c).

## Open

- `sceNetCtlInit`: its answer on a console rests on one emulator; the answers to a second Init, and
  to an Init on a library the system already initialized, are not known. Not run on the board yet.
- Title E's NetCtl callback calls `GetResult` only for an event 0, which no source numbers: the
  console's event numbering for that case is not known (above).

- The NAT type (no source for the console's STUN probe) and the info codes no title has asked
  on a connected console (all but 1, 4, 14 and 15).
- Not seen on the board yet: the board's state (title C's run with a link).
- The console's timing of the first event (at registration, at the first check, or only on a
  change): no measurement.
