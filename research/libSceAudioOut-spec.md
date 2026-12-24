# libSceAudioOut specification (Part III step 6, 2026-11-08)

Scope: the libSceAudioOut (port-based audio out) functions the two titles import, as Ariel supplies
them (`system/libs/audio_out.c`), over the SDK's audio port (`sdk/include/ariel/audio.h`, which
already follows this library's model; no API change). Title B's executable imports 5: Init, Open,
Output, SetVolume, Close; title A's executable 7, adding GetPortState and SetMixLevelPadSpk (NIDs
resolved against AnyPS5's names with `tools/ps5scan`). Title B stopped at `sceAudioOutInit` on
2026-11-07 (`eboot.bin+0x15cfb57`); title A's sound engine uses libSceAudioOut2
(`research/libSceAudioOut2-spec.md`).

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceAudioOut/src/AudioOut.cpp`, the state layout in `core/libs/SceTypes.hpp:648-656`,
and its note `docs/dev/debt/libSceAudioOut.md`, which records firmware 13.60 measurements for Init's
repeat and an index measurement on a payload process). Kyty `4733b7e` is the PS4's library (its codes
are the SDK's). Nothing here was measured by Ariel on a PS5.

**The model.** A title opens a port with a type, a block length, a rate and a format fixed at open,
and hands it one block at a time; Output returns when the port can take the next block, so it is
the title's audio clock. The console mixes every port of every process.

**Ariel.** Decision 3A of `sdk/PROPOSAL-audio.md` gives a process one SDK port. The first port of a
type that plays in the main mix (not the pad speaker, type 4, nor the vibration, 10: they play on
the controller; title B opens its pad speaker port first, 2026-11-10) takes it, opened as float
stereo with the port's length; its blocks are converted in the library. Every other port, and
every port when the SDK port is taken (title A's libSceAudioOut2 context holds it) or refused (no
device, a rate other than 48000, a length the SDK does not take), is paced on the monotonic clock
as AnyPS5 paces a port with no host device (`outputVirtualPort` / `paceVirtualPort`,
`AudioOut.cpp:344-378`: up to 40 ms ahead) and is not heard; the run prints a line per port saying
where it went.

## sceAudioOutInit

- `int f(void)`: 0, a repeat `0x8026000E` (firmware 13.60, AnyPS5's note). Independent of
  `sceAudioOut2Initialize` (AnyPS5: Init after AudioOut2's still returns 0).

## sceAudioOutOpen

- `int f(int user, int type, int index, u32 len, u32 freq, u32 param)` -> a handle 1..32
  (`AudioOut.cpp:458-488`, 395-430).
- Checked in this order: the type (0-4, 10, 126, 127, else `0x8026000A`), `len` 0 (`0x80260006`),
  `freq` 0 (`0x80260008`), the format byte `param & 0xff` above 7 (`0x80260007`); 32 ports open
  `0x80260005`. The user and the index are not checked (AnyPS5's note: a payload process opened
  indexes 1-3, 7, 8, 255, -1). Other lengths and rates are taken (not measured, the note says; PS4
  emulators refuse lengths outside 256..2048 and rates other than 48000).
- Types (AnyPS5's names): 0 main, 1 BGM, 2 voice, 3 personal, 4 pad speaker, 10 vibration, 126 3D,
  127 aux. Formats: 0 S16 mono, 1 S16 stereo, 2 S16 8 channels, 3 float mono, 4 float stereo, 5 float
  8 channels, 6 and 7 the 8-channel "std" orders of S16 and float.
- A vibration port above 2 channels stops the run (AnyPS5 throws). Vibration ports never reach a
  device here (no DualSense output yet: TODO), as libSceAudioOut2's type 6.
- The pad speaker's mix level starts at 11626 (-9 dB), AnyPS5's assumption (its note).

## sceAudioOutOutput

- `int f(int handle, const void *ptr)` -> the port's length (`AudioOut.cpp:504-524`); a handle
  outside 1..32 or not open `0x80260003`.
- The SDK port: the block is converted to float stereo: S16 / 32768, times the channel's volume /
  32768 and the mix level / 32768; mono feeds both sides; 8 channels (order L R C LFE Ls Rs Lb Rb;
  the std formats carry WAVE order, the back pair before the side pair) are folded as
  `research/clean-room/av-audio.md` 3.10 says (C and the surround pairs at -3 dB, ITU-R BS.775-3; LFE
  dropped; AnyPS5's libSceAudioOut lets SDL downmix instead). The SDK's write returns when
  the device took the block; a null block returns at once (the SDK's reading). AnyPS5 waits for its
  host queue to drain on a null block (up to 200 ms).
- A clock port: at most 40 ms ahead of the clock; a null block waits until what was given has played
  (AnyPS5 `paceVirtualPort`).

## sceAudioOutSetVolume

- `int f(int handle, u32 flag, const int *vol)`: null `vol` `0x80260004` first, then the handle
  `0x80260003`; bit i of `flag` sets channel i from `vol[i]` (the std formats read `vol` through the
  same swap); 32768 is unity; no range check (AnyPS5, `AudioOut.cpp:570-594`).

## sceAudioOutGetPortState

- `int f(int handle, AudioOutPortState *state)`: null `0x80260004`, then the handle. The layout is
  AnyPS5's 24 bytes: `u16 output`, `u8 channel`, a reserved byte, `i16 volume`, `u16 reroute_counter`,
  `u64 flag`, `u64 active_state`. The SDK's struct (Kyty's) is 32 bytes; the library writes 24.
- Values (AnyPS5 `AudioOut.cpp:609-648`): main, BGM and 3D output 1 with up to 2 channels; voice and
  personal 0x40 with 1; pad speaker and vibration 4 with 1; aux 0x80 with 0; volume 127; the rest 0.
  AnyPS5's note: a payload process on firmware 13.60 read other values for AudioOut2 ports, so a
  title's are not verified.

## sceAudioOutSetMixLevelPadSpk

- `int f(int handle, u32 level)`: the handle `0x80260003`, a level above 32768 `0x80260014`, a port
  that is not the pad speaker `0x8026000A`; the level is a linear gain on the port (AnyPS5's
  assumption, its note).

## sceAudioOutClose

- `int f(int handle)`: the handle `0x80260003`; the SDK port plays out what it holds and is free for
  the next port that opens.

## Deviations (also in `docs/PS5-ALIGNMENT.md`)

- One port is heard per process (decision 3A); the others, and all of them when libSceAudioOut2
  holds the SDK port, keep time on the clock. The console mixes every port.
- The 8-channel fold is ITU-R BS.775-3's, not the console's downmix, which no source gives.
- No pad speaker or vibration output to the controller.

## Test (`system/test_audio_out.c`, 41 checks, in `make -C system check`)

A fake ALSA device under `ariel_audio_set_sys` keeps the S16 frames the SDK writes. Checked: Init and
its repeat, the open refusals in order, the first main port on the SDK port and the second on the
clock, the volume refusals and a half volume on the left in the device words, a null block, the
clock port's pacing (30 blocks of 5.33 ms take at least 114.7 ms, a null block waits until 160 ms
played, nothing written), the port state of a main and a pad speaker port, the mix level refusals,
the SDK port handed to the next port after a close, an 8-channel float port folded to the device's
two words, 32 ports then PORT_FULL, and no device (the port opens on the clock). Control: the fold
expected with the LFE in the left must fail.
