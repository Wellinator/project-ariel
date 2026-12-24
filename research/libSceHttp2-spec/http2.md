# libSceHttp2: HTTP/2 for version 3 templates (amendment 2)

Part of the libSceHttp2 specification: [index](../libSceHttp2-spec.md).

## HTTP/2 (amendment 2, 2026-11-22)

Proposed and approved in `sdk/PROPOSAL-http2.md`, amendment 2 (2A). Title D makes a version 3
template with proxy flag 1 (`sceHttp2CreateTemplate(ctx, ua, 3, 1)`), a `GET` request to an
`https://` URL and `sceHttp2SendRequestAsync(req, NULL, 0, NULL, NULL)` (the board, 2026-11-22).
Rank 6 for everything here but the head's form: AnyPS5 `6c1efc7`
`core/libs/prx/libSceHttp2/Transport.cpp` and its note `docs/dev/debt/libSceHttp2.md` ("libSceHttp2
transport", "version 3 over HTTP", "Host request header", "cookie transport"), which says of the
whole transport "native behavior remains unverified". Nothing here was measured on a PS5 by this
project.

**The engine** is nghttp2 (MIT), the library AnyPS5's libSceHttp2 uses (`Transport.cpp:19`), in
`system/libs/http_xfer.c` beside the HTTP/1.x engine, used the same way (`Transport.cpp:929-993`): a
client session fed from memory, so every byte still goes through libSceSsl's TLS and libSceNet's
socket; one request, one stream (id 1), one connection, closed with the request (no GOAWAY sent, as
AnyPS5); server push off (`SETTINGS_ENABLE_PUSH` 0); the receive window left at the protocol's
65535 bytes and opened only as the title reads (no automatic `WINDOW_UPDATE`), so at most 65535
body bytes wait in Ariel's buffer; the send side's flow control is the library's. The frames, HPACK
and the checks of RFC 9113 8.1.1 on the response are nghttp2's: 1.68.0 in the `ariel-dev` container
(Fedora 44's `libnghttp2`), 1.64.0 in the system image (Buildroot 2025.02.19), both
`libnghttp2.so.14`. The version on a Bazzite board is whatever its Fedora 44 base carries (not
checked on the board yet).

**The request** (`Transport.cpp:945-955`): the pseudo-header fields `:method`, `:scheme` (always
`https`), `:authority`, `:path`, in that order; `user-agent` with the template's user agent, unless
it is empty or the title set its own field; then the title's fields in the order it set them,
names in lower case as stored. A `host` field of the title is the `:authority` (the last one set)
and is not sent as a field (the note, "Host request header": RFC 9113 8.3.1, the console not
measured); otherwise the `:authority` is the URL's host, with its port when it is not 443 (AnyPS5
sends the URL's authority as written, so `host:443` when the URL says so: a difference in form
only). No field of an HTTP/1.x connection is sent: Ariel adds no `Connection`, and
`sceHttp2AddRequestHeader` already refuses `connection` and stops on the other control fields
("Settings"). The title's `cookie` fields go as it set them, in their places, and the cookie box's
matching cookies are one more `cookie` field after the title's fields (`Transport.cpp:951-954`;
over HTTP/1.x they are joined into one). The length as over HTTP/1.x: `content-length` for a body,
and for a `POST` or `PUT` without one (AnyPS5 sends `content-length` on every request with a
length, `Transport.cpp:955`; the console is not known, the same choice as "The transport" above);
after `sceHttp2SetRequestNoContentLength` no length field, the body ends with `END_STREAM`. A
request without a body ends its stream with the header block. Once the final response head is in,
the rest of a body not yet sent is not sent (`Transport.cpp:918-927`).

**The response** reaches the title through the same calls and state as HTTP/1.x:

- Status: the `:status` of the final header block; informational blocks (1xx) before it are
  dropped.
- `sceHttp2GetAllResponseHeaders`: HTTP/2 has no head bytes, so the block is rebuilt as lines:
  `HTTP/2.0 <status> HTTP2 NO PHRASE`, then one `<name>: <value>` line per field in the order
  received (names in lower case, as HTTP/2 carries them; `:status` is not a line), then an empty
  line, each ended by CRLF, no NUL counted. A 200 with `content-length: 5` and `x-test: a` is
  `HTTP/2.0 200 HTTP2 NO PHRASE\r\ncontent-length: 5\r\nx-test: a\r\n\r\n`. Source: AnyPS5
  `Transport.cpp:877-884`. Its note ("sceHttp2GetAllResponseHeaders") found the format in the
  firmware 11.00 `libSceHttp2.prx`, at `0x15e0` and `0x5210`; the odd reason phrase is Sony's own
  text. Rank 4: a disassembly AnyPS5 reports, not read by this project. A block past 65536 bytes of
  names and values stops (Ariel's limit, as the HTTP/1.x head; AnyPS5 `Transport.cpp:838`).
- `sceHttp2GetResponseContentLength`: kind 0 with the length of a `content-length` field, else kind
  1 and 0; never kind 2 (HTTP/2 has no chunked coding; `Transport.cpp:1159-1160`).
- `sceHttp2ReadData` / `ReadDataAsync`: the body bytes that have come, up to the size asked; 0
  after the stream's end (`END_STREAM`). nghttp2 resets a stream whose body does not match its
  `content-length` (RFC 9113 8.1.1), which stops (below): a short body is never read as ended, as
  it is over `http://`.
- Cookies (`Set-Cookie` fields of the final block stored for the URL), redirects (a new connection
  and a new ALPN handshake per hop, the redirect callback as before), authentication challenges,
  the SSL options and callback, the asynchronous calls: unchanged, they read the same state.
- A version 3 request redirected to an `http://` URL stops, named (AnyPS5 throws,
  `Transport.cpp:1070`).

**Failures.** A wait keeps its phase, so the measured answers stay (the proposal's facts: taken
on plain HTTP, on HTTP/1.1 over TLS and on HTTP/2): a failed lookup or connect, the seven handshake
codes, the receive time `0x817B1222` (while the response is awaited or read), the overall time
`0x817B1068`, an abort `0x817B1080`, and what follows a failed send or read. Until the request body
is all sent the send time bounds every wait (`Transport.cpp:1038-1050`); over TLS it has no measured
code and stops, as before. What only HTTP/2 can do wrong has no source for the console's answer;
AnyPS5 throws for each ("console error mapping is unknown"), and Ariel stops the run naming it:

| Failure | AnyPS5 |
|---|---|
| The server selects no protocol, or another one, for a version 3 request (a server without ALPN, HTTP/1.1 only) | `Transport.cpp:568-570`; the note: "negotiation fallback" throws |
| The server answers a protocol that was not offered (`http/1.1` to an offer of `h2`): OpenSSL fails the handshake (RFC 7301 3.2), which stops as a handshake failure with no measured code | the same |
| The server refuses the offer with a fatal alert (`no_application_protocol`) | not a stop: libSceSsl's `0x8095F010`, the measured answer for a server's alert in the handshake (`Transport.cpp:566`) |
| The stream is reset (`RST_STREAM` with an error from the server, or nghttp2's own reset of a malformed response) or closes before the response's end: a body cut by a reset never reads as complete | `Transport.cpp:909-916` |
| GOAWAY with an error code, or one whose last stream leaves the request out | `Transport.cpp:868-870` |
| Response trailers (a header block after the final one) | AnyPS5 keeps them for `sceHttp2GetAllTrailingHeaders` (`Transport.cpp:817-821`, `:872-876`; their console form is not measured), which Ariel does not supply (no title imports it) |
| The response ends without a final header block | `Transport.cpp:888` |
| The connection ends before the response does (in the head or in the body; `0x817B1064` was measured for an HTTP/1.x peer) | `Transport.cpp:986` |
| nghttp2 answers an error for the frames received or to be sent | `Transport.cpp:271-274` |
| A `:status` that is not three digits; more body than the window | Ariel's own checks, not reached with a peer nghttp2 accepts |

A GOAWAY with no error that keeps the request's stream goes on (the server is closing after it).

Deviations: the `:authority` form and the `content-length` rule above; the engine's memory is the
host's, not the context's pool; the HPACK table and SETTINGS are nghttp2's defaults (the console's
are not known); one connection per request (a console may keep and multiplex connections; AnyPS5's
note lists connection reuse and multiplexing as not done).
