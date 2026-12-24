# libkernel_write_throttling: sceKernelWriteThrottlingStatus (title E lot 3, 2026-11-25)

Scope: `sceKernelWriteThrottlingStatus` (`YFC3dBBipj8`), which title E's executable imports from
the library `libkernel_write_throttling`. It is a library name of its own: the row in
`system/libs/nid_table.c` carries that name, and nothing else is registered (the loader binds an
import by library name and NID; no module table lists library names, as with
`libkernel_sync_on_address` and `libkernel_unity`). The function lives in
`system/libs/kernel_file.c`, beside the file calls, where the source puts it.

Source, evidence level 3, read, not copied: AnyPS5 5e58891
`core/libs/prx/libkernel/File/src/Stdio.cpp:1438-1443`, its test
`core/libs/tests/GuestFilesystem.cpp:817-821`, its note `docs/dev/debt/libkernel.md:216`. AnyPS5
6c1efc7 `Stdio.cpp:1355-1359` writes the same values but has no null check. Rank 6.

## The model

The status is four 64-bit words. AnyPS5 reports "no write throttling" for a host SSD with no write
budget: the first word `UINT32_MAX`, the other three 0. Its note has two PS5 results (firmware
11.60, a payload process): EINVAL `0x80020016` for a null status, and ESRCH `0x80020003`, with
nothing written, for a good one. A title's process was not measured and may get another answer.
Not known: whether the console's first word is a rate or what is left of a budget, and what the
other three are.

Ariel's storage (the board's own disk) has no write budget either, so the answer is AnyPS5's:
class A, the title's own storage state, nothing offline about it.

- `int sceKernelWriteThrottlingStatus(uint64_t status[4])`: null EINVAL `0x80020016`; else the
  four words written (`0xFFFFFFFF`, 0, 0, 0) and 0. An unmapped pointer is not detected (Ariel's
  convention; AnyPS5 5e58891 answers EFAULT, its note: not measured).

## Title E's call (`eboot.bin`, read statically)

One call site, `eboot.bin+0xb7338e8`: the title zeroes a 32-byte buffer on its stack, calls, and on
a result of 0 takes the first word shifted left by 16 (times 64 KiB); on any other result it takes
`0x4B000001`. By AnyPS5's note, the title sorts that byte count into one of five tiers. The last
threshold is `0x4AF00000`; the failure value and `UINT32_MAX` are both in the top tier. So both
Ariel's answer and a failure give the title its top tier; the ESRCH the payload process saw would
too. Inside its function the call is unconditional; when the title runs that function was not traced
statically. Either way no named stop is on this path.

## Test

`system/test_files` (`throttle_faults`: the four words, the fifth untouched, null EINVAL) and a
control that runs it on two defective stand-ins (the first word 0, the title's lowest tier; a null
status taken as success), each of which must show faults.

## Open

- The console's answer for a title process (the measured ESRCH was a payload process).
- What the first word means on hardware, and the other three words.
