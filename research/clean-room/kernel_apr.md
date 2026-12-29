# kernel_apr.c (libkernel APR: counters, waits, gather and scatter reads): clean-room specification

**Since 2026-12-28 there is a worker per priority and the counters have a lock**: where this file says
"one worker" (sections 2, 2.2 and 3) it describes 2026-12-20 (`research/libkernel-spec/apr.md`, "A queue
per priority").

Status: written 2026-12-20, step 1 of the clean-room rewrite (`research/clean-room/README.md`).
Scope: the counter store, the counter reads and writes, the wait engine and the continuation of
gather and scatter reads in `system/libs/kernel_apr.c`, which the audit of 2026-12-08 found copied
from AnyPS5. The rest of the file (path resolution, submission, the worker, the record dispatcher
`run`, ReadFile, the event-queue write) is Ariel's own and stays. This file is the whole input of
the implementer of step 2 for the cut part.

## 0. Rules for the implementer

- Read this file, the rest of `system/libs/kernel_apr.c`, `system/libs/apr_cmd.h`,
  `system/libs/ampr.c` (the recording side: it shows what each record carries),
  `system/libs/process.h`, `system/test_files.c` (the APR and lot 7 parts), `system/Makefile`,
  `research/libkernel-spec/apr.md` sections "The functions" and "Test" of lot 7, and POSIX / Linux
  manual pages for threads, atomics and sleeping.
- Do **not** read `private/references/` (AnyPS5, Kyty, shadPS4, prosper), the removed
  definitions, their git history (`git log -p`, `git show`, `git blame` of those lines), or
  `private/license-audit-20261208/`. Do not use the line numbers into AnyPS5's `Apr.cpp` that
  `apr.md` and the comments of `kernel_apr.c` cite: they point at the code this step replaces.
- Run the cut (section 1) without opening the old bodies, then write from this file. Facts cited to
  AnyPS5 are restated here as facts about the console's interface (rank 6, `docs/PS5-ALIGNMENT.md`);
  where this file says **implementer's choice**, choose your own way.
- **No hand deletion.** The command below is the whole cut; do not delete or open anything else
  of the old code by hand.

## 1. The cut list

```
python -I tools/clean_room_cut.py system/libs/kernel_apr.c field field_mask read_counter run_write_counter wait_holds run_wait run_read_from counter g_counters g_counter_writes struct:apr_cursor --spec research/clean-room/kernel_apr.md
```

Run on a copy of `main` at the 2026-12-20 commit: exit 0, 11 cuts, 104 lines. `counter`, `g_counters` and
`g_counter_writes` are the store the copied engine works on (rated with it by the audit's
"constants that are A's own: 256 counters"); `counter` is also called by `run` (below).
`struct:apr_cursor` is the private state of the copied gather and scatter code (the audit: "same
struct fields"); `run` refers to it in three places (its local, its reset, its calls), which the
implementer replaces. Looked at around the cuts: they form one block between the prototype of
`sceKernelGetProcessTimeCounter` and the kept `stop_at_start`; nothing of the old engine is left
beside them. The file's header comment (kept) states lot 7's behaviour in prose with AnyPS5 line
numbers; use this spec, not those numbers.

## 2. What runs, as the title observes it

The title records commands with libSceAmpr (`ampr.c`) and submits the buffer
(`sceKernelAprSubmitCommandBuffer*`); Ariel's one worker thread runs each buffer's records in
order, one buffer after another in submission order (kept code). The record bytes are Ariel's own
format (`apr_cmd.h`); what each command does is the interface below. Sources: `apr.md` lot 7
"The functions": A = AnyPS5 (rank 6), S = the stand-in module shipped in title D's dump, read in
disassembly (it checks and measures, it was not read for how commands run). Nothing here was
measured on a PS5.

### 2.1 The counters

- A process-wide set of 32-bit counters, all zero when the process starts, shared by every buffer
  and every submission (A). The API names a counter with a `uint8_t` (`ampr.c` signatures):
  `WriteCounter`, `WriteAddressFromCounter` and its pair accept counters below 128 (A and S),
  `WaitOnCounter` does not bound it (neither source does). How many counters exist is in section 4.
- **The field an access names** (`WriteCounter`, `WaitOnCounter`, access 0..7; A):
  access 0: counter k as the low 32 bits and counter k + 1 as the high 32 bits of one 64-bit value;
  1: counter k's 32 bits; 2: its low 16 bits; 3: its high 16 bits; 4, 5, 6, 7: its byte 0, 1, 2, 3
  (byte 0 the least significant). Writing a field changes only that field's bits.
- **WriteCounter(counter, access, value, operation)**: when the record is reached, the field's new
  value is computed from its current value and `value`, then cut to the field's width:
  operation 0 store `value`; 1 OR; 2 AND with the complement of `value`; 3 exclusive OR; 4 add
  (wrapping at the field's width) (A). `value` is recorded already cut to the field (`ampr.c`),
  which changes no result. Several WriteCounter records of one buffer apply in order. The test's
  numbers (`test_files` lot 7 "counter 2 after or, and-not, xor, add, half, byte" = 0xAACD0100)
  pin this.
- **WriteAddressFromCounter(address, counter)**: stores counter k, zero extended, as a 64-bit value
  at `address`; **...Pair**: stores counter k | counter k + 1 << 32 (A; `test_files` "counter 5
  into an address", "counters 2 and 3 as a pair").
- The dispatcher `run` (kept) decodes each record and calls, today: the counter's 32-bit value
  (`counter(k)`) for the two address writes; and, for WriteCounter, the counter index, access,
  operation and 64-bit value (a one-word record means access 1, store, a 12-bit value). The
  implementer may rewrite those call lines in `run` to call their own functions; the decoding
  around them stays.

### 2.2 The waits

- **WaitOnAddress(address, reference, compare)**: the run does not go past the record until the
  64-bit value at `address` satisfies the compare against `reference` (A). The title's memory is
  read as it changes (another thread of the title, or the GPU, may write it): the run must see a
  value written after the wait began.
- **WaitOnCounter(counter, access, reference, compare, mask)**: the same, on the counter field the
  access names; with a mask (`mask_op` 1) both the field's value and `reference` are ANDed with
  the mask first; without, the mask is all ones (A).
- **The compares** (A; `test_files` lot 7 checks each in the three forms below and ten in the
  program): 0 equal; 1 above (unsigned); 2 below (unsigned); 3 not equal; 4 "at or after" on a
  wrapping count: holds when (value - reference), taken modulo 2^width, is below 2^(width - 1);
  5 greater and 6 less, both as **signed** numbers of the field's width (the field's top bit is
  its sign). `width` is 64 for an address and for access 0, else the field's 8, 16 or 32 bits;
  the value and the reference are compared at that width after the mask.
- Facts the test pins: a wait on an address holds the run while the value is not 5 and lets it
  go on once it is ("equal"); -1 is not greater than 1 as signed and 2 is ("greater"); a count
  0x20 behind the reference on a wrapping 64-bit count does not satisfy "at or after" and the
  reference itself does (`test_files` "l7 wait: ..."). A wait must notice a change well within
  2 s (the test's limit, `becomes`: 2,000 polls of 1 ms); the test sleeps 30 ms and expects the
  run still held.
- While a wait holds, the whole APR queue waits behind it (one worker: Ariel's own model, header
  comment of `kernel_apr.c`). Since 2026-12-28 only the later
  buffers of its priority do.
- **Ariel's diagnostic (keep an equivalent):** a wait still unsatisfied after about one second
  prints one line naming the wait (address or counter, compare) and that the queue waits behind
  it; printed once per wait, the wait continues.
- **How** a wait notices the change (polling period, futex, any other) is the **implementer's
  choice**; the old period is AnyPS5's tuning constant and is not a requirement.
- `run` (kept) decodes and calls, today, for WaitOnAddress: the address, compare, the 64-bit
  reference, an all-ones mask; for WaitOnCounter: counter index, access, compare, reference, mask
  (a one-word record: access 1, an 8-bit reference, no mask). Same freedom as in 2.1.

### 2.3 Gather and scatter reads

- **ReadFile(file, destination, size, offset)** (kept: `run_read`): reads `size` bytes of the file
  at `offset` into `destination`; bytes past the file's end read as zero.
- After a ReadFile, or after a gather or scatter read, the run remembers **the read before**: its
  file, where its destination ended (destination + size) and where it ended in the file
  (offset + size) (A; `apr.md` "ReadFileGather...").
- **ReadFileGather(size, offset)**: reads from the same file at its own `offset`, into the memory
  right after where the read before's destination ended.
- **ReadFileScatter(destination, size)**: reads from the same file, from where the read before
  ended in the file, into its own `destination`.
- **ReadFileGatherScatter(destination, size, offset)**: the same file, its own destination and
  offset.
- Each of the three becomes "the read before" for the next one. **ResetGatherScatterState**
  forgets the read before. A gather or scatter read with no read before it in this buffer's run
  (none since the buffer's start or since a reset) **stops the run by name** (A aborts; no source
  gives a code; the recording side already refuses it with EINVAL, `ampr.c`).
- The state belongs to one buffer's run: a new buffer starts with no read before.
- `test_files` lot 7 pins: "gather: offset 8, where the read's destination ended"; "scatter: from
  where the gather ended in the file"; "gather-scatter: its own offset; gather past the end: zero";
  the control "the scatter read from offset 0" must fail.
- `run` (kept) decodes the three records into (size, offset) / (destination, size) /
  (destination, size, offset) and calls today's function with a ReadFile-shaped value; how the
  state is kept and passed is the **implementer's choice** (the cut removes it).

## 3. Internal contract

- Nothing outside `kernel_apr.c` uses the cut definitions (all `static`).
- Kept code the new code uses: `run_read(const struct apr_read_file *)` (reads and zero-fills; an
  unknown id or a read error stops the run), `struct apr_read_file` (`apr_cmd.h`),
  `ariel_stop`, `printf` for the diagnostic line.
- Threads: the counters are written and read only by the APR worker thread today (one worker), so
  no other thread races a counter. Waits on an address read memory other threads write: the read
  must be an atomic 64-bit load with acquire ordering (the address writes of `run` store with
  release ordering). Whether the counter store keeps a lock for writes is the **implementer's
  choice** while there is one worker.
- The worker holds no Ariel lock while waiting (a wait may last as long as the title wants).

## 4. Constants and choices

| Constant | Source |
|---|---|
| Counters 32 bits, process wide, zero at start | A (rank 6) |
| Access 0..7, operation 0..4, compare 0..6 and their meanings | A (rank 6); S agrees on the ranges |
| Counter below 128 for writes and the address forms | A and S |
| Record opcodes and layouts | Ariel's own (`apr_cmd.h`): the records are private to Ariel's two libraries; the numbering follows AnyPS5's list order only to read the two side by side (rated L by the audit) |

**Decided by the main session, 2026-12-20** (record in `docs/DECISIONS.md` with the step's
commit):

1. **A 64-bit read (access 0) of counter 255 stops the run by name** (it names a counter 256 that
   does not exist; today it wraps to counter 0, which no source gives). Only `WaitOnCounter` can
   reach it (writes stop at counter 127).

Ariel's own choices this spec takes (the decision above presumes the first; the main session may
still reword them):

2. **256 counters**, derived from the API's `uint8_t` counter (every counter a title can name
   exists); AnyPS5 has the same number, no console source.
3. **The polling period** (AnyPS5's 50 us): implementer's choice (section 2.2), not a constant of
   the interface.
4. **`apr_cmd.h` opcode numbering** (rated L): Ariel's private format, kept; a sentence in
   `apr_cmd.h` saying the numbers are Ariel's is enough (no value changes, so `ampr.c` and the
   tests keep working).

## 5. Tests

- **Requirements (stand):** `test_files` lot 7: the program's effects (counter operations and
  fields, the pair, counters 8 and 9 as a pair, the time counter), the three held waits, the ten
  waits found satisfied, the gather, scatter and gather-scatter reads byte for byte, the stops by
  name (`./test_files apr-...`), and the controls ("the pair read as counter 2 alone", "the
  scatter read from offset 0") that must fail.
- **Pinning AnyPS5-only behaviour:** the meanings above are AnyPS5's (rank 6), but they are the
  interface, not its code: the checks stand. Nothing in the tests pins the 50 us period, the
  counter count or the wrap of counter 255.
- **New checks the implementer adds** (each with a control): a wait on counter field with access
  2 / 3 (a 16-bit half) and compare 5 seeing the half's sign; a masked WaitOnCounter that holds
  only on the masked bits; WriteCounter add wrapping at a byte field without touching the next
  byte; a gather read in a second buffer with no read before it stopping by name; a WaitOnCounter
  on counter 255 with access 0 stopping by name (decision 1, in a child process).

**Confirmed 2026-12-20 (main session):** the points above as written, including the named stops for `RTLD_TRACE` and `RTLD_NOLOAD` (no source for their answer here) where they apply.
