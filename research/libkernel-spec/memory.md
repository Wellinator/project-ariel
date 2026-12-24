# libkernel spec: memory

Scope: the 21 memory functions of libkernel that the two titles import (direct memory, flexible
memory, virtual ranges, protection, queries, and the sanitizer / module-segment hooks that the
bundled `libc.prx` asks for), as the two reference emulators model them, and the mapping Ariel
proposes on Linux under `sdk/PROPOSAL-title-loader.md` option 4A and `tests/loader/README/steps-1-3.md` step 1.
Sources, both read-only and evidence level 3 per `docs/PS5-ALIGNMENT.md`: AnyPS5 commit `6c1efc7`
(GPL-2.0-only; paths relative to its root, mostly `core/libs/prx/libkernel/DirectMemory/`) and
Kyty commit `4733b7e` (paths relative to its root, mostly `source/emulator/src/Kernel/Memory.cpp`).
Kyty is a PS4 emulator: where its values differ from AnyPS5 they are given, but they describe the
PS4. Behaviour is described in our own words; no code is copied.

Parts (each stands alone; the functions keep their names as section titles):

- [memory-model.md](memory-model.md): cross-cutting facts (error codes, 16 KiB page, pool sizes, protection bits, map flags, address and offset choice, memory type, GPU visibility), the Ariel model (option 4A) and the summary table of the 21 functions.
- [memory-allocate.md](memory-allocate.md): AllocateDirectMemory, AllocateMainDirectMemory, CheckedReleaseDirectMemory, DirectMemoryQuery, GetDirectMemorySize, the two sanitizer replace tables, InternalMemoryGetModuleSegmentInfo, IsAddressSanitizerEnabled, IsStack.
- [memory-map.md](memory-map.md): MapDirectMemory (with "A fixed map over mappings" and "Cuts"), MapNamedDirectMemory, MapNamedFlexibleMemory, MapNamedFlexibleMemoryInternal.
- [memory-ranges.md](memory-ranges.md): Mlock, Mprotect, Munmap, ReleaseDirectMemory, ReserveVirtualRange, SetVirtualRangeName, VirtualQuery.
