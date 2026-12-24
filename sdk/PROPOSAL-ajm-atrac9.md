# Proposal: libSceAjm's ATRAC9 decoder (2026-12-08)

Status: **approved 2026-12-08 (the author: "Prossiga", the recommended options: B, a job decodes
as many whole frames as its input and room allow, synthetic streams only unless the author adds
title audio to `private/`). Built 2026-12-08** ("Concretely" at the end); the board run is
pending. **2026-12-08: `ajm.c` rewritten clean-room** from `research/libSceAjm-spec/behaviour.md`
and `behaviour-codecs.md` (commit of 2026-12-08), the old file removed unread: the decisions above
stand; "Concretely" below names the old file's functions (`job_log`, `gapless_take`, `job_input`),
which are gone, and a refused frame now consumes the rest of its superframe. **2026-12-11: block
configurations 6/7 through option C (vgmstream's decoder) for those two only, approved by the
author ("prossiga com a recomendação"), title F track**; LibAtrac9 (B) keeps every other config.
Not an SDK header change: behaviour
inside `system/libs/ajm.c`, proposed first because it brings code from outside the project (or
changes the system image's FFmpeg), and which decoder to take is the author's choice
(`sdk/PROPOSAL-avplayer.md` brought FFmpeg in the same way). Track: title F (the libSceAjm claim
moved to it on 2026-12-08, `private/coverage/claims.tsv`).

## Why

Title F's run `private/games/titleF-logs/run-20261208-fourteenth.log` stops in its sound
engine's thread "AK::EventManager" (Wwise) at the first batch it starts:
`sceAjmBatchStart: an initialize job for codec 1: only Opus (24) is decoded`. Codec 1 is ATRAC9,
Sony's own audio codec; Ariel decodes only Opus so far (`research/libSceAjm-spec.md`, "Not decoded
yet"). Title D's Wwise registers ATRAC9 too, so the same decoder serves both.

## What title F does (its run and its executable)

Sources of level 3 below: AnyPS5 `1891347` (`core/libs/prx/libSceAjm.native/src/Ajm.cpp` and its
note `docs/dev/debt/libSceAjm.native.md`) and shadPS4 `8317cf4` (`src/core/libraries/ajm/`), both
GPL: facts only, no code or tables (`private/references/README.txt`).

| Fact | Level, source |
|---|---|
| 18 libSceAjm imports: Initialize, Finalize, ModuleRegister, ModuleUnregister, InstanceCreate, InstanceDestroy, BatchInitialize, BatchJobInitialize, BatchJobClearContext, BatchJobSetGaplessDecode, BatchJobSetResampleParametersEx, BatchJobGetResampleInfo, BatchJobDecode, BatchJobDecodeSplit, BatchStart, BatchWait, BatchCancel, BatchErrorDump. All 18 are in `system/libs/ajm.c` today. No GetCodecInfo, GetInfo, JobControl or RunSplit: the title cannot ask for the format, codec-info or multiple-frames sidebands through Ariel's builders | 1, `tools/ps5scan` imports of the title's `eboot.bin` named with `system/libs/nid_names.tsv` |
| Two users. Context 1 (`sceAjmInitialize(0, ..)`, log line 929), set up next to the title's own "AudioDecodeThread": registers codecs 1 and 24, creates **40 ATRAC9 instances, flags `0x8`** (lines 957-996); it starts no batch before the stop | 1, the run log |
| Context 2 (`sceAjmInitialize(0x300000000, ..)`, line 1652), Wwise (a path string `wwise_v2021.1` in the executable): registers 1, 24 and 14, as title D's Wwise; `sceAjmBatchInitialize(buffer, 0x708, info)` | 1, the run log; the executable's strings |
| The stopping batch (lines 5471-5479): one ATRAC9 instance, flags **`0x1008`**, number `0x4029`; jobs Initialize with **8 parameter bytes**, ClearContext, SetGaplessDecode (a record, reset 0), SetResampleParametersEx(ratio 1, change 0, flags 0), **DecodeSplit with 1 input and 1 output buffer**, GetResampleInfo; `sceAjmBatchStart(2, info, 0x28, error, batch)`. The same job order as title D's Wwise builder (`research/libSceAjm-spec.md`, "Batches") | 1, the run log |
| **Not in the log**: the 4 config bytes, the gapless numbers, the input and output sizes and the result sizes (the call log prints pointers). Step 1 below logs them on the first jobs of each instance | - |
| Flags `0x8` / `0x1008`: bits 7-9 are 0, PCM S16 (AnyPS5 `Ajm.cpp:661-662`). Bits 3-6 are 1: shadPS4's PS4 layout names them the channel count (`ajm.h:192-201`: version 3 bits, channels 4, format 3, gapless loop 1), AnyPS5's `InstanceChannels` reads them so (`Ajm.cpp:1494-1496`, used by its AAC path); title D's note read the low bits as `channels & 0x7f`. Bit 12: no source. For ATRAC9 every source takes the channel count from the config data, so the decode does not depend on this reading | 3 (shadPS4 8317cf4, AnyPS5 1891347) |

## The ATRAC9 jobs (what a title sees)

| Fact | Level, source |
|---|---|
| On the PS5 the codecs run on the AJM audio processor; a title sees only the jobs' results (result word, sidebands, PCM in its buffers) | 3, `research/libSceAjm-spec.md`, "The model" |
| Initialize parameters for ATRAC9: `{u8 config_data[4], u32 reserved}`, 8 bytes | 3, shadPS4 `ajm.h:157-160`; AnyPS5's note line 26 (8 bytes, as one title passes them); title F passes 8 (above) |
| The config data: byte 0 `0xFE`; then 4 bits sample-rate index, 3 bits block (channel) configuration 0..5, 1 verification bit 0, 11 bits frame bytes - 1, 2 bits superframe index (1 << index frames per superframe) | 3, FFmpeg 8.1.3 `libavcodec/atrac9dec.c:916-964`; LibAtrac9 `decinit.c` |
| A superframe is a fixed number of bytes holding 1, 2 or 4 frames of their own sizes back to back, then padding; a decoder reports the bytes each frame took | 3, vgmstream `src/coding/libs/atrac9_dec.c:26-29` (7c520e8); AnyPS5 `Ajm.cpp:853-858` |
| Channel configurations 6 and 7 (mono and dual mono "vibration", ATRAC9 v3.03) and a config whose byte 0 is `0x30` (discrete multichannel) exist; AnyPS5 decodes 6/7 with vgmstream's decoder and splits `0x30` into mono LibAtrac9 decoders | 3, AnyPS5 `Ajm.cpp:340-425`, its note line 16; vgmstream `atrac9_dec.c:17-21` |
| The run job's result bits (`0x8` partial input, `0x10` not enough room, `0x2` invalid data) and the stream sideband `{s32 consumed, s32 written, u64 decoded samples}` are the codec-neutral ones Ariel's Opus path already writes | 3, AnyPS5 `Ajm.cpp:47-51, 94-98, 800-832`; `system/libs/ajm.c` `write_run` |
| What a PS4 answered for a title's ATRAC9 stream, its jobs made by Sony's builders: bit `0x8` tells that no input remains, `0x10` that no output space remains, so **every Wwise run job ended with `0x18`**, both at once; a superframe is decoded only once wholly present | 3, AnyPS5's note line 37; `Ajm.cpp:848-873` |
| The same probe: a run job without `RUN_MULTIPLE_FRAMES` decoded **one frame** on the PS4; AnyPS5 still decodes the whole input for a job from the PS5 builders, because one title's FMOD needs it; **no PS5 measurement says which is right there** | 3, AnyPS5's note line 38, `Ajm.cpp:907` |
| Gapless on a **PS5** (firmware 13.590.001; the stream: stereo, 48 kHz, superframes of 384 bytes): reaching the total does not end a run. The samples written are exactly `total`, all input is still consumed, and nothing more comes out before a SetGaplessDecode with reset | 3 (a console's measurement, reported by AnyPS5), its note line 52 |
| The format sideband's bitrate is superframe bytes * 8 * rate / samples per superframe (168000 on a PS4 at 48 kHz, where a superframe was 448 bytes and held four frames, 256 samples each); the codec-info sideband is `{superframe size, frames in superframe, next frame size, frame samples}` | 3, AnyPS5's note lines 17, 19; shadPS4 `ajm_at9.h:23-28`. Title F cannot ask for either (imports above) |
| LibAtrac9 against a PS4: on a title's stream no sample is more than 4 LSB off and 83.5% are equal; a made-up silent superframe is decoded whole by LibAtrac9, but ends on the console after three frames (`CODEC_ERROR | FATAL`, internal -577) | 3, AnyPS5's note line 38 |

## The decoders

| Fact | Level, source |
|---|---|
| The dev image's FFmpeg (Fedora `ffmpeg-free` / `libavcodec-free` 8.1.3-3.fc44) has **no `atrac9` decoder** (`ffmpeg -decoders` lists atrac1, atrac3, atrac3al, atrac3plus, atrac3plusal; `nm -D libavcodec.so.62` has no atrac9 symbol) | 1, read in `ariel-dev:f44` 2026-12-08 |
| The system image's FFmpeg 8.1.3 enables only `h264,hevc,vp9,aac,opus` decoders (`os/br2-external/package/ariel-ffmpeg/ariel-ffmpeg.mk`, `--disable-everything`): **no `atrac9`**. The board itself could not be read on 2026-12-08 (ssh timed out: offline); the board boots that image since 2026-11-25 | 1 (the package file) / **not read on the board** |
| FFmpeg's `atrac9` (LGPL-2.1+): 12 bytes of extradata (a version word, then the config); a packet is a whole superframe: it decodes `min(size / average frame size, frames)` frames and **returns the superframe's size, not each frame's**; float planar output; refuses block configurations 6/7, the `0x30` header and an odd superframe index (2-frame superframes) | 3, FFmpeg n8.1.3 `libavcodec/atrac9dec.c:792-820, 911-964` |
| **LibAtrac9** (Alex Barney, MIT), C, upstream `efca2e3` (2025-03-14): `Atrac9GetHandle`, `Atrac9InitDecoder(handle, config[4])`, `Atrac9Decode(handle, in, short *pcm, int *bytes used)`, `Atrac9GetCodecInfo` (channels, rate, superframe size, frames per superframe, frame samples), `Atrac9ReleaseHandle`; S16 only, no input size | 1 for the code read (GitHub, 2026-12-08) |
| Its fork **`shadps4-emu/ext-LibAtrac9` `946e05a`** (2026-07-19, MIT, 8 commits ahead): `Atrac9Decode(handle, in, in size, short *, bytes used, non-interleaved)`, `Atrac9DecodeS32`, `Atrac9DecodeF32`, "Prevent bitstream overruns". The decoder shadPS4 and AnyPS5 both link. `C/src`: 28 files, 132 KB (71 KB of it Huffman tables) | 1 for the code read (GitHub API, 2026-12-08) |
| AnyPS5 patches LibAtrac9 at build time for bounds and undefined behaviour: the gradient end unit bound (`>= 48` to `> 31`), a config whose block configuration is above 5, `BitReverse32` with a zero count (shift by 32), `SignExtend32`'s signed left shift | 3, AnyPS5 `PatchLibAtrac9.cmake` (GPL: these facts only; Ariel writes its own fixes and tests) |
| **vgmstream's `atrac9_dec`** (ISC-style licence): "reversed from libSceSnds (v1.07)", frame by frame with the bytes used, vibration modes included; float, float +-1 or PCM16 out; `atrac9_dec.c` + `atrac9_internal.c/.h` + a 153 KB data header + vgmstream's bit reader, 229 KB; no console comparison found | 1 for the code read (vgmstream `7c520e8`) |
| No ATRAC9 encoder is open source (FFmpeg has none; LibAtrac9 and vgmstream decode only) | 1, the three trees |

## Options

| | Model | Closeness to the PS5 | Cost |
|---|---|---|---|
| A | **FFmpeg's `atrac9`**, the library Ariel already links: enable it in `ariel-ffmpeg.mk`; the dev image needs an FFmpeg with it (Fedora's has none: build 8.1.3 in the image, or a second libavcodec for the tests) | Lowest: a superframe per call, so a job's consumed bytes inside a superframe are not the console's (each frame's size is unknown: an even split is a guess); float planar converted to S16 / S32 (rounding not the decoder's); refuses 2-frame superframes, 6/7 and `0x30` | No new code in the tree; a new system image (the board's FFmpeg changes) and a heavier dev image; no decoder compared with a console |
| **B** (recommended) | **LibAtrac9 in the tree**: the fork `946e05a` (MIT), its `C/src` copied into `system/libs/libatrac9/` with its licence, a `THIRD-PARTY.md` row and Ariel's own bounds fixes, each with a test; linked into `ariel-run` and `test_ajm` | Closest available: frame by frame with each frame's bytes (the console's job granularity), S16 / S32 / float out as the instance's flags ask (no conversion), and the only decoder compared with a console (within 4 LSB) | 132 KB of third-party C in the tree; no image change, no runtime dependency; 6/7 and `0x30` stop the run until a title brings them |
| C | **vgmstream's `atrac9_dec`** in the tree (ISC) | As B for framing; claims libSceSnds' structure; covers 6/7; no console comparison; S32 by Ariel's conversion | 229 KB plus vgmstream's bit reader; a second choice if a title brings vibration streams (AnyPS5 uses it only for those) |

## Plan for B

1. Log, once per instance, the 4 config bytes and the first run jobs' input / output / result
   sizes, gapless record and results (`[ajm]` lines), so title F's own numbers are recorded.
2. `system/libs/libatrac9/` (the fork at `946e05a`, its `LICENSE`), Ariel's guards, `THIRD-PARTY.md`.
3. `ajm.c`: Initialize for codec 1 (parameters below 4 bytes or a config LibAtrac9 refuses `0x4`;
   6/7 and `0x30` stop by name); ClearContext re-initializes the decoder (AnyPS5 `Ajm.cpp:1702`);
   a run walks frames with their byte counts, a superframe only once wholly present, the padding
   counted after its last frame; result bits by the side that ran out (the PS4 probe); the
   gapless rule the PS5 measured; held samples, the resampler and the stream sideband shared with
   the Opus path (`out_emit`, `rs_push`, `pending_flush`, `write_run`).
4. `research/libSceAjm-spec.md` and `system/test_ajm`: with no encoder anywhere, the job plumbing
   is judged on a stream the test writes bit by bit (frame sizes, padding, partial superframes,
   held samples, gapless; the PCM of such a stream proves the plumbing, not the decoder: the PS4
   refused one, above); controls a wrong frame byte count and a wrong result bit. The decoder
   itself is judged once against an independent one (FFmpeg's `atrac9`, built only for that
   check) on the title's own ATRAC9 data in `private/`, if the author copies some there.
5. title F's run-a (headless, from this folder when the board is free); the sound is the author's
   to hear.

## To decide

1. Option A, **B** (recommended) or C.
2. A job from the PS5 builders: **decode as many whole frames as the input and room allow**
   (recommended: AnyPS5's PS5 path; the PS4's `0x18` on every Wwise job fits it), or one frame
   per job (the PS4 probe without `RUN_MULTIPLE_FRAMES`; not measured on a PS5). Step 1's sizes
   show which title F's jobs need.
3. The decoder's check against an independent decoder on title data in `private/` (recommended),
   or synthetic streams only (the plumbing judged, the PCM not).

## Concretely (built 2026-12-08)

- **Step 1, the jobs' numbers on the log** (`system/libs/ajm.c` `job_log`, `run_log`): as a batch
  runs, the first 16 jobs of each instance (512 in all) print `[ajm] job: instance ..` with the
  initialize parameter bytes, the gapless record and its reset flag, the resample ratio and change,
  a run job's flags and each buffer's size, the sideband size; a run job then prints its result,
  frames, bytes consumed and produced and the samples since the reset. Title F's own numbers come
  with its next run.
- **Step 2, LibAtrac9**: `system/libs/libatrac9/`, the fork's `C/src/` and `LICENSE` at
  `946e05a`, each blob id equal to the fork's (`THIRD-PARTY.md`), then six guards marked "Ariel
  guard" in the code, written from the facts above and from reading the code: block configurations
  6 and 7 refused (`ChannelConfigs` has 6 entries); a gradient end unit above 31 refused (it wrote
  past `Block.Gradient[31]`; FFmpeg's bound); band extension outside 13..20 quantization units
  refused (`BexGroupInfo[units - 13]` has 8 entries; FFmpeg's range; found reading the code); the
  fine precision capped at 15 (`QuantizerFineStepSize` has 16 entries; a scale factor of 31 read
  past it; FFmpeg's cap; found reading the code); `BitReverse32` with 0 bits answers 0; `SignExtend32`
  shifts as unsigned (guards 1, 2 and 6 were written again on 2026-12-22, `SignExtend32` with no left
  shift of the value: `research/libSceAjm-spec.md`, "ATRAC9"). Built with Ariel's `-Wall -Wextra` (no warning) and, in `ariel-run`, as hidden
  objects made per link in a temporary directory (none left in the tree the image's recipe copies).
- **Step 3, codec 1 in `ajm.c`**: the initialize job takes `{config[4], reserved}` (fewer than 4
  bytes or a config LibAtrac9 refuses: `0x4`, the instance not initialized); byte 0 `0x30` and (until
  2026-12-11) block configurations 6 / 7 stop the run by name (since 2026-12-11 6 / 7 decode
  through option C, vgmstream's decoder, for those two only: `research/libSceAjm-spec/behaviour-codecs.md`), as does a RIFF/WAVE header at a superframe's start
  (AnyPS5 skips it; no source says a console does). ClearContext makes a new decoder. A run job
  walks frames by LibAtrac9's byte count, decodes a superframe only once wholly present, consumes
  its padding after its last frame, needs room for a whole frame (resampled: one output frame), and
  goes on decoding as many frames as input and room allow (decision 2); the results by the side
  that ran out (`0x8`, `0x10`, `0x18`), `0x2` and a new decoder for a refused frame; the gapless
  rule the PS5 measured; held samples, resampler, gapless trimming (`gapless_take`, now shared with
  the Opus path), the joined input (`job_input`, shared) and the stream sideband as the Opus path.
  The PCM is LibAtrac9's S16, S32 or float as flags bits 7-9 ask (the fork's S32 is on the S16
  scale: not settled, no title asks for it).
- **Step 4, the test** (`system/test_ajm.c`, 230 checks): two synthetic streams written bit by
  bit (no encoder exists): mono, 4-frame superframes of 700 bytes with frames of 105, 137 and 169
  bytes, and dual mono in 2-frame superframes. Initialize answers and stops, a superframe per job
  (`0x18`), a job stopping inside a superframe at the decoder's byte count (`0x10`, then `0x8`),
  a superframe cut short, no room, no input, several superframes per job, DecodeSplit over three
  inputs and two outputs, a refused frame, gapless skip / total / reset, ClearContext, S32 and
  float, two channels, the resampler at 1.5, and each guard on a stream that reaches it. Controls:
  7 in the test, and 11 mutant builds (`test_ajm_m1`-`m6`, `test_ajm_g1`-`g5`, prerequisites of
  `check`) that must each fail it.
- **Step 5**: title F's run-a, when the board is free; the sound is the author's to hear.
