# libSceNgs2, libSceAudioOut and libSceAudioOut2: what a title sees of the mix (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of parts of `system/libs/ngs2.c` (audit of 2026-12-08, row 17: H for the default channel map and
the two Geom calls, M for the option checks, the block consumption, the commands, the parameter
handlers, the voice state and the render), the stereo folds of `system/libs/audio_out2.c` and
`system/libs/audio_out.c` (row 32: H) with `sceAudioOutGetPortState` (M), and one copied case
sequence of `system/test_audio_out2.c`. This file is the whole input of the implementer of step
2: facts with their source and rank, Ariel's internal contract, the tests, the open decisions.
Where nothing but an implementation says how, it says **implementer's choice**; where Ariel must
pick a value, **Ariel's own choice** (the main session decides, section 7).

## 0. Rules for the implementer
- Read: this file; `research/clean-room/README.md`; what remains of the three library files after
  the cut (the structures with their size asserts, the handle tables, the remaining calls, the
  per-voice helpers named in section 5); `system/libs/process.h`, `system/libs/audio_trace.h`,
  `system/libs/system_audio.h`, `sdk/include/ariel/audio.h`; `system/test_ngs2.c`,
  `system/test_audio_out.c`, `system/test_audio_out2.c`, `system/Makefile`,
  `system/libs/nid_table.c`; `research/libSceNgs2-spec.md`, `research/libSceAudioOut-spec.md`,
  `research/libSceAudioOut2-spec.md` (facts; where they differ from this file, this file wins);
  `sdk/PROPOSAL-ngs2.md`, `sdk/PROPOSAL-ngs2-reverb.md`, `sdk/PROPOSAL-audio.md`; the public
  standards of section 4 (ITU-R BS.775, ATSC A/52, Microsoft's WAVEFORMATEXTENSIBLE page).
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are
  evidence for the spec writer only); the removed code in any form (`git log -p`, `git show`,
  `git blame`, `git diff` or an old checkout of the three library files or of the test lines the
  cut removes); `private/license-audit-20261208/`.
- **Run the cut without opening it:** `bash research/clean-room/cuts/av-audio.sh` from the
  repository root, before you open any of the four files. It prints only counts. It refuses
  (exit 1) if a file changed since this spec was written; then ask the main session. The markers
  it leaves name what was removed; the remaining code still calls some removed definitions by
  name (section 5): give each the signature its call implies, or change the call.
- Ranks (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): **2** a title's own call sites
  (Ariel's board runs, `captures/`); **4** a third party's measurement or firmware reading as an
  emulator's notes report it. Here: (4a) prosper's reading of the PS5 module, (4b) the PS5
  `libSceNgs2.native` module of firmware 3.20 / 4.03 run on a PC with chosen inputs (a module
  measurement, not a console), (4c) what fma-rc read in the module of firmware 12.70, (4d) a PS5 of
  firmware 13.60, measured by a payload, (4e) the PS4 firmware 11.00 library run on a PC (PS4, same
  interface), (4f) a shipped title's call as AnyPS5's notes report it; **5** two emulators that
  agree (AnyPS5 with shadPS4 or Kyty); **6** one emulator alone. A fact cited to an emulator is
  restated here; you do not need the source.
- Nothing in this file was measured on a PS5 by the project. The board runs cited are title B's.

## 1. The cut

`bash research/clean-room/cuts/av-audio.sh` (tried on a copy 2026-12-21: exit 0; ngs2.c 2764 ->
1657 lines, audio_out2.c 1133 -> 1125, audio_out.c 466 -> 427, test_audio_out2.c 1289 -> 1256).

**`system/libs/ngs2.c`.** Removed, with every helper that served only them:
- the default channel map (the levels a port uses when it has no matrix) and the mastering
  voice's channel remap;
- the system option rule of `sceNgs2SystemQueryBufferSize` / `sceNgs2SystemCreate` (both calls stay;
  the rule they call is gone) and the rack option rule of `sceNgs2RackQueryBufferSize` /
  `sceNgs2RackCreate` (both stay), the custom racks' part included;
- the sampler's block consumption: the reader that yields the voice's next frame, what happens at
  a block's end (repeat, callback, leave the queue) and the replay a PLAY starts;
- `sceNgs2VoiceControl` and every parameter handler, `sceNgs2VoiceRunCommands`,
  `sceNgs2VoiceGetState`;
- `sceNgs2SystemRender`, the per-voice render order (a voice after its sources) and the write
  into the title's buffers;
- `sceNgs2GeomCalcListener` and `sceNgs2GeomApply` with their vector helpers.

Stays (clean or Ariel's own; do not change its behaviour): constants, title structures, records,
handle tables and lock, the stop helper, the declared-id log, the system and rack Query/Create
calls, RackDestroy, RackGetVoiceHandle, GetStateFlags, the setup reset, the event machine, the
sampler setup, the block queueing, the callback queue, the PCM and VAG decoders, the resampler, the
port mix, the reverberator, the mixer setup, the two Geom resets.

**`audio_out2.c`:** the stereo fold table and its two level constants (port creation and the grain
mix, which read it, stay). **`audio_out.c`:** the 8-channel tables (the "std" order, the 8-channel
fold) and `sceAudioOutGetPortState` (its structure stays). **`test_audio_out2.c`:** lines 992-1025,
the checks of `sceAudioOut2Set3DLatency` and the mastering stage (a third party's case sequence;
rewrite them from section 6; the library functions were rated facts-only and stay).

Update `ngs2.c`'s header comment: its "Sources" paragraph names this file for the parts you write.

## 2. Common facts (libSceNgs2)

- **Calls** are SysV x86-64, reached through `nid_table.c` (library libSceNgs2). Every call returns
  `int`: 0 or a code `0x804A8xxx` (the constants at the top of `ngs2.c`). All state is changed
  under the file's one lock; a title's callback is never called with it held.
- **Handles** are the addresses of the records in the title's buffers (system, rack, voice); the
  remaining lookups recognise them. Invalid voice `0x804A8203`, rack `0x804A8202`, system
  `0x804A8201` (4a).
- **The rule** (`docs/DECISIONS.md` 2026-11-09, `sdk/PROPOSAL-ngs2.md` option A, "no instruction
  swallowed"): every parameter id and command is applied, declared (accepted, logged once per rack
  and id by the remaining declared-id log, not modelled) or a stop (`ariel_stop` naming the id, the
  size and the caller, via the remaining stop helper). A value whose console answer no source gives
  stops. Below, **stop** means this.
- **Voice states and flags.** Flags INUSE 0x1, PLAYING 0x2, PAUSED 0x4, STOPPED 0x8, EMPTY 0x20;
  the published values: empty 0, playing 0x3, paused 0x5, stopped 0xB (4b, Kyty agrees on the
  machine). They are published at the end of each render (section 3.7); the event machine that
  stays sets INUSE at once on PLAY.
- **Channel order** of a voice and of a render buffer (console order; AnyPS5, Kyty and shadPS4,
  whose PS4 "8CH_STD" formats swap the two back pairs, agree, rank 5): 1 = C; 2 = L R; 6 = L R C
  LFE Ls Rs; 8 = L R C LFE Ls Rs Lb Rb (Ls/Rs the side or surround pair, Lb/Rb the back pair).
  The LFE is channel 3 of a 6- or 8-channel layout.

## 3. The title-visible functions
### 3.1 System option (`sceNgs2SystemQueryBufferSize` `pgFAiLR5qT4`, `sceNgs2SystemCreate` `koBbCMvOKWw`)

`struct ngs2_system_option` (144 bytes, kept): size u64 +0, name[64] +8, job scheduler options
4 x u64 +72, flags u32 +104, max_grain_samples +108, num_grain_samples +112, sample_rate +116,
max_voice_channels +120, reserved[5].
- A null option means the defaults: max grain 512, grain 256, 48000 Hz (AnyPS5 and shadPS4 agree,
  rank 5), max voice channels 8 (rank 6).
- Checks, the first that fails answers, in this order (4a): size != 144 `0x804A8013`; max grain not
  a multiple of 64 in 64..2048 `0x804A8311`; grain not a multiple of 64 in 64..max grain
  `0x804A8310`; rate not one of 11025, 12000, 22050, 24000, 44100, 48000, 88200, 96000, 176400,
  192000 `0x804A8051` (the same ten in shadPS4, rank 5); max voice channels outside 1..37
  `0x804A8052`.
- Flags: the module does not check them (4a); bit 1 is passed by a title (4f). Ariel:
  0 or 0x2 accepted, anything else stops. Any non-zero job scheduler option stops (the title's
  render jobs are not modelled). Where in the order these two stops fall: implementer's choice.

### 3.2 Rack option (`sceNgs2RackQueryBufferSize` `0eFLVCfWVds`, `sceNgs2RackCreate` `cLV4aiT9JpA`)

The remaining calls take from this rule the rack's shape (the remaining shape record: voices,
ports, matrices, blocks per voice, channels, inputs, filters, max grain, peak blocks, name,
custom buffers / modules / module ids / voice state size) or an error code.
- Rack ids: sampler 0x1000, submixer 0x2000, reverb 0x2001, mastering 0x3000, custom sampler
  0x4001, custom submixer 0x4002, custom mastering 0x4003; any other id stops. Option sizes
  (the structures in the file, rank 5): 216, 200, 184, 184, 1304, 1288, 1288. A size that differs
  stops. The rack option's flags are not read (title B passes 0x40000000, rank 2); log each new
  value once with the remaining flags logger.
- **Null option** = defaults (AnyPS5 and shadPS4 agree, rank 5, unless noted): every rack max grain
  512, matrices 1, ports 8, channels 8, peak blocks 8; sampler voices 256, blocks per voice 4,
  filters 8; submixer voices 1, inputs 1, filters 8; reverb voices 1, inputs 1; mastering voices 1
  (rank 6; shadPS4 has 2: section 7), matrices 0, ports 0, inputs 1. A custom rack with a null
  option stops.
- **Sampler and custom sampler:** max_waveform_blocks 0 or above 32 `0x804A8053`, before the peak
  and buffer-count checks (4b). Sampler: num_peak_meter_blocks outside 1..256 `0x804A8092` (4b).
  **Submixer:** peak blocks outside 1..256 `0x804A8092` (4b); channels, inputs, filters from the
  option. **Mastering:** channels from the option, inputs 1, peak blocks taken unchecked (rank 6).
  **Reverb:** reverb_size other than 1 stops; channels from the option, inputs 1.
- **Custom submixer and custom mastering:** max_channels above 37 `0x804A8052` (4c for custom
  mastering); max_inputs 0 or above 2 stops.
- **The custom part** (structure in the file: state size, buffers, module count, 24 module slots
  of 40 bytes, 16 port slots): num_buffers 0, above 4 or below the rack's inputs `0x804A830B`
  (rank 6; after the blocks check, 4b); more than 24 modules or 16 ports stops; a custom mastering
  rack with modules stops; a module whose source, extra or destination buffer index is not below
  num_buffers `0x804A8306` (rank 6); a module other than the filter (0x13) stops; a filter module
  with an option pointer or state stops; num_buffers other than 1 stops; a port slot whose source
  buffer is not below num_buffers stops. The module ids of the shape are kept for section 3.3.
  A filter's "state" is a non-zero state size; an offset with size 0 is accepted (visible: the code before the rewrite stopped on it).
- After the per-rack part: 0 voices, 0 channels or more than 8 channels stop; more than Ariel's
  bounds (4096 voices, 32 ports, 32 matrices; the file's constants) stop.

### 3.3 `sceNgs2VoiceControl` (`uu94irFOGpA`)

`int sceNgs2VoiceControl(uintptr_t voice, const struct ngs2_param *list)`
- Null list `0x804A8360` first, then an invalid voice `0x804A8203` (4a).
- The list: each parameter starts with a header {u16 size, i16 next, u32 id}; `next` is the byte
  offset from this parameter to the next, 0 ends the list. Parameters apply in list order; the
  first non-zero answer is returned and the rest of the list is not applied (4b for PLAY on a voice
  with no setup: `0x804A8351`, the rest skipped); the ones before it stay applied.
- A parameter's rack is `id >> 16` (0 = any rack). A non-zero rack other than the voice's stops,
  except the custom forms below. A size below the parameter's structure stops. An id not listed
  stops. The structures and sizes are in the file.

| Id | Behaviour (rank) |
|---|---|
| 0x0001 matrix levels {matrix_id, num_levels, levels*} | as command 5, section 3.4 |
| 0x0002 port volume {port, level} | as command 6, section 3.4 (the per-param clamp 4b) |
| 0x0003 port matrix {port, matrix_id} | as command 7, section 3.4 |
| 0x0004 port delay {port, num_samples} | a port past the rack's ports stops; the value kept; non-zero declared |
| 0x0005 patch {port, dest_input_id, dest_handle} | dest 0 cuts the port (an input id other than 0 stops). Otherwise the destination is a voice handle, or a rack handle naming its voice 0 (rank 6); it must be a voice of a non-sampler rack of the same system, else stop; an input id other than 0 stops. A port past the rack's ports stops. Patches into a reverb voice go to the remaining reverb trace |
| 0x0006 event {event_id} | the remaining event machine; its answer is returned |
| 0x0007 callback {fn, data, flags} | flags other than block end 0x1 / block repeat 0x2 stop; sets the voice's callback, its data and flags (a later setup clears them: the remaining reset, 4f) |
| 0x10000000 / 0x40010000 sampler setup | the remaining sampler setup |
| 0x10000001 / 0x40010001 add waveform blocks | the remaining block queueing; its answer is returned |
| 0x10000004 / 0x40010004 exit loop | the first queued block whose repeat count is not 0 gets 0: it ends after its current pass (rank 6) |
| 0x10000005 / 0x40010005 pitch {ratio} | NaN stops; held to 0..4 (rank 6) |
| 0x10000009 sampler peak meter, 0x20000005 submixer peak meter {detect_type} | above 2 `0x804A8093` (4b: 0 off, 1 peak, 2 RMS); kept, declared |
| 0x1000000a sampler filter {index, ...} | on a custom sampler `0x804A835A` (rank 6); index not below the rack's filters or 32 stops; type 0 clears the index's mark, other types set it; declared |
| 0x20000000 submixer setup {num_io_channels, flags} | flags stop; the remaining mixer setup (channels) |
| 0x20000004 submixer user effect {handler, 3 words} | a non-null handler stops (the title's effect is not called yet); null accepted |
| 0x20010000 reverb setup {in, out, flags} | flags stop; in or out not 1, 2, 6 or 8 stops; mixer setup with out channels and in inputs, then the remaining reverb reset |
| 0x20010001 reverb I3DL2 {88-byte block} | a NaN in any float field stops; a reflection pattern 1..15 declared; the remaining reverb set (clamps). The trace prints the first values |
| 0x30000000 / 0x40030000 mastering setup {num_io_channels, flags} | flags stop; mixer setup (it resets both gains to 1, 4b) |
| 0x30000004 / 0x40030004 mastering gain {fbw, lfe} | each held to -32..32, NaN kept, answer 0, applied from the next render (4b) |
| 0x30000005 / 0x40030005 mastering output {output_id} | kept: the render buffer the voice adds into |
| 0x40020000 custom submixer setup {in, out, flags} | flags or in != out stop; mixer setup with out channels |
| 0x4000 << 16 module parameter, id = 0x40000000, module id in bits 8-15, slot in bits 0-4 | bits 5-7 set stop; a slot not below the rack's module count `0x804A835A` (4c); a slot holding another module: on a custom submixer `0x804A835A` (4c), else stop; the filter module (0x13): size below 48 stops, the slot marked, declared; any other module stops |

The custom sampler's own ids map to the sampler's, the custom mastering's to the mastering's (the
table's pairs). Title B sends 0x40001300 to its one-module custom sampler and the run goes on
(rank 2; see section 7 item 6).

### 3.4 `sceNgs2VoiceRunCommands` (`AbYvTOZ8Pts`)

`int sceNgs2VoiceRunCommands(uintptr_t voice, const struct ngs2_command *cmds, size_t n)`;
command, 16 bytes (kept structure): id u32 (low 24 bits the command, top 8 bits an index), flags
u8, type u8, count u16, value 8 bytes (u32 / i32 / float / pointer to floats).
- Invalid voice `0x804A8203` (4a). Null `cmds` with `n` above 0 stops.
- A batch made only of port-volume commands, one of which names a port the voice does not have:
  `0x804A8357` and none applied (4b, on an 8-port rack; on other port counts: section 7 item 5).
  A batch mixing port volumes past the ports with other commands stops.
- Otherwise in order; the first non-zero answer is returned and the rest skipped:
  - 2 event: the value's u32 to the remaining event machine.
  - 5 matrix levels: index = matrix id, type must be 0x11 (else stop), count levels at the
    pointer. Each level held to -4..4, NaN kept (4e; assumed on PS5). A matrix id not below the
    rack's matrices stops; more than 64 levels stops; count 0 on a voice with no setup clears that
    matrix (back to the default map), count 0 otherwise stops; a null level pointer: section 7
    item 7.
  - 6 port volume: index = port; the value's low 32 bits as a float; type, count and flags not
    read (4b). Held to 0..32, NaN and -0 kept (4b). A port past the rack's ports stops.
  - 7 port matrix: index = port, type must be 3 (else stop); matrix id -1 = the default map, else
    below the rack's matrices; anything else stops.
  - any other command stops.
  - The rest of a batch after an early non-zero answer is still checked for a volume past the ports, a stop (visible: the code before the rewrite returned the earlier code).
- A matrix holds up to 64 levels laid out [destination x source channels + source]; levels past
  the count given are 0 (the remaining port mix reads them so).

### 3.5 `sceNgs2VoiceGetState` (`-TOuuAQ-buE`)

`int sceNgs2VoiceGetState(uintptr_t voice, void *state, size_t size)`
- Order (4a): invalid voice `0x804A8203`; size below 8 `0x804A8011`; null state `0x804A8010`.
- Then the size must be exactly the rack's state (rank 6, else `0x804A8011`): sampler 56;
  submixer 20; custom sampler 48; reverb and custom mastering 8. Mastering and custom submixer: no
  source; 8 accepted, any other size stops.
- Common head: state_flags u32 +0 (the published flags), error_code i32 +4 (always 0); all else 0
  unless listed. **Sampler** (56): envelope_height f32 +8, peak_height f32 +12 (offset 4b's 13.42
  check), reserved +16, num_decoded_samples u64 +24, decoded_data_size u64 +32, user_data +40,
  waveform_data pointer +48. An empty voice: only the flags. Otherwise envelope 1.0, peak 0 (the
  meter is declared), the counters and pointers of section 3.6. **Submixer** (20): envelope +8,
  peak +12, compressor +16: all 0. **Custom sampler** (48): num_decoded_samples u64 +16 when not
  empty.

### 3.6 The sampler's playback (seen through SystemRender, GetState and the callbacks)

The remaining resampler asks, each time its position passes a whole frame, for the voice's next
frame (all its channels as floats) and gets "none" when nothing can be read now.
- **Blocks** (`struct ngs2_waveform_block`, 40 bytes, kept): data offset, data size, repeat count,
  skip frames, frames, user data. The queue holds them in order; the head block plays
  `num_skip_samples + num_samples` frames. A block with `num_samples` 0 (an appended stream piece)
  plays by its bytes. A block without data (a silence block) yields zero frames.
- **Counters** (GetState): `num_decoded_samples` counts every frame read except a counted block's
  skipped frames (rank 6); `decoded_data_size` counts the bytes the frames read have consumed
  (PCM: one frame's bytes per frame; VAG: whole 16-byte-per-channel frames passed) and, when a
  block leaves, the rest of its data; `waveform_data` points at the next unread byte (null for a
  silence block); `user_data` is the head block's from the moment it starts.
- **VAG**: 16-byte frames of 28 samples per channel, frame-major (the remaining decoder). The
  decoder's two-sample history goes on into a block whose data starts exactly where the previous
  block's played data ended; any other block starts from a zero history.
- **A block's end.** A counted block ends when its frames are read. A block with less than one
  frame of data left ends, except the stream case: the only block of a voice whose last block
  list carried CONTINUE waits for more data (the reader gives "none"; the published flags then
  carry EMPTY, 3.7). At its end a block whose repeat count is above 1 plays again from its start
  (the count goes down by one; 0xFFFFFFFF repeats for ever) with a block-repeat callback (flag
  0x2); otherwise it leaves the queue with a block-end callback (flag 0x1) (rank 5, Kyty agrees on
  the callbacks). The remaining callback queue takes each; the block's data pointer and data size
  go in the callback (section 3.7).
- **Replay.** PLAY on an empty or stopped sampler (the remaining event machine asks for it)
  queues again the blocks given since the last setup (the last max_waveform_blocks of them, the
  remaining queueing keeps that list), each with its repeat count as given, from its start; the
  counters, waveform data and user data go to 0, the resampler's position and history, the VAG
  history and its caches are reset (rank 6; 4b compared replay).
- When the queue is empty and the last list did not carry CONTINUE, the remaining resampler ends
  the voice (empty).

### 3.7 `sceNgs2SystemRender` (`i0VnXM-C9fc`)

`int sceNgs2SystemRender(uintptr_t system, const struct ngs2_render_buffer *bufs, uint32_t n)`;
buffer, 24 bytes: buffer pointer, buffer_size u64, waveform_type u32, num_channels u32.
- Checks before anything renders (4a, in this order): invalid system `0x804A8201`; `n` above 31
  `0x804A830B`; then for each buffer, a type other than 0x12 (I16L), 0x13 (I16B), 0x18 (F32L),
  0x19 (F32B) `0x804A8050`, a null buffer pointer `0x804A8251`. `n` 0 or a null array: the module
  accepts it, what it renders is unknown (4b): stop. A buffer of 0 or more than 8 channels, or
  smaller than one grain of its channels and type: stop. Larger buffers: only one grain is
  written, the rest untouched (a title passes 303104 bytes for 2048, 4f).
- One render = one grain (the system's `num_grain_samples` frames) of every voice of every rack of
  the system, unpatched samplers included (they consume their blocks). A voice renders once per
  render, after every voice that feeds it: a mixer, reverb or mastering voice's input is the sum,
  through the remaining port mix, of each voice of the same system with a port patched to it, a
  non-zero port volume and a setup. A cycle of patches stops (rank 6). A voice renders only with a
  setup and when playing or stopped; a sampler through the remaining resampler; a playing reverb
  voice outputs every grain, with sources or not (its tail goes on). The scratch for the voices'
  grains is the remaining arena (planar, a voice's channel c at c x grain).
- **Mastering into the buffers.** Each mastering voice (0x3000 or 0x4003) with sound this grain adds
  its channels into buffer `output_id` with the remap of section 3.8 times a gain: the LFE level
  on the LFE channel (channel 3 of 6 or 8), the full-band level on the others (rank 6; the
  measured placement: section 7 item 3). An `output_id` not below `n` stops. Buffers are
  interleaved (frame t, channel d at t x channels + d); a buffer no voice adds into receives one
  grain of silence.
- **Output conversion**: F32L as is; F32B byte-swapped (Ariel's reading of the type); I16L:
  `x * 32767`, NaN written as 0, held to -32767..32767, truncated toward zero (4b, rendered
  samples compared); I16B the same, byte-swapped.
- **States** at the end of every render (4b and Kyty, rank 5 unless noted): a stopped voice becomes
  empty; each voice's published flags become its state's value; a sampler paused for a second render
  reports PAUSED|PLAYING|INUSE 0x7 (rank 6; the PS4 library keeps 0x5, 4e); a playing sampler whose
  reader ran dry this grain while its last list carried CONTINUE adds EMPTY 0x20 (a title reads
  `flags & 0x22`, 4f). Then the render counts of the system and racks go up by one.
- **Callbacks** after all of that, outside the lock, in the order the blocks ended or repeated: for
  each, if the voice has a callback and its flags include the event's flag, the callback is called
  with the 56-byte info (kept structure): callback_data = the voice's, voice_handle, flag (0x1 or
  0x2), user_data and block_data and block_size (u32 of data size) of the block, the rest 0.
- Ariel's diagnostics stay: `ARIEL_AUDIO_TRACE` (`audio_trace.h`, per buffer and window: the mix's
  peak), a first-render line, a line every 1024 renders. Wording: implementer's choice.

### 3.8 The default channel map and the mastering remap (Ariel's, from public standards)

Used when a port has no matrix (source channels s into destination channels d) and by the
mastering remap. g = 1/sqrt(2) = 0.70710678 (-3 dB). Counts other than 1, 2, 6, 8 on either side
stop (the PS5 module renders 3, 4, 5 and 7 too, 4b; no title seen).
- **Into the same count:** identity (each channel to itself, 1.0).
- **Into mono** (ITU-R BS.775-3, Table 2, 2/0 and 3/2 to 1/0): L g, R g, C 1.0, Ls 0.5, Rs 0.5,
  LFE 0. 7.1's four surround channels: section 7 item 1.
- **Into stereo** (BS.775-3 Table 2, 3/2 to 2/0: L' = L + g C + g Ls; R' = R + g C + g Rs; ATSC
  A/52 section 7.8 defaults agree: centre and surround mix levels -3 dB): mono C to both at g; L
  to L, R to R at 1.0; C g to both; Ls g to L, Rs g to R; LFE 0 (A/52: the LFE is not in a
  two-channel downmix). 7.1: Ls and Lb g to L, Rs and Rb g to R (the BS.775 surround coefficient
  applied to each surround pair: Ariel's own choice).
- **Into 5.1 and 7.1 from fewer channels:** mono into C; stereo into L R; 5.1 into 7.1 position by
  position (Ls Rs to the 7.1 Ls Rs, the console order names both pairs at 4-5 "surround"); LFE to
  LFE. No upmix into channels the source lacks (BS.775 defines none).
- **7.1 into 5.1:** L R C LFE as they are; Ls and Lb into Ls, Rs and Rb into Rs: level section 7
  item 1.
- **Mastering remap** (mastering voice of c channels into a buffer of o): c = o identity; otherwise
  the default map above. A mono mastering voice: section 7 item 4.

### 3.9 Geom (`sceNgs2GeomCalcListener` `1WsleK-MTkE`, `sceNgs2GeomApply` `eF8yRCC6W64`)

Structures (kept in the file; KytyPS5 and shadPS4 agree field for field, rank 5): vector 12 bytes
{x, y, z}; listener param 60 (position +0, orient_front +12, orient_up +24, velocity +36,
sound_speed +48, reserved[2]); listener work 96 (matrix float[4][4] +0, row-major, row r column
c at r x 4 + c; velocity +64; sound_speed +76; coordinate u32 +80; reserved[3]); source param 108;
attribute 308 (pitch_ratio +0, level[64] +4, a3d_position +260, a3d_volume +272, reserved).

`int sceNgs2GeomCalcListener(const struct geom_listener_param *p, struct geom_listener_work *w, uint32_t flags)`
- Null `p` `0x804A8461`; null `w` `0x804A8010`; flags above 1 `0x804A8463` (rank 6, this order).
- Non-finite or zero vectors, or a sound speed not finite and positive: stop (no console code;
  KytyPS5 takes 343 for a bad speed, rank 6).
- The work is a world-to-listener transform (a third emulator, PS5PCEM, as AnyPS5 reports; rank
  6): rows 0, 1, 2 the listener's unit right, up and front axes, column 3 of each row minus the dot
  product of that axis with the position, row 3 = (0, 0, 0, 1). Front = orient_front normalised;
  up = orient_up made perpendicular to front and normalised; with flags 0 right = up x front, so
  the reset listener (front +Z, up +Y, at the origin) gives the identity (`test_ngs2`); flags 1
  negates the right row (the other handedness). Up parallel to front must still succeed (title
  B passes front = up = (0, 0, 1), 4f): any vector not parallel to front stands
  in for up (implementer's choice). Velocity and sound speed copied unchanged, coordinate = flags,
  reserved 0.

`int sceNgs2GeomApply(const struct geom_listener_work *l, const struct geom_source_param *s, struct geom_attribute *out, uint32_t flags)`
- Null `out` `0x804A8010` (rank 6); null `l` or `s` stops. Title B calls it with flags 0xc (rank 2).
- No source gives the console's attributes (KytyPS5's pass-through, the only one, is not
  measured). What Ariel writes: Ariel's own choice, section 7 item 2. Log once that distance, cone,
  panning and Doppler are not modelled.

### 3.10 libSceAudioOut: `sceAudioOutGetPortState` (`GrQ9s4IrNaQ`) and the 8-channel fold

`int sceAudioOutGetPortState(int handle, struct ao_port_state *st)`; 24 bytes (kept): output u16
+0, channel u8 +2, reserved u8 +3, volume i16 +4, reroute_counter u16 +6, flag u64 +8, active
state u64 +16.
- An invalid handle `0x80260003` before a null `st` `0x80260004` (shadPS4 and Kyty agree, rank 5).
- The output by port type (shadPS4 and AnyPS5 agree, rank 5; shadPS4 names the bits): main 0,
  BGM 1, 3D 126 -> 0x01 (primary), channel = the port's channels, at most 2; voice 2, personal 3
  -> 0x40 (headphone), channel 1; pad speaker 4 -> 0x04 (tertiary), channel 1; aux 127 -> 0x80
  (external), channel 0. Vibration 10: no two sources agree (section 7 item 8). Volume: section 7
  item 8. Reroute counter, flag and active state 0. The rest of the record is written (zeros).
- **Formats** (the remaining Open): the low byte of `param` 0 S16 mono, 1 S16 stereo, 2 S16 8-ch,
  3 float mono, 4 float stereo, 5 float 8-ch, 6 S16 8-ch "std", 7 float 8-ch "std". A std port's
  channels are in WAVE order, the back pair before the side pair: console channel c is read from
  position {0, 1, 2, 3, 6, 7, 4, 5}[c] (AnyPS5 and shadPS4 agree, rank 5; Microsoft's
  WAVEFORMATEXTENSIBLE order lists BACK_LEFT/RIGHT before SIDE_LEFT/RIGHT). `sceAudioOutSetVolume`
  (stays) reads a std port's volumes through the same order, so keep that order available to it.
- **The fold** of an 8-channel port into the SDK's stereo block: the stereo row of section 3.8 for
  7.1 (L + g C + g Ls + g Lb; R + g C + g Rs + g Rb; LFE dropped). Mono and stereo ports: section
  3.11's rule.

### 3.11 libSceAudioOut2: the stereo fold of a port

`sceAudioOut2PortCreate` (stays) accepts a data format whose channel count (bits 8-11) has a fold:
1, 2, 8 or 12; any other count answers `0x8026800E` (the remaining code). The grain mix (stays)
adds each channel times its gain times its fold levels into left and right. The levels:
- 1 channel: 1.0 into both sides (Ariel's own choice: a mono port plays as it is on both
  speakers, as libSceAudioOut's mono port does).
- 2 channels: L to left, R to right, 1.0.
- 8 channels: as section 3.10's fold.
- 12 channels, order L R C LFE Ls Rs Lb Rb Ltf Rtf Ltb Rtb (rank 6, KytyPS5's order): the first
  eight as 8 channels; the four height channels: section 7 item 9.

## 4. Constants and tables

| Value (section) | Source, rank |
|---|---|
| g = 0.70710678, 0.5, LFE 0 (3.8, 3.10, 3.11) | ITU-R BS.775-3 Table 2; ATSC A/52 section 7.8 |
| channel orders (2, 3.10, 3.11) | rank 5 (12 channels rank 6) |
| grain 64..2048 by 64, ten rates, 1..37 channels, their order (3.1) | 4a (rates: shadPS4 too) |
| blocks 1..32, peak blocks 1..256, peak mode 0..2, port volume 0..32, mastering gain -32..32, I16 conversion | 4b |
| matrix level -4..4 (3.4) | 4e (PS4) |
| 31 buffers, types 0x12/0x13/0x18/0x19 (3.7) | 4a |
| custom: 37 channels `0x804A8052`, slot checks `0x804A835A` (3.2, 3.3) | 4c |
| port-out codes 0x01 / 0x04 / 0x40 / 0x80 (3.10) | rank 5 |

### Needs a source or Ariel's own choice (recommendation in brackets)

- Pitch held to 0..4 (rank 6). [Keep: a bound is needed; record as Ariel's.]
- Max voice channels default 8, mastering rack default voices 1 (rank 6). [Keep 8; item 10.]
- Rank 6, keep: the custom part's `0x804A830B` / `0x804A8306` (tests pin them); exit loop; GetState's
  sizes per rack and the custom sampler's +16 counter; the paused sampler's 0x7. `0x804A8357` on
  other port counts: item 5.
- Not in this step (the code stays): the reverb clamps and defaults (the PS4 module read by a third
  party, 4e); the Geom reset defaults (KytyPS5 and a third emulator agree, rank 5).
- libSceAudioOut: pad speaker default mix level 11626 (-9 dB) and 40 ms pacing of a port without a
  device: AnyPS5's own (not cut). [Item 11.]
- libSceAudioOut2: ContextResetParam's 16 ports, depth 1, grain 256; QueryMemory 0x10000; 16 sets
  kept per port with the oldest dropped; the queue level counting advanced grains: AnyPS5's own
  or Ariel's (not cut). [Item 12.]

## 5. Internal contract

- **Exported symbols** (`nid_table.c`, prototypes `void f(void)` there): the 15 `sceNgs2*` rows of
  library libSceNgs2 (the 7 cut ones with the signatures above; the others stay);
  `sceAudioOutGetPortState`. No `ariel_*` symbol of these files is used elsewhere; `test_ngs2`
  links `ngs2.c` alone, `test_audio_out` and `test_audio_out2` link their file with
  `system_audio.c` and the SDK (`system/Makefile`).
- **Called by the remaining code, by the old name** (the compiler lists them after the cut): the
  default-map level (source count, source channel, destination count, destination channel) ->
  float, used by the port mix and the reverberator; the sampler's next-frame reader (voice, float
  frame[]) -> bool, used by the resampler; the replay (voice), used by the event machine; the
  system option rule (option, out option, caller) -> code, used by the two system calls; the rack
  shape rule (rack id, option, out shape, caller) -> code, used by the two rack calls; the fold
  table of `audio_out2.c` (indexed by a port's fold number, read by PortCreate and the grain mix);
  the 8-channel tables of `audio_out.c` (read by the 8-channel conversion and SetVolume).
  Keep those signatures or change the calls.
- **Helpers that stay and may be used:** the handle lookups, lock/unlock, the stop helper with the
  caller's address, the declared-id log, the rack-name and module-name strings, the option-size and
  flags-logger helpers, the block-callback queue, the PCM and VAG frame decoders, the resampler,
  the port mix, the reverb trace / setup / process, the mixer setup, the arena, the voice records'
  fields (queue, saved list, cursor, position, history, render marks). `ariel_stop`,
  `ARIEL_CALL` / `ARIEL_CALL_HOT`, `ariel_process_start_us`, `g_ariel.exe_base` (`process.h`).

## 6. Tests

- `system/test_ngs2.c` (board-free, clean as code): every check stands. Those that pin a choice of
  this spec: "volume to port 5 of 1: 0x804A8357" (item 5); the mono-into-stereo level 0.7071 and
  the peak checks (BS.775, as in 3.8); the reset listener's identity view and flags 2
  `0x804A8463` (3.9). Worth adding, each with a real mutant seen failing (README "Lessons"): a
  5.1 source into stereo with a C-only and an Ls-only impulse (g each, LFE absent); I16 output of
  NaN 0 and of 1.5 = 32767; a GeomCalcListener with front = up succeeding; GetState's order (size
  4 with a null state answers `0x804A8011`).
- `system/test_audio_out.c`: stands, except the GetPortState expectations (the main port's volume
  127, the pad's output) which follow item 8; the 8-channel fold check (L + 0.7071 x (C + Ls +
  Lb), LFE dropped, and its LFE control) stands.
- `system/test_audio_out2.c`: stands (the 0x880 fold and its LFE control, the PortGetState
  checks), except the removed lines 992-1025: write new checks of `sceAudioOut2Set3DLatency` and
  the mastering stage from these facts (`research/libSceAudioOut2-spec.md` "The lot of 2026-11-22"
  gives their sources), in your own grouping and order, each rule with an accept and a refuse
  case: Set3DLatency `0x80268001` for an output above 2, for a selector other than 0 and 0xFF, and
  for selector 0xFF with output 0; else 0, repeatable. MasteringInit: before Initialize
  `0x80268006`; already initialised 0 whatever the flags; otherwise any flag `0x80268201` and
  nothing initialised. MasteringTerm: before Initialize `0x80268006`; not initialised `0x80268203`;
  else 0, and one Term ends any number of Inits. MasteringSetParam, the first that fails: before
  Initialize `0x80268006`; before MasteringInit `0x80268203` (whatever the pointer); null param
  `0x80268201` (before the flags); flags above 1 `0x80268205`; else 0. The helpers and codes the
  file defines (`E_PARAM`, `E_M_*`, `mparam`) remain.

## 7. To decide (recommendation first; the main session decides)

1. **7.1 cells BS.775 leaves open.** Into mono: (a) 0.5 for each of Ls Rs Lb Rb (BS.775's surround
   coefficient applied to both pairs), recommended; (b) g each, which AnyPS5's note reports as the
   PS5 module's rows run on a PC (4b), but it does not say which cells were checked and its PS4
   rows differ. Into 5.1: (a) Lb into Ls at 1.0 (a back channel keeps its level when only one
   pair sounds), recommended; (b) g each for both pairs.
2. **GeomApply's answer.** (a) Ariel's pass-through, recommended: pitch 1, a3d_position = source
   position, a3d_volume = fbw_level held to min_level..max_level, level matrix the identity over
   num_speakers held to 1..8 channels (laid out as 3.4's matrix, 8-wide rows) at that volume,
   everything else 0; (b) stop until a distance / pan model is proposed (title B calls it, so the
   run would stop). The old answer was a third party's placeholder, not a console fact.
3. **Mastering gains.** 4b reports that on the console a gain belongs to a channel of the buffer
   (the remap is done first): channel 3 has the LFE level if neither channel count is below 4. The
   first gain is not ramped, each later one is, over the following grain. (a) Follow it (closest to
   the PS5), recommended; (b) keep the per-voice-channel placement of 3.7, no ramp.
4. **Mono mastering voice** into a wider buffer: (a) the default map (C into C, or g into L and R),
   one rule for every remap, recommended; (b) channel 0 only (rank 6).
5. **`0x804A8357` beyond 8-port racks**: (a) any rack, port count from the rack, recommended
   (`test_ngs2` uses a 1-port rack); (b) only 8-port racks, else stop.
6. **Custom sampler module slots.** 4c reads the custom sampler's parameter slot as module index + 1
   (slot 0 refused); title B sends slot 0 to its one-module rack and plays on (rank 2). Keep slot =
   module index (recommended) until a board run shows the title's answer.
7. **Matrix levels with a null pointer**: 4b reports the PS5 module answers `0x804A8030` and keeps
   the matrix. (a) Answer it (a source gives the code), recommended; (b) stop.
8. **AudioOut port state.** Volume: (a) -1 for every port but the pad speaker, 127 for it (shadPS4;
   a payload process on 13.60 read -1 for its main ports, 4d), recommended; (b) 127 for all
   (AnyPS5, Kyty). Vibration 10: (a) output 0x04 channel 1 as the pad speaker, recommended
   (it plays on the pad); (b) 0 / 0. `sceAudioOut2PortGetState` (not in the audit, stays) answers
   output 1 and volume 127 the same way: a follow-up for the main session.
9. **12-channel heights** (Ltf Rtf Ltb Rtb) into stereo: (a) each at g into its own side, the
   surround rule, recommended; (b) top back at 0.5 (-6 dB). No standard gives a 7.1.4 downmix.
10. **Mastering rack default voices**: (a) 1, recommended (a second voice is silent unless a title
    sets it up, and a title that wants it passes an option); (b) 2 (shadPS4, PS4).
11. **libSceAudioOut constants** (not cut): pad speaker default level (a) 32768, unity, recommended
    (no pad output exists, nothing hears it; no source for -9 dB); (b) keep 11626. Pacing ahead of
    a deviceless port: keep 40 ms recorded as Ariel's own choice.
12. **libSceAudioOut2 constants** (not cut): keep each as Ariel's own choice with that wording in
    the code (grain 256 = the low-latency path's unit, a reading of the 13.60 module, 4; 16 ports and depth 1 the
    smallest that run titles A, D, F; 0x10000 any size, Ariel keeps nothing in the buffer; 16 sets
    per port; the queue level counting advanced grains, title D's need, rank 2), recommended.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation is taken as written. The implementer checks every fold and downmix coefficient against the published ITU-R BS.775-3 and ATSC A/52 texts before using it (they were written from memory) and cites the clause; where they leave a choice: 7.1 to mono 0.5, back to surround 1.0, height channels -3 dB. sceNgs2GeomApply becomes Ariel's own pass-through; sceAudioOutGetPortState checks the handle before the null pointer, volume -1 except the pad speaker; the pad-speaker default becomes 32768; sceAudioOut2PortGetState follows the same rule as sceAudioOutGetPortState.
