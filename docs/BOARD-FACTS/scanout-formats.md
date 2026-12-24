# Board facts: scanout formats and title A's display buffers

Part of [Board facts](../BOARD-FACTS.md), the index of what was measured and observed on the BC-250.

## Scanout formats and title A's display buffers (observed 2026-11-08, gfx-ok)

- **What the display engine takes for XR24** (`tests/agc/scanout --formats`, the planes' `IN_FORMATS`,
  `20261108-103916-part2`; the control, a FourCC no plane lists, got none). The two primary
  planes and the overlay list the same six modifiers: LINEAR; GFX9 `64K_S` (TILE 9); GFX10
  `64K_S_X` (25) and `64K_R_X` (27) with PIPE_XOR_BITS 4, no DCC; and `64K_R_X` with DCC in two
  forms, single plane and DCC_RETILE, both **not pipe-aligned, INDEPENDENT_64B, MAX_COMPRESSED 64B,
  CONSTANT_ENCODE**. That is the whole list: no 256-byte compressed blocks, no pipe-aligned DCC
  without a retile copy.
- **The planes for AR24 (ARGB8888)** (`scanout --formats --format AR24`, `20261108-145807-part2`):
  primaries 59 (CRTCs 0x2) and 64 (0x1), the **overlay 69 for every CRTC (0xff)**, each with the
  same six modifiers as for XR24, LINEAR among them; the cursors 76 and 81 LINEAR only. The
  overlay plane is what the system's frame-rate counter uses (`sdk/PROPOSAL-overlay-plane.md`).
- **The overlay plane composes over the title's plane** (`tests/agc/scanout --overlay`,
  `20261108-164552-part2-kms`, CRTC CRC): a fully transparent overlay leaves the CRC equal to the
  reference (0x4924ed5caf2e: premultiplied alpha 0 changes no pixel); the counter "60 fps" riding a
  flip gives 0x4924f2d3af2e, "61 fps" by an overlay-only commit 0x49241787af2e. MPO works on this
  kernel; an overlay-only commit needs no flip of the primary.
- **CPU speed over amdgpu memory** (`system/bench_cpumem`, `20261108-165953-system`, 64 MiB, best of
  5, MB/s): malloc read 13,710 / write 37,476 / copy-out 17,058; **VRAM BO (CPU_ACCESS_REQUIRED)
  read 107** / write 38,007 / copy-out 140; GTT BO 13,607 / 36,810 / 16,305; GTT USWC 107 / 38,035 /
  140. The CPU's mapping of VRAM is uncached for reads (as USWC is): 128 times slower to read than
  GTT. Title A's direct memory was all VRAM, its thread stacks included; it is GTT first since
  `sdk/PROPOSAL-direct-memory-placement.md` A.
- **The GPU's CP DMA over VRAM and GTT** (`system/bench_gpumem`, `20261108-170919-system`, 128 MiB,
  best of 3, GPU timestamps): VRAM->VRAM 31.78 GB/s, VRAM->GTT 31.54, GTT->VRAM 31.78, GTT->GTT
  31.55. No loss for cached GTT on that path (it may be the CP's own limit); a shader's texture
  path is not measured.
- **Title A with its direct memory in GTT** (headless run-a, flips in each 5 s): `0 1 0 0 0 177 300
  54 240` with VRAM (`20261108-150849-system`), `121 297 300 84 94 300 300 300 300` with GTT
  (`20261108-171238-system`): the first frame comes at once instead of after ~25 s. On the screen
  (`20261108-171620-system-kms`): the menu at 601 flips per 10 s (was 173-189 with VRAM), the
  display buffers' three 8,640 KiB pieces moved to VRAM and shown.
- **Video decode on the board** (ssh, 2026-11-08): FFmpeg 8.1.3 (`libavcodec.so.62`) with the
  native `h264` and `aac` decoders; VA-API's `radeonsi_drv_video.so` failed to initialise over ssh
  (no display server); VCN decode on this chip not known.
- **What title A renders its display buffers with** (`20261108-104231-system`: the submission
  prints a color target whose base is a registered display buffer, decoded with Mesa
  `gfx10.json`): `CB_COLOR0_INFO 0x10008028` (COLOR_8_8_8_8, UNORM, DCC_ENABLE), `ATTRIB3
  0x4dc6c000` (**COLOR_SW_MODE 27 = SW_64KB_R_X**, DCC_PIPE_ALIGNED 1, CMASK_PIPE_ALIGNED 1),
  `DCC_CONTROL 0x48` (MAX_UNCOMPRESSED 256B, **MAX_COMPRESSED 256B (2), INDEPENDENT_64B 0**),
  `ATTRIB2` 1920x1080. Its `CB_COLOR0_DCC_BASE` is **0xC000 bytes before** the metadata address
  it registered with `sceVideoOutRegisterBuffers2` (each buffer's pair 0x19000 apart).
- So the swizzle mode is one the display takes, **the DCC is not**: pipe-aligned with 256-byte
  blocks, where the board lists only non-pipe-aligned 64-byte independent blocks. After 45 s
  (`20261108-104603-system`) the first 48 KiB of the CB's DCC and of the registered metadata had
  the same byte counts (16752 zero, 32400 other, none 0xff; both start `40 40 40 ...`); the data's
  first 48 KiB are black opaque pixels (`00 00 00 ff`). Whether the title writes a second,
  displayable DCC there (a retile) is not established.
- **A 64K_R_X framebuffer scans out right** (`20261108-105812-part2-kms`, `tests/agc/scanout --kms`,
  the author's window): the key art laid out by `tools/texc` (addrlib) in SW_64KB_R_X, on a
  framebuffer with the plane's modifier `0x0200000000801b02` (pitch 10240), gave the **same CRTC
  CRC as the linear picture** (`00004924 0000ed5c 0000af2e`, source `auto`); the control (the
  tiled bytes as linear) gave `0000cb8d 00009e31 00008e66`. The author saw the art twice the same,
  then noise. The run's exit was 6: the reader asked three entries through stdio and got one per
  open (fixed: read(2), the last of up to four). Each CRC configure logs a kernel WARNING
  (`dc_helper.c:100` `set_reg_field_values`, from `optc2_configure_crc`): a register-field mask
  check in DC on this board, the CRC still delivered.
- **The in-place DCC decompress runs** (`20261108-112446-system`, headless, gfx-ok): before each
  flip, a draw with the title's CB_COLOR0 registers and `CB_COLOR_CONTROL` `0x00CC0060` (MODE
  CB_DCC_DECOMPRESS, ROP3 COPY), Phase 3's triangle with `SPI_SHADER_COL_FORMAT` and `Z_FORMAT` 0,
  then the 0xC000 bytes of DCC keys filled with 0xFF by CP DMA. No hang, no kernel message; after
  45 s every key of the CB's DCC was 0xff, and the data held a smooth range of colors
  (`22010101`, `23020202`, ...) where the compressed data had been mostly `00 00 00 ff`. The large
  buffers took about 1.7-2.2 ms on the GPU instead of about 1.6 (not measured apart).
- **Title A on the real display** (`20261108-115726-system-kms`, the author's window, `tests/plans/system-kms.tests`
  `run-a-screen`): the three display buffers as framebuffers of the title's own direct-memory BOs
  (offset 0, pitch 7680, XBGR8888, modifier `0x200000000801b02`), the connector's 1920x1080 mode set
  by the system, each flip of the title shown with a page flip on vblank. 120 s: 4884 command
  buffers, 4884 flips, 4883 of them on the screen, each 11.41 ms on average from its turn in the
  queue to its flip event (at most 150.48 ms); the title's submissions 22.84 ms apart on average
  (one pause of 19.2 s, its load). The author saw several screens of the title, its fonts and
  texts fully legible, in color. No kernel message. With the screen the title ran slower in its
  first 30 s than headless (`20261108-113832-system-kms`: 80 flips in 30 s, the screen still black,
  the buffers all `00000000`), not measured apart.
- **Where title A's time goes** (`20261108-121132-system`, headless, gfx-ok, clock auto; GPU
  counter values in the pass's IB, `ariel-run --run-for`'s summary): the DCC decompress pass
  itself (draw, flush, key fill) **25.9 us on average** (22.3 to 65.4, 652 passes); the flush
  before it 2.5 us; each command buffer of the title 0.49 ms from submission to fence (0.12 to
  2.7, rendering waits included). A plausibility check, not a control: 1920x1080 pixels at
  64 pixels per clock near 1 GHz is about 32 us. The flips per 5 s from the start: `0 1 0 0 0 58
  300 173 121`: 59 in the first 30 s headless too (80 on the screen), 60 per second at most, then
  35 and 24 while the title opens its asset bundles. The slow start is the title's load on the
  CPU, not the screen; the GPU is idle most of each frame.
- **A smaller buffer placed in the connector's own mode** (`20261108-131256-part2-kms`,
  `tests/agc/scanout --place`, the author's window; `sdk/PROPOSAL-display-plane.md` A): the board's
  kernel takes the atomic path (DRM_CLIENT_CAP_ATOMIC, primary plane 64 of CRTC 80, mode
  2560x1080 kept). A 1920x1080 linear buffer at (320, 0) gives the same CRTC CRC
  (`0x4924ed5caf2e`) as the full-mode legacy reference with black columns, after the atomic
  modeset and after an atomic flip (its event came); the control at x 321 differs
  (`0x319077d8e091`). The columns the plane does not cover scan out black. No kernel message.
- **Title A placed in the monitor's mode** (`20261108-131556-system-kms`, the author's window): its
  three SW_64KB_R_X buffers at (320, 0) in the kept 2560x1080 mode; 120 s, 4887 flips on the
  screen, each 11.34 ms on average from its turn to its flip event, at most 17.50 ms (150.48 ms
  with the mode change, `20261108-115726-system-kms`). Flips per 5 s: `0 1 0 0 0 82 300 141 154
  233 203 294 300 294 280 284 300 300 300 300 297 291 277 257`: 60 per second in the menus,
  less while it loads. On the screen the decompress pass took 36.5 us of GPU time (29.4 to
  74.1; 25.9 headless at 45 s, clock auto both, not explained), the title's buffers 1.6 ms from
  submission to fence (later and heavier frames than the 45 s headless run: not comparable).
  The author saw the game centered with black bars and no blank at its start. No kernel message.
- **Title B flips black buffers** (`20261110-144704-system`, headless, gfx-ok): the run's summary
  now samples 4096 pixels of port 1's flipped buffer once a second (`videoout.c`
  `ariel_videoout_nonblack()`, colour = the low 24 bits). Title B, 45 s, 986 flips: the most
  non-black samples in each 5 s `0 0 0 0 0 0 0 0 0`. Title A in the same round (its DCC buffers
  decompressed in place before each flip), the control: `146 475 3328 3329 3660 3839 3838 3836
  3839`. So B's black screen is in its pixels, not in the flips: they run headless (986 in 45 s)
  and on the screen (launcher `20261110-134849-phase7-kms`: the modeset of its buffer 0, then
  buffers at ~16.7 ms each, held by vblank, up to #256). The "4 flips" read before was the call
  trace, which prints the first four calls of each function only.
- **Why B's buffers are black: its draws run with `CB_COLOR_CONTROL` 0** (2026-11-10, headless,
  gfx-ok). Read from B's submissions 1, 2, 3, 64 and 512 and the memory they point at
  (`ARIEL_SUBMIT_DUMP`, `system/libs/agc_dump.c`; runs `20261110-151752-system`, `-152415-system`
  and an ssh run with extra ranges; the files stay in `private/dumps/`): every draw's
  `CB_COLOR0_BASE` is the display buffer it flips (0/1/2), `COLOR_8_8_8_8` UNORM, target and
  shader masks `0xf`, blend src-alpha / one-minus-src-alpha. The first draw of each frame is a
  full-screen quad (viewport 3840x2160) whose pixel shader returns a 1x1 texel `0xff191212` times
  the vertex colour (1.0) times its constants (1.0): never black if it writes. B's buffers write
  none of `CB_COLOR_CONTROL` (`0x28808`), `PA_CL_CLIP_CNTL`, `PA_SC_MODE_CNTL_0`,
  `DB_ALPHA_TO_MASK`, `PA_SC_CONSERVATIVE_RASTERIZATION_CNTL`; A writes all five. After the
  kernel's CLEAR_STATE `CB_COLOR_CONTROL` is 0, MODE `CB_DISABLE` (Linux `clearstate_gfx10.h`,
  `gfx10_SECT_CONTEXT_def_4`), and Ariel's system preamble does not write it
  (`sdk/src/draw.c`: only `ariel_cmd_gfx_default_state()`'s `k_fixed_state` does). AnyPS5's
  initial context holds `0x00cc0010` there (`QueueState.hpp:220-252`, source level 5: an
  emulator). **Experiment** (not committed): the same build with `0x28808 = 0x00cc0010` written
  by the system preamble: B `4070 4058 10 10 10 12 12 11 11` (`20261110-153329-system`; A in the
  same round `126 463 3328 3308 0 3839 3840 3839 3843`); **control**, the build without it: B
  `0 0 0 0 0 0 0 0 0` (`20261110-153645-system`). Not read yet: why B falls to 10-12 of 4096
  after 10 s (another of the five defaults, or a dark scene), and A's one window of 0. The
  preamble's printed size stayed 144 dwords with the 3 added: the IB is padded to 8.
- **B with the console's initial context** (`20261110-164109-system`, headless, gfx-ok; the 81
  registers of `sdk/PROPOSAL-initial-context.md`, 92 since 2026-12-22 and those not yet run on the
  board, in the system preamble, then 368 dwords, 376 with
  A's tessellation rings): B 45 s, 988 flips, the most non-black of 4096 in each 5 s
  `4070 4058 12 12 6 6 11 7 10`: lit in every window, the first two as in the
  `CB_COLOR_CONTROL`-only experiment, so the risk recorded before the run (`PA_CL_CLIP_CNTL`
  going from clipping off to on) did not show in this count. A: 2076 buffers, flips per 5 s
  `113 298 296 103 80 296 296 296 297`, lit `216 2947 3328 2187 3670 3839 3837 3837 3838` (the
  reference `20261110-153329-system`: 2090, lit `126 463 3328 3308 0 3839 ...`; one run each, so
  the window that was 0 is not called fixed). C at `scePlayGoInitialize`, H at `sceNetSocket`, as
  before. Still open: B's fall to 6-12 lit pixels after 10 s.
- **B's fall after 10 s is its loading screen** (`20261110-171405-system`, headless, gfx-ok, plan
  `run-b-frames`: the flipped buffer at 3, 15, 30 and 44 s by `ARIEL_FRAME_DUMP`, made PNG by
  `tools/texc --detile`; the frames stay in `private/frames/`). At 3 s a dark full-screen splash
  (the `0xff191212` background read in the dump above) with a dim logo in the middle; at 15, 30
  and 44 s a black screen with a small animated icon and a "Loading..." caption at the bottom
  right, the icon's shape different in each frame. So the 6-12 lit samples of 4096 are that
  corner, not a draw defect. Not known yet: why B stays on that screen for 30 s and more (a
  wait on a file, a service, a thread, or simply a long load); headless, no input.
- **B leaves "Loading..." at about 50 s and then flips at 60 Hz** (`20261110-173337-system`,
  headless, gfx-ok, plan `run-b-load`: 120 s, frames at 5, 15, 30, 60, 90 and 118 s). Lit samples
  of 4096 per 5 s: `4070 4058 10 12 12 6 11 11 10 10 4068 4068 ...` (4068 to the end); flips per
  5 s: `224 119 111 101 107 96 84 77 71 67 180 300 300 ...` (300 = the 60 Hz vblank clock to the
  end). The log shows no silent wait during the 40 s: the title keeps working in every 5 s
  window, counted between the Ngs2 render markers (about 5.5 s each): 95-480 flexible heap maps
  (1923 `SceLibcHeap` maps in all) and 300-1100 `sceAgcDriverGetResourceRegistrationMaxNameLength`
  calls (its resource registration), with 1395 direct allocations in all (815 of them 64 KiB,
  one BO each, none in VRAM). It reads one file, `/app0/res.pak` (its `stat` of a bare
  `res1.pak` has no mount, ENOENT, and it goes on); it makes 3 threads (save, trophy, audio
  out), none for loading, so the load runs beside the loading screen. Right before the menu it
  asks for its 4 add-ons (not installed) and starts its first sampler voice. So the load is
  long, not stuck; the frame rate during it falls from 45 to 13 per second as it goes. Not
  measured: where those 40 s go (the title's own work, or Ariel's map / allocate / read calls
  growing in cost); no timing per call is logged. The frames (6 PNGs) are for the author; the
  call-trace log of this run is 152 MB, 2.08 M lines of that one AGC call after the load.
  The author looked at the frames: 30 s still "Loading...", 60 s the title's own menu (B
  reaches its menu). For comparison the author cites videos of a retail PS5, about 15-20 s from
  the system menu to the title's menu (not measured by us; a small, light title), so the
  load here is about 2-3 times longer: the next thing to explain.
- Where B's load goes (`20261110-175533-system`, `run-b-load` 120 s and `run-a` 45 s, headless,
  the run summary's new table of wall-clock time inside each Ariel function, TSC ticks):
  `sceKernelMapNamedFlexibleMemory` holds **45.6 s** in 1923 calls, 23.7 ms on average, the
  longest 40.9 ms. All but one are 64 KiB CPU-only `SceLibcHeap` maps (the libc heap growing;
  the other is its first 20 MiB), so the time is not the host's mmap but the address search:
  `choose_va` (`system/libs/kernel_direct.c`) is a first fit from the arena's start that steps
  one 16 KiB page at a time and scans every mapping and reservation at each step, under the
  memory lock. That is Ariel's cost, growing with the maps already made; the timer starts after
  the lock, so a thread waiting for it is not in the figure. Title A makes one flexible map in
  45 s and has no such plateau. The larger rows above it are waits on other threads
  (`sceKernelUsleep` 163.9 s, `sceAudioOutOutput` 117.9 s, the audio thread's 5.3 ms per
  buffer); next come B's indirect register writes, `sceAgcDcbSetUcRegistersIndirect` 5.6 s
  (681,264 calls, 8.2 us each) and `sceAgcDcbSetCxRegistersIndirect` 5.5 s (690,450, 7.9 us),
  then `sceAgcDriverSubmitDcb` 2.4 s (5,079, 0.47 ms each). Direct allocation (0.26 s), direct
  maps (0.06 s) and file reads (`ariel_read` 0.09 s, 3,381 calls) are small. Not judged: the
  loading screen's own length on a retail PS5 (the author's 15-20 s is from videos). The table
  also shows title A spends 4.9 s in `sceKernelConvertLocaltimeToUtc` (33,828 calls, 145 us
  each). With the call log capped at 256 lines per function, B's log fell from 152 MB to 0.9 MB:
  `sceAgcDriverGetResourceRegistrationMaxNameLength` used the plain `ARIEL_CALL`, which had no
  limit (only `ARIEL_CALL_HOT` had one); B calls it 2,045,521 times in 120 s, with
  `sceAgcDriverRegisterResource` and `sceAgcDriverGetDefaultOwner`.
- After the search fix (`20261110-181241-system`, the same two cases): `choose_va` now sorts and
  merges the occupied ranges and jumps past the one in the way (`system/libs/va_fit.h`, the
  same addresses as the page walk: `system/test_va_fit`). B's 1923 flexible maps take 0.20 s in
  all, 105 us each, the longest 0.30 ms (before 45.6 s). Flips per 5 s: 221 180, then 300 (the
  vblank clock) in every window to 120 s; most lit pixels per 5 s 4070, then 4068 throughout:
  no window is left with only the loading screen's 6-12 (before, the eight from 10 s to 50 s).
  What the frames show (`private/frames/20261110-181241-system/run-b-load/`) is for the author
  to judge; not measured here: how long the loading screen itself now stays. B's table now leads
  with waits (`sceKernelUsleep` 192.5 s, `sceAudioOutOutput` 117.6 s), then the indirect
  register writes (9.2 s and 9.0 s, 1.14-1.16 M calls each at about 8 us: more frames drawn in
  the same 120 s). A unchanged: 2,094 buffers, flips 114 296 297 109 92 297 297 295 296.
- The card node refuses amdgpu's ioctls to a client that is neither master nor authenticated
  (`amdgpu_query_info(ACCEL_WORKING)` -13, `20261108-105756-part2`): making framebuffers needs
  root or the master.
