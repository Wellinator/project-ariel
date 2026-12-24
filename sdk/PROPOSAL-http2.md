# Proposal: libSceHttp2 sends and reads requests, synchronous and asynchronous (2026-11-15)

Status: **approved 2026-11-15, the recommended options** (the author: "Vamos prosseguir": 1A,
2A, 3A, 4A, 5A). **Step 1a done 2026-11-15**: the HTTP/1.x engine moved out of `http.c` into
`system/libs/http_xfer.c` / `http_xfer.h`, unchanged for libSceHttp (`test_http` 225 the same;
control: libSceHttp's timeout code planted as its network code fails 1 check); each library
hands it a table of its error codes and the names its stops give (`struct http_codes`), and
keep-alive stays libSceHttp's (the engine only closes). **Step 1b done 2026-11-15**: the
synchronous calls (`SendRequest`, `ReadData`, `GetStatusCode`, `GetResponseContentLength`,
`GetAllResponseHeaders`, `SetRequestContentLength`, `SetRequestNoContentLength`, `AbortRequest`)
on the engine with the measured codes; the engine's table gained a code per wait phase, the
overall time, the close before the head's end, libSceNet's own codes for a failed connect or a
reset, and the short body read as ended; a code of 0 stops the run naming the failure
(`research/libSceHttp2-spec/sending-and-reading.md`, "Sending and reading"; `system/test_http2.c` 130 checks, 14
planted defects caught; `test_http` 225 the same). **Step 2 done 2026-11-15**: `SslEnableOption`,
`SslDisableOption` (on a context too), `SetSslCallback`, `SetAuthEnabled`; `https://` with the
checks read after the handshake and the seven measured handshake codes passed on, the callback
after each handshake (0 goes on, a refusal stops), a challenge stopping only while authentication
is on (`research/libSceHttp2-spec/https.md`, "https://"; `test_http2` 191 checks, 17 planted defects
caught). **Step 3 done 2026-11-15**: `CreateCookieBox`, `SetCookieBox`, `CookieFlush` and AnyPS5's
cookie store (`system/libs/http2_cookie.c`): `Set-Cookie` stored per response and hop, the matching
cookies sent in one field (`research/libSceHttp2-spec/cookies.md`, "Cookies"; `test_http2` 229 checks, 16
planted defects caught, the path and the expiry among them). **Step 4 done 2026-11-16**:
`SendRequestAsync`, `ReadDataAsync`, `WaitAsync` as C reads them (3A): the chunks kept up to the
content length and sent with the last, a result per call queued and the user event triggered,
`WaitAsync` answering `0x817B1079` when nothing is ready (`research/libSceHttp2-spec/async.md`,
"Asynchronous calls"; `test_http2` 292 checks, 14 planted defects caught, AnyPS5's reading (3B)
among them). Reading C for it found that **C sets a redirect callback on every request**; calling
it is **amendment 1, approved 2026-11-16 (1A; the author: "Prossiga com a recomendação") and done
the same day** (below): the callback is called before each redirect, 0 follows with the method it
leaves, another answer makes the 3xx the response (`research/libSceHttp2-spec/sending-and-reading.md`, "Sending and
reading"; `test_http2` 314 checks, 9 planted defects caught, both of the amendment's controls
among them). **Amendment 2, HTTP/2 for version 3 templates through nghttp2, approved 2026-11-22
(2A) and done the same day** (below; `research/libSceHttp2-spec/http2.md`, "HTTP/2"; `test_http2` 420
checks, 18 planted defects caught). Class B of the offline route, after
libSceNet (`research/import-coverage/status.md`, status; `next_prompt.md`).

## Why

18 libSceHttp2 imports are unbound (`private/coverage/unbound40.tsv`): 11 only title A
imports, 4 that A and C share, 3 only C imports, all from each title's `eboot.bin`. Ariel's
libSceHttp2 (`system/libs/http2.c`, `research/libSceHttp2-spec/basics.md`) has contexts, templates,
requests and their settings, but nothing sends a request: a title that sends one stops at the
import trap. Two things make this more than a lot of functions:

- **C uses the asynchronous calls** (`sceHttp2SendRequestAsync`, `ReadDataAsync`, `WaitAsync`),
  with completions delivered as a user event on the title's own event queue. Ariel has no
  asynchronous request today, so this is a new way of waiting (rule 4).
- **The two sources disagree** on `ReadDataAsync`, and the title's own code takes a side.

The HTTP/1.1 transport itself already exists in Ariel's libSceHttp (`system/libs/http.c`,
`sdk/PROPOSAL-net.md` steps 3 and 4: plain and `https://`, keep-alive, redirects, timeouts,
abort).

## What the titles do (read in their binaries)

Method of 2026-11-13 / 2026-11-15: the flat image by its `PT_LOAD` segments (`tools/ps5scan`
`Elf`), each NID's GOT slot from the jump-slot relocations, the PLT stub that jumps through it,
the direct calls to the stub, the code before and after each call (objdump). Rank 2 of
`docs/PS5-ALIGNMENT.md` ("the title's own call sites").

**Title A** (synchronous; one site each unless said, in one setup function near `+0x14d0500`):
- `sceHttp2CreateCookieBox(0x80000)` once, the id kept in a global; then per template
  `sceHttp2SetCookieBox(tmpl, box)`.
- `sceHttp2CreateTemplate(ctx, userAgent, 2, 1)`: version 2, automatic proxy 1 (as C).
- `sceHttp2SetAuthEnabled(tmpl, <byte from a global>)`, `sceHttp2SslDisableOption(tmpl, 0x3d)`,
  then `sceHttp2SslEnableOption(tmpl, <a global>)`: all verification bits off, then the title's
  own choice on; `sceHttp2SetSslCallback(tmpl, fn, arg)`, a negative answer is an error.
- `sceHttp2SendRequest` (3 sites), `ReadData` (2), `GetStatusCode`, `GetResponseContentLength`,
  `GetAllResponseHeaders`, `SetRequestContentLength`, `SetRequestNoContentLength`,
  `AbortRequest`, `CookieFlush`. `ReadData`: negative = error, 0 = end, above 0 = bytes.

**Title C** (asynchronous; a request object holds the request id at `+0x220` and a pointer at
`+0x228`):
- The pointer is a 32-byte record C zeroes and fills with `{equeue, user event id}` (`+0x13f2a02`):
  AnyPS5's `Http2AsyncOption` layout (`core/libs/SceTypes.hpp:1483-1489`: equeue 8 bytes, event
  id 4, padding 4, user data 8, reserved 8).
- `sceHttp2SendRequestAsync(req, chunk, n, option, NULL)` (`+0x13f4610`): the body is sent in
  chunks of at most 0x4000 bytes read from a stream. Answer `0x817B1021` or `0x817B1079`: C goes
  to its wait; 0 or above: the chunk counts as sent; below 0 otherwise: error.
- `sceHttp2WaitAsync(req, &result, &timeout, NULL)` with `timeout` 0 and a zeroed 24-byte result
  (`+0x13f46d9`). Answer `0x817B1079`: **nothing ready, C returns and tries later**; below 0:
  error; else it reads `result+0` and `result+8`. AnyPS5's `Http2AsyncResult` layout
  (`SceTypes.hpp:1475-1481`: event type, request id, result, padding, reserved pointer) fits:
  event type 0 = a send finished (result below 0 an error; else C compares its offset with the
  body size and sends more or goes on), type 1 = a read finished (result below 0 an error, 0 the
  end of the body, above 0 the bytes read).
- `sceHttp2ReadDataAsync(req, buf, n, option, NULL)` (2 sites): below 0 is an error. **C has no
  other way to read a body** (it does not import `sceHttp2ReadData`).
- `sceHttp2GetStatusCode`, `GetResponseContentLength`, `GetAllResponseHeaders`, `AbortRequest`.
- Neither code names `0x817B1021` or `0x817B1079` in a log line; their console names are not
  known.

## Facts

| Fact | Level, rank, source |
|---|---|
| A template of version 1 is HTTP/1.0 and one of version 2 HTTP/1.1, each with or without TLS. Version 3 is only for HTTPS, with a server that agrees to `h2` by ALPN | 3, rank 6: AnyPS5 `5e58891` note `docs/dev/debt/libSceHttp2.md` ("libSceHttp2 transport"), `Transport.cpp` |
| The failure codes of a PS5 (firmware 13.590.001, measured from a payload; the synchronous answer and the asynchronous result are the same code). With `http://`, HTTPS/1.1 and HTTP/2: `0x817B1080` aborted, `0x817B1068` the overall time ran out, `0x817B1222` the receive time ran out; `0x817B1064` when an HTTP/1.x server hangs up with the headers incomplete. With `http://`: `0x817B1221` and `0x817B1223` for the connect and send times, `0x80410136` for a reset. `0x804101E6` when the DNS lookup fails, `0x8041013D` when the connection is refused | rank 4 (AnyPS5 note, "measured"): "libSceHttp2 measured failures", the first entry of the note |
| After a failed send: `GetStatusCode` answers 0 and stores 0, content length and read answer `0x817B1065`, another send the same error | rank 6, the same note ("error paths") |
| `GetResponseContentLength(req, int *kind, uint64_t *len)`: kind 1 = no `Content-Length`, 2 = chunked; `GetAllResponseHeaders(req, char **hdr, size_t *size)`: the final raw header block, owned until the request is deleted | rank 6 (SharpProspero, as the note cites); the HTTP/2 serialization rank 4 (firmware 11.00 disassembly), not needed for version 2 |
| `ReadDataAsync` is `mov eax, 0x80436063; ret` in "the bundled module" | rank 4 (AnyPS5 note, "asynchronous requests"; firmware not named) |
| `WaitAsync` needs somewhere to put the result, no option and a request that exists; it then takes one 24-byte result from the queue. With nothing queued the module aborts, and its `timeout` argument has no effect | rank 4, the same entry |
| AnyPS5's only asynchronous path (offline mode): the send queues `{req_id, result}` and calls `sceKernelTriggerUserEvent(option->equeue, option->user_event_id, option->user_data)` | rank 6, `core/libs/prx/libSceHttp2/Export.cpp:86-110`, `:397-416` |
| Cookie boxes: `CreateCookieBox(size_t pool)` needs at least 64 KiB, the pool rounded up to 16 KiB and mapped as flexible memory; `SetCookieBox` on a template or request takes a live box or 0; `CookieFlush` empties a box, 0 for any other id; matching cookies are sent and `Set-Cookie` stored by RFC 6265 | rank 4 for the box calls (a run of the 13.42 module in an emulator, the note "cookie store", `Cookies.cpp`); the network side rank 6 |
| SSL callback `int cb(int sslCtx, unsigned verifyErr, void *const *certs, int nCerts, void *arg)`: 0 accepts, else refuses; verification bits default `0x3d` | rank 6 (AnyPS5 `SceTypes.hpp:1455`, the note "SSL callbacks", etaHEN's header as it cites) |
| Ariel's libSceHttp transport: HTTP/1.1, `https://` through libSceSsl's TLS 1.2, keep-alive per connection handle, redirects, connect / send / receive timeouts, an abort that wakes its waits through a pipe | 1, `system/libs/http.c` (`exchange`, `read_body`, `struct http_xfer`), `research/libSceHttp-spec.md` |
| Ariel's libkernel has user events (`sceKernelAddUserEvent*`, `sceKernelTriggerUserEvent`) | 1, `system/libs/nid_table.c` |

The disagreement: rank 4 says the console's `ReadDataAsync` always fails and `WaitAsync` cannot
answer "nothing yet"; rank 2 (C's code) needs both to work, since C reads every body through
`ReadDataAsync` and polls `WaitAsync` for `0x817B1079`. The firmware of AnyPS5's reading is not
named; C was built against a console library that worked for it. The rule "the title arbitrates
within the ranks" (`docs/PS5-ALIGNMENT.md`) takes C's side; the spec records both.

## Options

**1. The transport**

- **1A (recommended): one HTTP/1.x engine for both libraries.** The transfer code of `http.c`
  (`struct http_xfer`, connect, TLS, send, head and body reading, redirects, abort) moves to a
  shared internal file; libSceHttp and libSceHttp2 call it with their own handles, settings and
  error codes. Versions 1 and 2 as the note says (both titles pass 2). Version 3 (HTTP/2 over
  ALPN) stops, named: no title uses it, and it would need an HTTP/2 framer.
- **1B: a second engine in `http2.c`.** No change to libSceHttp, but two copies of the same
  protocol code to keep right.

**2. The synchronous calls (A)**

- **2A (recommended):** `SendRequest`, `ReadData`, `GetStatusCode`, `GetResponseContentLength`,
  `GetAllResponseHeaders`, `SetRequestContentLength`, `SetRequestNoContentLength`, `AbortRequest`
  on the engine, with the measured codes above; every failure without a measured code stops,
  named (as libSceHttp's do). The only option the sources allow without a stub.

**3. The asynchronous calls (C)**

- **3A (recommended): a request runs its asynchronous operation on a thread of Ariel's.**
  `SendRequestAsync` and `ReadDataAsync` check the request and the option, start the operation
  (the same engine call the synchronous one makes) and answer 0; when it ends, a 24-byte result
  `{event type 0 send / 1 read, request id, result}` is queued on the request and the user event
  is triggered on the option's equeue (AnyPS5's offline path). `WaitAsync` takes the oldest
  result, or answers `0x817B1079` when there is none (C's reading; the code's name unknown). A
  second operation on a request that has one in progress stops, named (C never does it: it waits
  between chunks). `0x817B1021` is never answered (no source says when). One thread per request
  while an operation runs, ended with it; the abort wakes it like a synchronous call.
- **3B: AnyPS5's reading.** `ReadDataAsync` answers `0x80436063`; `WaitAsync` on an empty queue
  stops. C then logs an error for every body and gets no data: it cannot get past its first
  request.

**4. Cookies (A)**

- **4A (recommended): AnyPS5's cookie store** (box create, bind, flush; send the matching cookies,
  store `Set-Cookie` by RFC 6265), the box rules from the 13.42 run, in its own step.
- **4B: the box calls only,** no cookie sent or stored; a response that sets a cookie stops,
  named. Smaller, but A's servers may need their session cookie on the next request.

**5. SSL options, SSL callback, authentication (A)**

- **5A (recommended):** the verification bits (`SslDisableOption` / `SslEnableOption`, default
  `0x3d`) are the bits libSceHttp's `https://` already classifies (`research/libSceHttp-spec.md`,
  "https://"); the callback is called after each handshake with the context, the failed bits, the
  chain and its argument; 0 goes on, anything else stops, named (the console's code for a refusal
  is not known). `SetAuthEnabled` is kept; a 401 / 407 that carries a challenge while it is on
  stops, named; without a challenge the status is the title's.

## Recommendation

1A, 2A, 3A, 4A, 5A, in four steps, one session each, each with its spec section, a test with a
control in `make -C system check` (loopback HTTP and TLS servers, as `test_http` has) and a
commit:

1. **The shared engine and the synchronous calls** (1A, 2A). Test: every `test_http` check still
   passes; a libSceHttp2 GET and POST against the loopback server, status, length kinds, headers,
   body, the abort, the measured codes (refused, receive timeout). Control: the old answer of the
   import trap, and a planted defect per measured code.
2. **SSL options, callback, authentication** (5A). Control: a callback that refuses must stop.
3. **Cookies** (4A). Control: a store that ignores the path or the expiry must fail.
4. **The asynchronous calls** (3A). Test: C's sequence (send in chunks, wait for the user event on
   a real equeue, poll `WaitAsync` with `0x817B1079` until the results come, read the body to 0).
   Control: AnyPS5's reading (3B) must fail it.

Each step then `run-a` / `run-c` headless on the board when the author says it is on.

## To decide

1. **One HTTP/1.x engine shared with libSceHttp, version 3 stops (1A)**, or a second engine (1B)?
2. **The synchronous calls with the measured codes, the rest stops (2A)?**
3. **Asynchronous operations on a thread, results queued, the user event triggered, `WaitAsync`
   answering `0x817B1079` when empty, `ReadDataAsync` working (3A, C's reading)**, or AnyPS5's
   (3B)?
4. **AnyPS5's cookie store (4A)**, or the box calls only (4B)?
5. **The verification bits, the callback and authentication as in 5A?**

## Amendment 1: calling the redirect callback (2026-11-16)

Status: **approved 2026-11-16, 1A** (the author: "Prossiga com a recomendação"). **Done
2026-11-16** in `send_run` (`system/libs/http2.c`). One stop beyond the text below: a callback
that changes the method while a body is still to be sent (a 307 or 308 of a request with a body)
stops named, since no source says what the console does with that body; with no body left, the
new method is followed.

### Facts

| Fact | Level, rank, source |
|---|---|
| Title C sets a redirect callback on every request it makes (`sceHttp2SetRedirectCallback(req, 0x13f65a0, obj)`, `eboot.bin+0x13f8f59`, before its user event is added) | 1, rank 2: C's call site, read 2026-11-16 |
| C's callback reads its arguments as `(int req, int status, const char **method, const char *location, void *arg)`: the request id against its own (`+0x220`), the location as a C string, the argument as its object; it never writes the method; it records the location in its object and answers 0; it answers -1 for another request id or after 10 redirects (`+0x13f65a0`, `+0x13f65c0`, `+0x13f68c6`) | 1, rank 2: the callback's code |
| The callback's type `int cb(int, int32_t, const char **, const char *, void *)`; 0 follows the redirect (with the method the callback leaves), any other answer does not, and the 3xx response is the request's; called before the 6-redirect cap is checked, with the method already chosen (GET for a 303, and for a POST's 301 or 302) | rank 6: SharpProspero via AnyPS5 `Transport.cpp:1137-1145` and its note ("libSceHttp2 redirects": "zero-follow / nonzero-refuse", "Refusal exposes the received status/body"); not measured |
| The location passed is the field as received (AnyPS5 passes `state->location`; "target-reference delivery" is listed as unverified) | rank 6, the same |
| Today Ariel stops when a redirect is to be followed with a callback set (`system/libs/http2.c`, `send_run`); a response with no redirect goes on | 1, the code (2026-11-16) |

### Options

- **1A (recommended): call it.** Before each redirect is followed, on the thread that runs the send
  (the title's own thread for `SendRequest`, Ariel's thread for `SendRequestAsync`, which has the
  title's TLS): `cb(req, status, &method, location as received, arg)` with the method already
  chosen. 0: the redirect is followed with the method the callback leaves (a null method, or one
  Ariel does not send, stops named, as AnyPS5 treats them); any other answer: not followed, the 3xx
  is the request's response (status, head, body). The cap of 6 is checked after the call, as in
  AnyPS5. Test: a callback that records its arguments and answers 0 (followed, the arguments
  checked, the record's order across 2 hops), one that answers -1 (the 302 is the response), one
  that changes the method to GET; C's own pattern (record and answer 0) through
  `SendRequestAsync`. Control: the callback not called must fail the argument checks; a refusal
  followed anyway must fail the 302 check.
- **1B: keep the stop.** C stops at its first redirect; nothing else changes.

### To decide

1. **Call the redirect callback as in 1A**, or keep the stop (1B)?

## Amendment 2: HTTP/2 for version 3 templates (2026-11-22)

Status: **approved 2026-11-22, 2A** (the author chose "nghttp2 (Recomendado)"; decision 2, the
shared library in the image, approved with it). **Done 2026-11-22**, without the board:
- the HTTP/2 engine in `system/libs/http_xfer.c` ("HTTP/2": nghttp2's client session over the same
  TLS and socket, one stream per connection, the windows opened as the title reads), ALPN in
  `system/libs/ssl.c` (`ariel_tls_set_alpn`, `ariel_tls_alpn`), version 3 in `system/libs/http2.c`
  (HTTP/2 over `https://`, HTTP/1.1 over `http://`; the title's cookie fields as separate fields);
- versions 1 and 2 now offer ALPN `http/1.1` over `https://`, as AnyPS5 does (`Transport.cpp:557`);
- the response's head as lines, `HTTP/2.0 <status> HTTP2 NO PHRASE` first (AnyPS5's reading of the
  firmware 11.00 module);
- named stops, no code guessed: no `h2` selected, a stream reset or closed early, a GOAWAY with an
  error or without the request's stream, trailers, a connection closed before the response's end,
  a response with no final head, a failure nghttp2 reports, a version 3 redirect to `http://`;
- `research/libSceHttp2-spec/http2.md` "HTTP/2" and `research/libSceHttp2-spec/https.md` "https://" (ALPN), `research/libSceSsl-spec.md`;
  `system/test_http2.c` 420 checks (106 more: a loopback HTTP/2 server made with nghttp2's server
  side over TLS), 18 planted defects caught, the three controls of 2A among them;
- the build: `libnghttp2-devel` as the last layer of `docker/Dockerfile`, `system/Makefile`
  (`H2LIBS`), the image's defconfig, the package `ariel-run` and `os/image/check-image.py`; the
  packages `nghttp2` (1.64.0) and `ariel-run` built in the image's builder.

Not done: a run on the board (title D's request against its real server; the system on the board's
drive has no `libnghttp2.so.14` until it is updated); the image's full `build`, `selftest` and
`test`; connection reuse and multiplexing (one connection per request, as before);
`sceHttp2GetAllTrailingHeaders` (trailers stop). One choice beyond the text below: no
`content-length` on a request without a body whose method expects none, the rule the HTTP/1.x
engine already has (AnyPS5 sends `content-length: 0`; the console is not known).

Option 1A of the proposal left version 3 as a named stop "until a title uses it". Title D does.

### Facts

| Fact | Level and source |
|---|---|
| Title D makes a version 3 template with proxy flag 1 (`sceHttp2CreateTemplate(ctx, ua, 3, 1)`), a `GET` request to an `https://` URL of its publisher's configuration service, and `sceHttp2SendRequestAsync(req, NULL, 0, NULL, NULL)`; Ariel stops there by name | 1: the board, 2026-11-22, `ariel-run` of the 2026-11-22 commit, headless (`system/libs/http2.c`, `send_prepare`) |
| A version 3 request over `https://` offers ALPN `h2` and must get it; over `http://` it is sent as HTTP/1.1 with no upgrade. A server that offers no `h2` is an error (thrown; the console's code is not known) | 3, rank 6: AnyPS5 `6c1efc7` `libSceHttp2/Transport.cpp:359, 557, 568-569`, its note `docs/dev/debt/libSceHttp2.md` ("libSceHttp2 transport", "version 3 over HTTP") |
| AnyPS5's HTTP/2 engine is the nghttp2 library (`Transport.cpp:19`, the session callbacks at `:810-919`): one request per connection, no multiplexing, response trailers and a non-zero GOAWAY thrown | the same |
| Of the failure codes measured on a PS5 (the proposal's facts), three were seen on plain HTTP, HTTP/1.1 over TLS and HTTP/2: abort `0x817B1080`, overall time `0x817B1068`, receive time `0x817B1222`; the others are given there with their own scope | rank 4, as cited there |
| Ariel's TLS is OpenSSL behind `ariel_tls_*` (`system/libs/ssl.c`); it sets the host name and no ALPN today. Ariel's engine `http_xfer.c` is HTTP/1.x only | 1, the code |
| nghttp2 is MIT. Buildroot 2025.02.19 packages 1.64.0 (`package/nghttp2`, `--enable-lib-only`, no dependency but pkgconf); the `ariel-dev` image (Fedora 44) has the runtime 1.68.0 and not the headers. The image on the board's drive has no nghttp2, so an `ariel-run` run from `/tmp` needs it linked statically or the system updated | 1: the two container images, 2026-11-22 |

### Options

- **2A (recommended): nghttp2 as the HTTP/2 engine, in `http_xfer.c` beside the HTTP/1.x one.**
  The same library AnyPS5 uses, so the behaviour read there is the behaviour run here; MIT; one
  more library in the image (about 180 KiB) and in `ariel-dev`. ALPN `h2` offered for version 3
  over `https://` (a new `ariel_tls` setter), required in the answer; version 3 over `http://`
  goes as HTTP/1.1; one request per connection as today. The response reaches the title through
  the same state as HTTP/1.x (status, the raw header block rebuilt as lines, the body by
  `ReadData`), the cookies and the redirect callback unchanged. No `h2` from the server, a stream
  reset, GOAWAY with an error, trailers: named stops (no source for the console's codes), except
  the failures already measured, which keep their codes. Test: a loopback HTTP/2 server made with
  the same library's server side over TLS in `test_http2`; controls: a server that answers ALPN
  `http/1.1` must stop, a body cut by a reset must not read as complete, version 2 must still
  speak HTTP/1.1 on the wire.
- **2B: Ariel's own HTTP/2 client framing (RFC 9113) and HPACK (RFC 7541).** No new library; about
  a thousand lines of protocol code of Ariel's own to keep right (frames, flow control, HPACK with
  its Huffman table), tested against RFC 7541 Appendix C and its own loopback server.
- **2C: keep the stop.** Title D does not get past its configuration request.

### To decide

1. **nghttp2 (2A)**, own framing (2B), or keep the stop (2C)?
2. With 2A: nghttp2 **in the image as a shared library** (the system on the drive must then be
   updated before the next board run), which is the recommended form; a static link only for the
   `ariel-run` tried from `/tmp` is not proposed for the image.
