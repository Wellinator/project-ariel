# libSceHttp2: sending and reading (step 1)

Part of the libSceHttp2 specification: [index](../libSceHttp2-spec.md).

## Sending and reading (step 1, 2026-11-15)

Proposed and approved in `sdk/PROPOSAL-http2.md` (1A, 2A), with what titles A and C do at each call
site. Every code marked measured is rank 4: AnyPS5's note ("libSceHttp2 measured failures" and
"error paths") has it from a payload's calls on a PS5 with firmware 13.590.001. The rest is rank 6
(AnyPS5's code, SharpProspero as it cites).

**The transport.** One request, one connection: Ariel's HTTP/1.x engine (`http_xfer.c`, shared
with libSceHttp, `research/libSceHttp-spec.md`) on libSceNet's resolver and sockets, every
request with `Connection: close` (AnyPS5 `Transport.cpp:780`, "a request uses one connection").
Template version 1 sends HTTP/1.0, version 2 HTTP/1.1. Version 3 is HTTP/2 over `https://`, ALPN
`h2` offered and required (below, "HTTP/2"; title D makes such a template), and HTTP/1.1 over
`http://`, with no `Upgrade` field: a version 3 request created with an `http://` URL is a version
2 request from then on, its redirects too (AnyPS5 `6c1efc7` `Transport.cpp:359`). Neither half has a
console measurement: that version 3 works with `http://` URLs is concluded from homebrew that does
it (AnyPS5's note, "version 3 over HTTP"), and that a redirect to `https://` does not bring HTTP/2
is only what AnyPS5 does. The
method is the text the request was created with: `GET`, `POST`, `HEAD`,
`OPTIONS`, `PUT`, `DELETE`, case-sensitive (RFC 9110 9.1); any other stops. The request line, Host,
User-Agent (the template's), then the title's headers as stored (lower-case names). A body goes
with `Content-Length` (none on a request without a body whose method expects none, RFC 9110 8.6;
AnyPS5 sends `Content-Length: 0` there, the console is not known); after
`sceHttp2SetRequestNoContentLength` a body goes as one chunk (`Transfer-Encoding: chunked`, AnyPS5
`Transport.cpp:800-802`), and over HTTP/1.0 that stops. `https://`: below, "https://".

**`sceHttp2SendRequest(req, post, size)`**: connects, sends, reads the response head. The body
must be the request's content length (`CreateRequestWithURL`'s, or `SetRequestContentLength`'s)
unless no length was set; else it stops (AnyPS5 `Transport.cpp:1100`). The request's overall time
starts here (120 s, AnyPS5 `Transport.hpp:54`; no setter is bound yet) and bounds every later wait
of the request, reads included (`Transport.cpp:423-426`). Redirects 301, 302, 303, 307, 308 with a
Location are followed (automatic redirect on by default, `Transport.hpp:52`; `1891347`
`Transport.hpp:59`), up to 6
(SharpProspero via AnyPS5 `Transport.cpp:1146`): a 303, and a POST's 301 or 302, go on as GET
without the body and its `content-*` fields; to another origin the credentials, `cookie`, `origin`
and `referer` are dropped (`Transport.cpp:1134-1160`, RFC 9110 15.4). A seventh stops. A redirect callback
(`sceHttp2SetRedirectCallback`; title C sets one on every request, `eboot.bin+0x13f8f59`) is
called before each redirect, on the thread that runs the send, as `cb(req, status, &method,
location, arg)`: the method already chosen (GET for a 303 and for a POST's 301 or 302), the
Location as received (AnyPS5 `Transport.cpp:1137-1145`, rank 6, not measured; C's callback reads
those arguments, `+0x13f65a0`). 0 follows with the method the callback leaves; any other answer
does not, and the 3xx is the request's response (status, head, body). The cap of 6 is checked
after the call (AnyPS5). A null method left, a method Ariel does not send, or a method changed
while a body is still to be sent (a 307 or 308 with a body) stops named (`sdk/PROPOSAL-http2.md`,
amendment 1, approved and done 2026-11-16). A 401 or 407 that carries a
challenge stops while authentication is on, the default (`Transport.hpp:51`; answering is not
done; `sceHttp2SetAuthEnabled`, "https://"). A second send: after a failure the same failure again (measured);
after a complete response `0x817B1066` (measured); otherwise it stops.

**`sceHttp2ReadData(req, buf, size)`**: the next body bytes, as many as have come up to `size`
(`INT_MAX` at most); 0 at the end and for a size of 0. After a failed send `0x817B1065`; a failed
read's answer is given again by every later read (both measured). A null buffer stops.

**`sceHttp2GetStatusCode(req, int *)`**: the final status; after a failed send 0, stored and
answered (measured; also when a redirect's first status was read). **`GetResponseContentLength(req,
int *kind, uint64_t *len)`**: kind 0 with the length of a `Content-Length`, 1 when there is none,
2 for a chunked body (SharpProspero via the note; a chunked `Transfer-Encoding` wins over a
length, RFC 9112 6.3); `0x817B1065` after a failed send (measured). **`GetAllResponseHeaders(req,
char **, size_t *)`**: the final response's head as received, status line to the empty line, no
NUL counted, kept until the request is deleted (the note); after a failed send the send's answer
(AnyPS5 `Transport.cpp:1258-1260`). For an HTTP/2 response the head is its header block rebuilt
as lines (below, "HTTP/2"). Each of the three on a request not sent, or with a null
output, stops (AnyPS5 throws, `Export.cpp:166-174`).

**`sceHttp2AbortRequest(req)`**: 0, and a send or read waiting on the request answers
`0x817B1080` at once, as does a send made after it (measured, "abort before a send").
**`SetRequestContentLength(id, len)`** / **`SetRequestNoContentLength(id)`**: on a template or
request (AnyPS5 `Export.cpp:339`, `:479`); the last one called wins. Every setter on a request
already sent stops (AnyPS5 `Export.cpp:140` throws).

Ids: each call on an id that is not a request answers `0x817B1100`.

| Failure | Answer | Source |
|---|---|---|
| The overall time ran out | `0x817B1068` | measured |
| The receive time ran out (any scheme) | `0x817B1222` | measured |
| The TCP connect time ran out | `0x817B1221` | measured over `http://` |
| The send time ran out over `http://` | `0x817B1223` | measured |
| The server closed before the end of the head | `0x817B1064` | measured |
| Aborted | `0x817B1080` | measured |
| A refused or failed connect | libSceNet's code (refused `0x8041013D`) | refused measured; the rest prosper #2894 via the note |
| A reset over `http://` | `0x80410136` | measured |
| The host has no address | `0x804101E6` (libSceNet's) | measured |
| A body shorter than its length over `http://` | read as the end (0) | measured |
| A failed TLS handshake | libSceSsl's code, seven measured | "https://" below |
| No DNS server, a lookup timeout (`0x804101E2` came after 32 s with 1 s set), a TLS handshake or TLS send time, another TLS failure, another socket failure, a truncated chunk | stops, named | not measured |
| HTTP/2 only: no `h2` selected by ALPN, a stream reset, a GOAWAY with an error, trailers, the connection closed before the response's end, a protocol failure | stops, named | not measured ("HTTP/2" below) |

Ariel's reading where the console is not measured: a phase's time is per wait (the time without
progress), as libSceHttp's; the overall time is checked at each wait, not before reading bytes
already received (whether the console lets a title read a response buffered before the overall time
ran out is not measured, the note).

**`sceHttp2SetAutoRedirect(int id, int enable)`** (`b9AvoIaOuHI`, 2026-12-07, title F; class B):
kept on a template or request and copied into the requests a template creates; a library context
or a cookie box answers `0x817B1100` (AnyPS5 `1891347` `Export.cpp:321-322`, `docs/dev/debt/changes/claude-http2-callback-setters.md:5` naming this call; its note "libSceHttp2
request options": the kinds and codes of every option setter follow the 13.42 module's run in an
emulator, rank 4), an unknown id too; set on a request already sent, the run stops (as every
setter, no source). Off (0): a send makes the 301 / 302 / 303 / 307 / 308 the response, status,
head and body, and does **not** call the redirect callback (AnyPS5 `Transport.cpp:1208`, its test
`GuestHttp2Transport.cpp:845`, rank 4); any other value is on (AnyPS5 tests it as a truth value).
Title F calls it on its first HTTP request (read statically 2026-12-05; not reached on a run yet).
