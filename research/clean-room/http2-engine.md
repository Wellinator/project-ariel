# libSceHttp2's HTTP/2 engine: the behaviour a title sees (clean-room specification, part 2)

Part of the clean-room specification [`http.md`](http.md) (status, rules for the implementer, the
cut, ranks: its sections 0 to 2 apply here unchanged). This part covers what the cut removes from
`system/libs/http_xfer.c` and `http_xfer.h`: the engine that speaks HTTP/2 for a version 3 request
over `https://` (`sdk/PROPOSAL-http2.md` amendment 2, approved 2026-11-22: 2A, nghttp2). Read
nghttp2's own documentation (nghttp2.org: the API reference and the tutorials), not another
project's use of it.

## 1. When the engine runs

- A libSceHttp2 request whose template has version 3 and whose URL (at that hop) is `https://`.
  Version 3 to `http://` is HTTP/1.1 from creation on (the remaining `send_prepare`; AnyPS5's note,
  inferred, rank 6); versions 1 and 2 always speak HTTP/1.x. libSceHttp never uses it.
- `http_exchange` (stays) has already checked the case (HTTPS, a new connection, ALPN on: else it
  stops), resolved the host, connected, made the TLS handshake with ALPN offering `h2`, and checked
  that the server selected `h2` (else it stopped: a server with no ALPN, or one that answers
  `http/1.1`; one that refuses with a fatal alert answers libSceSsl's `0x8095F010`). The engine
  starts with a connected, handshaken `x->tls` on `x->fd`.
- One request, one stream, one connection: the connection is not kept after the request, and each
  redirect hop is a new connection (`http.md` 3.2). No multiplexing, no reuse (deviation: a console
  may keep connections; AnyPS5's note lists reuse as not done).
- The library is nghttp2 (MIT), linked as `libnghttp2.so.14` (`system/Makefile` `H2LIBS`): 1.68.0
  in the `ariel-dev` container, 1.64.0 in the system image (Buildroot 2025.02.19). Use only API that
  1.64.0 has. Every byte still goes through libSceSsl's TLS (`ariel_tls_read`, `send_all`) and
  libSceNet's socket, with the remaining file's waits.

## 2. The request on the wire

RFC 9113 throughout; the selection and order of fields is AnyPS5's (rank 6) except where marked.

- **Pseudo-header fields** first, in this order (RFC 9113 8.3.1): `:method` (the method's name, one
  of the six the library sends), `:scheme` `https`, `:authority`, `:path` (the URL's path and
  query, as `http_url_parse` gives them; `test_http2`: `/plain?q=1`).
- **`:authority`**: the value of the title's `host` header when it set one (the last one), which is
  then not sent as a field (RFC 9113 8.3.1; AnyPS5's note "Host request header"); otherwise the
  URL's host, with `:` and the port when the port is not 443 (D10).
- **`user-agent`** with the template's user agent, right after the pseudo-header fields, unless it
  is empty or the title set its own `user-agent` (which then goes in its own place).
- **The title's fields** (`http.md` 3.2 gives the list, the box's `cookie` field last), names in
  lower case as stored, values as given; `host` left out.
- **`content-length`** after them, with the body's size, when the body is not empty or the method
  is POST or PUT (the same rule as the HTTP/1.x engine's `Content-Length`); none after
  `sceHttp2SetRequestNoContentLength` (`no_length`), the body then simply ends with the stream.
- No connection-specific field (RFC 9113 8.2.2): the engine adds none, and
  `sceHttp2AddRequestHeader` refuses or stops on them.
- **The body** (`post`, `size`): sent in DATA frames within the flow-control windows the server
  gives (RFC 9113 5.2, 6.9), the last one with END_STREAM; a request without a body ends its stream
  with its header block. Every byte in order (`test_http2`: a 200000-byte POST arrives whole). The
  body buffer is the title's only for the duration of the send call (D8).
- **Server push** is refused: the client's SETTINGS say `SETTINGS_ENABLE_PUSH` 0 (RFC 9113 6.5.2,
  8.4); the library has no call that could receive a pushed response.
- The connection preface, SETTINGS, their acknowledgements, PING answers, WINDOW_UPDATE and HPACK
  are the library's business (nghttp2's defaults; the console's SETTINGS and table sizes are not
  known, a stated deviation).

## 3. The response as the title sees it

After a successful exchange the request is in the same state an HTTP/1.x response leaves, so the
remaining calls work unchanged:

- **Status** (`x->status`, `sceHttp2GetStatusCode`): the `:status` of the final header block (200
  and above). Informational blocks (1xx) before it are dropped: their fields are not in the head
  (`test_http2`: a 103 block then the 200: status 200, the final block only). A `:status` that is
  not three digits stops, named (Ariel's check).
- **Head** (`x->head`, `x->head_len`; `sceHttp2GetAllResponseHeaders`): HTTP/2 has no head bytes,
  so the final block is written as lines, each ended by CRLF: first `HTTP/2.0 <status> HTTP2 NO
  PHRASE`, then one `<name>: <value>` line per field of the block in the order received (names in
  lower case as HTTP/2 carries them; `:status` is not a line), then an empty line; the length counts
  no NUL. Source: AnyPS5's note, "sceHttp2GetAllResponseHeaders": read in the function's code
  (`0x15e0`, its helper at `0x5210`) in the `libSceHttp2.prx` of firmware 11.00; the phrase is a
  literal of the console's module; rank 4, a disassembly AnyPS5 reports. Example (`test_http2`):
  a 200 with `content-length: 5` and `x-test: a` gives exactly
  `HTTP/2.0 200 HTTP2 NO PHRASE\r\ncontent-length: 5\r\nx-test: a\r\n\r\n`; a 204 with no field
  gives `HTTP/2.0 204 HTTP2 NO PHRASE\r\n\r\n`. Names and values of more than `HTTP_BUF` (65536)
  bytes in all stop, named (Ariel's limit, as the HTTP/1.x head). Because the head is lines, the
  remaining code reads it as it reads an HTTP/1.x head: `Location` for redirects, `Set-Cookie` for
  the box (after the first line), `content-length` for `sceHttp2GetResponseContentLength` (kind 0
  with the length, else kind 1 and 0; never kind 2, HTTP/2 has no chunked coding).
- **Body** (`sceHttp2ReadData`, `ReadDataAsync`, through `http_read_body`): the DATA bytes of the
  request's stream as they come, as many as have come up to the size asked; a read with none waiting
  waits for some or for the stream's end; 0 after END_STREAM once all is read (`test_http2`: `/nolen`
  read to the stream's end, 9 bytes; a 204 reads 0 at once). A body of 200000 bytes, more than the
  initial window of 65535, is read whole and in order: the client opens the windows again as the
  title reads (RFC 9113 6.9). How much the engine holds unread is bounded (D9). When the response
  has already ended with nothing left to read, the request is complete at once (`eof`), so the send
  closes its connection.
- A GOAWAY with no error that still covers the request's stream does not disturb it (the server is
  closing after it; `test_http2` control `/goaway0`).

## 4. Times and failure answers

The remaining waits (`wait_fd` with a phase) give the codes; the engine uses the phases:

- Until the request body is all sent, each wait (for the socket to take bytes, or for the server's
  frames, a WINDOW_UPDATE the body waits for included) is in the send phase, bounded by the send
  time; after it, in the receive phase, bounded by the receive time (AnyPS5, rank 6). Every wait
  also ends at the request's overall time.
- A PS5 gave the same codes on three transports, plain HTTP, HTTP/1.1 over TLS and HTTP/2
  (measured; rank 4, the proposal's facts): the receive time `0x817B1222` (while the head is awaited
  and while the body is read), the overall time `0x817B1068`, an abort `0x817B1080`. A send-phase
  timeout over TLS has no measured code and stops (the code table's `timeout_tls_send` is 0).
  `test_http2`: no answer in 0.2 s gives `0x817B1222` after 0.15 to 2 s; a body that stops after 3
  of 10 bytes reads 3, then `0x817B1222` (not the end).
- **Abort** (`sceHttp2AbortRequest` sets `x->aborted` and writes the wake pipe): a send or read
  waiting in the engine answers `x->codes->aborted` at once, also when bytes are ready to read
  (`test_http2`: "abort a sending request", under 2 s).
- A TLS failure while reading or writing answers as the remaining `tls_error` maps it.

## 5. Stops (what only HTTP/2 can do wrong; the console's answers are not known)

Each stops the run with a message naming the request and the failure; AnyPS5 throws for each (rank
6, "console error mapping is unknown"). The message names `sceHttp2SendRequest` while the head is
awaited and `sceHttp2ReadData` after (wording **implementer's choice**).

- The stream is reset (RST_STREAM from the server, or the library's own reset of a malformed
  response, RFC 9113 8.1.1, e.g. a body that does not match its `content-length`), or closes before
  the response's END_STREAM: a body cut that way never reads as complete (`test_http2` `/rst`).
- The connection ends (TLS reads 0) before the response does, in the head or in the body
  (`/cut`, `/hangclose`; `0x817B1064` was measured only for an HTTP/1.x peer).
- A GOAWAY with an error code, or one whose last stream id is below the request's stream
  (`/goaway`, `/goawayx`).
- Response trailers: a header block after the final one (`/trailers`;
  `sceHttp2GetAllTrailingHeaders` is not supplied, no title imports it).
- END_STREAM before a final header block.
- An error the library reports for the frames received or to be sent (its error code's text in the
  message); out of memory in the library is the usual memory stop.
- The checks of section 3 (`:status`, the head size).
- A redirect to `http://` (`http.md` 3.2) and a 401 / 407 challenge (`/auth`, with its control
  `/auth` with authentication off) are the send's, not the engine's.

## 6. Internal contract with the HTTP/1.x engine

All in `system/libs/http_xfer.c` / `http_xfer.h`, which stay; the cut left a marker at each place.

- **`struct http_xfer`**: the engine's own per-request state goes at the end (the marker); its
  shape is the implementer's. `struct nghttp2_session` is forward-declared in the header and
  `<nghttp2/nghttp2.h>` included in the C file; both may stay or go.
- **`http_exchange`**: at the marker after the connection set-up, a version 3 request (`s->version
  == 3`) is handed to the engine; the URL's `target` is freed and the engine's answer returned (0 or
  an error code). It gets `x`, `s`, the parsed URL (`struct http_url`: `host`, `port`, `target`),
  the method number (`k_method` names: GET 0, POST 1, HEAD 2, OPTIONS 3, PUT 4, DELETE 5), `post`,
  `size`. `x->persist` is already 0; `x->buf` holds `HTTP_BUF` bytes (allocated by the caller) and
  may be used for the body, with `lo` / `hi`.
- On a 0 answer the engine leaves: `x->status`; `x->head` (`malloc`'d, the previous one freed, freed
  by `http_xfer_free`) and `x->head_len`; `x->body` set so that `http_read_body` knows the body is
  HTTP/2 (`BODY_H2` exists in the header's enum); `x->eof` true when the response is already
  complete with nothing unread; `x->minor` and `x->left` with no meaning (0).
- **`http_read_body`**: at the marker at its start, an HTTP/2 body not yet at its end is read by the
  engine, with the HTTP/1.x reader's convention: more than 0 the count, 0 the end, or an error
  code (negative as `int`), returned as is.
- **`http_xfer_close`**: at the marker, the engine's connection state is released (the TLS and
  socket are closed by the remaining lines after it). It is called on failure, on a complete
  response, before each redirect hop and by `http_xfer_free`; it may be called twice.
- **`http_xfer_free`**: at the marker, the engine's per-request buffers are freed.
- Available in the remaining file: `wait_fd(x, fd, events, us, phase)` with `W_SEND` / `W_RECV`;
  `send_all(x, send_us, data, n)`; `ariel_tls_read`, `ARIEL_TLS_WANT_READ` / `WANT_WRITE`
  (`tls.h`); `tls_error(x, r)`; `answer`, `stop_fmt`, `out_of_memory(x->codes)`; `x->codes`
  (`send_fn`, `read_fn`, `prefix`, `aborted`); `x->recv_us` (set by the caller); `s->send_us`.
- A log line per HTTP/2 request naming its method, URL and that it is HTTP/2 (wording
  **implementer's choice**; `http_exchange` logs HTTP/1.x requests the same way).

## 7. Tests

`system/test_http2.c` `h2_checks` (a loopback HTTP/2 server made with nghttp2's server side, the
test's own code) stands whole: the wire form (pseudo-header fields, user agent, the title's field,
in order, nothing else; the title's `host` as `:authority`; `content-length` after the title's
fields; none with no length), the head lines, status, length kinds, the body by length, to the
stream's end, past the window, a POST of 200000 bytes, title D's asynchronous calls, a redirect
followed over HTTP/2 with the callback, cookies over HTTP/2, version 3 over `http://`, versions 1
and 2 to an HTTP/2 server, the measured failures, the abort, and every stop of section 5 through
`h2_stop` with the controls `H_PLAIN`, `H_GOAWAY0`, `H_NOAUTH` (cases that must not stop). It pins
AnyPS5-only behaviour (rank 6) in: the `:authority` form, `content-length` on an empty POST or PUT,
the send / receive phase rule, the GOAWAY rule. A mutant to add in step 2 (the README's "Lessons"):
the engine without the 1xx drop (the 103 case must fail) and one that never reopens the window (the
200000-byte read must fail in its 2 s).

## 8. To decide (the engine's; recommendations first)

D7. **Closing.** AnyPS5 closes the connection without GOAWAY. *Recommendation:* send GOAWAY with
NO_ERROR before the TLS close when the session is in a state to send it (RFC 9113 6.8: "SHOULD");
only the server sees it, no test depends on it.

D8. **A body not all sent when the final head comes** (a server that answers early, RFC 9113 8.1).
The title's body buffer is only borrowed for the send call, and the call returns with the head.
*Recommendation:* no body byte is sent after the send call returns; whether the stream is then
reset (RST_STREAM CANCEL) is the implementer's choice.

D9. **How much unread body the engine holds.** *Recommendation:* bounded by the protocol's initial
window, 65535 bytes (RFC 9113 6.9.2), the windows reopened as the title reads; more than that from a
peer is a protocol error (a stop).

D10. **The `:authority` with the port.** RFC 3986 6.2.3 lets the default port be left out; AnyPS5
sends the authority as the URL writes it. *Recommendation:* keep Ariel's form (the port only when it
is not 443; the test pins it).

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** D7-D10 as recommended (GOAWAY before closing; no body bytes after the send call returns; at most 65535 unread body bytes; the port in :authority only when it is not 443). The engine gets its first mutants.
