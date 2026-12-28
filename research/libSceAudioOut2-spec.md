# libSceAudioOut2 specification (Part III step 5, 2026-11-07)

Scope: the libSceAudioOut2 functions title A calls, as Ariel supplies them
(`system/libs/audio_out2.c`), over the SDK's audio port (`sdk/include/ariel/audio.h`, no API change).
Title A's executable imports 13 of them: Initialize, UserCreate, UserDestroy, ContextResetParam,
ContextQueryMemory, ContextCreate, ContextDestroy, ContextAdvance, ContextPush,
ContextGetQueueLevel, PortCreate, PortDestroy, PortSetAttributes (NIDs resolved against AnyPS5's
names; `tools/ps5scan`). Its sound engine is FMOD: it starts a thread named "FMOD AudioOut2 thread".

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone, for the ContextResetParam defaults, QueryMemory's 0x10000 and type 1 read as S16.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceAudioOut/src/AudioOut2Context.cpp`, `AudioOut2Port.cpp`, `AudioOut2User.cpp`,
`AudioOut.cpp`, the types in `core/libs/SceTypes.hpp`, and its note
`docs/dev/debt/libSceAudioOut.md`, which records firmware 13.60 measurements for some calls). Kyty
`4733b7e` has no AudioOut2 (it is the PS4's libSceAudioOut). Nothing here was measured by Ariel on a
PS5.

**The model.** A title creates one context with a grain (`num_grains` frames at 48000 Hz) and a
queue depth, then ports on it, each with a type and a data format. For every grain it gives each
port one buffer of PCM (port attribute 0) and, when it changes, a gain per channel (attribute 1);
`ContextAdvance` completes the grain from every port and `ContextPush` queues it for the output; a
blocking Push is the title's audio clock. The console mixes the ports and owns the device.

**Ariel.** The library owns the process's one SDK audio port (decision 3A of
`sdk/PROPOSAL-audio.md`), stereo float, 48000 Hz, a block of 256 frames, from the first context
created to the last one destroyed; one mixer thread sums every context's ring into it (section
"Several contexts: one mixer"). The SDK converts to the device's S16 and its write blocks until the
device takes the block. Without a device (none free) every context's Push keeps a grain's time on
the monotonic clock and nothing is heard, which the run prints.

## The structures (AnyPS5 `SceTypes.hpp`)

- `AudioOut2ContextParam`, 64 bytes: `max_ports`, `max_object_ports`, `guarantee_object_ports`,
  `queue_depth`, `num_grains`, `flags`, 10 reserved words.
- `AudioOut2PortParam`, 64 bytes: `u16 port_type`, `u16 pad`, `data_format`, `sampling_freq`,
  `flags`, `u64 user_handle`, 10 reserved words.
- `AudioOut2Attribute`, 24 bytes: `attribute_id`, a reserved word, `const void *value`,
  `u64 value_size`.

## sceAudioOut2Initialize

- `int f(void)`. A repeat answers `0x80268004` (firmware 13.60, AnyPS5's note).
- **Title A** (`eboot.bin+0x1bfe56a`): once, after the Ajm set-up.

## sceAudioOut2UserCreate / sceAudioOut2UserDestroy

- `UserCreate(u32 user id, u64 *handle)`: handles from 1 (AnyPS5; the console's handles are
  pointers, its note says); a null pointer answers `0x80260502`. The id is not checked.
- `UserDestroy(handle)`: 0, known or not (AnyPS5).
- **Title A**: `UserCreate(0xff, ..)` -> 1 (0xff, not the logged-in user's id `0x10000000`: its
  meaning is not known).

## sceAudioOut2ContextResetParam / sceAudioOut2ContextQueryMemory

- `ResetParam(*param)`: zero, then `max_ports` 16, `queue_depth` 1, `num_grains` 256 (AnyPS5's
  defaults, not known to be the console's); null answers `0x80260502`.
- `QueryMemory(*param, u64 *size)`: `0x10000` (AnyPS5's value); Ariel keeps nothing in the buffer.

## sceAudioOut2ContextCreate / sceAudioOut2ContextDestroy

- `Create(*param, void *buffer, u64 size, u64 *handle)`: a zero grain or depth takes 256 / 1
  (AnyPS5). Null pointers answer `0x80260502`. The handle is the slot + 1 (AnyPS5 uses a pointer;
  the console's value is not known).
- **Several contexts** (since 2026-12-07, title F): the module keeps a table of **32** contexts
  (AnyPS5's note on the firmware 4.03 module, `docs/dev/debt/libSceAudioOut.md:137`: Terminate
  walks 32 slots and destroys each live one; rank 3, the table's size, not a measured refusal). A
  33rd context stops the run: no source gives its answer. In AnyPS5 each context has its own grain,
  queue, Push and output (rank 4); how the console mixes several contexts' sound has no source.
  Since 2026-12-07 (the author's decision) every context plays through one mixer: section "Several
  contexts: one mixer". Until then only the first context could hold a port that plays.
- Ariel stops the run on a grain that is not 256..2048 frames in steps of 256, more than `0x20`
  ports, more than `0x100` object ports (`0x80` until 2026-12-23) or a queue depth above `0x10`.
  Source: the 13.60 module's low-latency path as AnyPS5 `1891347` reads it
  (`src/AudioOut2Low.cpp:14-20`, rank 4), which answers `0x8026800d` (grain) and `0x80268001` (the
  others) there, but for the object ports: `0x80` there, `0x100` here from title I (section "Title I"). The
  standard ContextCreate's checks have no source (AnyPS5's own `:368` bound is its 250 ms queue),
  so Ariel answers no error: it sizes its tables from these bounds and stops past them.
- `Destroy(handle)`: the ports go with the context; the last context closes the SDK port (it plays
  out what it holds); an unknown handle answers `0x80260503`.
- **Title A**: `max_ports` 10, `max_object_ports` 64, `guarantee_object_ports` 0, queue depth 2,
  grain 256 (5.33 ms), flags `0x1` (meaning not known, recorded), the buffer `0x10000` bytes.
- **Title F** (read statically 2026-12-07; run `20261207-seventh` stopped at its second context):
  three call sites. The engine's audio output (`eboot.bin+0x67d70bf`, thread "AudioOutputThread"):
  11 ports, depth 1, grain 1024, flags 1, a blocking Push. The controller haptics
  (`+0x6c0ccae`, thread "HDVibrationUpdateThread"): `Initialize` again (it takes `0x80268004` as
  success), 5 ports, no object ports, depth 1, grain 1024, flags 1; on a non-zero answer the
  haptics stay off (no retry). Per connected pad it creates a type 6 port, format `0x200`
  (stereo float), flags = the slot << 8; with no port it sleeps 8 ms and loops without touching
  the context; with ports it reads `GetQueueLevel(ctx, NULL, &available)`, sets attribute 0 on each
  port, `Advance`, and a blocking `Push` whose answer it does not check. Both contexts are
  destroyed at teardown. The third site, Wwise (run `20261207-tenth`, :2009-2017): 16 ports, 128
  object ports, depth 4, grain 512, flags 1, then a type 0 port in format `0x880` on it, while the
  first context keeps pushing (~45 `PortGetState` a second, inferred); it stopped there until the
  mixer (`private/games/titleF-logs/static/audioout2-mix-facts.md`).

## sceAudioOut2PortCreate / sceAudioOut2PortDestroy

- `Create(u64 context, *param, u64 *handle)`; handles from 1 (AnyPS5). An unknown context answers
  `0x80260503`, null pointers `0x80260502`.
- `data_format` (firmware 13.60 for the main type, AnyPS5's note): bits 8-11 the channels, 1, 2, 8
  or 12; bits 0-6 the sample type, 0 or 1; bit 7 only with 8 channels. Bit 7 without 8 channels
  answers `0x80268001`, another channel count or sample type `0x8026800E`; both write -1 to the
  handle. Type 0 is read as float and 1 as S16 (AnyPS5's reading, not measured).
- Port types: 0 (main) and 1 play in the main mix. AnyPS5 routes every type but its controller ones
  (3 speaker, 6 vibration) to the main mix; libSceAudioOut calls its type 1 BGM (AnyPS5
  `AudioOut.cpp`), whether AudioOut2's 1 is the same is not known. Type 1 takes the main type's
  format checks (not measured for it).
- The controller's ports (AnyPS5 `src/AudioOut2PadMix.hpp:7-8`, `AudioOut2PadMix.cpp:50-54`), 1 or
  2 channels: type 3 the pad's speaker, type 6 its vibration (the DualSense takes haptics as
  audio). With no pad device AnyPS5 plays the speaker in the main mix (gain 1) and drops the
  vibration (`AudioOut2Port.cpp:147-151`); Ariel, with no output to the pad yet, does the same
  (2026-11-08: title A opens a type 6 port, `0x200`, user 2, as its first level starts,
  `20261108-175405-system-kms`). `test_audio_out2`: the vibration not heard, the speaker in the
  mix; the control (the mix with the vibration in it) seen.
- Bit 7 with 8 channels (`0x880`, title F's Wwise port) is accepted on 13.60 (AnyPS5 `1891347`
  `tests/AudioOut2PortLayouts.cpp:366`, its note `libSceAudioOut.md:120`); what it changes has no
  source. Ariel reads it as the plain 8-channel layout and folds it like any 8-channel port (the
  author's decision of 2026-12-07, a known deviation). The only hint is the PS4's `_8CH_Std`
  formats, the pairs 4-5 and 6-7 swapped (shadPS4 `8317cf4`
  `src/core/libraries/audio/audioout.cpp:98-101`); under the fold below both pairs go to their own
  side at -3 dB, so that swap would not be heard. Until 2026-12-07 it stopped the run.
- A context holds `max_ports + max_object_ports` ports: the low-latency path's memory holds that
  many port slots (`AudioOut2Low.cpp:23`), so object ports are a pool beside `max_ports`. Type
  `0x100` is an object port (title I), but how the console counts the two kinds has no source: any
  port takes a slot of the sum (a known deviation: a console may refuse a 17th bed port on 16). A
  port past the sum stops the run (the console's answer is not known). A port handle carries its
  context's slot (bits 9 and up) and its own (bits 0-8), plus 1.
- Types 2 and `0x100`: section "Title I". Ariel stops the run on another type and on a rate other
  than 48000 Hz (whether the console resamples is not known).
- The stereo fold (not the console's downmix, which no source gives; the levels since 2026-12-21:
  `research/clean-room/av-audio.md` 3.11): L R C LFE Ls Rs Lb Rb Ltf Rtf Ltb Rtb; C and the surround
  pairs at -3 dB (0.7071, ITU-R BS.775-3), the height channels at -3 dB (Ariel's own choice), each
  into its own side; LFE dropped. Mono feeds both sides at full gain.
- `Destroy(handle)`: an unknown handle answers `0x80260503`.
- **Title A**: two ports, type 0 and type 1, both `0x200` (stereo float), 48000 Hz, flags 0, the
  user from UserCreate.

## Title I

256 object ports in a context, object ports (type `0x100`), type 2 ports, the mix's cost and their
tests (2026-12-23): `research/libSceAudioOut2-spec/title-i.md`.

## sceAudioOut2PortGetState (`gatEUKG+Ea4`, lot 11, 2026-11-10)

- `f(u64 port, AudioOut2PortState *state)`, the state 64 bytes (`SceTypes.hpp:553-562`):
  output `u16`, channels `u8`, pad, volume `s16`, reroute counter `u16`, flags `u32` at 8, pad,
  6 reserved `u64`.
- AnyPS5 (`AudioOut2Port.cpp:269-281`, level 3): the handle first (`0x80260503`), then a null
  state (`0x80260502`); output 1 (main), the channels of the port's data format, volume 127,
  the rest 0. No console values for a title are known: the one measurement (its note,
  `libSceAudioOut.md:128`; output 0, volume -1, reroute counter 5) comes from a PS5 13.60 payload,
  which does not run in the foreground; titles read the output, channels, volume and flags bit 0.
- **Title C** (`eboot.bin+0x6878a36`) reads flags bit 0 only; its meaning is not known.
- Ariel: AnyPS5's answer; every port plays to the main mix. `test_audio_out2` (80 checks):
  both errors with nothing written, the stereo and mono ports' states, 64 bytes only; control:
  the mono port read as 2 channels is seen as wrong.

## sceAudioOut2PortSetAttributes

- `f(u64 port, const AudioOut2Attribute *list, u32 count)`; an unknown port answers `0x80260503`,
  a null list with a count `0x80260502`.
- Attribute 0: the value holds the grain's buffer address; its size is 8 (titles A and D; AnyPS5
  takes only 8, rank 4) or, since 2026-12-07, the grain's bytes: title F's main sound
  (`eboot.bin+0x68054e0`, read statically) puts the address in an 8-byte slot and the buffer's size
  (1024 frames x 8 channels x 4 = 32768) in `value_size`; a shipped title's only main path, so the
  console takes that size too (rank 5; its check on other sizes has no source). Another size stops
  the run. Title F's other paths: the mono / object ports pass the grain's bytes (1 channel float),
  the haptics and the Wwise sink pass 8. Ariel copies the grain at the
  set (AnyPS5 found a title that clears its buffers after the set and before Advance); up to 16
  copies wait per port, the oldest goes when a 17th comes (AnyPS5). A null address sets nothing.
- Attribute 1: one float gain per channel. AnyPS5 takes exactly `channels` floats; **title A gives
  8 floats (all 1.0) to a stereo port**, so Ariel takes the first `channels` of `channels`..12
  floats (what the console does with the rest is not known).
- Other ids (AnyPS5 saw 5, 8, 9 on object ports) are ignored; the first ones are printed with their
  value words.
- A port with no copy waiting plays silence for that grain. AnyPS5 also repeats a buffer set once
  and rewritten in place; Ariel does not (title A moves through a ring of buffers, AnyPS5's note).

## sceAudioOut2ContextAdvance / sceAudioOut2ContextPush / sceAudioOut2ContextGetQueueLevel

- `Advance(context)`: mixes the oldest copy of every port into a stereo grain, which waits for Push.
  Ariel stops the run at 16 grains advanced and not pushed: AnyPS5 has no limit and keeps them all
  in memory (its note `libSceAudioOut.md:96`), the console's answer is not known. A title that reads
  the queue level never gets there (below).
- `Push(context, u32 blocking)`: the oldest advanced grain, or one mixed now when the title did not
  advance (AnyPS5 does both), goes into the context's ring for the mixer, and Push waits while the
  ring holds `depth` grains or more (section "Several contexts: one mixer"); without a device it
  takes a grain's time on the clock. An unknown context answers `0x80260503`.
- `GetQueueLevel(context, u32 *level, u32 *available)` (changed 2026-11-23, title D): level = the
  grains Advance completed that no Push has taken, plus the grains in the context's ring, rounded
  up (the block the mixer is writing counts until the device took it; without a device the grain a
  Push holds on the clock), at most the queue depth; available = the depth - the level; either pointer may be null. Source:
  AnyPS5 `5e58891` `src/AudioOut2Context.cpp:438` (`6c1efc7` `:391`), which counts the pushed
  grains not yet played and the advanced ones not yet pushed, up to the queue depth. Its note
  (`libSceAudioOut.md:233`) gives the reason: Wwise's sink renders as many frames as `available`
  says, with one Advance for each, while another of its threads does the Push; with the advanced
  grains left out of the level, more than 16 of them piled up. Whether a console counts them is
  not known (the same note). Until 2026-11-23 Ariel answered level 0, available = the depth, which
  only fits a title that advances and pushes on one thread (title A).
- **Title A** (the FMOD thread): SetAttributes (the volume on the first, then the data), Advance,
  Push(blocking 1), GetQueueLevel, once per grain.
- **Title D** (Wwise; context: 16 ports, 128 object ports, queue depth 4, grain 512 = 10.67 ms,
  flags `0x1`; one port, type 0, format `0x800`, 8 channels float), three threads' worth of calls:
  - the sink's start (`eboot.bin+0xc1ada0`): `GetQueueLevel(&level, &available)`, then `available`
    times `Advance` and `sceKernelSignalSema("AkSemaphore", 1)`;
  - per frame (`+0xc1ae70`, and `+0xc1b540`; the stop of `run-20261123-gtt1a` was an Advance on
    the thread "AK::AudioMgr"): `Advance`, then `sceKernelSignalSema`. `GetQueueLevel(NULL,
    &available)` (`+0xc1ef00`) hands `available` to its caller, and `GetQueueLevel(&level, NULL)`
    answers "level is 0" (`+0xc1f210`, `+0xd94a20`); the callers were not followed, AnyPS5's note
    (`:233`) says a Wwise sink renders `available` frames;
  - "AK::AudioOutThread" (`+0xc1ad20`): `sceKernelWaitSema`, `Push(context, 1)`,
    `sceKernelSetEventFlag(.., 1)` (`+0xc1a300`), again. One Push per Advance, never more.
  The title takes `0x80268008` from GetQueueLevel and Advance as success (`+0xc1ade1`,
  `+0xc1ae12`); what that code means there is not known and Ariel never answers it. With the level
  at 0 its renderer advanced `depth` grains at every poll, 10.67 ms of pushes behind: the run
  `run-20261123-gtt1a` stopped at the 16-grain stop.

## The lot of 2026-11-22 (title D): context attributes, speaker report, 3D latency, mastering

Six imports of title D that nothing supplied: ContextSetAttributes, GetSpeakerInfo, Set3DLatency,
MasteringInit, MasteringTerm, MasteringSetParam. Title D's sound engine is Wwise 2023.1.19 (a path
string in its executable).

Sources, level 3: **AnyPS5** `5e58891` (`core/libs/prx/libSceAudioOut/src/AudioOut2Context.cpp`,
`AudioOut2SpeakerArray.cpp`, `AudioOut2System.cpp`, `AudioOut2Mastering.cpp`, its tests
`tests/AudioOut2DeviceState.cpp` and `tests/AudioOut2Latency.cpp`, the types in
`core/libs/SceTypes.hpp:546-596`, and its note `docs/dev/debt/libSceAudioOut.md:80, 105-107,
127-129`, which says what a console confirmed). `6c1efc7` has the same checks and values for these
six (it writes the speaker report without the newer guest-copy guard): no disagreement. Rank 6,
AnyPS5 alone, except where its note records a console (stated per function). New error codes:
`0x80268001` invalid parameter, `0x80268006` not initialized, `0x8026800C` invalid pointer,
`0x80268201` mastering invalid API parameter, `0x80268203` mastering not initialized, `0x80268205`
mastering invalid flag (`AudioOut2Mastering.cpp:12-17`, `AudioOut2SpeakerArray.cpp:174-176`).

"Initialized" below is `sceAudioOut2Initialize`. AnyPS5 also counts libSceAudioOut's
`sceAudioOutInit` (`tests/AudioOut2DeviceState.cpp:134-139`); Ariel keeps the two libraries' states
apart, so a title that only calls `sceAudioOutInit` would read `0x80268006` here (title D calls
`sceAudioOut2Initialize`).

### sceAudioOut2ContextSetAttributes

- `int f(u64 context, const AudioOut2Attribute *list, u32 count)`, the 24-byte attribute of the
  ports.
- AnyPS5 (`AudioOut2Context.cpp:536-544`): an unknown context `0x80260503`, then a null list with a
  count `0x80260502`, then 0 with every attribute ignored. The effect of these attributes on a
  console is not known (its note, `:80`).
- **Title D** (`eboot.bin+0xc1ac95`, right after ContextCreate): one attribute, id 2, value a 4-byte
  1; the result is not read. AnyPS5's note records the same call for the same title.
- Ariel: AnyPS5's answers; nothing is applied, the first 8 attributes are printed with their value
  words (`[audioout2] context ..: attribute ..`).

### sceAudioOut2GetSpeakerInfo

- `int f(AudioOut2SpeakerInfo *info, u32 flags)`. The record, 80 bytes (`SceTypes.hpp:572-585`):
  `u8 type`, `u8 pad`, `s16 pad`, `u32 available_bits` at 4, `u32 flags` at 8, `u32 pad`, then 16
  `{ s16 azimuth, s16 elevation }` at 16.
- AnyPS5 (`AudioOut2SpeakerArray.cpp:173-194`), checks in this order: not initialized
  `0x80268006`, a null pointer `0x8026800C`, flags above 1 `0x80268001`; nothing is written on an
  error. The answer: type 0, available bits `0x3`, slot 0 (front left) azimuth +30, slot 1 (front
  right) -30, both elevation 0, the 14 other slots -360 / -360, the rest 0.
- Measured on a console (the note, `:127-128`): the type follows the HDMI device type (0 TV, 1 AV
  amplifier, 2 sound bar) and the bits its channels (`0x3` for 2, `0x3F` for 5.1 with the centre at
  0 and the surround pair at +110 / -110, -360 for the LFE); no setting changes the front pair or
  the slots with no speaker. So the answer is what a console set to a 2-channel TV reads, which is
  Ariel's output (the mix is stereo).
- Not modelled, as in AnyPS5: on the console flag 1 needs a certain minimum of a value libkernel
  holds for the process, and is refused under it; nobody has identified what sets that value (the
  note, `:128`). Nor is the answer for an unwritable pointer (`:129`).
- **Title D**: called from `eboot.bin+0xc1d111` and `+0xc1f08a`; arguments not read.
- Ariel: AnyPS5's checks and answer.

### sceAudioOut2Set3DLatency

- `int f(int selector, u32 output)`: two 32-bit arguments, no third (the note, `:105`: the
  arguments and the selector validation "match the system library").
- AnyPS5 (`AudioOut2System.cpp:24-28`, `tests/AudioOut2Latency.cpp:58-69`): an output above 2
  answers `0x80268001`; selector 0 takes outputs 0-2; selector 255 takes outputs 1 and 2 (output 0
  `0x80268001`); any other selector (a user id) `0x80268001`. Nothing is applied; the system's
  initialization and output-availability checks are not reproduced there, nor here.
- **Title D** (`eboot.bin+0xc1ac0b`, between ContextQueryMemory and ContextCreate): selector 255,
  or 0 when a byte of its settings is 0, output 2; the result is not read.
- Ariel: AnyPS5's validation; nothing applied (no 3D rendering stage, see Deviations).

### sceAudioOut2MasteringInit / sceAudioOut2MasteringTerm / sceAudioOut2MasteringSetParam

- `Init(u32 flags)`, `Term(void)`, `SetParam(const AudioOut2MasteringParamsHeader *param, u32
  output, u32 flags)`; the header is one `u32 params_id` (`SceTypes.hpp:594-596`), the parameter
  set behind it is not read.
- `Init` (`AudioOut2Mastering.cpp:28-34, 93-95`): not initialized `0x80268006`; mastering already
  initialized 0, before the flags are looked at; any flag `0x80268201`; else the stage is
  initialized. Read in the PS5 13.60 module. A payload on a PS5 11.60 got the same answers for a
  second Init and for a bad flag, with the second Init looked at first (the note, `:106`).
- `Term` (`:101-105`): `0x80268006`; `0x80268203` when the stage is not initialized
  (initializations are not counted, one Term ends it); else 0. From the 13.60 module.
- `SetParam` (`:139-146`), in order: `0x80268006`; `0x80268203` before Init and `0x80268201` for a
  null parameter (both confirmed on the PS5, the note `:107`); `0x80268205` for flags above 1 (the
  13.60 module, not measured); else 0, any parameter set accepted and nothing recorded. The
  console's checks of `output` are not reproduced.
- **Title D**: `MasteringInit` from `eboot.bin+0xd1ad1b`, `+0xd1ae75`, `+0xd1b979`,
  `MasteringSetParam` from `+0xd206e6`, `+0xd206f8`, `+0xd20740`; arguments not read.
  `MasteringTerm` is imported and no direct call of it was found.
- Ariel: AnyPS5's state and checks. There is no mastering stage (the console's compressor and
  limiter on the title's mix): the parameters are accepted and nothing that is heard changes (see
  Deviations); the first 4 accepted sets are printed with their id, output and flags.
  `MasteringInitEx` and `MasteringGetState` are not imported by title D and not supplied.

## Several contexts: one mixer (2026-12-07, title F)

Title F's Wwise context (the third) opens a port that plays while the engine's context (the first)
keeps pushing; until this step a port that plays on any context but the first stopped the run. The
facts: `private/games/titleF-logs/static/audioout2-mix-facts.md`.

- **The PS5.** The module is a client of a system audio server that owns the output: LoTerminate
  "disconnects from the audio server", Terminate "releases the service handle" (AnyPS5's note
  `libSceAudioOut.md:81`, `:137`, rank 3). How that server mixes contexts (sum, gain, priority) is
  not described anywhere. AnyPS5 opens one host stream per context and lets the host OS sum them
  (`AudioOut2Context.cpp:151-177`, `:383`, rank 4).
- **Ariel (the author's decision of 2026-12-07, option A of the facts file).** The library opens
  the one SDK port when the first context is created and closes it when the last is destroyed
  (no SDK API change: still one port per process). Every context then has a float stereo ring of
  `(depth + 1)` grains, the shape of the speech ring (`system/libs/system_audio.h`). Push writes its
  grain into the ring (after waiting for a grain's room) and waits while the ring holds `depth`
  grains or more: the device is the one clock of every context, whatever its grain. One mixer
  thread (started with the first port, kept for the process's life, idle while no port is open)
  takes one block from every ring, an empty ring adding silence for its context (counted, printed
  the first time and at each power of two from 4096 blocks), adds the system's speech (the mixer is
  the speech's consumer while the port is open), clamps to [-1, 1] and writes the SDK port. It
  writes only while some ring holds a block, so with no pushes nothing reaches the device, as
  before. The last Destroy enters the closing state, waits for a write in the device to end, then
  closes the port outside the library's lock (the SDK's close drains the device); a ContextCreate
  in that time waits for the close and opens the port again, instead of taking the port about to
  close (its Push would wait forever) or finding the SDK's one port still in use (the clock path).
- **The block: 256 frames.** The grain unit of the 13.60 module's low-latency path (grains of
  0x100..0x800 in steps of 0x100, `AudioOut2Low.cpp:17`), so it divides every grain a context may
  take (titles A 256, D 512, F 1024 and 512) and a ring never splits a block. 5.33 ms a block.
- **The sum's gain: unity, then the clamp.** No source (a known deviation, "Deviations").
- **No device** (`ariel_audio_out_open` refused, e.g. `0x80260002` busy): every context keeps its
  own clock, one grain per Push, until the last is destroyed; the first context created takes the
  speech and drops it on its clock.
- **Ports.** The PortCreate stop for a port that plays on a context other than the first is gone;
  contexts with only vibration ports (type 6) push silence through the mixer.
- **The table.** Ports are kept per context, `max_ports + max_object_ports` slots allocated at
  ContextCreate (at most 0x20 + 0x100 = 288, PortCreate); a port's PCM queue is allocated when the
  port is created. Title F's 11 + 5 + 16 + 128 = 160 ports fit. A ring costs `(depth + 1) x grain x 8`
  bytes (title F: 16 KB, 16 KB, 20 KB).

## sceAudioOut2UserGetSupportedAttributes (`iE8trxPKnAg`, 2026-12-07, title F)

- **The PS5** (AnyPS5 1891347's note `docs/dev/debt/libSceAudioOut.md:105`, read from the PS5
  module, rank 3): `(user handle, uint32 *context mask, uint32 *port mask)`, the handle
  pointer-sized and both outputs optional. Handles 0 and -1 answer `0x80268010` before the outputs
  are looked at; two null outputs answer `0x80268001`. The console's masks depend on the SDK and the
  device; no source gives their values. Bit n of a mask is attribute id n: the Lo core's writable
  mask `0x603` is ids 0, 1, 9 and 10 (the same note, `:148`).
- **Ariel** (the title F track's decision of 2026-12-07, `docs/DECISIONS.md`): the masks say what
  this device applies. Port mask `0x3`: ids 0 (the PCM buffer) and 1 (the gains), the two
  `sceAudioOut2PortSetAttributes` applies; ids it logs and ignores (title F's 2, 3 and 8) are not
  in it. Context mask 0: `sceAudioOut2ContextSetAttributes` takes every id and applies none. Each
  output alone is written; nothing is written on an error. Any other handle is taken without a
  lookup, an assumption: the note says only that native handles are pointers a host registry
  cannot validate, and whether the console checks one is not known; this library does not check
  user handles elsewhere either (`sceAudioOut2UserDestroy` answers 0 for any handle,
  `sceAudioOut2PortCreate`'s user handle is not read).
- **Title F** (eboot va `0x7930bce`, the audio manager's update, only when a settings byte is set)
  passes both outputs, tolerates a non-zero answer, never reads the context mask and reads only
  port bit `0x100` (id 8), broadcasting its change to listeners: with Ariel's answer it sees the
  bit clear.

## Deviations (also in `docs/PS5-ALIGNMENT.md`)

- No mastering stage: `sceAudioOut2MasteringSetParam`'s compressor / limiter parameters are
  accepted and not applied, so the title's mix leaves at the level the title made it (AnyPS5 does
  the same). Context attributes and the 3D latency selector are accepted and not applied: Ariel has
  no 3D rendering stage, and no source says what the console does with a context attribute (lot of
  2026-11-22).

- The mix is the library's, on the process's one SDK port; the console's system mixes. Every
  context is summed at unity gain and the sum clamped to [-1, 1]: no source gives the console's sum
  (AnyPS5 opens one host stream per context at gain 0.5 and lets the host OS sum them,
  `AudioOut2Context.cpp:50`, :257-258, :383). An empty ring is silence for that context. Format bit
  7 is read as the plain 8-channel layout; object ports and bed ports share one pool of
  `max_ports + max_object_ports` (PortCreate).
- A non-blocking Push waits too (for the ring's room, then while it holds `depth` grains). The
  queue level counts the grains advanced and not pushed and the grains in the ring (2026-11-23,
  2026-12-07); what the device still holds after the mixer's write returned is not counted. The console counts grains not yet played and refuses a non-blocking Push on
  a full queue (AnyPS5 answers `0x80260507` there, `AudioOut2Internal.hpp:44`; not measured).
- A blocking Push with no completed grain, on a context that has advanced before, mixes a grain
  itself; AnyPS5 waits for the next Advance there (`5e58891` `AudioOut2Context.cpp:460-465`). No
  title seen does it (title D pushes once per Advance, by a semaphore).
- `sceAudioOut2UserGetSupportedAttributes` answers this device's masks (port `0x3`, context 0),
  not the console's, which no source gives (2026-12-07, above).
- No output to the controller: a type 3 port (its speaker) plays in the main mix and a type 6 port
  (its vibration) is taken and dropped, as AnyPS5 does with no pad device (PortCreate above;
  this line said "stop the run" until 2026-11-13, C5).

Title F's main context (until 2026-12-07 silent: its data attribute was ignored) sets attribute
1 as 8 floats on its 8-channel port and attribute 0 in the form above (`eboot.bin+0x68054e0`). Its
mono / object-port path (`+0x67d752b`, not reached in run `20261207-seventh`) sets
`{1, one float, 4}`, `{0, the slot, grain x 4}` and `{8, u32}`; object ports also ids 2, 3 and 8
(their meaning not known).

## Test (`system/test_audio_out2.c`, 206 checks, in `make -C system check`)

Supported attributes (2026-12-07, 17 checks): handles 0 and -1 answer `0x80268010`, also with two
null outputs (the handle first); two null outputs `0x80268001`; nothing written on an error; both
outputs, each alone (the other left as planted), a handle never created; the port mask `0x3` with
bit `0x100` clear, the context mask 0. Control: port masks `0x103` and `0x1` fail the mask check.
Hand mutants, each failing: port mask `0x103` (2 bad), context mask 4 (2 bad), the null-output
check before the handle's (2 bad), -1 not refused (3 bad), the other output written (a crash).

Attribute 0's size (2026-12-07, 4 checks + the mix): the stereo float port's data (the size the
grain x 2 channels x 4 bytes, title F's form on several channels) and the mono S16 port's (the
grain x 2 bytes) are both heard in the mix below; later sets use the 8-byte form; sizes of twice
the grain, 4 and 0 stop the run. Control: the grain's bytes - 2 stops. Mutants (by hand): only 8
taken, any size taken, the old ignore, the channels or the sample bytes left out of the size: each
fails.

Several contexts, one mixer (2026-12-07, 26 checks, each case in a child killed after 10 s; the
fake device can hold its write, as a full device would): title F's haptics context (handle 2, no
second device open, a type 6 port, its pushed grain heard as 1024 frames of silence); a type 0, 1
and 3 port on a second context heard (control: type 5 still stops); title F's pair, a 1024-grain
depth-1 stereo context and a 512-grain depth-4 `0x880` context pushing on two threads, the device
held until both rings fill: every frame of each heard once, some summed, nothing else, blocks of
256 (control: a device that heard one context alone fails the check); one context that stops
pushing does not starve the other; backpressure: a Push waits while the held device keeps its ring
full (also that check's control); the system's speech mixed into the blocks (control: the context
alone is not what came out); `0x880` taken, 8 channels, folded to the device words (control: the
LFE folded in is seen); 16 + 128 ports give 144 slots, a freed slot is taken again (control: the
145th stops); the bounds (0x20 / 0x100 / 0x10 / 2048 taken, one past each and grain 384 stop); the
port open while a context lives, closed with the last (the speech detached), opened by the next;
32 contexts and the 33rd stops; without a device a second context with a main port on its own
clock, nothing written (control: 30 pushes in no time are not a kept clock). Mutants (by hand, each
fails): the mixer takes only the first context, waits for every ring, bit 7 stops, object ports
inside `max_ports`, gain 0.5 per context, no backpressure. `test_tts2_engine` and its 17 speech
mutants pass / fail as before (mutant 1 is now "the mixer does not add the speech").

The mixer's edges (2026-12-07, after the reviews of the 2026-12-07 commits, 5 checks, each in a child): a Push
waiting for room on a context another thread destroys returns while the device still holds the
mixer's write; the last context destroyed during a held write closes the port only after the write
ends; two contexts summed past 1 (+-1.25) give the SDK port a block that peaks at 1 (the test wraps
`ariel_audio_out_output`, since the SDK's own float -> S16 clamp hides the mixer's at the device;
control: the sum is seen there, 32767 / -32767); a ContextCreate during the last Destroy's close
(the fake device holds the DRAIN) waits, then opens the device again and is heard; so does one
while the last Destroy still waits for a held write (its Push returns, 2048 frames heard). Mutants
(by hand, each fails its check): no wake-up in Destroy, no wait for the write before the close, no
clamp, no closing state, the closing state set only after the wait for the write.

The queue level (2026-11-23, 9 checks): 2 grains advanced read level 2 / available 1 at depth 3;
during a Push's device write (the fake device reads the level) 1 advanced + 1 at the device; 1 / 2
and 0 / 3 after each Push; 5 advanced read 3 / 0 (the depth is the ceiling), 0 / 3 once pushed;
title D's pattern on the clock path (a renderer that advances `available` grains and signals a
semaphore, a second thread that pushes one per signal): 40 grains go through, the level reaches the
depth and level + available stays the depth. Control: 17 grains advanced without reading the level
stop the run.

The lot of 2026-11-22 (59 checks): the not-initialized answers of GetSpeakerInfo and the three
mastering calls before `sceAudioOut2Initialize`, with nothing written; the context attribute
errors and title D's attribute; the speaker report's errors, its 80 bytes field by field and the
guard after them; the 3D latency selector table; the mastering state through Init, the repeat, the
refused flags, SetParam's checks in order, Term and Term again. Controls: planted bytes are not
read as the speaker report and a right speaker at +30 is seen as wrong; a null attribute list with
a count, selector 255 with output 0 and SetParam after Term are seen as not accepted.


A fake ALSA device under `ariel_audio_set_sys` keeps the S16 frames the SDK writes. Checked: the
error codes above, the handles, the defaults, the format refusals and the stops, the copy taken at
the set (the buffers are changed after it), the gains (8 floats on a mono port, the first taken)
and the fold of a stereo float port plus a mono S16 port down to the exact device words
(0.625 -> 20479, 0.375 -> 12288), advanced grains pushed in order, silence for a port without a new
buffer, and the clock without a device (30 pushes >= 29 grains, 154.7 ms). With the mixer a Push
may return before the device took its grain (depth above 1): each check waits for the context's
level to fall first. Control: the silence
check must see a grain that has data as wrong.

## On the board

- `20261107-194514-system` (`run-a`, PipeWire holding the device): no device, the clock path; the
  title creates its context, two ports and its FMOD thread, pushes, and goes on.
- `20261107-194718-system` (`run-a` under `shell/with_audio_device.sh`, which takes the device from
  PipeWire with `pw-reserve`, no sudo): the SDK port opened on `0,3`; 4 grains pushed before the run
  ends at the next trap, libSceRtc `18B2NS1y9UU` (name not known) from
  `Il2cppUserAssemblies.prx+0x299db0`, after the title opens its Unity resources.
