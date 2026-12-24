# Proposal: the title's graphics libraries on the board, up to its first frame (2026-11-07)

Status: **approved 2026-11-07** (a bare "prossiga": options 1A, 2A, 3A, 4A, 5A and the order in
item 6; `docs/DECISIONS.md`). **Done 2026-11-08**: title A's first frame on the real display
(`20261108-115726-system-kms`, with amendment 1 below). Item 6.1, the first runs (`research/libSceAgc-spec/sources-and-init.md`): `Init_0090`, both
register-default tables and `GetIsTrinityMode` run on the board (`20261107-180322-system`); the
register-default values were OpenAGC's until 2026-12-22, now `research/clean-room/agc-defaults.md`.
VideoOut's open and output status run too (`20261107-181117-system`,
`research/libSceVideoOut-spec.md`); the equeue group runs
(`20261107-181539-system`, item 6.3). Part III step 5 (`sdk/PROPOSAL-title-loader.md`,
"Steps and checks" 5). It adds three PS5 libraries to `system/libs/` and changes what the loader maps
for the GPU; the SDK's public API (`sdk/include/ariel/`) is not changed, only reused.

## What is needed

Title A runs its start-up natively under `ariel-run` and stops at its first graphics call,
`libSceAgc` `sceAgcInit_0090` from `eboot.bin+0x3a495e` (`20261107-174200-system`, `tests/loader/README/step-4.md`).
From here to the title's first frame on screen, Ariel must supply:

1. `libSceAgc`: the functions that write PM4 packets into the title's command buffers, patch them,
   report their sizes, and build shader and state objects.
2. `libSceAgcDriver`: submission of the title's draw (DCB) and async compute (ACB) command buffers,
   GPU events into the title's event queues, and the registration calls.
3. `libSceVideoOut`: the title's display buffers, flips and flip events.
4. The memory the GPU reads: the title's own memory, including the module images that hold its
   shaders.

## Facts from the sources and the title

- **Surface** (`system/libs/nid_names.tsv`, `research/A-report.md`): every module of title A
  together imports libSceAgc 136 functions, libSceAgcDriver 28, libSceVideoOut 18; the executable
  alone 68 / 9 / -. By group (executable): 26 `Dcb*` packet writers, 12 `Acb*`, 6 `Cb*`, 12 patch
  functions on packets already written, 7 shader and state builders (`CreateShader`,
  `CreatePrimState`, `CreateInterpolantMapping_10000`, `FuseShaderHalves_0200`,
  `GetFusedShaderSize_0080`, `GetRegisterDefaults2`, `GetRegisterDefaults2Internal`), 4 others.
  There is no "set render target / texture / blend" call: the engine builds register values itself
  and hands them over as lists (`Set{Cx,Sh,Uc}Registers{Direct,Indirect}`), from
  `GetRegisterDefaults2` (inference from the names, `A-report.md`).
- **Command buffer object** (AnyPS5 `6c1efc7` `core/libs/SceTypes.hpp:400`, level 3): `bottom`,
  `top`, `cursor_up`, `cursor_down`, a callback for "out of space" and its user data, `reserved_dw`.
  Packets are allocated at `cursor_up`; when space runs out the library calls the title's callback
  (`libSceAgc/Command/src/Packet.cpp`). The title owns the memory, as on the PS5.
- **Submission** (AnyPS5 `libSceAgcDriver/Submit/src/Dcb.cpp`, level 3): `sceAgcDriverSubmitDcb`
  takes `{u32 *addr; u32 dw_num; u8 flags; ...}`; the multi forms take arrays of addresses and sizes.
  AnyPS5 interprets each buffer and turns draws into Vulkan work, every shader recompiled to SPIR-V
  (`research/III-anyps5-arch.md`). The board runs PM4 and RDNA code natively, so nothing needs
  translating.
- **Private packets.** `sceAgcDcbSetFlip` and the rendering wait are packets the system acts on, not
  the CP. AnyPS5 encodes them as a type-3 `NOP` (opcode 0x10, [K-NVD] `PACKET3_NOP`) with its own
  body: header `0xc004105c`, 6 dwords (handle, buffer index, flip mode, 64-bit argument) and
  `0xc0021018`, 4 dwords; its source calls the second "AnyPS5's internal encoding"
  (`libSceAgcDriver/Execution/include/VideoOutput.hpp:16-20`). The PS5's real encoding is not
  known to us; the title imports no `GetSize` for either, so nothing in the title depends on it
  (to confirm by reading the call sites). Emitter and consumer are both Ariel's.
- **Shaders at the title's addresses**: the title's own compute, NGG vertex and pixel shaders ran
  on the board from their bytes, with their header registers as they are (`tests/agc/README.md`,
  `20261107-115550-part2`, `20261107-123243-part2`). The 557 shader headers and their code are in
  the executable's image (`A-report.md`); the title asks for GPU read on a module image before its
  first graphics call (prot 0x12 then 0x11, `20261107-174200-system`). The loader maps module
  images as anonymous memory, CPU only (`system/loader/module.c:97`).
- **The title's memory on the GPU**: direct memory is amdgpu BOs with
  `AMDGPU_GEM_CREATE_VM_ALWAYS_VALID`, mapped at the same address for the CPU and the GPU, in pieces
  of at most 512 MiB (`system/libs/kernel_direct.c:47,123-128`); flexible memory with GPU bits is a
  userptr BO at its own address (`kernel_direct.c:439-485`). An always-valid BO needs no BO list in
  a submission; a userptr BO is validated per submission through the BO list (kernel
  `drivers/gpu/drm/amd/amdgpu/amdgpu_cs.c`, `amdgpu_cs_parser_bos`; to confirm on the board).
- **The SDK already has** the pieces below the title's buffers: submission with a user fence
  (`sdk/include/ariel/ring.h`), KMS scanout and flips on vblank with flip events
  (`display.h`), the display lease from the launcher (`sdk/PROPOSAL-title-launch.md`), and PM4
  encoders whose every opcode and field cites Mesa or the kernel and was compared with RADV
  (`sdk/include/ariel/pm4.h`, `cmdbuf.h`, `draw.h`).
- **Event queues** are specified (`research/libkernel-spec/sync.md`) but not implemented yet; the
  AgcDriver's `AddEqEvent(eq, id, udata)` and VideoOut's `AddFlipEvent` add events to them
  (AnyPS5 `libSceAgcDriver/Eq/src/Event.cpp:87-99`).
- **Register defaults**: Kyty `4733b7e` (`g_cx_reg_info1`) and AnyPS5
  (`libSceAgc/Command/include/RegisterDefaultsData.hpp`) both carry the tables
  `GetRegisterDefaults2` returns, level 3. The SDK already took one value from Kyty's table
  (`PA_SC_BINNER_CNTL_0` 0x2, `sdk/PROPOSAL-binner.md`).

## Options

### 1. libSceAgc

- **A. Ariel's own library in `system/libs/agc_*.c` that writes the gfx10 packet each call names
  (recommended).** Each writer emits the packet with the layout from [K-NVD] / [M-SID], through the
  SDK's encoders where one exists (`pm4.h`, `cmdbuf.h`, `draw.h`); the packet sizes and the
  arguments' meaning are checked against AnyPS5 (level 3) and its tests
  (`libSceAgc/tests/*.cpp`: sizes per call). The patch functions edit the fields of packets
  Ariel wrote, so the layout is Ariel's own and known. The private packets (flip, rendering wait,
  markers) are type-3 `NOP`s with an Ariel body: the CP skips them, the driver reads them.
  `GetRegisterDefaults2` returns the PS5's values (Kyty and AnyPS5, level 3, each one tagged); a
  test lists every difference from the SDK's RADV-matched default state, as the binner was.
  Closest to the PS5: the title's command buffers hold real PM4 that the GPU runs as written.
- B. Record calls into a private stream and translate at submit (AnyPS5's interpreter). A
  translation layer the PS5 does not have, and the title patches and jumps inside its buffers.

### 2. Submission (libSceAgcDriver)

- **A. The title's buffer, at its own address, as the IB of an amdgpu submission (recommended).**
  `SubmitDcb` / `SubmitAcb` / the multi forms walk the buffer's packet headers (sizes only, plus
  the bodies of Ariel's private `NOP`s and of `Jump` / indirect-buffer packets it wrote) and cut it
  at each private packet: each run of real packets is submitted as it is (gfx ring for DCBs,
  compute ring for ACBs); a flip is acted on when the run before it has finished (its fence), a
  rendering wait holds the runs after it until the buffer it names is off the screen. One worker
  per queue keeps the order, as the APR worker does (`research/libkernel-spec/apr.md`). Every
  userptr BO the title made GPU-visible goes in each submission's BO list.
- B. Copy the title's buffer into an SDK-owned IB. Costs a copy, and breaks the title's own
  addresses inside its buffers (labels, jumps, patches).

Known deviation in 2A: on the PS5 the flip and the wait are carried out by the system as the GPU
reaches them (mechanism not known to us); here the CPU acts at the fence of the run before. Visible
as latency only.

### 3. GPU events (eq events)

- **A. Triggered by the driver's worker at the fence of the run that holds the event packet
  (recommended).** A `RELEASE_MEM` / `EVENT_WRITE_EOP` with an interrupt selected is where a PS5
  title expects its event; amdgpu delivers no GPU interrupt to user space, so the walker also cuts
  there and the worker triggers the title's equeue event when that run's fence signals. Needs the
  equeue group first (`sync.md`: create, delete, wait, add / delete event, trigger).
- B. A thread that polls the labels the title's packets write. Spinning, and it must guess which
  labels matter.

### 4. Video out (libSceVideoOut)

- **A. Over the SDK's display, the system owning the mode (recommended).** `sceVideoOutOpen`
  takes the launcher's lease (or the display when run alone); `RegisterBuffers2` turns the title's
  own buffers (in its direct memory) into KMS framebuffers from the BO behind each address, in the
  format and tiling the attribute names (an AMD format modifier; scanout of a tiled buffer is not
  verified on the board yet: a test first); `SubmitFlip` and the DCB's flip both end in the SDK's
  flip on vblank; flip events and `GetFlipStatus` come from the SDK's flip events. This also
  removes a deviation recorded in `docs/PS5-ALIGNMENT.md` ("the title drives the leased CRTC
  itself"): the title registers buffers and submits flips, the system keeps the mode.
- B. Copy the title's buffer into SDK scanout buffers at each flip. A blit per frame and a second
  set of buffers the PS5 does not have.

### 5. Module images for the GPU

- **A. When the title asks (recommended).** `sceKernelMprotect` with GPU bits on a module image
  makes that range a userptr BO at its own address, as flexible memory already does
  (`kernel_direct.c`); without the bits the image stays CPU only. This is what the title showed it
  expects (it asks before its first graphics call).
- B. Every module image GPU-visible at load. Simpler, but more than the title asked for.

### 6. Order of the work (each step built, tested and committed)

1. libSceAgc state builders on the CPU: `Init_0090`, `GetRegisterDefaults2(Internal)`,
   `CreateShader`, `CreatePrimState`, `CreateInterpolantMapping_10000`, `FuseShaderHalves_0200` /
   `GetFusedShaderSize_0080`. Test: the title's own shader headers (`private/work/gameA/`) through
   `CreateShader` give the registers Part II already ran right; control: a corrupted header is
   refused.
2. The packet writers and patches, in the order the title calls them (trap-driven). Test: each
   packet decoded field by field by an independent decoder built from [M-SID] / [K-NVD], sizes =
   the `GetSize` answers; control: a wrong field width is caught. The packets the SDK already
   emits keep their RADV comparison.
3. The equeue group (libkernel, `sync.md`), with its tests and controls.
4. Submission (option 2A) and eq events (3A); the module-image BOs (5A). Board: the title's DCBs
   run and their fences signal; each submitted buffer is saved under `captures/` and summarised
   (packets by opcode, unknown opcodes counted: the title may write some packets itself, inline,
   without a library call). A GPU hang is reported with the last run's address.
5. VideoOut (4A): a scanout test of the title's buffer format first (gfx-ok), then the title's
   first frame on screen, in the author's window.

## Open on gfx1013 (observed and recorded when they come)

- Which registers the title writes that a user IB may not (amdgpu runs user IBs without a register
  checker on gfx10; a protected register faults): seen at the first submissions.
- Whether the title expects a hardware state the PS5's system sets before its first DCB (the
  kernel's own preamble, `gfx_v10_0_ring_emit_cntxcntl`, is all an amdgpu IB gets): seen in the
  first DCB's contents.
- The largest IB amdgpu takes on the board, against the title's buffer sizes.

## To decide

1. Option 1A (Ariel's own libSceAgc writing real gfx10 packets; private packets as `NOP`s;
   the PS5's register defaults from Kyty / AnyPS5, level 3, differences listed)?
2. Option 2A (the title's buffers submitted at their own addresses, cut at Ariel's private packets,
   one ordered worker per queue)?
3. Option 3A (eq events at the fence of the run that holds them; the equeue group first)?
4. Option 4A (VideoOut over the SDK's display; the system keeps the mode; a tiled-scanout test
   first)?
5. Option 5A (module images GPU-visible when `sceKernelMprotect` asks)?
6. The order in item 6?

## Amendment 1 (2026-11-08): the title's DCC on this board's display

Status: **approved 2026-11-08** (the author chose option 1 below, "Vamos seguir com a opção 1");
**done**: title A on the real display, `20261108-115726-system-kms` (docs/BOARD-FACTS.md).

Facts (docs/BOARD-FACTS/scanout-formats.md, "Scanout formats and title A's display buffers"):

- The board's display engine (DCN 2.0.1) lists, for XR24, SW_64KB_R_X with and without DCC; its
  DCC only not pipe-aligned, with independent 64-byte blocks of at most 64 compressed bytes
  (`20261108-103916-part2`). A SW_64KB_R_X framebuffer without DCC scans out right: the CRTC CRC
  equals the linear picture's (`20261108-105812-part2-kms`).
- Title A renders its display buffers in SW_64KB_R_X with DCC pipe-aligned, blocks of 256 bytes,
  not independent (`CB_COLOR0_DCC_CONTROL 0x48`, `ATTRIB3 0x4dc6c000`; `20261108-104231-system`).
  It hands VideoOut the same DCC control (0x48) and a DCC clear color, and registers a metadata
  address 0xC000 bytes after the CB's DCC; after 45 s the keys there have nearly the same
  histogram as the CB's (`20261108-111345-system`): the title writes a displayable copy of its
  keys. On the PS5, then, the display engine reads the compressed buffer itself (level 3: the
  attribute's fields and the copy; no hardware document). This board's display cannot: it does
  not take 256-byte blocks.
- Mesa (`ac_surface.c`) gives GFX10 textures independent 128-byte blocks; that the texture unit
  reads the title's 256-byte non-independent blocks is not established. The block that wrote them,
  the CB, reads them back: RADV's DCC decompress on a graphics queue is a draw with
  `CB_COLOR_CONTROL.MODE = CB_DCC_DECOMPRESS` (6, `gfx10.json`) and a fragment shader that does
  nothing (`radv_meta_fast_clear.c`: `radv_meta_nir_build_fs_noop()`, `custom_blend_mode`).

Options:

1. **In-place decompress before each flip (chosen).** At a flip cut the submission adds a
   full-screen draw over the display buffer with the title's own CB_COLOR0 registers in
   DCC_DECOMPRESS mode, then writes the CB's DCC keys as uncompressed (0xFF, RADV's
   `DCC_UNCOMPRESSED`) so that the title's next frame does not read stale keys, then flushes; the
   buffer is a SW_64KB_R_X framebuffer without DCC. The context and SH registers the draw changes
   are written back from a shadow of what the title wrote. One set of buffers, the title's own;
   the display reads the title's memory. Deviation from the PS5 (recorded in
   docs/PS5-ALIGNMENT.md): a GPU pass the PS5's display makes unnecessary.
2. A copy into SDK buffers at each flip (4B): a full-frame write, a second set of buffers.
3. Scanning out the title's displayable keys: not possible, the display does not take 256-byte
   blocks.
