# libSceHttp specification (Part III, 2026-11-12: handles and settings)

Scope: the libSceHttp functions title H calls before it sends a request, as Ariel supplies them
(`system/libs/http.c`). Title H (a homebrew store) creates a libSceNet pool
(`"ProsperoStore"`, 0x100000 bytes) and a libSceSsl context (0x200000) and then calls `sceHttpInit`
(`eboot.bin+0xbafcf`, `20261111-201846-phase7-kms`), 0.79 s in and before its first flip. H
imports 21 libSceHttp functions (`private/coverage/unbound24.tsv`); this lot is the 15 that make
and set handles. Title A imports `sceHttpInit` and `sceHttpTerm` too.

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6
throughout: the defaults, the delete answers and which handles each setter takes are Kyty's alone (a
PS4 emulator), the id counter AnyPS5's alone.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceHttp/Export.cpp`, `src/Options.cpp`, `src/Options.hpp`,
`src/HttpErrors.hpp`, its note `docs/dev/debt/libSceHttp.md`) and **Kyty** `4733b7e`
(`source/emulator/src/Network.cpp`, `include/Emulator/Libs/Errno.h`; a PS4 emulator, the PS4
library has the same calls). AnyPS5 answers most of this lot with silent successes (its setters and
`sceHttpAddRequestHeader` return 0 and keep nothing); Kyty keeps the settings and checks the ids,
so Kyty gives the structure where AnyPS5 has none. Nothing here was measured on a PS5 by this
project. What no source answers stops the run naming it (`docs/DECISIONS.md`, no stubs).

The network is real and only PSN is refused (`docs/DECISIONS.md`, 2026-11-10). Nothing in Ariel
opens a connection yet: `sceHttpSendRequest`, `sceHttpReadData`, `sceHttpGetStatusCode`,
`sceHttpGetAllResponseHeaders` and `sceHttpAbortRequest` stay unbound, so H stops at the import
trap when it sends its first request.

## Error codes

`0x80431001` `BEFORE_INIT`, `0x80431100` `INVALID_ID` (AnyPS5 `src/HttpErrors.hpp:4-9`; the same
values in Kyty `Errno.h:557-565`). Neither was measured on a console.

## Handles

- Contexts, templates, connections and requests take their ids from one counter that starts at 1
  and is never reset (AnyPS5 `Export.cpp:27`, used by `sceHttpInit` :280 and every create call).
  The console's id ranges are not known. More than 256 live handles stop the run (Ariel's
  table holds the live ones with their ids; until 2026-11-15 it was indexed by id, so the
  257th id stopped a title that deleted its handles, as H does per request).
- A template starts from the defaults; a connection copies its template's settings, a request its
  connection's (AnyPS5 `Options.cpp` `AddHttpTemplate` / `AddHttpChild`; Kyty `Network.cpp:380`,
  `:426`). A setting changed later on one does not reach the other.
- Deleting a template or a connection deletes only that handle; its connections or requests stay
  (AnyPS5 `RemoveHttpObject`; Kyty `Network.cpp:468-479`). The `sceHttpTerm` that ends the last
  live context ends every handle (AnyPS5 `Options.cpp` `RemoveHttpContext`); while another context
  lives, the handles of a terminated one stay.

## The calls

- `int sceHttpInit(int libnetMemId, int libsslCtxId, size_t poolSize)`: a context id. The pool and
  SSL ids are kept, not checked (AnyPS5 `Export.cpp:279-287`; Kyty, PS4, refuses ids that are not
  live, `Network.cpp:274-275`). A pool of 0 stops the run: AnyPS5 accepts it, Kyty stops, shadPS4
  (PS4) answers the kernel `EINVAL`, and AnyPS5's note says no console run decides it.
- `int sceHttpTerm(int ctx)`: `BEFORE_INIT` with no live context, `INVALID_ID` for an id that is
  not a context (AnyPS5 `Export.cpp:408-409`), else 0.
- `int sceHttpCreateTemplate(int ctx, const char *userAgent, int httpVer, int isAutoProxyConf)`,
  `int sceHttpCreateConnectionWithURL(int tmpl, const char *url, int isEnableKeepalive)`,
  `int sceHttpCreateRequestWithURL(int conn, int method, const char *url, uint64_t
  contentLength)`: a new id. The version, proxy flag, keep-alive flag (any non-zero is on),
  method number and URL are kept as given; nothing reads them until a request is sent. A parent of
  the wrong kind, a null user agent or a null URL stop the run: AnyPS5 does not check them, Kyty
  answers `OUT_OF_MEMORY` (0x80431022) for any failure of a create call (`Network.cpp:983-986`),
  so the console's answer is not known. No local source names the method numbering.
- `sceHttpDeleteTemplate`, `sceHttpDeleteConnection`, `sceHttpDeleteRequest(int id)`: 0, or
  `INVALID_ID` for an id that is not of that kind (Kyty `Network.cpp:990-1002`, `:1264-1278`,
  `:1301-1315`).

## Settings

- Defaults (Kyty `Network.cpp:140-152`, not measured): connect 30 s, send 120 s, receive 120 s,
  resolve 1 s, 4 resolve retries, redirects followed (also AnyPS5 `Options.hpp:8`), SSL flags
  0xA7.
- `sceHttpSetConnectTimeOut`, `SetSendTimeOut`, `SetRecvTimeOut(int id, uint32_t usec)`: a
  template, connection or request; `sceHttpSetResolveTimeOut` a template or connection only (Kyty
  `Network.cpp:600-620` against `:650-662`). Anything else: `INVALID_ID`. The value is kept as given,
  0 included (Kyty keeps any value; AnyPS5 keeps none).
- `int sceHttpSetAutoRedirect(int id, int isEnable)`: `BEFORE_INIT` with no live context, then
  `INVALID_ID` for an id that is not a template, connection or request (AnyPS5 `Export.cpp:320-323`);
  any non-zero value is on.
- `int sceHttpsEnableOption(int id, uint32_t sslFlags)`: the flags are added to the handle's (the
  opposite of Kyty's `sceHttpsDisableOption`, `Network.cpp:535-555`); `INVALID_ID` for an id that is
  not a template, connection or request. No mask is checked (AnyPS5 checks `0x2dff` only on the
  private variants).
- `int sceHttpAddRequestHeader(int id, const char *name, const char *value, uint32_t mode)`, in
  Kyty's order (`Network.cpp:1153-1170`): a mode other than 0 or 1 stops the run (Kyty stops there
  too), then `INVALID_ID` for an id that is not a template, connection or request, then a null name
  or value stops the run (no source). Mode 1 adds one more header. Mode 0 gives every header of
  that name the new value, names compared without case (RFC 9110 5.1, the name kept as given), and
  adds the header when there is none. Kyty adds nothing then (`Network.cpp:581-589`), which would
  drop the title's header without an error; libSceHttp2's overwrite in AnyPS5 adds it. Which one
  the console does is not known.

## Sending and reading (2026-11-13, `sdk/PROPOSAL-net.md` 4A, step 3: plain `http://`)

Since 2026-11-15 (`sdk/PROPOSAL-http2.md` step 1a) the exchange itself (resolve, connect, TLS,
send, response head and body, the error mappings below) lives in `system/libs/http_xfer.c`,
shared with libSceHttp2, which gives it its own codes; `http.c` keeps the handles, the checks
of each call, the redirect loop and keep-alive. Nothing below changed with the move, nor with
step 1b (the engine's table gained per-phase codes for libSceHttp2; libSceHttp gives TIMEOUT for
every phase, and its request has no overall time).

H's five remaining calls: `sceHttpSendRequest`, `sceHttpReadData`, `sceHttpGetStatusCode`,
`sceHttpGetAllResponseHeaders`, `sceHttpAbortRequest`. No reference sends a request with the
console's semantics: AnyPS5 answers `NETWORK` (`0x80431063`) for every send, read and getter
(`Export.cpp:259-299`, `:453-458`) and 0 for every abort (`:130-133`); Kyty answers `TIMEOUT`
(`Network.cpp:1235-1242`). So the transport below is Ariel's HTTP/1.1 client on its own
libSceNet (`net.c`), the console's layering (`sceHttpInit` takes a libSceNet pool), and each
answer is stated with its source or marked as Ariel's reading.

Numbers (level 6, the PS Vita's libhttp, the same family: vitasdk `include/psp2/net/http.h`,
fetched 2026-11-13): methods `GET` 0, `POST` 1, `HEAD` 2, `OPTIONS` 3, `PUT` 4, `DELETE` 5,
`TRACE` 6, `CONNECT` 7; versions 1.0 = 1, 1.1 = 2 (H passes method 0 and version 2,
`20261113-133444-system`). The error values are the same in vitasdk, Kyty `Errno.h:557-599` and
AnyPS5 `src/HttpErrors.hpp`. Prototypes: vitasdk's, with `size_t` for the sizes as AnyPS5 has them
for the PS5.

- **`int sceHttpSendRequest(int reqId, const void *postData, size_t size)`**: blocks until the
  response head is in; the body is left for `ReadData`. The order of the checks is that of
  `sceHttpTerm` / `sceHttpSetAutoRedirect`: `BEFORE_INIT` with no live context, then
  `INVALID_ID` for an id that is not a request. The URL's host is looked up by libSceNet's
  resolver (`sceNetResolverStartNtoa`, the handle's resolve timeout and retries), the socket is
  libSceNet's (`sceNetSocket` / `Connect` / `Send` / `Recv`). The request: the request line
  (`HTTP/1.0` or `HTTP/1.1` by the template's version), `Host` (with the port when it is not 80),
  `User-Agent` (the template's), the handle's fields in order, `Content-Length` for a body or a
  `POST` / `PUT`, and `Connection: close` when keep-alive is off; a field the title set itself
  replaces Ariel's of that name. A `1xx` head is skipped (RFC 9110 15.2). Redirects (301, 302,
  303, 307, 308 with a `Location`: absolute, scheme-relative or an absolute path) are followed
  while auto redirect is on, 303 as a `GET` without a body (RFC 9110 15.4.4), each on a new
  connection. The answers, Ariel's reading of the names (level 6): the server refused or not
  reachable, or a send / receive failure, `NETWORK`; a connect, send or receive wait past the
  handle's timeout `TIMEOUT` (`0x80431068`; each timeout bounds one wait, the time without
  progress); aborted `ABORTED` (`0x80431080`); the resolver's no-such-name, no-answer and
  no-DNS-server `RESOLVER_ENOHOST` / `ETIMEDOUT` / `ENODNS` (`0x80436007` / `3` / `2`).
- **`int sceHttpReadData(int reqId, void *data, size_t size)`**: the next body bytes that have
  come, up to `size`; 0 at the end (by `Content-Length`, the chunked framing with its extensions
  and trailer, or the server's close when neither is given; `HEAD`, 204, 304 have none). The
  connection closes at the end of the body.
- **`int sceHttpGetStatusCode(int reqId, int *statusCode)`**: the final response's status (after
  the redirects followed); a 404 is a status, not an error.
- **`int sceHttpGetAllResponseHeaders(int reqId, char **header, size_t *headerSize)`**: the
  library's copy of the final head, the status line, every field and the empty line as
  received; it lives until the request is deleted. Whether the console's block holds the status
  line is not known; `sceHttpParseResponseHeader` (AnyPS5 `Export.cpp:485-552`, measured on a
  PS5) matches only lines that start with the field name, so it reads either.
- **`int sceHttpAbortRequest(int reqId)`**: `BEFORE_INIT`, `INVALID_ID`, else 0, and the request
  is aborted: a `SendRequest` or `ReadData` waiting on it returns `ABORTED` at once, and so does
  every later one (shadPS4, PS4, per AnyPS5's note; AnyPS5 aborts nothing). Rank 6.

What stops the run, named (no source answers it, or no title has shown it): a scheme other than
`http://` and `https://`, user info or an IPv6 literal in the URL; a request URL on another host
than its connection's; a second send of a request; a body whose size is not the request's content
length, or a content length with no body; `TRACE`, `CONNECT`, a version other than 1 or 2; a
timeout of 0; a resolve timeout below 1 s (the resolver's `EINVAL`); a status line or
`Content-Length` Ariel does not read, a transfer coding other than chunked, a broken chunk, the
server closing inside the head or the framed body, 101; a head past 64 KiB, more than 10
redirects, a relative `Location` (Ariel's limits); reading, or asking the status or the head,
before the send; a null output; a request deleted while a call on it runs.

Deviations (`docs/PS5-ALIGNMENT.md`): connection reuse is Ariel's reading of the keep-alive flag
(next section); the error mapping above is a reading of names.

## Keep-alive (2026-11-13, the reuse of a connection)

Sources searched for the console's rules, none found: AnyPS5 `libSceHttp/Export.cpp:171-183`
discards the flag (`(void)enable_keep_alive`), and its libSceHttp2 transport makes connection reuse
throw (`docs/dev/debt/libSceHttp2.md`, "transport", which marks as unverified how the console pools,
schedules, validates and tears down); Kyty keeps the flag and opens nothing (`Network.cpp:167`);
shadPS4 (PS4, `src/core/libraries/network/http.cpp`, fetched 2026-11-13) stores it ("game-controlled
keep-alive intent"), never reads it, and makes a new cpp-httplib client per hop; vitasdk's header
names only the `enableKeepalive` argument. So nothing below is the console's behaviour: no rank of
`docs/PS5-ALIGNMENT.md` speaks, so it is Ariel's reading of the flag by HTTP's own rules, with the
flag's scope taken from where the API puts it (on the connection handle). A higher-ranked finding
(title H's call sites, rank 2) reopens it.

- A connection handle with keep-alive on holds at most one kept connection. A request whose
  exchange was persistent (RFC 9112 9.3: a 1.1 request and a 1.1 response, no `close` token in
  the response's `Connection` field nor in one the title set, a body framed by its length or
  chunks, not one to the close) and whose body was read to its end with nothing more received
  leaves its connection (with its TLS session for `https://`) to the handle; the handle's next
  request goes on it. A request that finds none, or another request using it, opens its own.
  Redirect hops are each a new connection and are not kept. An aborted request's, or a body left
  unread when the request is deleted, closes.
- Before a kept connection is used, one with something to read (the server closed it, or wrote
  past the answer) is closed and a new one opened (RFC 9112 9.3.1, 9.6). When the server closes
  it as the request goes out (the send fails, or the stream ends before any byte of the answer),
  an idempotent method (`GET`, `HEAD`, `OPTIONS`, `PUT`, `DELETE`, RFC 9110 9.2.2) is sent again
  once on a new connection; a `POST` is not sent twice (RFC 9112 9.3.1) and answers `NETWORK`,
  the answer of a send failure above.
- The kept connection closes with its handle (`sceHttpDeleteConnection`, or the `sceHttpTerm` that
  ends the last context). It has no idle timeout of its own: the server's close is seen at the
  next use. Not done: one connection kept across connection handles to the same server (a
  context-wide pool), which is what a title creating a handle per request would need; no source
  says the console has one.

## https:// (2026-11-13, `sdk/PROPOSAL-net.md` 5A, step 4)

An `https://` URL (port 443 by default, RFC 9110 4.2) goes through the same exchange, with a TLS
connection of libSceSsl (`ssl.c`, the board's OpenSSL; `research/libSceSsl-spec.md`, "TLS for
libSceHttp") on the connected socket, made with the SSL context `sceHttpInit` was given (copied
down to the template, connection and request as the net pool is). The handshake is bounded by the
connect timeout, as AnyPS5's libSceHttp2 bounds its own (`libSceHttp2/Transport.cpp:563-568`);
the sends and reads then go through the TLS connection with the same per-wait timeouts and
abort. `Host` leaves out the port when it is 443. A redirect may go from one scheme to the other;
a scheme-relative `Location` keeps the scheme of the URL it came from.

The handle's `sslFlags` (default 0xA7, Kyty), by the PS Vita's `SceHttpsFlag` names (vitasdk
`include/psp2/net/http.h`, level 6), whose values are those libSceSsl's verify options have on a
PS5 (AnyPS5's note, measured): `SERVER_VERIFY` 0x1 must be on (no title seen turns it off, and
there is no measurement of a console with it off: the run stops); `CN_CHECK` 0x4, `NOT_AFTER_CHECK`
0x8, `NOT_BEFORE_CHECK` 0x10, `KNOWN_CA_CHECK` 0x20 select the checks; `CLIENT_VERIFY` 0x2 has
nothing to send, as no client certificate is loaded; 0x80, in the default and named by no source,
is not read; any other bit stops the run at the send. With the default, an expired certificate
passes (as on the console with 0x8 off) and a wrong name or an unknown CA fails.

Answers (level 6, readings of vitasdk's names, `SceHttpsErrorCode`, the same values in Kyty
`Errno.h:600-602`): a check that is on failed `HTTPS_ERROR_CERT` (`0x80435060`); another
handshake failure (a protocol failure, the server's alert, TLS 1.3 only) `HTTPS_ERROR_HANDSHAKE`
(`0x80435061`); the socket failed or the stream ended inside the handshake, or a TLS send or read
failed after it, `HTTPS_ERROR_IO` (`0x80435062`). `HTTP_ERROR_SSL` (`0x80431075`) is not answered:
no source says which failure gives it. `sceHttpsGetSslError` (the failed checks' bits) is not
imported by the titles; the bits are printed (`[http] request N: certificate checks failed`).

## Test (`system/test_http.c`, 221 checks, in `make -C system check`)

Keep-alive (31 checks, 2026-11-13), against a loopback server that answers request after request
on one connection and counts the connections it accepts: three requests of one handle (`GET`,
chunked, `POST`) on one connection, and the control with keep-alive off on three; a new connection
after an answer with `Connection: close` (the server keeps it open), after a body left unread,
and for a `POST` after the server closed the kept connection while it waited; the server closing
the kept connection as the request goes out: a `GET` sent again on a new one, a `POST` answering
`NETWORK` on one connection; deleting a handle that holds a kept connection; over TLS, two
requests of one handle with one handshake. Controls: five planted defects in `http.c` each fail
the test (nothing kept, no check of a closed kept connection, no second send of a `GET`, a `POST`
sent twice, the answer's `Connection: close` ignored).

https:// (32 checks, 2026-11-13), against loopback TLS servers whose certificates the test makes
with OpenSSL's API (a test CA trusted through `ariel_ssl_ca_file`, another CA, an expired
certificate, one for another name, and a server that speaks TLS 1.3 only): by name, the request
decrypted on the server with `Host` and the port, SNI the name, TLS 1.2 agreed though the server
speaks 1.3; an IP literal with no SNI and its IP name matched; a body to a close without
`close_notify`; another CA's certificate and another name `HTTPS_ERROR_CERT` (the control the
proposal asks for); the expired certificate passing with 0x8 off and refused with it on; the
TLS 1.3-only server `HTTPS_ERROR_HANDSHAKE`; an `http://` redirect to `https://`; an abort of a
read waiting on TLS; the stops (a flag bit 0x100, a terminated SSL context, `sceSslTerm` while a
connection is open) with the control that the same fork harness without them does not stop.
Controls: six planted defects each fail the test (no certificate verification, TLS 1.3 allowed,
SNI sent for an IP literal, no `SSL_OP_IGNORE_UNEXPECTED_EOF`, every check on whatever the flags,
no name check). A seventh, the BIO not telling OpenSSL the end of the stream, does not: that path
also ends the read at 0 (`SSL_ERROR_SYSCALL` with no error), so it is a second route, not a defect.

Transfer (69 checks, 2026-11-13; 71 until step 4 took out the two `https://` stops), against a
loopback server thread, names through `net.c`'s
resolver with its lookup replaced: a GET's request line, `Host` with the port, `User-Agent`, the
title's field, `Connection: close` with keep-alive off and none with it on, `HTTP/1.0` from a 1.0
template and a name as `Host`; status, the head from the status line to the empty line, the body
by `Content-Length` in 4-byte reads and 0 past it; chunked with an extension and a trailer; a
body to the close; 404 with a body; 100 then 204; a `POST` body and its `Content-Length`; `HEAD`
with no body; a path redirect, an absolute one, 303 turning a `POST` into a `GET` without a body;
no such name, a refused port, a 0.2 s receive timeout (timed); abort of a waiting send and a
waiting read (at once, and the next read too), the wrong ids; the stops (a broken chunk, endless
redirects, a read before the send). Controls: redirect off
gives the 302 and its `Location`; a good request in the stop harness exits 0; six planted defects
in `http.c` (chunked read to the close, no redirects, `TIMEOUT` as `NETWORK`, an abort that does
not wake the wait, no `Connection: close`, the title's fields dropped) each fail the test (the
abort one by the 60 s guard: the send waits its 120 s timeout).

Handles and settings (89 checks, 2026-11-12):

Before a context: term and auto redirect answer `BEFORE_INIT`; a pool of 0 stops. Ids 1, 2
(contexts), 3 (template), 4 (connection), 5 (request), 6 after deletes (no reuse), 7 after the last
term. The defaults; settings copied template to connection to request; a later change on the
template seen there and not on the connection. Which handles each setter takes (resolve refused on
a request, every setter refused on a context or an unknown id). Headers: add, overwrite of two with
another case, overwrite of a new name, the parent's copy untouched, the mode stop before the id.
Deletes of the wrong kind refused, a connection's request staying, the last term ending every
handle. Every stop is checked in a fork (exit 7). Controls: the same template call on a context
must not stop; a refused delete's answer must not pass a check that wants an id.

## Title E (2026-11-25): sceHttpUriEscape

NID `YuOW3dDAKYc` (the name hashed, `tools/ps5scan` `nid()`), imported by title E's
`libSceNpCppWebApi.prx`. `int sceHttpUriEscape(char *out, size_t *require, size_t prepare,
const char *in)` (`system/libs/http.c`, "URI text"):

- Every byte of `in` except RFC 3986's unreserved set (section 2.3: `A-Z a-z 0-9 - . _ ~`) becomes
  `%` and two upper-case hexadecimal digits, whatever the locale.
- A null `in`, or both `out` and `require` null, `INVALID_VALUE` (`0x804311FE`).
- `require`, when given, gets the escaped length with its terminator; a null `out` then answers 0
  (a size query); `prepare` under that length `OUT_OF_MEMORY` (`0x80431022`) with `out`
  untouched; else the text and its terminator, 0. No context is needed (no `BEFORE_INIT`).

Source: AnyPS5 `5e58891` `core/libs/prx/libSceHttp/src/Uri.cpp:217-235` with its `copyOut`
`:167-173` (`6c1efc7` the same lines), the codes `src/HttpErrors.hpp:5`, `:11` (Kyty
`Errno.h:560`, `:565` the same values), its note `docs/dev/debt/libSceHttp.md:57` and tests
`core/libs/tests/GuestHttp.cpp:238-256`, `:589-595`; level 3. The note says the console's answer
for bytes past ASCII is not measured: Ariel escapes them as AnyPS5 does (a `%XX` per byte), an
open point, not a stop (the source gives a behaviour). Test (`test_http`, 12 more checks, 237 in all): every
byte 1..255 alone (size query, one byte short, exact, the byte after untouched), AnyPS5's
`"a b/~"` + U+00E9 -> `a%20b%2F~%C3%A9`, the empty text, the two `INVALID_VALUE` cases, no
context needed. Control: an escape that keeps the reserved `/` fails the check. Not run on the
board.

## Not done

- The console's CA list, which H looks for at `/system/common/cert/CA_LIST.cer`, stays absent
  (the board's bundle is trusted instead). A context-wide connection pool (no source).
  Keep-alive, `https://` and the
  plain transport not run on the board: H's URL is `https://`, so H should now reach its store's
  server (the internet: a run with the author).
- Board `20261112-123832-system` (headless `run-h`, PASS, `/data` empty): H calls `sceHttpInit(1, 1,
  0x400000)`, `CreateTemplate`, `CreateConnectionWithURL` and `CreateRequestWithURL` and stops at
  0.6 s at `sceHttpSendRequest` (`eboot.bin+0xbb24a`), the trap this lot leaves. The screen run in
  `next_prompt.md` is still to do.
