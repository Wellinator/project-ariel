# libSceSsl specification (Part III step 5, 2026-11-07)

Scope: the libSceSsl functions the titles call, as Ariel supplies them (`system/libs/ssl.c`). Title
A's `PSN.prx` imports `sceSslInit` (`PSN.prx+0x2ed14`); titles A, C and H import `sceSslTerm`
(2026-11-13). Since `sdk/PROPOSAL-net.md` step 4 the library also carries libSceHttp's `https://`
("TLS for libSceHttp" below).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone, for every answer here.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceSsl/Export.cpp`, its note `docs/dev/debt/libSceSsl.md`). Kyty `4733b7e` has
none of these
functions. Nothing here was measured on a PS5 by this project.

The NP is offline (the author's decision, 2026-11-07): what a title creates locally works; nothing
reaches a network yet.

## sceSslInit

- `int f(size_t poolSize)`: a TLS library context with a memory pool. Handles count up from 1
  (Export.cpp:544, :700-709); a size of 0 answers `0x80020016` (Export.cpp:66, the kernel's EINVAL).
  Ariel keeps the number and size; ids are not reused (AnyPS5 keeps the live contexts in a map
  by id, :543); more than 16 live contexts stop the run. Until 2026-11-15 the 17th id stopped,
  terminated contexts included: title H makes and terminates one per request, and stopped at
  its 17th (`20261115-103536-system`).

## sceSslTerm (2026-11-13)

- `int f(int sslCtxId)`: 0, and the context is gone; `SSL_ERROR_INVALID_ID` (`0x8095F006`) for an
  id that is not a live context, a second term included (AnyPS5 `Export.cpp:711-718`; its note
  reports the second term's answer measured on a PS5 13.40; Kyty `Network.cpp:256-268`, `:906-917`,
  the same answer). Ids are not reused.
- A term while an `https://` connection of libSceHttp still uses the context stops the run: AnyPS5
  drops the context's connections (their later calls answer `INVALID_ID`); what libSceHttp then
  answers is not known.

## TLS for libSceHttp (2026-11-13, `sdk/PROPOSAL-net.md` 5A, step 4)

The console's TLS belongs to its system software; Ariel's is the board's OpenSSL (Fedora 44's
`openssl-libs` 3.5.9 on the board's Bazzite, the same in the `ariel-dev` container; checked
2026-11-13). libSceHttp calls it through `ariel_tls_*` (`system/libs/tls.h`) with the SSL context
`sceHttpInit` was given. What the console does is AnyPS5's note `docs/dev/debt/libSceSsl.md`,
which reports a PS5 on system software 13.40 measured with a payload (level 3 as a report of a
measurement; from an elfldr process, not a title):

- **TLS 1.2 only.** The console's TLS is Mbed TLS 3.6.7 with TLS 1.3 compiled out (its ClientHello
  has no `supported_versions`); a TLS 1.3-only server fails its handshake. Ariel sets OpenSSL's
  lowest and highest version to TLS 1.2. The console's 12 cipher suites are not listed in the
  note: OpenSSL's TLS 1.2 suites are offered (a deviation).
- **The socket.** The handshake runs over the host socket the title's number maps to. Ariel's
  OpenSSL reads and writes through a BIO whose calls are libSceNet's `sceNetRecv` / `sceNetSend`
  on that number, so no byte bypasses libSceNet (and no `SIGPIPE`: `sceNetSend` sends with
  `MSG_NOSIGNAL`).
- **The checks.** The verify options `SERVER_VERIFY` 0x1, `CN_CHECK` 0x4, `NOT_AFTER_CHECK` 0x8,
  `NOT_BEFORE_CHECK` 0x10, `KNOWN_CA_CHECK` 0x20 (the note's bits, from SharpProspero; the same
  names and values as the PS Vita's `SceHttpsFlag`, vitasdk `include/psp2/net/http.h`, level 6)
  select which failures are reported; a check that is off is not reported, whatever the chain
  (the console accepted an expired certificate until 0x8 was on). Ariel's verify callback sorts
  OpenSSL's failure into the check it belongs to: expired 0x8, not yet valid 0x10, host or IP
  mismatch 0x4, an unknown or self-signed issuer 0x20; a fault no check names (a bad signature,
  for one) always fails, reported as 0x2 (vitasdk `SCE_HTTPS_ERROR_SSL_INVALID_CERT`).
- **The name.** An IP literal sends no SNI and is matched against the certificate's IP names; a
  name is sent as SNI and matched against its DNS names.
- **The end.** A stream that ends without `close_notify` reads as the end (0), as one with it
  does (`SSL_OP_IGNORE_UNEXPECTED_EOF`). Ariel's close sends one `close_notify` when the handshake
  finished and the socket takes it at once (RFC 5246 7.2.1); whether libSceHttp's close does is
  not known.
- **The CA list** is the board's bundle, `/etc/ssl/certs/ca-certificates.crt` (the same path on
  the board and in the container); a bundle that cannot be read stops the run naming it. The
  console's own list, `/system/common/cert/CA_LIST.cer` (H looks for it), stays absent: its format
  is not known locally (a deviation). The OpenSSL context is made at the SSL context's first
  connection and freed by `sceSslTerm`.
- **The pool** size is kept, not charged: OpenSSL allocates from the host. The console charges a
  connection to the pool (80,544 bytes peak for one connection in the note) and fails a connect
  whose pool is too small (a deviation).

**For libSceHttp2** (2026-11-15, `research/libSceHttp2-spec/https.md` "https://"): the checks that are
on are read after the handshake (`ariel_tls_new`'s defer: OpenSSL records a failed check and goes
on, as the console's Mbed TLS verifies after the handshake, AnyPS5 `Export.cpp:477-493`), and
`ariel_tls_code` gives the code `sceSslConnect` would: the first failed check in the console's order
(unknown CA `0x8095F00C`, name `0x8095F00B`, not after `0x8095F00D`, not before `0x8095F00E`), a
fault no option names `0x8095F00A`, the server's fatal alert `0x8095F010` (OpenSSL's reasons from
`SSL_AD_REASON_OFFSET`), a close `0x8095170D`, a reset `0x80410136`, a plain-text reply
`0x80951D78` (OpenSSL's "wrong version number"), else 0 (not known). `ariel_tls_peer_chain` gives
the server's chain for the SSL callback. libSceHttp's answers are unchanged (`test_http` 225).

**ALPN, for libSceHttp2** (2026-11-22, `sdk/PROPOSAL-http2.md` amendment 2;
`research/libSceHttp2-spec/https.md` "https://", `research/libSceHttp2-spec/http2.md` "HTTP/2"): `ariel_tls_set_alpn(t, name)` sets the one
protocol name the ClientHello offers (RFC 7301; OpenSSL's `SSL_set_alpn_protos`), before the
handshake; `ariel_tls_alpn(t)` gives the name the server selected after it, or NULL when it
selected none. They stand for what the console's library does on its own connection with
`sceSslSetAlpn` and `sceSslGetAlpnSelected` (AnyPS5 `6c1efc7` libSceHttp2 `Transport.cpp:557`,
`:568`; libSceSsl `Export.cpp:1162-1195`, whose note reports the two calls measured on a PS5 13.40:
the list is split on commas, and there is no selected name (null) until a handshake has agreed on
one). Ariel's setter takes one name, which is all libSceHttp2 offers; the two libSceSsl functions
themselves are not bound (no title imports them yet). A server that selects a name that was not
offered fails the handshake in OpenSSL ("bad extension", RFC 7301 3.2); what Mbed TLS on the console
does then is not known, and libSceHttp2 stops there. libSceHttp's connections offer no ALPN, as
before.

Not done: the libSceSsl functions a title calls itself (`sceSslCreateConnection`, `Connect`,
`Read`, `Write`, `LoadCert`, the certificate readers, A and C's 10 other rows); the image (branch
`os`) has neither OpenSSL nor a CA bundle on the target yet.

## Test (`system/test_net.c`, 20 checks, in `make -C system check`)

The four network initialisers and `sceSslTerm`. Size 0 refused with no id used; the first context is 1, the next 2. Control: a refused call's answer
must not pass a check that wants an id. `sceSslTerm` (5 checks): a live context 0, the second term,
an unknown id and 0 `INVALID_ID`, the next init 3 (no reuse). The TLS: `system/test_http.c`,
`research/libSceHttp-spec.md`, "https://".

## On the board

- `20261107-203606-system` (`run-a`): PSN.prx creates pool 1 (`"WebApiUserProfile"`, 0x4000 bytes),
  SSL context 1 (0x60000), HTTP/2 context 1 (0x80000, one request) and web API library context 1
  (0x80000); its `libSceNpCppWebApi.prx` maps 0x80000 bytes of flexible memory and initialises
  libSceJson2, then the title stops at libSceNpGameIntent `sceNpGameIntentInitialize` from
  `PSN.prx+0x5ff1`.
