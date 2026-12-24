# libSceNgs2: the title's software sound mixer

What Ariel supplies of libSceNgs2 and why (`system/libs/ngs2.c`, `system/test_ngs2.c`). The
proposal and its decisions: `sdk/PROPOSAL-ngs2.md`, `docs/DECISIONS.md` 2026-11-09 (option A, the
rule "no instruction swallowed", custom racks).

**Status (2026-11-09): steps 1 and 2 done on the CPU** (step 2 not yet run on the board). Step
1: the system, its racks and voices, every parameter and command decoded, the voice state machine,
the blocks consumed at the console's rate. Step 2: the mix (below, "The mix").

## Sources and evidence

| Source | What it gives | Level |
|---|---|---|
| AnyPS5 6c1efc7 `core/libs/prx/libSceNgs2.native/include/Ngs2Types.hpp` | structures with asserted sizes and offsets, ids, error codes | 2 |
| AnyPS5 `src/System.cpp`, `Rack.cpp`, `Voice.cpp`, `Render.cpp`, `Sampler.cpp`, `Custom.cpp`, `Geom.cpp` | the behaviour of each call, its checks and answers | 2-3 |
| Kyty 4733b7e `source/emulator/src/Audio.cpp:1618-1893` | rack and voices in the title's buffer; the event state machine | 2 |
| Title B's runs `20261109-161758`, `-162546`, `-162840`, `-163306-system` | what a title builds (below) | 1 |

AnyPS5 is GPL-2.0-only: read, never copied. Neither source is the console; where they give no
answer the run stops (the rule).

## The model

A system holds racks; a rack holds voices; a voice is driven by parameter lists (`VoiceControl`)
and commands (`VoiceRunCommands`), and advances at each `SystemRender`, which renders one grain
(`num_grain_samples`, default 256) into the title's buffers. The library runs in the title's
process, on its threads; the title sends the rendered buffers to an audio port itself. The title
owns the memory: `*QueryBufferSize` gives a size, the title passes the buffer to `*Create`, and
Ariel keeps the system, the rack and the rack's voices in it (as Kyty does).

## The 15 calls

| Call | Ariel | Errors (AnyPS5) |
|---|---|---|
| `SystemQueryBufferSize(option, info)` | size of Ariel's system record (176 bytes); null option = defaults (grain 512 max / 256, 48 kHz, 8 voice channels) | out 0x804A8010; option size 0x804A8013; grains 0x804A8311 / 8310; rate 0x804A8051; channels 0x804A8052 |
| `SystemCreate(option, info, *handle)` | the record in the title's buffer; handle = its address | buffer 0x804A8020 |
| `SystemRender(system, buffers, n)` | the mix of the mastering voices into their buffers, every voice advances one grain, block callbacks after the render outside the lock | system 0x804A8201; n > 31 0x804A830B; type not I16L/B, F32L/B 0x804A8050; null buffer 0x804A8251 |
| `RackQueryBufferSize(id, option, info)` | the rack, its voices, per voice its ports, matrices (8 x 8 levels each) and two block lists | blocks 0 or > 32 0x804A8053; peak blocks 0x804A8092; custom buffers 0x804A830B / 8306 |
| `RackCreate(system, id, option, info, *handle)` | as the query; the rack and voices in the buffer | system 0x804A8201 |
| `RackDestroy(rack, info)` | ports patched into it cut; the buffer given back | rack 0x804A8202 |
| `RackGetVoiceHandle(rack, index, *handle)` | the voice's address | rack 0x804A8202; index 0x804A8305 |
| `VoiceControl(voice, list)` | the list walked (`next` is a byte offset, 0 ends it), each parameter classed below | null list 0x804A8360; voice 0x804A8203 |
| `VoiceRunCommands(voice, commands, n)` | 16-byte commands: id (index in the top byte), type, count, value | voice 0x804A8203; volumes alone to a missing port 0x804A8357 |
| `VoiceGetState(voice, state, size)` | sampler 56 bytes, custom sampler 48, submixer 20, the others 8 | voice 0x804A8203; size 0x804A8011 |
| `VoiceGetStateFlags(voice, *flags)` | the published flags | out 0x804A8010; voice 0x804A8203 |
| `GeomResetListenerParam(p)` | front (0, 0, 1), up (0, 1, 0), speed 343 | out 0x804A8010 |
| `GeomCalcListener(p, work, flags)` | the view matrix: rows right, up, front, each with its translation; flag 1 flips right | listener 0x804A8461; flags > 1 0x804A8463 |
| `GeomResetSourceParam(p)` | AnyPS5's defaults (cone 360 degrees, rolloff 1 / 1 / 1e6, levels 1, 2 speakers, format 2) | out 0x804A8010 |
| `GeomApply(listener, source, attrib, flags)` | declared: pitch 1, each channel at `max_level` on its own speaker (AnyPS5's answer); distance, cone, pan and Doppler not modelled | out 0x804A8010 |

## Parameters: the rule's classes

Ids: `Ngs2Types.hpp:92-127`; a parameter's rack is `id >> 16` (0 = every rack). **A** applied,
**D** declared (kept, logged once per rack and id with the caller, not modelled yet), **S** stops
the run (with the id, the size and the caller). Any parameter shorter than its structure stops;
an id of another rack stops; a value whose console answer no source gives stops.

| Id | Name, size | Class |
|---|---|---|
| 0x0001 | matrix levels, 24 | A (clamped to +-4; more than 8 x 8 levels: S) |
| 0x0002 | port volume, 16 | A (clamped to 0-32) |
| 0x0003 | port matrix, 16 | A (-1 = the default map) |
| 0x0004 | port delay, 16 | A for 0 samples, D otherwise |
| 0x0005 | patch, 24 | A (to a mixer voice of the same system; a rack names its voice 0); an input id other than 0: S |
| 0x0006 | event, 12 | A (below) |
| 0x0007 | callback, 32 | A (flags block end 1, block repeat 2; others S) |
| 0x10000000, 0x40010000 | sampler setup, 40 | A for PCM 0x11-0x14, 0x16, 0x18-0x1a and VAG 0x1c; ATRAC9 0x40: S (the Ajm decoder proposal); config data on a type other than I16L, a frame offset or margin: S |
| 0x10000001, 0x40010001 | add waveform blocks, 32 | A (below) |
| 0x10000004, 0x40010004 | exit loop, 8 | A (the first repeating block's repeats to 0) |
| 0x10000005, 0x40010005 | pitch, 16 | A (clamped to 0-4; NaN: S) |
| 0x10000009 | sampler peak meter, 16 | D (mode > 2: 0x804A8093) |
| 0x1000000a | sampler filter, 56 | D on a sampler; 0x804A835A on a custom sampler |
| 0x20000000 | submixer setup, 16 | A (flags: S) |
| 0x20000004 | submixer user effect, 40 | A for a null handler; a handler: S (the title's effect code is not called yet) |
| 0x20000005 | submixer peak meter, 16 | D |
| 0x20010000 | reverb setup, 24 | A (channels 1, 2, 6, 8; the reverb emptied, its values silent until the title's I3DL2) |
| 0x20010001 | reverb I3DL2, 96 | A (clamped, below; a NaN stops; a reflection pattern 1-15 declared: one spacing for all) |
| 0x30000000, 0x40030000 | mastering setup, 16 | A (flags: S) |
| 0x30000004, 0x40030004 | mastering gain, 16 | A (clamped to +-32) |
| 0x30000005, 0x40030005 | mastering output, 16 | A |
| 0x40020000 | custom submixer setup, 24 | A when in = out channels, no flags; S otherwise |
| 0x40001300 + slot | custom filter module, 48 | D; a slot past the modules 0x804A835A; a slot holding another module: S (custom submixer: 0x804A835A) |
| 0x400015xx-0x400020xx | gain, user effect, reverb, delay, user effect 2, pitch shift modules | S (their racks already stop at creation) |
| anything else | | S |

Commands (`Voice.cpp:15-28, 1146-1189`): 2 event, 5 matrix levels (type 0x11, count levels), 6
port volume (type not checked), 7 port matrix (type 3); a wrong type or any other id: S.

## Racks

| Rack | Option (bytes) | Ariel |
|---|---|---|
| sampler 0x1000 | 216 | blocks per voice 1-32, peak blocks 1-256 |
| submixer 0x2000 | 200 | |
| reverb 0x2001 | 184 | reverb size 1 only (S otherwise); on a 48 kHz system only (S otherwise: Ariel's reverberator is sized for it); each voice's state (about 170 KB) in the rack buffer |
| mastering 0x3000 | 184 | |
| custom sampler 0x4001 | 1304 | modules: filter only (S for the others); 1 buffer |
| custom submixer 0x4002, mastering 0x4003 | 1288 | inputs 1-2; custom mastering with modules: S |

A null option gives AnyPS5's defaults (`Rack.cpp:46-90`; none for the custom racks: S). Rack
option flags: no source names a bit and AnyPS5 does not read them; logged once per value, nothing
changes (title B passes 0x40000000). Ariel's own bounds, not the console's: 8 systems, 128 racks,
4096 voices, 32 ports and 32 matrices per voice.

## Voices: events, states, consumption

Events (`Voice.cpp:129-191`, Kyty `Audio.cpp:1823-1856`): PLAY (1) on an empty or stopped voice
starts it (a sampler replays the blocks given since its setup) and sets the in-use flag at once;
a voice with no setup answers 0x804A8351. STOP (2) moves playing or paused to stopped; STOP_IMM
(4) and KILL (8) empty it; PAUSE (16) and RESUME (32) as named; any other value: S.

The flags are published at each render (`Render.cpp:645-654`): empty 0, playing 0x3, paused 0x5
(0x7 from the second paused render on a sampler: AnyPS5's record), stopped 0xB. A stopped voice
renders its last grain and is empty after it. A playing sampler whose data ran out while its last
block list carried CONTINUE adds 0x20 (empty).

A playing sampler advances `rate x pitch / system rate` frames per output sample (the ratio held
to 4), in 32-bit fixed point. Each block plays `num_skip_samples + num_samples` frames (the skip
not counted in the decoded samples), `num_repeats` times in all (UINT32_MAX for ever), with a
callback at each repeat and at its end. A block list without CONTINUE refuses further lists
(0x804A8054); a queue past the rack's block count does too. APPEND joins PCM data to the last
block when it follows it in memory with the same user data; such a block plays by its bytes. A
voice whose data runs out without CONTINUE ends in the grain that takes its last frame.

## The mix (step 2)

Each voice renders a grain, its sources first (pull order, a patch cycle stops the run). A
sampler reads its frames (PCM: the 8 named types, AnyPS5 `Pcm.cpp:30-57`; VAG: classic PS-ADPCM,
16-byte frames of 28 samples per channel, frame-major, filters f0 {0, 60, 115, 98, 122}, f1 {0, 0,
-52, -55, -60} / 64 from psx-spx "SPU ADPCM Samples"; HEVAG predictors 5-127 stop, their table is
not in Ariel's sources) and outputs the linear interpolation between its last two frames (the
proposal's linear resampling: ratio 1 = the input one sample late, exactly). A port adds its
source into a mixer's input with `volume x` the matrix level (`[dest x source channels +
source]`) or the default map (`research/clean-room/av-audio.md` 3.8, into 1, 2, 6 or 8 channels;
other counts stop). Mastering: same count one-to-one, mono into the first channel, else the
default map; `fbw` gain, `lfe` on channel 3 of 6 or 8; F32 as is, I16 x 32767 held to +-32767
and truncated (`Render.cpp:544-579`).

The reverb trace (since 2026-11-12, `sdk/PROPOSAL-ngs2-reverb.md` step 1): `[ngs2] reverb
trace:` lines, 32 at most per process, for each patch into a reverb voice and each port volume on
such a port (the source voice, the port, the volume, the caller), and the I3DL2 values.

The reverb voice (since 2026-11-12, `sdk/PROPOSAL-ngs2-reverb.md` option A): Ariel's own I3DL2
reverberator, not the console's network (the only source for that, AnyPS5, is GPL and not
copied). Kept from the console: the 88-byte I3DL2 block; wet and dry as gains held to 0..32; the
public I3DL2 ranges for the rest, the decay HF ratio held to 0.01..2.0 (AnyPS5); a pattern of 16 or
more is 0; a setup alone is silent; 300 ms of input kept (the delays end there); the LFE channel
takes the dry path only. Ariel's design (constants in `ngs2.c`): the input channels but LFE folded
to mono (1 / sqrt(n)), a room HF one-pole low-pass (gain 1 at DC, room HF at the HF reference), 4
early taps between the reflections delay and the late start normalised to unit energy, 8
parallel feedback combs (29.7-49.9 ms x (0.4 + 0.6 density)) whose loop gain falls 60 dB in the
decay time with a one-pole loop filter for the HF ratio (Schroeder 1962, Moorer 1979, Jot and
Chaigne 1991), each comb weighted so an undamped tail has unit energy, then 4 all-passes per
output channel (gain 0.7 x diffusion, lengths spread per channel); out = dry x input (default map
when the counts differ) + wet x (room x reflections x early + room x reverb x late); -10000 mB is
off. A reverb voice renders while playing, with sources or not (the tail goes on).

Deviations (level 3): no ramp when a level changes (AnyPS5 ramps over the grain); a stopped
voice's last grain has no fade; the reverb is Ariel's own, not the console's sample for sample; the filters and peak
meters are declared; interpolation linear, not AnyPS5's 4-tap windowed sinc.

Deviation (level 3): AnyPS5 reads four frames ahead for its interpolation, so its voices take a
few frames more per grain; Ariel's step 1 counts positions only. The replay list keeps the last
`max_waveform_blocks` blocks (AnyPS5 keeps a ring with a write position).

## Title B (runs of 2026-11-09)

`SystemCreate` with a null option (grain 256, 48 kHz); a custom sampler rack "Default" (flags
0x40000000, 256 voices, 8 ports, 1 matrix, 16 blocks, one filter module, voice state 48 bytes),
a mastering rack with defaults, a reverb rack "Reverb0" of 16 voices; renders F32L stereo, about
182 renders a second on the board (48000 / 256 = 187.5). In its first 50 s no sampler voice
plays (`20261109-162840-system`).

## Tests

`system/test_ngs2` (140 checks; section 12 the reverb trace, its control a patch into the mastering voice; section 13 the reverberator, below): sizes and errors; a 1000-frame block ends in the 4th grain of 256
with one END callback carrying its user data and the voice's callback data; replay; pitch 2 and
24 kHz x 0.5; repeats (REPEAT, REPEAT, END); streaming with CONTINUE (the 0x20 flag, the end);
queue full; pause, resume, stop; commands; a custom sampler with a filter module; Geom. Step 2: a
1000 Hz I16 sine of amplitude 0.5 through the default mono-to-stereo map into F32: 106-107 zero
crossings in 2560 samples (2560 / 24 = 106.7), peak 0.5 x 0.7071 within 1e-3 (I16 rounding is
1.5e-5), every sample 0.7071 x the input one sample earlier within 1e-6; pitch 2: 212-214
crossings at the same peak; port volume 0.5 halves it; two VAG frames equal a reference decode
written in the test (same formula: it checks the layout and plumbing, not the formula).
Controls added: a wrong matrix level (0.5) fails the level check (peak 0.25), a HEVAG predictor
stops. Controls,
each must stop the run: an invented id (0x10000077), a short parameter, a mastering id to a
sampler, an unknown command, a custom rack with a gain module, ATRAC9, an unknown event.

Section 13, the reverberator, on a system of its own (an I16 impulse through a sampler, the reverb
and a mastering into F32): wet 0 dry 1 returns the input exactly; the first reflection of a
20 ms delay at sample 961 (1 + 960, +-1; control: 971 fails); T30 (Schroeder's backward
integration, a line through -5..-35 dB) of a 1.0 s decay 1.001 s and of 2.5 s 2.489 s, both
within 10 % (control: the 1.0 s tail against 2.0 s fails); an HF ratio of 0.5 cuts the tail's
high-frequency share at 0.3-0.6 s from 2.00 to 0.045; with 6 channels out the LFE gets nothing
and channel 0 the tail; a setup alone is silent.
