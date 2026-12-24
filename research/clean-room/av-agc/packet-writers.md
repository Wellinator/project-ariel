# libSceAgc clean-room specification: the wait, DMA_DATA and COPY_DATA writers (sections 3.6 to 3.8)

Part of the [libSceAgc clean-room specification](../av-agc.md) (index; the section numbers are the
whole specification's).

## 3.6 sceAgcDcbWaitRegMem (`VmW0Tdpy420`) and sceAgcAcbWaitRegMem (`htn36gPnBk4`)

`uint32_t *sceAgcDcbWaitRegMem(cb *buf, uint8_t size, uint8_t compareFunction, uint8_t operation,
uint8_t cachePolicy, const volatile void *address, uint64_t reference, uint64_t mask, uint32_t
pollCycles)`; `uint32_t *sceAgcAcbWaitRegMem(cb *buf, uint8_t size, uint8_t compareFunction, uint8_t
cachePolicy, const volatile void *address, uint64_t reference, uint64_t mask, uint32_t pollCycles)`
(signatures: AnyPS5 and Kyty agree for the Dcb form, rank 5; the console rows fit the register
arguments, rank 4). The CP waits until (`*address` & mask) compares true with reference; `size` 0
is a 32-bit wait, 1 a 64-bit one. Returns the address of the frame's first dword.

**The console's frame** (prosper `agcbuild_DcbWaitRegMem_b` and
`agcbuild_AcbWaitRegMem_b`, 64-bit waits; rank 4; the reference, mask and poll were stack arguments
the oracle left undefined), 16 dwords:

| dwords | Dcb form | meaning (sources) |
|---|---|---|
| 0-3 | `0xc0027904 0x342`, then the tag | SET_UCONFIG_REG (0x79) of 2 registers at uconfig 0x342 = SQ_THREAD_TRACE_USERDATA_2/3 (0x30d08, Mesa `gfx10.json`), header bit 2 RESET_FILTER_CAM: a thread-trace tag, value `0xc802 << 16 | address bits 32-47`, then address bits 0-31 |
| 4 | `0xc0079300` | WAIT_REG_MEM64 (0x93, PAL `gfx9_plus_merged_pm4_it_opcodes.h`), 9 dwords |
| 5 | control | dword 1: FUNCTION [2:0], MEM_SPACE [5:4] = 1, OPERATION [7:6], ENGINE_SEL [9:8], CACHE_POLICY [26:25] (Mesa `src/amd/common/sid.h` WAIT_REG_MEM_*; field table Mesa `packets/cp_pm4_table_data_gfx11.json` as cited in `agc_submit.c`) |
| 6-7 | address | the poll address (bits 31:3 / 63:32) |
| 8-11 | undefined | reference (64-bit), mask (64-bit) |
| 12 | poll | the poll interval (16 bits) |
| 13-15 | `0xc0017904 0x342 0xc8000000` | the closing tag: SET_UCONFIG_REG of 1 register, value `0xc8000000` |

The Acb row is the same frame with header low byte 0 (no RESET_FILTER_CAM: `0xc0027900`,
`0xc0017900`), dword 1 with no engine and no operation, the reference from dword 8.

Facts drawn from the rows (rank 4):
- the operation argument lands as bit 0 -> ENGINE_SEL bit 8 and bits 1-2 -> OPERATION bits 6-7;
  the cache policy is masked to 2 bits; compare is written as is;
- the tag carries the address as given; the wait's address field is consistent with the low three
  bits cleared (the 64-bit form's field is bits 31:3);
- a size past 1 (rows a, c of both forms): the answer is **null** and nothing is written;
- `sceAgc{Dcb,Acb}WaitOnAddressGetSize` with an undefined argument answers 56 bytes (14 dwords,
  `agc_size_*WaitOnAddress`); Ariel's tests take 64 for size 1 and 56 for size 0, so the 32-bit
  frame is 14 dwords: 4 tag + 7 wait + 3 closing (rank 4 for 56, the assignment to size 0 Ariel's).

The 32-bit frame (no console row): WAIT_REG_MEM (0x3c, Mesa `sid.h` PKT3_WAIT_REG_MEM,
`ac_emit_cp_wait_mem`), 7 dwords: dword 1 as above, address low / high, reference, mask, poll.
Its tag value and its operation encoding: N6; the poll scale: N7.

Ariel's rules (kept unless section 7 says otherwise): the address is written as given (a null
address is the fence placeholder that `sceAgcWaitRegMemPatchAddress` fills later; title A builds
`(scratch, 0, 3, 0, 0, NULL, 1, 0xffffffff, 400)`, rank 2); compare above 6 stops (7 is reserved in
the field table and never ends); an operation past its bits stops; the Acb form writes ENGINE_SEL 0
(the compute engine has no PFP; `agc_submit.c` refuses bit 8 on the compute queue). Size past 1:
null (both forms, the console). Unaligned addresses: N8.

## 3.7 sceAgcDcbDmaData (`WmAc2MEj6Io`) and sceAgcAcbDmaData (`-RnpfpxIhec`)

`uint32_t *sceAgcDcbDmaData(cb *buf, uint8_t engine, uint8_t dst, uint8_t dstCachePolicy, uint64_t
dstAddress, uint8_t src, uint8_t srcCachePolicy, uint64_t srcAddress, uint32_t numBytes, uint8_t
waitForPrevious, uint8_t writeConfirm, uint8_t blockEngine)`; the Acb form without `engine` and
`blockEngine` (AnyPS5, rank 6; the register arguments' positions fit the console rows, rank 4).
DMA_DATA, 7 dwords, header `0xc0055000` (rows; PKT3_DMA_DATA 0x50, `sdk/include/ariel/pm4.h`
[K-NVD]); sizes 0x1c bytes (`agc_size_*DmaData`, rank 4).

- dword 1 (field positions: `sdk/include/ariel/pm4.h` and Mesa `sid.h`): ENGINE_SEL bit 0 = `engine`
  bit 0; SRC_CACHE_POLICY 13-14 = `srcCachePolicy` & 3; DST_SEL 20-21 = `dst` & 3; DST_CACHE_POLICY
  25-26 = `dstCachePolicy` & 3; SRC_SEL 29-30 = `src` & 3; CP_SYNC 31 = `blockEngine` (Dcb only;
  never set in the Acb rows).
- dwords 2-3 the source, 4-5 the destination, as given (rows).
- dword 6 (Mesa `sid.h` DMA_DATA command word, gfx9+): BYTE_COUNT 0-25 = `numBytes`; SAS 26 = `src`
  bit 2 (rows); DAS 27 = `dst` bit 2 (rows); SAIC 28 = `src` bit 3 and DAIC 29 = `dst` bit 3 (no row
  has bit 3: AnyPS5, rank 6, at Mesa's positions); RAW_WAIT 30 = `waitForPrevious`; bit 31: N9.
- Stops (Ariel's choice, no row covers them): a flag past 1, a byte count past 26 bits.

## 3.8 sceAgcDcbCopyData (`1rZSWUv1IRc`) and sceAgcAcbCopyData (`qzMN2XKGA4k`)

`uint32_t *f(cb *buf, uint8_t dst, uint8_t dstCachePolicy, uint64_t dstAddress, uint8_t src, uint8_t
srcCachePolicy, uint64_t srcAddressOrImmediate, uint8_t itemSize, uint8_t writeConfirm)` (AnyPS5,
rank 6; register arguments fit the rows, rank 4). COPY_DATA, 6 dwords, header `0xc0044000` (rows;
`sdk/include/ariel/cmdbuf.h` PM4_OP_COPY_DATA 0x40, Mesa `sid.h`); size 0x18 (rank 4).

- dword 1 (Mesa `sid.h`: COPY_DATA_SRC_SEL [3:0], COPY_DATA_DST_SEL [11:8], COUNT_SEL bit 16,
  WR_CONFIRM bit 20, ENGINE bit 30; the cache policies at 13-14 and 25-26 as the rows show):
  - Dcb: SRC_SEL = (`src` >> 1) & 0xf, DST_SEL = (`dst` >> 1) & 0xf (rows).
  - Acb: SRC_SEL = `src` & 0xf, DST_SEL = `dst` & 0xf, no ENGINE (rows).
  - SRC_CACHE_POLICY 13-14 = `srcCachePolicy` & 3, DST_CACHE_POLICY 25-26 = `dstCachePolicy` & 3
    (rows); COUNT_SEL = `itemSize` and WR_CONFIRM = `writeConfirm` (stack arguments; COUNT_SEL was
    set in every row by what lay there; AnyPS5's mapping, rank 6); Dcb ENGINE: N10.
- dwords 2-3 the source or immediate, 4-5 the destination, as given (rows).
- Title C (`eboot.bin+0x5e60060..`, rank 2): `sceAgcAcbCopyData(buf, 2, 3, va, 9, 3, 0, 1, 0)` four
  times (GPU timestamp, COPY_DATA_TIMESTAMP 9 to TC_L2 2, 64-bit) -> dw1 `0x06016209`; its graphics
  twin `sceAgcDcbCopyData(buf, 4, 3, va, 0x12, 3, 0, 1, 0)`. RADV's TOP_OF_PIPE timestamp
  (`radv_write_timestamp` -> `ac_emit_cp_copy_data(COPY_DATA_TIMESTAMP, COPY_DATA_DST_MEM, ...,
  WR_CONFIRM | COUNT_SEL)`) is `0xc0044000 0x00110509 0 0 va`: the Acb form with dst 5, src 9,
  item 1, confirm 1 must give exactly those words.
- Stops (Ariel's choice): `itemSize` or `writeConfirm` past 1. An immediate wider than the item: N11.
