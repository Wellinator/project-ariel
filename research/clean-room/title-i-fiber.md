# Title I, libSceFiber: five functions, clean-room specification

Status: written 2026-12-23 (role 1 of `research/clean-room/README.md`); implemented the same day
(D9 in the 2026-12-23 17:15 commit). The main session took the recommendation of every decision of section 8
(D1 to D9) on 2026-12-23. Ariel's files are described as committed at the 2026-12-23 16:41 commit.

| Function | NID | Calls in title I |
|---|---|---|
| `_sceFiberInitializeImpl` | `hVYD7Ou2pCQ` | 4 |
| `sceFiberFinalize` | `JeNX5F-NzQU` | 5 |
| `sceFiberRun` | `a0LLrZWac0M` | 1 |
| `sceFiberSwitch` | `PFT2S-tJ7Uk` | 6 |
| `sceFiberReturnToThread` | `B0ZX2hx9DMw` | 1 |

Each NID is the hash of its name (recomputed for this file, `scePthreadExit` as the control). Title
I imports no other function of the library.

## 0. Rules for the implementer

- Read this file, Ariel's files it names, and public documents (the x86-64 System V ABI, FreeBSD
  release/11.0.0, the Linux manual pages, the Intel SDM).
- Do **not** read `private/references/`, nor follow the line numbers into other projects cited here:
  they are evidence for the reviewer. There is no cut list.
- **Implementer's choice**: your own structure, names and constants.
- **Named stop**: stop the run with a message naming the case (`ariel_stop`), never a success.

Evidence ranks are those of `docs/PS5-ALIGNMENT.md` ("When the sources disagree"). Sources:

- **T** (rank 2): title I's executable in disassembly, offsets into its first segment. Built with
  SDK 1.00 (the build word it passes, `0x01000000`).
- **S** (rank 6): shadPS4 8317cf4, `src/core/libraries/fiber/`, a PS4 emulator. Line numbers
  without a file are `fiber.cpp`.
- **A** (rank 6): AnyPS5 1891347, `core/libs/prx/libSceFiber/Export.cpp`; "A notes" is
  `docs/dev/debt/libSceFiber.md`, with its `changes/` folder.
- **ABI**: the x86-64 System V ABI.

A's notes say that several of its behaviours follow S (A notes :12-14), so the two are **not
independent** and their agreement stays rank 6. Kyty and prosper have nothing on fibers. Nobody
reports measuring these five functions on a console; the only console fact in the library's notes is
on `sceFiberOptParamInitialize`, which title I does not import (section 3.1).

## 1. The model

A fiber is a function with its own stack (its **context**), run by an ordinary thread until it gives
the thread up. Nothing pre-empts it and the kernel does not know it.

- `sceFiberRun` takes a **thread** into a fiber and returns when a fiber on that thread calls
  `sceFiberReturnToThread`.
- `sceFiberSwitch` leaves the running fiber for another one, on the same thread.
- The fiber that calls `sceFiberReturnToThread` need not be the one `sceFiberRun` started: any
  number of switches may lie between (S :389-402; T does exactly this, section 2.3).
- A fiber that left resumes where it left, when something runs it or switches to it again.

## 2. What title I does (T, rank 2)

All 17 calls lie in one small fiber class of the title, `0x1b3bd40` to `0x1b3c8b0`.

### 2.1 The calls

| Call at | Function | Arguments | Result |
|---|---|---|---|
| `0x1b3bdd9` | Initialize | the class's fiber (first use), the run's stop | non-zero: assertion |
| `0x1b3c039`, `0x1b3c719` | Initialize | the same object again, right after a Finalize | non-zero: assertion |
| `0x1b3c213` | Initialize | the thread's root fiber (2.3) | **ignored** |
| `0x1b3bf8d`, `0x1b3c77e` | Finalize | before the context memory is freed | ignored |
| `0x1b3c011`, `0x1b3c6f1` | Finalize | before an Initialize of the same object | ignored |
| `0x1b3c289` | Finalize | the root fiber, after Run returned | ignored |
| `0x1b3c228` | Run | root fiber, a value, NULL | non-zero: assertion |
| `0x1b3c133` | Switch | from the root or from a parent fiber to a class fiber, 0, NULL | ignored |
| `0x1b3c4f9` | Switch | one class fiber to another, 0, NULL | non-zero: assertion |
| `0x1b3c611`, `0x1b3c875` | Switch | back to the parent fiber, 0, NULL | ignored |
| `0x1b3c623`, `0x1b3c887` | Switch | back to the root fiber, 0, NULL | non-zero: assertion |
| `0x1b3c40f` | ReturnToThread | 0, NULL, in the root fiber's loop | non-zero: assertion |

No call compares a specific code: only 0 against non-zero matters to this title. Its assertion path
ends in a debug trap (`int 0x41`), which Ariel reports as a fault.

### 2.2 The objects it gives

| | Class fiber | Root fiber |
|---|---|---|
| Object | at +0x40 of a 0x240-byte allocation; the next field, the name buffer, is at +0x140 | at +0x800 of a 0x900-byte block |
| So the size it reserves | **0x100** | **0x100** (the block's end) |
| Object memory before the first Initialize | zeroed | **not cleared by this code** |
| Context | 0x100000 (1 MiB) at the only creation site, `0x1807ba1` | **0x800 (2 KiB)**, the block's start |
| Context alignment asked of its allocator | 16 | 16 |
| `optParam`, build word | NULL, `0x01000000` | NULL, `0x01000000` |

- The class asserts a context of at least 512 bytes before the call (`0x1b3bd5d`): the minimum of
  section 3.1, from the title itself.
- It never passes a NULL context on purpose, never reads or writes a field of the object, and keeps
  its own arguments and results beside it. Its uses of `argOnRun` / `argOnReturn` through the library
  are: the value given to Run reaches the root's entry as its second argument and is used
  (`0x1b3c3de`); every other value is 0 and every result pointer NULL.
- Both entry functions take two arguments, (`argOnInitialize`, `argOnRun`). The class entry
  (`0x1b3bec0`) uses only the first; the root entry (`0x1b3c3d0`) uses both. Neither ever returns:
  after the title's function comes back, the class entry asserts and then loops for ever.

### 2.3 The sequence

1. A class fiber is created once per scene object (a coroutine that gives the thread back every
   frame) and restarted with Finalize then Initialize, **also while it is suspended in the middle of
   its work**.
2. To run it from a thread, the title initializes the thread's **root fiber** and calls
   `sceFiberRun` on it. The root's entry switches to the class fiber. When the class fiber gives the
   frame back it switches to the root, which calls `sceFiberReturnToThread(0, NULL)`. The title then
   finalizes the root, **suspended inside that call**, and initializes it again the next time, in
   the same memory.
3. When the thread is already in a fiber (a thread-local byte of the title's) it uses Switch
   directly: title I never calls Run inside a fiber.

### 2.4 What it expects across a switch

- **The thread pointer stays the same.** The code reads `fs:0` before the call, keeps it in a
  callee-saved register or on its stack, and writes the title's thread-local variables through the
  old value after the call returns (`0x1b3c0cf` then `0x1b3c138`; `0x1b3c4d8` then `0x1b3c506`;
  `0x1b3c5ec` then `0x1b3c62c`; `0x1b3c849` then `0x1b3c890`). So a class fiber must resume on the
  thread it left. Nothing in this code moves a fiber to another thread, and one that moved would
  write the wrong thread's variables. Whether the callers could do so was not traced.
- **The title's TLS is the thread's**, not the fiber's: it sets a "current fiber" variable by hand
  around each switch.
- **rbx, rbp, r12 to r15 and rsp** survive every call (all six Switch sites use them after).
- **Stack alignment at entry** is that of an ordinary call: the class entry pushes 32 bytes and
  subtracts 0x108, then calls a variadic function with an xmm argument.
- **The x87 unit is usable.** The class entry, and the thread right after Run returns, each format a
  double three times into a scratch buffer with the title's own libc and drop the text. The purpose
  is not known; it looks like a workaround for x87 or SSE state left by the library.
- **The MXCSR is the caller's**: the only code found that changes it saves and restores it within one
  function (`0x1baaf52`, `0x1bab737`), and no thread-wide setting was found.

### 2.5 How little stack the root fiber has

Of the root's 2048 bytes, the title's own frames use 424 when Switch begins (64 in the entry, 352 in
the class's run function, 8 for the return address), so **Switch starts with 1624 bytes below it**;
ReturnToThread starts with 1976. Anything Ariel does there must fit, or it silently overwrites the
heap before the block. This is the hardest constraint of the work (section 6.2).

## 3. The functions

All results are 32-bit. Success is 0. Error codes (S `fiber_error.h:9-14`; A :53-58):

| Name used here | Value |
|---|---|
| NULL | `0x80590001` |
| ALIGNMENT | `0x80590002` |
| RANGE | `0x80590003` |
| INVALID | `0x80590004` |
| PERMISSION | `0x80590005` |
| STATE | `0x80590006` |

- No function touches the title's errno. (No source writes it.)
- **Every error leaves everything as it was**: the object, the context, the running fiber and the
  result pointer are not written (S: every check comes before the first write; A the same).
- A pointer that is not NULL but not mapped faults, as any title access does. A answers INVALID for
  an unwritable result pointer and says that this is its own protection of its host (A notes :5).

### 3.1 _sceFiberInitializeImpl

`int _sceFiberInitializeImpl(void *fiber, const char *name, void (*entry)(uint64_t, uint64_t),
uint64_t argOnInitialize, void *context, uint64_t contextSize, const void *optParam, uint32_t build)`

The seventh and eighth arguments are on the stack (T `0x1b3bdd2`: the build word is the eighth).
S :603-608 and A :671 have the same list. The plain name `sceFiberInitialize` has another NID.

Checks, in the order of S (:221-244), with A's differences (:588-592, :510-515):

| # | Case | Result | A |
|---|---|---|---|
| 1 | `fiber`, `name` or `entry` NULL | NULL | same |
| 2 | `fiber` not 8-byte aligned, or `context` not 16-byte aligned | ALIGNMENT | the context's comes after row 6 |
| 3 | `optParam` not NULL and not 8-byte aligned | ALIGNMENT | not checked |
| 4 | `contextSize` not 0 and below 512 | RANGE | only with a context; a context with size 0 too |
| 5 | `contextSize` not a multiple of 16 | INVALID | **ALIGNMENT** |
| 6 | `context` NULL with a size | INVALID | same, checked before the alignments |
| 7 | `context` not NULL with size 0 | INVALID | **RANGE** |
| 8 | `optParam` not NULL without its magic | INVALID | not checked |

- Title I passes none of these. The minimum 512 is also the title's own (2.2): rank 2.
- `optParam`: a block of 0x80 bytes whose first word is `0xbb40e64d` (S :21, :304; A :61-62,
  :758-759), made by `sceFiberOptParamInitialize`, whose 8-byte alignment rule was seen on a PS5
  with firmware 11.60 (A `changes/fix-fiber-optparam-initialize-magic.md`: rank 4). What the other
  bytes mean is unknown. A non-NULL block that passes rows 3 and 8: **named stop** (D8).
- Success: the fiber is **idle, never started**. The name is copied, cut at 31 characters and
  terminated (S `fiber.h:16`; A :576-585); a longer name is not an error.
- The object's old contents have no meaning: title I hands over uncleared memory (2.2). They must
  not decide anything (D6).
- The library writes in the context at Initialize: S puts an 8-byte check word at its lowest address
  (:278-279); A writes nothing there. Section 5.

### 3.2 sceFiberFinalize

`int sceFiberFinalize(void *fiber)`

| # | Case | Result | Source |
|---|---|---|---|
| 1 | NULL | NULL | S :309, A :679 |
| 2 | not 8-byte aligned | ALIGNMENT | S :312; A does not check |
| 3 | not an initialized fiber | INVALID | S :315, A :679 |
| 4 | running, on any thread | STATE | S :319-322, A :681 |
| 5 | finalized already | STATE (S: the object still counts as a fiber) | A: **INVALID** |

- A **suspended** fiber is finalized with success (S, A; title I relies on it, 2.3). Its frames are
  dropped: nothing in it runs again, no destructor, no unwinding.
- The context is the title's memory: never freed, and not written here. The title may free it as
  soon as the call returns.

### 3.3 sceFiberRun

`int sceFiberRun(void *fiber, uint64_t argOnRun, uint64_t *argOnReturn)`

| # | Case | Result | Source |
|---|---|---|---|
| 1 | NULL | NULL | S :332, A :622 |
| 2 | not 8-byte aligned | ALIGNMENT | S :335; A does not check |
| 3 | not an initialized fiber | INVALID | S :338, A :622 |
| 4 | the calling thread is already in a fiber | PERMISSION | S :342-345, A :623 |
| 5 | running (on another thread), or finalized | STATE | S :355-358; A: running only |

Success: the thread enters the fiber (section 4), and the call returns 0 when a fiber on this thread
calls `sceFiberReturnToThread(v, ...)`; then `*argOnReturn` is `v`, if the pointer is not NULL
(S :398-400, A :630). By then the fiber that called it is idle again.

### 3.4 sceFiberSwitch

`int sceFiberSwitch(void *fiber, uint64_t argOnRunTo, uint64_t *argOnRun)`

| # | Case | Result | Source |
|---|---|---|---|
| 1 to 3 | as Run | NULL, ALIGNMENT, INVALID | S :408-416, A :639 |
| 4 | the calling thread is **not** in a fiber | PERMISSION | S :418-421, A :641 |
| 5 | the target is running, finalized, or **the caller itself** | STATE | S :431-434, A :642 |

Success: the caller is suspended and the target entered. The call returns 0 much later, when
something runs or switches to the caller again; then `*argOnRun` is the value given by that Run or
Switch, if the pointer is not NULL (S :451-461, A :658).

### 3.5 sceFiberReturnToThread

`int sceFiberReturnToThread(uint64_t argOnReturn, uint64_t *argOnRun)`

- Outside a fiber: PERMISSION (S :479-482, A :697), the only error.
- Success: the fiber is suspended and the thread's `sceFiberRun` returns. This call returns 0 when
  the fiber is entered again, with `*argOnRun` set as in 3.4 (S :488-498, A :709).

## 4. States and the switch

### 4.1 The state machine

| State | Initialize | Finalize | Run / Switch to it |
|---|---|---|---|
| unknown memory | becomes idle | INVALID | INVALID |
| idle, never started | becomes idle (new values) | finalized | starts at the entry |
| running | see D6 | STATE | STATE |
| suspended | becomes idle, the old frames dropped | finalized | resumes |
| finalized | becomes idle | STATE | STATE |

- Two threads that run one idle fiber at once: exactly one wins, the other gets STATE (S :355-358
  and A :503 both decide it with one atomic step).
- **A fiber that leaves is offered to others only once its saved state is complete** and its stack
  is no longer in use. Otherwise a second thread could enter it on a stack the first still stands
  on. The change must order memory between the two threads (release by the leaver, acquire by the
  enterer).
- A second thread that asks for a fiber in the middle of leaving: S answers STATE, A waits for it.
  Not measured (D7).
- A fiber may resume on another thread than the one it left (S by construction; A tests it,
  `core/libs/tests/Fiber.cpp:98`). Title I does not need it (2.4), but nothing may forbid it. **After
  every switch the thread's own data is looked up again**: the compiler may have kept a thread-local
  address from before the call.

### 4.2 What a switch preserves

| | Rule | Source |
|---|---|---|
| rbx, rbp, r12 to r15, rsp | the resumed fiber's own | ABI; T 2.4; S `fiber_context.cpp:50-64`; A :258-284 |
| MXCSR control bits (masks, rounding, FTZ, DAZ) | the resumed fiber's own | ABI (callee-saved); S :39-48; A :275 |
| MXCSR status flags | S keeps the thread's current ones, A restores the fiber's | either: caller-saved in the ABI |
| x87 control word | the resumed fiber's own | ABI; S :66; A :276 |
| x87 registers | the stack empty at entry and at every return, as after any call | ABI |
| Other integer and vector registers | not preserved | ABI |
| Direction flag | clear | ABI |
| Signal mask | **not switched**: it stays the thread's; no system call | S, A: neither touches it |
| fs, the title's TLS, errno, the thread's identity, name and priority | the thread's | T 2.4; S, A |

`sceFiberRun` returning to its thread follows the same rules: the thread gets back its own registers
and control words, whatever the fibers did to theirs (S :367, :393-403; A
`core/libs/tests/Fiber.cpp:447`, `:688`).

### 4.3 The first entry

- The stack starts at the context's highest address (`context + contextSize`, 16-byte aligned by
  the checks). At the entry's first instruction rsp is 8 below a multiple of 16, as after a call
  (ABI; T 2.4), with rbp 0 so that a walk of the frames ends there (S `fiber_context.cpp:79`).
- rdi is `argOnInitialize`, rsi the value given by the Run or Switch that starts it (T 2.2).
- S enters with the other integer and vector registers zeroed (`fiber_context.cpp:100-120`). No
  title may rely on it: implementer's choice.
- **MXCSR and the x87 control word at the first entry.** S (:246-249, :170-176): for a build word of
  `0x03500000` or more they are set to `0x9fc0` and `0x037f`; below it they are what the thread had
  when it started the fiber. A always inherits the thread's and notes S's rule as not measured (A
  notes :12). For title I (build `0x01000000`) **both readings say: inherited** (D4).

### 4.4 When the entry returns

Title I's entries never return, and its own assertion calls it an error. S ends the emulator there
(:393-396), A throws (:466). What the console does is unknown: **named stop** with the fiber's name.
The stop must not itself return into the entry's caller.

### 4.5 A fiber without a context

`context` NULL with size 0 is accepted by Initialize in S and A. Both then run the entry on the
calling thread's own stack, keep nothing when it leaves, and start it again from the entry the next
time (S :186-205, :374-386, :437-440; A follows S, A notes :14). The library also has calls that
attach a context later, which title I does not import. **Named stop at Run and Switch** (D3).

## 5. The object, the check word and overflow

- **What a title can see of the object**: its size, 0x100 bytes (T 2.2; S `fiber.h:74` and A :60
  stay within it), and its alignment, 8. Never write past 0x100. Nothing else is visible to title I.
- S has a layout with a word at each end that marks an initialized fiber, a state, the arguments,
  the name and the context's bounds (`fiber.h:60-73`). No second independent source shows it, so the
  layout, the mark's value and where the registers are saved are the **implementer's choice**. The
  mark must be hard to meet by accident in uncleared memory.
- Keep in the object, not outside it: the title frees and reuses objects without telling the library
  (a Finalize that is never called is legal), so a table or a heap record per fiber would leak or go
  stale.
- **The check word** (S :104-111, :278-279, :446, :501): the lowest 8 bytes of the context hold a
  fixed value from Initialize on, and every Switch and ReturnToThread verifies it for the fiber that
  leaves; a changed word is a fatal stop in S. The value is the implementer's choice (D5).
- A fill of the whole context, to measure its use, belongs to an option and to
  `sceFiberStartContextSizeCheck` (S :250-252, :281-289), which title I does not import. **Do not
  fill**: 1 MiB per Initialize would touch every page of the context.
- No guard page: the context is the title's memory. An overflow writes below it until something
  notices.

## 6. Ariel's internal contract

Line numbers are of the committed files; another agent is changing `pthread_thread.c`,
`pthread_sync.c`, `kernel_sync.c`, `kernel_exception.c` and `process.h`.

### 6.1 Where the thread keeps its fiber

- Per-thread state is `struct ariel_thread` (`system/libs/process.h:108-122`), reached with
  `ariel_thread()` (`loader/ariel_run.c:155`). It has 256 bytes (`ARIEL_THREAD_AREA`, :105, checked
  at `ariel_run.c:154`) and uses about 88. Ariel never uses a `__thread` variable of its own
  (:101-103).
- Needed there: one pointer, NULL when the thread is in no fiber, to what `sceFiberRun` left on the
  thread's stack (the way back, the running fiber, the value in transit). A new thread's area is
  zero, so no start-up code is needed. Coordinate the edit of `process.h` with the other agent.
- Everything else of a thread stays the thread's across a switch and needs no work: `errno_bsd`,
  `sigmask`, `defer`, `pending`, `cond_waiting`, `rdlock_count`, the dynamic TLS blocks.

### 6.2 What Ariel's code may do on a fiber's stack

- `ARIEL_CALL` and `ARIEL_CALL_HOT` print the first calls of each function with `printf`
  (`process.h:451-471`), **on the caller's stack**. In Switch and ReturnToThread that is the root's
  1624 bytes (2.5). **Those two functions print nothing** and call nothing in glibc; the first call
  through the dynamic linker's lazy binding also saves the vector state on the current stack.
  Initialize, Finalize and Run may log: title I calls Run and the root's Initialize on the thread's
  stack.
- **No `ARIEL_CALL` timer may span a switch.** The timer ends at the function's return
  (`process.h:419-433`) and, under `--profile`, restores the main thread's innermost call in nesting
  order; a Switch returns out of that order, and after another fiber's calls. Count the calls with
  `ariel_call_begin` (:402) and leave the time out, for Run too.
- An overflow or entry-return stop needs more stack than a fiber may have: `ariel_stop`
  (`loader/trap.c:430`) has over 800 bytes of buffers and prints reports. **Go back to the thread's
  stack first, then stop.**
- The stack budget of Switch and ReturnToThread is a requirement: at most 256 bytes below the
  caller's return address, measured by the test (7, test 8).

### 6.3 Existing stack switches

- `ariel_call_on_stack` (`libs/pthread_thread.c:864-887`) runs a function on another stack and comes
  back only when it returns. It cannot suspend; not usable here, but its alignment and unwind
  comments are the model for the assembly.
- `ariel_getcontext`, `ariel_setcontext`, `ariel_makecontext` (`libs/kernel_context.c:85`, :203,
  :276) save the full FPU image, set the signal mask with a call and print: too much stack, and they
  switch the mask (against 4.2). **Do not build fibers on them.**

### 6.4 Threads

- A thread's reported stack is `stackaddr` / `stacksize` (`pthread_thread.c:126-128`; a title's own
  buffer at :915, :955-960). It does not change while a fiber runs. `sceKernelIsStack` (:1310) and
  `scePthreadAttrGet` (:801) therefore know nothing of contexts: an address in one answers "mapped,
  no stack" (0, 0). The console's answer is unknown; title I imports neither. No change.
- **scePthreadExit inside a fiber** (:1078): the exit work (`thread_exit_work`, :827: thread
  destructors, key destructors) runs on the fiber's stack; then `__builtin_longjmp` to `exit_point`
  (:856, :1095) returns to the thread's own stack, and only then are the joiners woken
  (`thread_publish`, :840). The order is right as it stands: the context is out of use before a joiner
  can free it. **Limit, the stack**: that work, `printf` included, needs 1936 bytes of the context below
  the call (a cancel in `usleep`: 2160; measured by `test_fiber` "exit", the title's own destructors not
  counted). Under title I's root, 1624 bytes (2.5), it overflows into the heap and nothing reports it:
  the check word is read only by Switch and ReturnToThread. Declared in `fiber.c`. The fiber stays
  "running" for ever: Finalize answers STATE. The console's behaviour is unknown and no source treats
  it. The main thread's exit ends the run (:1082).
- **Cancellation** at a point inside a fiber is the same path (`ariel_cancel_exit`).
- **A thread's end with suspended fibers** has no effect on them: another thread may resume them.
- **A condition wait inside a fiber** blocks the whole thread, as on the console: the fiber stays
  running and no other fiber runs on that thread meanwhile. The waiter record is on the fiber's
  stack (`pthread_sync.c:891`) and is removed before the wait returns, so no switch can happen while
  it is linked. The same holds for mutexes, semaphores and event flags; a mutex is owned by the
  thread, so one locked in a fiber and unlocked after a move to another thread is EPERM (:881-886).

### 6.5 Signals and faults

- Faults run on an alternate stack (`trap.c:587-595`, `SA_ONSTACK`; one per title thread,
  `process.h:181`), so an overflow into unmapped memory is still reported. The report names the
  thread (`trap.c:309`), not the fiber.
- These handlers run **on the interrupted stack**: the sampler (`SIGPROF`, `trap.c:166`), the close
  handler (`SIGTERM`, `SIGINT`, `SIGHUP`, :462) and a raised exception (`SIGUSR1`,
  `kernel_exception.c:158`). The kernel's signal frame with the AVX state (its size is
  `getauxval(AT_MINSIGSTKSZ)`, not read on the board yet) may not fit in the root's 2 KiB. Title I
  imports no exception call, so only Ariel's own two matter (D9, done: both on the alternate stack, a
  raised exception waiting meanwhile). The console has the same limit for a title's own handlers.
- **A signal may arrive at any instruction of the switch**: at each one rsp must point into a valid
  stack with nothing live below it but the ABI's red zone.
- The sampler follows frames only inside the thread's reported stack (`trap.c:100-117`): in a fiber
  it gives the code position alone. Accepted.
- The five functions take no lock, so `ariel_defer_begin` / `end` (`process.h:135-147`) are not
  needed.

### 6.6 Registration

- New file `system/libs/fiber.c`, in the `LOADER` list (`system/Makefile:28`).
- `system/libs/nid_table.c`: the declarations beside those of `sysmodule.c` (:236-237) and five rows,
  library `libSceFiber`, beside :978-982. `system/libs/nid_names.tsv`: five lines (NID, library,
  name; tab separated). `system/check_nids.py` checks both.
- `system/libs/sysmodule.c:23-27`: module id `0x0006` is libSceFiber (A
  `core/libs/prx/libSceSysmodule/ModuleTable.hpp:11`; S `sysmodule_table.h:416`). Only the printed
  name changes: the load already answers 0.
- The test: `test_fiber` in `TESTS` (`Makefile:88`), `check-fiber` in `CHECK_PARALLEL` (:859), its
  recipe after the pattern of `.check/kbatch3.ok`, its mutants in `.gitignore`.
- `tools/coverage.py:50` has the library in class A already. The claim is the main session's.

## 7. Tests: system/test_fiber.c

Each fiber in its own context between two filled guard areas. One mutant per rule, built with a
mutation macro as `test_kbatch3` does; each must fail in the check that names its rule.

| # | Test | The defect its control must catch |
|---|---|---|
| 1 | Error table: every row of 3.1 to 3.5, with two wrong arguments at once where the order shows; after each error the object, context and result word are unchanged | rows 4 and 5 of 3.1 swapped |
| 2 | Title I's sequence (2.3) with its sizes: root of 2 KiB in uncleared (0xa5) memory, Run, Switch to a 1 MiB fiber, Switch back, ReturnToThread, Finalize the suspended root, Initialize again; 1000 rounds | Finalize refusing a suspended fiber |
| 3 | Values: `argOnInitialize`, `argOnRun` at the first entry; the value received by a resumed Switch, by a resumed ReturnToThread, and by Run through a chain of three fibers; NULL result pointers | the resumed call given its own argument back |
| 4 | Registers: known values in rbx, rbp, r12 to r15 in two fibers and the thread, written in assembly, checked after each switch | r15 not saved |
| 5 | Control words: two fibers and the thread each with their own rounding mode, FTZ / DAZ and x87 precision; inherited at the first entry for build `0x01000000`, `0x9fc0` / `0x037f` for `0x03500000` (if D4 is taken) | the MXCSR not restored |
| 6 | Entry: rsp modulo 16 is 8, rsp within the context's top, rbp 0, `%f` formatting works in the entry | the entry stack 8 bytes off |
| 7 | States: Run inside a fiber, Switch outside, Switch to itself, Finalize while running, Run of a finalized fiber; two threads racing to run one fiber, one winner each round | the state taken with a load and a store instead of one atomic step |
| 8 | Stack use: the context filled, one Switch and one ReturnToThread from a fiber, the lowest changed byte within the budget of 6.2, on the **first** calls of the process | a `printf` in Switch |
| 9 | Another thread: a fiber suspended on thread 1 and resumed on thread 2 sees thread 2's `ariel_thread()` and errno, and its ReturnToThread returns thread 2's Run | the thread's data kept from before the switch |
| 10 | Named stops, each in a child process: a changed check word, an entry that returns, a NULL context at Run, a non-NULL `optParam`: the line names the fiber or the case | the check word not looked at |
| 11 | `scePthreadExit` inside a fiber on a created thread: the key destructor runs, the join returns the value (linked with `pthread_thread.c`; in `test_threads.c` if that is simpler) | none new: it guards an existing path |

On the board: title I again, headless. Expected: past `eboot.bin+0x1b3bdde` with the calls logged, and
a later stop. The kernel log unchanged. One reading is worth taking there: how much of a 1 MiB context
Ariel's deepest calls use (6.2 covers only the switch itself; other Ariel functions run on the class
fibers' 1 MiB with `printf` as they do on threads, whose margin is 256 KiB, `pthread_thread.c:89`).

## 8. To decide

Recommendation first in each.

- **D1. The stack a fiber runs on.** (a) **Always the title's context**, any size: the console's
  model, and title I's. (b) A stack of Ariel's for small contexts, as A does below 64 KiB. (b) hides
  overflows of Ariel's own, but costs memory, breaks titles that find their record by masking rsp
  (reported in A notes :16), and is not what the console does. The price of (a) is the budget of 6.2.
- **D2. Error order, and the cases where S and A differ** (3.1 rows 2 to 8, 3.2 row 5, the alignment
  checks). (a) **S's table**: it is complete, and covers the option block. (b) A's. Rank 6 either
  way; title I cannot tell them apart.
- **D3. A NULL context.** (a) **Initialize answers 0; Run and Switch stop by name**, until a title
  needs it. (b) Implement S's behaviour now: untested by any title we have.
- **D4. FPU words at the first entry.** (a) **S's rule by build word** (inherit below `0x03500000`,
  set `0x9fc0` / `0x037f` from there): the only source that speaks of the word the title passes, and
  the same as inheriting for title I. Its threshold is a PS4 SDK number and is not confirmed for the
  PS5; Initialize's log line shows the build word, so a later title's case is visible. (b) Always
  inherit, as A.
- **D5. The check word.** (a) **Written at Initialize, verified when a fiber leaves, a named stop
  when changed**: turns silent heap damage into a line. (b) Nothing, as A.
- **D6. Initialize over a running fiber.** (a) **No check** (S): the old contents may be anything, so
  a "running" mark found there proves nothing. (b) STATE, which A calls its own choice, not the
  console's (A notes :7).
- **D7. A fiber asked for while it is still leaving another thread.** (a) **STATE at once** (S).
  (b) Wait until it has left (A), a spin the title does not see. Title I never does it.
- **D8. A valid option block.** (a) **Named stop**: what it selects is unknown, and title I passes
  NULL. (b) Accept and ignore it, as both emulators do.
- **D9. Ariel's own signal handlers on small stacks.** (a) **Add `SA_ONSTACK` to the sampler and the
  close handler** (`trap.c:166`, :462), as a separate small commit with its own check: both read
  the interrupted context, not their own stack. A raised exception keeps the title's stack, as on
  the console. (b) Leave it: a sample or a close that lands in a root fiber may damage the title's
  heap.

## 9. Unknown

| What | Handling |
|---|---|
| Which reading of D2, D4 and D7 the console follows | the choices above, recorded here |
| What the console does when an entry returns | named stop |
| `scePthreadExit` inside a fiber; Finalize of a fiber whose thread ended | 6.4, nothing added |
| `sceKernelIsStack` and the reported stack inside a fiber | 6.4, unchanged |
| The console's object layout and check word | implementer's choice |
| Why title I formats a double three times at an entry and after Run | test 6 covers that it works |
| Whether libSceJobManager, which title I also imports (7 functions), runs its jobs on fibers | its own step |
