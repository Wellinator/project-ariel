# Proposal: title H's network, libSceNet sockets to an HTTP request (2026-11-13)

Status: **approved 2026-11-13, the recommended options** (the author: "Prossiga": 1A, 2A, 3A,
4A, 5A). Step 1 (libSceNet sockets on the kernel's, still on loopback) done 2026-11-13
(`research/libSceNet-spec/sockets-resolver.md`, "Sockets"); step 2 (the switch: sockets past loopback, NetCtl
from the board, the resolver) done 2026-11-13 (`research/libSceNet-spec/sockets-resolver.md`, "The resolver";
`research/libSceNetCtl-spec.md`; `research/libkernel-spec/sockets.md`); step 3 (HTTP/1.1 over
it, plain `http://`) done 2026-11-13 (`research/libSceHttp-spec.md`, "Sending and reading");
step 4 (TLS on the board's OpenSSL, `sceSslTerm`) done 2026-11-13 (`research/libSceSsl-spec.md`,
"TLS for libSceHttp"; `research/libSceHttp-spec.md`, "https://"). Step 4's check found the
container without OpenSSL's headers (a layer added to `docker/Dockerfile`, the author's approval)
and the image (branch `os`) without OpenSSL or a CA bundle on the target (left to that track).

## Why

Title H (a homebrew store) never reaches its first flip. With the `/data` folder an earlier run
wrote, it stops 0.25 s in at the import trap of libSceNet `sceNetSocket` (`eboot.bin+0xcdf40`,
the main thread); with `/data` empty it stops at libSceHttp `sceHttpSendRequest` after one
graphics buffer (`docs/BOARD-FACTS/community-and-milestones.md`, "Title H from the launcher"; `20261113-133444-system`,
`20261113-135650-phase7-kms`). Its other unbound network imports
(`private/coverage/unbound27.tsv`): libSceNet `sceNetSocketClose`, `sceNetConnect`,
`sceNetSend`, `sceNetRecv`, `sceNetSetsockopt`, `sceNetResolverCreate`,
`sceNetResolverDestroy`, `sceNetResolverStartNtoa`; libSceHttp `sceHttpReadData`,
`sceHttpGetStatusCode`, `sceHttpGetAllResponseHeaders`, `sceHttpAbortRequest`; libSceSsl
`sceSslTerm`. Titles A and C import most of the same libSceNet calls.

The author decided the network is real and only PSN is refused (`docs/DECISIONS.md` 2026-11-10);
until the real-network batch, Ariel answers as an offline console: POSIX sockets on loopback only
(2026-11-09) and libSceNetCtl "no link" (2026-11-11), the two to switch together. The batch's
open questions (`TODO/part3-title-h-runs.md`, "The real network": DNS, TLS, the certificate store, what a title
sees with no link) touch the system, so they come here first.

## Facts

| Fact | Level, source |
|---|---|
| libkernel exports `__sys_socketex(const char *name, int family, int type, int protocol)`, the argument list of `sceNetSocket`: the console's socket with a name is a kernel call | 3, AnyPS5 `6c1efc7` `core/libs/prx/libkernel/include/Api.hpp:618`, `Socket/src/Udp.cpp:1534` (an export of the console's module, its body AnyPS5's) |
| AnyPS5's `sceNetSocket` takes its number from libkernel's descriptor table (`KernelReserveSocketNumber`); its `sceNetSocketClose`, `sceNetSetsockopt` and epoll take `socket()` sockets, on the position that the two libraries share the kernel's sockets; a console lists `socket()` sockets in `sceNetGetSockInfo` | 3, `libSceNet/Export.cpp:1127-1176`; note `docs/dev/debt/libSceNet.md:86`, `:92` (the listing "as on that console", the rest a position) |
| A libSceNet failure answers `0x80410100 \| errno` and sets the library's errno cell, read by `sceNetErrnoLoc`; the errno numbers are FreeBSD's | 3, AnyPS5 `Export.cpp:103`, `:446-449`, `:880`; Ariel already uses the base (`system/libs/net.c:22`) |
| Ariel's POSIX sockets are host sockets with FreeBSD values translated; past loopback `connect` / `sendto` answer `ENETUNREACH` (51) | 1, `system/libs/kernel_socket.c:1-25`, `:288-296` |
| AnyPS5's resolver is the host's `getaddrinfo`, run once and synchronously (the timeout and retries ignored); any failure answers `RESOLVER_ENODNS` (`0x804101E1`), errno `ETIMEDOUT` for `EAI_AGAIN`, else `ENOENT` | 3, `Export.cpp:2701-2735`; note `:105` |
| The resolver error family `0x804101DC..0x804101EC` (`ENODNS` E1, `ETIMEDOUT` E2, `ENOHOST` E6, `ENOTFOUND` EB, ...): names only, which one a console answers for which failure is not measured | 6, Kyty `4733b7e` `include/Emulator/Libs/Errno.h:503-519` |
| `sceHttpInit(libnetMemId, libsslCtxId, poolSize)`: the HTTP library is built on a libSceNet pool and a libSceSsl context | 3, the call's arguments (AnyPS5 `libSceHttp/Export.cpp:279`; `research/libSceHttp-spec.md`) |
| libSceHttp's transport errors: `NETWORK` `0x80431063` (AnyPS5 and Kyty), `TIMEOUT` `0x80431068`, `SSL` `0x80431075`, `ABORTED` `0x80431080`, `RESOLVER_*` `0x80436001..0x8043600a` (Kyty). Which failure gives which is not measured | 3 / 6, AnyPS5 `src/HttpErrors.hpp:4-12`; Kyty `Errno.h:567-599` |
| No reference sends a request with the console's semantics: AnyPS5's `sceHttpSendRequest` answers `NETWORK` always (`Export.cpp:295-299`), its host client throws on HTTPS (`src/Client.cpp:83`); Kyty's answers `TIMEOUT` (`Network.cpp:1235-1242`) | 3 / 6 |
| H looks for the console's CA list at `/system/common/cert/CA_LIST.cer` and does not find it; its format is not known locally | 1, `research/libSceHttp-spec.md`, "Not done" |
| libSceNetCtl answers "no link" from one function, `net_ctl_connected()` (0) | 1, `system/libs/net_ctl.c:68-71` |
| The board has a wired link and DNS from its OS (Bazzite now, ArielOS by DHCP later); `sceNetGetMacAddress` already answers the board's `enp4s0` | 1, `research/libSceNet-spec/pool-mac.md` (`20261111-165406-system`); `next_prompt-os.md` |

What is **not** known: what a console answers with its cable out at each call (the resolver, a
request), the console's TLS stack and its CA list's format, and H's own use of the socket at
`+0xcdf40` (not read: the binary is a signed ELF the container's tools do not open).

## Options

**1. Where libSceNet's sockets live**

- **1A (recommended): the kernel's sockets.** `sceNetSocket` is libkernel's socket with a name:
  one descriptor in the same table as `socket()` (`kernel_file.c`); `sceNetConnect`,
  `sceNetSend`, `sceNetRecv`, `sceNetSetsockopt`, `sceNetSocketClose` call the same code as
  `kernel_socket.c` and turn its FreeBSD errno into `0x80410100 | errno` plus the library's errno
  cell (`sceNetErrnoLoc`). Closest to the console (`__sys_socketex`); one translation of
  addresses, options and flags, not two.
- 1B: a socket table of libSceNet's own. Two descriptor spaces the console does not have; a
  title mixing the two calls (AnyPS5's note names titles that do) breaks.

**2. When the sockets leave loopback**

- **2A (recommended): one switch, as the 2026-11-11 decision asks.** In the same step: the
  sockets reach the board's network (the `ENETUNREACH` past loopback removed, bind on the asked
  address), libSceNetCtl answers the board's state (`net_ctl_connected()` from the board's
  default route and address; `GetInfo` gives the codes the titles ask, others stop the run
  named), and the resolver uses the board's DNS. With the cable out the answers then come from
  the board's own kernel (`ENETUNREACH`, `EHOSTUNREACH`) and NetCtl says DISCONNECTED: the
  cable-out console's shape without inventing its codes.
- 2B: libSceNet first on the loopback sockets (an offline console), the switch later. H gains
  little: past `connect` it needs the resolver and `sceHttpSendRequest`, whose offline answers
  have no source (Facts), so they keep their traps.

**3. The resolver's answers** (`sceNetResolverCreate` / `StartNtoa` / `Destroy`)

- **3A (recommended): the board's resolver, with the failure codes stated per case.** A lookup is
  `getaddrinfo` on the host, bounded by the title's timeout and retries (the console's
  arguments, not ignored as AnyPS5 does). Failures: "no such name" (`EAI_NONAME`) answers
  `RESOLVER_ENOHOST` (E6), no answer in time (`EAI_AGAIN`) `RESOLVER_ETIMEDOUT` (E2), no DNS
  server configured `RESOLVER_ENODNS` (E1): Kyty's names read as their meaning (level 6, an
  inference, written as such in the spec); any other failure stops the run named.
- 3B: AnyPS5's single answer, `ENODNS` for every failure (level 3, but its own choice, not a
  reading of the module).

**4. libSceHttp's transport** (`SendRequest`, `ReadData`, `GetStatusCode`,
`GetAllResponseHeaders`, `AbortRequest`)

- **4A (recommended): Ariel's HTTP/1.1 client on its own libSceNet and libSceSsl**, the console's
  layering (`sceHttpInit` takes a net pool and an SSL context): the request line and headers from
  the handle, the body by `Content-Length` or chunked, redirects and keep-alive by the handle's
  settings, the timeouts the title set (`research/libSceHttp-spec.md`, "Settings"). A failure of
  a layer maps to one HTTP code, each mapping written in the spec with its level; a failure with
  no mapping stops the run named.
- 4B: libcurl on the host. A layer the console does not have, with its own redirect, timeout and
  header rules in place of the title's settings.

**5. TLS for `https://` and the certificate store**

- **5A (recommended): the OS's TLS library (OpenSSL) under libSceSsl**, with the board's CA
  bundle for verification (that both are on the board and in the image: checked in step 4).
  The console's TLS is part of its system software and is updated with it; the board's OS library plays that part and is patched by the OS. The
  console's file `/system/common/cert/CA_LIST.cer` stays absent to the title (its format is not
  known), recorded as a deviation.
- 5B: a TLS library built into `ariel-run` (mbedTLS, Apache-2.0): no dependency on the OS's
  version, but Ariel then owns its updates and its CA list.

PSN stays as it is: libSceNpManager answers signed out whatever NetCtl says (a console online
without an account). A title's own code may still reach any server by plain sockets, as on a
console; the decision of 2026-11-10 refuses only the PSN calls.

## Recommendation

1A, 2A, 3A, 4A, 5A, in four steps, one session each, each with its spec, test and control in
`make -C system check` (loopback servers in the container) and a commit:

1. **libSceNet sockets** over the kernel's (the six socket calls H imports, `sceNetErrnoLoc`),
   still on loopback. Test: a `sceNetSocket` socket closed by `close()` and the reverse, a
   connect past loopback `0x80410133` with errno 51. Control: the error base dropped must fail.
2. **The switch**: sockets past loopback, NetCtl from the board, the resolver (3A). Test on fake
   route / resolver inputs, as the MAC test does with `/sys/class/net`. Control: a host with no
   default route must give DISCONNECTED and `ENETUNREACH`.
3. **HTTP over it, plain `http://`**: the five calls against a loopback server (status, headers,
   chunked body, a redirect, a timeout, an abort).
4. **TLS** (5A) and `sceSslTerm`: a loopback TLS server with a test CA; control: a certificate
   from another CA refused.

Then `run-h` on the board, the author's call (it reaches the internet, and the GPU path is not
seen at HEAD). The network settings screen (`docs/DECISIONS.md` 2026-11-10) stays with the UI
track: the board's link is configured by its OS meanwhile.

## To decide

1. **libSceNet on the kernel's sockets, one descriptor table (1A)**, or a table of its own (1B)?
2. **One switch to the real network with NetCtl (2A)**, or libSceNet on loopback first (2B)?
3. **Resolver failures by case, Kyty's names read as meanings (3A)**, or `ENODNS` for all (3B)?
4. **Ariel's HTTP/1.1 client on libSceNet and libSceSsl (4A)**, or libcurl (4B)?
5. **The OS's OpenSSL with the board's CA bundle (5A)**, or mbedTLS built in (5B)?
