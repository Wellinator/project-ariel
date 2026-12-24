# libSceHttp2: tests and board runs

Part of the libSceHttp2 specification: [index](../libSceHttp2-spec.md).

## Test (`system/test_net.c` for the handles, `system/test_http2.c` for sending and reading, in `make -C system check`)

Init: count 0 and a 64 KiB pool refused with the measured codes and no id used; the first context
is 1, the next 2. Templates and requests: the shared counter (template 3, request 4, then 5 after
a delete: no reuse), wrong kinds refused with `0x817B1100`, the settings copied from template to
request and a request setting not reaching the template, the header modes and lower-case names,
the order of the header checks, delete and term taking what they own, pool stats (28 bytes:
bytes 28-31 untouched). Every stop is checked in a fork (exit 7). Controls: a refused call's
answer must not pass a check that wants an id; version 3 with flag 0 and a `TE: trailers` header
must not stop (a check that stopped on everything would fail them).

`system/test_http2.c` (130 checks, 2026-11-15; "version 3 stops" among them until 2026-11-22, now
"version 3 over `http://` does not stop"): a loopback server thread, one path per case. GET
with the wire checked (HTTP/1.1, `Connection: close`, the user agent, the title's header, no
length), status, the three length kinds, the raw head byte for byte, reads to 0; HTTP/1.0; bodies
by length, length set later, one chunk with no length; 302 / 303 / 307 and another origin (method,
body and dropped fields); 6 redirects followed, a 7th stops; every measured code above (lookup,
refusal, reset in the head and in the body, a close in the head, a short body, receive / send /
overall times, abort before a send, during a send and during a read) and the after-failure answers
(status 0 even after a 307, length and read `0x817B1065`, the send's error again, failed reads
repeating). Stops checked in a fork (exit 7), each with a control that must not stop (a 401
without a challenge, a body of its length, a setter before the send). Planted defects, each in a
copy (2026-11-15): 14 of 14 caught (each measured code swapped for another, libSceNet's codes
replaced by libSceHttp's, the short body stopping, ALREADY_SENT off, NOT_CONNECTED, the status kept
after a failure, a failed read forgotten, the length kinds, the redirect's GET). Not tested off the
board: the connect time (loopback connects at once).

`https://` (61 more, 191 in all, 2026-11-15): test CAs and certificates made with OpenSSL's API,
one loopback TLS server per certificate (the test CA's, another CA's, expired, another name, not
yet valid, expired and another name, TLS 1.3 only) and raw servers that close, reset or answer
plain text after the ClientHello. A GET with its status and body; each of the seven measured codes;
the order (expired and another name gives the name); not yet valid stops; the failure given again
and the status 0; each check off with its option, disable 0x3d then enable 0x21, enable 0x8 again,
the options on a context reaching a template made after; a bit outside 0x3d and `SERVER_VERIFY` off
at the send stop; the callback's arguments (the SSL context, the failed bits 0x20 and 0x4, a chain
of one, the argument), once per handshake (2 over a redirect), not called for a failed handshake;
a refusal (-1 and 1) stops with a control answering 0 that does not; the callback on a context
stops; authentication off on a request and on a template gives the 401, on a context
`0x817B1100`, on again stops. Planted defects, each in a copy (2026-11-15): 17 of 17 caught (the
options ignored, authentication ignored, a refusal going on, the callback not called or given 0
bits, the checks not deferred, the order swapped, a reset read as a close, the alert, the close and
the not-TLS reply misread, not-yet-valid passed on, the context's options or authentication
stopping, the callback allowed on a context, bits outside 0x3d accepted, an enable that does not
set).

Cookies (38 more, 229 in all, 2026-11-15): the box calls (64 KiB - 1 refused, the pool rounded and
mapped read-write under its name, a failed map's answer as is, `SetCookieBox` on each wrong kind and
an unknown box, a header on a box refused); one response setting nine cookies (two paths, a secure
one, two other domains, Max-Age, a past and a future Expires, no path, Max-Age before a past
Expires) and the exact `cookie` field sent back on four paths and two hosts, over `https://` with
the secure one; the title's cookie fields joined with the box's after its other fields, and alone
without a box; a box on a request, box 0; a redirect's cookie sent on the next hop, none to another
host; Max-Age=0 removing one; 120 s later (a test clock skew) Max-Age=60 gone; the flush; a
`Domain=.LOOP.test` stored and sent to loop.test, not to 127.0.0.1. Planted defects, each in a copy
(2026-11-15): 16 of 16 caught (the path ignored, the expiry ignored, the namesake kept, any Domain
taken, any host matched, Secure ignored, Expires before Max-Age, no sort, no rotation, the default
path `/`, nothing stored, the title's fields joined wrongly, a flush that does nothing, an unknown
box taken, the pool not rounded, the map's error hidden). A seventeenth, an expired cookie stored,
changes nothing a request sees (the expired go before every match) and was replaced by the
namesake one.

Asynchronous calls (63 more with the redirect-callback control, 292 in all, 2026-11-16): title C's sequence on a real equeue with its
level-triggered user event: a 0x9000-byte POST in chunks of 0x4000, 0x4000 and 0x1000, a result per
chunk after the event, `WaitAsync` polled with a timeout of 0, the body read 4 bytes at a time to a
result of 0; the server receives one `Content-Length: 36864` and the bytes in order. `WaitAsync`
before any operation and after the last result: `0x817B1079`. A result's 24 bytes (padding and
pointer 0); a read of size 0; chunks with no option queue their results but trigger nothing; an
edge-triggered event counts exactly one trigger per result; results come out oldest first (a
send's, then a read's); a POST in 2 chunks to a 307 sent again whole; a refused connection in the
send's result, then status 0, `0x817B1065` for a read, the refusal again for a send; an abort
during a waiting read gives `0x817B1080` in its result; `WaitAsync`'s three checks in their order;
unknown ids. Stops checked in a fork: a chunk past the content length (control: the chunks of the
length), a send while one runs, a non-null last argument, no content length, a read before the
send, a synchronous send after a chunk. Planted defects, each in a copy (2026-11-16): 14 of 14 caught (AnyPS5's
reading (3B), both halves: `ReadDataAsync` answering `0x80436063` and `WaitAsync` stopping on an
empty queue; no trigger; no user data; newest first; the event types swapped; only the last chunk
kept; the early chunks' results not queued; a failed send's code hidden; a read's count lost; the
checks of `WaitAsync` out of order; a redirect callback stopping every send; a redirect callback
ignored; a synchronous send after a chunk taken).

Redirect callback (22 more, 314 in all, 2026-11-16; amendment 1): a callback answering 0 over 2
hops (called once per redirect, the request, 302, the argument, the Locations in order, GET); a
POST's 303 (the callback gets GET, the body dropped) and 307 (POST, the body kept); a callback
answering -1 (the 302 is the response, its empty body read, the Location never asked for); a PUT's
307 with no body left as GET by the callback (followed as GET); a callback set and no redirect
(not called); C's pattern through `SendRequestAsync` (called once on Ariel's thread with the
Location and C's object, followed). Stops checked in a fork: a null method left; a method changed
with a body to send (control: changed with no body goes on); 7 redirects answered 0 (the cap);
control: the 7th refused, after 7 calls, does not stop (the cap is after the call). Planted
defects (`private/work/http2/plant5.sh`, not versioned): 9 of 9 caught, the amendment's two
controls among them (the callback not called; a refusal followed anyway), and the old stop, the
method before the choice, the method left ignored, the cap before the call, a null method
followed, the argument lost, a method change with a body taken. Two mutations were equivalent and their code was
removed: a busy check in `SendRequestAsync` (the already-sent check stops first) and a check of the
chunks against the content length (the send's size check stops with the sizes).

HTTP/2 (106 more, 420 in all, 2026-11-22; amendment 2): a loopback HTTP/2 server made with
nghttp2's server side over TLS (the test CA's certificate; ALPN `h2` when offered, else
`http/1.1`), one path per case, which records the fields it received in order. A version 3 GET
with the wire checked (`h2` selected, `:method`, `:scheme`, `:authority`, `:path`, `user-agent` and
the title's field in order and nothing else), status, kind 0, the head block byte for byte, the
body, `0x817B1066` after it; the title's `Host` as the `:authority` and its own user agent; no
`content-length` (kind 1, the body to the stream's end); a 204; a 103 block before the 200; title
D's calls (`SendRequestAsync(req, NULL, 0, NULL, NULL)`, `WaitAsync` polled, the status and head,
`ReadDataAsync` to a result of 0); a POST by length, a 200,000-byte POST and a 200,000-byte
response (past the 65535-byte window both ways, every byte in order), a PUT with no content length;
a POST's 302 followed as a GET over HTTP/2 with the redirect callback's arguments, and a callback
that refuses; cookies stored from the block and sent back as one more `cookie` field after the
title's two; version 3 over `http://` (an HTTP/1.1 request, no upgrade, the raw head) and
redirected to `https://` (still HTTP/1.1, `http/1.1` selected); versions 2 and 1 to the HTTP/2
server (`http/1.1` selected, HTTP/1.1 and HTTP/1.0 on the wire), to a server that answers
`http/1.1` and to one without ALPN; the measured answers over HTTP/2 (a refused connect and what
follows it, another CA, a TLS 1.3-only server, a server that refuses the ALPN offer with an alert,
the receive time in the head and in the body with the failed read repeating, the overall time, an
abort). Stops checked in a fork: a server without ALPN (and no HTTP/2 preface sent to it), a server
that answers `http/1.1`, a body cut by `RST_STREAM` after 3 of 10 bytes (the read must not end: an
end exits 9), the connection closed inside the body and with no answer, trailers, a GOAWAY with an
error though the stream is answered, a GOAWAY that leaves the request out, a redirect to `http://`,
a 401 with a challenge; controls that must not stop: the plain GET, a GOAWAY with no error that
keeps the stream, the 401 with authentication off. Planted defects, each in a copy
(`private/work/http2/plant6.py`, not versioned; 2026-11-22): 18 of 18 caught, 2A's three controls
among them (the ALPN answer not required; a reset stream read as ended; every version offering
`h2`, which stops the first version 2 request), and versions 1 and 2 offering no ALPN, the status
line of HTTP/1.1, the title's host sent as a field too, the cookie fields joined, the receive window
never opened, a GOAWAY's error ignored, trailers ignored, version 3 over `http://` spoken as
HTTP/2, no `content-length` on a POST, an early close answering `0x817B1064`, the user agent not
sent, an informational block taken as the response, `:status` kept as a line, a redirect to
`http://` followed, and the request's stream never ended (caught by the test not ending in 240 s).
Not tested: a real server (the board, with the network), the send time over HTTP/2 (it stops over
TLS, as before), nghttp2 1.64.0 at run time (the image's; the test runs on the container's 1.68.0,
the image's builder only compiles against 1.64.0), a memory checker on the engine (the container
has no sanitizer runtime).

WebSocket requests (101 more, 527 in all, 2026-11-24; [websocket](websocket.md)): `ws_checks`,
run last, and alone with `test_http2 ws`. Create: each of the seven bad arguments gives
`0x817B11FE` with the receive buffer untouched (0xcc), also with an unknown template; an unknown
template `0x817B1100` with the buffer zeroed, also with an `http://` or a null URL (template before
URL); a context as the template `0x817B1100`; with a template, a null URL `0x80433060` and
`http://`, `https://`, `wsx://` and an empty URL `0x817B1061`, each with the buffer zeroed; a URL
with no scheme stops (exit 7); `ws://`, `WSS://` and `Ws:/bad` accepted with the next ids of the one
counter, between two plain requests. Sends and close: on a plain request, a template, a context,
an unknown id and 0, a null text or data `0x817B11FE` before the id, then `0x817B1100`; on the
WebSocket request `0x817B1065` (text with flags 0xff and an async option, data of size 0), a null
text or data or an option `0x817B11FE`, a close with no status and no reason `0x817B1065`, a reason
without a status `0x817B11FE` (on an unknown id too). The request's setters and a header answer 0
(and a setter does not stop, in a fork: the control). Each of the nine named stops in a fork must
exit 8, the code the test's `ariel_stop` gives a message naming a WebSocket request (another stop
exits 7); the control is the plain request's abort, which answers 0. Deleted: the WebSocket
request answers `0x817B1100` everywhere after `DeleteRequest`, and a second delete too; after
`DeleteTemplate` its other WebSocket requests are gone and a create on it gives `0x817B1100`.
Library controls (`HTTP2_WS_MUTATION` 1..5 in `libs/http2.c`, built with `test_http2` and run in
`check` on `test_http2 ws`, each one must fail; 2026-11-24): 5 of 5 fail. 1 the buffer not zeroed
(4 bad), 2 the URL before the template (2 bad), 3 a send answering 0 instead of NOT_CONNECTED
(6 bad), 4 `http://` accepted (1 bad), 5 a synchronous send not stopped (1 bad: the child dies on
the missing transfer, so it does not exit 8). Not tested: a handshake, which Ariel does not have,
and title E's own calls (no board run yet).

## On the board

- `20261107-203606-system` (`run-a`): PSN.prx creates pool 1 (`"WebApiUserProfile"`, 0x4000 bytes),
  SSL context 1 (0x60000), HTTP/2 context 1 (0x80000, one request) and web API library context 1
  (0x80000); its `libSceNpCppWebApi.prx` maps 0x80000 bytes of flexible memory and initialises
  libSceJson2, then the title stops at libSceNpGameIntent `sceNpGameIntentInitialize` from
  `PSN.prx+0x5ff1`.
- `20261111-105355-system` (`run-c`, headless, PASS, 1 s): C creates context 1 (0xa0000 bytes,
  5 requests, net pool 1, SSL context 1) and template 2 (version 2, proxy flag 1); later its online
  module makes net pool 2, SSL context 2, HTTP/2 context 3 and web API library context 1, then the
  title stops at libSceNpWebApi2 `sceNpWebApi2PushEventCreateHandle` (`eboot.bin+0x67f9a71`). None
  of the other twelve functions of this lot was called.

SetAutoRedirect (2026-12-07, 14 checks; `test_http2` 541): off on a request, a 302 goes back with
status 302 and the redirect callback not called; off on a template, its request's 302 too; 2 on
that template's request follows (200); a context, a cookie box and an unknown id `0x817B1100`; set on a request
already sent stops. Control: on (1), the 302 is followed (200) and the callback called once.
Mutants (by hand): the flag ignored by the send, a context kept, only 1 taken as on, the default
off, the value not stored: each fails.
