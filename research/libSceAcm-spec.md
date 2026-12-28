# libSceAcm specification (lot of 2026-11-22, title D; Acm 2 of 2026-11-25, title E)

Scope: the six libSceAcm functions titles D and E import, as Ariel supplies them
(`system/libs/acm.c`): `sceAcmContextCreate` (`ZIXln2K3XMk`), `sceAcmContextDestroy`
(`jBgBjAj02R8`, title E), `sceAcm_Panner` (`LA4RCNKnFjg`), `sceAcm_ConvReverb_SharedInput`
(`u70oWo92SYQ`, title E), `sceAcmBatchStartBuffers` (`8fe55ktlNVo`), `sceAcmBatchWait`
(`RLN3gRlXJLE`); the names hash to the NIDs (`tools/ps5scan` `nid()`, `system/libs/nid_names.tsv`).
The library has more (a single-buffer start, FFT / IFFT as exports, the `_2` reverb variants,
priority and notification jobs, 3D audio chains): none is supplied, a title importing one traps
by name.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `5e58891`
`core/libs/prx/libSceAcm/Export.cpp`, its types `core/libs/SceTypes.hpp:428-433, 477-481`, its test
`core/libs/tests/GuestAcm.cpp` and its note `docs/dev/debt/libSceAcm.md`. The note says what each
part is: the builders' checks and job words were read from `libSceAcm.sprx` of firmware 13.40 (the
code was read, and executed on x86-64; no console was measured); context, start and wait do not
reach a device: where the console's library makes ioctl requests, AnyPS5 hands out ids of its own
(line 30); and **a batch does nothing and reports no problem** (line 9). `6c1efc7` has the same code
for these four functions (the two differ in the reverb, priority and notification builders and one
unnamed export). Kyty `4733b7e` and prosper `3ea5cb9` have nothing of the library. Rank 6 (one
source). **Title D's own code** (rank: the title's code) for its argument lists, its record layouts
and what it expects back. Nothing here was measured on a PS5.

**The model.** The library fronts a device of the console's audio processor. A context is the
device's. The title reserves a buffer, has the library's builders write job words into it (each
builder call appends one job), starts the batch and waits for it; the processor reads the samples
the job points at and writes its results into the title's memory. So the source gives the
interface exactly and nothing of the arithmetic: **what a job computes is in no source read**.

**Ariel.** The interface is the source's: the same checks in the same order, the same error
codes, the same words and descriptor. Since 2026-12-28 title D's panner jobs are computed ("What
the panner computes"); every other job stops the run by name at `sceAcmBatchStartBuffers` with its
parameters. `system/libs/acm.c` and `system/test_acm.c`
are Ariel's own (rewritten clean-room on 2026-11-25, title D's panner part included): written
from the facts recorded in this file, with the test's own fixtures and an encoder of its own;
no code, table or test value of any other implementation is in them. Where this file does not
fix a value, an order or what a refusal leaves behind, the path is a named stop ("Gaps").

## Title D's use

Its sound engine is Wwise 2023.1.19 (a path string in the executable); the code is Wwise's
hardware mixing, named by its own profiler strings `ExecuteAcmPannerOperation` (`+0x9186beb`) and
`AcmMixWait` (`+0x928a9d2`).

Checked again on 2026-11-25 after the clean-room rewrite, against the flattened image of title D's
executable (the addresses below are image-relative): the four calls walk through the new
`acm.c` with no stop before `sceAcmBatchStartBuffers`'s panner-job stop, and the same answers
(inputs list NULL, a 0x400-byte buffer, count 0 with one list entry, wait with `0xffffffff`).

- **Context** (`eboot.bin+0xc182d0`, called once from the platform start at `+0xc1b11b`, right
  after `sceAudioOut2Initialize` and the libSceAjm start): `sceAcmContextCreate(&g)` when the
  global `g` (`+0xa4eb950`, a u32) is 0. It is a tail call: **the result is not read**. `g` is
  read in two more places only, the start and the wait below; nothing tests it.
- **When the path is taken** (`+0xc19a66..0xc19a93`, the mix of one bus): the sum of six
  operation counts times the output's channel count is compared with a u32 of the engine's
  platform settings (`+0xa4eaec8` + `0xf8`). Below it the mix is done **in software** on the
  CPU (`+0xc19a99..`, six calls into `+0xbf75f0..0xbfac90`); at or above it the same mix goes to
  the audio processor (`+0xc19c84..`, ending in the call at `+0xc1a1cb`). The engine's default
  settings function writes `0x514` (1300) there (`+0xc1b08b`); what the title sets was not
  found statically. The choice does not depend on the context or on any libSceAcm result.
- **The panner jobs** (`+0xc182f0`, one function, to `+0xc19529`). Arguments: the frame count `F`
  (256, 512, 1024 or 2048: the code switches on `F / 256 - 1` and builds nothing for other
  values), the input buffers (each a pointer to float samples, channel after channel, and a
  channel count at `+8`), the output buffer (the same record), and per input buffer a pair of
  floats and two gain matrices (rows of `round_up(channels out, 8)` floats, one row per input
  channel).
  - Every input channel is one **source**. For each of the `F / 256` blocks it calls
    `sceAcm_Panner(&info, sources, list of source pointers, 0, 0, channels out, list of parameter
    records, list of matrices, NULL, list of output pointers)` (`+0xc19410..0xc19432`): source
    mode 0, output mode 0, no input channels. Source and output pointers advance 256 floats
    (1024 bytes) per block: **a job is 256 samples per source and per output channel, 32-bit
    floats**. The result of the builder is not read.
  - `info` is `{ buffer, 0, 0x400 }` over a 0x400-byte allocation on 128 bytes (`+0xc193c3`);
    every list and record is allocated on 128 bytes.
  - The **matrix** of a source (the list is the same for every block) is the row
    `pair[0] * matrix A row`: the gains the mix starts from (`+0xc189a0`, `+0xc18b10`).
  - The **parameter record** of a source in block `b` is a u32 `0` followed by the row
    `start + (b + 1) / (F / 256) * (pair[1] * matrix B row - start)`: with one block the end
    gains, with two the midpoint then the end (0.5, `+0xc18c54`), with four the quarters (0.25,
    0.5, 0.75, `+0x90d6b3c`, `+0x90d6ca0`, `+0x90d758c`), with eight a helper (`+0xc195d0`). Record
    and row sizes are rounded up to 128 bytes.
- **Start** (`+0xc19456..0xc1947c`): `sceAcmBatchStartBuffers(g, 0, &p, NULL, &batch)` where `p`
  is one pointer to `info`. **The second argument is 0** (`xor esi,esi`), with a list of one
  buffer; AnyPS5 names it the count of buffers and never reads it. The result is not read; the
  batch number goes into a small object whose method is the wait.
- **Wait** (`+0xc1a290`): `sceAcmBatchWait(g, batch, 0xffffffff)`, result not read. After it the
  output buffer is the bus's mixed sound: **the title reads the PCM the jobs wrote**, over what the
  bus already held, if anything ("What the panner computes").
- **If `sceAcmContextCreate` answered an error**: nothing in the title notices. `g` stays 0 (if
  the library writes nothing on an error), every start and wait above the threshold answers
  `0x81940002` unread, the wait is given a batch number read from an unwritten stack slot, and
  the output buffer of every such mix is left as it was: those buses lose their sound or play
  stale memory. Mixes below the threshold are untouched.
- A 0x400-byte buffer has room for six panner jobs (below); with 2048 frames the title's seventh
  and eighth builder calls would answer `0x81940009`, unread.

## Title E's use

Title E imports five of the six through FMOD (`libfmod.prx`: ContextCreate, ContextDestroy,
ConvReverb_SharedInput, BatchStartBuffers, BatchWait; no panner). Read statically (`libfmod.prx`
offsets; conclusions only):

- **Who.** All five sit in FMOD's built-in DSP "FMOD Convolution Reverb" (its plugin description
  at `+0x18c010`, the name string in it). The description's `sys_register` and `sys_deregister`
  slots (`+0x18c0d0`, `+0x18c0d8`, at the places FMOD's public `FMOD_DSP_DESCRIPTION` puts them;
  the `numparameters` slot between, at `+0x18c070`, is read as an int, which fits that layout)
  lead to a refcounted start (`+0xffbe0`) and stop (`+0xffc40`) of FMOD's audio processor use.
- **The start** (`+0xffbe0`): a second caller only counts up. The first, when the global switch
  `+0x18bea0` is set, loads system module `0x10b` (`sceSysmoduleLoadModule`) and calls
  `sceAcmContextCreate(&g)` into one global (`+0x1c8650`); an error from either returns FMOD's
  own error `0x1c`. The switch's initial value in the file is 1 (on); one exported FMOD function
  (`+0xffc90`, export NID `ECwsvrvJbJw`, name not resolved) sets it and a second flag from its
  two arguments. With the switch off the start counts up and creates nothing.
- **The stop** (`+0xffc40`): counts down; at 0, when `g` is not 0, `sceAcmContextDestroy(g)`
  (`+0xffc5a`); on success `g = 0` and the module is unloaded; an error returns `0x1c`. So the
  context is destroyed once, when the last registration of the convolution reverb DSP goes away.
  When FMOD calls `sys_deregister` for a built-in DSP (system release, plausibly only at
  shutdown) was not read statically. The result is read: an error keeps `g`.
- **The reverb object** (made by the DSP's create callback, `+0xfe950`, a 0x108-byte object with a
  three-entry table at `+0x17ee18`: set-up `+0xfe9e0`, release `+0xff480`, process `+0xff720`).
  Set-up refuses unless the switch is on and the DSP's block is 256, 512 or 1024 samples, maps
  direct memory for its records and marks the object ready (`+0xfc` = 1, at `+0xfeea8`).
- **The calls** (process, `+0xff720`, only when ready and the switch is on): first
  `sceAcmBatchWait(g, previous batch, 0xffffffff)` (`+0xff795`), then the CPU part of the mix,
  then `sceAcm_ConvReverb_SharedInput(&info, 1, object + 0x60, 1, &filter, &gain, &output)`
  (`+0xffb75`): mode 1, one filter, one output, gain 0.2 (`0x3e4ccccd`), `info = { buffer
  (object + 0xd8), 0, size (object + 0xe0) }`; a null buffer returns `0x1c` without the call. On
  a 0 answer,
  `sceAcmBatchStartBuffers(g, 0, &list of one, NULL, object + 0xf8)` (`+0xffb9d`): title D's form,
  count 0. Any non-0 answer returns `0x1c`. Release (`+0xff480`) waits for the last batch
  (`+0xff4a0`) before freeing.
- **What a normal run reaches.** The context: whenever FMOD registers this DSP with the switch on
  (the default). The reverb builder and the start: only if the title creates a Convolution
  Reverb DSP and FMOD gives it a block size it takes. Title E ships no FMOD Studio banks (its
  sounds are `.fsb` files) and its executable has no audio-convolution string; whether it
  creates one is **not known** from the static read. If it does, the first process call builds
  the job and **the run stops at `sceAcmBatchStartBuffers`** by name (the model above).

## sceAcmContextCreate

- `int f(u32 *context)` (AnyPS5 `Export.cpp:275-292`, `SceTypes.hpp:428`). A null pointer:
  `0x81940006`; else a number that is not 0 and 0. AnyPS5's numbers are its own counter; the
  console's come from the device (its note, line 30).
- Ariel: numbers from 1, never reused; at most 8 contexts, a ninth stops the run (the console's
  limit is not known).

## sceAcmContextDestroy

- `int f(u32 context)` (AnyPS5 `Export.cpp:294-301`, test `GuestAcm.cpp:55-56`; 6c1efc7 the
  same): context 0: `0x81940002`; unknown: `0x81940002`; else the context is removed and 0.
- After it the start and the wait answer `0x81940002` for it, by their own context checks; a
  second destroy too.
- **Not known**: what the console does with batches of the context still running, and whether a
  destroy waits for them (AnyPS5 runs nothing). Ariel's destroy waits for them: its own
  choice, since the title may free the memory they mix into afterwards.
- Ariel: the checks above, then that wait; the context's slot is freed, so the eight-context table counts
  live contexts and a create after a destroy succeeds, with a new number (numbers are never
  reused, as AnyPS5's counter). Title E's FMOD destroys its one context at its stop (above).

## sceAcm_Panner

`int f(info *, u32 sources, const void *const *source, u32 source_mode, u32 output_mode, u32
channels, const void *const *parameters, const void *const *matrices, const void *const *inputs,
void *const *outputs)` (AnyPS5 `Export.cpp:387-428`, from firmware 13.40's code; the argument
order agrees with title D's call). `info` is `{ void *buffer; u64 offset; u64 size; }`
(`SceTypes.hpp:477-481`; title D's is 24 bytes on its stack).

Checks, in order:

1. `0x81940006` (bad pointer): no `info`; `sources` 0 or above 65535; `source_mode` above 2;
   `output_mode` above 1; `channels` 0 or above 36; a null source, parameter, matrix or output
   list; a null element in the first `sources` entries of the three source lists or the first
   `channels` entries of the outputs; a parameter record whose first u32 is above 1.
2. `0x8194000A` (alignment): any of the five lists, or any element looked at, not on 128 bytes.
   The inputs' elements, when the list is given, are looked at over the first `channels` entries,
   for alignment only: a null element is allowed (AnyPS5 5e58891 Export.cpp:397-401).
3. `0x81940009` (batch full), staged with what is already written:
   - `offset > size` or under 8 bytes left: nothing written (the room rule: `offset <= size &&
     size - offset >= n`, AnyPS5 5e58891 Export.cpp:131, :138);
   - then the job's first word is written; `size < 128` or under 152 bytes left: stops here;
   - then the descriptor and the second and third words are written; under 160 bytes left: stops
     here;
   - the offset and the size change only on success.

The job: four u64 at `buffer + offset`, and a 128-byte descriptor at `buffer + size - 128`; then
`offset += 32`, `size -= 128`.

| word | value |
|---|---|
| 0 | `channels << 24 \| min(sources, 255) << 16 \| 1 << (32 + source_mode) \| 1 << (35 + output_mode) \| 0x300` |
| 1 | `0x008000000000000D` |
| 2 | the descriptor's address |
| 3 | `10` |

| descriptor | value |
|---|---|
| `+0` u64 | `sources` |
| `+8` | `inputs` |
| `+16` | `outputs` |
| `+24` | `source` (the list of sample pointers) |
| `+32` u32, `+36` u32 | `source_mode`, `output_mode` |
| `+40` u64 | `channels` |
| `+48` | `parameters` |
| `+56` | `matrices` |
| `+64..127` | 0 |

Ariel: exactly this, with one named stop (gap P2).

## sceAcm_ConvReverb_SharedInput

`int f(info *, u32 mode, input *, u32 n, const filter *const *filters, const float *gains, const
output *const *outputs)` (AnyPS5 5e58891 `Export.cpp:303-381`, its job `49-92`, its FFT input
stage `94-170` called at `331`; records `SceTypes.hpp:435-475`). Its note
(`docs/dev/debt/libSceAcm.md:36-37`): the jobs are encoded as `libSceAcm.sprx` of firmware 13.40
does (read and run on x86-64, not on a console). The argument list agrees with FMOD's call.

Records: a ring buffer `{ void *samples; const void *block_metadata; }` (16 bytes); the input
`{ u32 block_size, block_count, channel_count, sample_format, current_block, available_blocks;
ring *const *history; const void *const *input_channels; u32 pending_blocks; }` (history at 24,
pending at 40); a filter `{ u32 block_size, block_count, channel_count, sample_format; const void
*block_metadata; ring *const *channels; }` (32); an output `{ u32 block_size, channel_count; void
*const *samples; void *const *workspace; float gain, previous_gain; void *const
*previous_samples; }` (the last at 32). The builder reads neither `pending_blocks` nor the
output's last three fields. Sample format 0 is 8 bytes a slot sample, any other 4
(`sampleFormat == 0 ? 8 : 4`, AnyPS5 5e58891 Export.cpp:313).

In order (`BP` = `0x81940006`, `AL` = `0x8194000A`, `FULL` = `0x81940009`):

1. No info, `mode != 1`, no input, no filter list: BP. Block size not 128 / 256 / 512 / 1024: BP.
   A null filter or a filter of 0 blocks among the first `n`: BP. No history or 0 blocks: BP.
   Nothing has changed yet.
2. AnyPS5 5e58891 adds two checks here (`:312-313`): a `current_block` above `block_count` while
   `available_blocks` is not 0, and `block_count * block_size * slot sample` above 32 bits. Its note
   (line 37) calls the console's answer for these unmeasured, and 6c1efc7 has neither check (it
   runs on). **Ariel: a named stop for each.**
3. The ring moves (the input record is written): `current_block` = (`block_count` when it or
   `available_blocks` is 0, else itself) − 1; `available_blocks` = min(+1, `block_count`), the
   `+1` in u32: `0xFFFFFFFF` wraps to 0 and the min keeps 0 (AnyPS5 5e58891 Export.cpp:315).
4. Channels 0 or above 256, no input list, a sample format above 1: BP. Per channel: a null ring
   entry, one with block metadata, one with no samples, a null input: BP. These come after the
   ring moved.
5. The FFT stage into a copy of `info`: `sceAcm_FFT` of `2 * block_size` points, one transform per
   channel, input format 0, output format 0 for sample format 0 and 1 for 1, flags 9. The
   transforms go in channel order for format 0 and reversed for format 1; transform `k` reads
   the channel's input and writes the channel's ring at `current_block * slot bytes` (slot bytes
   = `block_size * 8` or `* 4`). Words: `(7 + log2(points / 256)) << 8`; `0xD0A` (`0x80A` for
   2048 points); then per transform `6 | (points / 128) << 32`, the input, `0x00A`, `0xA0A`
   (`0x60A`), `0x80A | format << 8` (`0x40A | ...`), `8 | (points * (4 or 2) / 256) << 32`, the
   output. In this order (AnyPS5 5e58891 Export.cpp:138, :148-156, :160-162): room for the two head words
   (16 bytes, the room rule, so `offset > size` is FULL), and they are written; then per
   transform, in transform order: a null input BP, the input off 128 bytes AL, under 40 bytes
   left FULL, the five input words written; the output off 128 bytes AL, under 16 bytes left
   FULL, the two output words written. Written words stay: a misaligned transform `k > 0` leaves
   the head and the earlier transforms' words, and with under 16 bytes left a misaligned input
   answers FULL.
6. `n = 0` or no output list: BP (the FFT words are in the buffer, `info` not moved). Under 8
   bytes left for the header: FULL. The header's place is kept.
7. Per input channel, per filter: no channel list, no output, no workspace or sample list, a
   block size other than the input's (filter or output), 0 filter channels, an output whose
   channel count is not max(input's, filter's): BP; filter and input channel counts that differ
   with neither 1: BP; filter metadata off 4 bytes: AL; filter sample format above 1: BP. Then per
   filter channel used (the same channel when the counts match; all of the filter's for a mono
   input; channel 0 for a mono filter): a null ring entry, no samples, a null workspace or
   output channel: BP; metadata off 4 bytes or samples, workspace or output off 128: AL. Each
   becomes an entry (length min(available, filter blocks), the gain or 1.0 without a gain
   list). The order (AnyPS5 5e58891 Export.cpp:349-352, :362-363, :366-374, :52): per input channel, per
   filter, the filter's own checks, then each filter channel's checks, that entry appended; a
   job is written (with its own room check) as soon as eight entries are held, and the rest as
   one job at the end of the input channel. A refusal returns at once: the jobs written before it
   stay in the buffer, and `info` is not moved (only the copy was).
8. The header: bit 17 (mono input, wider filter), 18 (mono filter, wider input), 19 (equal
   counts), 20 / 21 (input format 1 / 0), 22 / 23 (filter format 1 / 0), 26 (a channel's
   metadata), 27 (a filter's metadata), `min(n - 1, 15) << 29`, bit `64 - clz32(channels)`, bit
   39 for a mono filter else `71 - clz32(filter channels - 1)`, `min(smallest block count, 7) <<
   45`, and `(0xB + log2(block / 128)) << 8`. Each filter's bits (17 / 18 / 19, 22 / 23, 27, the
   channel bit) are OR'd over all the filters (AnyPS5 5e58891 Export.cpp:354); the smallest block count
   starts at the input's `block_count` (:339) and takes the min over the filters (:355). Then
   `info` takes the copy's offset and size.

A job (room: a 0x280-byte descriptor at the end and 40 bytes of words, else FULL with nothing of
it written): the descriptor is zeroed whole before its fields are written (AnyPS5 5e58891 Export.cpp:56, :86);
words `0x028000000000000D`, the descriptor's address, `0x1000A` (1024-sample blocks, or
metadata among this job's entries: a ring's or a filter's, :68, :75, :87) or `0x1030A`, `0x10A`,
`0x20A`; offset += 40, size −= 0x280.

| descriptor | value (slot 0 = the input's ring, slots 1-8 = the entries, longest first, ties in order) |
|---|---|
| `+8s` u64 | samples |
| `+0x48 + 4s` u32 | length in blocks (slot 0: the longest entry's) |
| `+0x80 + 8s` | the channel's block metadata (slot 0: 0) |
| `+0xC8 + 4s` u32 | start: `current_block * slot bytes` for slot 0, 0 for entries |
| `+0x100 + 8s` | the filter's block metadata (slot 0: 0) |
| `+0x148 + 4s` u32 | total: `block_count * slot bytes` for slot 0, `0xFFFFFFFF` for entries |
| `+0x16C + i` u8 | the slot − 1 where entry `i` went |
| `+0x174`, `+0x178`, `+0x17C` u32 | `2 * block`; bit `s` set for each format-0 slot; entries + 1 |
| `+0x180 + 8p`, `+0x1C0 + 4p`, `+0x200 + 8p` | position `p` in slot order (the entry in slot `p + 1`, longest first): its workspace, gain (float), output (AnyPS5 5e58891 Export.cpp:69-70, 76-78) |

Ariel: exactly this, the two named stops of point 2 included, and gap P2's stop.
**Not known**: what mode 1 selects (the only one accepted) and what the processor computes
(below).

## What the reverb would compute

Known: the shape. Each block, the input's samples are transformed (a real FFT of twice the block)
into the channel's ring slot; each job then pairs the ring (the last `available` blocks) with up
to eight filter channels (impulse responses in blocks, by the field names), each with a
workspace, an output and a gain. That is a partitioned convolution in the frequency domain.
**Not known** (no source): the arithmetic of a job, the transforms' scaling, what the workspace
holds between calls, whether the outputs are overwritten or added to, how the gain applies, and
what the block metadata means (AnyPS5's note says the same). No software reverb is written from
this; a batch holding the job stops at the start.

## sceAcmBatchStartBuffers

- `int f(u32 context, u32 count, const info *const *list, error *, u32 *batch)` (AnyPS5
  `Export.cpp:243-264`; `error` is 32 bytes, `SceTypes.hpp:431-433`). No batch pointer:
  `0x81940006`; then context 0 or unknown: `0x81940002`; else the error record, when given, is
  zeroed, a batch number that is not 0 is written and 0 answered. AnyPS5 reads neither the count
  nor the list and runs nothing.
- **Not known**: what the count means when it is 0 with a list (title D's call); the batch
  number's form; errors the processor reports for a job; what the error record receives.
- Ariel: the same checks and answers. Then the buffers are looked at: `count` of them, or the
  list's first when `count` is 0 and a list is given (both readings of title D's call are
  covered: under either, a buffer with no job word has nothing to run). **A buffer that holds only panner
  jobs of title D's form is queued** ("What the panner computes"); **any other job stops the run**,
  naming it: for a panner job the source and channel counts, the modes, the
  input and output lists and the first source's parameter word and first gains; for the
  reverb builder's words (an FFT stage, a header, reverb jobs), the transform count and size,
  the job count, the block size and the header; for words that are neither, the first word. A count with a null list and a null buffer in
  the list stop the run too (no source has the console's answer). Batches are numbered from 1;
  one with no job has nothing to run.

## sceAcmBatchWait

- `int f(u32 context, u32 batch, u32 timeout)` (AnyPS5 `Export.cpp:266-273`): context 0 or
  unknown: `0x81940002`; else 0. AnyPS5 reads neither the batch nor the timeout.
- **Not known**: the answer for an unknown batch, for a timeout that passes, and the timeout's
  unit.
- Ariel: the context check; then it blocks until the batch is done and answers 0, however often; a number the start never gave stops the run.

## What the panner computes

Approved by the author on 2026-12-28 as a recorded deviation: the arithmetic is read from title D's
own CPU version of the same mix, and deduced from it where marked. **No console was measured**;
`research/libSceAcm-console-check.md` lists the runs that would settle it.

Read in title D's code (image-relative addresses, 2026-12-28):

- Below the threshold the same bus is mixed on the CPU. The sources with no filter go through
  `+0xbfac90`, then `+0xbdac60`, then `+0xbdb890` (AVX2 and FMA) or `+0xbe79c0`. The hardware path
  hands those same sources to the panner as they are; the filtered ones are filtered first.
- `+0xbdb890`, per source and output channel, over the whole buffer of `F` samples: `start` is
  `pair[0]` times matrix A's gain, `end` is `pair[1]` times matrix B's, `step = (end - start) / F`,
  and `output[n] += source[n] * (start + (n + 1) * step)`. It is a linear ramp whose last sample has
  the end gain (the offsets 1 to 8 at `+0x9299dc0`), and it **adds** to the output.
- It leaves out the ramp when `|end - start|` is at most 2^-23 (`+0x90d6ca4`), and the channel when
  `|start|` is too.
- The bus's output (`+0xc073e0`) is allocated and zeroed when the bus has no buffer yet
  (`+0xc074c0..0xc07565`). A bus that already has a full buffer is not cleared (`+0xc0744c..0xc0746f`),
  so a mix can land on sound already there. Both paths get the output in the same state.

Deduced: both paths must give the same sound for the same bus. So:

1. A job adds to its outputs. Replacing them would lose what the bus already held.
2. Inside a job the gain moves in a line over its 256 samples, from the matrix to the target.
3. A job leaves its target in the matrix. The title gives every block the same matrices and only
   the targets change, so the CPU's single line over `F` samples needs each block to start where
   the one before ended. Where the processor keeps that gain is not seen; Ariel writes the row in
   the title's memory, which title D does not read again in its builder.

Ariel: these three, for source mode 0, output mode 0, no inputs and parameter word 0. The 2^-23
shortcut is the CPU version's and is not copied.

Still not known, each a named stop: what `inputs` does, parameter word 1, source modes 1 and 2,
output mode 1. Not claimed: rounding, denormals and the order of the sum.

**How a batch runs.** The start checks every job, copies each buffer's info (title D's is on the
stack of a function that returns before the wait), queues the batch and returns. One system thread
runs the batches in number order; the wait blocks until its batch is done. The wait's timeout is
not used (its unit is not known), and a destroy waits for the context's batches first (the
console's answer is not known).

## Gaps

Where the facts above do not fix what to write, Ariel does not choose: the path stops the run
by name (`acm.c`, each stop's text). One remains:

| gap | what is not fixed | Ariel |
|---|---|---|
| P2 | Both builders: a batch info with room but a null buffer. The library has no check for it and writes through the pointer (AnyPS5 5e58891 Export.cpp:406-409, :128-139); the console's answer is a fault, not a code. | Stops before the first write; with too little room the room answer comes first. |

Recorded facts that closed the other gaps found by the clean-room rewrite (2026-11-25), each
now in the sections above, from AnyPS5 5e58891 Export.cpp as the review read it:

| was | fact | lines |
|---|---|---|
| P1 | The panner's inputs list is checked for alignment over `channels` entries; a null element is allowed. | 397-401 |
| R1 | Room is `offset <= size && size - offset >= n`: an offset past the size is FULL before anything else. | 131, 138 |
| R2 | The ring slot sample is `sampleFormat == 0 ? 8 : 4`: 4 for any format above 1. | 313 |
| R3 | Each filter's header bits (17 / 18 / 19, 22 / 23, 27, the channel bit) are OR'd over all the filters. | 354 |
| R4 | The smallest block count starts at the input's `block_count`, then the min over the filters. | 339, 355 |
| R5 | A job's word 2 says metadata when that job's entries have a ring's or a filter's. | 68, 75, 87 |
| R6 | The u32 `available + 1` wraps to 0, and the min gives 0. | 315 |
| R7 | The 0x280-byte descriptor is zeroed whole before its fields are written. | 56, 86 |
| R8 | Per input channel, per filter: the filter's checks, then each filter channel's (appended); a job as soon as eight are held, with its own room check; the rest at the input channel's end; a refusal leaves the earlier jobs and does not move `info`. | 349-352, 362-363, 366-374, 52 |
| B1 | The per-position fields (`+0x180`, `+0x1C0`, `+0x200`) are in slot order, not entry order (this file had read them in entry order). | 69-70, 76-78 |
| B2 | The FFT stage's order (point 5): head room, then per transform input checks, input room, input words, output alignment, output room (this file had read every alignment check before any room check). | 138, 148-156, 160-162 |

Readings still taken from this file's wording (no stop; a fact against one would change the
code): the input's block size is the one point 1 checks and point 7 compares with; within a
point, the listed order is the check order where no line order is cited (point 7: a filter's
metadata alignment before its format: confirmed, AnyPS5 5e58891 Export.cpp:351-352, alignment
`0x8194000A` then format `0x81940006`); the parenthesised point-5 values are those of 2048
points; `(4 or 2)` follows the sample format (the value is then the ring slot in 256-byte
units, as `points / 128` is the input's); output channel `j` of a pair is the index that varies
(the input channel when the counts match or the filter is mono, the filter channel for a mono
input), since the output has one channel per pair; `gains` is indexed by filter; the order byte
`+0x16C + i` holds the slot − 1 of entry `i`, its position in the longest-first order, written
at the entry's index (confirmed, Export.cpp:73; every test fixture has two entries, where this
and its inverse are the same permutation, so no test yet tells the two apart: a three-entry case
would); bit 26 is set when the ring of any filter channel used as an entry has block metadata
(confirmed, Export.cpp:364; an input history ring with metadata is refused earlier, :325).
Confirmed readings: the review of 2026-11-25 settled the three above against the source. The panner's `size < 128` refusal needs no test of its
own: a buffer under 128 bytes always has under 152 bytes left.

## Test

`system/test_acm.c`, board-free, in `make -C system check`: 979 checks and 22 controls,
tolerance 0 (records and codes are compared exactly; each batch buffer is compared whole, byte
for byte, with the expected image, so a byte written where nothing should be is seen). The
fixtures (addresses, sizes, counts, gains) are the test's own; the expected words are written
out by hand from the tables above (literals) and laid out by the test's own encoder from the
same tables. Each stop runs in a child process and its reason is read back.

- Contexts: the null pointer, two numbers, the ninth live context's stop (after eight).
- Destroy: 0 and a number never given, a second destroy, start and wait refused for it
  afterwards (a batch it started included), the other context untouched, a create afterwards
  with a new number, twenty creates and destroys in a row (the slot freed).
- Panner: every argument check with its code and what it left (nothing), pointer before
  alignment; alignment of each list and each element kind, before the room; the inputs list
  (nulls allowed and stored; an entry below `channels` and past `sources` off 128 refused; one
  past `channels` not looked at); the job's words and descriptor (word 0 also written out:
  `0x0000001406030300` for 6 channels, 3 sources, modes 2 and 1); two jobs in one buffer; the
  255 cap (254, 255, 256, 300); each room stage with what it left, to the byte, and a 100-byte
  buffer; gap P2's stop; title D's shape (six jobs in 0x400 bytes, the seventh refused with its
  first word written).
- Reverb: a stereo input against a stereo filter, every word and both descriptors (header
  `0x0000610400A80C00` and the FFT words also written out); a second block behind the first;
  two filters of 2 and 5 blocks (the longer first, the order bytes, and B1: the longer filter's
  workspace, gain and output at position 0); a mono input against a nine-channel filter (eight
  entries, then one; no gain list = 1.0, ties in order); format 1 (reversed transforms, output
  format 1, a shared mono filter); 128- and 1024-sample blocks (256 and 2048 points,
  `0x1000A`); metadata, filter and channel and channel only; every refusal of points 1, 4, 6
  and 7 with its code and what it left; the ring's move from seven states; B2, the FFT stage's
  order in ten cases (a misaligned input or output of transform 0 or 1, format 1's second
  transform, and each against 15, 16, 55, 56 and 71 bytes left), to the byte; each room stage
  of points 5, 6 and the job, and two jobs with room for one; each recorded fact R1 to R8
  (an offset past the size, format 2 at 4 bytes a sample, the OR'd header bits in three filter
  mixes with their whole images, the smallest block count from the input, word 2 per job, the
  wrapped `available`, the zeroed descriptor, and the order: a refusal in input channel 1 or at
  the ninth entry leaving the earlier job, a filter's channel before the next filter's checks,
  a refusal before any job's room is checked, a full first job before channel 1's checks);
  point 2's stops and their edges that do not stop.
- Start: the pointer before the context, the refusals writing neither the number nor the error
  record, the zeroed record, the empty batch in three forms (no list, one empty buffer with
  count 1, title D's and title E's count 0), and the stops: a panner job of another form (source
  mode, output mode, inputs, parameter word 1, as a second job), a reverb batch
  (count 0 and 1; its transforms, header and job count in the reason), foreign words, a count
  with no list, a null buffer.
- The mix, against one ramp over the whole buffer written in the test (gains and samples exact in
  binary, so tolerance 0): title D's form with 1, 2 and 4 blocks, the matrix rows after it, the
  padding and guard bytes, an output that already holds sound, 168 sources to 8 channels, the
  info overwritten after the start, two batches waited in either order.
- Wait: that it blocks until the batch is done (the worker is held on unreadable samples, no
  timing), the same for a destroy, the context codes, a second wait, title D's timeout, the stops for 0 and a number past
  the last given.
- Controls, each a defective stand-in that calls the library and then breaks one thing, run
  against a check in a child process (each must see a fault, and does): a create that hands out
  its first number again; a destroy that answers 0 and keeps the slot (twenty creates run out);
  a panner whose descriptor has one bit flipped; a panner whose refusals write nothing; a start
  that answers 0 for a panner job it does not know, for foreign words, or drops title D's jobs; a
  mix with no carry between blocks, with a step, or replacing the outputs; a wait that returns
  early (two forms) and a destroy that does; a wait that answers 0 for any context; a reverb that
  leaves the ring where it was; one whose job word 2 says metadata; one whose slots are not
  sorted; one with the short-FFT word at 2048 points; one whose per-position fields stay in
  entry order (B1, swaps the longest entry's fields with a shorter one's); one that checks
  before it writes (refusals restore the buffer, a misaligned input wins over FULL), against
  the B2 check and against the R8 check; a start that runs a reverb batch.

ThreadSanitizer, by hand on 2026-12-28 (gcc 16, not in `make check`): no report.

**Not judged**: anything on a console; the meaning of a count of 0; batch timing; a failed
allocation or thread creation; FMOD's own calls (read statically, not run).
