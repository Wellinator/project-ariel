# libSceAvPlayer: the behaviour a title sees (clean-room specification)

Status: written 2026-12-08 on the title F track, step 1 of the clean-room rewrite of
`system/libs/avplayer.c` (then a C translation of a GPL-2.0 player, replaced the same day). This file is the whole
input of the implementer of step 2. It holds facts only: the title-visible interface, observed
behaviour with its sources, the approved decisions, FFmpeg API facts and the requirements of
`system/test_avplayer.c`. Where the sources say nothing about a mechanism, it is marked
**implementer's choice**; this file does not describe how any other player is built.

## 0. Rules for the implementer

- Read this folder, Ariel's own headers (`system/libs/process.h`), `system/test_avplayer.c`,
  `system/Makefile`, `system/libs/nid_table.c` and FFmpeg's public documentation and headers.
- Do **not** read `private/references/AnyPS5-*` (GPL-2.0), the current `system/libs/avplayer.c` or
  its git history, or the sections "The calls", "The frame and the clock" and "Ariel's
  differences" of `research/libSceAvPlayer-spec.md` (they describe the old design).
- Where a fact below is cited to AnyPS5, it is a fact that emulator documents about the console's
  interface (a layout, a code, an order of events); it is restated here so the source is not
  needed. Evidence rank: one emulator alone (rank 6, `docs/PS5-ALIGNMENT.md`) unless a title's
  run or a test is named. Nothing here is read from the PS5's own module; no dump's `fakelib/`
  carries a libSceAvPlayer stand-in (searched 2026-12-08: titles A and C carry
  Ampr, PlayGo, AppContent, GameUpdate, NpEntitlementAccess, Agc, AgcDriver, Psml only).

## 1. Approved decisions that bind the design

| Decision | Source |
|---|---|
| The player decodes in software with FFmpeg (libavformat, libavcodec, libswscale, libswresample, libavutil), linked as shared libraries; the PS5 decodes in hardware, the title sees the same frames and events | `sdk/PROPOSAL-avplayer.md` option A, approved 2026-11-08; `docs/DECISIONS.md` 2026-11-08 |
| The dev board has FFmpeg 8.1.3 (`.so.62`); the system image builds Buildroot's FFmpeg 6.1.5, LGPL only, with decoders `h264 hevc vp9 aac opus`, demuxers `mov matroska`, the matching parsers, protocol `file`, swscale and swresample, no network, no hardware acceleration | `sdk/PROPOSAL-avplayer.md` "Facts"; `sdk/PROPOSAL-image-libraries.md` "2. What FFmpeg is built with" |
| So the code uses only FFmpeg APIs present in both 6.1 and 8.1 (`AVChannelLayout`, `swr_alloc_set_opts2`, `av_channel_layout_*`, `avio_alloc_context` read-only, `AVFrame` `crop_*` and `ch_layout` all exist since 5.1) and compiles with `-Wall -Wextra -Werror` against both | `sdk/PROPOSAL-image-libraries.md` facts table |
| A title whose video needs another codec fails visibly (its log names the codec), never a silent success | same, "2." |
| Behaviour the sources do not give is not invented: an unsupported path stops the run with a named `[stop]` (`ariel_stop`), it does not answer a made-up code | `docs/REVIEW-2026-11-12/audits-c4-c6.md` (C5: ChangeStream), memory rule "no false-positive stubs" |

## 2. Ariel integration (the environment the library lives in)

- **File and build.** One C file, `system/libs/avplayer.c`, built into `ariel-run` (`LOADER` list
  in `system/Makefile`) and into `test_avplayer` together with `test_avplayer.c`, linked with
  `pkg-config --libs libavformat libavcodec libswscale libswresample libavutil -lpthread`.
- **Exports.** Registered by NID in `system/libs/nid_table.c` (the libSceAvPlayer block, 23 rows,
  and the `void name(void)` declarations above it). The names and NIDs in section 3 must not change.
- **Call logging.** Every export starts with Ariel's `ARIEL_CALL(fmt, ...)`; the ones a title calls
  every frame (`IsActive`, `GetVideoDataEx`, `GetAudioData`) use `ARIEL_CALL_HOT` (`process.h`).
- **Stops.** `ariel_stop(const char *why)` ends the run with `[stop] why`; the test arms it to
  return by `longjmp` and checks the stop happened, so a stop must be called with no lock of the
  player held (the test calls `Close` on the same player afterwards).
- **Paths.** `int ariel_app0_path(const char *path, char *out, size_t outsz)` maps a title path
  under `/app0/` to a host path, 0 on success, nonzero if not found.
- **Threads.** Any thread that calls a title callback (allocators, file callbacks, event callback)
  must be a title-kind thread: `int scePthreadCreate(void **out, void *attr, void *(*entry)(void *),
  void *arg, const char *name)`, `scePthreadJoin(void *t, void **value)`, `scePthreadDetach(void *t)`
  (avplayer.c's header and `docs/REVIEW-2026-11-12/audits-c1-c3.md`, the TLS audit: FFmpeg's own
  decoder threads must run no title code). Threads that never call title code may be plain
  pthreads (implementer's choice).
- **Log.** `[avplayer] ...` lines on stdout are Ariel's run log (title F's findings were read from
  them). Useful, not required in a fixed form: one line per player made (buffer count, auto start,
  callbacks given, `this_size`); per source its path, stream count, duration and each stream (index,
  video size, pitch and frame rate or audio channels and rate); the reason when a source fails to
  open; per player at Close the number of video frames handed out. Format is implementer's choice.
- **Test controls** (compile-time switches the Makefile builds as `test_avplayer_m1..m4`, each of
  which `make check` requires to **fail** its part of the test):
  `AVPLAYER_SOURCE_MUTATION=1` compares the source extension case-sensitively;
  `AVPLAYER_SOURCE_MUTATION=2` keeps a URI's query/fragment when finding the extension;
  `AVPLAYER_STREAM_MUTATION=1` makes GetStreamInfo also write 8 bytes past the 32-byte record
  (the PS4 40-byte form); `AVPLAYER_STREAM_MUTATION=2` makes DisableStream answer OK without
  disabling anything. Each switch changes only that one behaviour.

## 3. The exports

All use the SysV x86-64 ABI. `Handle` is an opaque pointer the library hands out. `bool` returns
are one byte, nonzero for true (an `int` returning 0/1 is ABI-compatible).

| NID | Function |
|---|---|
| `eBTreZ84JFY` | `int sceAvPlayerSetLogCallback(void *callback, void *user_data)` |
| `o9eWRkSL+M4` | `int sceAvPlayerInitEx(const InitDataEx *init, Handle *out)` |
| `HD1YKVU26-M` | `int sceAvPlayerPostInit(Handle h, const PostInitData *data)` |
| `KMcEa+rHsIo` | `int sceAvPlayerAddSource(Handle h, const char *filename)` |
| `x8uvuFOPZhU` | `int sceAvPlayerAddSourceEx(Handle h, uint32_t uri_type, const SourceDetails *d)` |
| `hdTyRzCXQeQ` | `int sceAvPlayerStreamCount(Handle h)` |
| `d8FcbzfAdQw` | `int sceAvPlayerGetStreamInfo(Handle h, uint32_t index, StreamInfo *info)` |
| `ctTAcF5DiKQ` | `int sceAvPlayerGetStreamInfoEx(Handle h, uint32_t index, StreamInfoEx *info)` |
| `ODJK2sn9w4A` | `int sceAvPlayerEnableStream(Handle h, uint32_t index)` |
| `BOVKAzRmuTQ` | `int sceAvPlayerDisableStream(Handle h, uint32_t index)` |
| `buMCiJftcfw` | `int sceAvPlayerChangeStream(Handle h, uint32_t from, uint32_t to)` |
| `ET4Gr-Uu07s` | `int sceAvPlayerStart(Handle h)` |
| `ZC17w3vB5Lo` | `int sceAvPlayerStop(Handle h)` |
| `9y5v+fGN4Wk` | `int sceAvPlayerPause(Handle h)` |
| `w5moABNwnRY` | `int sceAvPlayerResume(Handle h)` |
| `XC9wM+xULz8` | `int sceAvPlayerJumpToTime(Handle h, uint64_t ms)` |
| `OVths0xGfho` | `int sceAvPlayerSetLooping(Handle h, bool loop)` |
| `k-q+xOxdc3E` | `int sceAvPlayerSetAvSyncMode(Handle h, uint32_t mode)` |
| `N6Oy-EjduiY` | `int sceAvPlayerSetAvailableBandwidth(Handle h, uint32_t start, uint32_t min, uint32_t max)` |
| `UbQoYawOsfY` | `bool sceAvPlayerIsActive(Handle h)` |
| `JdksQu8pNdQ` | `bool sceAvPlayerGetVideoDataEx(Handle h, FrameInfoEx *info)` |
| `Wnp1OVcrZgk` | `bool sceAvPlayerGetAudioData(Handle h, FrameInfo *info)` |
| `NkJwDzKmIlw` | `int sceAvPlayerClose(Handle h)` |

Known imports Ariel does **not** export (a title that imports them traps, as today):
`sceAvPlayerInit` (`aS66RI0gGgo`), `sceAvPlayerSetTrickSpeed` (`av8Z++94rs0`)
(`research/import-coverage/functions-class-c-d.md`, class C). Not in scope of the rewrite.

## 4. Codes and events

Return codes (fact documented by AnyPS5 1891347 `libSceAvPlayer/include/AvPlayer.hpp:21-26`):
OK 0; INVALID_PARAMS `0x806A0001`; OPERATION_FAILED `0x806A0002`; NO_MEMORY `0x806A0003`;
NOT_SUPPORTED `0x806A0004`. Warning codes (delivered in a warning event, never returned):
LOOPING_BACK `0x806A00A1`; JUMP_COMPLETE `0x806A00A3`.

Events (same file :28-32): Stop 1, Ready 2, Play 3, Pause 4, Warning `0x20`. The title's event
callback is called as `callback(object_ptr, event_id, 0, event_data)` (AnyPS5 `Player.cpp:176`):
the third argument is 0; for a Warning `event_data` points to an `int32_t` holding the warning
code (valid only for the duration of the call), for the state events it is NULL.

Stream types as the PS5 title sees them: video 1, audio 2 (AnyPS5 `AvPlayer.hpp:38-39`; the PS4's
are video 0, audio 1, `:36-37`; title F's caller tests type 1 and type 2, section 13). Source
types (`AvPlayer.hpp:42-45`): unknown 0, MP4 file 1, WebM 2, HLS 8.

## 5. Structures (all little-endian, natural alignment; offsets in bytes)

Fact documented by AnyPS5 1891347 `core/libs/SceTypes.hpp:698-910`, with its own size asserts;
the PS5 offsets of `InitDataEx` from `libSceAvPlayer/Export.cpp:35-37`.

**InitDataEx** (read only; the title fills it):

| Offset | Field |
|---|---|
| +0x00 | `this_size` u64. The PS5's titles pass 0x230 (title F, `test_avplayer`) |
| +0x08 | memory: `object` ptr, `allocate(object, u32 alignment, u32 size) -> void*`, `deallocate(object, void*)`, `allocate_texture(object, u32 alignment, u32 size) -> void*`, `deallocate_texture(object, void*)` (5 pointers, to +0x2F) |
| +0x30 | files: `object` ptr, `open(object, const char *path) -> int32` (negative = failure), `close(object) -> int32`, `read_offset(object, u8 *buf, u64 offset, u32 len) -> int32` (bytes read, negative = failure), `size(object) -> u64` (5 pointers, to +0x57) |
| +0x58 | events: `object` ptr, `callback` (section 4) |
| +0x68 | `default_language` const char* (up to 3 characters, may be NULL) |
| +0x70 | `debug_level` i32 (no effect) |
| when `this_size >= 0x230` | `auto_start` byte at **+0x74**; the output video frame buffer count i32 at **+0x228** |
| when `this_size < 0x230` (PS4-era form) | twelve u32 thread priorities / affinities at +0x74..+0xA3 (no effect); buffer count i32 at +0xA4; `auto_start` byte at +0xA8 |

**PostInitData**: `demux_video_buffer_size` u32 at +0 is the only field read (the rest: video
and audio decoder init blocks, an HTTP context, reserved). Its meaning for a software decoder is
implementer's choice (keeping it and using it as a hint, or ignoring it).

**SourceDetails** (0x80 bytes): `uri.name` const char* +0x00, `uri.length` u32 +0x08 (bytes, the
name need not be terminated), reserved to +0x4F, `source_type` u32 +0x50, reserved to +0x7F.

**Details** (16 bytes, used by FrameInfo and StreamInfo): video `width` u32 +0, `height` u32 +4,
`aspect_ratio` float +8, `language_code` char[4] +12; audio `channel_count` u16 +0, reserved 2,
`sample_rate` u32 +4, `size` u32 +8, `language_code` char[4] +12.

**FrameInfo** (40 bytes): `data` ptr +0, reserved 4 +8, `timestamp` u64 (ms) +16, Details +24.

**DetailsEx** (80 bytes): video `width` u32 +0, `height` +4, `aspect_ratio` float +8,
`language_code` +12, `framerate` u32 +16, `crop_left` +20, `crop_right` +24, `crop_top` +28,
`crop_bottom` +32, `pitch` u32 +36, `luma_bit_depth` u8 +40, `chroma_bit_depth` u8 +41,
`full_range` u8 +42, reserved +43..47, `frame_rate` double +48, reserved +56..79; audio
`channel_count` u16 +0, `sample_rate` u32 +4, `size` u32 +8, `language_code` +12, reserved +16..79.

**FrameInfoEx** (104 bytes): `data` ptr +0, reserved 4 +8, `timestamp` u64 (ms) +16, DetailsEx +24.

**StreamInfo** (32 bytes): `type` u32 +0, reserved 4 (written as zero) +4, Details +8, `duration`
u64 (ms) +24. **Exactly 32 bytes are written**: title F keeps its stack guard right after them
(section 13). The PS4 module's record is 40 bytes (a `start_time` at +32, shadPS4 4788f0b
`avplayer.h:93-99`); it is wrong here.

**StreamInfoEx** (104 bytes): `this_size` u64 +0, `type` u32 +8, reserved +12, DetailsEx +16,
`duration` u64 (ms) +96. `this_size` is left as the caller set it (fact documented by AnyPS5
`Player.cpp:273-281`; `test_avplayer` checks it).

## 6. Each call: arguments, results, effects

"Started" means between a successful Start and the next Stop (or Close); "the source" is the one
file a player holds after a successful AddSource / AddSourceEx. Player states as the title can
tell them apart: no source, ready (source added, not started), playing, paused, stopped (by
Stop), ended (all output handed out, section 8), failed. Every call with a NULL handle answers
INVALID_PARAMS, except IsActive, GetVideoDataEx and GetAudioData, which answer false. The state
rules are fact documented by AnyPS5 1891347 `src/Player.cpp:229-395` unless another source is
named.

| Call | Result and effect |
|---|---|
| SetLogCallback | Always OK; the pointers may be kept. Calling the title's log callback is implementer's choice (Ariel's own log lines are the record) |
| InitEx | NULL `init` or `out`: INVALID_PARAMS. Else a new player in `*out`, OK. The four memory pointers are required: if any is NULL, **stop the run** (named; AnyPS5 falls back to its own heap, Ariel has none). The file callbacks are used only when all four (open, close, read_offset, size) are given, else files are read from `/app0`. No event callback: the player behaves as with auto start on (`Player.cpp:87`). The buffer count is the title's wish (seen: 4 in the test, 16 and 9 in title F); how many buffers to allocate from it is implementer's choice |
| PostInit | NULL `data`: INVALID_PARAMS; else OK (field above) |
| AddSource | NULL `filename`: INVALID_PARAMS. Else as AddSourceEx with source type 0 and the whole name (no length limit; a 5,000-character name is passed whole to the title's `open`) |
| AddSourceEx | `uri_type != 0`, NULL `d`, NULL `d->uri.name` or `uri.length > 65,536`: INVALID_PARAMS, nothing opened (AnyPS5 `Export.cpp:39`, `:104-111`). A 65,536-byte name is accepted whole. Then: empty name OPERATION_FAILED; source type 0 is replaced by the type found from the name (section 7); type 8 (HLS) **stops the run** (named); a player that already has a source OPERATION_FAILED; the file cannot be opened or is not a media file the demuxer reads: OPERATION_FAILED, the player stays without a source (a later AddSource may succeed). Opened with no supported stream: OK, the source is kept (a second AddSource fails), a Warning event with NOT_SUPPORTED is queued and the player is failed (Start fails). Opened with streams: OK, then the **Ready** event, or with auto start the auto start of section 8 instead |
| StreamCount | No source: OPERATION_FAILED; else the number of supported streams (section 7) |
| GetStreamInfo | NULL `info`: INVALID_PARAMS; no source or `index >= count`: OPERATION_FAILED; else the 32-byte record (section 7) |
| GetStreamInfoEx | Same answers; the 104-byte record, `this_size` untouched |
| EnableStream | No source, `index >= count` or started: OPERATION_FAILED. Else OK: that stream becomes the one video (or audio) stream to play, replacing any stream of the same type enabled before. At most one video and one audio stream play |
| DisableStream | No source, `index >= count` or started: OPERATION_FAILED. Else OK; if that stream is the enabled video or audio stream it is no longer played; a stream not enabled: OK, nothing changes (AnyPS5 `Source.cpp:258-264`) |
| ChangeStream | No source, failed player, either index `>= count`, the two of different types, or `from` not the enabled stream of its type: OPERATION_FAILED. `from == to`, or `to` already enabled: OK. Not started: `to` replaces `from`, OK. Started and a real switch: **stop the run** (named; switching decoders while playing is not done yet) |
| Start | No source: OPERATION_FAILED. Playing, paused or ended: first a Stop (with its Stop event), then the start. No enabled stream: OPERATION_FAILED. A decoder missing for an enabled stream, or a stream whose format cannot be delivered (no size, an unsupported channel layout): NOT_SUPPORTED. The title's allocator answering NULL: NO_MEMORY. Any failure leaves the player failed and frees what was allocated. Success: OK, playback from the start position (0, or the JumpToTime given before Start), the **Play** event |
| Stop | No source, or ready, or already stopped: OPERATION_FAILED. Else (playing, paused, ended, failed) playback ends, the buffers go back to the title, OK, the **Stop** event. Note: at the end of the file a Stop event was already delivered; a Stop then gives a second one |
| Pause | Ended: OK, nothing happens. Not playing: OPERATION_FAILED. Playing: the presentation holds (section 9), OK, the **Pause** event |
| Resume | Not paused: OPERATION_FAILED. Paused: playback continues from where it held, OK, the **Play** event |
| JumpToTime | Ready, playing or paused: OK. Ready: `ms` becomes the start position of the next Start. Playing or paused: playback moves to `ms`; the frames of the old position are no longer handed out; a Warning JUMP_COMPLETE is delivered when the move is done (AnyPS5 `Source.cpp:877`). Otherwise OPERATION_FAILED |
| SetLooping | Always OK (any state); nonzero: at the end of the file playback continues from the start, and a Warning LOOPING_BACK is delivered once per loop, when the first frame of the new pass is handed out (`Source.cpp:814`) |
| SetAvSyncMode | 0 (default, frames on time) or 1 (none, section 9): OK; any other: INVALID_PARAMS |
| SetAvailableBandwidth | No source yet: OK (no effect); after a source: OPERATION_FAILED |
| IsActive | True while a source is added and the player is ready, playing or paused and not ended; false before a source, after Stop, at the end of the file (section 8) and when failed |
| GetVideoDataEx | NULL `info`: false. Not playing or paused, or no video enabled, or no frame due now: false. Else true, `*info` filled (section 10) |
| GetAudioData | NULL `info`: false. Not playing (paused included), or no audio enabled, or no chunk ready: false. Else true, `*info` filled (section 11; the 40-byte record, nothing written past it) |
| Close | OK; playback stopped, every buffer returned with the matching deallocator, the file closed with the title's `close`. No event is delivered for Close and no callback runs for this player after Close returns. Close may be called from inside the event callback (section 12) |

## 7. Sources and streams

- **The type from the name** (AddSource, and AddSourceEx with type 0). For a URI (it contains
  `://`) only the part before the first `?` or `#` counts. The extension is the last `.` up to
  the next `/`, compared case-insensitively: `.mp4 .m4v .m3d .m4a .mov` give 1 (MP4); `.m3u8`
  gives 8 (HLS, a stop); anything else 0 (fact documented by AnyPS5 5e58891 `Player.cpp:51-63`;
  the newer 1891347 `:60-80` drops `.m3d` and adds `.webm` = 2: which one the console follows is
  open; the type only matters for the HLS stop, so either list passes the test). Cases the test
  checks: `/app0/intro.m3u8`, `/app0/INTRO.M3U8` and `http://host/live.m3u8?token=1.mp4` stop;
  AddSourceEx with `source_type` 8 stops whatever the name.
- **Opening.** With the title's file callbacks: `open(path)` with the name as given (not mapped),
  then reads only through `read_offset` and the length from `size`; `close` is called once, when
  the source is released (Close). Without them: a name containing `://` stops the run (network
  sources are not supported); otherwise `ariel_app0_path` maps it (a name not found:
  OPERATION_FAILED). FFmpeg fact: a custom `AVIOContext` from `avio_alloc_context` (read and seek
  callbacks, no write) set as `AVFormatContext.pb` with `AVFMT_FLAG_CUSTOM_IO` lets
  `avformat_open_input` read through any callbacks; its seek callback must answer `AVSEEK_SIZE`.
- **Which streams.** The container's streams in their order, keeping only those whose codec is
  H.264, HEVC, VP9 (video) or AAC, Opus (audio) — the decoders the image's FFmpeg carries; the
  others are left out and not counted. The index the title passes is the position in this list.
  Title F's cutscene: audio first, then video (its log, `research/libSceAvPlayer-spec.md`).
- **The 32-byte record** (GetStreamInfo) and the Ex record (GetStreamInfoEx) carry the same data:
  `type` 1 or 2; `duration` in ms: the stream's own duration, or the container's when the stream
  gives none (the test's 1 s clip must read 950..1,100 ms, the same in both forms);
  video: `width` and `height` each rounded **up to a multiple of 16** (320x180 reads 320x192),
  `aspect_ratio` the sample aspect ratio (0 when unknown), `language_code` from the stream's
  `language` metadata (3 characters, NUL-padded); audio: `channel_count`, `sample_rate`, `size` 0,
  `language_code`. The Ex record adds, for video: `pitch` = width rounded up to a multiple of
  **256** (320 gives 512), `crop_right` = pitch - coded width, `crop_bottom` = rounded height -
  coded height (12 for 180), `crop_left` = `crop_top` = 0, bit depths 8 and 8, `full_range` 1 when
  the stream's colour range is full (JPEG) range, `frame_rate` the stream's frame rate as a double
  (~30 for the clip, 29.97 for title F's), `framerate` (u32) 0. (Fact documented by AnyPS5
  1891347 `Source.cpp:35-36, 627-628, 650-660`; the test checks width, height, pitch, crop bottom,
  frame rate, type, channels, rate, size.)

## 8. The life of a player, as events

- AddSource OK with streams, no auto start: **Ready**. Start OK: **Play**. The end of the file
  (not looping), once everything decoded has been handed out (the enabled streams' last frame and
  last audio chunk taken): **Stop**, and IsActive turns false. Stop by the title: **Stop**.
  Pause: **Pause**; Resume: **Play**. A warning at any time while started: **Warning**.
- **Auto start** (InitEx's `auto_start`, or no event callback): instead of Ready the player picks
  one video and one audio stream — the first of each type, or the one whose `language_code`
  equals `default_language` — enables them and starts; the title sees **Play** (no Ready). With
  no stream to enable it does not start (AnyPS5 `Player.cpp:185-209`, 1891347).
- Events are delivered **after** the call that caused them returns, in the order they arose, on
  a player thread (not the caller's thread), one at a time per player. The test waits up to 2 s
  for each (Ready after AddSource, Play after Start, Stop after the end).
- Whether the end needs the title to take the audio too (a title that enables audio and never
  takes it) is implementer's choice; no source says.
- A decode failure during playback (a frame the decoder rejects, a frame larger than the buffers,
  a conversion failure) ends playback: IsActive false, no more frames; no event is documented for
  it.

## 9. Timing: what the title observes

The sources give the observable behaviour only; the mechanism (which clock, threads, queues, how
far to decode ahead, tolerances) is **implementer's choice**.

- Timestamps are the media time in ms (FFmpeg fact: `AVFrame.best_effort_timestamp`, else `pts`,
  else `pkt_dts`, in the stream's `time_base`). Within one pass they rise from frame to frame (the
  test checks it).
- After Start, frames become due at the real-time rate of the video, counted from the start
  position: the test's 1 s, 30-frame clip, polled every ~1 ms, must give **28 to 31 frames**, and
  the Stop event within 2 s of the last; the same with the audio disabled (at least 28 frames,
  polled up to 3 s). A frame is handed out at most once; if the title polls late, frames whose
  time has passed may be skipped so the picture stays on time (implementer's choice how).
- The title takes audio at its sound device's pace (the test takes a chunk only when the samples
  before it have played on the wall clock; a title feeds `sceAudioOutOutput`). The video it gets
  must stay in step with the audio it plays (lip sync); whether that is done by following the
  audio taken or a clock started at Start is implementer's choice. The test's pacing passes either.
- **Pause** holds the presentation: no new video frame (the title keeps showing its last one), no
  audio. **Resume** continues from the held position (the pause's length is not skipped).
- **JumpToTime** while playing: the next frames are those at or after the target. **Looping**:
  after the last frame the next ones are the file's first again (timestamps restart).
- **Sync mode 1 (none)**: frames are handed out as soon as they are decoded, in order, without
  waiting for their time; sync mode 0 is the default above.
- Decode cost: title D's 3840x2160 30 fps H.264 played through its file callbacks on the board
  (run `c2`, `TODO/part3-title-d.md`), two players alive at once; title F's cutscene is 3840x2160
  29.97 fps. Whether software decode keeps up at 2160p is open (`docs/OPTIMIZATION-BACKLOG.md`
  2026-11-25: title D's menu at ~14 fps headless, 4K decode a suspect, not measured).

## 10. The video frame (GetVideoDataEx)

- Pixel format **NV12**, 8-bit, in one buffer: the luma plane `pitch x height16` bytes, then right
  after it the interleaved Cb/Cr plane `pitch x height16/2` bytes; `pitch` and `height16` as in
  section 7. Rows of a plane below the picture repeat its last row (fact documented by AnyPS5
  `Source.cpp:1087-1088`); bytes right of the picture inside the pitch are unspecified (the title
  crops them by `crop_right`).
- The sample values are the stream's own YUV (no colour conversion): the test's red clip must give
  luma 81, Cb 90, Cr 240 (BT.601 limited range) within 4 at the centre of every frame. The test's
  control reads the chroma at `width x height` instead of `pitch x height16` and must be off.
  FFmpeg fact: `sws_scale` from the decoder's format to `AV_PIX_FMT_NV12` with both destination
  strides set to `pitch` writes this layout.
- `FrameInfoEx`: `data` the buffer (luma at +0); `timestamp` ms; DetailsEx video as the stream's
  Ex record but from the frame itself: `width`, `height` rounded up to 16, `pitch`, `crop_left`
  and `crop_top` the decoder's crop, `crop_right` = decoder crop + pitch - width, `crop_bottom` =
  decoder crop + height16 - height, bit depths 8, `full_range` from the frame's colour range,
  `aspect_ratio` the frame's sample aspect (or the stream's), `language_code`, `frame_rate`
  (AnyPS5 1891347 `Source.cpp:1091-1106`).
- **The buffers** come from the title's `allocate_texture(object, alignment, size)` and go back
  through `deallocate_texture`; size at least `pitch x height16 x 3 / 2`. The alignment asked must
  be at least 256: a title builds a GPU texture from `data`, and an image descriptor holds the
  base address in 256-byte units (`va >> 8`, Mesa `ac_set_mutable_tex_desc_fields`, cited in
  `sdk/include/ariel/desc.h:45`); the chroma plane then starts 256-aligned too.
- **A handed-out frame stays intact** while the title may still sample it: a title draws the
  frame from the GPU one or more frames after it takes it. Derived requirement (not measured): at
  least the last frame handed out and the one before it are never written by the decoder; how
  many frames are kept and when a buffer is reused is implementer's choice, bounded by the
  title's buffer count.

## 11. The audio chunk (GetAudioData)

- Signed 16-bit PCM, channels interleaved, at the stream's own sample rate and channel count (no
  resampling, no remix; FFmpeg fact: `swr_alloc_set_opts2` with `AV_SAMPLE_FMT_S16` and the same
  layout and rate, then `swr_convert`).
- `FrameInfo`: `data` the chunk; `timestamp` ms of its first sample; Details audio
  `channel_count`, `sample_rate`, `size` in **bytes** (`samples x channels x 2`), `language_code`.
- A chunk holds at most 1,024 samples per channel (the reference player's chunk, so a title that
  sized its own buffers by what it saw keeps working; smaller is allowed). The buffers come from
  the title's `allocate` / `deallocate`. A chunk stays intact at least until the next
  GetAudioData call of that player.
- The test needs at least 0.9 s of samples (43,200 at 48 kHz) from the 1 s clip, and none when the
  audio stream is disabled.

## 12. Threads, callbacks and reentrancy

- The title's event callback runs on a thread of the player (title-kind, section 2). From inside
  it, titles call back into the library: title D calls `EnableStream` on a player from its
  callback and works with several players (one Closed, another Started with SetLooping(1)) around
  it (`TODO/part3-title-d.md`, run `f1`: a SIGSEGV in title code on Ariel's "AvPlayer control"
  thread right after that EnableStream, not repeated in runs `c2`/`f2`: an open race). So every
  export must be callable from inside the callback without deadlock, including `Start`, `Stop`
  and `Close` of the same player; a Close from inside the callback frees the player only after the
  callback returns.
- Calls may come from any title thread at the same time as the player's own threads run; each
  export is thread-safe against the others on the same player.
- The allocators and file callbacks may be called from the player's threads; they must not be
  called from a thread that is not title-kind, nor after Close returns.

## 13. How the titles use it

- **Title A** (20 imports, `sdk/PROPOSAL-avplayer.md`): first call SetLogCallback while loading
  its first level; AddSourceEx (type 1, `.mp4`) of H.264 1920x1080 (one 1916x1080) 30 / 60 fps
  files, two with AAC 48 kHz stereo; GetStreamInfoEx, EnableStream, Start, GetVideoDataEx,
  GetAudioData, IsActive, Close, among the rest.
- **Title D**: AddSource of `ui/media/titleview_01.._04` (H.264 3840x2160 30 fps) through its
  file callbacks; Start, Pause, JumpToTime, Stop around its menu; SetLooping(1); two players at
  once (`TODO/part3-title-d.md`, `docs/BOARD-FACTS/sound-titles-image.md`).
- **Title F** (run `run-20261208-screen1`): two players by InitEx (buffers 16 and 9, `this_size`
  0x230, auto start 0, its own file and event callbacks), PostInit on each, AddSource of a
  cutscene `.mp4` under `/app0/data/audio_video/video/`, SetLooping(0), StreamCount, then for each
  stream GetStreamInfo into a 32-byte stack record (type at +0; video width/height as one 8-byte
  load at +8, duration at +24 x 1000; audio channels u16 at +8, rate at +12; other types skipped),
  then EnableStream or DisableStream by its own flags (`research/libSceAvPlayer-spec.md`, "Where
  title F meets it").

## 14. The test as requirements (`system/test_avplayer.c`, 124 checks)

Run as `test_avplayer DIR` (all parts), `test_avplayer DIR addsource`, `test_avplayer DIR
streaminfo`; `DIR` holds the clips the Makefile makes with FFmpeg (`avplayer_clip.mp4`: 1 s red
320x180 30 fps H.264 by libopenh264 + 440 Hz mono AAC 48 kHz; `avplayer_clip2.mp4`: the same with
a second audio stream). Every check above section names is one of its checks; in addition:

- The main part: SetLogCallback OK; bandwidth OK before a source and OPERATION_FAILED after; 2
  streams with the values of section 7; Ready, Play, Stop events; 28..31 red frames with rising
  timestamps; at least 43,200 samples; IsActive false at the end; Close OK and **every buffer
  freed** (allocations and frees balance).
- **One check is tied to the old design**: "texture buffers asked for (4 + 4 decode-ahead)" expects
  exactly 8 calls to `allocate_texture` for a title count of 4. The number of buffers is
  implementer's choice (section 10); this check must be restated design-neutrally in the rewrite
  (for example: at least the title's count, and all of them freed), with a note in the commit.
- The file-callback part: a player with the four file callbacks opens the clip through them
  (Ready, 2 streams) and its file is closed at Close.
- ChangeStream on the two-audio clip (3 streams): before Start a switch of audio 1 -> 2 is OK; a
  second identical call OPERATION_FAILED (`from` no longer enabled); audio -> video
  OPERATION_FAILED; after Start, the same stream to itself OK; a real switch stops the run.
- AddSource part (22 checks) and GetStreamInfo / DisableStream part (48 checks) as in sections 6
  and 7, including: both streams disabled, Start OPERATION_FAILED; audio disabled, video plays and
  no audio chunk comes; DisableStream after Start OPERATION_FAILED; the 8 bytes after the 32-byte
  record untouched and its reserved word zero; nothing opened for a rejected name.

## 15. Left to the implementer

The player's internal design as a whole: thread layout and count, queues and their limits, how
far to decode ahead, the presentation clock and its synchronisation with the audio taken, the
tolerances for "due" and for skipping late frames, the number of video and audio buffers
allocated (from the title's count) and the retention of handed-out frames beyond the minimum of
section 10, how the end of the file is detected and how fast, whether undrained audio holds the
end, what `demux_video_buffer_size` does, whether the log callback is ever called, the log
format, and the order of operations inside Start, Stop and Close as long as section 6's results
and section 8's event order hold.

## 16. Open

- The console's own answers to every call above (no PS5 module read; title A's intro video is the
  run that would show them).
- `.m3d` versus `.webm` in the type detection (section 7).
- Hardware decode on the chip's VCN (VA-API failed on the board, 2026-11-08), a research item.
- Title D's SIGSEGV on the event thread (section 12).
