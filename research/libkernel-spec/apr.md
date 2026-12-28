# libkernel spec: APR (the PS5's file-read path) and libSceAmpr

Scope: the `sceKernelApr*` functions of libkernel and the `libSceAmpr` command buffers a title
records for them. On the PS5 a title resolves file paths to ids once, records reads (and other
commands) into a command buffer with libSceAmpr, and submits the buffer to the kernel, which runs
it asynchronously. Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: AnyPS5 commit `6c1efc7`
`core/libs/prx/libkernel/Apr/src/Apr.cpp` and `Apr/include/AprCommandBuffer.hpp` (GPL-2.0-only;
read, no code copied). Not in Kyty (a PS4 emulator; APR is the PS5's). Title A imports from
libkernel `sceKernelAprResolveFilepathsToIdsAndFileSizes`, `sceKernelAprSubmitCommandBufferAndGetResult`
and `sceKernelAprWaitCommandBuffer` (executable).

## File ids (implemented 2026-11-07, `system/libs/kernel_apr.c`, test `system/test_files.c`)

- A path goes through the same mounts as `sceKernelOpen` (`kernel_file.c`); it must name an existing
  regular file ("The files behind the ids" below says when it is open). Ids count from 0
  (`Apr.cpp:118-136`); the same file (device, inode)
  keeps its id, whatever spelling resolved it. The size is the file's size at resolve time.
- `ToIds`, `ToIdsAndFileSizes` and `WithPrefixToIds[AndFileSizes]` succeed only for the whole list.
  On a path that does not resolve they answer -1 with errno ENOENT, and the title learns which one:
  `*error_index` is its index, its id is 0xFFFFFFFF and its size 0; later paths are not looked at
  (`Apr.cpp:846-887`). A missing array of paths, ids or (where asked for) sizes is -1 / EINVAL. The
  `ForEach` calls go through the whole list: each path has its own result, 0 or 0x80020002, and the
  answer is how many resolved (`:144-160, 930-948`). `sceKernelAprGetFileSize(id, &size)`; an unknown
  id is EINVAL (AnyPS5 throws, `:136-140`).
- AnyPS5 answers -1 with errno, not a 0x8002xxxx code, for these calls: kept, as the only source.

## Command buffers (implemented 2026-11-07, `system/libs/ampr.c`, `apr_cmd.h`)

Title A imports five libSceAmpr functions (hash-confirmed C names): `sceAmprCommandBufferConstructor`,
`sceAmprCommandBufferSetBuffer`, `sceAmprCommandBufferReset`, `sceAmprAprCommandBufferConstructor`,
`sceAmprAprCommandBufferReadFile`.
- The object the title owns is 0x18 bytes: type u16, recording u16, offset u32, command count u32,
  bound size u32, base pointer (AnyPS5 `AprCommandBuffer.hpp:23-38`). After the
  generic constructor it is all zero; after the APR one its type is 1 and the two state words
  passed with it are 0 (`Export.cpp:386-392`). Both SetBuffer, which binds memory, and Reset leave
  an empty buffer (`:555-570`).
- ReadFile checks (AnyPS5 `Export.cpp:170-182`): size 1 byte to 4 GiB, offset below 2^40, destination
  below 0xF00000000000 and not run past by the size, else EINVAL; no bound memory EPERM.
- The records are private to the two system libraries (Ariel's choice, `apr_cmd.h`): a 32-bit head
  (opcode in bits 7:0, length in words in bits 15:8); ReadFile is 32 bytes (file id, destination,
  size, offset). The console's own record sizes are not known: a record that does not fit the
  memory the title bound stops the run naming the sizes, where AnyPS5 lets it succeed
  (`Export.cpp:44-89`). Title A binds 1 MiB (`20261107-173800-system`).

### The files behind the ids (2026-12-26)

An id is not a descriptor of the process: nothing in the sources gives the title one, and title I
resolves several thousand files. Until 2026-12-26 Ariel kept each file open; on the board (soft limit
1024) the 1024th open failed with EMFILE and the title was told "no such file".

- An id keeps what names its file: the Linux path, device, inode number and creation time (`statx`),
  the size at resolve time. The creation time tells a file from a later one that was given the same
  inode number. FAT and exFAT (a USB drive a title plays from) store no inode number, and Linux makes
  one up each time the file comes back to memory (`iunique`, `fs/fat/inode.c`, `fs/exfat/inode.c`):
  there the path, in any case, stands for it.
- What is compared must read the same after Linux drops the file from memory and reads it again. The
  size is not compared: a file that grew is the same file. The creation time, in Linux 6.18.62:

  | File system | Kept on the drive | Compared |
  |---|---|---|
  | ext4 | seconds and nanoseconds (`fs/ext4/ext4.h`, `ext4_encode_extra_time`); inodes of 128 bytes have none, and `statx` says so | whole |
  | btrfs | seconds and nanoseconds (`otime`, `fs/btrfs/inode.c`) | whole |
  | exFAT | steps of 10 ms (`fs/exfat/misc.c`, `exfat_set_entry_time`) | steps of 10 ms |
  | FAT | steps of 10 ms (`fs/fat/misc.c`, `fat_time_unix2fat`) | steps of 10 ms |

  This kernel also cuts exFAT's time in memory to 10 ms (`s_time_gran`, `fs/exfat/super.c`;
  `timestamp_truncate`, `fs/inode.c`). The time itself can still change on a reload:
  `exfat_add_entry` takes the entry's time before it searches the directory, `exfat_create` the one in
  memory after, and only a later write to the file puts that one on the drive
  (`fs/exfat/namei.c`). So an empty file on FAT or exFAT is known by its path alone; it has no content
  to take for another's. Not told apart there: a file replaced within the same 10 ms.
- A read or a stat by id opens the file when it is not open. At most 32 (Ariel's choice) are open at
  one time; one being read is never closed; files of `/app0` go before those of the writable mounts,
  then the one unused for longest. A resolve leaves no `/app0` file open. The open runs without APR's
  lock, so on a slow drive the other threads' resolves and size queries go on.
- **Cost**: a read of a file that is not open adds `open`, `statx` and the `close` of another. Measured
  in Docker with a warm cache, when each reopen also had an `fstatfs` (since removed: the resolve
  already knows the mount's kind): 59.9 us per 4 KiB read over 16 files, all open, and 71.5 us over
  1000 files, so 11.6 us per read that opens. There is no figure for a slow drive (USB, cold cache).
- **`/app0`** is read only: a file gone, or another one in its place, is a fault of the drive or
  of somebody outside the title, and the run stops naming the file.
- **Writable mounts**: a resolved file stays open while there is room, so an id goes on reading what it
  resolved after the title deletes or replaces the file, as before. Once more than 32 such files have
  been in use it may have been closed; then a file gone or replaced stops the run by name. What the
  console does is unknown (no source); the content of another file is never read for the first. A
  file renamed keeps its id when resolved by the new name, which the id then takes.
- With no descriptor left (EMFILE, ENFILE) APR closes one of its own and tries again; when it has none
  the run stops, naming the path and the cause. It is never ENOENT to the title.
- Test (`test_ampr`, "descriptors", "changed", "exfat"): 3000 files under a limit of 256. Controls:
  `APR_PATH_MUTATION` 8 (every file kept open), 9 (the file opened again not compared), 10 (a file in
  use closed), 11 (an id looked up with the raise not deferred: a handler that ends the thread leaves
  the lock held; test "handler"), 12 (the open under the lock; "slow open"), 13 (exFAT times compared
  as read; "exfat").

## Submission (implemented 2026-11-07, `system/libs/kernel_apr.c`)

- `sceKernelAprSubmitCommandBuffer[AndGetId|AndGetResult]`: the recorded bytes are copied and
  queued, and run asynchronously as the console's APR unit does, on a queue per priority (below; one
  queue until 2026-12-28). Ids count from 1 over all the queues; AndGetResult writes 0 to `*result`
  (`:917-923`).
- `sceKernelAprWaitCommandBuffer(id)` returns when that submission has run, at once for an id not
  issued (`:803-807, 925-928`). Submit and Wait are deferred sections for raised exceptions
  (`exceptions.md`), the wait opening the bracket.
- ReadFile: `pread` from the id's file; bytes past the end of the file read as zero
  (`Apr.cpp:200-201`). An unknown id, record or read error stops the run (AnyPS5 aborts).
- Test (`test_files`): two ReadFile records (one running past the end) submitted, waited, compared
  byte for byte; control: the data at the wrong offset is seen as wrong. On the board
  (`20261107-174007-system`): title A reads two JSON files this way, priority 3, one ReadFile each.

### A queue per priority (2026-12-28)

- **Ariel:** each priority value has a queue and a worker thread, made at its first submission.
  Buffers of one priority run in submission order; those of different priorities run at the same
  time. A wait for an id ends when that submission has run, whatever the others do. A wait command
  holds the later buffers of its own priority only. The counters are shared by the workers: a change,
  and the read of a pair, is one step.
- **What title D shows** (read statically): its one read routine submits an urgent read with priority
  1 and waits for it at once, and every other read with priority 3 without waiting. With one queue
  the urgent read waited for every background read submitted before it.
- **Sources:** the title's use above; in AnyPS5 only submissions of the same priority wait for each
  other (`Apr.cpp:714-801`, a fact read there, no code taken). No console source.
- **The bound:** a queue takes 256 buffers (`APR_QUEUE_MAX`, Ariel's choice, no console source); the
  next submission waits for room, unless a wait command holds the queue. Why: title D has 1024 places
  for reads it has not collected. An urgent read looks for a free one in a loop, on the threads that
  also collect. With queues and no bound, from a hard disk, the background reads took all 1024 and
  the loading stopped (board, 2026-12-28, 2 runs of 2, still so after 2 to 8 minutes; read in the title's memory: 0 free,
  1024 done and not collected). With the one queue the places ran out once too, and it got out.
  The bound slows the threads that start reads, which is meant to make the title's own deadlock
  unlikely. It does not count reads done and not collected, so the deadlock stays possible. Room is
  not given in the order of arrival: a later submission can take it first.
- **Exceptions:** a thread that waits for room or for an id runs its raised handler with the queues
  unlocked (before 2026-12-28 the wait for an id could run it with them locked).
- **Not known:** the priority values the console accepts (Ariel takes any), and which of two
  priorities the console serves first when both need the disk: here Linux decides, and nothing makes
  a lower number faster than a higher one.
- **Also changed:** two priorities that trigger the same event now do so in either order, and the
  later one's data stays. A worker takes the CPU mask of the thread that first submits its priority
  (as the one worker did); title D gives its threads every CPU.
- **Test:** `test_ampr`, "queues": an urgent buffer runs with another priority's held before it; the
  same priority keeps its order; a wait for the held buffer goes on after a later one ended; one
  priority satisfies another's wait; no counter change lost, no pair torn, between two workers;
  a wait for a buffer behind another returns with its own run, not before. "many": 1,200 reads over
  3,000 files from four priorities at once. A full
  queue makes the next submission wait, a held one does not, nor one whose hold begins later
  ("full"). Controls `APR_QUEUE_MUTATION` 1 to 11.

## Lot 6: the rest of title C's libSceAmpr (implemented 2026-11-10, `ampr.c`, `kernel_apr.c`)

Title C imports eight more (hash-confirmed C names), each called through a one-instruction
wrapper of its own (the `sce::Ampr` C++ class, eboot.bin 0x6884230-0x68842df):
- `sceAmprCommandBufferDestructor(b)` and `sceAmprAprCommandBufferDestructor(b, &gather, &scatter)`
  (the wrapper passes `this + 0x18` and `this + 0x20`, as the constructor gets them): Ariel holds
  nothing to release; both answer 0 (`Export.cpp:395-400, 503-506`).
- `sceAmprCommandBufferClearBuffer(b)` unbinds the memory and returns its base (`:456-464`).
- `sceAmprCommandBufferGetSize(b)` (0 for a null buffer) and `GetCurrentOffset(b)` (`:512-522`).
  Title C computes its free space as size - offset and compares it with what it needs before
  recording (call at 0x2ab94).
- `sceAmprMeasureCommandSizeReadFile()` and
  `sceAmprMeasureCommandSizeWriteKernelEventQueue_04_00(eq, ident, data)` answer the size of Ariel's own record (32 and 24 bytes), not AnyPS5's (40 and
  40, `AprCommandBuffer.hpp`): the free-space check above runs against them, so the measure and
  the record must agree. The console's sizes are still unknown; a title that hard-codes them
  instead of measuring would size its memory for them, which the stop on overflow names.
- `sceAmprCommandBufferWriteKernelEventQueue_04_00(b, eq, ident, data, at_start)`: a null queue is
  EINVAL (`:294-298`); the record (head, ident, queue, data; 24 bytes, opcode 6 as AnyPS5's
  numbering) is run by the APR worker in its place in the buffer: it triggers the queue's
  `(ident, EVFILT_AMPR)` event with `data` as the kevent's data (`Apr.cpp:663-667`). Title C
  passes `at_start` 0 (wrapper at 0x6884280 clears r8) and registers idents 0x7501-0x7503 with
  `sceKernelAddAmprEvent` (calls at 0x2a7c0-0x2a814). In AnyPS5 `at_start` makes no difference;
  Ariel stops the run on a non-zero one, until a title shows what it means.
- Deviation: in AnyPS5 a title that waits late still receives every trigger of an AMPR event
  (`Equeue.cpp:853-862`); in Ariel it receives the latest, as a second trigger before the wait
  replaces the data (FreeBSD's EV_CLEAR coalescing). The worker prints `[apr] event N: triggered
  again before the title waited` when it happens, so the board run shows whether a title needs the
  list. A trigger on an event the title has not registered prints a line too (AnyPS5 ignores it).
- Test (`test_files`, 275): the two measures equal the offset after one record of each; the event
  is not there before the submit, is there after the wait with ident, filter -25, the record's
  data and the registration's udata, after the read that precedes it in the buffer; it is
  cleared once reported; ClearBuffer returns the memory and leaves none bound (EPERM after).
  Control: the event's data compared with the udata is seen as wrong. Not run on the board yet.

## Lot 7: title D's libSceAmpr (2026-11-22, `ampr.c`, `apr_cmd.h`, `kernel_apr.c`)

Title D imports 60 libSceAmpr functions, 47 of them new to Ariel (hash-confirmed C names, in
`nid_names.tsv`); all 60 are supplied now. It stopped at `sceAmprCommandBufferWriteAddress_04_00`: its first buffer binds
0x100 bytes and records a ReadFile, value 2 written on completion, then a kernel event
(eboot.bin 0x2baa8d9-0x2baa940), and submits it.

Three sources, cited below as:
- **A**: AnyPS5 `6c1efc7`, `core/libs/prx/libSceAmpr/Export.cpp`, `libkernel/Apr/src/Apr.cpp`,
  `Apr/include/AprCommandBuffer.hpp`, `docs/dev/debt/libSceAmpr.md` (level 3).
- **S**: the stand-in module of title D's dump for libSceAmpr (level 4: a third-party stand-in,
  not the console's library; read statically, never loaded; 118 exports, all named by hash).
- **W**: the `sce::Ampr` wrappers linked into title D itself (eboot.bin 0xd0-0xac0, one per
  function): they show each call's arguments as the SDK passes them.

### What is followed where the sources differ

- **Sizes: S.** A's records have one size per command, and its own note says they are larger than
  the console's (`debt/libSceAmpr.md:14`). S's sizes depend on the arguments and are the ones a
  title's memory was sized for: S takes the console library's place under titles that bind a fixed
  size (title D: 0x100 bytes). `debt/libSceAmpr.md:11` reports the same 0x14 / 0x18 for ReadFile
  from a third emulator. So every record of this lot has S's size, and its measure answers it. The
  bytes inside stay Ariel's own (`apr_cmd.h`): S's encoder was read for the sizes and the fields
  each command carries, not bit by bit.
- **Measure signatures: W and S.** A's measures of the `_04_00` writes and waits take the
  address at most, or nothing (`Export.cpp:695-732`). W passes each measure the recording call's
  arguments and then the at_start flag (0x800-0x9d5, e.g. `WriteAddress(address, value, 0 or 1)`);
  S reads the arguments and not the flag.
- **Checks and what runs: A**, plus S's upper bound on an address (0xEFFFFFFFFFF8), which the
  record's packing needs. S agrees with A on the checks of this lot except where listed below.
- **The object: A.** Both keep type, recording flags (bit 0 a read was recorded, bit 1 inside a
  map; S tests the same bits of the byte at +2), offset, command count, size, base at the same
  offsets. `GetType`: A answers the 16-bit type, 1 after the APR constructor
  (`Export.cpp:389, 524-526`); S reads 32 bits at +0 (the flags with it) and its APR constructor
  does not touch the object, so it answers 0 for a fresh APR buffer. A is followed.

### Existing records against the two sources (not changed in this lot)

| Record | Ariel | A | S |
|---|---|---|---|
| ReadFile | 32 | 40 | 20, or 24 with an offset of 2^32 or more |
| WriteKernelEventQueue | 24 | 40 | 20 |

The sources disagree, so lots 1 and 6 stand: Ariel's two records are larger than S's, and a title
that sizes a buffer for the console's records and fills it stops the run on the record that does
not fit (the message names the sizes). Title D's first buffer needs 32 + 8 + 24 = 64 of its 0x100
bytes. Also unlike Ariel and A, S's `sceAmprMeasureCommandSizeReadFile` takes
`(file id, destination, size, offset)` and answers EINVAL for a bad range, and W's wrapper passes
arguments through to it (0xa00); Ariel's takes none.

S differs from A, and from Ariel, on calls of the earlier lots too; none is changed: the
constructor answers 0 for a null buffer (A: EINVAL); Reset answers EPERM for a null buffer or no
bound memory (A: EINVAL, 0); SetBuffer answers EINVAL for null memory, memory off 4 bytes or a
size not 4 to 64 MiB in multiples of 4, EBUSY when memory is already bound, and keeps the offset
(A: binds anything, empties); ClearBuffer keeps the offset; a record that does not fit is EBUSY
(A grows the buffer; Ariel stops the run).

### The functions

`b` is the buffer; EINVAL = 0x80020016, EPERM = 0x80020001. Unless said otherwise the order of the
checks is A's: the arguments (EINVAL), then, for a write on completion, an open map (EPERM), then a
null buffer (EINVAL), then no bound memory (EPERM). A measure answers 0x80020016 (as a 64-bit
value) for the arguments its recording call refuses, else the size in the table.
"a valid address": not null, a multiple of 8 (`Export.cpp:152-154`), at most 0xEFFFFFFFFFF8 (S).

- `GetType(b)`, `GetBufferBaseAddress(b)`, `GetNumCommands(b)`: read the field
  (`Export.cpp:508-526`).
- `WriteAddress_04_00(b, address, value, at_start)`: a valid address. A checks nothing here and
  records the last argument as flags it then refuses to run (`Export.cpp:605-612`,
  `Apr.cpp:191-194`); the checks are those of A's `WriteAddressOnCompletion` (`:326-330`), which S
  applies to this call, and W passes 0 or 1 as the last argument (0x210, 0x2b0). Runs: stores the
  64-bit value (`Apr.cpp:191-194`).
- `WriteAddressFromTimeCounter_04_00(b, address, at_start)` (`:300-304, 601-603`): stores
  `sceKernelGetProcessTimeCounter()` (`Apr.cpp:669-673`).
- `WriteAddressFromCounter_04_00(b, address, counter, at_start)` (`:306-310`): a counter below
  128; stores the counter, zero extended (`Apr.cpp:674-681`).
  `WriteAddressFromCounterPair_04_00` (`:312-316`): an even counter below 128; stores
  counter | counter + 1 << 32.
- `WriteCounter_04_00(b, counter, access, value, operation, at_start)` (`:164-166, 614-618`): a
  counter below 128, an access below 8, an operation below 5. The 256 counters are 32 bits each,
  process wide (`Apr.cpp:196-201`). The access names the field: 0 the counter and the next as 64
  bits, 1 its 32 bits, 2-3 its low and high half, 4-7 its bytes (`:209-216`). The operation: 0
  store, 1 or, 2 and with the complement, 3 exclusive or, 4 add, the result cut to the field
  (`:228-253`). The value is recorded cut to the field, which changes no result.
- `WaitOnAddress_04_00(b, address, reference, compare, flush)` (`:582-585`): a valid address,
  compare up to 6, flush 0 or 1. flush has no effect: commands run in order
  (`debt/libSceAmpr.md:12`). Runs: holds the buffer until the 64 bits meet the compare
  (`Apr.cpp:649-662`): 0 equal, 1 above, 2 below, 3 not equal, 4 at or after the reference on a
  wrapping count (value - reference below 2^63), 5 greater and 6 less as signed (`:255-267`).
- `WaitOnCounter_04_00(b, counter, access, reference, compare, mask_op, mask, flush)`
  (`:160-162, 587-591`): an access below 8, compare up to 6, mask_op and flush 0 or 1; the counter
  is not bounded by either source. With mask_op 0 the mask is all ones. Runs: the field and the
  reference are masked and shifted so the field's top bit is bit 63, then compared as above.
- `Nop(b, dwords)` (`:528-533`): a null buffer EINVAL, no memory EPERM, then 1 to 16 words, the
  head one of them (S checks the count first; A's order is from a console, its note at
  `debt/libSceAmpr.md:14`). `NopWithData(b, dwords, data)` (`:535-540`): 0 to 15 words of data
  after the head. `ConstructNop(b, type, payload, bytes, word)` (`:477-494`): up to 60 bytes of
  payload, 56 with a word; the head keeps the type's low 4 bits, then the word, the payload, zero
  padding. A null payload with a length: A throws, no source gives a code, the run stops by name.
- `SetMarker(b, text)`, `SetMarkerWithColor(b, text, &color)`, `PushMarker(b, text)`,
  `PushMarkerWithColor(b, text, color)`, `PopMarker(b)`, `ConstructMarker(b, type, text, &color)`
  with type 1 set, 2 push, 3 pop, 5 and 6 with a colour (`:220-235, 466-475, 542-580`): a null
  text, or a null colour where one is taken, is EINVAL. The colour goes by pointer to the set and
  by value to the push in A, S and W (0x390). A drops the colour; S's record is 4 bytes longer
  with one, and Ariel keeps it there. A text of 60 bytes or more (56 with a colour) takes more
  than one record in S, each counted as a command; Ariel records and counts them the same way.
  The run skips markers (`Apr.cpp:598-601`).
- `ReadFileGather(b, &gather, &scatter, size, offset)` (`:425-434`), `ReadFileScatter(.., dst,
  size)` (`:443-448`), `ReadFileGatherScatter(.., dst, size, offset)` (`:436-441`): ReadFile's
  range checks, then EINVAL unless a read was recorded since the constructor or the last
  `ResetGatherScatterState` (the recording flag, `:186, 189, 429`; lot 7 makes ReadFile set it).
  Runs (`Apr.cpp:548-564`): the file of the read before; gather reads to where that read's
  destination ended, scatter from where it ended in the file. With no read before it in the run,
  the run stops (A aborts). `ResetGatherScatterState(b, &gather, &scatter)` (`:450-454`; the two
  state words as W passes them, 0x500) clears the flag and, in the run, forgets the read.
- `MapBegin(b, address, size, type, protection)`, `MapDirectBegin(b, address, offset, size, type,
  protection)` (`:286-292, 402-408`): address and size not 0, on the 16 KiB grid (the offset too),
  not wrapping, protection within 0x3F3 (`AprCommandBuffer.hpp:215-226`), the range within
  0xF00000000000 (S); a second begin before the end is EPERM. `MapEnd(b)` (`:410-416`): EPERM
  outside a map (S answers EPERM for a null buffer too; A's EINVAL is kept). Between the two, a
  write on completion is EPERM and one at_start is accepted (`:296-316`; lot 7 adds the check to
  `WriteKernelEventQueue_04_00`). S also passes the range to a function of its own before
  recording, not followed.

### Sizes (bytes)

| Record | Ariel = S | A |
|---|---|---|
| WriteAddress | 8 (value below 4), 12 (below 2^34), 16 | 32 |
| WriteAddressFromTimeCounter | 8 | 24 |
| WriteAddressFromCounter, ...Pair | 8 (counter 0 to 3), 12 | 24 |
| WriteCounter | 4 (access 1, store, value up to 0xFFF), 8, 12 (the value cut to its field needs more than 32 bits) | 24 |
| WaitOnAddress | 8 (reference 0), 12 (below 2^32), 16 | 40 |
| WaitOnCounter, no mask | 4 (access 1, reference up to 0xFF), 8 (below 2^32), 12 | 40 |
| WaitOnCounter, mask | 8 (reference and mask below 0x10000), 12 (both below 2^32), 20 | 40 |
| Nop(n), NopWithData measured for n | 4 n | 4 n |
| ConstructNop | 4 + 4 with a word + the payload rounded up to 4 | the same |
| SetMarker, PushMarker | 4 + 4 with a colour + (length + 4 rounded down to 4); from 60 bytes of text (56 with a colour): 64, then 64 per 60 further bytes, then 4 + the rest and its terminator rounded up to 4 | 8 + (length + 8 rounded down to 8) |
| PopMarker | 4 | 8 |
| ReadFileGather | 8 (offset up to 0x3FFFF), 12 | 12 |
| ReadFileScatter | 12 | 40 |
| ReadFileGatherScatter | 16, 20 (offset of 2^32 or more) | 40 |
| ResetGatherScatterState | 4 | 8 |
| MapBegin | 12 | 40 |
| MapDirectBegin | 16 | 40 |
| MapEnd | 4 | 8 |

### at_start, and what stops the run by name

- W's wrappers come in pairs: one passes 0 as the last argument of a `_04_00` write ("on
  completion"), one passes 1 ("at start"). A runs every command in its place and ignores the flag
  (`debt/libSceAmpr.md:14`), except for WriteAddress, where a non-zero flag aborts. S records it.
  No source says what running "at start" does differently, so Ariel records the flag, runs a 0
  in place, and the worker stops the run on a 1, naming the command.
  `WriteKernelEventQueue_04_00` still stops when recording a 1 (lot 6).
- MapBegin and MapDirectBegin are recorded (address and size in pages; the 12 and 16 bytes do not
  hold the memory type and protection, which the call trace has) and the worker stops the run on
  them: A maps direct memory from its AMM pool into its AMM address range (`Apr.cpp:480-505`),
  and Ariel has neither yet (no `sceAmprAmm*`).
- `ConstructNop` with a null payload and a length; `MapDirectBegin` with an offset of 2^63 or
  more (no place in the record); a record that does not fit the bound memory (lot 1).

### Deviations

- One queue for every priority, until 2026-12-28 ("A queue per priority"). A wait that lasts a second
  prints `[apr] WaitOn... unsatisfied after 1 s`.
- The record head changed: opcode in bits 5:0, length in words in bits 10:6, 21 bits of the
  record's own above (`apr_cmd.h`); the 4- and 8-byte records need them. ReadFile's and
  WriteKernelEventQueue's bytes change with it, their sizes do not.

### What the stand-in module shows

Statistics and conclusions only. 118 exports, all `sceAmpr*`: the 60 title D imports are among them.
For the 20 kinds of command of this lot, the size a `sceAmprMeasureCommandSize*` export answers and
the size recorded are the same; the table above has them. The object's fields are where A has them,
and nothing else holds what was recorded. How it runs a buffer (through libkernel: its imports have
the `sceKernelApr*` calls, AIO, event queues and direct memory mapping) was not read: what a command
does when run is A's alone. The `ampr_emu.index` file next to it (magic `AMPRIDX3`) is an index of
the package's files, not read by Ariel.

### Test

`test_files`, 517 expectations (338 before the lot), board-free: every size above against the
measure and against the offset the record moves; title D's buffer (40 of 0x100 bytes; the file's
bytes, then the value); a buffer of 44 records as a program, every effect checked after the run
(counter operations and fields, the pair, the three WriteAddress sizes, the time counter, ten
waits found satisfied in each form of the record, markers and Nops skipped); three waits that
hold the run until the test changes the memory (equal, signed greater, wrapping at-or-after);
gather and scatter reads byte for byte and their EINVAL without a read; the map's EPERM rules;
the argument checks; the five stops by name, each in a run of its own (`./test_files apr-...`).
Controls, each seen to fail: the written value compared with the read's size; WriteAddress
measured as A's 32 bytes; the pair read as one counter; the scatter read from offset 0; a write
on completion reported as a stop. Not run on the board yet.

## Title F: the AMM command buffer (2026-12-02, `ampr.c`, `apr_cmd.h`, `kernel_apr.c`)

Title F imports two libSceAmpr functions Ariel lacked, `sceAmprAmmCommandBufferConstructor`
(`EDq5bqCqYpA`) and `sceAmprAmmCommandBufferDestructor` (`pvUFDOHilnE`), hash-confirmed by
`check_nids.py`. It imports no other `sceAmprAmm*` function and no AMM submission
(`sceAmprAmmSubmitCommandBuffer*`): Ariel binds none of them and none is in title F's unbound list
of 2026-12-02, so title F constructs and destroys AMM buffers but records no AMM command into one.

Sources: **A** is AnyPS5 `1891347` here (`core/libs/prx/libSceAmpr/Export.cpp`,
`core/libs/prx/libkernel/Apr/include/AprCommandBuffer.hpp`, `docs/dev/debt/libSceAmpr.md`); **S**
is the same stand-in module as in lot 7 (exports at 0x2b0a0, 0x28a bytes, and 0x2b330, 0xc6 bytes).

- **What an AMM buffer is.** The same 0x18-byte object as every command buffer. In neither source
  does the constructor change a byte the title can read (A `Export.cpp:893-897` and its note,
  `debt/libSceAmpr.md:5`; S answers 0 and only remembers the object's address, up to 8192 of them,
  and looks it up when a command is recorded). Neither gives an AMM buffer a type of its own; A
  knows types 0 (generic) and 1 (APR) (`AprCommandBuffer.hpp:12-15`). **Assumed, not sourced:** that
  the console's `sce::Ampr::AmmCommandBuffer` runs the generic constructor first, so that an AMM
  buffer reads as a generic one (type 0, all fields 0; `sceAmprCommandBufferGetType` answers 0 in
  both sources for such an object). Title F's own code does run it first: its one AMM constructor
  call (a tail jump at va 0x3ed1c7, in the wrapper at 0x3ed1b0) is preceded by
  `sceAmprCommandBufferConstructor` on the same object (0x3ed1b9, via 0x3ed060), and its destructor
  wrapper (0x3ed1d0) calls the AMM destructor, then the generic one; the console's AMM constructor
  could still set another type. The test's "generic, then AMM" sequence rests on this assumption.
- **The destructor** answers 0, null included (A `:900-903`); in S the address is then forgotten.
- **Ariel** keeps a set of the live addresses in `ampr.c` (8192, the stand-in's size), writes nothing
  to the object, and answers as above. A null object makes the constructor answer EINVAL
  (0x80020016, A `:894`); S answers 0. A is followed, as for the generic and APR constructors.
- **Named stops.** An AMM buffer submitted to APR (`sceKernelAprSubmitCommandBuffer*`) stops the run
  by name: A runs it like any other, whatever the buffer's type (`Apr.cpp:1141-1148`, `:1162`), but
  no source says what the console does with an AMM one. An 8193rd AMM buffer alive at once stops the
  constructor by name. S goes on answering 0 there, but no longer remembers addresses (what follows
  from that was not traced). The 8192 is S's size (evidence level 4, a stand-in, not Sony's module)
  and sets only this stop's threshold.

Deviations: a null object makes the constructor answer EINVAL (A) where S answers 0; A's debt
file lists the null answer of the sibling constructors as unconfirmed too. An 8193rd live AMM
buffer stops the run where S keeps answering 0. Both are recorded in `docs/PS5-ALIGNMENT.md`.
Uncertain: what the console's AMM constructor does (A calls it a silent stub, S is a stand-in),
and what title F does with the buffer after constructing it.

Test: `test_files`, 599 expectations (580 before): the 24 bytes left as they were (a pattern) by
the constructor and the destructor; the console's sequence gives 24 zero bytes and type 0; the set
(member after construction, not after destruction, constructed twice and destroyed once, another
object not a member, destroying a stranger 0); null EINVAL / 0; the two stops, each in a run of
its own (`./test_files apr-amm`, `apr-amm-full`). Controls, each seen to fail: the object compared
with a zeroed one (what the generic constructor would leave); the same buffer with its AMM
destructor run before the submit, which must run to its end (target 1) instead of stopping.

## Title F: sceKernelDeleteAmprEvent (2026-12-02, `kernel_equeue.c`)

- **NID** `bMmid3pfyjo` (shadPS4 4788f0b `aerolib.inl`), hash confirmed by `check_nids.py`.
  `int sceKernelDeleteAmprEvent(SceKernelEqueue eq, int id)`.
- **Sources**: AnyPS5 1891347 `Equeue/Equeue.cpp:963-970`: the event with that id and the filter
  EVFILT_AMPR (-25) leaves the queue. The answer is always 0, also when there was nothing to
  delete: no such event, a null queue, a queue that is not live. `sceKernelDeleteAmprSystemEvent`
  behaves the same (`:972-974`). Not in Kyty; a stub in shadPS4. Nothing measured.
- **Ariel**: `ariel_equeue_remove(eq, id, EVFILT_AMPR)` for a non-null queue, its result
  ignored; 0 always. Another filter's event of the same id is left alone.
- **Title F's call**: one, va 0x777a9e0: queue from a global (0x10055800), id 0x123; the result
  is ignored and `sceKernelDeleteEqueue` on the same queue follows (a teardown). Title F does not
  import `sceKernelAddAmprEvent` (its import list, 2026-12-02); which code adds the AMPR events it
  deletes is open.
- **Test**: `test_kbatch2`: with AMPR events 7 and 8 and a user event 7 in one queue, the delete of
  AMPR 7 answers 0, AMPR 7 is gone, user 7 and AMPR 8 stay; an id with no event, a null queue, a
  queue that is not live and a deleted queue answer 0. Controls: a delete returning the remove's
  result (as DeleteUserEvent does), 4 faults; a delete of the user filter, 2 faults.
- **Open**: AnyPS5 1891347's debt (`docs/dev/debt/libkernel.md:191`) records that a PS5 12.40 answers
  EBADF (0x80020009) to `sceKernelAddAmprEvent` when the queue is null or does not exist, where
  Ariel's AddAmprEvent (from an older AnyPS5) answers 0; whether the delete also answers EBADF there
  is not measured. Left for the next change to AddAmprEvent.
