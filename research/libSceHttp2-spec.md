# libSceHttp2 specification (Part III step 5, 2026-11-07; templates and requests 2026-11-11; synchronous sending and reading, https://, cookies 2026-11-15; asynchronous calls 2026-11-16; HTTP/2 for version 3 templates 2026-11-22)

Scope: the libSceHttp2 functions titles A, C and D call, as Ariel supplies them
(`system/libs/http2.c`). Title A's `PSN.prx` imports `sceHttp2Init` (`PSN.prx+0x2ed37`); title C's
`eboot.bin` creates a context and then a template (`eboot.bin+0x13fbd60`).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 4 for Init
(measured, as marked there); rank 6, AnyPS5 alone, for the defaults.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7` and `5e58891`
(`core/libs/prx/libSceHttp2/Export.cpp`, `Transport.cpp`, `Transport.hpp`, `include/Http2.hpp`,
its note `docs/dev/debt/libSceHttp2.md` with PS5 measurements and a run of the 13.42 module in an
emulator). Kyty `4733b7e` has none of these functions. Nothing here was measured on a PS5 by this
project.

The network is real and only PSN is refused (`docs/DECISIONS.md`, 2026-11-10). The synchronous
calls send and read requests over the HTTP/1.x engine libSceHttp shares (`system/libs/http_xfer.c`;
`sdk/PROPOSAL-http2.md` step 1, below "Sending and reading"), and `https://` with the SSL options,
callback and authentication setting (step 2, below "https://"), and cookie boxes (step 3, below
"Cookies"), and the asynchronous calls (step 4, below "Asynchronous calls"). A version 3 template's
requests over `https://` go as HTTP/2 through the nghttp2 library in the same file (amendment 2 of
the proposal, below "HTTP/2").

## Parts

- [basics](libSceHttp2-spec/basics.md): The context, the shared id counter, template and request creation, the settings and headers, and `sceHttp2GetMemoryPoolStats`.
- [sending-and-reading](libSceHttp2-spec/sending-and-reading.md): Synchronous send and read over the HTTP/1.x engine: the transport, redirects and the redirect callback, the measured failure codes.
- [https](libSceHttp2-spec/https.md): The handshake and libSceSsl codes passed on, ALPN, the SSL options and callback, the authentication setting.
- [cookies](libSceHttp2-spec/cookies.md): The cookie box calls, the cookie store and its matching rules.
- [async](libSceHttp2-spec/async.md): SendRequestAsync, ReadDataAsync, WaitAsync, the result and the user event, as title C and D call them.
- [http2](libSceHttp2-spec/http2.md): The nghttp2 engine, the request and response forms, the failures that stop, the deviations.
- [websocket](libSceHttp2-spec/websocket.md): Title E's four WebSocket calls: the order of the checks, NOT_CONNECTED before a handshake Ariel does not have, the HTTP calls that stop on a WebSocket request.
- [tests-and-board](libSceHttp2-spec/tests-and-board.md): What `test_net` and `test_http2` check, the planted defects, and the board runs of titles A and C.
