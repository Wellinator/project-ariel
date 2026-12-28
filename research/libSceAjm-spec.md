# libSceAjm specification (Part III step 5, 2026-11-07)

Scope: the libSceAjm functions title A calls, in the order it calls them, as Ariel supplies them
(`system/libs/ajm.c`). Each section is added when the title reaches the function. Title A's
executable imports 15 of them: Initialize, Finalize, ModuleRegister, ModuleUnregister,
InstanceCreate, InstanceDestroy, BatchInitialize, BatchJobInitialize, BatchJobGetCodecInfo,
BatchJobSetGaplessDecode, BatchJobDecode, BatchStart, BatchWait, BatchCancel, BatchErrorDump (NIDs
resolved against AnyPS5's names; `tools/ps5scan`).

**Behaviour specification for a clean-room rewrite** (2026-12-08, facts only, no code): the
interface, the batches and the common job rules in
[libSceAjm-spec/behaviour.md](libSceAjm-spec/behaviour.md), the Opus and ATRAC9 run jobs in
[libSceAjm-spec/behaviour-codecs.md](libSceAjm-spec/behaviour-codecs.md). It is the input of the
rewrite of `ajm.c`'s batch and job machinery, whose form until then was ported from AnyPS5 (GPL-2.0).

**`system/libs/ajm.c` rewritten clean-room on 2026-12-08** from those two files (commit of the same day) by
an implementer who saw neither AnyPS5 nor the old file: the old file was removed unread. The two
files are the current specification of what `ajm.c` does; where they left a point to the
implementer, the choice is named in the code ("choice:"). The sections below are **historical**:
they record the research and the earlier, ported implementation (its job-record packing, its
Catmull-Rom resampler, its refused-frame `consumed`), which no longer describe the code. Since
the rewrite the job records are Ariel's own packing, the resampler interpolates linearly, and a
refused ATRAC9 frame consumes the rest of its superframe. `sceAjmBatchStart` accepts any priority
and an empty batch, as before: the third-party report of a PS5 refusing a priority outside
20..100 (`0x8093000E`) and an empty batch (`0x80930005`) was adopted on 2026-12-08 and reversed
the same day, since shipped titles pass priority 10 (behaviour.md, "Console facts").

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6: the
instance number `codec << 14 | slot` is shadPS4's PS4 layout that AnyPS5 copied (one lineage); the
other answers AnyPS5's alone unless marked.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceAjm.native/src/Ajm.cpp`, its note `docs/dev/debt/libSceAjm.native.md`, which
records what was read from firmware 13.42's code and what shadPS4 / fpPS4 do on the PS4), **Kyty**
`4733b7e` (`source/emulator/src/Audio.cpp:612`). Nothing here was measured on a PS5.

**The model.** On the console the library fronts the `/dev/ajm` driver of the audio processor: a
context is the driver's, a module is a codec loaded for that context, an instance is one decoder
state, and batches of jobs go to the processor. Ariel keeps the same three tables in the process;
the codecs will run on the CPU (the BC-250 has no AJM). Codec numbers (AnyPS5, Kyty): 0 MP3, 1
ATRAC9, 2 MPEG-4 AAC, 3 / 4 CELP8 decoder / encoder, 12 / 13 CELP16, 23 PCM (AnyPS5's name), 24
Opus.

## sceAjmInitialize

- `int f(int64 reserved, u32 *context)`. Kyty answers context 1 and stops on a non-zero reserved
  word; AnyPS5 counts contexts from 1, ignores the word and answers `0x80930005` for a null
  pointer.
- **Title A** (`eboot.bin+0x1bea45b`): `(0, &ctx)`.
- **Title D** (2026-11-22, on the board): `(0x300000000, &ctx)`. AnyPS5 `5e58891`'s note
  (`docs/dev/debt/libSceAjm.native.md:45`): retail titles pass `0x300000000` and `0x20`, "that a
  console accepts"; the 13.42 module passes all 64 bits to its driver unchecked.
- Ariel: contexts numbered from 1, never reused; a null pointer answers `0x80930005`; the reserved
  word is not checked (since 2026-11-22; it stopped the run before); more than 8 live contexts
  stop the run.

## sceAjmModuleRegister / sceAjmModuleUnregister / sceAjmFinalize

- `ModuleRegister(u32 context, u32 codec, int64 reserved)`: a non-zero reserved word answers
  `0x80930005`; firmware 13.42's library refuses it itself, the driver is not asked (AnyPS5 note,
  from the code).
  AnyPS5 keeps nothing and answers 0; Ariel records the codec for the context.
- **Title A**: `ModuleRegister(1, 1, 0)`, ATRAC9.
- `Finalize(context)`: AnyPS5 answers 0 and releases nothing; Ariel releases the context, its
  modules and its instances (the driver's context goes on the console).
- Ariel stops the run on an unknown context for these three and on unregistering a codec that is
  not registered: no source gives those answers.

## sceAjmInstanceCreate / sceAjmInstanceDestroy

- `Create(u32 context, u32 codec, u64 flags, u32 *instance)`, `Destroy(u32 context, u32 instance)`.
- The instance number is `codec << 14 | slot` (AnyPS5's layout, taken from shadPS4 on the PS4; not
  measured). An unknown context answers `0x80930002` (shadPS4 and fpPS4 on the PS4, in AnyPS5's
  note; AnyPS5 itself ignores the context), an unknown instance `0x80930003`, a null pointer
  `0x80930005`, no free slot `0x80930007` (AnyPS5).
- Ariel: as described, slots from 1, the flags kept for the decoder; an instance belongs to its
  context (destroying it through another answers `0x80930003`). A codec whose module the context
  has not registered stops the run (AnyPS5 creates it anyway; the console's answer is not known).
- Test (`system/test_ajm.c`, 34 checks): numbering, the error codes above, the stops, instances
  gone with their context. Control: an instance expected on another context must be seen as
  wrong.

## Batches (lot of 2026-11-22, title D)

Sources: **AnyPS5** `5e58891` `core/libs/prx/libSceAjm.native/src/Ajm.cpp` (level 3) and its note
`docs/dev/debt/libSceAjm.native.md` (which lines are a console's measurement, a firmware
disassembly or an assumption is said below); `6c1efc7` has the same batch code (the two differ
only in the context checks of instance create / destroy, a guarded copy-out in `sceAjmInitialize`
and the sideband writer stopping at the first record that does not fit: the newer is followed).
Kyty `4733b7e` has no batch function. Rank 6 (one lineage) for everything here; **title D's own
code** (rank: the title's code) for its argument lists and record sizes.

**Title D's use** (its sound engine is Wwise 2023.1.19, by a path string in its executable; all
its libSceAjm calls are in `eboot.bin+0xc1b610..0xc1c700`):

- Modules registered: 1 (ATRAC9), 24 (Opus) and **14** (`+0xc1b655..0xc1b679`). No source names a
  codec 14; the title's third decoder class asks a module it would load at run time for a symbol
  `AkVorbisHwImpl` (`+0xc1a5d5`), so 14 is read as Wwise's hardware Vorbis. No such module is in
  the title's files.
- Instances (`+0xc1c696`), flags `(channels & 0x7f) | 0x1000`: ATRAC9 with 8 bytes of initialize
  parameters (`+0xc1f8c0`); Opus with 12 bytes, `{channels, 48000, a byte of the stream}`
  (`+0xd7a8df..0xd7a9a9`), the third word read as AnyPS5's mapping family. Bits 7-9 of the flags
  (AnyPS5's PCM encoding) are 0, S16, which agrees with the title's output buffers of
  `2 * channels * frames` bytes. What bit 12 selects is not known.
- One job builder (`+0xc1c170`), a flag word per instance choosing the jobs, in this order:
  Initialize (result 8 bytes at `+0xc` of its record), Decode with a null output (result at
  `+0xa8`; only the Vorbis class sets it), ClearContext (`+0x14`), SetGaplessDecode (record at
  `+0x1c`, reset at `+0x24`, result `+0x28`), SetResampleParametersEx (two floats `+0x30`, `+0x34`,
  flags `+0x38`, result `+0x3c`), DecodeSplit (up to 4 input buffers out of a ring, 1 or 2 output
  buffers, result at `+0x78`), GetResampleInfo (result at `+0x44`, 0x34 bytes kept: AnyPS5's 48).
- The decode results have **0x20 bytes** kept each (`+0x78..+0x98`, `+0xa8..+0xc8`), where AnyPS5
  writes 24 (result and stream records). That fits a third 8-byte record, such as AnyPS5's
  multiple-frames record (frame count, reserved), which AnyPS5 writes only for a run job with
  `RUN_MULTIPLE_FRAMES` and its decode builders do not set. **Not settled**: the title's code that
  reads the results past the first word (`+0xc1cab0`) was not read (the title's file was not
  available any more when this was written). Ariel follows AnyPS5: 24 bytes, one packet per job.
- Its check of the results (`+0xc1c800`): the first word of the Initialize, ClearContext and
  SetGaplessDecode results must be 0; of the DecodeSplit result, 0 after bits `0x8` and `0x10`
  are masked (AnyPS5's partial input and not enough room); `0x80930002..7` there are read as
  errors.
- `sceAjmBatchInitialize(buffer aligned 64, 0x708 bytes at first, info)`; the title's record has
  the info at +0 and its own next field at +0x28, so the console's info is at most 40 bytes
  (AnyPS5's is 24). It sizes the buffer itself from its instances, so a record must not be larger
  here than on the console: a run job is `(in + out) * 16 + 0x20` bytes in both (firmware 13.42's
  `sceAjmBatchJobRunSplit`, AnyPS5's note line 39); the other records' console sizes are not
  known (a PS4's control job is 64 bytes, AnyPS5's note line 29; Ariel's are 32 to 48).
- `sceAjmBatchStart(context, info, 0x28, error, batch)` (`+0xc1c497`), the error record 32 bytes
  in the title's record. `sceAjmBatchWait(context, batch, 0xffffffff, error)` (`+0xc1ba09`): 0 is
  done, `0x8093000F` still running, `0x80930017` cancelled, anything else an error.
  `sceAjmBatchCancel(context, batch)` then Wait at shutdown (`+0xc1b6e9`).
- `sceAjmBatchJobGetStatistics`: imported; its one wrapper (`+0xc1c410`, the interval a 16-bit
  global times a constant) has no direct caller and no pointer to it in the executable.

**The batch buffer** (the library's own on the PS5: the title only calls the builders, AnyPS5
`Ajm.cpp:30-32`). The info is `{void *buffer, u64 offset, u64 size}` (`SceTypes.hpp:490-494`). A
record is AnyPS5's packed job (`Ajm.cpp:227-238`): `u8 kind, inputs, outputs, parameter bytes`,
`u32 instance`, `u64 flags`, `void *sideband`, `u32 sideband bytes`, `u32 record bytes`; then the
input and the output buffers, `{void *, u64 size}` each (`SceTypes.hpp:496-499`); then the
parameters, rounded up to 8 bytes. Kinds (`Ajm.cpp:201-210`): 1 initialize, 2 clear context, 3 set
gapless decode, 4 run, 7 set resample parameters, 8 get resample info.

**The builders.** All of them: no info or no buffer in it answers `0x80930005`; a record that
does not fit `0x80930007`, the offset unchanged (`Ajm.cpp:240-262`).

- `sceAjmBatchInitialize(void *buffer, u64 size, info)`: a null buffer or info `0x80930005`
  (`Ajm.cpp:2046-2052`).
- `sceAjmBatchJobInitialize(info, u32 instance, const void *parameters, u64 size, void *result)`:
  at most 16 parameter bytes are kept (`Ajm.cpp:2054-2059`); result 8 bytes.
- `sceAjmBatchJobClearContext(info, instance, result)` (`:2061-2063`).
- `sceAjmBatchJobSetGaplessDecode(info, instance, const {u32 total, u16 skip, u16 skipped} *,
  int reset, result)` (`:2065-2071`); a null record sets both counts to 0 (AnyPS5).
- `sceAjmBatchJobSetResampleParametersEx(info, instance, float ratio, float change per sample,
  u32 flags, result)` (`:2128-2136`): a ratio not finite or not above 0, or a change not finite,
  `0x80930005`. The signature is inferred (AnyPS5's note line 22; one title's call agrees, and so
  does title D's: `rdi`, `esi`, `xmm0`, `xmm1`, `edx`, `rcx`). The flags are not used: no source
  knows them.
- `sceAjmBatchJobSetResampleParameters(info, instance, u32 flags, float ratio, result)` (title E's
  FMOD, `81HsnXFbWS4`, added 2026-12-07; AnyPS5 `:2100` declares `(info, instance, ratio, flags,
  result)`, the same registers: `rdi`, `esi`, `edx` flags, `xmm0` ratio, `rcx` result): the Ex
  form's job with a change of 0 (AnyPS5's run of it, `:1704-1712`), the same ratio check
  `0x80930005`. FMOD passes flags 2 just after it reset the instance's context, else 0; no source
  says what they select (AnyPS5 ignores them, as the PS4 sources): a non-zero flag word is logged
  once and changes nothing.
- `sceAjmBatchJobGetResampleInfo(info, instance, result)`: 48 bytes of result (`:2138-2140`).
- `sceAjmBatchJobDecodeSplit(info, instance, const buffer *inputs, u64 n, const buffer *outputs,
  u64 n, result)` and `sceAjmBatchJobDecode(info, instance, input, size, output, size, result)`:
  a run job with the flag `SIDEBAND_STREAM` (bit 47) and a 24-byte result (`:2086-2095,
  2113-2117, 2142-2148`). More than 255 buffers on a side `0x80930005`. A null list with a count
  stops the run (AnyPS5 throws: the console's answer is not known).
- `sceAjmBatchJobGetStatistics(info, float interval, result)`: **stops the run**. No source has
  the record: AnyPS5 zero-fills 24 bytes, KytyPS5 48 (AnyPS5's note line 23).

**Start, wait, cancel** (`Ajm.cpp:2171-2225`).

- `sceAjmBatchStart(u32 context, const info *, int priority, error *, u32 *batch)`: an unknown
  context `0x80930002` (Ariel: also a finalized one, AnyPS5 keeps them); no info, no batch
  pointer, no buffer or an offset past the size `0x80930005`. The jobs run in order, **here, on
  the caller's thread**; the error record (`{s32 code, const void *job, u32 offset, const void
  *return address}`, 32 bytes, `SceTypes.hpp:483-488`) is zeroed and the batch number answered,
  from 1. The priority is not used. A record that is not a builder's stops the run (AnyPS5
  throws). Ariel keeps 64 batches started and not waited for; one more stops the run.
- `sceAjmBatchWait(context, batch, u32 timeout, error *)`: `0x80930002`; a batch that is not this
  context's or was waited for `0x80930004`; else the number is released, the error record zeroed,
  0. The timeout is not used.
- `sceAjmBatchErrorDump(const info *, const error *)` (`WfAiBW8Wcek`, title E's FMOD, added
  2026-12-07): a diagnostic. FMOD calls it at 7 sites, each only when `sceAjmBatchStart` answered
  `0x80930011`, with the same info and record it gave Start, and reads neither the record nor the
  answer after it (static read of `libfmod.prx`): the record is an input. AnyPS5 (`:2208`) zeroes
  the record and answers 0; Ariel leaves the record as given, prints its four fields on its log
  (what the console prints is not known) and answers 0 (the console's answer is not known; FMOD
  does not read it). Ariel's Start never answers `0x80930011` (its jobs report in their result
  records), so no run reaches it yet.
- `sceAjmBatchCancel(context, batch)`: 0 for a batch not yet waited for (it stays so),
  `0x80930004` otherwise.
- `sceAjmFinalize` also releases the context's batches and its instances' decoders.

**The jobs** (`Ajm.cpp:1669-1756`). Every job writes the result record `{s32 result, s32
internal}` first (`:84-87`); the result bits are `0x1` not initialized, `0x2` invalid data, `0x4`
invalid parameter, `0x8` partial input, `0x10` not enough room (`:44-48`). A job on an instance
that does not exist answers `0x4` and the batch goes on; instances are looked up by number alone,
as in AnyPS5 (its note line 69).

- Initialize, Opus (`:476-502`): parameters `{u32 channels, u32 sample rate}` and, from 12 bytes,
  `u32 mapping family` (AnyPS5's note line 20: from two titles; unverified on a console). Fewer
  than 8 bytes, 0 or more than 8 channels, rate 0, or family 0 with more than 2 channels: `0x4`.
  **Stops**: a rate other than 48000, a family other than 0, 1 and 255 (AnyPS5 throws for both),
  and family 255 with more than one channel (AnyPS5 guesses the stream layout from the first
  packet, "inferred, not read from the console": not taken). Family 1 goes to FFmpeg as an
  RFC 7845 header with libopus' surround stream counts and channel map (`:1118-1166`); FFmpeg
  gives its own speaker order (the console's is not verified, AnyPS5's note). The job starts a
  new decoder and zeroes the counts, the gapless record and the resampler's frames.
- Initialize, ATRAC9: below ("ATRAC9"). **Any other codec stops the run**, naming the codec
  (see "Not decoded yet").
- ClearContext (`:1613-1627`): the decoded and segment counts and the skipped count to 0, the
  decoder flushed, the held samples dropped.
- SetGaplessDecode (`:1694-1707`): total and skip taken; with reset the skipped, segment and
  decoded counts go to 0.
- SetResampleParameters (`:1711-1719`): the ratio and its change per sample.
- GetResampleInfo (`:1720-1725`): `{float ratio, s32 samples, u32 reserved[8]}` behind the result
  (`:127-131`), the samples being the decoded frames an output has not taken yet (`:635-642,
  1662-1667`; inferred from one title, AnyPS5's note line 28).
- Run (decode), Opus (`:1299-1410`): a run before Initialize answers `0x1` (only the result
  record). The input is packets, each behind its byte count as a **little-endian u16** (AnyPS5's
  note line 20); several input buffers are read as one stream, the output buffers filled in
  order. Held samples leave first; then **one packet per job** (the decode builders do not set
  `RUN_MULTIPLE_FRAMES`), decoded if the job has room for at least one frame; whole frames that
  fit are written and the rest held for the next job. The first `skip` samples are dropped and
  nothing passes `total` (`:1368-1381`). Results: a packet cut short `0x8` and nothing of it
  consumed; no room and nothing written `0x10`; a zero count, a packet whose first bytes
  give it no frames or one the decoder refuses `0x2`; a job with nothing to do `0x8`. Behind the result, the stream
  record `{s32 input consumed, s32 output written, u64 decoded samples since the last reset}`
  (`:89-93, 737-769`). The PCM encoding is bits 7-9 of the instance's flags, 0 S16, 1 S32, 2
  float (`:598-629`); above 2 stops the run.
- The resampler (`:631-683`), used when the ratio is not 1, a change is set or it holds frames:
  ratio = decoded frames per output frame; the output is a 4-point Catmull-Rom over the decoded
  frames (the first one doubled), the change added to the ratio after each output frame, not
  below 0, kept across batches. **AnyPS5's assumptions**, both (its note lines 22 and 28: "the
  console's interpolation is unknown", the ramp "is assumed"); title D sets both floats from its
  own state, so its pitch changes go through them.

**Not decoded yet** (the run stops at the instance's initialize job, by name):

- AAC (2): AnyPS5 has it (FFmpeg); no title of Ariel's has reached it. The image's FFmpeg has
  `aac`. MP3 (0) has no initialize job; its runs set it up from the stream ("MP3" below).
- 14 (Wwise's hardware Vorbis by title D's code), 23 and the rest: 14 in no source.

**Test** (`system/test_ajm.c`, 230 checks with the 34 of the contexts and instances and the 65 of
ATRAC9 below): the record
sizes and fields, every refusal and stop above, batch numbers, wait and cancel; an Opus stream
made in the test (libopus encoder, 12 stereo packets and 3 of 5.1) decoded a packet per job and
compared with FFmpeg's own decoder (exact: the same decoder and rounding, so this judges the
framing, the buffers, the held samples and the counts) and with libopus' decoder (within 4 S16
steps; the largest difference measured was 1; Opus decoders are not bit-exact with each other);
split input and output buffers; the results by which side ran out; held samples across jobs;
gapless skip and total, ClearContext and reset; the resampler at 1.5 against the Catmull-Rom
polynomial computed by the test (within 1 step, measured 0) and the ratio after a ramp; 5.1 in
family 1 against FFmpeg's decode with the encoder's own header (exact). Controls: a record size,
a second wait, a refused parameter taken, the PCM against the next packet's and against swapped
channels, a held count, the gapless PCM without its skip, the resampled PCM against the decode.
**Not judged**: anything on a console; the PCM against a PS5's (AnyPS5 reports no Opus
comparison); the 5.1 speaker order; the time a batch takes.

## ATRAC9 (codec 1, 2026-12-08)

Approved in `sdk/PROPOSAL-ajm-atrac9.md` (option B; decisions 2 and 3 as recommended), which holds
the facts and their levels. Decoder: **LibAtrac9** (MIT), the fork `shadps4-emu/ext-LibAtrac9`
`946e05a` in `system/libs/libatrac9/` (`THIRD-PARTY.md`), the decoder AnyPS5 and shadPS4 link; on a
title's stream its PCM is never more than 4 LSB away from a PS4's, and equal to it in 83.5 % of the
samples (AnyPS5's note line 38, level 3). Every call into it runs under the library's lock: it
rebuilds tables shared by all decoders when one is made.

- **Ariel's guards** in the library (each marked "Ariel guard N" in the code, each with a test
  and a mutant build, `ATRAC9_GUARD_MUTATION`):
  - 1, `decinit.c:75` (`ReadConfigData`): a block configuration index at or past the end of
    `ChannelConfigs` is refused (`ERR_BAD_CONFIG_DATA`). The field has 3 bits and the table 6 entries,
    so 6 and 7; the limit is computed from the table's own size. Test: configuration 6 refused.
  - 2, `unpack.c:189`: a gradient end unit that is negative or larger than `Block.Gradient`'s length,
    31 and taken from the array, is refused (`ERR_UNPACK_GRAD_END_UNIT_OOB`); 31 itself is allowed.
    Upstream let up to 47 through and wrote past the array; FFmpeg n8.1.3 `atrac9dec.c:135` refuses the
    same streams. Test: an end unit of 40 refused; the mutant restores upstream's bound.
  - 3: band extension outside 13..20 quantization units refused (`BexGroupInfo` has 8 entries;
    FFmpeg `:213`).
  - 4: the fine precision capped at 15 (`QuantizerFineStepSize` has 16 entries and a scale factor of
    31 gave 16; FFmpeg `:201`).
  - 5: `BitReverse32` of 0 bits is 0 (a shift by 32).
  - 6, `utility.c:25-39` (`SignExtend32`): the value is not shifted. The field's low bits are kept, the
    sign bit is flipped and its weight subtracted (S. E. Anderson, "Bit Twiddling Hacks", public
    domain); upstream's left shift of a signed int is undefined in C when it overflows. Test: three
    values, and 19 of widths 1, 4, 16 and 31 worked out by hand. The mutant leaves the sign out;
    upstream's own shift gives the same values on GCC, so it cannot be told apart at run time.

  The defects behind 1, 2, 5 and 6 were known from AnyPS5 1891347's patches of the library; 3 and 4
  were found reading the code. 1, 2 and 6 were written again from the defect alone on 2026-12-22
  (`research/clean-room/final-sweep.md` 3.3); 5 was already Ariel's own text.
- **Initialize**: parameters `{u8 config[4], u32 reserved}` (the reserved word not read, as
  AnyPS5). Fewer than 4 bytes, or a config the decoder refuses (byte 0 not `0xFE`, the verification
  bit set): `0x4`, and the instance is not initialized (a run answers `0x1`; AnyPS5
  `Ajm.cpp:546-552`). **Stops** by name: byte 0 `0x30` (discrete multichannel). Block
  configurations 6 / 7 (vibration), which LibAtrac9 does not decode, go to vgmstream's decoder
  (`system/libs/vgm_atrac9/`, ISC, since 2026-12-11; behaviour-codecs.md, "ATRAC9"). The job makes a new decoder, zeroes the counts, the gapless record and
  the resampler, and logs the stream's channels, rate and superframe layout.
- **ClearContext**: as Opus, and a new decoder from the same config (AnyPS5 `:1698-1702`): the
  next superframe decodes as with a fresh decoder.
- **Run** (AnyPS5 `:838-920`, its note lines 37, 38, 52): frames walked by the bytes LibAtrac9
  reports for each; a superframe decoded only once what is left of it is wholly in the input; its
  padding consumed after its last frame; a frame decoded only with room for all of it (resampled:
  for one output frame), or once the gapless total is reached; **as many frames as input and room
  allow** (decision 2; the PS4 decoded one frame per job without `RUN_MULTIPLE_FRAMES`, a PS5 is not
  measured). Results: `0x8` the input ran out, `0x10` the room did, `0x18` both (every Wwise job on
  the PS4), 0 a job with no input; resampled jobs (not probed) `0x8` only for a superframe cut short
  and `0x10` only when nothing was written; a frame LibAtrac9 refuses `0x2` and a new decoder, which
  starts at the next superframe. **Gapless as a PS5 measured**: past the total the run goes on,
  consumes its input and writes nothing, and the decoded count grows no further; a SetGaplessDecode
  with reset starts it again. Held samples, the resampler, the gapless trimming and the stream
  record are the Opus path's. A RIFF/WAVE header at a superframe's start **stops** the run (AnyPS5
  skips it to the data chunk, saying a console does; no source shows it).
- **PCM**: LibAtrac9's own, interleaved, in the encoding of the flags' bits 7-9: `Atrac9Decode`
  (S16), `Atrac9DecodeS32`, `Atrac9DecodeF32` (as AnyPS5 `:431-436`); above 2 stops. **Not
  settled**: the fork's S32 is on the S16 scale and its float is the S16 value / 32767; a
  console's is not known. Titles D and F ask for S16. The stream's own rate (12 to 192 kHz) is
  what comes out; the instance resamples only as the title asks.
- **Test** (`system/test_ajm.c`, 65 of its checks). No ATRAC9 encoder exists in the open and the
  author keeps title audio out (decision 3), so the test writes two streams bit by bit from the
  format as LibAtrac9 reads it (band parameters, a flat gradient, constant 5-bit scale factors,
  raw 16-bit coarse and 15-bit fine coefficients: no Huffman table): mono at 48 kHz in 4-frame
  superframes of 700 bytes whose frames take 137, 105 or 169 bytes, and dual mono in 2-frame
  superframes of 800 bytes (an odd superframe index, which FFmpeg's decoder refuses). LibAtrac9's
  byte count for each frame equals the bits the test wrote (24 + 6 frames). Ariel's output is
  compared with the test's own frame-by-frame decode through LibAtrac9 (exact: this judges the
  plumbing, not the decoder): a superframe per job (`0x18`, 700 consumed with the padding), room
  for two frames (`0x10` at the two frames' bytes, then `0x8` for the rest), a superframe cut
  short (`0x8`, `0x18` with no room), no room (`0x10`), no input (0), three superframes per job,
  DecodeSplit over three inputs (one cut inside a frame) and two outputs, a refused frame (`0x2`,
  then a new decoder's decode of the next superframe), gapless skip 100 / total 700 then a reset,
  ClearContext, S32 and float against LibAtrac9's own, two channels, the resampler at 1.5 against
  the test's Catmull-Rom (within 1 step, measured 0), the initialize answers and the four stops.
  Controls: 7 in the test (a refused config taken, the PCM a frame later, the bytes of a split
  as half a superframe, the gapless PCM without the skip, the old decoder's state, the channels
  swapped, the resampled PCM against the decode), and 12 mutant builds, prerequisites of `check`,
  each failing the test: `test_ajm_m1` a frame counted as superframe / frames, `m2` no `0x10` when
  the input also ran out, `m3` one frame per job, `m4` no gapless total, `m5` ClearContext keeping
  the decoder, `m6` the decoded total counting skipped samples, `test_ajm_g1`-`g5` guards 1-5
  undone, `g6` guard 6 with the sign left out. `check` also greps the step-1 job lines for the test's own numbers.
- **Not judged**: the PCM against any console or independent decoder (no title audio in the
  tests); a console's answer to a job with less room than a frame (AnyPS5's whole-frame rule
  followed); multichannel configs; the vibration configs' PCM (only zeros, against vgmstream's
  own decode); the time a decode takes on the board.

## MP3 (codec 0, implicit, 2026-12-28)

Ariel's own path (no console source describes a codec-0 job's bytes or answers; FFmpeg's
`AV_CODEC_ID_MP3` decoder and the ISO/IEC 11172-3 and 13818-3 Layer III frame header are the
sources). The image's FFmpeg recipe enables `mp3` and `mp3float` (previously only `aac` and
`opus` were present).

- **Setup from the stream.** A codec-0 instance gets no Initialize job: its first run opens
  FFmpeg's MP3 decoder and reads the format from the stream's frame header (`research/
  clean-room` holds no MP3 facts; the frame header fields and tables are the standard's). The
  job returns `0x1` (not initialized) only if the decoder cannot be opened, which stops the run
  by name. A frame header at the input's start (or after an ID3v2 tag) gives the channels
  (mono/stereo) and sample rate; a header with not enough bytes after it for its next header
  answers the format and the run returns `0x8` until the next header arrives. Format changes are
  detected again after ClearContext and when a later job's stream changes channels or rate; the
  decoder is flushed and held PCM dropped.
- **ID3v2 tags.** An ID3v2 tag at the start (header `ID3`, size in its four synchsafe bytes) is
  skipped and counted in the job's consumed bytes. A tag that extends past the job's input leaves
  `tag_left` in the instance; later jobs skip those bytes first and count them as consumed. A tag
  cut in the middle returns `0x8` and advances by what the job carried.
- **Frames and sync.** Input is one byte stream of whole Layer III frames; the frame length and
  guard bits follow the header (MPEG-1: 144 * bitrate * 1000 / rate + padding, 1152 samples;
  MPEG-2/2.5: 72 * bitrate * 1000 / rate + padding, 576 samples). Invalid bytes are skipped one
  at a time (`0x2` in the result, the consumed count includes them). A first sync is accepted
  only when the header that follows the first frame's length is a valid header too; until then
  the job returns `0x8` without consuming the frame. Each accepted frame is one FFmpeg packet;
  decoded frames are interleaved to the instance's PCM encoding (flags bits 7-9: 0 S16, 1 S32,
  2 float) and go through the same held-PCM, gapless, resampler and output-buffer rules as Opus
  and ATRAC9. Result bits: `0x2` skipped bytes or a decoder error, `0x8` a header/tag/frame cut by
  the input (whole frames only are consumed), `0x10` no output room (nothing consumed for that
  frame); a job with nothing to do and no result is `0x8`. The stream record carries consumed
  input bytes, output bytes and decoded PCM frames since the last reset.
- **Test** (`system/test_ajm_mp3.c`): synthetic vectors (8 MPEG-1 Layer III 32 kHz mono frames,
  4 stereo frames), exact S16 comparison with FFmpeg's own `mp3float` decode (the same decoder, so
  this judges framing, held samples, tags and the counts, not a second decoder's rounding); frames
  cut mid-frame, header-only, a tag before frames, tags across three jobs, no room, room for one
  frame, a false sync header, mono -> stereo -> mono after ClearContext and on later jobs. It
  also checks one job per shape. Controls `test_ajm_mp3_m1` (rest of a tag forgotten between jobs),
  `m2` (first format kept after ClearContext and on a later stream), `m3` (first format kept on a
  later stream), each must fail its checks. **Not judged**: any console behaviour (no source); MP3
  resampling (the generic resampler path is not exercised with MP3); an independent decoder's
  PCM.

## Title F's use (2026-12-08)

Sources: the run `private/games/titleF-logs/run-20261208-fourteenth.log` (level 1) and
`tools/ps5scan` imports of its executable (level 1). Its 18 imports are the 15 of title A minus
GetCodecInfo, plus ClearContext, SetResampleParametersEx, GetResampleInfo and DecodeSplit; all
18 are Ariel's.

- Context 1, `sceAjmInitialize(0, ..)` beside the title's own "AudioDecodeThread": modules 1 and
  24, **40 ATRAC9 instances with flags `0x8`**; no batch before the stop.
- Context 2, Wwise (a path string `wwise_v2021.1`), `sceAjmInitialize(0x300000000, ..)`: modules
  1, 24 and 14, as title D's Wwise; `sceAjmBatchInitialize(.., 0x708, ..)`. The first sound
  creates one ATRAC9 instance, flags **`0x1008`**, and batches Initialize (8 parameter bytes),
  ClearContext, SetGaplessDecode (reset 0), SetResampleParametersEx(1, 0, 0), DecodeSplit (1
  input, 1 output), GetResampleInfo, then `sceAjmBatchStart(2, .., 0x28, ..)`: the stop, in thread
  "AK::EventManager". Title D's job order.
- The flags' bits 7-9 are 0 (S16). Bits 3-6 are 1, the channel count in shadPS4's PS4 layout
  (`ajm.h:192-201`; AnyPS5 `InstanceChannels`, `Ajm.cpp:1494-1496` at `1891347`), which differs
  from the `channels & 0x7f` reading of title D above; not settled. Bit 12: no source.
- Not in the log (the call log prints pointers): the config bytes, the gapless numbers, the
  buffer and result sizes. The proposal's step 1 logs them (since 2026-12-08): as a batch runs,
  each of the first 16 jobs of an instance (512 in all) prints a line `[ajm] job: instance ..`
  with its kind and what its record carries: the initialize parameter bytes, the gapless record
  and its reset flag, the resample ratio and change, a run job's flags and the size of each input
  and output buffer, the sideband size Ariel's builder gave it; a run job then prints its answer
  (result, frames, bytes consumed and produced, samples since the reset). Diagnostic only.
- Since 2026-12-08 that batch's ATRAC9 jobs are decoded ("ATRAC9" above); the run that shows title
  F's own config bytes and sizes, and whether its jobs end on `0x18` as Wwise's did on the PS4, is
  pending (board).

## On the board

- `20261107-192604-system` (`run-a`): `sceAjmInitialize(0, ..)` -> 1, `sceAjmModuleRegister(1, 1,
  0)`. Title A goes on to libSceAudioOut2 `sceAudioOut2Initialize` from `eboot.bin+0x1bfe56a`.
