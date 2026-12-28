# libSceJobManager specification (title I, 2026-12-26)

Scope: the seven functions of `sce::Job::JobManager` title I imports, and the two objects they lead to, as
Ariel supplies them (`system/libs/job_manager.c`). **Class A** (`docs/DECISIONS.md` 2026-12-26).

**Sources**, all rank 2:

- **The library itself**: titles A and C ship `libSceJobManager.prx`, which exports all seven NIDs (11 exports in all). It was
  read statically for its behaviour; it was never loaded, executed or copied, and `job_manager.c` has its own design (one lock,
  not the lock-free queues). Offsets below are title C's copy; title A's exports sit at the same offsets.
- **Title I's executable**, for how the library is used.

Nothing here was run on a console, or on the board.

## Names

Found by hashing (`tools/ps5scan/ps5scan.py` `nid()`; control: two known pairs), so the namespace, the function names and the
argument types are certain. Each parameter's meaning comes from the code.

| NID | Offset | Name |
|---|---|---|
| `cwMzzdesLlY` | `+0xd0` | `JobManager::JobManager()` |
| `4g1ee34TMH8` | `+0xf0` | `JobManager::~JobManager()` |
| `Nm2BhAwYNFk` | `+0x170` | `static calculateRequiredMemorySize(const JobManager::MemorySizeQueryParams *)` |
| `GS9DSbzC+MY` | `+0xdb0` | `initialize(void *, size_t, u32, u32, u32, u64, const JobManager::ConfigParams *)` |
| `chxnvsxxfBY` | `+0x1070` | `shutdown()` |
| `VTKezfYu-v4` | `+0x1280` | `setPersistentThreadCount(u32)` |
| `W-yXgQmaozU` | `+0x1220` | `getSequenceFactoryInterface(JobManager::Priority)` |

Not imported by title I and not provided: the shorter `initialize` without the compute arguments (`d205iUFMyyE`), the compute
factory (`L5jTAtk3HKA`, no name found) and the second NIDs of the constructor and the destructor.

## What title I does

Set-up `0x1b040a0`, for its physics library:

1. `sceSysmoduleLoadModule(0xfe)`;
2. the size for `{version 0, workers, 1 sequence, 0x1000 elements, 0x80 jobs, 0x40 barriers, 1 wait}`; that much memory on 256
   bytes, and 0x50 bytes for the object;
3. the constructor; `initialize(memory, size, workers, 1 sequence, 0, 0, config)` with every worker on the CPUs of one mask, a
   stack of 0x10000, the name "ScePhysicsEffects" and a spin of 50 us. Its scene code asks for CPUs 0x3e and priority 600. An
   answer other than 0 is returned to the caller;
4. `setPersistentThreadCount(0)`, the answer ignored; `getSequenceFactoryInterface(1)`; one sequence with the limits of step 2.

Each step it adds its tasks (`0x1b04560`; name "PfxTask", the argument a pointer into its own object), a barrier (`0x1b045e0`)
and a wait (`0x1b04600`). Any answer but 0 is `int 0x41`. The end (`0x1b043f0`): release, `shutdown`, the destructor.

**Not certain to be reached; by default it is not.** The physics world has a switch named "UseTbb", set to 1 by its constructor
(`0x1917745`). While it is 1 (read at `0x190d3ee`) the scene is given the title's own task manager ("PfxTaskManagerTbb",
`0x1935ce0`), and `0x1ae9290` calls that one instead of `0x1b040a0`. The set-up is also skipped for 0 workers. Direct accesses
show no writer of 0; a write through the property system the switch is registered with was not ruled out.

## The manager

**`MemorySizeQueryParams`** (0x28 bytes, u32 each): version 0 or 1, workers 1 to 13, sequences up to 32, then the sums over the
sequences of elements, jobs, barriers and waits (at most 0x7fff, 0x3ff, 0xff and 0x3f a sequence); in version 1 also compute
sequences and a u64 of their queues. The answer is 0 for a value out of range, otherwise

    align64(0x2d8 + 0x48 * workers) + 0x280 + 0x240 * sequences + 0x800 + 72 * (jobs + barriers + waits + sequences + 1)

For title I with 5 workers: 18392. Ariel answers the same number, keeps its state inside it, and gets the same number of entries
from a given size.

**`ConfigParams`** (0x28 bytes): `+0x00` version (0 or 1); `+0x04` CPUs in bits 0 to 12, with bit 16 (worker n on the n-th CPU
of the mask) or bit 17 (every worker on the whole mask), exactly one of them; `+0x08` stack, 0x4000 or more; `+0x0c` priority,
0x100 to 0x2ff; `+0x10` name (31 characters, the same for every worker; NULL: "SceJobManagerWorker%u"); `+0x18` spin, up to 50
us; `+0x1c`, `+0x20` CPUs and priority of the compute thread; `+0x24` must be 0. The mask needs at least as many CPUs as there
are workers. NULL: every CPU, 0x10000, 700, no spin.

| Error | When |
|---|---|
| `0x81581000` | a parameter out of range |
| `0x81581001` / `0x81581030` | no memory / memory not on 256 bytes |
| `0x81581002` | the memory is too small |
| `0x81581010` / `0x81581020` | not initialized / initialized already |

- **`initialize`** makes the workers with `scePthreadCreate`, explicit scheduling. The title's threads never run a job.
- **A worker** takes one element at a time from the oldest job, priority 1 before priority 0. With nothing to take it spins up to
  the configured time while jobs are held behind a barrier, and otherwise sleeps on a semaphore.
- **`setPersistentThreadCount(n)`**: n workers never sleep; 0 is what `initialize` leaves.
- **`getSequenceFactoryInterface`**: NULL before `initialize`. Another priority than 0 or 1 reads past the console's two objects;
  Ariel stops by name.
- **`shutdown`**: workers end after the element they are in, jobs not started are dropped, 0. **The destructor** does not shut
  down.

## The factory and the sequence (called through their tables)

Factory: `+0x00` create(out, elements, jobs, barriers, waits, name), `+0x08` release(sequence), `+0x10` and `+0x18` destructors,
`+0x20` and `+0x28` the compute pair. Release waits for the sequence first.

Sequence:

| Slot | Call | Meaning |
|---|---|---|
| `+0x00` | add(fn, arg, count, name) | `fn(arg, i)` for i from 0 to count - 1 (1 to 0x7fff), on the workers; `arg` is kept, not copied |
| `+0x08` | barrier() | jobs added later start once all earlier ones finished; the caller does not block |
| `+0x10` | wait() | the caller sleeps until everything before it finished |
| `+0x18`, `+0x20` | destructors | |
| `+0x28`, `+0x30` | compute dispatch, direct and indirect | |

Jobs with no barrier between them run at the same time. The limits count what was added since the last wait that finished; a wait
gives the counts and the entries back. The first limit or entry error stays until the release: every later call answers
`0x81580007`, a wait included, which still waits for what was accepted.

| Error | When |
|---|---|
| `0x81580000` / `0x81580001` | a number out of range / no function, no place for the answer |
| `0x81580002` | the manager's memory holds no more entries |
| `0x81580003` | past a limit of the sequence |
| `0x81580006` | every sequence is in use |
| `0x81580007` | an earlier error; at release, not a sequence in use |

## What Ariel does otherwise

- One lock per manager instead of lock-free queues (`docs/PS5-ALIGNMENT.md`). Same order and results; its cost was not measured.
- The console also tells its CPU profiler and its object registry about jobs and managers. Ariel does not: neither has a reader,
  and its own versions of those calls do nothing (`razor_cpu.c`, `ulobjmgr.c`).
- Compute sequences stop by name, in the size, in `initialize` and in the tables. Title I asks for none.
- A worker thread or semaphore that cannot be made is a stop; the console ignores it.
- Priorities are recorded by Ariel's threads, not applied (`pthread_thread.c`), as for every title thread.

## Test

`system/test_job_manager.c`, on Ariel's own thread and semaphore code: 47 checks, among them title I's sizes and settings, 0xf00
elements each run once on workers with the title's name, 2000 steps of jobs, barriers and a wait, the limits, the errors, the
two priorities, and two stops. Controls, `JOBMGR_MUTATION`, each failing one check: 1 a barrier holds nothing; 2 a wait returns
at once; 3 every element gets index 0. `setPersistentThreadCount` above 0 and a release with jobs still running are not tested.

## Open

- Whether title I ever clears "UseTbb". On a board run, the `[call]` lines of this library or their absence tell.
- The name of the compute factory's function.
