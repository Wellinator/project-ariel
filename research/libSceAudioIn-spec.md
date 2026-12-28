# libSceAudioIn specification (Part III)

Scope: the microphone ports `system/libs/audio_in.c` supplies. The first four rows (title H's,
2026-11-13, C5) are specified in that file's header and in `docs/PS5-ALIGNMENT.md` ("libSceAudioIn
has no microphone"); this file adds the row title E's FMOD imports (lot 3, 2026-11-25) and states
the model once. The answers of the first five rows were
replaced on 2026-12-21 (`research/clean-room/misc.md` 3.4: port handles `0x30000000` + index, types up to
5); where the text below differs, that file is right. `sceAudioInHqOpen` (title I) added 2026-12-26,
`sceAudioInIsPadEmbeddedMic` 2026-12-27.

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
| sceAudioInHqOpen | `nya-R5gDYhM` | I | title I's arguments only, then a port of Open's eight (below); any other is a named stop, but for the user, which is not checked, as in Open |
| sceAudioInIsPadEmbeddedMic | `X+4jdIS75P0` | I | 0 for an open port (the author's decision, inferred from the name, not observed on a console), the handle rule for any other (below) |

Both names of title I hash to their NIDs (`tools/ps5scan/ps5scan.py nid()`). The first was found by
hashing a guess, the second in a web search's summary (public NID name lists).

## sceAudioInHqOpen (title I, 2026-12-26)

Source: rank 2, title I's own call sites, read statically (executable addresses). No source read gives
the console library's own checks.

- **The thread** (0x1939670, "MicrophoneThread", one per user) has two modes, chosen by a setting read
  when its object is made (0x1939544):

  | | HqOpen mode, 0x19397bb | Open mode, 0x1939826 |
  |---|---|---|
  | user, type, index | the user, 1, 0 | the user, 0, 0 |
  | frames, rate, format | 128, 48000, 2 | 256, 16000, 1 |

  Both calls take six arguments in the same order. The title's own fields beside them say what they are:
  2 channels at 48000 Hz or 1 at 16000 Hz (0x1939565, 0x1939573).
- **The two handles are one kind**: both results go to the same field, and from there one code path gives
  either to Input, GetSilentState and Close. So HqOpen's port is a port of the library, as Open's.
- **What the thread calls next**, in order: Input (0x19398b3) on two buffers in turn, for ever; it takes
  the answer as a count of frames (times the channels times 2 bytes), gathers 256 frames and computes
  their level. Silence gives level 0 (0x1939ed5 answers 0 before any division). At the end Close
  (0x1939b68), only for a handle that is not negative.
- **Errors**: the open's result is not tested. A negative handle makes Input answer an error, and any
  negative answer of Input ends the thread: it frees its buffers and does not try again. No message.
- **Ariel**: with exactly the title's arguments, a port of Open's eight, so everything in "The model"
  holds for it: silence, one block each 128 / 48000 s. That a console with no microphone opens this port
  too is carried over from Open's model, not measured. All eight ports in use: PORT_FULL, as Open.
- **Unknown, a stop by name**: any other type, index, length, rate or format. A summary of AnyPS5's work seen
  in a web search says the console refuses other lengths and rates with INVALID_SIZE and INVALID_FREQ
  (its source not opened, rank not judged); a specification writer can settle it.
- Test: `system/test_audio_in`: the thread's own sequence, the shared ports, the stops. Controls
  `AUDIO_IN_MUTATION` 3, 2 and 1, each seen by its own check alone. Not run on the board yet.

## sceAudioInIsPadEmbeddedMic (title I, 2026-12-27)

- One argument, the port's handle; one site (0x193a5ab), under the same lock as Input's buffers. The
  title compares the answer with 1 and with nothing else.
- **When**: each frame of one kind of level object (0x1169876), once a microphone object exists, and only when
  GetSilentState has bit 2 clear (0x193a52f). Ariel's 1 has it clear, so the call follows. With no port
  (handle -1) the title takes "yes" without calling.
- **What it does with it**: 1, nothing; anything else, the object handles the player as it does one whose
  silent state has bit 2 set (0x1169883).
- **Unknown**: what the console answers for a port with no microphone behind it, 0 or an error code. No
  source read gives it, and nothing was observed on a console. The title cannot tell the two apart.
- **Ariel (the author's decision, 2026-12-27)**: the pad's embedded microphone is reported as off / not
  available: 0 for an open port, whatever opened it. The 0 is that decision and a reading of the name (the
  port's microphone is not the pad's own), not a sourced answer. Any other handle takes the library's
  handle rule, as in GetSilentState (`research/clean-room/misc.md` 3.4): INVALID_HANDLE or, for a closed
  port, NOT_OPENED; that this function follows it too is carried over from its neighbours.
- **Later**: a pad with a microphone Ariel supports, in a track of its own.
- Test: `system/test_audio_in` (an open port of Open and of HqOpen, both closed, four bad handles). Controls
  `AUDIO_IN_MUTATION` 4 (no handle rule) and 5 (answers 1), seen by that check alone. Not run on the board.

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
