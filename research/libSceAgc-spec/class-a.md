# libSceAgc specification: class A, the Acb writers (steps 1 to 4)

Part of the [libSceAgc specification](../libSceAgc-spec.md) (index).

## Class A, step 1: the Acb markers and flow writers (2026-11-13)

The offline order of 2026-11-13 (`research/import-coverage/status.md`, status) starts with the 20
libSceAgc functions titles A and C import that nothing supplied. This step writes ten of them;
the other ten are listed at the end. Code: `system/libs/agc_cb.c` (end of file); the console's
words are prosper's `agcbuild_Acb<name>_a-c` rows (commit `3ea5cb9`, level 3; the two oracle
files are kept in `private/references/prosper-3ea5cb9`); field positions from mesa's GFX11 table
for the compute engine (`packets/cp_pm4_table_data_gfx11.json`, the `mec` packets); signatures
from AnyPS5 `5e58891` `Acb/src/{Control,Dispatch,Sync}.cpp`, each register argument confirmed by
the rows.

- **AcbPopMarker** (`6mFxkVqdmbQ`): `0xc0017900 0x342 0xc2000000` for any argument, the Dcb
  form's words with no RESET_FILTER_CAM bit. **AcbPushMarker** (`cpCILPya5Zk`): no row; the Dcb
  form's NOP with the text.
- **AcbPushMarkerSpan** (`8Kly1JrJUlw`), **AcbSetMarker** (`xAeBOa0A3kk`), **AcbSetMarkerSpan**
  (`pxx-GoOSdw4`): no row, no other source than AnyPS5 (level 2): the span is the push with
  `length` bytes of text (not NUL-terminated), the set forms are the push then the pop, the push
  returned. Debug data, inert on the GPU: the push's deviation. Stops: a null text with a length,
  a length of `0xfff0` or more.
- **AcbResetQueue** (`JrtiDtKeS38`, row b): 7 dwords, the Dcb form's two tags alone
  (headers `0xc0027900` and `0xc0017900`), no NOP and no load. AnyPS5 writes a NOP of its own that
  its driver reads as a reset; the console's words clear nothing.
- **AcbJump** (`e1DFTg+Sd8U`): `(buf, cachePolicy, target, size)`, no mode. `0xc0023f00`, the
  target with its low two bits cleared, its high half, then `size & 0xfffff | (policy & 3) << 28 |
  0x0f900000` in all three rows: CHAIN [20], VALID [23], VMID [27:24] in the `mec`
  INDIRECT_BUFFER. The compute jump always chains (the Dcb form takes CHAIN from its mode, with
  `0x0f200000`).
- **AcbCondExec** (`qyM2bxYFPAk`): the Dcb form's words in all three rows; dw3 (the `mec`
  packet's CACHE_POLICY [26:25]) 0.
- **AcbDispatchIndirect** (`j3EtxFkSIhQ`): `(buf, args, modifier)`, the compute engine's form:
  `0xc0021600`, the arguments' address whole (an unaligned one taken), its high half, then
  `sceAgcCbDispatch`'s initiator `(modifier & 0xa038) | 0x41`; the graphics form takes an offset
  from SET_BASE.
- **AcbRewind** (`DwICrVxerkY`): no row; `sceAgcDcbRewind`'s words (AnyPS5 sends both to one
  writer, level 2), the console's size 8.
- **The submission** (`agc_submit.c`, compute walk): takes COND_EXEC, the compute
  DISPATCH_INDIRECT (4 dwords, its 12 bytes of group counts GPU-visible, the compute program
  checked as for a direct dispatch) and follows INDIRECT_BUFFER on the CPU as the graphics walk
  does (`sdk/PROPOSAL-dcb-jump.md` 1B; the packet does not reach the GPU, so which form gfx1013's
  compute engine takes is not measured). COND_INDIRECT_BUFFER still stops, as on the graphics
  queue. The graphics walk refuses the compute DISPATCH_INDIRECT (no SET_BASE).
- Test: `test_agc_cb.c` (344): the 11 rows word for word with a control that changes one word,
  the Dcb pop's header as the control for the Acb one, the push equal to the Dcb push, the span's
  bytes, the set forms, REWIND with VALID set and clear, the four writers moving by their console
  sizes, five stops and three controls. `test_agc_submit.c` (204): the class's packets pass in a
  compute buffer; arguments outside GPU memory and a clear REWIND stop; the graphics walk refuses
  the compute dispatch (control); an Acb jump is followed (three packets counted, the word after
  it never read), its unmapped target stops, and the Dcb form unchained reads that word
  (control). Unbound 227 -> 217 (A 159, C 147; class A 20 -> 10). Not seen on the board: no title
  has been seen calling them.
- **Left, the next step**: AcbAtomicMem (`agcbuild_AcbAtomicMem_a-c`), AcbAtomicGds
  (`_a-c`, OpenAGC's layout), AcbMemSemaphore (`_a-c`, the same words as the Dcb form's rows), the
  submission learning ATOMIC_MEM / ATOMIC_GDS / MEM_SEMAPHORE; AcbPrimeUtcl2 (the rows show five
  arguments where AnyPS5 has three: `cache_perm` from the first, the address from the third with
  its low 16 bits cleared, `requested_pages` from the fourth, the second not written: read a
  title's call site first); AcbSetFlip, AcbWaitUntilSafeForRendering (rows: null for a port not
  open; open port as the Dcb forms) and the three AcbSetWorkload* (rows: null for a stream not
  registered). `sceAgcCbMemsetExclusive` stays unbound (lot 12b: no source for its shader).

## Class A, step 2: the Acb atomic and semaphore writers (2026-11-14)

Two of the ten left. Code: `system/libs/agc_cb.c` (end of file); the words are prosper's rows
(`3ea5cb9`); field positions from mesa's GFX11 table (`mec` ATOMIC_MEM) and Linux v6.12
`drivers/gpu/drm/amd/amdgpu/nvd.h:109-113` (MEM_SEMAPHORE; mesa has only its opcode). The
argument order was read in titles A and C's `libSceJobManager.prx`, the only module importing
them: its imports go through a table of 16-byte thunks with no direct call or relocated pointer to
them found, so the calls' arguments are not visible, but the thunks show how the job manager's own
order maps onto the export's.

- **AcbAtomicMem** (`XKKuA6VkSRc`): `(buf, atomicOp, command, address, cachePolicy, srcData,
  compareData, loopInterval)`, 9 dwords `0xc0071e00`. The order is the console's, not AnyPS5's
  (`Acb/src/Memory.cpp:37` has cachePolicy before the address): in the rows the third register
  argument is the 64-bit address (dw2-3) and the fifth the source data (dw4-5); the job manager's
  thunk (`+0x9ea0`: `mov eax, ecx; mov rcx, r8; mov r8d, eax`) swaps its fourth and fifth arguments,
  so the export's fourth is the 32-bit value AnyPS5 calls cachePolicy. dw1: atomic [6:0],
  command [11:8], cache_policy [26:25] from mesa (no row shows it: the three fourth arguments have
  their low two bits clear). compareData and loopInterval [12:0] come from the stack, where the
  oracle's harness leaves what it leaves (the Dcb rows show 1 and 0xfff there, the Acb rows 0 and
  0): written as mesa's fields; the CP reads them only to compare or loop.
- **AcbMemSemaphore** (`q4VuU-QsLOE`): `(buf, address, waitForMailbox, signalType, operation)`, 8
  dwords, the Dcb form's rows word for word, the pointer to the first returned. First the tag,
  SET_UCONFIG_REG of uconfig 0x342-0x343 (the register the console's wait and marker tags write):
  `0xc902` with the address's bits [47:32], then its low half whole. Then MEM_SEMAPHORE:
  the address with its low three bits cleared, its high half, and SEM_USE_MAILBOX [16],
  SEM_SEL_SIGNAL_TYPE [20], SEM_SEL [31:29] (nvd.h: 6 signal, 7 wait). Rows: bit 20 is signalType's
  bit 0. The console writes `operation & 7` and refuses nothing (AnyPS5 `Command/src/Control.cpp:32`
  refuses all but 6 and 7). waitForMailbox's low bit is clear in all three rows. The job manager's
  thunk (`+0xa110`) passes the operation last and 0 for both flags when it is 7.
- **The submission** (`agc_submit.c`, compute walk): ATOMIC_MEM passes when it is 9 dwords and its
  address is GPU-visible for the operation's width: 8 bytes when bit 5 is set (mesa
  `amd_cp_packets_gfx12.h` `V_1E1_GL2_OP_*`: the 64-bit operations 39-57 and 103-121, the 32-bit
  ones 7-27 and 71-89; gfx11's table gives no enum; AnyPS5's `(op & 0x60) == 0x60` takes the
  returning 64-bit ones for 32-bit). It stops for command 1 (a loop on the GPU until the compare is
  met, which the hang report does not name), a command past 3, and in a graphics buffer (only the
  compute form is written). MEM_SEMAPHORE stops by name: a wait holds the queue until another
  queue signals the same memory, and which one does that in title A or C has not been read; whether
  gfx1013's compute engine takes the packet is not known. The tag before it passes (uconfig 0x342).
- Test: `test_agc_cb.c` (353): the six rows word for word with a control that changes one word,
  the fields no row shows (cache_policy, compare data, the loop interval kept to 13 bits, USE_MAILBOX)
  each with a control, both writers moving by the console's sizes. `test_agc_submit.c` (208): a
  32-bit ATOMIC_MEM on the arena's last dword passes, a 64-bit one there stops, a looping one stops,
  a MEM_SEMAPHORE stops. Unbound 217 -> 215 (A 157, C 145; class A 10 -> 8). Not seen on the board.
- **AcbAtomicGds_0900 not written** (`gQkqkLttcpw`): the rows and OpenAGC's layout (through
  AnyPS5 `Acb/src/Control.cpp:35`) agree on dw2-dw4 (`(gdsOp & 1) << 8 | src & 0x3f`, the offset)
  and on dw1's low byte, but not on dw1 bit 16 (mesa `mec` ATOMIC_GDS atom_cmp_swap): row c
  sets it from control bit 9 as OpenAGC does, row a (bit 9 clear, bit 8 set) sets it too where
  OpenAGC writes nothing. Which control bits reach bit 16 is not settled by three rows; the trap
  stays until a source or the job manager's control values are read.
- **Left**: AcbAtomicGds_0900 (above), AcbPrimeUtcl2, AcbSetFlip, AcbWaitUntilSafeForRendering,
  the three AcbSetWorkload* (as in step 1's list).

## Class A, step 3: the Acb flip, rendering wait and workload markers (2026-11-14)

Five of the eight left. Code: `system/libs/agc_cb.c` (end of file). The workload words were
**measured on a PS5** (firmware 13.60): the probe and its log are a public gist linked from AnyPS5
`5e58891` `docs/dev/debt/libSceAgc.md` ("sceAgcDcbSetWorkload*": `orezraey/befe7632...`,
`workload.c`, `workload.console.log`, `workload2.console.log`; read 2026-11-14). The gist
states no licence: what follows is facts learned from it, and none of its data is in the repository
(`THIRD-PARTY.md`; the 12 measured packets the test compared are local since 2026-12-22,
`private/prosper-rows/workload_rows.inc`). Field names from mesa's GFX11 table (`mec` WRITE_DATA,
ATOMIC_MEM) and the atomic enum from mesa's generated `amd_cp_packets_gfx12.h` (`V_1E1_GL2_OP_*`).

- **AcbSetFlip** (`ebixW91gpPw`), **AcbWaitUntilSafeForRendering** (`GPbUp9jXQa8`): prosper's
  rows (`_a-c`, in a process with no video-out port open) answer null and write nothing, as the
  Dcb forms'. Signatures: AnyPS5 `Acb/src/Control.cpp:74,83` (the Dcb forms' arguments); for an
  open port AnyPS5 writes its Dcb packets. Ariel writes the Dcb forms' private NOPs, with their
  stops (one body shared with `sceAgcDcbSetFlip` / `sceAgcDcbWaitUntilSafeForRendering`).
- **The compute submission does not carry them out**: the compute queue's worker (`run_cjob`) has
  marks for interrupts only, no flip at a mark and no gate. A flip or rendering wait in a compute
  buffer stops by name (`not_on_compute`). Carrying them out on a compute queue changes the
  submission model (`sdk/PROPOSAL-agc-runtime.md` 2A, `sdk/PROPOSAL-compute-queue.md`): a proposal
  first (rule 4).
- **AcbSetWorkloadsActive** (`rVOmPz2RBlg`, `(buf, stream, ids, count)`),
  **AcbSetWorkloadComplete** (`opR1JeJZCBU`, `(buf, stream, id)`),
  **AcbSetWorkloadStreamInactive** (`FcgdDM3MB+k`, `(buf, stream)`); signatures the probe's.
  - A stream `sceAgcDriverRegisterWorkloadStream` has not registered (or has unregistered): null,
    nothing written (measured for each case, the stream checked before the ids: a null list with
    an unregistered stream does not fault; prosper's rows agree). Registered: null for an id
    twice, an id of 64 or more, a count of 0 or of 64 (63 is taken), a null list, complete with id
    64. A null buffer faults on the console; Ariel stops by name.
  - Registered, the pointer to the first word is returned. Active, 18 dwords: SET_UCONFIG_REG of
    SQ_THREAD_TRACE_USERDATA_2/3 (`0xc0027900 0x342`) with `0xcc000000 | stream` and the mask's
    low half; a WRITE_DATA (`0xc0033700 0x06010000 0xc343 0`, mesa `mec`: dst_sel 0, a register;
    addr_incr [16]; cache_policy 3) of the high half to USERDATA_3 again; an ATOMIC_MEM
    (`0xc0071e00 0x267`: ATOMIC_SWAP_64, command 2) of the mask on the stream's word of a table at
    `0xfe003a000 + 8 * stream`, compare and loop 0. Complete, 12: the tag `0xc0017900 0x342`,
    `0xcd000000 + id * 32 + stream`, then the ATOMIC_MEM `0x275` (ATOMIC_AND_64) with `~(1 << id)`.
    Inactive, 9: active's tag and WRITE_DATA with an empty mask, no atomic.
  - The Dcb forms differ in the headers' low byte (`0x04`) and ATOMIC_MEM bit 30; no title imports
    them, so they are not written. The pointer given to the register call is never written
    (measured). The registration's codes in `workload2.console.log` agree with `agc_driver.c`
    (ids 1..31; registered again, even with a null pointer, `0x8a6c0033`).
  - **Submission**: the table is the console system's memory, which Ariel does not map; the
    tag's register write is one the submission has not seen on the GPU. Both stop by name (the
    WRITE_DATA to `0xc343`, the ATOMIC_MEM inside the table). A title that never registers a
    stream writes nothing and is not affected. Whether titles A and C register one is not known.
- Test: `test_agc_cb.c` (383): 12 measured packets word for word with a control that changes one
  word (local since 2026-12-22; the check in the repository is `test_own_packets`, with Ariel's own
  streams and ids); the measured nulls (unregistered, each refused argument) with nothing written,
  controls that do not answer null; the null-buffer stop and its control; the sizes; the Acb flip
  and wait equal to the Dcb forms (a control with another index), the closed port's null, the mode
  and index stops with controls. `test_agc_submit.c` (217): an Acb flip, an Acb wait, an inactive
  stream and a completed workload each stop with their names in the message; markers on a stream not
  registered write nothing and the buffer passes (control). Unbound 215 -> 210 (A 152, C 140; class
  A 8 -> 3). Not seen on the board.
- **Left**: AcbAtomicGds_0900 (step 2), AcbPrimeUtcl2 (step 1's list), `sceAgcCbMemsetExclusive`
  (lot 12b). Then a proposal for flips, rendering waits and the workload table on a compute queue.

## Class A, step 4: the last two stay unbound; the compute proposal waits (2026-11-14)

No code. The step read what was left to read and closed both functions as traps, with the reason.

- **Do titles A and C reach step 3's compute cuts?** Not in any run so far. The board logs under
  `captures/` (271 logs of `run-a`, `run-c` and `launcher-*`, 2026-11-07 to 2026-11-13) never log
  `sceAgcDriverRegisterWorkloadStream` (implemented since the 2026-11-09 commit, its first 256 calls logged),
  and no `[trap]` line names AcbSetFlip, AcbWaitUntilSafeForRendering or the three
  AcbSetWorkload* (traps until the 2026-11-14 commit). In both titles only `libSceJobManager.prx` imports
  them (`unbound33.tsv`), and the job manager reaches the Register stub only from an entry of
  another 16-byte jump table (`+0x5af0`). So the proposal for flips, rendering waits and the workload table on a compute queue
  waits until a run reaches one of them (the submission stops there by name).
- **The job manager's thunks** (`libSceJobManager.prx` of A, flat image of its PT_LOAD
  segments; GOT slots by NID from the DT_RELA / DT_JMPREL relocations, `ff 25` stubs, `e9`
  thunks): the libSceAgc imports sit in a table of 16-byte entries (`+0x9fb0` onward). No
  `call`, `jmp`, RIP-relative `lea` or RELATIVE relocation points at any entry, and the module
  exports 11 symbols, none of them in the table. The callers' arguments cannot be read
  statically there (step 2 found the same).
  - AcbPrimeUtcl2 has two entries: `+0x9ff0` (a plain jump) and `+0xa000`, which runs
    `shr r8, 0xc` first. The fifth argument register (the console's fourth argument after the
    buffer) is a byte size there, turned into 4 KiB pages: this confirms the rows' fourth
    argument is `requested_pages` (mesa `mec` PRIME_UTCL2 dw4 [13:0]).
  - AcbAtomicGds_0900 has one entry, `+0xa010`, a plain jump. No control values.
- **AcbPrimeUtcl2 stays unbound** (`szG7hz2yEhA`). The rows and mesa's table agree on
  `cache_perm` (first argument, dw1 [2:0]), the address (third argument, low 16 bits cleared,
  dw2-dw3) and `requested_pages` (fourth argument, dw4 [13:0]); the Acb form has no engine bits
  (the `mec` table has no `engine_sel`; the Dcb rows set dw1 bit 30). The **second argument** is
  written in no row, for the three values tried: bits 0 and 3 of each nibble of its low dword are
  never set, so a flag there (or a page-size choice that changes the alignment) is not ruled out,
  and mesa gives it no field. The address's high dword was zero in every row. AnyPS5's
  three-argument form (`Acb/src/Memory.cpp:49`) is not the console's.
- **AcbAtomicGds_0900 stays unbound** (`gQkqkLttcpw`). AnyPS5's mapping (`Acb/src/Control.cpp:35`:
  dw1 = control[7:0] | control bit 9 -> bit 16 | bit 5 -> bit 18 | bit 6 -> bit 19 | bit 17 when
  bit 5 is clear and mode is 1) gives rows b and c word for word, but not row a: a
  control with bit 8 set and bit 9 clear gives bit 16 set on the console where the
  mapping writes nothing. "Bit 8 or bit 9 -> bit 16" fits all three rows, but three rows do not
  close it. The rows also call `sceAgcAcbAtomicGds`, not the `_0900` form the titles import
  (AnyPS5 makes the first the second with control bit 7 cleared, a claim not checked here).
- **What would close them**: a probe on a PS5 (the way step 3's workload words were measured),
  or a run that reaches the trap with the argument registers in the `[trap]` line. Today the line
  names the function and the caller, not the arguments (`system/loader/trap.c:266`).
- Unbound stays 210 (class A 3: these two and `sceAgcCbMemsetExclusive`). Class A is closed:
  what is left of it waits for a source.

