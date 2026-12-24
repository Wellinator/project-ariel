# Part III, step 5: the graphics libraries, up to the first frame

Part of [Part III](../README.md).

## Step 5: the graphics libraries, up to the first frame (2026-11-07, started)

The course is `sdk/PROPOSAL-agc-runtime.md` (approved 2026-11-07): Ariel's own libSceAgc writes
real gfx10 packets into the title's buffers, the driver submits those buffers at their own
addresses, VideoOut sits on the SDK's display. The functions, their sources and their tests are in
`research/libSceAgc-spec/context-state-op-and-board.md`; the code in `system/libs/agc.c`.

**On the board (`20261107-180322-system`)**: `sceAgcInit_0090(state, 13)`, the version-13 public
and internal register-default tables (137 and 24 groups; the data of that run was replaced on
2026-12-22 by `system/libs/agc_regdefs.c`, `research/clean-room/agc-defaults.md`) and `sceAgcGetIsTrinityMode` run; the
executable walks the tables with its own code and goes on to the display: libSceVideoOut
`sceVideoOutOpen` from `eboot.bin+0xadc9f9`.

**On the board (`20261107-181117-system`)**: libSceVideoOut `sceVideoOutOpen` gives the main
port (handle 1) and `sceVideoOutGetOutputStatus` reports the board's monitor, read without taking
the display (2560x1080 at 60 Hz: the PS5's 1080-class resolution, SDR; `videoout.c`,
`research/libSceVideoOut-spec.md`). The executable goes on to its event queues: libkernel
`sceKernelCreateEqueue` from `eboot.bin+0xadd511`.

**On the board (`20261107-181539-system`)**: the event queues (`kernel_equeue.c`, as
`research/libkernel-spec/sync.md` specifies them, with calls for Ariel's own producers: VideoOut
flips, GPU events) run; the executable creates its queue "eq to wait flip" and asks for flip
events: libSceVideoOut `sceVideoOutAddFlipEvent` from `eboot.bin+0xadd548`.

**On the board (`20261107-182421-system`)**: the flip event on that queue, the output-mode check
(the title asks for an 8K mode, answered unknown, and takes its 3840-wide path), the pending-flip
check and flip rate 0 run (`research/libSceVideoOut-spec.md`). The executable then submits a flip
before it has registered any buffer: `sceVideoOutSubmitFlip` from `eboot.bin+0x1719d2b`.

**On the board (`20261107-183107-system`)**: the blank flip is shown on VideoOut's headless vblank
clock (a 60 Hz grid; the monitor is not Ariel's in a gfx-ok run) and its flip event wakes the
executable. It registers three 1920x1080 display buffers, **tiled and DCC-compressed**, is refused
the 120 Hz output mode as a 60 Hz console output refuses it, reads its first data file through APR
and goes on to save data: libSceSaveData `sceSaveDataInitialize3` from `eboot.bin+0x1721d94`.

**On the board (`20261107-183724-system`)**: libSceSaveData's initialize and save-data memory
(`savedata.c`, `research/libSceSaveData-spec.md`: one blob per user and slot in the title's own
folder, written through): the executable sets up a 4,096,000-byte blob and goes on to
libSceSystemService `sceSystemServiceGetHdrToneMapLuminance` from `eboot.bin+0x1719f38`.

**On the board (`20261107-184109-system`)**: libSceSystemService (`system_service.c`,
`research/libSceSystemService-spec.md`): the title reads an SDR tone-map luminance, then sets up its
graphics device: it creates the queue "Eop Event Queue GfxDeviceAgc" and asks for GPU
end-of-pipe events, libSceAgcDriver `sceAgcDriverAddEqEvent` from `eboot.bin+0x11e57a7`.

**On the board (`20261107-184505-system`)**: libSceAgcDriver's end-of-pipe events
(`agc_driver.c`, `research/libSceAgcDriver-spec/events-and-rings.md`): a thread of the title waits on them with a
500 ms timeout. The executable sets its window margins, maps its first command memory and writes
its first packet: libSceAgc `sceAgcCbReleaseMem` from `eboot.bin+0x3a5825`.

**On the board (`20261107-185458-system`)**: libSceAgc's packet writers start (`agc_cb.c`, the
command buffer's cursors and the title's callback written once; `research/libSceAgc-spec/context-state-op-and-board.md`):
`sceAgcCbReleaseMem` writes a RELEASE_MEM with a GPU-clock timestamp, checked against the words a
console wrote for the same arguments. The title goes on to `sceAgcDcbAcquireMem` from
`eboot.bin+0x3ac9e1`.

**On the board (`20261107-190125-system`)**: `sceAgcDcbAcquireMem` (an ACQUIRE_MEM that invalidates
the scalar and GL1 caches over the title's command memory, again checked against a console's
words). The title goes on to create its first shader: libSceAgc `sceAgcCreateShader` from
`eboot.bin+0x11b5faa`.

**On the board (`20261107-190618-system`)**: `sceAgcCreateShader` (`agc_shader.c`): the title's first
shader, a 288-byte geometry shader, is bound in place: the header's self-relative pointers become
addresses and the code's address goes into its program register, the GFX10 code itself untouched.
The header holds the layout the three references describe (`'1234'`, version `0x18`). The title
goes on to `sceAgcCreatePrimState` from `eboot.bin+0x11ea485`.

**On the board (`20261107-191530-system`)**: `sceAgcCreatePrimState` and the geometry halves: title
A creates 52 shaders at start-up (23 compute, 24 pixel, 3 geometry and one front / back pair of a
split geometry shader) and three primitive states. The front half's code ends by jumping to
`s[6:7]`, so the back half's address must reach that register pair at wave start (an open board
test, `TODO/part3-queue-history-optional.md`). The title goes on to libSceAgcDriver `sceAgcDriverSetTFRing` from
`eboot.bin+0x11aed39`.

**On the board (`20261107-192200-system`)**: libSceAgcDriver's tessellation factor ring and hull
off-chip parameter are recorded (the board's uconfig registers for both are known and fit the
title's values; they are to be written before its buffers). The title's graphics start-up is done
and it goes on to audio: libSceAjm `sceAjmInitialize` from `eboot.bin+0x1bea45b`.

**On the board (`20261107-192604-system`)**: libSceAjm, the audio codec engine (`ajm.c`,
`research/libSceAjm-spec.md`): the title opens a context and registers the ATRAC9 codec, then goes
on to audio output: libSceAudioOut2 `sceAudioOut2Initialize` from `eboot.bin+0x1bfe56a`.

**On the board (`20261107-194718-system`)**: libSceAudioOut2 over the SDK's audio port
(`audio_out2.c`, `research/libSceAudioOut2-spec.md`): one context (grain 256 frames, queue depth 2)
owns the process's SDK port; the title's FMOD thread sets each grain's buffer on its stereo float
port, advances and pushes, and the SDK's blocking write is its audio clock. The plan's `run-a` now
takes the device from PipeWire (`shell/with_audio_device.sh`, no sudo). The title then opens its
Unity resources and stops at libSceRtc `18B2NS1y9UU` (name not known) from
`Il2cppUserAssemblies.prx+0x299db0`.

**On the board (`20261107-195359-system`)**: libSceRtc `sceRtcGetCurrentTick` (`rtc.c`,
`research/libSceRtc-spec.md`; microseconds since year 1). The title then stops at libkernel
`sceKernelGetModuleInfoForUnwind` from `libc.prx+0x3715c`: a C++ exception is being unwound.

**On the board (`20261107-195901-system`)**: the exception came from a refused call: the title's
heap gives a block's pages back with a fixed `sceKernelReserveVirtualRange` over its own mapping,
which Ariel refused. A fixed reservation now replaces the mappings in its range, as FreeBSD's
`MAP_FIXED` and AnyPS5 do, keeping the direct memory (`research/libkernel-spec/memory-ranges.md`; board
test `direct`, 13 checks and a control). The title goes on to `sceKernelCheckedReleaseDirectMemory`.

**On the board (`20261107-201605-system`)**: the direct-memory release (whole allocations; board
test `direct` 23 checks), a lock over libkernel's memory tables (two of the title's threads raced
an allocation into wrong bounds), and the unwinder's three calls (`kernel_unwind.c`,
`research/libkernel-spec/modules.md`): a title module's `.eh_frame`, and for Ariel's own code the
host image's, so the title's libunwind walks through Ariel's frames. The exception is caught; the
title's IL2CPP walks the whole stack first, down to glibc's `_start`. The title then loads system
modules for its `PSN.prx` plug-in and stops at libSceJson2 `cK6bYHf-Q5E` (name not known).

**On the board (`20261107-202913-system`)**: libSceJson2, the 27 functions `PSN.prx` imports
(`json2.c`, `research/libSceJson2-spec.md`). A C++ API whose objects live in the title's memory:
`Value` 32 bytes, handles 8, `Pair` with its value at +0x10, `InitParameter2` 0x28 (AnyPS5's
reading of the firmware module, confirmed by PSN.prx's own layout); all memory from the title's
`MemAllocator`. PSN.prx builds its Initializer and parameter, then stops at libSceNet
`sceNetPoolCreate` from `PSN.prx+0x2ed01`: it creates its network pool and SSL / HTTP before it
initialises the JSON library.

**On the board (`20261107-203606-system`)**: PSN.prx's network initialisers, with the NP offline
(the author's decision): a libSceNet pool, a libSceSsl context, a libSceHttp2 context and a
libSceNpWebApi2 library context, each numbered from 1 (`net.c`, `ssl.c`, `http2.c`,
`np_web_api2.c`; one spec each in `research/`). The title's `libSceNpCppWebApi.prx` then maps its
pool and initialises libSceJson2 through the title's allocator. The title stops at
libSceNpGameIntent `sceNpGameIntentInitialize` from `PSN.prx+0x5ff1`.

**On the board (`20261107-204445-system`)**: libSceNpGameIntent (`np_game_intent.c`,
`research/libSceNpGameIntent-spec.md`): initialised; offline no intent ever arrives, and the
refusals follow firmware 13.42 traces. PSN.prx then loads system module 0xcc and stops at
libSceGameUpdate `YJtKLttI9fM` (name not known) from `PSN.prx+0xc3ec`.

**On the board (`20261107-204729-system`)**: libSceGameUpdate (`game_update.c`,
`research/libSceGameUpdate-spec.md`): requests in the module's 8 slots; offline every check
answers "no update". PSN.prx stops at libSceNpEntitlementAccess
`sceNpEntitlementAccessInitialize` from `PSN.prx+0x5832`.

**On the board (`20261107-205016-system`)**: libSceNpEntitlementAccess (`np_entitlement_access.c`,
`research/libSceNpEntitlementAccess-spec.md`): the SKU reads full, no add-on is installed, and
every request to the server answers signed out. PSN.prx stops at libSceNpSessionSignaling
`ysmw6J-P8Ak` (name not known) from `PSN.prx+0x1edd2`.

**On the board (`20261107-205307-system`)**: libSceNpSessionSignaling (`np_session_signaling.c`,
`research/libSceNpSessionSignaling-spec.md`): contexts exist, no connection activates offline.
PSN.prx's `PSN_PrxInitialize` returns; the title's Unity code starts its plug-ins' event handlers
and save-data threads and stops at libSceNpUniversalDataSystem
`sceNpUniversalDataSystemInitialize` from `PSN.prx+0x28bac`.

**On the board (`20261107-205846-system`)**: libSceNpUniversalDataSystem (`np_uds.c`,
`research/libSceNpUniversalDataSystem-spec.md`), the PS5's event channel: property objects,
arrays and events in AnyPS5's model; posted events go to the log, trophy events are recognised.
PSN.prx stops at libSceNpTrophy2 `sUXGfNMalIo` (name not known) from `PSN.prx+0x26947`.

**On the board (`20261107-210156-system`)**: libSceNpTrophy2, first stage (`np_trophy2.c`,
`research/libSceNpTrophy2-spec.md`): contexts, handles and the unlock callback; the queries over
the title's trophy data stop the run until Ariel reads `sce_sys/trophy2/trophyNN.ucp`. PSN.prx is
done. The title loads its `CommonDialog.prx` plug-in, configures video out, sets up its save-data
memory, calls `sceSystemServiceHideSplashScreen` and stops at libSceIme `sceImeKeyboardOpen` from
`eboot.bin+0x171c9a1`.

**On the board (`20261107-210449-system`)**: libSceIme's keyboard calls (`ime.c`,
`research/libSceIme-spec.md`): a keyboard opens, with no device it reports no resource and no
events. The title then runs frames: it reads the pads and mouse, loads its Addressables
`settings.json` and `catalog.bin`, looks up `PSN_PrxUpdate`, and stops at libSceNpManager
`sceNpCheckCallback` from `Il2cppUserAssemblies.prx+0x2ea019c`.

**On the board (`20261107-210910-system`)**: libSceNpManager's twelve PSN.prx functions
(`np_manager.c`, `research/libSceNpManager-spec.md`): state callbacks delivered once, signed out,
by `sceNpCheckCallback`. The title leaves the NP behind and creates its shaders (55 registered),
then stops at libSceAgc `sceAgcCreateInterpolantMapping_10000` from `eboot.bin+0x11b0f87`.

**On the board (`20261107-212036-system`)**: `sceAgcCreateInterpolantMapping_10000` (`agc_shader.c`,
`research/libSceAgc-spec/context-state-op-and-board.md`): the pairs that wire each pixel shader input to the geometry
shader's output slot (SPI_PS_INPUT_CNTL_n values). Ariel follows OpenAGC, the only reference that
says it read the console's code for this function, including its offsets `0x10000000 + n` (AnyPS5
writes the register offsets themselves); the difference is settled where the array is written.
The title's first mapping is one input on slot 0, and it goes on to libSceAgc
`sceAgcDcbSetCxRegistersIndirect` from `eboot.bin+0x11d6d8a`.

**On the board (`20261107-213039-phase3`, `20261107-213522-system`)**:
`sceAgcDcbSetCxRegistersIndirect` is the AMD packet LOAD_CONTEXT_REG_INDEX with `{offset, value}`
pairs in memory (AMD PAL's layout, the console's words from prosper's oracle). Mesa never emits
that form, so it was measured first: the varyings test with its input table loaded as pairs over
a SET_CONTEXT_REG of the wrong table draws every pixel right, the control seen. The board's CP
reads the title's array as it lies, so the interpolant mapping now writes the register offsets
(`0x191 + n`, AnyPS5's) instead of OpenAGC's `0x10000000 + n` (a deviation if the console
writes those). The title's first call loads DB_SHADER_CONTROL and CB_SHADER_MASK, and it goes on
to libSceAgc `sceAgcDcbSetShRegistersIndirect` from `eboot.bin+0x11d7216`.

**On the board (`20261107-213931-phase3`, `20261107-214309-phase3`, `20261107-214418-system`)**:
the SH and uconfig forms (LOAD_SH_REG_INDEX, LOAD_UCONFIG_REG_INDEX) measured the same way, the
VS's argument SGPRs and VGT_PRIMITIVE_TYPE loaded as pairs over wrong values, every pixel right,
the controls seen; Ariel's three writers share one function. The title loads a compute shader's
eleven SH registers this way and goes on to libSceAgc `sceAgcCbSetShRegisterRangeDirect` from
`eboot.bin+0x3a5702`.

**On the board (`20261107-214735-system`)**: `sceAgcCbSetShRegisterRangeDirect`, a plain
SET_SH_REG (the console's words): the title sets the compute shader's eight user-data SGPRs and
goes on to its first dispatch, libSceAgc `sceAgcCbDispatch` from `eboot.bin+0x11d7628`.

**On the board (`20261107-215103-part2`, `20261107-215225-system`)**: `sceAgcCbDispatch`. The
console's DISPATCH_DIRECT has no SHADER_TYPE bit, which RADV and the SDK set; the title's own
copy and prefix-sum shaders run right with the console's packet on the gfx ring, and
USE_THREAD_DIMENSIONS in a shader's modifier makes the dimensions thread counts (measured). The
title records its first dispatch (96 workgroups) and goes on to libSceAgc `sceAgcDcbPushMarker`
from `eboot.bin+0x11d7253`.

**On the board (`20261107-215626-part2`, `20261107-215652-system`)**: debug markers. The
console's pop marker writes the thread-trace user-data register (as RADV's RGP markers do), and
the board takes it with no trace running; the push marker's console words are not known, so
Ariel writes a NOP holding the text. The title pushes "Sync" and goes on to libSceAgc
`sceAgcDcbEventWrite` from `eboot.bin+0x3ad9e1`.

**On the board (`20261107-220844-system`)**: the title's event write is a PS_PARTIAL_FLUSH
(the console's EVENT_WRITE, with the index mesa and AnyPS5 give the partial flushes). It then
acquires memory with CB/DB cache bits (`0x7fc0`) no console row covers, and the run stops
there.

**On the board (`20261107-221221-part2`, `20261107-221359-system`)**: the bits are the CB and
DB surface-sync stall enables; the console kept the ones its rows tried and Ariel keeps the
whole group, as AMD's PAL writes it, and the board takes the title's packet after a console
dispatch. The title records two more dispatches and its graphics state (136 context registers)
and goes on to libSceAgc `sceAgcDcbSetIndexSize_0600`: its first draw is near.

**On the board (`20261107-221736-system`)**: the index size is the console's write of the
VGT index type, the packet RADV uses for it (16-bit indices here). The title goes on to
libSceAgc `sceAgcDcbSetNumInstances`.

**On the board (`20261107-221950-system`)**: one instance (the console's NUM_INSTANCES), the
vertex shader's user data, and the title reaches its first draw, libSceAgc
`sceAgcDcbDrawIndex` from `eboot.bin+0x11d711a`.

**On the board (`20261107-222229-system`)**: the title's first draw is recorded: six 16-bit
indices (two triangles) in the console's DRAW_INDEX_2, the packet RADV draws with. Nothing has
been submitted to the GPU yet. The title then flushes and calls a libSceAgc function whose
name is not known (`LtTouSCZjHM`).

**On the board (`20261107-222505-system`)**: the function is `sceAgcCbNop` (padding, 10
dwords); the title goes on to libSceAgc `sceAgcDcbWriteData`.

**On the board (`20261107-223021-part2`, `20261107-223137-system`)**: the title builds a fence
in a scratch command buffer: a label write through the L2 (a destination mesa never uses; the
board writes it, and a control proves the check sees a write that did not happen), a release
and a wait, all with null addresses to be patched later. It goes on to libSceAgc
`sceAgcDcbWaitRegMem`.

**On the board (`20261107-223458-system`)**: the wait is the console's frame (a thread-trace
tag around the WAIT_REG_MEM); the title waits for its label to equal 1 and goes on to
libSceAgc `sceAgcGetDataPacketPayloadAddress_0090`, where it finds the label's address.

**On the board (`20261108-062605-system`)**: the label is found inside the NOP (the two
references disagree on where a NOP's payload starts; Ariel follows the one measured on a
running title, and for title A both put the label in the NOP's body) and the three packets are
patched to it. The title records another dispatch and goes on to libSceAgc
`sceAgcSuspendPoint`.

**On the board (`20261108-062906-system`)**: past the suspend point (Ariel has no suspend), the
title records a timestamp and asks for its first flip in the command buffer: libSceAgc
`sceAgcDcbSetFlip`.

**On the board (`20261108-063307-system`)**: the flip is recorded as a packet the GPU skips and
Ariel's submission will read (the console's own encoding is not known; a closed port gets the
console's null). The title records one more timestamp and submits its first command buffer:
libSceAgcDriver `sceAgcDriverSubmitDcb`.

**On the board (`20261108-063906-system`)**: before anything goes to the GPU, the submission
walks the buffer and checks every packet: its kind, its size, every address it hands the GPU
(not 0, and visible to the GPU at that address) and every register offset in the arrays it
loads. Title A's first buffer, 298 dwords and 49 packets (four dispatches, one indexed draw,
the flip), passes. The run stops there; the submission itself is the next step.

**On the board (`20261108-064341-part2`)**: the title's buffer does not start on the boundary
mesa uses nor has the size mesa pads to, and Ariel must not write past it. Measured: as the
second IB of a submission, such a buffer runs to its last dword (a label written by its last
packet; a control proves the check sees a last packet that did not run).

**On the board (`20261108-064613-system`)**: the title's first buffer writes 136 context, 44 SH
and 7 uconfig registers itself; the rest is the state the system starts it from, proposed in
`sdk/PROPOSAL-title-submit.md`.

**On the board (`20261108-072039-system`)**: the submission path with a buffer of known effects
(`system/test_submit`): the system's preamble, the runs where they lie, a mark after the flip and
after the interrupt release, all in one submission; the flip and the event come after the work
before them; a control sees a write that did not happen.

**On the board (`20261108-072321` to `-074607-system`)**: title A's first buffer hung the ring.
A trace of every packet (`ARIEL_SUBMIT_TRACE=1`) found the first dispatch never finished; its
shader writes the GDS, which amdgpu gives a job only through its BO list. With the whole GDS
(64 KiB) given to the title, **its first buffer ran on the GPU**: the flip and the interrupt's
event carried out, done in 214 us, no kernel message. The title goes on to libSceAgc
`sceAgcDcbResetQueue`.

**On the board (`20261108-080302-system`)**: `sceAgcDcbResetQueue` writes a console's words (a
thread-trace tag around a load of no registers; no state is cleared), which the CP takes
(`20261108-080230-part2`). The title enters its main loop ("MainLoop 1") while its first buffer
runs on the GPU (done in 358 us), and goes on to libSceVideoOut `sceVideoOutGetEventId`.

**On the board (`20261108-080748-system`)**: the flip's event read back
(`sceVideoOutGetEventId`, `sceVideoOutGetFlipStatus`); the main loop reads the user service
events, the IME and the pad, then the title's own `PSN.prx` calls libSceNpWebApi2
`sceNpWebApi2CreateUserContext`.

**On the board (`20261108-081035-system`)**: with a web API user context, the main loop creates
its Universal Data System and Trophy2 contexts and handles, reads the mouse, and stops at
libSceNpTrophy2 `sceNpTrophy2GetTrophyInfo`: the trophy data's second step.

**On the board (`20261108-081927-system`)**: the title's `trophy00.ucp` read (34 trophies, texts
`en-GB`), `GetTrophyInfo` of each. Title A loads its asset bundles, records its next frame and
stops at libSceAgc `sceAgcDcbWaitUntilSafeForRendering`.

**On the board (`20261108-083022` and `-083053-system`)**: the rendering wait is a gate in the
title's submission that the system opens once the display buffer is off the screen (its label
mapped uncached for the GPU: with a cached one the ring timed out). **Three of title A's buffers
ran**, four flips; the title stops at libSceAgc `sceAgcDcbDrawIndexAuto` in its fourth.

**On the board (`20261108-084155-system`)**: with `sceAgcDcbDrawIndexAuto` (the console's three
dwords), **title A runs its frame loop with no trap**: in 45 s, 644 command buffers and 644 flips
(headless: the video out shows the flips on a vblank clock, not on the screen). `ariel-run
--run-for SECONDS` ends such a run with a summary; the submission prints a line every 64th
buffer.

**On the real display (`20261108-115726-system-kms`, step 6)**: `ariel-run --display` (as root, the
graphical session stopped: `tests/plans/system-kms.tests`) turns the title's three display buffers into
KMS framebuffers of its own memory and shows its flips on the screen; the title's DCC, which the
board's display cannot read, is decompressed in place before each flip
(`sdk/PROPOSAL-agc-runtime.md`, amendment 1). In 120 s, 4883 flips on the screen; **the author saw
the title's screens, its text legible, in color**.
