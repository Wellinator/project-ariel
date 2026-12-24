# libSceHttp2: Init, handles, templates, requests, settings and pool stats

Part of the libSceHttp2 specification: [index](../libSceHttp2-spec.md).

## sceHttp2Init

- `int f(int libnetMemId, int libsslCtxId, size_t poolSize, int maxConcurrentRequest)`: an HTTP/2
  library context over a libSceNet pool and a libSceSsl context.
- Measured on a PS5 (firmware 12.70, AnyPS5's note): a request count of 0 answers `0x817B11FE`; a
  count of 1 with a 64 KiB pool answers `0x817B121D` (pool too small). Not measured: a negative
  count (Ariel stops the run) and the smallest accepted pool (Ariel accepts above 64 KiB; titles
  pass 256 KiB to 2.75 MiB, the same note). The pool and SSL ids are kept, not checked (AnyPS5 does
  not check them either).

## Handles

- Library contexts, templates and requests take their ids from one counter that starts at 1
  (AnyPS5 Export.cpp:46, :163, :180, :225). The console's id ranges are not known (the note says
  AnyPS5 does not reproduce them). On the board title C's context is 1 and its template 2
  (`20261111-105355-system`). More than 256 live handles stop the run (Ariel's table).
- A template copies its context's settings, a request its template's (Export.cpp:155-161,
  :174-179); a setting changed later on one does not reach the other. Deleting a template deletes
  its requests; `sceHttp2Term` deletes the context, its templates and their requests
  (Export.cpp:60-73, :194-200, :344-350). Ids are not reused.
- Error codes (Export.cpp:21-25, the answers of the 13.42 module under an emulator, not of a
  console): `0x817B1100` an unknown id or one of the wrong kind; `0x817B11FE` an invalid value;
  `0x817B1225` a null pointer; `0x804311FE` a `Connection` header (libSceHttp's invalid value).

## Templates and requests

- `int sceHttp2CreateTemplate(int ctx, const char *userAgent, int httpVer, int isAutoProxyConf)`:
  not a context -> `0x817B1100`. A null user agent, a version outside 1-3 or a proxy flag other
  than 0 or 1 stop the run (AnyPS5 throws, Export.cpp:172-173: no source for the console's
  answer). The flag changes nothing: libSceNetCtl reports no proxy (the note, "automatic proxy
  configuration"). Title C passes version 2 and flag 1, keeps the id and only logs an error (its
  log lines name `0x817B1001`, `1022`, `1076`, `1100` and `11FE`, `eboot.bin+0x13fbd72`); it goes
  on either way.
- `int sceHttp2CreateRequestWithURL(int tmpl, const char *method, const char *url, uint64_t
  contentLength)`: not a template -> `0x817B1100`; a null method or URL stops the run. The method
  and URL are kept as given; AnyPS5 checks them when the request is sent (Transport.cpp:361).
- `sceHttp2DeleteTemplate(int)`, `sceHttp2DeleteRequest(int)`, `sceHttp2Term(int)`: 0, or
  `0x817B1100` for an id that is not of that kind.

## Settings (template or request)

- Defaults (AnyPS5 Transport.hpp:22-46, not measured): connect 30 s, send 120 s, receive 120 s,
  resolve 30 s, resolve retries 0, no redirect callback.
- `sceHttp2SetConnectTimeOut`, `SetSendTimeOut`, `SetRecvTimeOut`, `SetResolveTimeOut`
  `(int id, uint32_t usec)`, `sceHttp2SetResolveRetry(int id, int retry)`,
  `sceHttp2SetRedirectCallback(int id, cb, void *arg)`: an unknown id -> `0x817B1100`. A zero
  timeout, a negative retry count or a library context's id stop the run (AnyPS5 throws there,
  Export.cpp:96-104, :271, :427).
- `sceHttp2AddRequestHeader(int id, const char *name, const char *value, uint32_t mode)`, checks
  in AnyPS5's order (Export.cpp:144-148, Transport.cpp:279-301): mode above 1 -> `0x817B11FE`; a
  `Connection` name (any case) -> `0x804311FE`; an unknown id or a context -> `0x817B1100`; a null
  name or value -> `0x817B11FE` (with mode 0 a name alone first removes the headers of that
  name). The name is stored in lower case; mode 0 replaces every header of that name, mode 1 adds
  one more. A name outside the RFC 9110 token characters, a value with CR or LF or with a leading
  or trailing space or tab (RFC 9113 8.2.1), an empty or spaced `Host`, and the HTTP/2 control
  headers (`proxy-connection`, `keep-alive`, `upgrade`, `transfer-encoding`, `content-length`,
  `te` other than `trailers`) stop the run: AnyPS5 throws, the console's answer is not known.
- The request content length: "Sending and reading"; authentication and the SSL options and
  callback: "https://"; the cookie box: "Cookies".

## sceHttp2GetMemoryPoolStats

`int f(int ctx, SceHttp2MemoryPoolStats *stats)`: three `size_t` and an `int32_t` (28 bytes
written; AnyPS5 include/Http2.hpp:7-12). A null pointer -> `0x817B1225` (checked first); not a
context -> the stats zeroed and `0x817B1100`; else the context's pool size, 0 peak and 0 current
use. Deviation, as in AnyPS5 (the note, "TLS settings"): Ariel's allocations are the host's, not
taken from the title's pool, so the use is always 0.
