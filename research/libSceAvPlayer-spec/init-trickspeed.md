# libSceAvPlayer: Init and SetTrickSpeed (title I)

Part of [`../libSceAvPlayer-spec.md`](../libSceAvPlayer-spec.md); written 2026-12-26 from the
sources below only (no GPL source was opened). The rest of the player is
[`behaviour.md`](behaviour.md).

## Sources

- **vita-headers** `include/psp2/avplayer.h` (MIT, vitasdk, master 9bd9a56, read 2026-12-26): the
  PS Vita's library of the same name: `SceAvPlayerInitData`, `SceAvPlayerTrickSpeeds` and the two
  prototypes. Another console: it gives names, order and meaning, not proof for the PS5.
- **Title I's executable** (read, not kept): Init called at `eboot.bin+0x1886c71`, SetTrickSpeed at
  `+0x188816a`.
- **Title C's executable**: Init at `+0x686d688`; SetTrickSpeed at `+0x679533b` and `+0x679550c`
  (that player is made with InitEx).

## `sceAvPlayerInit` (`aS66RI0gGgo`): `Handle sceAvPlayerInit(const InitData *init)`

The block is 0x78 bytes and has no size field:

| Offset | Field | InitEx (`this_size` 0x230) | Evidence |
|---|---|---|---|
| +0x00 | memory: object, allocate, deallocate, allocate_texture, deallocate_texture | +0x08 | both titles fill it so; the callbacks' code uses `(object, u32 alignment, u32 size)` |
| +0x28 | files: object, open, close, read_offset, size | +0x30 | both titles |
| +0x50 | events: object, callback | +0x58 | both titles |
| +0x60 | debug level i32 | +0x70 | both write 0; name from vita-headers |
| +0x64 | base priority u32 | none known | title I 705 (0x2c1), title C 0; name from vita-headers |
| +0x68 | output video frame buffer count i32 | +0x228 | both write 6; name from vita-headers |
| +0x6C | auto start, one byte | +0x74 | title I stores one byte, 0; reserved to +0x6F |
| +0x70 | default language `const char *` | +0x68 | title C stores a string pointer; title I leaves 0 |

- **Size.** vita-headers' `SceBool` auto start is four bytes, which with 8-byte pointers would put
  the language at +0x78. Both titles use the one-byte form: title C stores its language at +0x70,
  and title I clears exactly 0x78 bytes of its stack.
- **Result.** The handle, all 64 bits (title I keeps `rax` at `+0x1886c76`), NULL on a failure: both
  titles test it for zero only. The error's code does not reach the title; Ariel logs it.
- **Same as InitEx** (`behaviour.md` 6): the four memory functions are required, else the run stops
  by name; the file callbacks are used when all four are given; no event callback acts as auto
  start. The last rule is InitEx's own evidence (rank 6), carried over: both titles give a callback.
- **No effect in Ariel**: debug level and base priority, each printed in the log.

## `sceAvPlayerSetTrickSpeed` (`av8Z++94rs0`): `int sceAvPlayerSetTrickSpeed(Handle h, int32_t speed)`

- The speed is in percent: vita-headers lists 100 (normal), 200, 400, 800, 1600, 3200 and -800,
  -1600, -3200; 0 on success, negative on an error.
- Title I maps its own 1..7 to 400, 800, 1600, 3200, -800, -1600, -3200 (table at `+0x1fdf770`) and
  any other value to 100; a result that is not 0 is a failure. Title C passes 100 before a Pause and
  its play rate times 100 otherwise; a negative result is a failure.
- **Ariel**: a null player INVALID_PARAMS, as every call (`behaviour.md` 6). 100: OK, nothing changes,
  since the player never leaves the normal speed. Whether a console refuses 100 in some state (no
  source, stopped) has no source; Ariel answers OK in every state. Any other speed stops the run by
  name: which frames, audio and events a console gives then has no source.

## What title I does with the player

Its player class, in the order of a playback; every import it uses is bound now.

| Call site (`eboot.bin+`) | What it does | Ariel |
|---|---|---|
| 0x1886c71 | Init, 6 buffers, no auto start | done here |
| 0x1886ebc | PostInit: demux buffer 0x100000; +0x08 1, +0x10 0x1fff, +0x18 705, bytes +0x1C 6, +0x1D and +0x1E from a table of 16 compute queues | only the first field kept; the rest configure the console's decoder and have no effect |
| 0x1886f02 | AddSource of one path, read through its file callbacks | stops for `.m3u8` only |
| 0x1886f46 | waits, with no time limit, for its Ready handler (0x1887570) | a file with no supported stream (H.264, HEVC, VP9, AAC, Opus) gives the NOT_SUPPORTED warning and no Ready: **this thread waits for ever** |
| 0x1886f75 | SetAvSyncMode 1, when a flag of its own is set | done |
| 0x18876fa, 0x1887734, 0x18877de | in the Ready event: StreamCount, GetStreamInfo (32 bytes), EnableStream of the first type 1 stream | done; audio is never enabled and GetAudioData is not imported |
| 0x1887a71, 0x1887b41, 0x1887ed1, 0x1887f11, 0x1888047, 0x1888123 | Start, Stop, Pause, Resume, JumpToTime, SetLooping | done |
| 0x188816a | SetTrickSpeed | **stops for any speed but 100** |
| 0x188819d, 0x188898c, 0x188762f | IsActive, GetVideoDataEx (104 bytes, on a job thread), Close | done |

- **The picture**: from the Ex record it takes data, timestamp, width, height, the four crops and the
  pitch, never the bit depths, and copies `pitch x height x 3 / 2` bytes from `data` to a texture of
  its own with sceAgcAcbDmaData, on a compute queue (0x18880c6): 8-bit NV12 in one block, readable by the GPU, as Ariel writes it.
- **Its memory** depends on the scene, not on the video: see "The memory the title gives" below.
- **Its read callback** (0x1887430) answers the length asked, not the bytes read, and -1 when its file
  layer reports an error, which also marks the player failed. Ariel asks for 64 KiB at a time, past the
  end of the file on the last read. The test's clips play with a callback that always answers the length
  (a trial, 2026-12-26); whether this title's file layer reports an error for a read past the end is
  open.

## The memory the title gives

Read in title I's executable on 2026-12-26 (rank 2, the title's own code; read, not run). It corrects
an earlier reading, that every video takes its buffers from one 64 MiB pool.

- **One switch, two sources.** A global byte (`+0x42ddf39`, 0 at start, setter `+0x18886e0`) chooses for
  every player, in both callbacks, at each call:

  | Callback | Switch 0 | Switch 1 |
  |---|---|---|
  | allocate (`+0x1887010`) | the player heap, 128 MiB | the global heap, 1366 MiB |
  | allocate_texture (`+0x1887190`) | the player texture pool, 64 MiB | the same global heap |

  Both pools are made once, with fixed sizes (`+0x1888210`). The texture pool serves allocate_texture
  only; the player heap also gives the title 4 KiB per player for its own use. The global heap
  (`+0x188ff70`) is direct memory mapped with protection 0xf3, so the GPU reads it too; the rest of the
  title shares it.
- **Who sets it.** Only the studio logo's scene: on at its entry (`+0x84465f`), before it makes its
  player, and off at its exit (`+0x845f76`), after the player is gone. That scene has four video names
  (one and three short forms), as many as the title has 3840x2160 files. That those four files are
  these four names is an inference: the names come from data files, not read here.
- **A refusal does not come back as NULL.** Each callback asserts on a NULL result (`+0x18871fe`), and the
  global heap's wrapper asserts before it (`+0x1b3fdc6`); the assert ends in a trap (`int 0x41`) unless its
  error dialog is shown and answers 1. So a player that tried for more and went on with fewer
  buffers would end this title: the console's requests fit what each scene gives.
- **What Ariel asks**: N calls `allocate_texture(object, 256, pitch x height16 x 3 / 2)` at Start, N the
  title's count (4 when it is 0 or less, never under 3); with audio enabled, one `allocate(object, 64,
  1024 x channels x 2 x 32)`. Title I enables no audio, so it gets the first kind only.

  | Video | pitch x height16 | One buffer | Six |
  |---|---|---|---|
  | 960x540 | 1024x544 | 835,584 | 5,013,504 (4.8 MiB) |
  | 960x720 | 1024x720 | 1,105,920 | 6,635,520 (6.3 MiB) |
  | 1920x1080 | 2048x1088 | 3,342,336 | 20,054,016 (19.1 MiB) |
  | 3840x2160 | 3840x2160 | 12,441,600 | 74,649,600 (71.2 MiB) |

  The pitch's 256 and the height's 16 are rank 6 (`behaviour.md` 7); at 3840x2160 neither adds a byte.
  The alignment is derived (`behaviour.md` 10). The defaults 4 and 3 are Ariel's choice.
- **The console's own count and size: no source.** vita-headers names the count field and says nothing
  of how many buffers follow from it or how large they are. In titles C, D and F the callbacks given
  to InitEx call engine-wide allocators; no pool of the player's own, so no bound, was found there. Title I bounds the pool case only: 64 MiB for all its players
  outside the logo scene. Title D asks for 6 buffers of 3840x2160 too, and plays on the board with six of
  12,441,600 bytes.
- **Decision**: Ariel keeps one buffer per buffer the title asks for, and a refusal stays NO_MEMORY.
  Going on with fewer buffers has no source and would not help this title.
- **To see on the board**: the logo's line `playing from 0 ms, video stream 0 (6 buffers of 12441600 bytes)`.
  A 3840x2160 video played outside that scene would end in the title's assert instead, and reopen this.

## Test

`test_avplayer DIR init` (28 checks, also in the whole run): the block above with one object per group,
the poisoned bytes past it, 6 buffers, auto start with French audio chosen, then the title's form with
SetTrickSpeed 100 in the middle of the clip and the seven other speeds. Controls:
`AVPLAYER_INIT_MUTATION` 1 (the language read at +0x78) fails the language check alone;
`AVPLAYER_SPEED_MUTATION` 1 (every speed OK) fails the seven speed checks alone.
