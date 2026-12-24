# libSceAudioIn specification (Part III)

Scope: the microphone ports `system/libs/audio_in.c` supplies. The first four rows (title H's,
2026-11-13, C5) are specified in that file's header and in `docs/PS5-ALIGNMENT.md` ("libSceAudioIn
has no microphone"); this file adds the row title E's FMOD imports (lot 3, 2026-11-25) and states
the model once.

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): rank 6, AnyPS5 alone. Sources,
evidence level 3, read, not copied: AnyPS5 6c1efc7 `core/libs/prx/libSceAudioIn/Export.cpp`
(the revision `audio_in.c` follows) and 5e58891 (the same file, later). Kyty 4733b7e has no
libSceAudioIn. Nothing here was run on a PS5.

## The model

The board has no microphone. A port opens as on a console with none plugged in: its silent state
reads 1 ("no device"), each input waits one block of time (`len / freq`) and hands back zeroed
frames. This is class B (no device): the answers are AnyPS5's for a host with no capture device
(`openDevice` returns 0, `GetSilentState` answers `AUDIO_IN_SILENT_STATE_DEVICE_NONE`,
`Input` sleeps to the block's time and zero-fills, 6c1efc7 `:124-162`).

## Functions

| Function | NID | Used by | Ariel |
|---|---|---|---|
| sceAudioInOpen | `5NE8Sjc7VC8` | H, E (libfmod.prx) | checks `:84-90` (type 0/1, index 0, len 128/256, freq 48000/16000, in that order), format `:51-60`, a port of eight `:92-104` |
| sceAudioInInput | `LozEOU8+anM` | H, E (libfmod.prx) | one block of time, silence; null dest resets the timing |
| sceAudioInGetSilentState | `BohEAQ7DlUE` | H, E (libfmod.prx) | 1 (no device) |
| sceAudioInClose | `Jh6WbHhnI68` | H, E (libfmod.prx) | the port freed; BUSY during an input |
| sceAudioInAsyncOpen | `3YQ1qY5ePUk` | E (libfmod.prx) | 48000 Hz only, then 128 frames only, then Open's checks and port (below) |

## sceAudioInAsyncOpen (title E, lot 3)

- Source: 6c1efc7 `Export.cpp:188-193`: `freq != 48000` INVALID_FREQ `0x80260103`; `len != 128`
  INVALID_SIZE `0x80260102`; then `checkArguments` and `openPort`, the same as Open. 5e58891
  `:267-272` has the same two checks and its note (`docs/dev/debt/libSceAudioIn.md:37`) calls them
  the PS5 wrapper's validation; the asynchronous scheduling itself is not reproduced there either.
- Ariel: the port is one of Open's eight (handles 1-8 as Open's); its blocks are 128 frames.
  Nothing asynchronous is modelled: with no microphone there is nothing to capture, and Input on
  the port answers as on any other.
- Where the two revisions differ, Ariel follows 6c1efc7 as `sceAudioInOpen` does: 5e58891 numbers
  handles from `0x30000000`, checks length, frequency, then `type <= 5`, accepts more formats
  (`param & 0xf <= 2` with encoding 0 or 0x10), and allocates ports from the last. For FMOD's call
  (below) both give a port; they differ only for types 2-5 and those formats, which no title here
  passes. Open item.
- **Title E's call** (`libfmod.prx`, read statically): one call site, `libfmod.prx+0x101401`, in
  FMOD's record-driver start: user from FMOD's own table, type 0 or 1 (the function returns before
  the call otherwise), index 0, 128 frames, 48000 Hz, format 2 (S16 stereo, `formatOf` `:54`). The
  result is stored and a negative one ends the start with FMOD's own error. Ariel answers a port,
  so recording starts and records silence. FMOD's device enumeration (`+0x100dd2`..`+0x1010c3`)
  uses GetSilentState, Open and Close, already bound. This path runs only when the title starts
  FMOD recording (voice); whether a normal run does is not known from the static read. No named
  stop is on this path.
- Test: `system/test_audio_in` (`async_faults`: the two own checks and their order before Open's,
  Open's refusals, FMOD's call twice, silent state 1, a 128-frame block of silence, the eight ports
  shared with Open, PORT_FULL) and a control that runs it on three defective stand-ins (AsyncOpen
  as plain Open; the length checked first; a ninth port of its own), each of which must show
  faults. The first four rows are checked in `system/test_audio_out`.

## Open

- The console's answers: not measured in any source used here.
- The 6c1efc7 / 5e58891 differences above (types 2-5, formats, handle numbers).
- A real capture device (ALSA) is later work behind an SDK proposal (`docs/PS5-ALIGNMENT.md`).
