# libSceVideoOut port open, output modes and buffer registration: the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of three functions of `system/libs/videoout.c`: `sceVideoOutRegisterBuffers2` (rated H by the
read-only audit of 2026-12-08: a close paraphrase of a GPL-2.0-only emulator, check for check),
`sceVideoOutIsOutputSupported` and `sceVideoOutOpen` (rated M). The rest of the file was rated low
or clean; section 7 says which low items stay and what their comments should cite instead. This
file is the whole input of the implementer of step 2. It holds facts only: the title-visible
interface, observed behaviour with its source and rank, Ariel's internal contract, and the
requirements in the tests. Nothing here describes how another implementation is built.

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; Ariel's own headers (`system/libs/process.h`:
  `ariel_stop`, `ARIEL_CALL`, `g_ariel`; `system/libs/clock_seam.h`); what remains of
  `system/libs/videoout.c` after the cut (all of it may be read: the port and flip state, the
  output reader, the display path, the flip worker, `sceVideoOutConfigureOutput`,
  `sceVideoOutSubmitChangeBufferAttribute2`, `sceVideoOutUnregisterBuffers`, `sceVideoOutClose`);
  `system/test_videoout.c`, `system/Makefile`, `system/libs/nid_table.c`; Mesa
  `src/amd/registers/gfx10.json` (in the `ariel-mesa` image, `docs/WORKFLOW/sources-and-radv-reference.md`).
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are
  evidence for the spec writer only); the removed code in any form (`git log -p`, `git show`,
  `git blame`, `git diff` or an old checkout of `system/libs/videoout.c`);
  `private/license-audit-20261208/`; and in `research/libSceVideoOut-spec.md` the sections
  "sceVideoOutOpen", "sceVideoOutIsOutputSupported" and "sceVideoOutSetBufferAttribute2,
  sceVideoOutRegisterBuffers2" (they list the old checks in their old order).
- Run the cut with `bash research/clean-room/cuts/av-videoout.sh` from the repository root
  **without opening the script**. It prints only counts. It refuses (exit 1) if `videoout.c`
  changed since this spec was written; then ask the main session.
- Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 2 a title's own code in
  the author's dump (its call sites); 4 a third party's measurement on a PS5 as an emulator's notes
  report it (here AnyPS5's note on libSceVideoOut, which reports payload processes on firmware 12.70,
  a retail title's calls caught on 13.40, and the PS5_Vulkan and EVO Player homebrew projects'
  measurements); 5 two emulators that agree (AnyPS5 and shadPS4, a PS4 emulator with the same
  libSceVideoOut names); 6 one emulator alone. A fact cited to an emulator is restated here so the
  source is not needed.
- Nothing in this file was measured on a PS5 by the project. Board runs are cited where they exist.

## 1. The cut

`bash research/clean-room/cuts/av-videoout.sh` (tried on a copy 2026-12-21: exit 0, 8 spans, 172
lines removed, 3373 lines before and 3201 after; a second run refuses). It removes:

- the three title-visible functions `sceVideoOutOpen`, `sceVideoOutIsOutputSupported` and
  `sceVideoOutRegisterBuffers2`;
- the two small helpers that wrote the stop message for the open's and the registration's refusals;
- the comment blocks above `sceVideoOutIsOutputSupported` and above `sceVideoOutRegisterBuffers2`
  (they listed the old checks);
- lines 6-10 of the file's header comment (the sources paragraph, which cited the old check order).

What stays and is not to be changed in behaviour: every macro and struct above the cut functions
(`VO_ERROR_*`, `VO_BUS_*`, `VO_NUM_MAX`, `VO_OPEN_FIRST_WORD`, `VO_PRIO_HIGHEST`, `VO_PRIO_LOWEST`,
`VO_AFFINITY_ALL`, `struct vo_open_param`, `struct vo_port`, the output-mode codes
`VO_OUTPUT_MODE_DEFAULT` / `VO_OUTPUT_MODE_119_88HZ`, `VO_ERROR_SLOT_OCCUPIED`, `VO_ATTR_SETS`,
`struct vo_set`, `g_sets`, `g_buf_data`, `g_buf_meta`, `g_buf_set`, `g_registered`), and every other
function. Write the three functions where their markers are, a new sources paragraph in the header
(Ariel's own words; cite this spec), and a short comment above each new function citing this spec.
Messages passed to `ariel_stop` are the implementer's wording.

## 2. Common facts

- **Calling convention.** SysV x86-64, reached from title code through `system/libs/nid_table.c`
  (library libSceVideoOut). Each entry logs its arguments with `ARIEL_CALL` as the rest of the file
  does.
- **Error codes** (`0x8029xxxx`; AnyPS5 and shadPS4 agree on the shared ones, rank 5; the ones marked
  measured are rank 4): INVALID_VALUE `0x80290001` (measured, open of bus 0x20 and registration past
  slot 15), INVALID_ADDRESS `0x80290002` (measured, flip status), RESOURCE_BUSY `0x80290009`
  (measured, unregister), INVALID_HANDLE `0x8029000B` (measured, flip status of handle -1),
  SLOT_OCCUPIED `0x80290010` (measured), UNSUPPORTED_OUTPUT_MODE `0x80290016` (measured),
  UNAVAILABLE_OUTPUT_MODE `0x80290019` (measured), the code `0x8029001E` for a mode the console does
  not know (measured; the name UNKNOWN_OUTPUT_MODE is AnyPS5's own, rank 6). All are already
  defined in the file.
- **Answers no source measured.** Where the console's answer to a bad argument is unknown, Ariel
  stops the run with `ariel_stop` and a message naming the function and the reason and saying the
  console's answer is not known (the project's rule: no invented answer; `test_videoout` sees a
  stop as child exit status 7). For such refusals the order among them is not observable by a
  title and is the **implementer's choice**. Only answers listed below as return values are
  returned.
- **Ports and handles.** Three ports, one per bus: main 0, overlay 1, sub 2. The handle is the bus
  plus one (1, 2, 3): AnyPS5's numbering (rank 6); title A receives 1 and keeps it (board run
  `20261107-181117-system`); the rest of the file indexes its per-port arrays by this handle
  (`VO_NUM_MAX` 4), so it is part of Ariel's internal contract (section 5).
- **Buffer slots and attribute sets.** Each port has 16 buffer slots (0..15) and 4 attribute sets
  (0..3); AnyPS5 and shadPS4 agree on 16 and 4 (rank 5). A set holds one attribute (the layout
  shared by its buffers) and the category; a slot holds one buffer (address and DCC metadata
  address) and the set it belongs to.

## 3. The functions

### sceVideoOutOpen (NID `Up36PTk687E`)

`int sceVideoOutOpen(int user_id, int bus_type, int index, const void *param)`; returns the handle
(> 0) or an error.

The open parameter (`struct vo_open_param`, kept in the file; AnyPS5's declaration, rank 6, matched
by titles' own call sites, rank 2): u32 first word at +0, u32 set-priority flag at +4, i32 priority
at +8, u32 set-affinity flag at +12, u64 affinity mask at +16. It asks for the priority and CPU
affinity of the console's VideoOut service thread.

What titles pass (rank 2): title A (`eboot.bin+0xadc9c0`) `(0xff, 0, 0, param)` with words 16, 0,
0, 1, affinity 0x3e, bytes 24..88 zeroed; AnyPS5's note reports seven titles: 16, 1, 256, 1 with
affinity 0x1fff (one of them), 16, 0, 0, 1 with 0x3e, and nine calls with a null parameter, all
with user 255 and index 0, most with bus 0 (rank 4 as a report of call sites).

Behaviour:
- Bus `0x20` (the PS VR2 output, `VO_BUS_HMD2_MAIN`): INVALID_VALUE, whatever the user and the
  parameter (null or zeroed), measured from a non-game process with users 255 and 0 (rank 4). Ariel
  answers it before any check that would stop the run (a title that probes the headset with an
  otherwise unusual call must still get the measured answer).
- Accepted: user 255 (the system user) or 0; bus main, overlay or sub; index 0; a null parameter,
  or one whose first word is 16, whose two flags are 0 or 1, whose priority (when its flag is 1)
  is in 256..767, and whose affinity (when its flag is 1) is non-zero with no bit outside 0x1fff
  (AnyPS5's declaration and note, rank 4 for the values titles pass, 6 for the limits). Any other
  user, bus, index or parameter: the console's answer is not known: stop the run. When the
  affinity flag is 0 the affinity word need not be read (titles zero it; **implementer's choice**).
- A bus already open: RESOURCE_BUSY (`0x80290009`); shadPS4's PS4 driver and KytyPS5 answer so,
  PS5 unverified (rank 5 for the PS4 library). A title is known to ask for the main bus a second
  time; it goes on with the handle it got first (AnyPS5's note, rank 4 as a call-site report).
  `test_videoout` "main bus again: busy".
- Success: the port's record is reset and marked open, with its bus, the recorded priority (or -1
  when not asked) and affinity (or 0); the flip status reads all zero except `flip_arg` and
  `current_buffer`, both -1 (measured on a new port, rank 4); the port's vblank grid starts now.
  Returns the handle (bus + 1). After `sceVideoOutClose` the bus opens again and gives the same
  handle (`test_videoout` "open again after the close: handle 1").
- Ariel has no service thread: the priority and affinity are only recorded (one log line saying
  so when an affinity was given; wording is the implementer's).

### sceVideoOutIsOutputSupported (NID `Nv8c-Kb+DUM`)

`int sceVideoOutIsOutputSupported(int handle, uint64_t mode, const uint32_t *options, void
*reserved_ptr, uint64_t reserved)`; returns 1 (supported), 0 (known, not available on this output)
or an error. `sceVideoOutConfigureOutput` (kept) calls it first and turns 0 into
UNAVAILABLE_OUTPUT_MODE: its answers must keep that meaning.

- A handle that is not an open port: INVALID_HANDLE (`0x8029000B`), for handles -1, 0, 1 (not
  opened) and 0x7fffffff (AnyPS5's tests, rank 6; the code itself measured for the flip status, rank
  4). This check comes before the others (AnyPS5's tests check it with a non-zero reserved argument,
  rank 6).
- `reserved_ptr` non-null or `reserved` non-zero: INVALID_VALUE (AnyPS5, rank 6).
- `options` (16 u32 words, 64 bytes, the block `sceVideoOutInitializeOutputOptions` prepares: word 0
  `0x00ff0000`, the rest 0): null is allowed. When given, word 0 must be `0x00ff0000` and every word
  other than word 3 must be 0, else INVALID_VALUE (AnyPS5, rank 6). Word 3 is not checked, because
  the console took any value in it (rank 4; what it means is unknown). Title C zeroes 64 bytes,
  initialises them and asks mode 15 with them (`eboot.bin+0x5e6ba8f`, rank 2).
- The modes (rank 4, PS5 measurements in AnyPS5's note: the answers of one display; a PS5
  with firmware 13.40 and a 120 Hz television agrees on all of them except 0x12):
  - 1 (default output): 1.
  - 15 (`0xf`, 119.88 Hz): 1 when the output Ariel drives runs at 120 Hz or more, else 0 (measured on
    a base PS5 set to 1080p: 0, and 1 on a 120 Hz output, rank 4). The rate is the one the file's
    output reader finds (`g_out_hz`, under `g_lock`; 0 when no monitor, so 0). Title A is refused
    the 120 Hz mode on the board (`20261107-183107-system`).
  - 4, 7, 8, 12, 13, 14, 16, 17, 19 (`0x4 0x7 0x8 0xc 0xd 0xe 0x10 0x11 0x13`): UNSUPPORTED_OUTPUT_MODE
    (`0x80290016`).
  - 18 (`0x12`): one console answered `0x80290016`, two others `0x8029001E`, the latest a PS5 on
    13.40 (rank 4). See section 7, V2.
  - Any other value: `0x8029001E` (the measured console answered so for the values it was asked,
    rank 4; e.g. title A's 8K probe `0xd000000a`, which makes it take the 3840 path, board run
    `20261107-182421-system`; the rule for every other value is AnyPS5's, rank 6: 0, 2, 3, 5, 6,
    9, 10, 11, 0x14, 0x20, 0x3f, 0x100, values with high bits set, and the 0x2000x forms all answer
    it in its tests).
- The order between the options check and the mode answer is not measured: **implementer's
  choice**, see section 7, V3 (one existing test pins it).
- No side effect: the call changes no state.

### sceVideoOutRegisterBuffers2 (NID `rKBUtgRrtbk`)

`int sceVideoOutRegisterBuffers2(int handle, int set, int start, const struct vo_buffers *buffers,
int n, const struct vo_attr2 *attr, int category, void *option)`; returns 0 or an error.

Records (both kept in the file; AnyPS5's declarations, rank 6, matched by title A's call, rank 2):
- `struct vo_buffers` (32 bytes each): data address +0, DCC metadata address +8, two reserved
  pointers. `buffers` points at `n` of them.
- `struct vo_attr2` (`SceVideoOutBufferAttribute2`, 80 bytes): reserved u32 +0, tiling mode u32 +4
  (0 tiled, 1 linear), aspect ratio u32 +8, width +12, height +16, pitch in pixels +20, option u64
  +24 (0, or 8 = strict colorimetry, presented as 0; AnyPS5's note, rank 4 as a title call-site
  report: one title passes 8), pixel format u64 +32, DCC clear colour u64 +40, DCC control u32 +48,
  pad u32 +52, reserved u64[3] +56. `sceVideoOutSetBufferAttribute2` (kept) fills it.
- `category`: 0 uncompressed, 1 DCC-compressed.

What titles pass (rank 2): title A (`eboot.bin+0x3b1238`) set 0, slots 0..2, three buffers,
category 1 (DCC), pixel format `0x8000000022000000`, tiling 0, 1920x1080, option 0, DCC control
`0x48`, each buffer with its metadata; titles H and F register uncompressed tiled buffers of formats
`0x8000000000000000`, `0x8100000000000000` (research/libSceVideoOut-spec.md, board runs there).

Answers (measured, rank 4):
- SLOT_OCCUPIED (`0x80290010`) when any of the slots `start .. start+n-1` is already registered;
  nothing changes (measured by the EVO Player homebrew for set 0 slots 0 and 1 while registered;
  `test_videoout` "same slots: SLOT_OCCUPIED", "still registered: SLOT_OCCUPIED").
- INVALID_VALUE (`0x80290001`) when the buffers run past slot 15 (`start + n > 16`); nothing is
  registered (measured by PS5_Vulkan on 13.40: a fourth set at slots 15..19; `test_videoout`
  "past slot 15: INVALID_VALUE"). shadPS4's PS4 library answers the same and checks it before the
  occupied slots (rank 5 with AnyPS5): Ariel answers INVALID_VALUE first.
- 0 on success.

Stops (the console's answer not known): a port not open; null `buffers` or `attr`; a non-null
`option`; `set` outside 0..3; `start` outside 0..15; `n` outside 1..16; a category other than 0 or
1; a set already registered (AnyPS5 refuses; the measured fourth-set case above did not isolate the
set limit); a null buffer address; an attribute Ariel does not describe: any non-zero reserved or
pad field, a tiling mode above 1, a pitch with tiling 0 (tiled), a non-zero aspect ratio, an option
other than 0 or 8; for category 0, a metadata address, a DCC control or a DCC clear colour; for
category 1, a missing metadata address, linear tiling, or DCC control bits outside the accepted set
(section 4, N2). `test_videoout` requires: category 2 stops; DCC control 0x4 on an uncompressed buffer
stops; DCC without metadata stops; a valid uncompressed one in set 3 slot 12 is taken.

Effect of a success (Ariel's internal contract, section 5): under `g_lock`, the set becomes used with
a copy of the attribute and the category; each slot `start+i` becomes registered with its data
address, metadata address and set index. Then, outside the lock, a log of the set (port, set,
count, first slot, size, pixel format, tiled or linear, option, category) and one line per slot
(slot, address, metadata), wording the implementer's; and, when Ariel owns the screen
(`g_ariel.display`) and the port is 1, each slot is handed to the display path with
`display_buffer(slot, data, width, height, tiled = tiling 0, pitch_in_pixel, pixel_format)`, in slot
order. A flip of a registered slot is accepted from then on (`sceVideoOutSubmitFlip`, kept).

## 4. Constants and tables

Facts with a source:
- Error codes, bus numbers (0 main, 1 overlay, 2 sub, 0x20 HMD2; title PPSA05666's own log names
  0x20 `SCE_VIDEO_OUT_BUS_TYPE_HMD2_MAIN`, rank 4), 16 slots, 4 sets: section 2.
- Open parameter: first word 16, priorities 256..767, affinity within 0x1fff (13 CPU threads); the
  values titles pass are rank 2/4, the limits rank 6.
- Output modes 1, 15, the unsupported list 4, 7, 8, 12-14, 16, 17, 19 and the answer for 0x12:
  measured (rank 4), section 3. The audit of 2026-12-08 listed the list and the 0x12 case as
  possibly AnyPS5's own; AnyPS5's note states both were measured on consoles (one of them a PS5 on
  13.40 inside a retail title, 2026-10-19), so they are facts, not its table.
- Output options: 16 words, word 0 `0x00ff0000`, word 3 free (rank 4 for word 3, 6 for the rest).

Needs a source or Ariel's own choice (the main session decides; recommendation first):
- **N1, the 2160 resolution class** (`w >= 3840 || h >= 2160`, used by `sceVideoOutGetOutputStatus`
  and `sceVideoOutGetResolutionStatus`, both kept, not cut). Measured: resolution 2 with the console
  on Automatic on a 4K display, 1 when set to 1080p (rank 4); nothing between. The rule is AnyPS5's
  own. Recommendation: keep the rule as **Ariel's own choice** with that derivation (an output at
  least as wide or as tall as 3840x2160 is the 2160 class; the board's 2560x1080 monitor is 1080,
  `test_videoout` "2560x1080: resolution 1"); reword the two comments to say so, no code change.
- **N2, the DCC control bits accepted on registration** (`0x10026c`, also used by the kept
  `sceVideoOutSubmitChangeBufferAttribute2`). AnyPS5's accept list. It is exactly four fields of
  gfx10 `CB_COLOR0_DCC_CONTROL` (Mesa `src/amd/registers/gfx10.json`, checked 2026-12-21 in
  `ariel-mesa:26.2.6-f44`): MAX_UNCOMPRESSED_BLOCK_SIZE bits 2-3, MAX_COMPRESSED_BLOCK_SIZE bits 5-6,
  INDEPENDENT_64B_BLOCKS bit 9, INDEPENDENT_128B_BLOCKS bit 20. Title A's `0x48` sets MAX_UNCOMPRESSED
  and MAX_COMPRESSED to 2 (256 bytes), matching the 256-byte blocks its CB registers show
  (`docs/BOARD-FACTS/scanout-formats.md`). Ariel never scans DCC out: the buffer is decompressed in
  place by a pass that uses the title's own CB registers. Recommendation: **Ariel's own choice**,
  the block-layout fields of that register by their Mesa names, adding MIN_COMPRESSED_BLOCK_SIZE
  (bit 4, the fifth layout field; mask `0x10027c`), one named constant shared with
  `sceVideoOutSubmitChangeBufferAttribute2` (whose literal becomes that constant); other bits
  (overwrite combiner, key clear, colour transform, lossy precision, constant encode) change what the
  compressed data means and stop the run until a title shows one. Alternative: keep `0x10026c`
  derived the same way (no behaviour change).
- **N3, the handle numbering** (bus + 1): AnyPS5's (rank 6), kept as Ariel's choice (section 2).

## 5. Internal contract

Exported symbols: the three functions keep their names and signatures (prototypes in
`system/libs/nid_table.c` and `system/test_videoout.c`); no `ariel_videoout_*` symbol is cut, and
none of them changes. Callers: `sceVideoOutConfigureOutput` (same file) calls
`sceVideoOutIsOutputSupported`.

State the new functions write, read by kept code (all under `g_lock`):
- `g_port[handle]` (`struct vo_port`): `opened`, `bus`, `priority`, `affinity`, `flip`
  (`struct vo_flip_status`, 128 bytes) and `grid0_ns` (set with `clk_now_ns()`, the clock seam;
  the flip worker's vblank grid counts from it). `ariel_videoout_is_open(handle)` answers from
  `opened` for handles 1..3. A reopen after `sceVideoOutClose` resets the whole record.
- `g_sets[handle][set]` (`struct vo_set`: `used`, `attr`, `category`), `g_registered[handle][slot]`,
  `g_buf_data`, `g_buf_meta`, `g_buf_set`: read by the flip worker's sampling, the submit-flip
  check, `ariel_videoout_slot_at`, `ariel_videoout_buffer_busy`, `sceVideoOutSubmitChangeBufferAttribute2`,
  `sceVideoOutUnregisterBuffers` and `sceVideoOutClose`.
- `display_buffer` (static, kept) attaches a slot of port 1 to the screen: DRM calls, it may stop
  the run, and it marks the slot's framebuffer in `g_fb_ok`; call it after `g_lock` is released,
  as the file's other display calls are.
- The output rate for mode 15 comes from `read_output()` (static, kept), called with `g_lock` held,
  as `sceVideoOutGetOutputStatus` does; tests set it with `ariel_videoout_set_output`.
- The file is under the clock seam (`#pragma GCC poison` at its top): no raw time reads, sleeps or
  thread calls; use `clk_now_ns()`.

## 6. Tests (`system/test_videoout.c`, board-free, `make -C system check`; audited clean as code)

Stand as requirements (they test console facts or Ariel's contract):
- Open: "bus 0x20 (HMD2)" INVALID_VALUE; "title A's open: handle = bus + 1"; "main bus again:
  busy"; "overlay bus, user 0, no param" 2; the stops "first word 24", "affinity 0x2000", "user 1",
  "bus 3", "index 1"; "sub bus opens (child)"; "open again after the close: handle 1"; the final
  control (a busy answer expected as handle 1 must be seen failing).
- IsOutputSupported: "mode 1 supported", "mode 1 with valid options", "word 3 is free", "word 5 set:
  INVALID_VALUE", "mode 15 at 120 Hz: 1", "mode 4 unsupported", "title A's mode 0xd000000a unknown",
  "reserved set: INVALID_VALUE", "closed handle: INVALID_HANDLE", "output options: taken by
  IsOutputSupported", "output options: mode 15 at 60 Hz with them: 0"; ConfigureOutput's "configure
  mode 1", "mode 15 at 60 Hz: UNAVAILABLE", "mode 4: UNSUPPORTED".
- RegisterBuffers2: "register 2 buffers", "same slots: SLOT_OCCUPIED", "past slot 15: INVALID_VALUE",
  "register: category 2 stops", "DCC control on an uncompressed buffer stops", "DCC without
  metadata stops", "a valid one (child)", "still registered: SLOT_OCCUPIED", "slots free again:
  register in set 0", "change attribute: a DCC set takes a new clear colour (child)" (registers
  category 1 with `0x48`), and every flip, frame and screen test that registers two buffers in set 0
  as its setup.
- Pins old behaviour: "mode 15 at 60 Hz: 0" is asked with options whose word 5 is set, so it
  requires the mode answer before the options check (AnyPS5's flow, unmeasured): section 7, V3.

New checks the implementer adds, each with a real mutant seen failing on a copy (README, "Lessons"):
mode 0x12 as decided in V2; the unsupported list beyond mode 4 (at least 0x13 and 0xc); a bus-0x20
open with a non-zero user and a bad parameter still INVALID_VALUE; registration with `start + n >
16` on occupied slots answering INVALID_VALUE; and the DCC accept set of N2 (an accepted bit taken,
a refused bit stopping).

## 7. To decide (recommendation first; the main session decides)

- **V1, the low-rated items: keep, re-cite, do not cut.** Each encodes measured answers or an ABI
  layout; the order of their stops is not observable.
  - The flip event's data packing (bits 0-11 a time stamp's low bits, 12-15 the flips since the
    last report, up to 15; 16-63 the flip argument's low 48 bits): AnyPS5 and shadPS4 agree (rank 5;
    shadPS4 declares the same 12/4/48 bit fields for its event data). Recommend: replace the
    comment's AnyPS5 citation with this two-source statement; no code change.
  - The submit-flip argument checks (a port not open, mode outside 1..6, index outside -2..15, an
    unregistered slot): all four stop the run, nothing is returned; one title passes mode 8 with
    index -1 (AnyPS5's note, rank 4 as a call-site report). Keep.
  - `sceVideoOutUnregisterBuffers`: RESOURCE_BUSY for the set holding the shown buffer on a main-bus
    port is measured (two homebrew projects, rank 4); the rest stops or is Ariel's own display work.
    Keep.
  - `sceVideoOutGetFlipStatus`: its answers are the measured ones (rank 4). Keep.
  - `sceVideoOutSubmitChangeBufferAttribute2`: the four stops (port, null, set or option, set not
    registered) are AnyPS5's unmeasured refusals, the body is Ariel's own layout-change detection.
    Keep; only its DCC literal follows N2.
  - `sceVideoOutColorSettingsSetGamma_` / `sceVideoOutAdjustColor_`: the 16-byte settings and the
    0.1..2.0 gamma range: AnyPS5 and shadPS4 agree (rank 5; shadPS4's PS4 library answers
    INVALID_VALUE outside it, AnyPS5 throws). Keep the stop; re-cite both.
  Alternative: cut and rewrite the submit-flip check block and the unregister checks too (about 40
  lines); not recommended, the shape is forced by the measured answers.
- **V2, mode 0x12.** Recommend: answer `0x8029001E` (two of three consoles, including the newest
  firmware measured, 13.40, rank 4) and log once that one console answered `0x80290016`.
  Alternative: keep stopping the run (no title is known to ask 0x12).
- **V3, options against the mode answer.** Recommend: check the options before answering any mode
  (a malformed block is refused whatever the mode), and change the test "mode 15 at 60 Hz: 0" to ask
  with valid options (its word 5 left set by the previous case is incidental). The console's order is
  not measured. Alternative: answer 0 for mode 15 on a slow output before reading the options, as the
  test now requires.
- **V4, N1 and N2** as recommended in section 4.
- **V5, the header comment.** The cut leaves the header without its sources paragraph; the
  implementer writes a new one citing this spec and `research/libSceVideoOut-spec.md`. The kept
  comments that call rules "AnyPS5's" (resolution class, DCC mask) are reworded by the main session
  after V4.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation is taken as written: mode 0x12 answers 0x8029001E; the DCC mask becomes Ariel's own named constant built from the four gfx10 CB_COLOR0_DCC_CONTROL fields plus the min-compressed-block bit (0x10027c, a behaviour change listed in the commit); the 4K rule and handle = bus + 1 kept as Ariel's choices; the options are checked before the mode, and the test case "mode 15 at 60 Hz" changes with it.
