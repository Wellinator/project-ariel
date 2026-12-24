# libSceHttp2: WebSocket requests (title E, 2026-11-24)

Part of the libSceHttp2 specification: [index](../libSceHttp2-spec.md).

Title E's `eboot.bin` imports four WebSocket calls: `sceHttp2WebSocketCreateRequest`
(`-0wUiGX74GQ`), `sceHttp2WebSocketCloseAsync` (`BlZ8niq3nHU`),
`sceHttp2WebSocketSendTextMessageAsync` (`WYszaHaIkWs`) and
`sceHttp2WebSocketSendDataMessageAsync` (`ksn0O9Iilb0`). Ariel supplies them in
`system/libs/http2.c` ("WebSocket requests"). It has no WebSocket handshake or framing, so a
WebSocket request never connects.

## Sources

- **AnyPS5 `5e58891`** (evidence level 3), `core/libs/prx/libSceHttp2/`: `Export.cpp:22-31` for the
  error codes, `:111-124` for the request and scheme tests, `:494-535` for the four calls;
  `include/Http2.hpp:22-28`, `:73-76` for the callback types and prototypes. Its test:
  `core/libs/tests/GuestHttp2.cpp:28-130`.
- **AnyPS5's note**, `docs/dev/debt/libSceHttp2.md:55`, holds two kinds of statement:
  - *Measured* in a title (PPSA01317) on a PS5 with firmware 13.40. Before the
    handshake, both sends and the close are refused with `0x817B1065`. Null text or null data is
    refused with `0x817B11FE` whether or not the id is valid, an unconnected WebSocket request
    included. When the handshake fails the request is complete, and the title's error callback
    runs on a thread of the library's with that request's id; the error is `0x8041013D` if the
    server refused the connection and `0x804101E6` if the host name could not be resolved.
  - *Read* in the 13.40 `libSceHttp2.sprx`, with no console run behind it: a bad template wins
    over a bad URL; the case of the scheme's letters does not matter; on an unconnected request
    a send answers NOT_CONNECTED whatever its flags, data size and async option hold.
- **AnyPS5 `6c1efc7`**, the same file, :432-473 (see "The two AnyPS5 revisions").

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): rank 4 for what the note measured
(NOT_CONNECTED before the handshake, a null text or data before the id). Rank 6, AnyPS5 alone, for
the rest: the order read from the module and the parser's codes, which come from AnyPS5's test of
its own `sceHttpUriParse`. Nothing here was measured on a PS5 by this project.

## The two AnyPS5 revisions

`6c1efc7` (`Export.cpp:21-27`, `:75-89`, `:432-473`) gives the same answers and error values as
`5e58891`. Ariel cites `5e58891` because the note's measurement (:55) and the test
(`GuestHttp2.cpp`) are in that revision, and they are what checks the code.

## sceHttp2WebSocketCreateRequest

`int f(int templateId, const char *url, textCb, dataCb, closeCb, errorCb, void *receiveBuffer,
size_t receiveBufferSize, void *userData, const void *option)`. The callback types are in
`Http2.hpp:22-28`: text `(int req, const char *text, uint32_t flags, void *user)`, data `(int
req, const void *data, size_t size, uint32_t flags, void *user)`, close `(int req, const uint16_t
*status, const char *reason, uint32_t flags, void *user)`, error `(int req, int32_t error, void
*user)`.

What a title sees (`Export.cpp:495-513`). When several arguments are bad, the first row that
applies gives the answer:

| Condition | Answer | Receive buffer |
|---|---|---|
| a callback missing, no receive buffer or one of 0 bytes, an option given | `0x817B11FE` | untouched |
| `templateId` is not a template (before the URL: read in the module, the note) | `0x817B1100` | all zero |
| the URL cannot be parsed | the parser's own code | all zero |
| its scheme is neither `ws` nor `wss`, in any letter case | `0x817B1061` | all zero |
| none of these | the id of a new request | all zero |

The new request belongs to the template and is a `GET` with the template's version, SSL context and
settings as they are at that moment. Ids of all kinds come from one sequence: a request made right
after another one has the next number, WebSocket or not.

AnyPS5's URL codes are those of its libSceHttp parser, which Ariel does not have. Ariel reads
the scheme itself: RFC 3986 3.1, `ALPHA *( ALPHA / DIGIT / "+" / "-" / "." )` followed by `:`.
Only the scheme is read, and the rest of the URL is kept as given. AnyPS5's test accepts
`ws:/bad`, `wss://example.com:9/probe` and `WS://EXAMPLE.COM/` (`GuestHttp2.cpp:87`). A null URL
answers `0x80433060`, libSceHttp's invalid-URL code from AnyPS5's parser (`GuestHttp2.cpp:18`,
:84), and an empty URL answers `0x817B1061` (:86). A non-empty URL with no scheme stops the run,
because what `sceHttpUriParse` answers for it is not known here.

The callbacks, the receive buffer and the user data are not kept. Nothing in Ariel would call or
fill them.

## The sends and the close

- `sceHttp2WebSocketCloseAsync(int req, const uint16_t *status, const char *reason, uint8_t
  flags, const Http2AsyncOption *asyncOption, const void *option)` (`Export.cpp:515-520`)
- `sceHttp2WebSocketSendTextMessageAsync(int req, const char *text, uint8_t flags, const
  Http2AsyncOption *asyncOption, const void *option)` (`:522-527`)
- `sceHttp2WebSocketSendDataMessageAsync(int req, const void *data, size_t size, uint8_t flags,
  const Http2AsyncOption *asyncOption, const void *option)` (`:529-535`)

| Answer | When |
|---|---|
| `0x817B11FE` | `option` is given; the text or the data is null; a close has a reason and no status. This holds for an unknown id too (measured for the null text or data, the note) |
| `0x817B1100` | the arguments are good and `req` is not a live WebSocket request: 0, an unknown id, a context, a template, a plain request, a WebSocket request already deleted (`:111-115`) |
| `0x817B1065` (NOT_CONNECTED) | any other call: Ariel's request is always in the state a PS5's is in before its handshake (measured, the note :55) |

Flags, data size and the async option change none of these answers.

## The other calls on a WebSocket request

A WebSocket request is a request of its template (`Export.cpp:502`), so these work as they do for
a request:

- the setters (timeouts, retry, redirect and SSL callbacks, SSL options, authentication, content
  length, cookie box) and `sceHttp2AddRequestHeader`. They change its copy of the settings, which
  nothing sends;
- `sceHttp2DeleteRequest`: after it, every call answers `0x817B1100`;
- `sceHttp2DeleteTemplate` and `sceHttp2Term`, which delete it with what they own.

### Named stops

A PS5 opens a WebSocket by sending its request as an upgrade handshake. That handshake has its own
failure codes and calls the error callback (the note :55). Ariel has no handshake, and no source
gives what the HTTP calls answer on a WebSocket request. So each of these calls stops the run,
naming the call and the request (`ws_stop`, the message `... is a WebSocket request ...`), instead
of sending a plain HTTP GET or answering as if an exchange had happened:

| Call | Why it stops |
|---|---|
| `sceHttp2SendRequest`, `sceHttp2SendRequestAsync` | Ariel's network is real: it would send an HTTP GET where the PS5 sends an upgrade. AnyPS5's synchronous send does send plain HTTP for a WebSocket request (`Export.cpp:284-292`); Ariel stops instead, the stricter choice, since that is not what the console does (note :55) |
| `sceHttp2ReadData`, `sceHttp2ReadDataAsync`, `sceHttp2GetStatusCode`, `sceHttp2GetResponseContentLength`, `sceHttp2GetAllResponseHeaders` | they read an exchange that never happened. Before this step they already stopped as "before it was sent"; now the stop names the WebSocket request |
| `sceHttp2AbortRequest` | there is no exchange to abort; AnyPS5 throws here too (`Export.cpp:166-174`, `:418`) |
| `sceHttp2WaitAsync` | nothing is ever queued on a WebSocket request, and the console's answer is not known |

A schemeless URL given to `sceHttp2WebSocketCreateRequest` also stops (see above).

## Deviations

- No handshake, no frames, no ping. The sends and the close always answer NOT_CONNECTED, which a
  PS5 answers only before its handshake. A title that waits for the handshake, through its error
  callback or a completion, will not get one. When title E reaches that point, it will be visible
  as a send answering `0x817B1065`, or as one of the named stops.
- The scheme is read by Ariel, not by `sceHttpUriParse`. The URLs AnyPS5's test covers give the
  same answers. Other malformed URLs may differ: a URL with a valid `ws` or `wss` scheme is accepted
  whatever follows, and a URL without a scheme stops.
- A WebSocket request has no transfer (`x` is NULL). Every call that would use one stops first.

## Not measured

- Nothing here was measured by this project. A third party measured, on 13.40, only what "Sources"
  lists as measured.
- What "Sources" lists as read in the module was not run on a console.
- The codes for a null or empty URL come from AnyPS5's parser, not the console's.
- The answers of the setters, `AbortRequest` and `WaitAsync` on a WebSocket request on the PS5.
- `sceHttp2WebSocketSetPingInterval` and `sceHttp2WebSocketSetPingTimeout` (Export.cpp:537-545)
  are not among the four calls of this step and are not bound.

## Tests

`system/test_http2.c`, `ws_checks` (101 checks). The case list and the planted defects are in
[tests-and-board](tests-and-board.md), "WebSocket requests".
