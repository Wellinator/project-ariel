# libkernel spec: files, the APR calls

Part of the libkernel files spec; the index is [files.md](files.md).

## Functions

### sceKernelAprResolveFilepathsToIdsAndFileSizes
- **Signature:** `int sceKernelAprResolveFilepathsToIdsAndFileSizes(const char** paths, uint32_t
  count, uint32_t* ids, uint64_t* sizes, uint32_t* error_index)` (AnyPS5 `Apr.cpp:858`).
- **PS5 (as modelled):** APR (the asynchronous file reader the title drives with command buffers)
  names files by a 32-bit id. Each path is resolved like `open` and must be a regular file; the
  first path seen gets the next free id (from 0, a table index), a path seen again gets its old id;
  the size is written beside it (`Apr.cpp:118-134`). AnyPS5 lists each directory's sizes once,
  case-insensitively, because titles resolve thousands of paths at start-up (`Apr.cpp:56-111`).
  On the first failure it writes `0xFFFFFFFF` (invalid id) and size 0 to that slot, the index to
  `*error_index` (if non-null) and stops (`Apr.cpp:142,858-869`).
- **Errors:** AnyPS5 returns -1 and sets errno: EINVAL for null `paths`, `ids` or `sizes`, ENOENT
  for a path that does not resolve (`Apr.cpp:113-116,858-869`).
- **Ariel:** resolve each path through the mount table, `fstatat` for the size, keep a
  `vector<{linux path or open O_RDONLY descriptor, size}>` indexed by id and a map path -> id.
  Holding one read-only descriptor per id (instead of the path) makes later reads a single
  `pread`.
- **Sources:** AnyPS5 `Apr.cpp:41-159,846-887`; `ARCHITECTURE.md:114-120`. Not in Kyty.
- **Open questions:** whether the PS5 returns an SCE code (`0x80020002`) or -1 + errno: AnyPS5's
  choice of -1 + errno for every APR call is not supported by a cited measurement. Whether ids are
  dense from 0 is AnyPS5's choice; the title should treat them as opaque.

### sceKernelAprSubmitCommandBufferAndGetResult
- **Signature:** `int sceKernelAprSubmitCommandBufferAndGetResult(const CommandBufferObject*
  buffer, uint32_t priority, uint32_t* result, uint32_t* id)` (AnyPS5 `Apr.cpp:917`).
- **PS5 (as modelled):** `buffer` is libSceAmpr's `sce::Ampr::CommandBuffer`, 0x18 bytes:
  `u16 type` (0 generic, 1 APR) at 0, `u16 recording` at 2, `u32 offset` (bytes recorded) at 4,
  `u32 numCommands` at 8, `u32 size` at 0xC, `u8* base` at 0x10 (`AprCommandBuffer.hpp:12-32`).
  The bytes `[base, base + offset)` are executed in order: file reads (`ReadFile` with file id,
  destination, size, offset; gather / scatter forms that continue the previous read; a 12-byte
  compact gather form), writes of a value to an address, writes and waits on 256 32-bit counters
  or on a 64-bit address with compare functions 0-6, a kernel event-queue trigger, time-counter
  writes, markers and Nops (`AprCommandBuffer.hpp:37-213`; `Apr.cpp:161-267,555-688`). A short
  read at end of file zero-fills the rest (`Apr.cpp:187-188`). The buffer runs on the calling
  thread until a wait that is not yet satisfied; the rest is copied and finished by the worker of
  that priority's queue (one queue and thread per priority value, ids counted across all of them);
  if the queue is busy the whole buffer is queued (`Apr.cpp:571-660,778-823`;
  `ARCHITECTURE.md:116-118`). `*id` receives the submission id; `*result` is always set to 0
  (`Apr.cpp:910-923`).
- **Errors:** AnyPS5: -1 + EINVAL for null `result`, `id` or `buffer` (`Apr.cpp:911-918`); a bad
  command aborts the process (`Apr.cpp:763-766`).
- **Ariel:** the same model: an APR queue per priority on a worker `std::thread`, ids from one
  atomic counter; `ReadFile` = `pread(fd_of_id, destination, size, offset)` straight into the
  title's address (the title's memory is GPU-visible at the same address, option 4A, so a read into
  a GPU buffer needs nothing more); counter and address waits on a futex instead of AnyPS5's
  50 us poll (`Apr.cpp:660`); the event-queue trigger goes through Ariel's equeue (sync group,
  filter `EVFILT_AMPR`, `Apr.cpp:665`). Class adapt: Linux reads plus PS5 queue state.
- **Sources:** AnyPS5 `Apr.cpp:161-267,555-688,725-829,904-923`, `AprCommandBuffer.hpp`,
  `ARCHITECTURE.md:114-120`. Not in Kyty.
- **Open questions:** the **command encoding** inside the buffer is not the console's: AnyPS5
  records non-Nop commands in its own form with an 8-byte header, larger than the console's
  (`AprCommandBuffer.hpp:8-9`; `debt/libSceAmpr.md:14`); only the Nop header
  (`0x5452000F | dwords << 8 | type << 12`) and the 12-byte compact gather are console forms
  (`AprCommandBuffer.hpp:84-105`). Title A imports 5 libSceAmpr functions (`research/A-report.md:30`):
  if those are the only writers of commands, Ariel's libSceAmpr and this executor share Ariel's
  encoding and nothing else matters; if the title writes commands inline or sizes buffers with
  console constants, the console encoding is needed and no source has it. First run: log which
  libSceAmpr calls title A makes and whether a submitted buffer holds bytes Ariel's libSceAmpr did
  not write. The meaning of `*result` (always 0 here) is not in the sources.

### sceKernelAprWaitCommandBuffer
- **Signature:** `int sceKernelAprWaitCommandBuffer(uint32_t id)` (AnyPS5 `Apr.cpp:925`).
- **PS5 (as modelled):** blocks until submission `id` has completed; an id never issued returns at
  once; returns 0 (`Apr.cpp:825-829,925-928`).
- **Errors:** none modelled.
- **Ariel:** wait on the completion set with a condition variable, as modelled.
- **Sources:** above; `ARCHITECTURE.md:118`.
