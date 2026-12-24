# Proposal: libSceAvPlayer, the title's video player (2026-11-08)

Status: **approved 2026-11-08 (the author: "prossiga com a opção A"), implemented the same day.**
`docker/Dockerfile` installs `ffmpeg-free-devel` (libavcodec 62.28.103, the board's version);
`system/libs/avplayer.c` (the 20 calls, `research/libSceAvPlayer-spec.md`); CPU test
`system/test_avplayer` 40 checks (30 of 30 frames, red within 4, the control seen); run-a headless
links the board's FFmpeg and runs as before (`20261108-173708-system`). The screen run waits for the
author. **2026-12-08 (the author): the implementation is no longer AnyPS5's player in C.** The
translation of that GPL-2.0 player was removed and `system/libs/avplayer.c` rewritten clean-room
from `research/libSceAvPlayer-spec/behaviour.md` (facts only, spec commit of 2026-12-08) with a design of
its own; option A's decision (software decode with FFmpeg, the same frames and events) stands, the
row "A" below records the 2026-11-08 plan. Not an SDK header change, but a new
library that brings the system's first outside dependency (a video decoder) and a design choice
(how the decode is done), so it is proposed first.

## Why

Title A's play run `20261108-171620-system-kms` (direct memory in GTT: the menu at ~60 fps) goes
past the menu, the save and an instruction screen, then stops in the first level's load at
`sceAvPlayerSetLogCallback` (`eboot.bin+0x15c8cbb`). The screen stays on the last frame because
the run ends at the trap. Title A imports 20 functions of libSceAvPlayer (`tools/ps5scan
imports`), and its `Media/StreamingAssets` holds 27 `.mp4` files.

## Facts

| Fact | Level, source |
|---|---|
| Title A's videos: 26 H.264 1920x1080 (one 1916x1080), 22 at 30 fps and 3 at 60 fps with no audio, 2 with AAC 48 kHz stereo | 1, `ffprobe` on the dump (local; the files stay in `private/`) |
| The 20 imports: InitEx, PostInit, SetLogCallback, AddSourceEx, StreamCount, GetStreamInfoEx, EnableStream, ChangeStream, Start, Stop, Pause, Resume, JumpToTime, SetLooping, SetAvSyncMode, SetAvailableBandwidth, IsActive, GetVideoDataEx, GetAudioData, Close | 1, `system/libs/nid_names.tsv` (ps5scan names) |
| AnyPS5's player: a controller thread delivering the state events (Stop 1, Ready 2, Play 3, Pause 4, warning 0x20) to the title's event callback; a demux thread and a decode thread per stream over libavformat / libavcodec (software); video converted to NV12, pitch aligned to 256, height to 16, in buffers from the title's own allocator (`AvPlayerMemAllocator`), audio as PCM; errors 0x806A0001-4 | 2, AnyPS5 6c1efc7 `libSceAvPlayer/include/AvPlayer.hpp:14-60`, `src/Player.cpp:73-108`, `src/Source.cpp:32-33, 646-660, 1007-1041`, `Export.cpp:44-218` |
| The board has FFmpeg 8.1.3 (`libavcodec.so.62`, `libavformat.so.62`) with the native `h264` and `aac` decoders | 1, read over ssh 2026-11-08 (`rpm -qf`, `ffmpeg -decoders`) |
| VA-API on the board: `radeonsi_drv_video.so` init failed (no display server; the DRM form not tried); whether this chip's VCN decodes is not known | 1 (the failure) / **not known** (VCN) |
| The build image `ariel-dev:f44` has no FFmpeg headers | 1, `pkg-config` in the image |
| The PS5 decodes video in hardware; what a title sees is the library's frames and events, not the decoder | level 3, common knowledge |

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The player as AnyPS5 makes it, in C**: `system/libs/avplayer.c`, the same threads, events, NV12 frames in the title's allocator memory and PCM audio, decoding with the board's libavformat / libavcodec in software (8 Zen 2 cores; 1080p30 H.264 needs about one). The image gets `ffmpeg-free-devel` (headers, the same `.so.62` ABI) | The title plays its videos as on the console; the behaviour a title sees follows a reference (level 2); no guess | The largest library so far (AnyPS5: ~1,700 lines of C++); the first runtime dependency outside libdrm; CPU decode while a level loads |
| B | **A player with nothing to play**: every call answers OK, AddSource finds the file, the streams are reported, and Start ends at once (event Stop, IsActive false, no frames) | A day's work; the title goes on at once | Not what the console does; a title that waits for a frame or the video's length may hang or misbehave; the videos are not seen |
| C | A with the decode on the chip's VCN (VA-API) | Closest to the PS5's hardware decode | VA-API fails today and VCN on this chip is not known: a research item, not a step |

## Plan for A

1. The image: `ffmpeg-free-devel` in `docker/Dockerfile`; `ariel-run` links libavformat,
   libavcodec, libswscale, libswresample (the board's `.so.62`).
2. `research/libSceAvPlayer-spec.md`: the 20 calls, their structures with offsets (AnyPS5
   `Api.hpp`, cross-checked with Kyty where it has them), the events and errors.
3. `system/libs/avplayer.c`: init / sources / streams / start-stop-pause / frames / audio / close;
   SetLogCallback recorded (Ariel's own log lines stay in the run log).
4. `system/test_avplayer` (CPU, no board): a short H.264 + AAC clip made by FFmpeg at build time
   (no title data): events in order, the frame count and timestamps, NV12 planes of a known
   pattern; the control a frame with a wrong pitch.
5. run-a (gfx-ok), then run-a-play by the author: the video on the screen and the next trap.

## To decide

1. Option A (the real player, software decode), or B (an empty player now, A later)?
