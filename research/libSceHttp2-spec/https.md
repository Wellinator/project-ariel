# libSceHttp2: https:// (step 2)

Part of the libSceHttp2 specification: [index](../libSceHttp2-spec.md).

## https:// (step 2, 2026-11-15)

Proposed and approved in `sdk/PROPOSAL-http2.md` (5A). Rank 4 for the codes marked measured (a PS5
payload against loopback TLS servers, firmware 13.59: AnyPS5's note, "libSceHttp2 error paths",
#11922; libSceSsl's codes and order on 13.40: AnyPS5's `docs/dev/debt/libSceSsl.md`); rank 6 for
the rest (AnyPS5's code, `Transport.cpp:600-635`; SharpProspero and etaHEN as the note cites them).

**The handshake.** libSceSsl's TLS (`system/libs/ssl.c`, the board's OpenSSL at TLS 1.2,
`research/libSceSsl-spec.md`) on the request's socket, under the request's connect time (AnyPS5
reads the console as bounding the handshake by it). The checks the options leave on are read
after the handshake, as the console's Mbed TLS does (AnyPS5 libSceSsl `Export.cpp:477-493`):
OpenSSL records a failed check that is on and goes on (`ariel_tls_new`'s defer; libSceHttp keeps
failing inside the handshake). A failure answers libSceSsl's own code when it is one of the seven
measured through libSceHttp2:

| Failure | Answer | Source |
|---|---|---|
| The server's chain is not from a known CA (`KNOWN_CA_CHECK` 0x20 on) | `0x8095F00C` | measured |
| The name does not match (`CN_CHECK` 0x4 on) | `0x8095F00B` | measured |
| The certificate expired (`NOT_AFTER_CHECK` 0x8 on) | `0x8095F00D` | measured |
| Several of these | the first in libSceSsl's order: CA, name, not after, not before | AnyPS5 libSceSsl `Export.cpp:488-492` (rank 6) |
| The server's fatal alert in the handshake (a TLS 1.3-only server, say) | `0x8095F010` | measured |
| The server closes in the handshake | `0x8095170D` | measured |
| The server resets in the handshake | `0x80410136` (libSceNet's) | measured |
| A reply that is not TLS (plain text) | `0x80951D78` | measured |
| Not yet valid (`NOT_BEFORE_CHECK` 0x10 on: libSceSsl's `0x8095F00E`), a chain fault no option names (`0x8095F00A`), any other handshake failure, the title's SSL callback refusing, a failure after the handshake (TLS reads and writes), a TLS handshake or send time | stops, named (with libSceSsl's code when it has one) | not measured through libSceHttp2 (AnyPS5 throws for each) |

As with any failed send, the next send gives the same answer and the status answers 0.

**ALPN** (2026-11-22, amendment 2). Every `https://` connection of libSceHttp2 offers one protocol
name in its ClientHello (`ariel_tls_set_alpn`, `research/libSceSsl-spec.md`): `h2` for a version 3
request, `http/1.1` for versions 1 and 2, as AnyPS5 sets it with `sceSslSetAlpn` before the
handshake (`Transport.cpp:557`, rank 6; what the console's own library offers is not measured).
After the handshake and its checks (the SSL callback included), the server's selection is read:
version 3 must have `h2`; versions 1 and 2 take `http/1.1` or no selection (`Transport.cpp:568-570`).
Anything else stops, named. Versions 1 and 2 offered nothing before 2026-11-22; a server that does
not know ALPN ignores the offer (the test's servers without ALPN answer as before), and one that
has both protocols now selects `http/1.1` for them. libSceHttp's connections offer nothing, as
before (no source).

**`sceHttp2SslDisableOption` / `sceHttp2SslEnableOption(int id, uint32_t flags)`**: clear or set
verification options on a template, a request not yet sent, or a library context (prosper and
AnyPS5 accept a context; PPSA06866 sets them there, AnyPS5 #13715). The bits are libSceSsl's:
`SERVER_VERIFY` 0x1, `CN_CHECK` 0x4, `NOT_AFTER_CHECK` 0x8, `NOT_BEFORE_CHECK` 0x10,
`KNOWN_CA_CHECK` 0x20; the default `0x3d` (AnyPS5 `Transport.hpp:53`). A bit outside 0x3d stops
(AnyPS5 throws, `Export.cpp:371-383`). A context keeps them for the templates made after; whether
a template already made sees the change is not known (the note), and in Ariel it does not (it
copied the settings when it was made). A send with `SERVER_VERIFY` off stops, named: what the
console checks then is not known (disabling 0x1 through libSceSsl stopped the payload's process,
the libSceSsl note). Title A disables 0x3d and then enables its own choice; a choice without 0x1
stops at its first `https://` send.

**`sceHttp2SetSslCallback(int id, int (*cb)(int sslCtx, unsigned int verifyErr, void *const
*sslCert, int certNum, void *userArg), void *userArg)`**: on a template or request (a context
stops, AnyPS5 `Export.cpp:357`). After each handshake of the request's `https://` connections (a
redirect's too), the callback gets the SSL context, the bits of the checks that are on and failed
(0 when the chain passed), the server's chain as it sent it (the leaf first) and its argument
(signature: etaHEN's `libhttp2.h:22-27` via the note, AnyPS5 `SceTypes.hpp:1455`). 0 accepts,
whatever the bits (SharpProspero via the note); anything else refuses, and the run stops naming
it: the console's code for a refusal is not known. A handshake that fails before verification
answers its code without calling it. Deviation: the chain's handles are Ariel's OpenSSL
certificates; no libSceSsl certificate reader is bound yet, so a title that reads them stops at
that import.

**`sceHttp2SetAuthEnabled(int id, int isEnable)`**: kept on a template or request; a library
context answers `0x817B1100` (AnyPS5 `Export.cpp:299-300`, the 13.42 module's run in an emulator).
On (the default), a 401 or 407 that carries a challenge stops the send, named (answering it is not
done); off, the status and body are the title's.
