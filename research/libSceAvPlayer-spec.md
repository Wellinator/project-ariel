# libSceAvPlayer: the title's video player

Status: implemented 2026-11-08 (`system/libs/avplayer.c`, `sdk/PROPOSAL-avplayer.md` option A),
CPU test `system/test_avplayer` (195 checks since 2026-12-26; 167 from the clean-room rewrite's review, 2026-12-08; 124 before it; 76 from 2026-11-25; 54 before). Evidence level 3: AnyPS5 6c1efc7's player, which plays
titles' videos; nothing here is read from the PS5's own module. Rank 6 (one emulator alone,
`docs/PS5-ALIGNMENT.md`; level and rank corrected 2026-11-13, C5) for every answer here; open:
a console's answers to the same calls (title A's intro video is the run that reaches them).
Kyty 4733b7e registers seven of the
NIDs (`source/emulator/src/Libs/LibAudio.cpp:76-85`) with no player behind them.

**Clean-room rewrite (done 2026-12-08).** The old `avplayer.c` translated a GPL-2.0 player; it
was removed and `system/libs/avplayer.c` was rewritten clean-room on 2026-12-08 from
[`libSceAvPlayer-spec/behaviour.md`](libSceAvPlayer-spec/behaviour.md) alone (spec commit
of 2026-12-08), by an implementer who read neither AnyPS5 nor the old file. Its own design is described
in the file's header comment. **This file's sections "The calls", "The frame and the clock" and
"Ariel's differences" are historical**: they describe AnyPS5's design and the old translation,
not the current code; the behaviour the code follows is `behaviour.md`. Known limit of the new
code: a channel count or sample rate that changes in the middle of the audio ends playback (as a
decode failure, `behaviour.md` 8); no title has shown one.

## Where title A meets it

Title A imports 20 functions (`tools/ps5scan imports eboot.bin`) and stops at the first,
`sceAvPlayerSetLogCallback`, while loading its first level (`20261108-171620-system-kms`). Its
`Media/StreamingAssets` holds 27 `.mp4`: H.264 1920x1080 (one 1916x1080), 30 or 60 fps, two
with AAC 48 kHz stereo (`ffprobe`, local).

## The calls (AnyPS5 `libSceAvPlayer/Export.cpp`, `src/Player.cpp`)

| NID | Call | What Ariel does |
|---|---|---|
| `eBTreZ84JFY` | `int SetLogCallback(void *cb, void *user)` | Recorded, OK (Export.cpp:188-191). Ariel's own `[avplayer]` lines stay in the run log |
| `o9eWRkSL+M4` | `int InitEx(const InitDataEx *, Handle *out)` | A player and its controller thread. PS5 layout when `this_size >= 0x230`: auto start byte at 0x74, frame buffer count (int32) at 0x228 (Export.cpp:31-33, 137-144); 2..16 buffers. Without the title's four allocators: a stop (AnyPS5 falls back to its guest heap) |
| `HD1YKVU26-M` | `int PostInit(h, const PostInitData *)` | Keeps `demux_video_buffer_size` (the demuxer's video queue limit in bytes; 0 = 30 packets) |
| `KMcEa+rHsIo` | `int AddSource(h, const char *filename)` | Added 2026-11-25 for title D (AnyPS5 5e58891 `Export.cpp:89-92`): a null player or name INVALID_PARAMS; then the same path as AddSourceEx with source type 0 (unknown), whose type is found from the name (`Player.cpp:51-63`): for a URI the part before `?` or `#`, the last extension up to a `/`, case-insensitive; `.mp4 .m4v .m3d .m4a .mov` = 1 (MP4), `.m3u8` = 8 (HLS, a named stop, for AddSourceEx with type 8 too), else 0. An empty name OPERATION_FAILED; a second source OPERATION_FAILED (`Player.cpp:198-224`). The name is passed whole (no length limit) |
| `x8uvuFOPZhU` | `int AddSourceEx(h, uint32 uri_type, const SourceDetails *)` | `uri_type` must be 0. A URI longer than 65,536 bytes is INVALID_PARAMS (`MaxSourceUriLength`, 5e58891 `Export.cpp:94-103`; until 2026-11-25 Ariel cut it at 4,095). Opens the file (through the title's file callbacks when all four are given, else `/app0` on the host); the supported streams (H.264, HEVC, AAC, VP9, Opus) listed; Ready event, or the auto start. No stream: warning `NOT_SUPPORTED`. A network URI stops the run |
| `hdTyRzCXQeQ` | `int StreamCount(h)` | The supported streams |
| `d8FcbzfAdQw` | `int GetStreamInfo(h, i, StreamInfo *)` | Added 2026-12-08 for title F (AnyPS5 1891347 `Export.cpp:156-170`, `Player.cpp:266-271`): the 32-byte record below, written whole and nothing past it; the same data as the Ex form (type 2 for audio, width and height aligned to 16, duration in ms), without the Ex form's pitch, crops, depths and frame rate. A null player or record INVALID_PARAMS; no source or an index past the streams OPERATION_FAILED |
| `ctTAcF5DiKQ` | `int GetStreamInfoEx(h, i, StreamInfoEx *)` | Video: width and height aligned to 16, pitch aligned to 256, crops, 8-bit, full range flag, frame rate; audio: type **2**, channels, rate. `this_size` kept as the caller set it (Player.cpp:240-248) |
| `ODJK2sn9w4A` | `int EnableStream(h, i)` | Before Start only |
| `BOVKAzRmuTQ` | `int DisableStream(h, i)` | Added 2026-12-08 for title F (1891347 `Export.cpp:131-134`, `Player.cpp:294-298`, `Source.cpp:258-264`): a null player INVALID_PARAMS; no source, an index past the streams or a started source OPERATION_FAILED; else the stream, if it is the video's or the audio's, is no longer decoded (one not enabled: OK, nothing changes). With both disabled, Start answers OPERATION_FAILED (`Source.cpp:293`) |
| `buMCiJftcfw` | `int ChangeStream(h, from, to)` | Before Start; a change while playing stops the run, named (AnyPS5 switches decoders, Ariel does not yet; until 2026-11-13 it answered OPERATION_FAILED, a code no source gives: C5) |
| `ET4Gr-Uu07s` | `int Start(h)` | Decoders, buffers from the title (`num_output_video_framebuffers` NV12 textures + 4 decode-ahead; `2 x` audio buffers of 8 x 1024 x 2 bytes), the demux and decode threads; Play event |
| `ZC17w3vB5Lo` | `int Stop(h)` | Threads joined, buffers given back; Stop event |
| `9y5v+fGN4Wk` / `w5moABNwnRY` | `Pause` / `Resume` | The clock held / restarted; Pause / Play events |
| `XC9wM+xULz8` | `int JumpToTime(h, ms)` | Before Start: the start position; playing: a seek, a new epoch, warning `JUMP_COMPLETE` |
| `OVths0xGfho` | `int SetLooping(h, bool)` | At the end the demuxer seeks to 0 with a new epoch; warning `LOOPING_BACK` when its first frame is shown |
| `k-q+xOxdc3E` | `int SetAvSyncMode(h, mode)` | 0 default (frames on the clock), 1 none (12 decode-ahead buffers); others INVALID_PARAMS |
| `N6Oy-EjduiY` | `int SetAvailableBandwidth(h, start, min, max)` | OK before a source, OPERATION_FAILED after (Player.cpp:346-349) |
| `UbQoYawOsfY` | `bool IsActive(h)` | Playing or paused and the source not finished |
| `JdksQu8pNdQ` | `bool GetVideoDataEx(h, FrameInfoEx *)` | The frame due on the presentation clock (below), or false |
| `Wnp1OVcrZgk` | `bool GetAudioData(h, FrameInfo *)` | The next S16 interleaved chunk (up to 1024 samples), or false |
| `NkJwDzKmIlw` | `int Close(h)` | Everything freed; from the event callback (the controller's thread) the controller frees the player when it returns |

Errors (AnyPS5 `include/AvPlayer.hpp:16-21`): INVALID_PARAMS 0x806A0001, OPERATION_FAILED
0x806A0002, NO_MEMORY 0x806A0003, NOT_SUPPORTED 0x806A0004; warnings LOOPING_BACK 0x806A00A1,
JUMP_COMPLETE 0x806A00A3. Events: Stop 1, Ready 2, Play 3, Pause 4, warning 0x20 (its code behind
the data pointer); the callback is `(object, event id, 0, data)`.

## Structures (AnyPS5 `core/libs/SceTypes.hpp:698-910`, checked by `_Static_assert`)

- `FrameInfo` 40 bytes: `data` +0, `timestamp` (ms) +16, details +24 (audio: channels u16, rate
  u32 +4, size u32 +8, language +12).
- `FrameInfoEx` 104 bytes: `data` +0, `timestamp` +16, details +24; video details 80 bytes: width,
  height, aspect (float), language, framerate, crop left/right/top/bottom, **pitch +36**, luma /
  chroma bit depth, full range, `frame_rate` (double) +48.
- `StreamInfo` 32 bytes (`SceTypes.hpp:742-748`): `type` u32 +0 (video 1, audio 2), reserved 4,
  details +8 (the 16-byte union of `FrameInfo`: video width u32 +8, height u32 +12, aspect float
  +16, language +20; audio channels u16 +8, rate u32 +12, size u32 +16 (0), language +20),
  `duration` u64 (ms) +24. The Ex form puts `this_size` first and an 80-byte union, so its type is
  at +8 and its duration at +96. shadPS4 4788f0b / 8317cf4 (`avplayer.h:93-99`, the PS4 module) adds
  a `start_time` u64 at +32 (40 bytes); title F's caller has room for 32 only (below), so the
  PS5's record is AnyPS5's.
- `StreamInfoEx` 104 bytes: `this_size` +0, `type` +8, details +16, `duration` (ms) +96.
- `InitDataEx`: `this_size` +0, memory allocators +8 (object, allocate, deallocate,
  allocate_texture, deallocate_texture; `(object, alignment, size)`), file callbacks +0x30
  (object, open(path), close, read_offset(buf, offset, len), size), event callback +0x58, default
  language +0x68, debug level +0x70; on the PS5 auto start +0x74 and the buffer count +0x228.
- `SourceDetails`: URI `{name, length}` +0, `source_type` +0x50 (1 = MP4).

## The frame and the clock (AnyPS5 `src/Source.cpp`)

- A video frame is NV12 in one title texture buffer: luma `pitch x height16`, then chroma
  `pitch x height16 / 2` right after it; rows past the picture repeat its last row
  (Source.cpp:1014-1026). `pitch = align(width, 256)`, `height16 = align(height, 16)`.
- The presentation clock starts at the first frame's timestamp of an epoch; with audio it is
  rebased on each chunk taken (when it is the first, a new epoch, or more than 50 ms off), so the
  title's audio pull rate paces the video (Source.cpp:532-583). A frame is handed out when its
  timestamp is within 0.75 frame of the clock; later frames already due replace it.
- Up to `buffers - 3` handed-out frames stay untouched by the decoder (the title may still be
  sampling them).

## Ariel's differences

- The decode runs on the CPU (the board's FFmpeg 8.1.3); the PS5 decodes in hardware. What the
  title sees is the same frames and events.
- The controller polls for the end of the file every millisecond (AnyPS5 every 5 us).
- Left out until a title reaches them: HTTP / HLS sources, trick speeds other than 100 (a named stop), `ChangeStream` while
  playing (it stops the run), the allocator fallback.

## Where title I meets it

Title I makes its player with `sceAvPlayerInit` and imports `sceAvPlayerSetTrickSpeed`: both, their
sources and what the title does with the player are in
[`libSceAvPlayer-spec/init-trickspeed.md`](libSceAvPlayer-spec/init-trickspeed.md) (2026-12-26).

## Where title F meets it

Title F (2026-12-08, the author's screen run `run-20261208-screen1`, thread "AvPlayer control")
makes two players with InitEx (16 and 9 video buffers, `this_size` 0x230, auto start 0, its own
file and event callbacks), PostInit on each, then on the first AddSource of a cutscene `.mp4`
under `/app0/data/audio_video/video/`, SetLooping(0), StreamCount, and stopped at GetStreamInfo
(`eboot.bin+0x6e46af3`). Its call site, read from the executable (a 0x500-byte window, not kept):

- the record is at `rbp-0x50` and the function's stack guard at `rbp-0x30`: 32 bytes, so a
  40-byte (PS4) record would overwrite the guard;
- for each stream it reads the type at +0; type 1 (video): width and height as one 8-byte load at
  +8, the duration at +24 times 1000; type 2 (audio): channels (u16) at +8 and rate at +12; other
  types are skipped;
- then, by its own flags, EnableStream or DisableStream of that stream (the PLT slots of
  `eboot.bin+0xa6fcf40..70` resolve through the title's relocations to StreamCount, DisableStream,
  GetStreamInfo, EnableStream): DisableStream is its next call.

The cutscene, as the run's log describes it (Ariel's own lines; the file is not in the local copy,
so no `ffprobe`): 2 streams, audio first (2 channels, 48 kHz), then video 3840x2160 at 29.97 fps,
4,972 ms. Both codecs are among those Ariel opens (the log lists only supported streams); which
ones is not recorded. A 2160p stream is the largest Ariel's CPU decode has met (title A's are
1080p): whether it keeps up on the board is open until a run shows it.

## Test

`system/test_avplayer` (CPU, `make check`): a 1 s red 320x180 30 fps H.264 + 440 Hz AAC clip made at
build time. PS5-layout InitEx; Ready / Play / Stop in order; 30 of 30 frames, timestamps rising,
the centre Y/Cb/Cr of every frame within 4 of BT.601 red (81, 90, 240; largest difference seen 0);
48,128 samples; 4 texture buffers asked for (the title's count; since the clean-room rewrite, 8
before) and every buffer freed at Close; the file callbacks.
Control: the chroma read at `width x height` (a wrong pitch) is off by 240 and fails the check.
A second clip with two audio streams (440 and 880 Hz): `ChangeStream` switches the audio before
Start and stops the run while playing; against the code before C5 that check fails (it answered
OPERATION_FAILED).
AddSource (2026-11-25, 22 checks, `test_avplayer DIR addsource` alone): the null and empty cases, the
clip through the title's file callbacks (Ready, 2 streams, closed at Close), a second source, and
the HLS stop for `.m3u8`, `.M3U8`, a URI's `.m3u8?...` and AddSourceEx type 8. Controls
`AVPLAYER_SOURCE_MUTATION` 1 (a case-sensitive extension) and 2 (a URI's query kept) each fail one
check; `make check` requires both to fail. The name lengths (AddSource 5,000 characters whole; AddSourceEx 65,537 INVALID_PARAMS,
65,536 opened whole): the code before the fix fails 4 of them (cut at 4,095).
GetStreamInfo and DisableStream (2026-12-08, 48 checks, `test_avplayer DIR streaminfo` alone): the
null, no-source and out-of-range answers; each record against the Ex form's (type, duration,
width), the video 320x192 and the audio type 2, 1 channel, 48 kHz, size 0, at their offsets;
the 8 bytes after the record untouched and its reserved word zero; both streams disabled, Start
OPERATION_FAILED; the audio disabled, 30 video frames and no audio chunk; DisableStream after Start
OPERATION_FAILED. Controls `AVPLAYER_STREAM_MUTATION` 1 (shadPS4's 40-byte record: 2 bad, the
bytes past the record written) and 2 (shadPS4's DisableStream, OK with nothing disabled: 2 bad,
Start succeeds and 47 audio chunks come); `make check` requires both to fail.
Playback control (2026-12-08, the clean-room rewrite's review, 43 checks, `test_avplayer DIR play`
alone): Pause holds (no frame in 300 ms) and Resume continues from the held frame (10 + 20 frames,
the next at 333 ms after 300); JumpToTime 600 while playing gives JUMP_COMPLETE and 12 frames from
600 ms; looping gives LOOPING_BACK and a second pass of 30 frames from 0 ms, also after a
JumpToTime 500 given before Start (first pass 15 frames from 500 ms); a Start after Stop begins at
0; auto start gives Play without Ready and 30 frames; Close from inside the Play callback frees every
buffer, no event after it; a mark written into each frame handed out stays in the last two.
Controls `AVPLAYER_PLAY_MUTATION` 1 (a looping pass's length counted from where it began: the second
pass 19 frames from 333 ms), 2 (the start position kept for every Start: the Start after Stop at
500 ms) and 3 (only the last frame kept: 232 marks lost); `make check` requires all three to fail.
