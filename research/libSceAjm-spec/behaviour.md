# libSceAjm behaviour specification: the interface, the batches and the jobs (clean-room input)

Part of the [libSceAjm specification](../libSceAjm-spec.md) (index). The codecs' run jobs (Opus,
ATRAC9) are in [behaviour-codecs.md](behaviour-codecs.md).

## What this document is (2026-12-08)

The behaviour `system/libs/ajm.c` must show to a title and to `system/test_ajm.c`, written so that
its batch and job machinery can be rewritten by an implementer who reads neither AnyPS5 (GPL-2.0)
nor the code that ported from it. It holds facts only: the title-visible interface (signatures,
structure layouts, result codes, flag bits), console behaviour with its source, codec facts from
standards and from the libraries Ariel links, the author's approved decisions, and what the
existing tests observe from outside. It holds no code and no description of how AnyPS5 or the
current file is built. Where a behaviour is not a console fact and no test or decision fixes it,
it is marked **implementer's choice**; the list is in "Implementer's choices" at the end.

Source labels used below:

| Label | Meaning |
|---|---|
| **console** | measured on a PS4 or PS5, as reported by the source named |
| **firmware** | read from a firmware module's code (disassembly), not run on a console |
| **AnyPS5 fact** | a Sony-facing fact AnyPS5 documents (an ABI value, a layout, a title's call); cited as "fact documented by AnyPS5 `<commit> <file>:<line>`"; rank 6 (one lineage with shadPS4) per `docs/PS5-ALIGNMENT.md` |
| **title** | read in a title's own executable or run log (`research/libSceAjm-spec.md`) |
| **standard / library** | RFC 6716 / RFC 7845, the FFmpeg API, LibAtrac9's API (`system/libs/libatrac9/libatrac9.h`) |
| **decision** | approved by the author (`sdk/PROPOSAL-ajm-atrac9.md`, `docs/DECISIONS.md`) or Ariel's own rule stated in this file |
| **test** | what `system/test_ajm.c` or `make -C system check` observes |

"AnyPS5's note" is `docs/dev/debt/libSceAjm.native.md` at AnyPS5 `1891347` (line numbers as there;
`private/references/AnyPS5-1891347`). The spec writer read it; the implementer does not need to.

## The model and the threading

- On the console the library fronts the `/dev/ajm` driver of the audio processor: a context is the
  driver's, a module is a codec loaded for that context, an instance is one decoder's state, and a
  batch of jobs is queued to the processor (firmware, AnyPS5's note; `research/libSceAjm-spec.md`,
  "The model"). The BC-250 has no such processor: Ariel decodes on the CPU.
- **Ariel runs a batch's jobs inside `sceAjmBatchStart`, on the caller's thread, in the order the
  builders wrote them** (a recorded deviation, `docs/PS5-ALIGNMENT.md` line 412). Wait then only
  releases the number; Cancel interrupts nothing.
- One library-wide lock covers every function's table work and every job's run. LibAtrac9 rebuilds
  tables shared by all its decoders whenever a decoder is made, so no two LibAtrac9 calls may run
  at once (library: `research/libSceAjm-spec.md`, "ATRAC9").
- A case no source answers **stops the run**: Ariel's `ariel_stop(message)` (`system/libs/process.h`)
  with a message naming the function and the case; it does not return. The test replaces it with a
  function that exits with status 7, and checks "stops" by that status (test).
- Every exported function logs its call with the `ARIEL_CALL` family of macros of `process.h` (the
  builders with the "hot" variant, as now).

## Error codes (the function's return value)

| Code | Name used here | Source |
|---|---|---|
| `0x80930002` | invalid context | AnyPS5 fact `6c1efc7 Ajm.cpp:34-41`; shadPS4 / fpPS4 for instance create / destroy (AnyPS5's note line 15) |
| `0x80930003` | invalid instance | as above |
| `0x80930004` | invalid batch | as above |
| `0x80930005` | invalid parameter | as above |
| `0x80930007` | out of resources | as above |
| `0x8093000E` | priority is invalid | console (PS5 13.590.001), AnyPS5's note line 50; a third-party report contradicted by shipped titles (see Start); **not returned by Ariel** |
| `0x8093000F`, `0x80930017` | still running, cancelled | title D reads them from Wait (title); never returned by Ariel |
| `0x80930011` | batch refused (Start) | console (PS4 probe), AnyPS5's note line 34; never returned by Ariel |

## Contexts, modules, instances

These keep today's behaviour (`research/libSceAjm-spec.md`, first three sections; test).

| Function | Behaviour |
|---|---|
| `int sceAjmInitialize(int64 reserved, u32 *context)` | null `context`: `0x80930005`. Otherwise a new context number, counted from 1 and never reused within the process; `reserved` is not checked (retail titles pass `0x300000000` and `0x20`, which a console accepts: AnyPS5's note line 49). More than 8 live contexts stop the run. |
| `int sceAjmFinalize(u32 context)` | releases the context, its registered modules, its instances (and their decoders) and its batches not yet waited for; 0. Unknown context: stop. Afterwards Start, Wait and Cancel on that number answer `0x80930002` (test). |
| `int sceAjmModuleRegister(u32 context, u32 codec, int64 reserved)` | non-zero `reserved`: `0x80930005` before anything else (firmware 13.42, AnyPS5's note line 5). A codec number of 32 or more, or an unknown context: stop. Records the codec for the context; 0. |
| `int sceAjmModuleUnregister(u32 context, u32 codec)` | unknown context, or a codec not registered on it: stop. Otherwise forgets it; 0. |
| `int sceAjmInstanceCreate(u32 context, u32 codec, u64 flags, u32 *instance)` | null `instance`: `0x80930005`; unknown context: `0x80930002`; codec not registered on the context: stop; 256 live instances already: `0x80930007`. The number is `codec << 14 | slot`, slot 1..`0x3fff` (AnyPS5 fact: shadPS4's PS4 layout), slots handed out in increasing order, wrapping, never 0 and never the number of a live instance (test: 0x4010 creates past the wrap). The flags are kept. A new instance is not initialized, resample ratio 1, change 0. |
| `int sceAjmInstanceDestroy(u32 context, u32 instance)` | unknown context: `0x80930002`; no such instance on this context (including one of another context): `0x80930003`; otherwise releases it; 0. |
| `int ariel_ajm_instance(u32 context, u32 instance, u64 *flags)` | Ariel's test hook: 0 and the flags (when `flags` is not null) if the instance lives on that context, else -1. |

Codec numbers (AnyPS5 fact; Kyty): 0 MP3, 1 ATRAC9, 2 MPEG-4 AAC, 3 / 4 CELP8, 12 / 13 CELP16, 23
(no source names it), 24 Opus; 14 is read as Wwise's hardware Vorbis (title D).

## Instance flags (the `flags` of InstanceCreate)

| Bits | Meaning | Source |
|---|---|---|
| 7-9 | the PCM encoding of every run job's output: 0 S16, 1 S32, 2 float (32-bit IEEE); a run job on an instance with a value above 2 stops the run | AnyPS5 fact `6c1efc7 Ajm.cpp:598-629`; titles D and F use 0 |
| 3-6 | the channel count in shadPS4's PS4 layout; title D's code reads the low bits as `channels & 0x7f`: not settled. **Not used**: Opus takes its channels from its initialize parameters, ATRAC9 from its config data | AnyPS5 fact `1891347 Ajm.cpp:1494-1496`; shadPS4 `ajm.h:192-201` |
| 12 | set by titles D and F (`0x1008`, `0x1002`); no source says what it selects; not used | title |

## The batch structures (title-visible ABI)

All little-endian, x86-64 alignment.

| Structure | Layout | Source |
|---|---|---|
| batch info | `{void *buffer; u64 offset; u64 size}`, 24 bytes. `offset` is the bytes of job records written so far; the title reads and may reset it (the test sets it back to 0 to reuse a buffer) | AnyPS5 fact `SceTypes.hpp:490-494`; title D keeps 40 bytes for it, so the console's may be longer (title) |
| buffer | `{void *ptr; u64 size}`, 16 bytes, the elements of DecodeSplit's lists | AnyPS5 fact `SceTypes.hpp:496-499` |
| batch error | `{s32 code; (4 bytes padding) const void *job; u32 offset; (4) const void *return_address}`, 32 bytes | AnyPS5 fact `SceTypes.hpp:483-488`; title D keeps 32 bytes (title) |
| result record | `{s32 result; s32 internal}`, 8 bytes, the first thing every job writes to its sideband; `internal` is always 0 here | AnyPS5 fact `6c1efc7 Ajm.cpp:84-87` |
| stream record | `{s32 consumed; s32 written; u64 decoded}`, 16 bytes, after the result record of a run job: input bytes consumed by this job, output bytes written by this job, samples decoded since the last reset (below) | AnyPS5 fact `Ajm.cpp:89-93` |
| resample record | `{float ratio; s32 samples; u32 reserved[8]}`, 40 bytes, after the result record of GetResampleInfo; `reserved` all 0 | AnyPS5 fact `Ajm.cpp:127-131`; title D keeps 0x34 bytes for the job's sideband (title) |
| gapless record | `{u32 total; u16 skip; u16 skipped}`, 8 bytes, given to SetGaplessDecode | AnyPS5 fact `Ajm.cpp:104-108`; title D's builder (title) |

**Result bits** (the `result` word of the result record; AnyPS5 fact `Ajm.cpp:44-48`): `0x1` not
initialized, `0x2` invalid data, `0x4` invalid parameter, `0x8` partial input, `0x10` not enough
room. Title D's check (title): Initialize, ClearContext and SetGaplessDecode must answer 0; a decode
must answer 0 once `0x8` and `0x10` are masked.

**Job flag bits** (the console's run-job flags; AnyPS5 fact `Ajm.cpp:77, 82`; shadPS4): bit 12
`RUN_MULTIPLE_FRAMES`, bit 47 `SIDEBAND_STREAM` (`0x800000000000`), bit 46 `SIDEBAND_FORMAT`
(AnyPS5's note line 17). Ariel's decode builders mark a run job with `SIDEBAND_STREAM` only, never
`RUN_MULTIPLE_FRAMES` (AnyPS5 fact: the PS5 decode builders, `Ajm.cpp:2086-2095`). The value
`0x800000000000` appears in a diagnostic line `check` greps (below).

**Sideband sizes.** The title passes only a pointer; the size is fixed by the builder: 8 bytes for
Initialize, ClearContext, SetGaplessDecode and the SetResampleParameters pair; 48 for
GetResampleInfo; 24 for Decode and DecodeSplit (result + stream record). A job writes **exactly**
those bytes and nothing beyond (test: guard bytes after the 24 stay untouched), except that a run job
that answers "not initialized" writes only the 8-byte result record (test). A null sideband pointer
means nothing is written (implementer's choice: no source; no title does it). The console writes
further run sidebands (format, gapless, codec info, multiple frames) only when asked by flags Ariel's
builders never set (AnyPS5's note lines 17, 19, 33).

## The builders

The job records in the batch buffer are the library's own on the PS5: the title only calls the
builders and never reads the records (AnyPS5's note; title D). **Their byte layout is the
implementer's choice.** What is observable and required:

- **Common refusals**, before anything is written: a null info or an info whose `buffer` is null:
  `0x80930005`. A record that does not fit (`offset` past `size`, or fewer than the record's bytes
  left): `0x80930007`, `offset` unchanged, nothing written (test). A refused call never moves
  `offset` (test).
- **Record sizes**, as the title sees them through `offset` (the title sizes its buffer itself, so
  a record must not be larger than the console's; title D starts with `0x708` bytes for its jobs):
  a run job is `(inputs + outputs) * 16 + 0x20` bytes, the console's size (firmware 13.42's
  `sceAjmBatchJobRunSplit`, AnyPS5's note line 39); the console's sizes of the other records are not
  known. The existing test requires: Initialize with 12 parameter bytes 48; ClearContext 32;
  SetGaplessDecode with a record 40; each SetResampleParameters form 40; GetResampleInfo 32; Decode
  64; DecodeSplit with 2 + 2 buffers 96 (test). Rule that gives all of them: `0x20` plus the kept
  parameter bytes rounded up to 8 plus 16 per buffer (Ariel's rule; a PS4's control job is 64 bytes,
  AnyPS5's note line 29: not the PS5's). The control in the test: the 12-byte Initialize record must
  not be read as 32 bytes.
- **What is captured when the builder is called**: the job's kind, instance number, parameters
  (the Initialize bytes, the gapless record, the resample ratio and change), the sideband pointer and
  the buffer lists' `{ptr, size}` pairs. The title may reuse or free the memory those arguments
  pointed to once the builder returns (decision: Ariel's rule; the title's builder code builds them
  on its stack, not shown otherwise). The input bytes, the output buffers and the sideband are read
  and written only when the batch runs.
- **The instance number is not checked** by the builders; a job on a number that is no live
  instance answers at run time (below).

| Builder | Arguments and behaviour |
|---|---|
| `int sceAjmBatchInitialize(void *buffer, u64 size, info *)` | null `buffer` or null info: `0x80930005`, the info untouched (test). Else info = `{buffer, 0, size}`; 0. |
| `int sceAjmBatchJobInitialize(info *, u32 instance, const void *params, u64 size, void *result)` | keeps the first `min(size, 16)` parameter bytes (none when `params` is null). Sideband 8 bytes. |
| `int sceAjmBatchJobClearContext(info *, u32 instance, void *result)` | sideband 8 bytes. |
| `int sceAjmBatchJobSetGaplessDecode(info *, u32 instance, const gapless *, int reset, void *result)` | keeps the 8-byte record and whether `reset` is non-zero; a null record means total and skip 0 (AnyPS5 fact: its builder; `research/libSceAjm-spec.md`). Sideband 8. |
| `int sceAjmBatchJobSetResampleParametersEx(info *, u32 instance, float ratio, float change, u32 flags, void *result)` | registers `rdi, esi, xmm0, xmm1, edx, rcx` (title; AnyPS5's note line 22: inferred from the name and one title's call). A ratio not finite or not above 0, or a change not finite: `0x80930005`, nothing written. `flags` not used (no source knows them). Sideband 8. |
| `int sceAjmBatchJobSetResampleParameters(info *, u32 instance, u32 flags, float ratio, void *result)` | registers `rdi, esi, edx` flags, `xmm0` ratio, `rcx` (title E's FMOD; AnyPS5 fact `:2100`). The same job as the Ex form with change 0: **its record must be byte for byte the Ex form's record with change 0, whatever `flags` is**, and differ from an Ex record with another change (test, with a control). Ratio not finite or not above 0: `0x80930005`. A non-zero `flags` is logged once per process (`[ajm] sceAjmBatchJobSetResampleParameters: flags .. not used ..`) and changes nothing. Sideband 8. |
| `int sceAjmBatchJobGetResampleInfo(info *, u32 instance, void *result)` | sideband 48 bytes (result + resample record). |
| `int sceAjmBatchJobDecode(info *, u32 instance, const void *in, u64 in_size, void *out, u64 out_size, void *result)` | a run job with one input and one output buffer; sideband 24. |
| `int sceAjmBatchJobDecodeSplit(info *, u32 instance, const buffer *in, u64 nin, const buffer *out, u64 nout, void *result)` | null info / buffer, or more than 255 buffers on a side: `0x80930005`. A null list with a non-zero count: **stop** (AnyPS5 does not know the console's answer; firmware 13.42's `RunSplit` answers `0x80930005` for it, AnyPS5's note line 39, a different builder). Then a run job over the lists; sideband 24. Counts of 0 are allowed. |
| `int sceAjmBatchJobGetStatistics(info *, float interval, void *result)` | **stops the run**: no source has the record (AnyPS5 zero-fills 24 bytes, KytyPS5 48; AnyPS5's note line 23). |

## Start, wait, cancel, error dump

| Function | Behaviour |
|---|---|
| `int sceAjmBatchStart(u32 context, const info *, int priority, batch error *, u32 *batch)` | In this order: unknown (or finalized) context `0x80930002`; null info, null `batch`, null info `buffer` or `offset` past `size`: `0x80930005`. On those refusals the error record is untouched and no job runs (test). More than 64 batches started and not yet waited for (Ariel's table) **stop** the run at the 65th Start (test). Otherwise every job of the buffer's first `offset` bytes runs, in order; then the error record (when not null) is zeroed, 32 bytes, and a batch number is written: numbers start at 1 and increase (test: the first two Starts of the test give 1 and 2). Answers 0. **Any priority is accepted and not used** (test: 10, 0 and `0x28`; shipped titles pass 10, `0x28`, `0x32` and `0x5a`, below), and **an empty batch is accepted**: it runs nothing and gets its number like any other (test). A record the builders did not write (malformed, cut short, unknown kind, a run job with flags other than `SIDEBAND_STREAM`): stop (implementer's choice how it is detected; AnyPS5 throws). |
| `int sceAjmBatchWait(u32 context, u32 batch, u32 timeout, batch error *)` | unknown context `0x80930002`; a batch number that is not this context's, or already waited for: `0x80930004`. Otherwise releases the number, zeroes the error record (when not null), 0. `timeout` not used. Title D waits with `0xffffffff`. |
| `int sceAjmBatchCancel(u32 context, u32 batch)` | unknown context `0x80930002`; a batch of this context not yet waited for: 0, and it stays waitable; otherwise `0x80930004`. Interrupts nothing. |
| `int sceAjmBatchErrorDump(const info *, const batch error *)` | a diagnostic (title E's FMOD calls it only when Start answered `0x80930011`, with Start's own info and record, and reads neither afterwards). Prints the record's four fields on one `[ajm] batch error dump: ..` line (or that there is none), leaves the record **as given** (test, with a control against zeroing it), answers 0, also for a null record. |

**A third-party report on Start, contradicted** (AnyPS5's note line 50, reporting PS5 firmware
13.590.001; level 3, never confirmed by Ariel): with jobs in the batch, Start took only the
priorities from 20 to 100, any other being `0x8093000E`; with none, it was `0x80930005` whatever the
priority. Shipped PS5 code passes priority 10 to `sceAjmBatchStart`: title E's FMOD and
another title pass 10 (with `0x28`, `0x32`, `0x5a` elsewhere), read statically on 2026-12-08. Code
that works on the console with 10 contradicts the range, so Ariel accepts any priority; the
empty-batch answer comes from the same report and no title evidence supports it, so Ariel accepts
an empty batch too. (Both were adopted on 2026-12-08 and reversed the same day on this evidence.)
Not followed (console, PS4 probe, AnyPS5's note line 34): the address
of a run buffer matters only if its size is not 0 (a buffer of size 0 is dropped). If it is then null, no job of the batch runs:
Start answers `0x80930011` and its error record is `{0x80930016, the job, the offset in the job,
the job's return address}`. Ariel does not check run buffers at Start (implementer's choice to
add; no title has shown it).

## The jobs: common rules

- **The instance.** A job's instance is looked up by number alone, not by the batch's context
  (AnyPS5's note line 73: so in AnyPS5; the console's rule is not known; implementer's choice to
  keep). A number that is no live instance: the job writes the result `0x4` (internal 0) and the
  batch goes on with its next job (test).
- **Initialize.** Dispatches on the instance's codec (the number's bits 14 and up): 1 ATRAC9, 24
  Opus ([behaviour-codecs.md](behaviour-codecs.md)). **Any other codec stops the run**, the message
  naming the codec number (test: codec 14). Both codecs, accepted or refused: the resampler's held
  frames are dropped. On success: a new decoder, the held PCM dropped, the decoded count and the
  segment count 0, the gapless record all 0 (total, skip, skipped), the instance initialized. A
  refusal answers `0x4`; what a refused initialize leaves of an earlier initialization differs per
  codec (see the codec file).
- **ClearContext.** Answers 0, also on an instance never initialized (test). The decoded count,
  the segment count and the skipped count go to 0; the gapless total and skip are **kept** (test:
  after ClearContext the same skip and total apply again); the held PCM and the resampler's held
  frames are dropped; the decoder's state is reset (Opus: implementer's choice between a flush and
  a new decoder; ATRAC9: a new decoder, required, see the codec file). The resample ratio and
  change are not changed (implementer's choice; no source; the tests always set them after).
- **SetGaplessDecode.** Answers 0. Takes `total` and `skip` from the record (null record: both 0);
  the record's `skipped` field is not read (implementer's choice; the tests pass 0). With `reset`
  non-zero: the skipped count, the segment count and the decoded count go to 0. Without it the
  counts go on (test: total 860, then a no-reset SetGaplessDecode(0, 0), then 960 more gives 1820).
- **SetResampleParameters (both forms).** Answers 0. Sets the instance's ratio and change.
- **GetResampleInfo.** Answers 0, then the resample record: the current ratio, the held count, the
  reserved words 0 (test). Held count: without resampling, the frames of PCM decoded and not yet
  written (test: 460 after a 960-frame packet into room for 500 frames); with resampling, the
  decoded frames the resampler holds and has not yet passed (AnyPS5's note line 28: "the decoded
  samples the resampler holds", inferred from FMOD); its exact count is tied to the resampler and
  is the implementer's choice.
- **Run jobs (Decode, DecodeSplit)**, before the codec's own rules:
  - on an instance not initialized (never, or its last Initialize refused): only the 8-byte result
    `0x1` is written (test);
  - with no input buffer and no output buffer at all: result 0, consumed 0, written 0, the decoded
    count as it stands (Ariel's rule; PS4 probe: a zero-size run buffer is dropped, AnyPS5's note
    line 34);
  - the PCM encoding comes from the instance flags' bits 7-9; above 2 stops the run;
  - the input buffers are read as **one byte stream** in list order; the output buffers are filled
    as **one byte stream** in list order, a sample may straddle two buffers (test: outputs of 1002
    and 1001 bytes); nothing is written past the bytes reported as written (test: the byte after
    the PCM keeps its old value);
  - `consumed` counts the input bytes the job took; the title gives the next job the input from that
    offset. `written` counts the output bytes;
  - PCM is interleaved by channel, in the instance's encoding;
  - **held PCM**: decoded samples the job had no room for are kept by the instance and leave first
    in the next run job, before any new input is decoded (test). It is written in whole PCM frames
    (a frame = one sample of every channel) when the room allows (implementer's choice what happens
    with room that is not a whole number of frames; titles use whole frames);
  - **gapless**: of the samples the decoder gives, the first `skip - skipped` of the segment are
    dropped (each dropped sample counts in `skipped`); once the segment count reaches `total` (when
    `total` is not 0) nothing more is kept; what is kept adds to the segment count and to the decoded
    count. The decoded count is the stream record's third field: it **never counts skipped samples**
    (test, mutant m6) and counts decoded samples, not resampled ones (test). Units are sample frames
    (one per channel);
  - the stream record's `decoded` is the count after the job.
- **The resampler.** Active while the ratio is not 1, or the change is not 0, or it still holds
  frames (**Ariel's rule**, an implementer's choice: no source says when the console's resampler
  is bypassed); when it becomes active with PCM held, that PCM goes into it first. Known limit of
  this rule in Ariel's design (one frame of look-ahead when the position falls between two decoded
  frames): once the position is fractional, setting the ratio back to 1 with change 0 keeps one
  frame held at every job, so the resampler never returns to pass-through until an Initialize or a
  ClearContext drops its frames (review of 2026-12-08, L1; no title has shown such a sequence). The ratio is **decoded
  frames per output frame** (AnyPS5's note line 28: "decoded samples per output sample", inferred
  from FMOD; not measured): ratio 1.5 gives two output frames per three decoded. The change per
  sample moves the ratio as output is made; the ratio never goes below 0; it is kept across jobs and
  batches; GetResampleInfo reports the ratio as it stands (test: ratio 1 with change 0.001 makes
  fewer than 960 frames from a 960-frame packet and reports a ratio above 1.5 after them). Output
  frames are made only while the room holds one whole output frame. The interpolation, the
  alignment of the first output frame, the look-ahead the resampler needs, and the exact unit of
  "per sample" are the **implementer's choice** (the console's interpolation is unknown, AnyPS5's
  note line 28): it must interpolate (an output frame that falls exactly on a decoded frame equals
  it), and integer output is rounded and clamped to the encoding's range as the decoder's PCM is
  (Ariel's requirement).

## Diagnostics `check` reads (Ariel's own, `sdk/PROPOSAL-ajm-atrac9.md` step 1)

As a batch runs, each of the first 16 jobs of an instance, and at most 512 jobs in the process,
prints one line (`%#x`, `%#llx` C formats; buffer lists show at most 8 sizes, then ` ...`):

- `[ajm] job: instance <id> (codec <id >> 14>, flags <flags>) <what>, sideband <n> bytes`, where
  `<what>` is `initialize, <n> parameter bytes: <each byte as %02x, space before each>`,
  `clear context`, `set gapless decode: record total <t>, skip <s>, skipped <k>, reset <r>` (or
  `no record,` in place of `record`), `set resample parameters: ratio <%g>, change <%g>`,
  `get resample info`, or `run, job flags <%#llx>, <n> inputs of <bytes> bytes (<sizes>), <n>
  outputs of <bytes> bytes (<sizes>)`;
- after a logged run job: `[ajm] job: instance <id> run: <in> input bytes, <room> bytes of room ->
  result <%#x>, <frames> frames, consumed <c>, produced <p>, <decoded> samples since the reset`.

`make -C system check` greps three such lines out of `test_ajm.log`, exactly (`system/Makefile`
lines 860-865): an S32 instance's initialize (`flags 0x1088`, 8 parameter bytes `fe 70 15 d0 00 00
00 00`, sideband 8), a stereo ATRAC9 run job (`flags 0x1010`, job flags `0x800000000000`, one input
of 2400 bytes, one output of 6144, sideband 24) and its answer (result `0x18`, 6 frames, consumed
2400, produced 6144, 1536 samples since the reset). Each initialize also prints an informative
`[ajm] instance <id>: ..` line (codec, channels, rate, layout, flags); its text is free.

## What the existing tests observe that binds to the old implementation

These checks in `system/test_ajm.c` test AnyPS5-derived internals, not title-visible behaviour; the
rewrite cannot be expected to meet them, and they are the caller's to rewrite with it:

- the byte layout of the job records in the batch buffer (the kind, the counts, the instance, the
  flags, the sideband pointer and size, the record size and the parameters at fixed offsets; the
  buffer lists behind the record). The record **sizes** and the SetResampleParameters / Ex
  byte-for-byte equality stay (above);
- the resampler's exact output (frame counts 2559 and 1364, the interpolated values against a
  particular polynomial, within 1 step), the held count under resampling, and the exact ratio after
  a ramp (one particular per-frame accumulation);
- the refused ATRAC9 frame's `consumed` (now: the whole superframe, decision in the codec file).

The rewrite of 2026-12-08 replaced those checks by behaviour checks of its design (the commit
of the same day lists them).

## Implementer's choices

1. The job records' byte layout in the batch buffer, and how Start walks and validates them
   (within the sizes and the stop rule above).
2. A null sideband pointer: nothing written.
3. The instance lookup of a job (by number alone, or by number and the batch's context).
4. Whether Initialize and ClearContext reset the resample ratio and change.
5. SetGaplessDecode reading the record's `skipped` field.
6. Opus ClearContext: decoder flush or a new decoder.
7. Held PCM with room that is not a whole number of frames.
8. The resampler: interpolation, first-frame alignment, look-ahead, the unit of the change per
   sample, the held count under resampling, the conversion of samples to and from the
   interpolation's number type.
9. Checking run buffers at Start (the PS4's zero-size and null-address rules).
10. In the codec file: Opus' S32 and float scale, a decoder that gives fewer channels than asked,
    what a refused Opus Initialize leaves of an earlier one, the order of refusal checks not
    covered by a test, and the internal bookkeeping of an ATRAC9 superframe.

## Open points (not the implementer's: for the author)

- (Closed 2026-12-08) the reported Start rules (priority outside 20..100 `0x8093000E`, an empty
  batch `0x80930005`): not followed, shipped titles pass priority 10 (above). What a console answers
  for an empty batch is not known from a title; a console probe would settle it.
- The resampler's return to pass-through after a fractional position (above, known limit).
- Builder record sizes other than the run job's are not known on the console.
- The instance flags' bits 3-6 and bit 12 (not used).
