# libSceAmpr's recording calls and libkernel's APR path calls: clean-room specification

Status: written 2026-12-22 on `cr-lot5`, step 1 of the clean-room rewrite
(`research/clean-room/README.md`) of what the audit of 2026-12-22 found derived from a GPL-2.0-only
emulator in `system/libs/ampr.c`, `apr_cmd.h` and `kernel_apr.c`. The rest of the lot is `lot5.md` (and
`register.md`, the UI track's). This is the whole input of the implementer for these three files. It
holds facts only. Section 8 waits for the main session's decision; the rest is written as if every
recommendation is taken.

## 0. Rules for the implementer

- Start from a tree that holds lots 4 and 6. Run the cut first, once, from the repository root,
  **without opening the script**: `bash research/clean-room/cuts/lot5.sh main` (it serves `lot5.md`
  too). It prints file names and counts and refuses (exit 1, nothing changed) when a block changed
  since this spec. Tried on a copy 2026-12-22: exit 0, a second run refused, a changed block refused.
- Read: this file; `research/clean-room/README.md`; `research/clean-room/kernel_apr.md` (what the
  records do when they run); what remains of the three files; `system/libs/process.h`,
  `kernel_equeue.c`, `nid_table.c`; `system/test_files.c` (its APR parts, all kept); `system/Makefile`.
- Do **not** read: `private/references/`; `private/license-audit*`; the removed code in any form (`git
  log -p`, `git show`, `git blame`, `git diff` across the cut, an old checkout, another worktree's
  copy); `research/libkernel-spec/apr.md`, which describes the removed code.
- **Choose a structure of your own on purpose** (README, "Lessons"): how the checks are grouped, how a
  measure and its recording share the size, and which helpers exist are yours. The reviewer compares
  shape.
- Ranks (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): 2 a title's own code or calls; 4 a
  third party's console measurement or firmware reading, or the stand-in module below; 5 two emulators
  that agree; 6 one alone. Nothing here was measured on a PS5 by the project.
- "S" is the library title D's dump carries in the place of the console's libSceAmpr, read
  statically, never loaded (rank 4: titles that size their memory for the console run with it). "A" is
  AnyPS5 (rank 6 when alone). "W" is title D's own wrappers around the calls (rank 2).

## 1. The cut

| File | What goes | Lines |
|---|---|---|
| `system/libs/ampr.c` | the header's prose; the checks, `ReadFile`, `WriteKernelEventQueue`; the measures; every other recording call | 658 of 978, in 4 ranges |
| `system/libs/apr_cmd.h` | the record numbers | 20 |
| `system/libs/kernel_apr.c` | the header's paragraphs on ids and path calls; the eight path calls and their helpers | 136, in 2 ranges |

Kept as Ariel's own, or with no counterpart in A: in `ampr.c` the constructors and destructors,
`SetBuffer`, `ClearBuffer`, `Reset`, the getters, the AMM buffer set, `MeasureReadFile` and
`MeasureWriteKernelEventQueue`, the two functions that take room in the bound memory (`reserve`,
`append`) and the functions that answer a record's length in words (from S); in `kernel_apr.c`
`resolve`, `fail`, the file table and all that runs the records. Kept comments may cite A by line:
leave them to the final sweep. Kept helpers may be used, changed or dropped.

`apr_cmd.h`'s header comment still says the record numbers follow another program's list: correct it.

## 2. What the recording calls share

The buffer object is the title's, 0x18 bytes (`struct apr_cmdbuf`; W constructs it so, S and A read the
same offsets): type u16 +0, recording flags u16 +2, offset u32 +4, commands u32 +8, size u32 +0xC, base
+0x10. Flag bit 0: a read was recorded since the APR constructor or the last `ResetGatherScatterState`.
Flag bit 1: a map is open. `Reset` empties the buffer and leaves the flags (kept code).

Answers: 0; EINVAL `0x80020016`; EPERM `0x80020001` (S and A). A recording that answers anything but 0
changes nothing in the object or its memory. A successful one writes its record at `base + offset`,
advances the offset by its size and the count by one (a marker: by its number of records).

**The order a title can see** (A; S agrees on these calls unless said otherwise):

1. an argument out of range: EINVAL, also when the buffer is null;
2. a write "on completion" while a map is open: EPERM;
3. a null buffer: EINVAL;
4. no bound memory: EPERM;
5. no room: a named stop giving the record's size, the size bound and the bytes used. The message is
   pinned by a kept check and written by kept code.

The three Nop calls differ (rank 4, a firmware 13.42 reading reported by A): null buffer EINVAL, then
no bound memory EPERM, then their arguments EINVAL.

Every call is traced with `ARIEL_CALL_HOT`: titles A and C record thousands of times a run.

Ranges used below:

- **Written or waited address**: not null, a multiple of 8, at most `0xEFFFFFFFFFF8`
  (`APR_ADDRESS_MAX`). The alignment is rank 4 for `WriteAddress` (a PS5 on 12.40 refused a 4-byte
  aligned address with EINVAL and recorded nothing); the null case was not tried there; the bound is
  S's, and the record's packing depends on it.
- **Read size**: 1 to 2^32. **File offset**: below 2^40. **Destination**: at most `0xF00000000000`
  (`APR_USER_LIMIT`), and the read must not run past it (A; a null destination is in range).
- **Counter access** 0 to 7, **operation** 0 to 4, **compare** 0 to 6: meanings in `kernel_apr.md` 2.1
  and 2.2.

`at_start` is the last argument of the `_04_00` writes: W passes 0 ("on completion") or 1 ("at start").
It is recorded; the worker stops by name on a write recorded with 1 (kept). Any nonzero value counts as
1. While a map is open only the "at start" form is accepted.

## 3. The recording calls

`b` is the buffer. The names begin with `sceAmprCommandBuffer` or, where marked APR,
`sceAmprAprCommandBuffer`. All return int. The record layouts are in `apr_cmd.h` (kept, Ariel's own);
its long comment is the contract with `kernel_apr.c`'s decoder. NIDs are bound in `nid_table.c`.

| Call | Refused with EINVAL | Notes |
|---|---|---|
| APR `ReadFile(b, u64 *gather, u64 *scatter, u32 file_id, void *dst, u64 size, u64 offset)` | the three read ranges | 32-byte `struct apr_read_file`; sets flag bit 0; the id is not looked at here (titles A, C, D) |
| APR `ReadFileGather(b, gather, scatter, u64 size, u64 offset)` | size, offset; then no buffer or flag bit 0 clear | |
| APR `ReadFileScatter(b, gather, scatter, void *dst, u64 size)` | dst, size; then the same | |
| APR `ReadFileGatherScatter(b, gather, scatter, void *dst, u64 size, u64 offset)` | all three; then the same | |
| APR `ResetGatherScatterState(b, gather, scatter)` | | clears flag bit 0 once recorded |
| `WriteKernelEventQueue_04_00(b, u64 queue, s32 ident, u64 data, u64 at_start)` | null b or queue | 24-byte `struct apr_write_equeue`; `at_start` not 0 is a named stop when recording, before the map check: title C passes 0 and no source runs a 1 |
| `WriteAddress_04_00(b, u64 address, u64 value, u64 at_start)` | the address | title D records value 2, on completion |
| `WriteAddressFromTimeCounter_04_00(b, u64 address, u64 at_start)` | the address | |
| `WriteAddressFromCounter_04_00(b, u64 address, u8 counter, u64 at_start)` | the address; counter 128 or more | |
| `WriteAddressFromCounterPair_04_00(b, u64 address, u8 counter, u64 at_start)` | the address; counter odd, or 128 or more | |
| `WriteCounter_04_00(b, u8 counter, u8 access, u64 value, u8 operation, u8 at_start)` | counter 128 or more; access; operation | the value is recorded cut to the field's width |
| `WaitOnAddress_04_00(b, u64 address, u64 reference, u8 compare, u8 flush)` | the address; compare; flush above 1 | flush is not recorded: Ariel runs commands in order |
| `WaitOnCounter_04_00(b, u8 counter, u8 access, u64 reference, u8 compare, u8 mask_op, u64 mask, u8 flush)` | access; compare; mask_op or flush above 1 | the counter is not bounded here; `mask_op` 0 means no mask, `mask` then ignored; flush not recorded |
| `Nop(b, u32 dwords)` | not 1 to 16 | the head counts as one; the other words keep what the memory held |
| `NopWithData(b, u32 dwords, const u32 *data)` | above 15 | the head, then the data; null data leaves those words as they were |
| `ConstructNop(b, s16 type, const void *payload, u32 bytes, const u32 *word)` | bytes above 60, or above 56 with a word | the head keeps the type's low 4 bits; then the word when given, the payload, zeros to a whole word. A null payload with bytes not 0: a named stop (no source gives a code) |
| `SetMarker(b, const char *text)`, `PushMarker(b, text)` | null b or text | |
| `SetMarkerWithColor(b, text, const u32 *color)` | also a null color | the colour by pointer |
| `PushMarkerWithColor(b, text, u32 color)` | null b or text | the colour by value (W, S) |
| `PopMarker(b)` | null b | |
| `ConstructMarker(b, u32 type, text, const u32 *color)` | any type but 1, 2, 3, 5, 6 | 1 set, 2 push, 3 pop (text and colour ignored), 5 and 6 the same as 1 and 2 with a colour, which must then be given |
| APR `MapBegin(b, u64 address, u64 size, s32 type, s32 protection)` | see below | sets flag bit 1 |
| APR `MapDirectBegin(b, u64 address, u64 offset, u64 size, s32 type, s32 protection)` | see below | sets flag bit 1 |
| APR `MapEnd(b)` | null b | EPERM when no map is open; clears flag bit 1. S answers EPERM for a null buffer |

Maps: address and size not 0; address, size and offset multiples of 0x4000; the range must not wrap nor
pass `0xF00000000000` (S); no protection bit outside `0x3F3` (A). A second begin before the end is
EPERM. An offset of 2^63 or more fits no field of the record: a named stop, after those checks. The
memory type is not recorded (the call trace has it). The worker stops by name on both begins (kept).

Marker text (S): the text and its terminator, zero padded to a word. A record is at most 64 bytes, so a
long text goes on in further records of the same number, each with the "continues" bit; the colour is
in the first one only. The kept length function gives the total words and the number of records, and
answers 0 for a text no record can hold: EINVAL.

Two stop messages are pinned by kept checks: they begin `sceAmprCommandBufferConstructNop: a null
payload` and `sceAmprAprCommandBufferMapDirectBegin: a direct memory offset` (`ariel_stop` adds `[stop]
`).

**Added 2026-12-22 (the review of the implementation).** `MapDirectBegin` with an offset of 2^63 or more,
its other arguments in range, answers EINVAL for a null buffer, EPERM while a map is open and EPERM with
no bound memory, like any other offset. It stops by name only when the call would be recorded.

## 4. The measures

`sceAmprMeasureCommandSize...` answers, as u64, the bytes the recording of the same arguments takes, or
`0x80020016` for arguments that recording refuses with EINVAL. W passes each measure the recording's
arguments, `at_start` included (rank 2), and no measure takes a buffer. A title sizes its memory with
them, so **a measure and its record must never differ**. No measure looks at `at_start`.

| Measure | Bytes (S) |
|---|---|
| `WriteAddress_04_00(address, value, at_start)` | 8 for a value below 4, 12 below 2^34, else 16 |
| `WriteAddressFromTimeCounter_04_00(address, at_start)` | 8 |
| `WriteAddressFromCounter_04_00(address, u8 counter, at_start)`, `...Pair_04_00` | 8 for counters 0 to 3, else 12; the pair refuses an odd counter; **neither refuses 128 or more** (S and A) |
| `WriteCounter_04_00(u8 counter, u8 access, u64 value, u8 operation, u8 at_start)` | on the value cut to its field: 4 for access 1, operation 0 and at most 0xFFF; 12 when it needs more than 32 bits; else 8 |
| `WaitOnAddress_04_00(address, reference, u8 compare, u8 flush)` | 8 for reference 0, 12 below 2^32, else 16 |
| `WaitOnCounter_04_00(u8 counter, u8 access, reference, u8 compare, u8 mask_op, mask, u8 flush)` | no mask: 4 for access 1 and a reference up to 0xFF, 8 below 2^32, else 12. Masked: 8 when reference and mask are below 0x10000, 12 when both are below 2^32, else 20 |
| `Nop(u32 dwords)`, `NopWithData(u32 dwords)` | 4 x dwords, 1 to 16, for both: the argument of the second counts the head (A5) |
| `SetMarker(text)`, `PushMarker(text)`, `...WithColor(text, u32 color)` | from the kept length function; both colours by value |
| `PopMarker()`, `ResetGatherScatterState()`, `MapEnd()` | 4 |
| `ReadFileGather(u64 size, u64 offset)` | 8 for an offset up to 0x3FFFF, else 12 |
| `ReadFileScatter(void *dst, u64 size)` | 12 |
| `ReadFileGatherScatter(void *dst, u64 size, u64 offset)` | 16, or 20 from an offset of 2^32 |
| `MapBegin(address, size, u32 type, u32 protection)` | 12 |
| `MapDirectBegin(address, offset, size, u32 type, u32 protection)` | 16 |

The prototypes in `test_files.c` are the exact C types.

## 5. The record numbers (`apr_cmd.h`)

`kernel_apr.c`'s decoder uses these twenty names in `case` labels, so they stay, as integer constant
expressions: `APR_OP_` followed by `NOP`, `READ_FILE`, `READ_FILE_GATHER`, `READ_FILE_SCATTER`,
`READ_FILE_GATHER_SCATTER`, `RESET_GATHER_SCATTER_STATE`, `WRITE_ADDRESS`,
`WRITE_ADDRESS_FROM_TIME_COUNTER`, `WRITE_ADDRESS_FROM_COUNTER`, `WRITE_ADDRESS_FROM_COUNTER_PAIR`,
`WRITE_COUNTER`, `WRITE_KERNEL_EVENT_QUEUE`, `WAIT_ON_ADDRESS`, `WAIT_ON_COUNTER`, `SET_MARKER`,
`PUSH_MARKER`, `POP_MARKER`, `MAP_BEGIN`, `MAP_DIRECT_BEGIN`, `MAP_END`.

The values are private to Ariel: distinct, 0 to 63 (six bits of the head). Number them your own way,
grouped by meaning, not in the order of an earlier version (A4); leaving 0 out makes zeroed memory an
unknown record, which the worker already stops on. No test holds a number (checked).

## 6. libkernel: paths to file ids (`kernel_apr.c`)

A title resolves paths once, then reads by id. The kept `resolve` turns one path into an id and a size
through the mounts `sceKernelOpen` uses; the same file always has the same id. The eight calls differ
in a prefix, the sizes, and whether they stop at a failure. Names begin with
`sceKernelAprResolveFilepaths`:

| Call | NID |
|---|---|
| `ToIds(const char **paths, u32 count, u32 *ids, u32 *error_index)` | `WT-5NKy42fw` |
| `ToIdsAndFileSizes(paths, count, ids, u64 *sizes, error_index)` | `gEpBkcwxUjw` |
| `WithPrefixToIds(const char *prefix, paths, count, ids, error_index)` | `i3HWvW35jao` |
| `WithPrefixToIdsAndFileSizes(prefix, paths, count, ids, sizes, error_index)` | `w5fcCG+t31g` |
| the same four names ending in `ForEach`, with `int *results` in the place of `error_index` | `eYAh2vlCY-U`, `QzB4O+bJQyA`, `VB-BtuIW8Xc`, `C+Khtbbx2g8` |

The last row's NIDs are in the order of the four rows above it; `nid_table.c` binds them.

What titles do (rank 2, the board's logs): they call `ToIdsAndFileSizes` and no other of the eight; no
failing path was logged. Everything about failures below comes from **A alone (rank 6), whose own note
says none of it was measured**; decision A1 lists where a second homebrew project differs.

- A null `prefix` (where taken), `paths` or `ids`: -1, errno 22. A null `sizes`: the same, except in
  `WithPrefixToIdsAndFileSizes`, which accepts it. `error_index` and `results` may be null.
- The four plain calls resolve in order and stop at the first path that fails: that id `0xFFFFFFFF`,
  that size 0, `*error_index` its index, -1, errno 2; later slots untouched. All resolved: 0,
  `error_index` untouched. A count of 0 is a success.
- The `ForEach` calls try every path: results 0 or `0x80020002`, a failed slot as above; they return
  how many resolved.
- A null element is a missing file. The prefix goes directly before the path, with nothing between
  (A2). A joined path too long for the buffer is a missing file; hold at least 2,047 characters.

Ariel's log, kept in use on the board: a line beginning `[apr] resolved` per successful call and one
beginning `[apr] resolve:` for a failed plain call, naming the whole path, its index and the count. The
wording after those words is yours. All eight use `ARIEL_CALL_HOT`.

`sceKernelAprGetFileSize(u32 id, u64 *size)` is kept, with one correction (A3).

## 7. Tests

`test_files.c`'s APR parts were judged Ariel's own and stay: they pin sizes, effects, most refusals,
the map rules and the stops. Add, in cases of your own:

- the order of section 2, pairwise: a bad argument with a null buffer; a bad argument inside a map; a
  completion write inside a map on a buffer with no memory; the Nop order against the general one;
- after every kind of refusal the object and memory unchanged, by comparing both whole;
- each range at its two edges: read size 2^32 and above, offset 2^40 - 1 and 2^40, a destination ending
  exactly at the limit and one past, the address bound and the next multiple of 8, protection `0x3F3`
  and one bit outside, a map ending at the limit;
- every size step of section 4 at both sides, measure and record together, including the measure of
  counter 128 (accepted) against its recording (refused);
- a colour's value in the first record of a split marker and the text rebuilt from all its records;
- the plain path calls with the failure first, last and absent; slots after the failure; null
  `error_index` and `results`; count 0; a null element; each null argument of each call; a joined path
  too long; the ids of the prefixed and plain forms equal.

**Real mutants**, built from the library by a macro (`-DAMPR_MUTATION=n`, `-DAPR_PATH_MUTATION=n`),
each required to fail: a measure one word short for one record; the map check before the argument
check; a completion write allowed in a map; the read flag not set by `ReadFile`;
`ResetGatherScatterState` leaving the flag; an unaligned address accepted; the value of `WriteCounter`
not cut; a split marker counted once; `MapEnd` leaving the map open; the plain path call going on after
a failure; `ForEach` returning the count asked; the prefix ignored.

Programs that link these files: `test_files`, `test_ksocket`, `test_libc_internal`, `test_net`, and
`ariel-run`.

## 8. To decide (recommendation first)

- **A1. The path calls' failure answers.** All rank 6, unmeasured. A homebrew bridge that runs on
  consoles (GPL-3.0, known only from A's note) answers instead: EFAULT for null arguments, a count of 0
  refused, every element checked before any is resolved, the failing slot not written, `*error_index` 0
  on success. **Recommend today's answers**: neither was measured, and no title in the logs reaches
  one. A title would notice only by a failing call.
- **A2. The prefix.** The same bridge puts a `/` between prefix and path when the prefix does not end
  in one. **Recommend joining as it is today.** A title that gives a prefix with no separator would
  then fail to find the file, and the `[apr] resolve:` line shows the joined path, so the first such
  title settles it. No title has been seen calling a prefixed form.
- **A3. `GetFileSize` of an unknown id.** Today errno 22. A payload on a PS5 11.60 got -1 with **errno
  45** for ids 0, `0x7FFFFFFF` and `0xFFFFFFFF`, whatever the output pointer, a valid buffer left
  unchanged (rank 4). **Recommend taking it**: errno 45, looked at before the pointer; a known id with
  a null pointer stays 22 (unmeasured). A title that compares errno would notice. Extend the kept check
  to the errno.
- **A4. New record numbers.** Invisible to titles. **Recommend renumbering**: the old values followed
  the other program's list. This replaces the approval in `kernel_apr.md` section 4 to keep them.
- **A5. Left for a step of its own (recommended): the sizes of the two oldest records.** `ReadFile`
  takes 32 bytes here; S and a second emulator say 20, or 24 from an offset of 2^32.
  `WriteKernelEventQueue` takes 24; S says 20. The measure of `ReadFile` takes four arguments in S and
  W, none in Ariel. A title that fills a buffer sized for the console would stop by name on "does not
  fit". S answers EBUSY there, Ariel stops. Also open: that `NopWithData`'s measure counts the head and
  its recording does not rests on S alone.

**Decided 2026-12-22 (the main session): A1-A5 as recommended.** What a decision leaves to a later step is
queued in `TODO.md`, not part of this lot.
