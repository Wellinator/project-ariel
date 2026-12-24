# libSceHttp2: asynchronous calls (step 4)

Part of the libSceHttp2 specification: [index](../libSceHttp2-spec.md).

## Asynchronous calls (step 4, 2026-11-16)

The sources disagree on the asynchronous calls: AnyPS5's note reads `sceHttp2ReadDataAsync` in
"the bundled module" as `mov eax, 0x80436063; ret` and has `sceHttp2WaitAsync` abort on an empty
queue (rank 4, firmware not named); title C reads every body through `ReadDataAsync` and polls
`WaitAsync` for `0x817B1079` as "nothing ready" (rank 2, its call sites `+0x13f46d9`,
`+0x13f5a94`). The approved proposal (3A) follows C.

What C does (read in its `eboot.bin` on 2026-11-16, rank 2): it creates each request with the
body's size as its content length (`+0x13f83fe`), sets a redirect callback on it (`+0x13f8f59`),
adds a level-triggered user event on its equeue (`sceKernelAddUserEvent`, `+0x13f8f78`) and keeps a
32-byte option `{equeue, event id}` (`+0x13f2a02`). Its send step (`+0x13f45c0`) reads at most
0x4000 bytes of the body at its offset and calls `SendRequestAsync(req, n ? buf : NULL, n, option,
NULL)`; `0x817B1021` or `0x817B1079` send it to its wait step, 0 or more advance its offset by n,
less than 0 is an error. Its wait step (`+0x13f4690`) calls `WaitAsync(req, &result, &timeout,
NULL)` with a timeout of 0: `0x817B1079` returns for later, less than 0 is an error; a result of
type 0 (`result+0`) with `result+8` not negative is a finished chunk, and C compares its offset with
the body's size to send the next chunk or go on; type 1 is a finished read (`result+8` the bytes, 0
the end, less than 0 an error).

What Ariel does (`system/libs/http2.c`):

- `int sceHttp2SendRequestAsync(int req, const void *data, size_t size, Http2AsyncOption *option,
  void *reserved)`: one chunk. Not a request: `0x817B1100`. A non-null `reserved` stops (C passes
  NULL). After a failed send its answer again, after a complete response `0x817B1066` (the
  synchronous answers, measured for `SendRequest`); a request with an operation running stops. A
  request with no content length stops (C always sets one). The chunks are kept until they add up
  to the content length: each one before the last gets its result (type 0, result 0) queued and
  the event triggered at once; the last one starts the send on a thread of Ariel's, the same
  exchange `SendRequest` makes (redirects, cookies, `https://`), and its result is that send's
  answer (0, or the code: a refused connection `0x8041013D`, measured for asynchronous results too,
  AnyPS5's note). More bytes than the content length stop (the size check of the send). A
  synchronous `SendRequest` after an asynchronous chunk stops.
- `int sceHttp2ReadDataAsync(int req, void *data, size_t size, Http2AsyncOption *option, void
  *reserved)`: the next body bytes, written into `data` by Ariel's thread; the result is what
  `ReadData` gives (the bytes, 0 at the end or for a size of 0, an abort `0x817B1080`). What
  `ReadData` answers before reading (`0x817B1065` after a failed send, a failed read's code again)
  is answered here, not queued (not measured either way); a read before the send, or while an
  operation runs, stops.
- `int sceHttp2WaitAsync(int req, Http2AsyncResult *result, uint32_t *timeout, void *option)`:
  AnyPS5's checks in its order (`Export.cpp:398-403`): a null result `0x817B1225`, an option
  `0x817B11FE`, not a request `0x817B1100`; then the oldest queued result and 0, or `0x817B1079`
  when there is none (C's reading; its name is not known). The timeout (since 2026-11-22): the note
  has the module never read it, but title D sends with no option (so no user event), calls
  `WaitAsync` once with `*timeout` = 5000000 and calls `sceHttp2AbortRequest` when the answer is
  not 0 (rank 2, its calls on the board, `ariel-run` of the 2026-11-22 commit: the request was aborted 40 calls
  after it was sent). So a timeout above 0 is waited for, in microseconds like the library's other
  timeouts, until a result is queued; with none in that time the answer is `0x817B1079` (the
  console's code for an expired wait is not known). A null timeout or 0 answers at once, as C
  needs. `test_http2`: D's sequence comes back with the send's result from one call; a wait with
  nothing to come lasts its 0.2 s; a timeout of 0 answers at once.
- The result is AnyPS5's 24-byte `Http2AsyncResult` (`SceTypes.hpp:1475-1481`): event type, request
  id, result, 4 bytes of padding and a pointer, both 0. The user event is
  `sceKernelTriggerUserEvent(option->equeue, option->event_id, option->user_data)` (AnyPS5
  `Export.cpp:99-104`), after the result is queued; a null option triggers nothing; a trigger that
  fails stops. The option is copied when the call is made.
- The thread takes the title's TLS before it runs (`ariel_title_tls_init`): the SSL callback is
  title code, and a console library thread has the title's TLS.

Deviations: the body goes on the wire with the last chunk, not chunk by chunk (one exchange, so a
307 can send it again); a chunk's result means Ariel took it, not that the bytes left. The result
of a chunk before the last is 0 (C reads only its sign; the console's value is not known).
`0x817B1021` is never answered (no source says when).

The redirect callback runs on Ariel's thread for an asynchronous send (with the title's TLS),
as C's own callback expects to be called (it records the Location in its object and answers 0).
