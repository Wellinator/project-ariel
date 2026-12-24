# Proposal: libSceNgs2, the title's software sound mixer (2026-11-09)

Status: **approved 2026-11-09 (the author: "Prossiga com a recomendação": option A, the state
machine first as its own commit, with the rule below; `docs/DECISIONS.md`).** Step 1 done
(the state machine, timed silence; `research/libSceNgs2-spec.md`). **Step 2 done 2026-11-09**
(the samplers, pitch, matrix, mastering; `20261109-164747-system`); the reverb voice by
`sdk/PROPOSAL-ngs2-reverb.md` (2026-11-12). Left: a heard run by the author. **Amended 2026-11-09**: title
B builds a custom sampler rack (0x4001) with one filter module, so the custom racks are modelled
(the filter module declared, every other module stops; the author chose the recommendation).

**The rule: no instruction swallowed** (added at the author's question, approved with A). Every
`VoiceControl` parameter (the id / size / next list) and every `VoiceRunCommands` command is
decoded and falls in one of three classes, listed per id in `research/libSceNgs2-spec.md` with its
source (`Ngs2Types.hpp:92-121`): **applied**; **declared** (known, not modelled yet: reverb,
filter, peak meter; kept in the voice and logged once per id with the rack and the caller);
**stop** (an unknown id, a wrong size, an unexpected rack such as the custom 0x4001-0x4003:
`ariel_stop` naming the id, the size and the caller). While step 1 renders silence, the voices
still consume their waveform blocks at the right rate (sample positions by rate and pitch, block
ends, loops, block-end callbacks, the stop when it would come), so a title that waits for a sound
to end neither hangs nor skips; the log says the mix does not sum yet, with the voices playing,
every N renders. The test's control is an invented parameter id that must stop the run.

Class D of `research/import-coverage/table.md`,
the first of the D proposals in the approved order (`docs/DECISIONS.md` 2026-11-09). Not an SDK
header change: a new library in `system/libs/`, proposed first because it is the largest audio
path so far and the choice of how much of it to build is the author's.

## Why

Title B's headless run `20261109-150825-system` passes its first DCB and stops at
`sceNgs2SystemQueryBufferSize` (`eboot.bin+0x15d0299`). Title B imports 15 functions of
libSceNgs2 and nothing supplies any of them (`research/import-coverage/status.md`, libSceNgs2). Titles
A and C import none.

## Facts

| Fact | Level, source |
|---|---|
| Title B's 15 imports: SystemQueryBufferSize, SystemCreate, SystemRender, RackQueryBufferSize, RackCreate, RackDestroy, RackGetVoiceHandle, VoiceControl, VoiceRunCommands, VoiceGetState, VoiceGetStateFlags, GeomResetListenerParam, GeomCalcListener, GeomResetSourceParam, GeomApply. No `*WithAllocator`, no custom racks, no `ParseWaveform*` | 1, `ariel-run --coverage` (`private/coverage/unbound.tsv`), names from `system/libs/nid_names.tsv` |
| Title B also opens libSceAudioOut (`sceAudioOutInit`, line 89 of the run log, before Ngs2), which Ariel already supplies over the SDK port | 1, run log `20261109-150825-system`; `research/libSceAudioOut-spec.md` |
| Title B's data pack holds about 106,800 `OggS` page headers and 7,400 `vorbis` identification strings, one `VAGp` and no ATRAC9 marker seen: the title decodes its own Vorbis and gives Ngs2 PCM (to be confirmed by the waveform type in its sampler setup, below) | 1, byte counts on the local dump (the file stays in `private/`); the reading of them is level 3 |
| Ngs2 is a library inside the title's process: the console runs the mix on the title's own CPU threads and the title sends the rendered buffers to an audio port itself. `SystemRender` fills the title's buffers; nothing reaches a speaker without the title's AudioOut call | 2, AnyPS5 6c1efc7 `libSceNgs2.native/src/System.cpp:537-590`, `Render.cpp`; Kyty 4733b7e `Audio.cpp:1809` |
| The model: a system holds racks; a rack (sampler 0x1000, submixer 0x2000, reverb 0x2001, mastering 0x3000, custom 0x4001-0x4003) holds voices; a voice is driven by parameter lists (`VoiceControl`, ids per rack, e.g. sampler setup 0x10000000, add waveform blocks 0x10000001, pitch 0x10000005, mastering output 0x30000005) and events (play 1, stop 2, stop now 4, kill 8, pause 16, resume 32); state flags in use 1, playing 2, paused 4, stopped 8, empty 0x20. Waveforms: PCM in 9 encodings (0x11-0x1a), VAG 0x1c, ATRAC9 0x40 | 2, AnyPS5 `include/Ngs2Types.hpp:60-152` |
| AnyPS5 mixes for real: sampler voices (PCM, VAG, ATRAC9 through its own decoder), pitch, filters, pan matrices, submixer, I3DL2 reverb, mastering, the Geom 3D calls, about 7,500 lines of C++ with 30 test files | 2, AnyPS5 `libSceNgs2.native/` (`wc -l`) |
| Kyty keeps the voice state machine (events move the state at each render) and mixes nothing: the buffers stay as given | 2, Kyty `Audio.cpp:1809-1893` |
| AnyPS5 is GPL-2.0-only: Ariel reads it, never copies it (`private/references/README.txt`) | 1 |

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The mixer the title needs, in C, as the console runs it**: `system/libs/ngs2.c` with the system, sampler / submixer / mastering racks, the voice state machine and events, PCM waveform blocks (the 9 encodings) and VAG, pitch by linear resampling, the voice's port volume and matrix levels, the mastering gain and output into the title's render buffers, and the four Geom calls (listener and source maths, AnyPS5's formulas as the behaviour reference). Reverb and filters accepted and passed through dry at first; ATRAC9 refused with the library's error until the Ajm decoder proposal (next in the D order) | Title B hears its sound as on the console, mixed on its own threads; the layer is the console's (no host mixer in between); about 1,500 lines | Reverb and filter absent at first (the dry signal only), a known deviation recorded in the spec; a 3D-listener reference to read carefully |
| B | **The state machine only** (Kyty's model): handles, voices, events and state flags right, `SystemRender` writes silence | A day's work; B goes on to the next trap at once | Not what the console does: title B is silent; a title that waits on a voice's sample position may misbehave |
| C | A with reverb, filters and ATRAC9 now | The whole library | Twice the work for one title that, by its data, uses none of them; ATRAC9 belongs with the Ajm decoder proposal |

B can come first as A's first step (the same state machine), so the run goes on while the mixing
is written; that is the plan below.

## Plan for A

1. Read title B's sampler setup in a headless run (`[call]` lines of VoiceControl: rack ids,
   waveform type, channels, rate) to confirm the PCM reading above before writing the decoders.
2. `research/libSceNgs2-spec.md`: the 15 calls, their structures with offsets (AnyPS5
   `Ngs2Types.hpp`, cross-checked with Kyty), the parameter ids, events, errors, the buffer sizes
   `*QueryBufferSize` reports.
3. `system/libs/ngs2.c` step 1: system, racks, voices, state machine, render writing silence;
   run-b headless (gfx-ok): the next trap.
4. Step 2: the PCM and VAG sampler, pitch, matrix and port volumes, mastering; the Geom calls.
5. `system/test_ngs2` (CPU, no board): a sine of known frequency in an I16 waveform rendered
   through sampler and mastering, checked by its zero crossings and level within a stated
   tolerance; events in order; a VAG block of a known decode. Control: a voice with a wrong
   matrix level must fail the level check.
6. run-b headless, then a screen run by the author with sound (the B play run).

## To decide

1. Option A (the mixer, reverb / filter / ATRAC9 later), B (the state machine and silence only),
   or C (everything now)?
2. With A: the state machine and silence first as its own commit, so title B's run goes on while
   the mixing is written (recommended), or the mixer in one step?
