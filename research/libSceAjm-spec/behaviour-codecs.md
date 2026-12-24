# libSceAjm behaviour specification: the codecs, Opus and ATRAC9 (clean-room input)

Part of the [libSceAjm specification](../libSceAjm-spec.md) (index). The interface, the batches,
the common job rules, the source labels and the list of implementer's choices are in
[behaviour.md](behaviour.md); read it first. Facts only, no code (behaviour.md, "What this document
is").

## Opus (codec 24)

### Facts

| Fact | Source |
|---|---|
| Initialize parameters: `{u32 channels; u32 sample_rate; u32 mapping_family}`; the third word is read only when 12 or more bytes are given. Titles pass `(2, 48000, 0)`, `(4, 48000, 1)`, `(1, 48000, 255)`; title D passes 12 bytes, `{channels, 48000, a byte of its stream}` | AnyPS5 fact, its note line 20 (two titles, KytyPS5's structure); title D (`research/libSceAjm-spec.md`, "Batches") |
| A run job's input is a sequence of packets, each preceded by its byte count as a **little-endian u16** | AnyPS5 fact, its note line 20 (from two titles) |
| An Opus run job without `RUN_MULTIPLE_FRAMES` decodes **one packet** | AnyPS5's note line 38 (its rule for Opus on both paths; not a console measurement) |
| A packet's sample count: the TOC byte's top 5 bits are the configuration: 0-11 SILK, frame 10 / 20 / 40 / 60 ms by its low 2 bits; 12-15 hybrid, 10 / 20 ms by its low bit; 16-31 CELT, 2.5 / 5 / 10 / 20 ms by its low 2 bits. The TOC's low 2 bits: code 0 one frame, codes 1 and 2 two frames, code 3 the frame count in the low 6 bits of the second byte | RFC 6716 section 3.1 |
| Mapping family 1: an RFC 7845 section 5.1 identification header ("OpusHead", version 1, channel count, pre-skip, input rate, output gain, family, then stream count, coupled count and the channel mapping table) describes the multistream layout; the PS5's parameters carry none of it, so the conventional layout is assumed: the stream count, coupled count and channel map **libopus' surround encoder picks** for that channel count (libopus 1.5.2 `src/opus_multistream_encoder.c:47-55`) | RFC 7845 section 5.1; AnyPS5 fact, its note line 20 (the layout an assumption, not verified on a console) |
| Family 255 carries its layout only in a header, which the parameters do not pass; with one channel it is one mono stream, as family 0 | RFC 7845 section 5.1.1; AnyPS5's note line 20 (assumed) |
| FFmpeg's native `opus` decoder (by name) outputs float samples (planar or packed) at 48000 Hz; channel order is FFmpeg's for the layout (the console's order is not verified) | FFmpeg API; AnyPS5's note line 20 |

### Initialize

In this order (the order among the cases the test does not combine is the implementer's choice):

1. Fewer than 8 parameter bytes: `0x4`.
2. Channels 0 or above 8, or rate 0: `0x4`.
3. Rate other than 48000: **stop** (no source).
4. Family other than 0, 1 and 255: **stop**.
5. Family 0 with more than 2 channels: `0x4`.
6. Family 255 with more than one channel: **stop** (the stream layout is not in the parameters;
   AnyPS5 guesses it from the first packet, "inferred, not read": not taken).

A refused Initialize answers `0x4`; an instance never initialized stays so (test). Whether a
refusal undoes an earlier successful Initialize of the same instance is the **implementer's
choice** (no source, no test). On success: a new FFmpeg `opus` decoder at 48000 Hz with the channel
count's default layout, no pre-skip and no gain (the gapless record does the trimming); for family
1 the header above as its extradata; for families 0 and 255 none. Then the common Initialize resets
(behaviour.md). 8 bytes with a third word present in memory: the family is 0 (test: family 77 in
the ninth to twelfth bytes, size 8, answers 0).

### Run

- Held PCM leaves first (into the resampler when it is active). If PCM is still held after that,
  no packet is read in this job.
- Otherwise, with input left, **one packet**, checked in this order (test):
  1. fewer than 2 bytes left, or a byte count larger than the bytes behind it: `0x8`, nothing of
     it consumed;
  2. a byte count of 0, or a packet whose TOC gives no samples (code 3 without a second byte, or a
     frame count of 0): `0x2`, nothing consumed (test: a count of 0);
  3. room for less than one PCM frame (channels x sample bytes): `0x10` when the job wrote nothing,
     else no bit; nothing consumed;
  4. the decoder refuses the packet: `0x2`, nothing consumed;
  5. the packet is consumed (2 + its count). Its samples go through the gapless record, then into
     the resampler or out as PCM: the whole frames that fit are written, the rest held. An error
     while taking the decoder's output: `0x2` (the packet stays consumed).
- **Ends with `0x8`** when the job consumed all its input (or had none), decoded no packet, wrote
  nothing and set no bit (test: "no input: result 8"). A packet decoded after the gapless total
  (consumed, nothing written) answers 0 (test).
- PCM: S16 is the decoder's float `x` as `x * 32768` rounded to nearest (the default rounding mode,
  ties to even), clamped to -32768..32767 (test: exact against FFmpeg's own decode converted so).
  S32 and float: **implementer's choice** of scale (no source, no test; the console's is not
  known). If the decoder gives fewer channels than configured, what fills the others is the
  implementer's choice.

### What the test observes (Opus)

A stream the test encodes with libopus (two sines, 12 stereo 20 ms packets of 960 samples, and 3
packets of 5.1 in family 1), framed with the u16 counts:

| Case | Expected |
|---|---|
| 12 packets, a job each, room 3840 bytes | each: result 0, internal 0, the packet consumed, 3840 written, the running decoded count; 24 sideband bytes written and no more; the PCM equals FFmpeg's decode (exact) and libopus' within 4 S16 steps |
| DecodeSplit: three packets in two inputs cut 7 bytes in, outputs of 1002 and 3238 bytes | result 0, the first packet consumed, 3840 written across both outputs, the byte after them untouched |
| a packet cut short; 1 byte of input; no input; no room; a count of 0 | `0x8` nothing consumed or written; `0x8`; `0x8`; `0x10` nothing consumed; `0x2` nothing consumed. Then the next packet decodes normally |
| room for 500 frames and 3 bytes | 2000 written, the packet consumed; GetResampleInfo: ratio 1, 460 held; the next job writes the 460 then 500 of the next packet (460 held again); a job without input writes the 460, result 0; the three jobs' PCM is the two packets' decode |
| gapless total 1500, skip 100, reset | 860, then 640 (count 1500), then the third packet consumed with nothing written, result 0; the PCM is the decode's samples 100..1599; after ClearContext 860 again (count 860); SetGaplessDecode(0, 0) without reset: 960 more, count 1820; with reset: count 960 |
| ratio 1.5 | output frames are made, the decoded count is in decoded samples (3840 after four packets); exact values: see behaviour.md, "binds to the old implementation" |
| ratio 1, change 0.001 | fewer than 960 frames from one packet; the reported ratio is above 1.5 afterwards |
| 6 channels, family 1 | 11520 bytes per packet; exact against FFmpeg's decode with the libopus encoder's own header (its pre-skip set to 0) |
| refusals and stops | 4 parameter bytes, 0 channels, 9 channels, rate 0, 3 channels in family 0: `0x4`; 44100 Hz, family 2, family 255 with 2 channels: stop; 8 bytes (family not read) and mono family 255: 0 |

## ATRAC9 (codec 1)

### Facts

| Fact | Source |
|---|---|
| Initialize parameters: `{u8 config_data[4]; u32 reserved}`, 8 bytes; titles D and F pass 8 | shadPS4 `ajm.h:157-160`; AnyPS5's note line 26; title |
| The config data: byte 0 is `0xFE`; byte 1 holds the sample-rate index (bits 7-4), the block (channel) configuration 0..5 (bits 3-1) and a verification bit that must be 0 (bit 0); then 11 bits of frame bytes minus 1 (byte 2, then bits 7-5 of byte 3) and 2 bits of superframe index (bits 4-3 of byte 3). A superframe holds `1 << index` frames and is `frame bytes << index` bytes | FFmpeg n8.1.3 `libavcodec/atrac9dec.c:916-964`; LibAtrac9 `decinit.c` |
| A superframe is a fixed number of bytes holding its frames back to back, each of its own size, then padding; the decoder reports the bytes each frame took | vgmstream `atrac9_dec.c:26-29` (`7c520e8`); LibAtrac9's API (`pNBytesUsed`) |
| Block configurations 6 and 7 (mono and dual mono vibration, ATRAC9 v3.03) and a config whose byte 0 is `0x30` (discrete multichannel) exist; LibAtrac9 decodes neither | AnyPS5's note line 16; vgmstream `atrac9_dec.c:17-21`; `system/libs/libatrac9` (Ariel guard 1 refuses 6 / 7) |
| vgmstream's decoder decodes 6 and 7: configuration 6 is one vibration block of one channel, 7 two (`atrac9_dec.c:78-88`); it takes rate indexes 1, 4 and 7 only (12000 / 24000 / 48000 Hz, frames of 64 / 128 / 256 samples; `atrac9_dec.c:91-102`, `:365-367`) and refuses a set verification bit, set reserved bits, a superframe index above 2 and more than 0x200 frame bytes (`atrac9_dec.c:297-310`). A vibration block is a simplified mono block: unit count, 5-bit scale factors, word lengths, then the coefficients of up to 16 two-coefficient units (`atrac9_internal.c:1320-1346`, `:633-665`) | vgmstream `cd98dc3` `src/coding/libs/atrac9_dec.c` and `atrac9_internal.c` (`system/libs/vgm_atrac9/`): reverse-engineered by vgmstream from Sony's libSceSnds (`atrac9_dec.c:8-22`), not a console measurement; the PCM and a console's error codes for these configs are not measured |
| LibAtrac9 (the fork `946e05a` with Ariel's six guards, `system/libs/libatrac9/libatrac9.h`): `Atrac9GetHandle`, `Atrac9InitDecoder(handle, config[4])` (0 = accepted), `Atrac9GetCodecInfo` (channels, rate, superframe size, frames per superframe, frame samples), `Atrac9Decode` / `Atrac9DecodeS32` / `Atrac9DecodeF32(handle, in, in size, pcm, *bytes used, non-interleaved)` (0 = decoded), `Atrac9ReleaseHandle`. A decoder carries state from frame to frame | library |
| PS4 probe of a title's stream through the console's builders: the result names what was exhausted: `0x8` the input only, whether or not it ended on a superframe boundary; `0x10` the output space only, however many frames were written (with no space at all, no input is consumed); `0x18` both, which is **every Wwise run job**. Resampled runs were not probed | console (PS4), AnyPS5's note line 37 |
| The same probe decoded one frame for a run job without `RUN_MULTIPLE_FRAMES`; a PS5 is not measured | console (PS4), AnyPS5's note line 38 |
| Gapless on a **PS5** (13.590.001; the stream: stereo, 48 kHz, superframes of 384 bytes): exactly `total` samples come out, and input is consumed to its end by the run that reaches the total and by every run after it. The decoded count then stands still; only SetGaplessDecode with reset lets samples out again | console (PS5), AnyPS5's note line 52 |
| On a title's stream LibAtrac9's PCM is at most 4 LSB from a PS4's and equal in 83.5 % of the samples. They differ on a made-up silent superframe: LibAtrac9 decodes all of it, the console gives up after three frames (`CODEC_ERROR \| FATAL`, internal -577) | console (PS4), AnyPS5's note line 38 |

### Decisions

- **Whole frames per job** (decision 2, the author, 2026-12-08): a run job decodes as many whole
  frames as its input and room allow, not one.
- **A refused frame** (Ariel's own choice, set for the rewrite on 2026-12-08): the job answers `0x2`,
  the instance's decoder is replaced by a new one from the same config, and **the rest of the
  superframe that held the refused frame (that frame, the frames after it and the padding) counts as
  consumed**; the job ends there; the PCM of the frames decoded before it in the job stays written.
  The next job starts at the next superframe with the new decoder. If LibAtrac9 refuses the config
  it accepted at Initialize: stop. (This replaced, on 2026-12-08, the old rule under which only
  the frames before the refused one were consumed; `test_ajm` checks the new one.) The title resumes
  at the consumed offset, the next superframe.
- Synthetic streams only in the tests (decision 3): the plumbing is judged, not the decoder's PCM.

### Initialize

1. Fewer than 4 parameter bytes: `0x4`, the instance not initialized.
2. Byte 0 `0x30`: **stop**, by name (discrete multichannel, not decoded).
3. Byte 0 `0xFE` with block configuration 6 or 7 (vibration): the decoder is **vgmstream's**
   (`system/libs/vgm_atrac9/`, the facts above), not LibAtrac9; steps 4 and 5 and every later rule
   are the same with it in LibAtrac9's place (mutant m9: sent to LibAtrac9, which refuses them).
4. The decoder refuses the config (byte 0 not `0xFE`, the verification bit set, ...; for 6 and 7
   also a rate index other than 1, 4 or 7, or reserved bits set), or its codec info is outside
   what a frame can be (channels 1..8, frame samples 1..256, at least one frame per superframe):
   `0x4`, the instance not initialized (also when it was before: Ariel's rule). For 6 and 7 the
   refusal is judged before a decoder is made, by vgmstream's `atrac9_get_config_info` (the same
   config parse as `atrac9_init`) and the rate-index rule, because `atrac9_init` answers NULL for a
   refusal and a failed allocation alike; a NULL after that check is out of memory: **stop**, as
   LibAtrac9's handle failing to allocate (also at ClearContext and a refused frame's new decoder).
5. Otherwise: a new decoder from the config (an earlier one released), the channels, rate, frame
   samples, superframe bytes and frames per superframe from the decoder's codec info, the position at
   a superframe's start, then the common Initialize resets (behaviour.md). The reserved word is not
   read. The informative `[ajm] instance ..` line names the config bytes, channels, rate, layout and
   flags.

### ClearContext

The common rules, and a **new decoder from the same config**, at a superframe's start: the next
superframe decodes exactly as with a fresh decoder (test, with a control; mutant m5). On an instance
not initialized nothing is made. LibAtrac9 refusing the config it accepted before: stop.

### Run

- **RIFF**: at a superframe's start, with at least 12 bytes left, bytes 0-3 `RIFF` and bytes 8-11
  `WAVE`: **stop** (AnyPS5 skips such a header to its data chunk, saying a console does; no source
  shows it).
- **Superframes**: the instance keeps its position inside a superframe across jobs. A decode needs,
  in the job's remaining input, the rest of the current superframe (a whole superframe at its
  start): a superframe is decoded only once what is left of it is wholly present. Each frame is
  given to LibAtrac9 with the bytes left of the superframe as its input size, interleaved output,
  the function of the instance's encoding (S16 `Atrac9Decode`, S32 `Atrac9DecodeS32`, float
  `Atrac9DecodeF32`); the frame consumes the bytes LibAtrac9 reports (mutant m1: not the superframe
  bytes divided by its frames). After a superframe's last frame its padding counts as consumed.
  LibAtrac9 failing, or reporting 0 bytes or more than are left of the superframe: a refused frame
  (Decisions).
- **Room**, without resampling: a frame is decoded only when nothing is held and the room left holds
  the whole frame's PCM (frame samples x channels x sample bytes); with resampling: when the room
  holds one output frame. Once the gapless total is reached the room does not matter: frames are
  decoded and consumed and nothing is written (the PS5 measurement).
- **As many frames as input and room allow** (decision 2; mutant m3: not one).
- **Results without resampling** (the PS4 probe): the job ends when the input left is short of the
  next decode or when there is no room. Input short: `0x8` if the job was given any input, plus
  `0x10` if, at that point, there is also no room for another frame (mutant m2); a job given no
  input answers 0. No room with input left: `0x10`.
- **Results with resampling** (not probed; Ariel's rule): input short: `0x8` only when some input is
  left unconsumed (a superframe cut short); no room: `0x10` only when the job decoded nothing and
  wrote nothing; otherwise 0.
- **PCM**: LibAtrac9's own samples, byte for byte, in the encoding asked (test: S32 and float
  against `Atrac9DecodeS32` / `Atrac9DecodeF32`). **Not settled**: the fork's S32 is on the S16
  scale and its float is the S16 value / 32767; a console's is not known; titles D and F ask for
  S16. The stream's own rate (12 to 192 kHz) comes out; the instance resamples only as asked.
  Configurations 6 and 7: S16 is vgmstream's own (`atrac9_decode_pcm16`: rounded half up,
  clamped); S32 and float are the **implementer's choice**: made from its unclamped S16-scale
  samples (`atrac9_decode`) by LibAtrac9's rules (rounded half up, unclamped; divided by 32767),
  so that an encoding has one scale for every config.
- Held PCM, gapless, the resampler and the stream record: the common rules (behaviour.md). The
  gapless total applies to ATRAC9 (mutant m4).

### What the test observes (ATRAC9)

Streams the test writes bit by bit (no ATRAC9 encoder exists): mono, 48 kHz, 6 superframes of 700
bytes (frame bytes 175, index 2: 4 frames of 256 samples, frame sizes 105 / 137 / 169 bytes, then
padding); dual mono, 3 superframes of 800 bytes holding 2 frames (index 1). Reference: the test's
own frame-by-frame LibAtrac9 decode (exact). FR = 512 bytes, one mono S16 frame.

| Case | Expected |
|---|---|
| a run before Initialize; 3 parameter bytes; byte 0 `0xFF`; the verification bit set | `0x1`; `0x4`; `0x4`; `0x4`, and a run still answers `0x1` |
| byte 0 `0x30`; a RIFF/WAVE header at a superframe's start | stop each |
| vibration (vgmstream's decoder; zeros, whose reading follows from its code, cited in `test_ajm.c`): configuration 7 at rate index 7 with 6-byte superframes; 6 with 3-byte; 6 at rate index 4 | each 0; an all-zero superframe gives `0x18`, 2 channels of 256 samples (1024 bytes) for 6 bytes; 1 channel of 256 (512 bytes) for 3; 128 samples at index 4; the PCM equal to vgmstream's own decode |
| vibration refusals: configuration 7 at rate index 0; a reserved bit set | `0x4`, the instance not initialized (a run answers `0x1`) |
| vibration, the refused-frame rule: a 4-byte superframe of zeros (padding byte 0, not `0x01`); then the block with a `0x01` padding byte; a 2-frame superframe of zeros (the second frame's id 0) | `0x2`, 4 consumed, nothing out; then `0x18`, 512 out, vgmstream's decode; `0x2`, 6 consumed, the first frame's 512 bytes out |
| vibration, a 2-frame superframe of 8 bytes (configuration 6, 4 frame bytes; frame 0 the zero block, frame 1 the same with frame id 1, then two `0x01` padding bytes, derived in `test_ajm.c`): whole in one job; split with room for one frame, the rest in a second job | `0x18`, 8 consumed (the decoder's 3 + 5, not the average 4: mutant m1), 1024 out; split: `0x10`, 3 consumed, 512 out, then `0x18`, 5 consumed, 512 out; the PCM vgmstream's decode of the superframe (one frame per job fails it: mutant m3) |
| vibration, S32 / float against S16 of the same superframe | on the in-range samples, S32 equal to S16, float × 32767 within 0.502 of it (0.5 the rounding, 0.002 the float's own; derivation in `test_ajm.c`); control: S32 against S16 one sample later |
| vibration, S32 / float, ClearContext | vgmstream's samples by the rules above, exact; a second superframe differs from a fresh decoder's, after ClearContext it equals it |
| a superframe per job, room 4 FR, six jobs | each `0x18`, internal 0, 700 consumed, 2048 written, the running count (1024 more each job); 24 sideband bytes only; the PCM exact; nothing held after |
| room 2 FR on the first superframe, then the rest of it with room 4 FR | `0x10`, the two frames' bytes consumed, 1024 written, count 512; then `0x8`, the rest and the padding consumed, 1024 written, count 1024; the PCM of both jobs is the superframe's |
| 699 bytes with room; 699 bytes with no room; 700 bytes with room FR - 1; no input | `0x8` nothing consumed or written, count 0; `0x18` nothing consumed; `0x10` nothing consumed or written; 0, nothing |
| 3 superframes, room 12 FR; the next 3, room 13 FR | `0x18`, 2100 consumed, 12 FR, count 3072, exact; `0x8`, 12 FR written |
| DecodeSplit: inputs of 50, 650 and 700 bytes, outputs of 1001 and 8 FR - 1001 bytes | `0x18`, 1400 consumed, 8 FR across both outputs, exact |
| a superframe whose second frame claims to be a superframe's first, then the next superframe | `0x2`, one frame (FR) written; consumed: **the whole superframe, 700**, and the job ends there (the refused-frame decision); then the input resubmitted from that offset, the next superframe: `0x18`, 700 consumed, the PCM of a fresh decoder's decode of it alone |
| gapless total 700, skip 100, reset; then the next superframe; then (0, 0, reset) and the third | `0x8`, 700 consumed, 1400 bytes written (the decode's samples 100..799), count 700; `0x8`, 700 consumed, nothing written, count 700; `0x18`, 4 FR written, count 1024, the same decoder's PCM of the third superframe |
| a superframe, ClearContext (0), then the third superframe | `0x18`, count 1024, the PCM of a fresh decoder on the third superframe alone |
| S32 (flags `0x1088`) and float (`0x1108`), one superframe, room 4096 bytes | `0x18`, 4096 written, byte-equal to LibAtrac9's S32 / float output |
| dual mono (flags `0x1010`), 3 superframes in one job | `0x18`, 2400 consumed, 6144 written, count 1536, interleaved exact (and the `check` log lines of behaviour.md) |
| ratio 1.5, two superframes a job each, room 4 FR | each result 0 and 700 consumed; resampled output (exact values: see behaviour.md) |

**Controls the rewrite must keep.** `system/Makefile` builds `test_ajm_m1` to `m6` with
`-DAJM_MUTATION=<n>` on `libs/ajm.c`; each must make `test_ajm` fail (prerequisites of `check`).
The rewrite provides the switches, each undoing one behaviour: m1 a frame's consumed bytes taken
as the superframe's bytes divided by its frames instead of LibAtrac9's count; m2 no `0x10` when the
input ran out too; m3 one frame per job; m4 the gapless total not applied to ATRAC9; m5 ClearContext
keeping the ATRAC9 decoder; m6 the decoded count counting skipped samples; m7 (added 2026-12-08) Start not checking a batch
record's size; m9 (added 2026-12-11) configurations 6 and 7 sent to LibAtrac9 (exactly the 24
"vibration" checks must fail; it runs once, in its own exact-count block). The guard mutants
`test_ajm_g1`-`g6` (`-DATRAC9_GUARD_MUTATION`) live in `system/libs/libatrac9/` and do not change.
