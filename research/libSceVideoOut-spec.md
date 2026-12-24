# libSceVideoOut specification (Part III step 5, 2026-11-07)

Scope: the libSceVideoOut functions title A calls, in the order it calls them, as Ariel supplies
them (`sdk/PROPOSAL-agc-runtime.md` option 4A: over the SDK's display, the system keeping the
mode; code in `system/libs/videoout.c`). Title A's modules import 18 functions together. Each
section is added when the title reaches the function.

Sources, evidence level 3, read only: AnyPS5 commit `6c1efc7` (GPL-2.0-only, no code copied),
`core/libs/prx/libSceVideoOut` and its notes `docs/dev/debt/libSceVideoOut.md`, a record
of PS5 measurements (firmware 12.70, from a payload) and of what titles' code shows
("(AnyPS5 note)" below); Kyty `4733b7e` is a PS4 implementation and is not used here.
"(title A)" marks what title A's own code shows.

Error codes (AnyPS5 `include/VideoOutDriver.hpp:34-50`): INVALID_VALUE `0x80290001`,
INVALID_ADDRESS `0x80290002`, RESOURCE_BUSY `0x80290009`, INVALID_HANDLE `0x8029000b`.

## sceVideoOutOpen

- Signature: `int sceVideoOutOpen(int userId, int busType, int index, const void *param)`, the
  handle or an error.
- **Title A** (`eboot.bin+0xadc9c0`): `(0xff, 0, 0, param)` with `param` = words 16, 0, 0, 1, the
  64-bit affinity `0x3e` at +16, zeros from +24 to +88: the same shape AnyPS5's note records for
  another title (`libSceVideoOut.md:30`). It stores the handle and calls
  `sceVideoOutGetOutputStatus` on it next.
- Parameter (AnyPS5 `VideoOutDriver.hpp:60-71`): `{u32 firstWord = 16; u32 setPriority; i32
  priority; u32 setAffinity; u64 affinity}`, the priority and affinity of the console's VideoOut
  service thread, 256..767 and a subset of `0x1fff`.
- Checks in AnyPS5's order (`src/Output.cpp:106-147`): bus `0x20` (PS VR2) answers INVALID_VALUE
  (measured from a non-game process, note :53); then the parameter, the user (255 or 0), the bus
  (0 main, 1 overlay, 2 sub), the index (0). AnyPS5 throws for each of those failures, unmeasured:
  Ariel stops the run with a message. An already open bus answers RESOURCE_BUSY (shadPS4's and
  KytyPS5's answer, unverified, note :51).
- Handle: bus + 1 (AnyPS5 `src/VideoOutDriver.cpp:415-417`), so title A gets 1.
- Ariel records the service thread's priority and affinity (it has no such thread) and opens no
  display yet: the SDK's scanout attaches when the title registers its buffers.
- Test (`system/test_videoout.c`): title A's call gives 1; a second open of the main bus is busy;
  the overlay bus without a parameter gives 2; each refused parameter, user, bus and index stops
  the run; control: the busy answer expected as a handle must be seen as wrong.

## sceVideoOutGetOutputStatus

- Signature: `int sceVideoOutGetOutputStatus(int handle, SceVideoOutOutputStatus *status)`;
  the status is 48 bytes: `u32 resolution; u32 dynamicRange; u64 refreshRate; u64 flags; u64
  reserved[3]` (AnyPS5 `core/libs/SceTypes.hpp:2377-2383`).
- **Title A** calls it right after the open with a pointer into its own state (`eboot.bin+0xadca06`)
  and goes on when it returns 0.
- Values. A PS5 connected to a 4K display was measured before any buffer was registered (AnyPS5
  note :29): `resolution` follows the console's setting, 1 for 1080p and 2 for Automatic; `flags` is
  0; `dynamicRange` is 2 if the display has HDR. AnyPS5 (`src/Output.cpp:62-70`) gives resolution 2
  to modes from 3840 columns or from 2160 lines up and 1 to smaller ones; dynamic range 1 (SDR) or 2
  (HDR); refresh rate 3 (59.94 Hz) for the default output mode, 13 for 119.88 Hz.
- Ariel: the output the system drives is the connected connector's preferred mode, the SDK
  display's own choice (`sdk/src/display.c`), read once without taking the display (the GPU's
  primary node; KMS resource and connector queries need no DRM master). Resolution by AnyPS5's
  rule; SDR (the board's monitor and Ariel's scanout, `docs/BOARD-FACTS.md`); refresh code 3;
  flags and reserved 0. A null status or a handle with no open port: AnyPS5 throws (unmeasured),
  Ariel stops the run. No connected display stops it too.
- Test: 2560x1080 gives 1 and 3840x2160 gives 2, the other fields, exactly 48 bytes written; the
  null status and a closed handle stop.

## sceVideoOutAddFlipEvent

- Signature: `int sceVideoOutAddFlipEvent(KernelEqueue eq, int handle, void *udata)`.
- **Title A** adds its queue "eq to wait flip" on port 1 with a null udata (`eboot.bin+0xadd548`).
- The event (AnyPS5 `src/Event.cpp:21-111`): ident 0 (VIDEO_OUT_EVENT_FLIP), filter -13
  (EVFILT_VIDEO_OUT), flags EV_ADD, the title's udata; a second add for the same queue replaces it;
  after each report it is reset (AnyPS5's reset hook). A finished flip writes `data` = a time
  stamp's low 12 bits | the flips since the last report (bits 12-15, up to 15) | the flip
  argument's low 48 bits (16-63), and counts `fflags` up to 15 (AnyPS5 `Event.cpp:47-66`; its
  `sceVideoOutGetEventData` / `GetEventCount` read those fields back).
- **Difference from AnyPS5**: a flip that finishes while the event is still unreported adds to the
  one record (the count grows, the argument is the last one), as a kqueue record does; AnyPS5
  queues a second record, reported in the same wait. Which the console does is not known; the
  count field is what a title reads either way.
- Errors: a port not open answers INVALID_HANDLE; a null or unknown queue is thrown at by AnyPS5
  (INVALID_EVENT_QUEUE, unmeasured): the run stops.
- Test: two flips before a wait are one record with count 2 and the last argument; reset after the
  report; a new flip counts 1 again; the udata of the last add.

## sceVideoOutGetEventId

- NID `U2JJtSqNKZI`. Signature: `int sceVideoOutGetEventId(const SceKernelEvent *ev)` (AnyPS5
  `src/Event.cpp:171`): which video-out event a reported record is.
- The record's ident for filter EVFILT_VIDEO_OUT (-13) and an ident of FLIP 0, VBLANK 1,
  PRE_VBLANK_START 2, SET_MODE 8 or VRR_STATUS 16 (AnyPS5 `include/VideoOutDriver.hpp:85-89`);
  INVALID_EVENT (`0x8029000d`) for another filter or ident; a null record INVALID_ADDRESS
  (`0x80290002`). None is measured on a PS5 (AnyPS5 `docs/dev/debt/libSceVideoOut.md`): AnyPS5
  and the PS4 libraries of shadPS4 and fpPS4 agree on the first two; the third follows the PS4
  ones, where AnyPS5 throws (level 2).
- **Title A** (`eboot.bin+0x11e541b`) asks it of each record its "Flip Event Queue GfxDeviceAgc"
  reports, after `sceKernelGetEventFilter`, then reads `sceVideoOutGetFlipStatus`.
- Test (`test_videoout.c`, 101 checks with the others): the reported flip record answers 0; a
  user-event record (the control) INVALID_EVENT; ident 16 answers 16, ident 3 INVALID_EVENT; a
  null record INVALID_ADDRESS.

## sceVideoOutIsOutputSupported

- Signature: `int sceVideoOutIsOutputSupported(int handle, uint64_t mode, const void *options, void
  *reserved, uint64_t reserved2)`: 1 supported, 0 known but not available, or an error.
- **Title A** asks for mode `0xd000000a` with no options (`eboot.bin+0x1718a38`) and takes a width of
  `0x1e00` (7680) when the answer is 1, `0xf00` (3840) otherwise: a check for an 8K output.
- Rules (AnyPS5 `src/Output.cpp:72-104, 392-398`): mode 1 (default) supported; mode 15 (119.88 Hz)
  supported when the display runs at 120 Hz or more, else 0 (measured on a base PS5 at 1080p,
  note :27); modes 4, 7, 8, 0xc, 0xd, 0xe, 0x10, 0x11, 0x13 UNSUPPORTED_OUTPUT_MODE (`0x80290016`);
  mode 0x12 answered differently on two consoles (AnyPS5 throws: Ariel stops the run); any other
  UNKNOWN_OUTPUT_MODE (`0x8029001e`). Options when given: word 0 `0x00ff0000`, every word but 3
  zero, else INVALID_VALUE; non-zero reserved arguments INVALID_VALUE.
- Title A's `0xd000000a` gets UNKNOWN_OUTPUT_MODE, so it takes the 3840 path. AnyPS5 answers 0
  for an unknown mode when its host limits the resolution, a host case Ariel does not take.

## sceVideoOutIsFlipPending, sceVideoOutGetFlipStatus

- `int sceVideoOutIsFlipPending(int handle)`: the flips submitted and not yet shown. `int
  sceVideoOutGetFlipStatus(int handle, SceVideoOutFlipStatus *status)`: 128 bytes (AnyPS5
  `core/libs/SceTypes.hpp:2316-2329`: count, processTime, reserved, flipArg, reserved,
  processTimeCounter, gcQueueNum, flipPendingNum, currentBuffer, reserved, submitProcessTimeCounter,
  reserved[7]).
- Measured on a PS5 on a new port with no buffer registered (AnyPS5 note :39): pending 0; the
  status all zero except flipArg and currentBuffer, -1; a null status INVALID_ADDRESS; handle -1
  INVALID_HANDLE without writing. A null status on a port not open is not measured (AnyPS5
  throws): Ariel stops the run.
- **Title A** asks whether a flip is pending right before it sets the flip rate
  (`eboot.bin+0x1719cc8`).

## sceVideoOutSetFlipRate

- `int sceVideoOutSetFlipRate(int handle, int rate)`: 0, 1, 2 (a flip at most every 1, 2, 3
  vblanks), else INVALID_VALUE (AnyPS5 `Output.cpp:177-190`); a port not open is thrown at
  (unmeasured): the run stops. **Title A** sets 0. Recorded for the flips. Port 1's flips are paced at
  `max(the title's rate, the user's cap)` when the user set a frame-rate cap (a deviation,
  `sdk/PROPOSAL-frame-rate-cap.md`); the title's stored rate is never changed by it.

## sceVideoOutSubmitFlip

- `int sceVideoOutSubmitFlip(int handle, int index, int flipMode, int64_t flipArg)` (AnyPS5
  `src/Buffer.cpp:356-380`, `src/VideoOutDriver.cpp:520-527`): index -1 (BLANK) and -2 (BLACK) need
  no buffer, 0..15 a registered one; modes 1..6, all shown at the next vsync there; a full queue (16
  flips) answers FLIP_QUEUE_FULL (`0x80290012`). A port not open, a mode or an index out of range,
  an index with no buffer: AnyPS5 throws (unmeasured), Ariel stops the run.
- **Title A**'s first flip (`eboot.bin+0x1719d17`): it waits on its flip queue until no flip is
  pending, sets flip rate 0, then submits `(1, -1, 1, 0)`, a blank flip, before it has registered
  any buffer, and waits for its flip event.
- Ariel: one worker per port shows the flips in order, each at the first vblank after its
  submission and at least 1 + rate vblanks after the previous one. A shown flip: count + 1, the
  argument, currentBuffer = the index, process time and counter, one fewer pending, then the flip
  event on every queue registered for it. **The vblank**: with no display of Ariel's (the gfx-ok
  runs, where the monitor is shared with the dev PC), a `CLOCK_MONOTONIC` grid at the connector's
  refresh rate ("headless"); the KMS scanout attaches with the title's buffers in a run that owns
  the screen (still to do).
- Test: a blank flip shown within 40 ms with its argument; status count 1, pending 0, currentBuffer
  -1; two flips at rate 0 one vblank apart (judged 12-30 ms at 60 Hz: one period is 16.7 ms); at
  rate 2 three apart (judged >= 45 ms; 50.0 measured); the refusals stop.

## sceVideoOutSetBufferAttribute2, sceVideoOutRegisterBuffers2

- `void sceVideoOutSetBufferAttribute2(attr, u64 pixelFormat, u32 tilingMode, u32 width, u32
  height, u64 option, u32 dccControl, u64 dccClearColor)` fills the 80-byte attribute (AnyPS5
  `core/libs/SceTypes.hpp:2295-2308`: reserved, tiling mode, aspect ratio, width, height, pitch,
  option, pixel format, DCC clear color, DCC control, pad, reserved[3]), everything else zero
  (`Buffer.cpp:127-141`).
- `int sceVideoOutRegisterBuffers2(handle, setIndex, start, buffers, n, attr, category, option)`:
  `buffers` is `{data, metadata, reserved[2]}` per buffer; category 0 uncompressed, 1 DCC (AnyPS5
  `Buffer.cpp:13-108, 153-182`). Measured answers: SLOT_OCCUPIED (`0x80290010`) for a slot already
  registered (note :21); INVALID_VALUE for buffers past slot 15 (note :42). What AnyPS5 throws for
  (a closed port, null pointers, an option pointer, a set / start / count out of range, another
  category, a set in use, an attribute it does not describe: reserved bits, tiling above 1, a
  pitch with tiling 0, an aspect ratio, a buffer option other than 0 or 8, DCC fields on an
  uncompressed buffer, a DCC buffer without metadata or linear, DCC control bits outside
  `0x10026c`) stops the run. Tiling mode 0 is the tiled layout, 1 linear (AnyPS5's checks).
- **Title A** (`eboot.bin+0x3b1238`): pixel format `0x8000000022000000`, tiling 0 (tiled),
  1920x1080, option 0, DCC control `0x48`, then **three buffers, category 1 (DCC)**, in set 0
  slots 0-2, each in its own 0x870000-byte direct-memory block (1920 x 1152 x 4 bytes: the height
  padded to the tiling's alignment, inference). So the first frame needs a scanout of a tiled,
  DCC-compressed buffer: what the board's display engine takes (an AMD format modifier with DCC)
  is to be tested on the board before the KMS path is written.
- **What the title renders into them** (`20261108-104231-system`; the CB registers in
  docs/BOARD-FACTS/scanout-formats.md, "Scanout formats"): SW_64KB_R_X, 8_8_8_8 UNORM, DCC pipe-aligned with
  256-byte compressed blocks, not independent 64B; the CB's DCC base is 0xC000 bytes before the
  registered metadata. The board's display takes 64K_R_X, but its DCC only non-pipe-aligned with
  independent 64-byte blocks (`tests/agc/scanout --formats`, `20261108-103916-part2`). So the title's
  DCC cannot be scanned out as it is. A 64K_R_X buffer without DCC scans out right: the same CRTC
  CRC as the linear picture (`20261108-105812-part2-kms`, `tests/plans/agc-kms.tests`
  `scanout-tiled`).
- Ariel: recorded; a flip of a registered slot is then accepted. With `ariel-run --display` each
  buffer of port 1 becomes a KMS framebuffer of the direct-memory BO behind it (XBGR8888 for
  0x8000000022000000, SW_64KB_R_X without DCC from the plane's IN_FORMATS), and the system sets the
  connector's mode of the buffers' size; the flips go to the screen (below, `20261108-115726-system-kms`).
  Since 2026-11-10 B8G8R8A8 (`0x8000000000000000`, title H) becomes XRGB8888 with the plane's
  64K_R_X modifier for that format: the two differ only in the order of the colour bytes (AnyPS5
  `DisplayFormat.cpp` `DisplayRedLow()` / `DisplayTexelFormat()`; red at byte 0 = XBGR8888, red
  at byte 2 = XRGB8888, `drm_fourcc.h`). Since 2026-12-07 (title F) the 10-bit variants, bit 56
  (`0x0100000000000000`, AnyPS5 `1891347` `DisplayFormat.cpp:9`, `:18-20` `DisplayTenBit()`;
  `:41`: red-low A2B10G10R10, the other A2R10G10B10), become XBGR2101010 (`0x8100000022000000`)
  and XRGB2101010 (`0x8100000000000000`, title F's): the same 2:10:10:10 dword, colour order
  kept (`drm_fourcc.h`); the display engine lists both and takes the non-DCC 64K_R_X modifier for
  any 4-byte format (kernel `amdgpu_dm_plane.c` `rgb_formats`, `amdgpu_dm_plane_format_mod_supported`),
  and Ariel still reads the modifier from the plane's IN_FORMATS for each format, a missing one
  a named stop. The run's sampling reads 30 colour bits for them; `tools/texc --detile` makes
  their frames 8-bit PNGs. Evidence: AnyPS5 only (rank 4; it names the bit `PixelFormatUnormBit`
  and reads it as 10-bit); title F's own colour-buffer format for these buffers was not checked
  (a headless AGC dump of the flip target's `CB_COLOR0_INFO.FORMAT` would show 2_10_10_10); the
  kernel facts are torvalds master's, and the board's kernel decides through IN_FORMATS. Half float and PQ (`0x8100070422000000`, `0x8100070400000000`) still
  stop the run with their value: no title has registered one. On the board (2026-12-07, the
  author's screen runs of title F, private logs `run-20261207-screen1/2`): the primary plane
  took XR30 with the non-DCC 64K_R_X modifier `0x200000000801b02` (three 3840x2160 framebuffers,
  pitch 15360) and the title's flips were shown; the author saw a frame begin before the run
  ended (PlayGo), the colours not judged yet.

## sceVideoOutConfigureOutput

- `int sceVideoOutConfigureOutput(handle, mode, options, reserved, reserved2)` (AnyPS5
  `Output.cpp:400-417`): IsOutputSupported first, an error returned as it is; 0 (known, not
  available) answers UNAVAILABLE_OUTPUT_MODE (`0x80290019`, measured for mode 15 on a 60 Hz
  output, note :27); else the mode is recorded. Mode 15 also needs the title's attribute3 bit 0x40
  there (inferred): Ariel does not read it, so a mode 15 that would be configured stops the run.
- **Title A** asks for mode 15 (119.88 Hz) right after registering its buffers
  (`eboot.bin+0x1719dd5`); on the board's 60 Hz output it gets UNAVAILABLE_OUTPUT_MODE and goes on.

## sceVideoOutSetWindowModeMargins

- `int sceVideoOutSetWindowModeMargins(int handle, int top, int bottom)`: recorded, no margin
  applied (AnyPS5 `Output.cpp:419-428`; note :28: the pane stays the full size); a port not open is
  thrown at (unmeasured): the run stops. **Title A** calls it after its flip rate
  (`eboot.bin+0x171bcc9`).

## Batch 3, title H (2026-11-09)

### sceVideoOutGetResolutionStatus

- NID `6kPnj51T62Y`. `int f(int handle, SceVideoOutResolutionStatus *status)`, 48 bytes: full
  width and height, pane width and height, u64 refresh rate at 16, float screen size in inches at
  24, u16 flags at 28, the rest reserved (AnyPS5 `SceTypes.hpp:2385-2396`, `Output.cpp:273-291`).
- What a PS5 answered (AnyPS5 note `libSceVideoOut.md:28`, 13.40, inside a retail title): 3840 x
  2160 full and pane, refresh rate 3, flags 0, its TV's 60.0 inches, the rest 0; `0x8029000b` for
  handles 0 to 8 with no port.
- Ariel: the size of the output class `sceVideoOutGetOutputStatus` reports (1920 x 1080, or 3840 x
  2160 for class 2: the PS5's output modes, not the board monitor's 2560 x 1080), pane = full (no
  margins applied), refresh rate 3, screen size 0 (EDID's "undefined", as AnyPS5: the monitor's
  size is not read), flags 0; no port `0x8029000b`. A null status stops (AnyPS5 throws).

### sceVideoOutWaitVblank

- NID `j6RaAUlaLv0`. `int f(int handle)`: returns at the port's next vblank (AnyPS5
  `Output.cpp:370-382`: it waits for the vblank count to move). Ariel's vblanks are the flip
  worker's clock grid (the port's flips run on it; before the first flip, a grid started at the
  first wait, at the output's refresh rate, 60 Hz with no monitor). With the screen (`--display`)
  the CRTC's own vblank is not read: the wait is on the grid, within one period of it (open: a
  `drmWaitVBlank` on the CRTC when a title's timing needs it). A port not open stops (AnyPS5
  throws). 0 answered.

### sceVideoOutUnregisterBuffers

- NID `N5KDtkIjjJ4`. `int f(int handle, int setIndex)`: the set and its slots free again (AnyPS5
  `Buffer.cpp:317-345`). A set cannot be taken away while the main bus shows one of its buffers: the
  answer is `RESOURCE_BUSY` (`0x80290009`) and nothing changes. Two homebrew titles measured it, one
  on 12.02 after its flips went idle (AnyPS5 note `libSceVideoOut.md:25`). The overlay and sub
  buses are not measured: Ariel refuses there too. Stops where AnyPS5 throws: a port not open, a
  set out of 0..3 or not registered, a buffer of the set in a flip not yet shown. A slot's
  framebuffer on the screen is removed with it (not the one on the CRTC).

### sceVideoOutClose

- NID `uquVH4-Du78`. `int f(int handle)`: the port closed, free to open again, 0 answered (AnyPS5
  `Output.cpp:149-152`, `VideoOutDriver.cpp:456-489`: its flip and vblank events taken off the
  title's queues). A close after the flips went idle and the buffers were unregistered answered 0
  on a PS5 (the same note :25).
- Ariel first lets the flips already submitted be shown (up to 1 s; still queued then, the run
  stops: not known), then drops the port's buffers, sets and flip events. A framebuffer on the
  screen stays until the run ends, with the last image the title showed. A port not open stops
  (AnyPS5 throws).
- **Title H** keeps `sceVideoOutClose` and `sceVideoOutUnregisterBuffers` in its driver's table
  (`eboot.bin+0x2701b8`, `+0x2701f8`); `sceVideoOutGetResolutionStatus` it calls at
  `eboot.bin+0x26f69d`, `+0x26ff2c`, `+0x270074`, `sceVideoOutWaitVblank` at `+0x8c989`.

### Test

- `test_videoout.c` (131 checks): the status at 2560 x 1080 (class 1) and at 3840 x 2160, its 48
  bytes, no port; two vblank waits one period apart (16.5 and 16.9 ms on the PC, 2 ms of
  scheduling allowed) and the stop; unregister refused while set 0 is on the screen, accepted
  after a blank flip, the slots free again (the control: before it they answer SLOT_OCCUPIED); the
  close, the port not open after it, a second close stopping, a new open giving handle 1 again.

## Lot 5, class A (2026-11-10)

The six rows of `research/import-coverage/functions-class-a.md` no title has reached yet, each read first at its
call site in the title that imports it (disassembly of the author's dumps; addresses only).
Sources: AnyPS5 `6c1efc7` as above, and its note `libSceVideoOut.md` (lines given). Ranks by
`docs/PS5-ALIGNMENT.md`, "When the sources disagree".

### sceVideoOutInitializeOutputOptions

- NID `+I4K03i3EL0`. `int f(SceVideoOutOutputOptions *o)`: 16 words zeroed, word 0 `0x00ff0000`
  (AnyPS5 `Output.cpp:58`, `:385-390`; `SceTypes.hpp:2398`), the word IsOutputSupported checks; a
  null pointer answers INVALID_ADDRESS (AnyPS5 returns it; not measured).
- **Title C** (`eboot.bin+0x5e6ba8f`) zeroes 64 bytes on its stack, calls it, then asks
  IsOutputSupported for mode 15 with them and calls ConfigureOutput only on an answer of 1: on
  the board's 60 Hz output it gets 0 and skips it.

### sceVideoOutColorSettingsSetGamma_, sceVideoOutAdjustColor_

- NIDs `DYhhWbJSeRg`, `pv9CI5VC+R0`. Settings 16 bytes, float gamma then three reserved words
  (AnyPS5 `SceTypes.hpp:2400-2403`). `SetGamma_(settings, gamma, size)` writes the gamma;
  `AdjustColor_(handle, settings, size)` hands them to the port (AnyPS5 `Output.cpp:449-470`,
  `:504-512`). AnyPS5 throws (not measured) for a size below 16, null settings, a gamma outside
  0.1..2.0 or not finite, a port not open: the run stops there.
- **Title B** (`eboot.bin+0x15d1933`, `+0x15d1942`): 16 bytes zeroed on its stack, the gamma it
  was handed in `xmm0` set with size 16, its port adjusted with size 16; both answers ignored.
  The caller is indirect (no direct call or stored address found), so the value is not traced.
- Ariel records the gamma and logs it; it is **not applied to the screen** (AnyPS5 does not
  apply it either): the scanout has no gamma ramp yet (`docs/PS5-ALIGNMENT.md`, "Known
  deviations"). Open: the KMS `GAMMA_LUT` of the CRTC, when a title's picture depends on it.

### sceVideoOutAddVblankEvent

- NID `Xru92wHJRmg`. AnyPS5 `Event.cpp:117-121`: the flip event's registration with ident
  VBLANK 1 (filter -13, EV_ADD, reset after each report). At each vblank AnyPS5 triggers it with
  the vblank count as payload (`VideoOutDriver.cpp:604-618`), packed as the flip record
  (`Event.cpp:47-66`): bits 0-11 a time stamp, 12-15 the vblanks since the last report (up to
  15), 16-63 the count.
- **Title C** (`eboot.bin+0x5e6b18e`) adds it on the queue of its flip event, right after the
  flip event, udata 0, the answer not read.
- Ariel: vblank k of a port is k periods of the output's refresh rate past its open (the flip
  worker's grid, which now starts at the open too; AnyPS5 counts from the open). One thread per
  port triggers the event at each vblank while a queue holds it; the close takes it off. With the
  screen the CRTC's vblank is not read: the grid stands in, as for WaitVblank. Unread vblanks
  add to the one record (its count field), as the flip record does.

### sceVideoOutGetVblankStatus

- NID `1FZBKy8HeNU`. 40 bytes (AnyPS5 `SceTypes.hpp:2331-2339`): u64 count, u64 processTime, u64
  a third word, u64 processTimeCounter, u8 flags, u8 phase, 6 bytes of padding.
- What a PS5 answered (AnyPS5 note `libSceVideoOut.md:35`, firmware 13.40, a retail title's own
  call): count `0xb16b`, processTime 941 s, the third word `0x1c485ffaadc` (a running counter near
  970 s at about 2 GHz, "consistent with a TSC"), flags `0x04`, phase 0. AnyPS5 writes the third
  word and the flags 0. Four titles its authors read use only count or processTime.
- **Title C** (`eboot.bin+0x5e6c659`) zeroes 40 bytes, reads the status, then the flip status,
  and keeps the vblank's processTime when it is not later than the last flip's.
- Ariel, by rank (that measurement, rank 4, over AnyPS5's zeros, rank 6): count = the last
  vblank k; processTime and processTimeCounter of that vblank on the grid (not of the call); the
  third word the host's TSC at that vblank (inferred: what the console's counts from is not
  established); flags `0x04` as measured (its meaning not known); phase 0. A null status or a
  port not open stop (AnyPS5 throws; not measured).

### sceVideoOutSubmitChangeBufferAttribute2

- NID `HuViW4HnrOw`. `int f(handle, setIndex, const SceVideoOutBufferAttribute2 *a, void
  *option)`: the set's attribute replaced (AnyPS5 `Buffer.cpp:283-311`). AnyPS5 throws for a set
  out of 0..3 or not registered and an option other than null (note `:26`, not measured).
- **Title A** (`eboot.bin+0x11eb7dc`): set 0, its stored attribute, a null option, called when
  its colour target's clear colour changes; the new value is the attribute's DCC clear colour
  (offset `0x28`), the rest as registered.
- Ariel takes the DCC clear colour and DCC control (within the bits registration takes); the
  scanout needs neither, since the DCC decompress pass runs with the title's own CB registers
  (`research/libSceAgcDriver-spec/on-the-board.md`). A change of the layout (pixel format, tiling, size,
  pitch, option, aspect ratio, reserved bits), or DCC fields on an uncompressed set, would need
  new framebuffers on the screen: not written, the run stops with the fields. The other refusals
  stop as AnyPS5 throws: a port not open, a null attribute, a set out of range or not registered,
  an option pointer.

### Test

- `test_videoout.c` (178 checks with the earlier ones; the process clocks now on
  `CLOCK_MONOTONIC` in the test): the options' 64 bytes taken by IsOutputSupported; the gamma
  written, the reserved words untouched, 0.1 and 2.0 taken, size 15, 2.5, NaN, null and a closed
  port stopping; the same attribute taken, a new clear colour on a DCC set taken (child), a new
  width or a clear colour on an uncompressed set stopping; the vblank status after a wait at that
  vblank's time (within 2 ms) and one more after the next wait, flags 4, 40 bytes; the vblank
  event ident 1 with the udata, 16.64 ms apart on the PC (14.6..18.7 judged, as the waits), the
  count one more each time, 3..4 vblanks in one record after 50 ms unread, none after the close.

## On the board

- `20261107-181117-system` (`run-a`): the open gives handle 1, the output status reads the board's
  monitor (2560x1080 at 60 Hz: resolution 1, SDR, code 3), and title A goes on to its event
  queues: libkernel `sceKernelCreateEqueue` from `eboot.bin+0xadd511`.
- `20261107-182421-system`: the flip event, the output-mode check (title A's 8K mode answered
  unknown), the pending check and flip rate 0 run; title A submits its first flip before it registers
  any buffer: `sceVideoOutSubmitFlip` from `eboot.bin+0x1719d2b`.
- `20261107-183107-system`: the blank flip is shown on the headless vblank clock and its event
  wakes title A; it registers three 1920x1080 tiled DCC buffers, is refused the 120 Hz mode, reads
  its first data file by APR and goes on to save data: libSceSaveData `sceSaveDataInitialize3`
  from `eboot.bin+0x1721d94`.
- `20261108-080748-system`: the flip of title A's first command buffer reported on its flip queue;
  `sceVideoOutGetEventId` and `sceVideoOutGetFlipStatus` on it; its main loop reads the user
  service events, the IME and the pad, and goes on to libSceNpWebApi2
  `sceNpWebApi2CreateUserContext` from its own `PSN.prx+0x2ef57`.
- `20261108-115726-system-kms` (`tests/plans/system-kms.tests` `run-a-screen`, the author's window): **title A
  on the real display**: 4883 flips on the screen in 120 s, each a page flip on vblank (11.41 ms
  on average from its turn to its event), before each one its DCC decompressed in place
  (`research/libSceAgcDriver-spec/on-the-board.md`); the author saw the title's screens, text legible, in
  color. The flip rate the title sets was not applied on the screen then (each flip at the next
  vblank); since `20261108-121132-system` the worker holds a screen flip until half a period past
  vblank last + rate, so the page flip lands on vblank last + 1 + rate (title A sets 0: not run
  with another rate on the board yet).
- `20261108-131556-system-kms`: the system keeps the monitor's 2560x1080 mode and the SDK display
  places the title's 1920x1080 buffers at (320, 0) on the primary plane (atomic,
  `sdk/PROPOSAL-display-plane.md`): 4887 flips on the screen in 120 s, no blank at the start.
