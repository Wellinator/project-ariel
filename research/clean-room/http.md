# libSceHttp2 cookies, request headers, redirects and defaults; libSceHttp's URI escape: the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of four files of the network libraries, rated by the read-only audit of 2026-12-08:
`system/libs/http2_cookie.c` (the whole file, H), the HTTP/2 engine of `system/libs/http_xfer.c`
(H / M-H), four parts of `system/libs/http2.c` and its defaults table (M), and
`sceHttpUriEscape` in `system/libs/http.c` (M). The HTTP/2 engine has its own file,
[`http2-engine.md`](http2-engine.md); this file holds the rules, the cut, everything else, and the
"To decide" of both. Together they are the whole input of the implementer of step 2. They hold
facts only: the title-visible interface, observed behaviour with its source and rank, Ariel's
internal contract, and the requirements in the tests. Nothing here describes how another
implementation is built.

## 0. Rules for the implementer

- Read: this file and `http2-engine.md`; `research/clean-room/README.md`; Ariel's own headers
  (`system/libs/process.h`, `system/libs/http_xfer.h`, `system/libs/http2_cookie.h`,
  `system/libs/tls.h`); what remains of `system/libs/http_xfer.c`, `system/libs/http2.c` and
  `system/libs/http.c` after the cut; `system/test_http2.c`, `system/test_http.c`,
  `system/test_net.c`, `system/Makefile`, `system/libs/nid_table.c`; the RFCs named below (6265
  cookies, 9110 HTTP semantics, 9112 HTTP/1.1, 9113 HTTP/2, 3986 URIs); the WHATWG Fetch standard
  ("HTTP-redirect fetch"); nghttp2's public API documentation (nghttp2.org, the library is MIT);
  H. Hinnant, "chrono-Compatible Low-Level Date Algorithms" (public domain), or any other public
  calendar source.
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are
  evidence for the spec writer only); the removed code in any form (`git log -p`, `git show`,
  `git blame`, `git diff` or an old checkout of the five files the cut touches);
  `private/license-audit-20261208/`; and these notes, which describe the old design step by step:
  `research/libSceHttp2-spec/cookies.md`, `research/libSceHttp2-spec/http2.md`, the
  `sceHttp2SendRequest` paragraph of `research/libSceHttp2-spec/sending-and-reading.md`, the
  `sceHttp2AddRequestHeader` bullet of `research/libSceHttp2-spec/basics.md`, the "Title E" section
  of `research/libSceHttp-spec.md`, and the "Amendment 2" section of `sdk/PROPOSAL-http2.md`.
- Run the cut with `bash research/clean-room/cuts/http.sh` from the repository root **without
  opening the script**. It prints only counts. It refuses (exit 1, nothing changed) if any of the
  five files changed since this spec was written; then ask the main session.
- First fast-forward your branch to `main` (worktree agents start from an old commit; the README's
  "Lessons").
- Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 2 a title's own call
  site; 4 a third party's measurement or firmware reading as an emulator's notes report it (here
  AnyPS5's note `docs/dev/debt/libSceHttp2.md`: for the failure codes, measurements by a payload on
  a PS5 of firmware 13.590.001, its runs of the 13.42 `libSceHttp2.sprx` in an emulator for the
  cookie box and the option setters, a disassembly of the 11.00 module for the HTTP/2 head); 5 two
  emulators that agree (AnyPS5 with shadPS4, a PS4 emulator with the same libSceHttp names and NIDs,
  or with Kyty); 6 one emulator alone (or SharpProspero, a public interop project, as AnyPS5 cites
  it). "RFC" marks a rule of a public standard that the console is assumed to follow (not measured).
  Where a fact is cited to an emulator it is restated here so the source is not needed.
- Nothing in either file was measured on a PS5 by the project, nor on the board.

## 1. The cut

`bash research/clean-room/cuts/http.sh` (tried on a copy 2026-12-21: exit 0; markers checked in
place, the files otherwise intact). What it removes, by role:

- `system/libs/http2_cookie.c`: the whole store (the cookies a box keeps, the reading of a
  `Set-Cookie` value, the dates, the limits, the `Cookie` value a request gets). The file is left
  with its SPDX line; `http2_cookie.h` stays as it is and is the contract (section 5).
- `system/libs/http_xfer.c`: the whole HTTP/2 engine (everything that speaks HTTP/2 to the server
  and turns its answer into the request's state), and its four hooks in the HTTP/1.x engine: the
  hand-over of a version 3 exchange in `http_exchange`, the hand-over of an HTTP/2 body read in
  `http_read_body`, the release of the HTTP/2 connection state in `http_xfer_close`, and of its
  buffers in `http_xfer_free`. `system/libs/http_xfer.h`: the engine's per-request state fields at
  the end of `struct http_xfer`.
- `system/libs/http2.c`: the defaults table a library context starts from; the building of one
  hop's request header list (the title's fields and the cookies); the name and value checks of a
  request header; `sceHttp2AddRequestHeader`; the fields a redirect drops; and the function that
  runs a send's exchange with its redirects and sets the request's state (the caller of
  `http_exchange`). Its two call sites stay (in `sceHttp2SendRequest` and in the asynchronous send
  thread): they call it by the name and signature they show, with the lock released, and clear
  `busy` after it; write it under that name or change both call sites.
- `system/libs/http.c`: `sceHttpUriEscape` and its character test.

What stays, and must keep its behaviour: in `http_xfer.c` the URL parser, the waits and their
phase codes, the socket, TLS and ALPN set-up (`tls_start` checks that a version 3 request's server
selected `h2`, else it stops), `http_head_field`, `http_redirect_url`, the HTTP/1.x exchange and
body; in `http2.c` everything else (handles, setters, `settings_on`, the cookie box calls,
`cookie_url`, `store_cookies`, `send_prepare`, `send_allowed`, the queries, the asynchronous calls,
WebSocket); in `http.c` everything else. Comments left in those parts may cite AnyPS5 by line;
they are references, not instructions.

## 2. Common facts

- **Calling convention.** SysV x86-64; every title-visible function is reached through
  `system/libs/nid_table.c` and begins with `ARIEL_CALL` (`process.h`).
- **Error codes used here** (rank 5 unless said): libSceHttp2 `0x817B1100` INVALID_ID, `0x817B11FE`
  INVALID_VALUE (measured for `sceHttp2Init`, rank 4), libSceHttp `0x804311FE` INVALID_VALUE (Kyty
  `Errno.h:565` and AnyPS5 agree), libSceHttp `0x80431022` OUT_OF_MEMORY (Kyty `Errno.h:560` and
  AnyPS5 agree). They are defined as macros in the remaining files.
- **Ariel's stops.** Where no source gives the console's answer, Ariel stops the run with a message
  naming the call, the id and what was not known (`ariel_stop`, or `stop_fmt` in `http2.c` and
  `http_xfer.c`); wording is the **implementer's choice**. Out of host memory is a stop
  (`"libSceHttp2: out of host memory\n"`), as in the rest of `http2.c`.
- **Threads.** Sends run on the calling thread or on a detached thread per asynchronous send, so
  several sends of different requests, a cookie flush and the setters may run at once. The cookie
  store must be safe under that; `http2.c`'s handle table is guarded by its own lock (held when the
  setters run, released during the exchange).

## 3. The title-visible functions

### 3.1 sceHttp2AddRequestHeader (NID `nrPfOE8TQu0`, libSceHttp2)

`int sceHttp2AddRequestHeader(int id, const char *name, const char *value, uint32_t mode)`

A request header of a template (copied into the requests it creates later) or of a request not yet
sent. `mode` 0 replaces, 1 adds.

Answers, the first that applies (the kinds, codes, modes and this order: AnyPS5's run of the 13.42
module, `GuestHttp2Options`, rank 4):

1. `mode` above 1: `0x817B11FE`, whatever the other arguments (`(0, NULL, NULL, 2)` answers it).
2. A non-null `name` equal to `connection` in any case: `0x804311FE` (libSceHttp's INVALID_VALUE),
   before the id is looked at (`(0, "connection", "close", 0)` answers it).
3. `id` not a live template or request (unknown, deleted, a library context, a cookie box):
   `0x817B1100` (`(0, NULL, "value", 0)` answers it).
4. A null `name` or a null `value`: `0x817B11FE`. With `mode` 0 and a non-null `name` (and a null
   value), every header of that name is removed first: the module answers `0x817B11FE` and the
   header is gone afterwards (`B`, `1` added, then `(req, "B", NULL, 0)`, then a removal of `B`
   finds none). With `mode` 1 nothing changes (**implementer's choice**: no source).
5. Then Ariel's stops (the console's answers are not known; AnyPS5 throws, rank 6), each named:
   a name that is empty or has a character outside RFC 9110 5.6.2's token characters; a value with
   CR or LF, or with a leading or trailing space or tab (RFC 9113 8.2.1, RFC 9110 5.5); the
   connection-specific fields of RFC 9113 8.2.2 (`proxy-connection`, `keep-alive`,
   `transfer-encoding`, `upgrade`, and `te` with any value other than `trailers`); `content-length`
   (the library frames the body itself, `sceHttp2SetRequestContentLength`); a `host` whose value
   is empty or has a space or tab. The last two are Ariel's choices (section 7, D5).
6. Otherwise 0. Names compare without case and are stored in lower case (module: `A` then `a` are
   one name; a replace by `A` leaves one header); the value is copied as given. Mode 0 removes
   every header of that name, then the new one goes at the end; mode 1 adds it at the end. The
   order of the stored headers is the order they go on the wire.

On a request already sent: see D4. A WebSocket request takes headers like any request
(`test_http2` "ws: a header added").

### 3.2 sceHttp2SendRequest and sceHttp2SendRequestAsync: the exchange, the cookies, the redirects

The calls themselves stay (`rbqZig38AT8`, `A+NVAFu4eCg`); what is rewritten is the part a send
runs without the lock. For one send it does what follows, then leaves the request's state.

**One hop.** The request goes to the hop's URL through `http_exchange` (the first hop: the
request's URL). Its header list:

- Over HTTP/1.x (versions 1 and 2, and version 3 sent to `http://`, which `send_prepare` already
  turned into 2): the title's headers in their order, except those named `cookie`; then, if the
  title set any `cookie` header or the box has a matching cookie, **one** `cookie` field last: the
  values of the title's `cookie` headers in their order, then the box's `Cookie` value, joined by
  `; ` (a title value that is empty adds nothing and no separator). RFC 6265 5.4 (one Cookie field
  in HTTP/1.x); the composition: AnyPS5, rank 6. `test_http2`: `x-after: 1` then
  `cookie: m=0; k=9; e=5; f=6; a=1`; with no box, the title's field alone. A title whose only
  cookie values are empty gets an empty `cookie` field (**implementer's choice**: kept or dropped;
  no test).
- Over HTTP/2 (version 3 to `https://`): the title's headers as set, its `cookie` headers in their
  places; then the box's `Cookie` value as one more `cookie` field, last (RFC 9113 8.2.3 allows
  several; AnyPS5, rank 6). `test_http2`: `cookie: m=0`, `x-after: 1`, `cookie: k=9`,
  `cookie: s=3; a=1`.
- The box's value is asked for the hop's URL: host in lower case, path without query or fragment
  (`cookie_url`, which stays), `https://` as secure. A title `host` header does not change it.
- The header list the exchange gets is `struct http_send`'s `headers` / `nheaders`; the engine
  adds the request line or pseudo-header fields, `user-agent`, the length and the connection
  fields itself.

**Cookies stored.** When a hop's exchange answered 0 and the request has a box, every `Set-Cookie`
field of that hop's head is stored for the hop's URL (`store_cookies`, which stays), a redirect's
head too. AnyPS5, rank 6 (its note: the module run had no network).

**Redirects.** A hop is followed when the exchange answered 0, automatic redirect is on for the
request (the default, 3.4), the status is 301, 302, 303, 307 or 308 and the head has a `Location`.
Otherwise the hop's response is the request's response. When it is followed:

- The method: GET, without the body, for a 303 of any method but HEAD and for a POST's 301 or 302;
  otherwise the same method and body. WHATWG Fetch, "HTTP-redirect fetch", and RFC 9110 15.4.2 to
  15.4.4. `test_http2`: POST to 302 and 303 go on as `GET []`, POST to 307 as `POST [hello]`, PUT
  to a 307 on another origin keeps its body.
- The redirect callback (`sceHttp2SetRedirectCallback`, kept in the settings), when set, is called
  on the thread that runs the send as `cb(req, status, &method, location, arg)`: `method` points to
  the method chosen above (one of the six names), `location` is the `Location` value as received
  (not resolved). Signature: title C's call site and callback (rank 2, `sdk/PROPOSAL-http2.md`
  amendment 1); semantics: SharpProspero via AnyPS5 (rank 6). 0 follows with the method the
  callback leaves; any other answer ends the send with this 3xx as the response (status, head, body
  readable). A null method left, a method Ariel does not send (`method_number` stops), or a method
  changed while a body is still to be sent (a 307 or 308 with a body), stop the run, named.
  Callback calls are logged (wording **implementer's choice**). Not called when there is no
  redirect, nor when automatic redirect is off.
- The cap: at most 6 redirects are followed (`HTTP2_MAX_REDIRECTS`, which stays; SharpProspero via
  AnyPS5, rank 6). The check comes **after** the callback: with 7 redirects each answered 0 the run
  stops after the 7th call; with the 7th refused it does not (`test_http2` `F_RCB_CAP`,
  `F_RCB_CAP_REFUSE`); without a callback the 7th redirect stops (`F_REDIRECT_CAP`), 6 do not.
- The target: `http_redirect_url` (which stays) on the hop's URL and the `Location`; a `Location`
  it does not resolve (a relative path not starting with `/`) stops, named.
- A version 3 HTTP/2 request redirected to an `http://` URL stops, named (AnyPS5 throws, rank 6).
  A version 3 request already on HTTP/1.1 (sent to `http://`) stays HTTP/1.1 when redirected to
  `https://` (`test_http2`, "still HTTP/1.1, offered by ALPN").
- Fields dropped for the next hops (section 7, D3): when the method became GET without the body,
  the body's content fields; when the target's origin (scheme, host compared without case, port)
  differs from the hop's, the credential fields. `test_http2`: `content-type` dropped after a POST's
  302; `authorization` kept on the same origin; `authorization` and `cookie` dropped on another.
- Each hop uses a new connection: the transfer is closed (`http_xfer_close`) before the next
  exchange. A log line per redirect (status and target; wording **implementer's choice**).

**After the last hop.** With authentication on (the default) a final 401 carrying
`WWW-Authenticate` or 407 carrying `Proxy-Authenticate` stops the run, named (answering a
challenge is not done; with it off, or without the challenge field, the status is the title's).
Then, under the lock: a failed send stores its answer in the handle's `net_result` (given again by
later calls, measured, rank 4) and closes the transfer; a successful one marks the transfer `sent`
and closes it at once when the response is already complete (`eof`). Log lines (**implementer's
choice**). The send's answer is the exchange's answer (0, or the error code). The job's URL and its
settings copy are the send's to free.

### 3.3 The cookie box's store

The box calls stay (`sceHttp2CreateCookieBox` `N4UfjvWJsMw`, `sceHttp2SetCookieBox`
`jrVHsKCXA0g`, `sceHttp2CookieFlush` `5VlQSzXW-SQ`); what is rewritten is what a box keeps. Ariel
binds none of the console's direct cookie calls (`sceHttp2AddCookie`, `GetCookie`,
`GetCookieStats`, `SetCookieMax*`, `DeleteCookieBox`: no title imports them), so a title sees the
store only through the `cookie` fields its requests send. The facts below come from AnyPS5's run of
the 13.42 module's cookie calls (rank 4, `GuestHttp2Cookies`, AnyPS5 #10534) unless marked; the
examples are that run's.

Storing one `Set-Cookie` value for a URL (host, path, secure):

- **The pair** is the text before the first `;`, split at its first `=`; name and value trimmed of
  spaces and tabs (RFC 6265 5.2). A pair with no `=` is a cookie whose name is the text and which
  has no value; `=value` is a cookie with an empty name (module: both kept as two cookies, sent as
  `noequals` and `value`).
- **Size**: name bytes plus value bytes at most 4096, else the cookie is dropped (module: a 1-byte
  name with 4095 value bytes stored, with 4096 refused). RFC 6265 6.1 names the same 4096 as a
  minimum.
- **Attributes** after it, `;`-separated, names without case, unknown ones ignored (RFC 6265 5.2):
  `Expires` (a date by RFC 6265 5.1.1; an invalid one is ignored: module, `Feb 30 2121 10:18:14`
  leaves a cookie with no expiry), `Max-Age` (RFC 6265 5.2.2: digits, optionally a leading `-`,
  else ignored; 0 or below expires at once; beyond the representable time never expires),
  `Domain` (RFC 6265 5.2.3: empty ignored, a leading `.` removed, lower case), `Path` (RFC 6265
  5.2.4: empty or not starting with `/` means the default path), `Secure`. `HttpOnly` and `SameSite`
  change nothing (no scripts). Of an attribute given twice the last valid one counts (RFC 6265 5.3).
- **Expiry**: `Max-Age` wins over `Expires` whatever their order (RFC 6265 5.3 step 3; `test_http2`
  `g=8`); neither: the cookie lives until the box is flushed. Times are whole seconds of the wall
  clock (`time`) plus `ariel_http2_cookie_skew`.
- **Domain**: with a `Domain` the URL's host must domain-match it (below), else the cookie is
  dropped (module: `Domain=other.com` and `Domain=ample.com` from `example.com` refused); no
  public-suffix list (module note: not checked). Without one the cookie's domain is the host.
  **Deviation from RFC 6265** (no host-only flag): either way, it then matches the host's
  subdomains too (module: `sid` set from `example.com` without `Domain` is sent to
  `www.example.com`).
- **Default path**: the URL's path up to **and with** its last `/` (`/a/b` gives `/a/`), `/` when it
  has none. **Deviation from RFC 6265 5.1.4** (which drops the last `/`): module, `sid` from `/a/b`
  is sent for `/a/` and `/a/c`, not for `/a`.
- A cookie with the same name, domain and path as a stored one replaces it (RFC 6265 5.3 step 11;
  its place: D6). One whose expiry is already past removes its namesake and is not stored (module:
  `wide=0; ... Expires=Thu, 01 Jan 1970` and `lang=; Max-Age=0` remove `wide` and `lang`;
  `test_http2` "Max-Age=0 removes a").
- `Secure` set over `http://` is stored (`test_http2` `s=3`; RFC 6265 allows it).
- **Room**: expired cookies go first (RFC 6265 5.3). A domain holds at most 50 cookies: storing
  into a full one removes that domain's oldest (module: 60 stored for one domain leave the last 50,
  `c0`..`c9` gone). The box holds at most 3000: storing when it already holds that many first
  removes a batch of the oldest (module, with the limit set to 2: three stored, a fourth from a new
  domain leaves only the fourth). 50 and 3000 are RFC 6265 6.1's minimums; the 3000 default and the
  batch of 10 are AnyPS5's assumptions from libSceHttp (its note); section 7, D1.
- Every refusal is silent: the response is not affected.

The `Cookie` value for a request URL (host, path, secure), or none when nothing matches:

- A cookie matches when it is not expired, the host domain-matches its domain, the path
  path-matches its path, and it is not `Secure` unless the request is (RFC 6265 5.4 step 1;
  `test_http2`: `s=3` only over `https://`).
- **Domain-match**: the host equals the domain, or ends with `.` + the domain and is not an IP
  address (RFC 6265 5.1.3). An IP address here: all digits and dots, or bracketed (IPv6).
- **Path-match**: the request path starts with the cookie's path, a plain prefix. **Deviation from
  RFC 6265 5.1.4** (which wants a `/` boundary): module, `wide` with `Path=/a` is sent for `/ab`.
- **Order**: longer cookie paths first (RFC 6265 5.4 step 2). Among cookies whose paths have the
  same length: storing order, except that the first stored of them comes last (module, AnyPS5's
  note: a rule inferred from its runs; e.g. stored `ab`, `c` with one path come out `c=1; ab=cd`;
  stored `c10`..`c59` come out `c11` .. `c59`, `c10`; `test_http2` pins it: stored `a`, `e`, `f`
  for `/` give `e=5; f=6; a=1`).
- **Text**: the cookies joined by `; `, each as `name=value`; a cookie with an empty name as its
  value alone; one with no `=` as its name alone; a name with an empty value as `name=`
  (RFC 6265 5.4 step 4; module for the two special forms).

Not reproduced (deviations, as before): the box's pool is mapped but cookies live in host memory
and the pool size is not enforced; the module's stack-depth check (`0x817B1076`); a box is never
freed (no delete is bound).

### 3.4 The defaults a library context starts from

`sceHttp2Init` gives a context the defaults; a template copies its context's settings, a request
its template's (stays). The cut removes the table; its values:

| Setting | Value | Source |
|---|---|---|
| automatic redirect | on (1) | rank 4: `sceHttp2GetAutoRedirect` reads 1 on a new template (module run, AnyPS5 #10536) |
| authentication | on (1) | rank 4: `sceHttp2GetAuthEnabled` reads 1 the same way |
| connect time | 30 s | Ariel's choice (D2) |
| send time, receive time | 120 s each | Ariel's choice (D2) |
| resolve time | 30 s | Ariel's choice (D2) |
| overall time of a request (`total_us`, no setter bound) | 120 s | Ariel's choice (D2) |
| SSL verification options | `0x3d` | Ariel's choice (D2): every check bit libSceSsl names on |
| everything else (retries, callbacks, headers, cookie box, lengths) | zero / none | - |

`test_net` checks the context's connect time of 30 s (`ariel_http2_timeout`); `test_http2` checks
that `0x3d` is the set of accepted bits.

### 3.5 sceHttpUriEscape (NID `YuOW3dDAKYc`, libSceHttp)

`int sceHttpUriEscape(char *out, size_t *require, size_t prepare, const char *in)`; title E's
`libSceNpCppWebApi.prx` imports it.

- Every byte of `in` (to its NUL) other than RFC 3986 2.3's unreserved characters (`A`-`Z`, `a`-`z`,
  `0`-`9`, `-`, `.`, `_`, `~`) becomes `%` and two **upper-case** hexadecimal digits (RFC 3986 2.1
  recommends upper case); unreserved bytes are copied. Bytes past ASCII are escaped byte by byte,
  whatever the locale (AnyPS5 and shadPS4 agree, rank 5; the console's answer for them is not
  measured, AnyPS5's note). Example: `a b/~` followed by the UTF-8 of U+00E9 gives
  `a%20b%2F~%C3%A9`.
- `in` null: `0x804311FE` (rank 5). `out` and `require` both null: `0x804311FE` (AnyPS5 alone, rank
  6; shadPS4 answers 0 there; D11). These checks come first, before anything is written.
- `require` non-null: it receives the escaped length plus 1 (the terminator), in every case past
  the checks above.
- `out` null: 0 (a size query).
- `prepare` below the escaped length plus 1: `0x80431022`, `out` untouched (rank 5).
- Otherwise the escaped text and its NUL in `out`, 0. No library context is needed (no
  `BEFORE_INIT`).

## 4. Constants and tables

| Constant | Value | Source |
|---|---|---|
| cookie name + value | at most 4096 bytes | rank 4 (module run); RFC 6265 6.1 minimum |
| cookies per domain | 50 | rank 4 (module run); RFC 6265 6.1 minimum |
| cookies per box | 3000 | RFC 6265 6.1 minimum; AnyPS5's assumption for this module (D1) |
| cookies removed when the box is full | 10 oldest | **needs a source** (D1) |
| redirects followed | 6 | SharpProspero via AnyPS5, rank 6 (`HTTP2_MAX_REDIRECTS`, stays) |
| context defaults | 3.4 | rank 4 for the two flags; **Ariel's choice** for the rest (D2) |
| HTTP/2 head status line | `HTTP/2.0 <status> HTTP2 NO PHRASE` | rank 4, `http2-engine.md` |
| a response head | at most `HTTP_BUF` (65536) bytes | Ariel's own (`http_xfer.h`, stays) |

The removed tables re-derived from public sources (section 7, D3, D5): the content fields a GET
redirect drops (RFC 9110 15.4), the credential fields a cross-origin redirect drops, the
connection-specific request fields (RFC 9113 8.2.2), the token characters (RFC 9110 5.6.2).

## 5. Internal contract (exported symbols only)

- `system/libs/http2_cookie.h` (stays, unchanged): `struct h2_box` (opaque; its definition is the
  implementer's, in `http2_cookie.c`); `struct h2_box *h2_box_new(void)` (never NULL; stops on no
  memory); `void h2_box_flush(struct h2_box *b)` (empties it); `char *h2_box_header(struct h2_box
  *b, int secure, const char *host, const char *path)` (the `Cookie` value, `malloc`'d, the caller
  frees; NULL when nothing matches); `void h2_box_store(struct h2_box *b, int secure, const char
  *host, const char *path, const char *text, size_t n)` (one `Set-Cookie` value, `n` bytes, not
  NUL-terminated, already trimmed by `store_cookies`; host in lower case, path without query);
  `long long ariel_http2_cookie_skew` (seconds added to the clock; `test_http2` sets 120). All four
  calls may run at once on different threads, on one box or several.
- `system/libs/http_xfer.h` / `http_xfer.c` for the HTTP/2 engine: `http2-engine.md`, section 6.
- `system/libs/http2.c`: `sceHttp2AddRequestHeader` (NID table, prototypes in `test_net.c`,
  `test_http2.c`); the send function the two call sites name (section 1); the defaults table the
  context creation copies (`.set = ...`, the name the remaining line shows). `ariel_http2_header`
  and `ariel_http2_timeout` (for `test_net.c`) stay and read the stored headers and times.
- `system/libs/http.c`: `sceHttpUriEscape` (NID table, `test_http.c`).
- `system/Makefile`: `test_http2`, `test_net` and the loader link `http2_cookie.c`, `http_xfer.c`
  and `-lnghttp2` already; nothing to change unless a mutant build is added (section 6).

## 6. Tests

All in `system/test_http2.c`, `system/test_net.c`, `system/test_http.c`, harness code Ariel's own
(the audit: clean); expected values are facts. They stand as requirements:

- `test_http2` `cookie_checks`: box calls, store and matching, the HTTP/1.x composition, redirects
  storing and sending cookies, `Max-Age` expiry with the skew, flush. Pins the equal-length order
  rule (rank 4) and storing `Secure` over `http://`.
- `test_http2` the redirect checks (`stop_status` `F_REDIRECT_*`, `F_RCB_*`, the POST/PUT cases)
  and `redirect_cb_checks`; the authentication stop and its control.
- `test_net` the header checks (codes, case, modes, the `Upgrade` and CR LF stops, `TE: trailers`
  accepted) and the 30 s default.
- `test_http` `uri_escape_tests`.
- The HTTP/2 checks: `http2-engine.md`, section 7.

Behaviour they pin that is AnyPS5's alone (rank 6), kept unless "To decide" says otherwise: the
cookie composition over each protocol; the callback-before-cap order; the stops of 3.1 item 5.

Gaps to fill in step 2 (each with a real mutant, the README's "Lessons"):

- `uri_escape_tests` has an inverse assertion, not a control: add a mutant build (as
  `HTTP2_WS_MUTATION` in `system/Makefile`) that keeps `/` unescaped, and one that writes lower-case
  hex digits; both must fail the test.
- No test reaches the cookie limits or the module's special forms. Add direct checks through
  `http2_cookie.h` (the test links `http2_cookie.c`): 4096 against 4097 bytes; 51 cookies of one
  domain leave the last 50 in the module's order; `noequals` and `=value` kept apart and sent as
  `noequals` and `value`; `Domain=ample.com` from `example.com` dropped; `Path=/a` sent for `/ab`;
  the default path of `/a/b` sent for `/a/` but not `/a`; an `Expires` of `Feb 30` ignored; a
  cookie without `Domain` sent to a subdomain. Mutants: a path-boundary match, a host-only cookie,
  RFC's default path, RFC's equal-length order, a total limit that removes one cookie.

## 7. To decide (recommendations first)

D1. **The batch removed when a box is full.** Facts: one module run removed all three cookies when
a fourth came to a box limited to 2 (so at least 3 at once); 10 is AnyPS5's assumption from
libSceHttp. *Recommendation:* the oldest 10, recorded as Ariel's choice consistent with that run (no
title stores 3000 cookies).

D2. **The defaults of 3.4.** Connect 30 s, send and receive 120 s are also libSceHttp's defaults in
Kyty (`Network.cpp:140-152`, MIT, rank 6 for libSceHttp); resolve 30 s and the overall 120 s have no
source; `0x3d` is the five verification bits libSceSsl names (`SERVER_VERIFY` 0x1, `CN_CHECK` 0x4,
`NOT_AFTER_CHECK` 0x8, `NOT_BEFORE_CHECK` 0x10, `KNOWN_CA_CHECK` 0x20), all on. *Recommendation:*
keep the values, recorded as Ariel's choices with those reasons; the two flags stay rank-4 facts.

D3. **The fields a redirect drops.** The old lists were AnyPS5's own. *Recommendation:* on a change
to GET without the body, the seven fields RFC 9110 15.4 lists (`content-encoding`,
`content-language`, `content-location`, `content-type`, `content-length`, `digest`,
`last-modified`); to another origin, the credentials (`authorization` and `cookie`, which RFC 9110
15.4 names, and `proxy-authorization`, the proxy's credential, RFC 9110 11.7.2). `origin` and
`referer` are no longer dropped (no source); the tests do not change.

D4. **`sceHttp2AddRequestHeader` on a request already sent.** Ariel accepted it; every other setter
stops there, named (AnyPS5 throws, rank 6; the console is not known). *Recommendation:* the same
named stop (`settings_on` already gives it), listed as a behaviour change in the step's commit.

D5. **The `content-length` and `host` stops of 3.1.** AnyPS5's additions to RFC 9113 8.2.2.
*Recommendation:* keep both as Ariel's choices: a title's `content-length` would contradict the
length the library sends, and an empty or spaced host is not a valid authority (RFC 3986 3.2.2).

D6. **The place of a cookie that replaces its namesake.** No module observation. *Recommendation:*
RFC 6265 5.3 step 11.3 (it keeps the old cookie's creation time, so its place in the order); no test
depends on it.

D7 to D10: the HTTP/2 engine's, in `http2-engine.md`, section 8.

D11. **`sceHttpUriEscape` with `out` and `require` both null.** AnyPS5 answers `0x804311FE`, shadPS4
0 (each rank 6). *Recommendation:* `0x804311FE` (the test pins it; a size query with nowhere to put
the size is a caller's error).

D12 (low, outside the cut). The flexible-memory name `"SceHttp2CookieBox"` that
`sceHttp2CreateCookieBox` gives its map is AnyPS5's assumption. *Recommendation:* keep it, marked
assumed (no title can rely on a map's name); the main session may rename it in its own commit.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** D1-D12 as recommended. D4 is a behaviour change to list in the implementer's commit (sceHttp2AddRequestHeader on a request already sent becomes the setters' named stop); D3 re-derives the redirect drop lists from RFC 9110 15.4 (origin and referer are no longer dropped); D6 follows RFC 6265 (a replacing cookie keeps the old one's place). The UriEscape control gets a real mutant.

**Decided 2026-12-22 (main session, after the review of the 2026-12-22 commit):** a Set-Cookie value that
contains a NUL byte is ignored whole: nothing is stored and the cookies already in the box stay.
RFC 9110 section 5.5 calls a field value with NUL invalid, and the RFC 6265bis draft's storage steps
ignore a set-cookie-string with control characters. The console's answer is not known, so this is
Ariel's choice, limited to NUL (the byte that would cut the Cookie field for every later cookie);
other control characters are left as they were.
