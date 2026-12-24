# libSceHttp2: cookie boxes (step 3)

Part of the libSceHttp2 specification: [index](../libSceHttp2-spec.md).

## Cookies (step 3, 2026-11-15)

Proposed and approved in `sdk/PROPOSAL-http2.md` (4A). Title A creates one box
(`sceHttp2CreateCookieBox(0x80000)`, the id in a global), binds it to each template
(`SetCookieBox`) and calls `CookieFlush`. Rank 4 for the box calls and the store's rules: AnyPS5's
runs of the 13.42 `libSceHttp2.sprx` in an emulator (the note, "libSceHttp2 cookie boxes",
"sceHttp2SetCookieBox and sceHttp2GetCookieBox", "libSceHttp2 cookie store", #10534); rank 6 for
the network side (the note, "cookie transport": the run had no network, AnyPS5 reads RFC 6265).

**`sceHttp2CreateCookieBox(size_t poolSize)`**: below 64 KiB `0x817B121D`; the pool, rounded up to
16 KiB, is mapped with `sceKernelMapNamedFlexibleMemory` (read and write; the map's name
`"SceHttp2CookieBox"` is AnyPS5's, assumed) and the map's error is answered as is; the box's id
comes from the handles' one counter. **`SetCookieBox(int id, int box)`**: a template or a request
not yet sent takes a live box or 0 (none); a library context, a box as `id`, any other id or an
unknown box answer `0x817B1100`; a request copies its template's box. **`CookieFlush(int box)`**:
the box emptied; 0 for any id. A box is never deleted (`DeleteCookieBox` is not bound: no title
calls it).

**The store** (`system/libs/http2_cookie.c`, AnyPS5's `Cookies.cpp`): every `Set-Cookie` field of
each response head, a redirect's too, is stored for the URL it came from; a request gets the box's
matching cookies for its URL in one `cookie` field after its other fields, the title's own cookie
fields first, joined with `; ` (AnyPS5 `Transport.cpp:783-799`, RFC 6265 5.4); each redirect hop
asks again for its URL.

- A cookie: the pair before the first `;`, name and value trimmed, at most 4096 bytes (else
  dropped); `Max-Age` (0 or below: already expired) wins over `Expires` (RFC 6265 5.1.1 dates);
  `Domain` without its leading dot, in lower case, must match the host (else dropped; no public
  suffix list); `Path` that does not start with `/`, and no `Path`, give the request path up to and
  with its last slash; `Secure` kept. The same name, domain and path replace the old one; an
  expired one only removes it.
- Room: 50 per domain (the domain's oldest goes); 3000 in all, past which the 10 oldest go (the
  note: assumed from libSceHttp, not measured on libSceHttp2).
- Matching: the host equals the domain or ends with `.domain` (not an IP); the path starts with the
  cookie's path (a prefix, as the module's runs read); a secure cookie only over `https://`. The
  longest path first; among paths of one length the first stored comes last (inferred from the
  runs, the note).

Deviations: the cookies live on the host, not in the box's pool (the pool size is not enforced, as
in AnyPS5); the module's stack check (`0x817B1076`) is not reproduced; `HttpOnly` and `SameSite`
change nothing (no scripts).
