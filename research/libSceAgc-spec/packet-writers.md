# libSceAgc specification: the packet writers title A calls

Part of the [libSceAgc specification](../libSceAgc-spec.md) (index).

## sceAgcDcbSetCxRegistersIndirect, sceAgcDcbSetShRegistersIndirect, sceAgcDcbSetUcRegistersIndirect

- Signature: `uint32_t *f(CommandBuffer *buf, const ShaderRegister *regs, u32 count)` (AnyPS5
  `DcbState/src/Registers.cpp:27,45,62`; OpenAGC `src/cb_builders.c:602`). Context, SH or uconfig
  registers from an array of `{u32 offset, u32 value}` pairs in the title's memory, read when the
  command processor reaches the packet. The three differ only in the opcode.
- **The packet** is the GFX10 LOAD_CONTEXT_REG_INDEX (opcode `0x9F`, mesa `sid.h`
  `PKT3_LOAD_CONTEXT_REG_INDEX` "GFX8+") in its offset_and_data form, as AMD's own driver
  describes it (PAL `c5e8000`, `src/core/hw/gfxip/gfx9/chip/gfx9_plus_merged_f32_pfp_pm4_packets.h`
  `PM4_PFP_LOAD_CONTEXT_REG_INDEX`; `gfx9CmdUtil.cpp`: "offset_and_data: read count pairs of
  relative offset and value pairs, write at each indicated offset"): dword 1 `index` bit 0 (0 =
  direct address) and the address bits 2-31, dword 2 the address's high half, dword 3 `reg_offset`
  (16 bits, unused here) and `data_format` bit 31 (1 = offset_and_data), dword 4 `num_dwords`, 14
  bits, the number of pairs. The offsets are relative to the context register space (`0x28000`).
  Mesa emits only the other form (offset_and_size, `ac_emit_cp_load_context_reg_index`). SH:
  LOAD_SH_REG_INDEX (`0x63`, mesa `PKT3_LOAD_SH_REG_INDEX`), offsets from `0xB000`; its `index`
  field is 1 bit on GFX10.1 and 2 on 10.3 (PAL `gfx101` / `gfx103Plus`), 0 (direct address) in
  both. Uconfig: LOAD_UCONFIG_REG_INDEX (`0x64`, PAL `IT_LOAD_UCONFIG_REG_INDEX`; not in mesa),
  offsets from `0x30000`. Same five dwords for the three (PAL `PM4_PFP_LOAD_SH_REG_INDEX`,
  `PM4_PFP_LOAD_UCONFIG_REG_INDEX`).
- **What a console wrote** (prosper `agcbuild_DcbSetCxRegistersIndirect_a-c`): header
  `0xc0039f00`, the address's low two bits cleared and its high half whole, `0x80000000`, the
  count kept to 14 bits, nothing refused. These are PAL's fields exactly: the console's AGC writes
  the AMD packet. The Sh and Uc rows (`agcbuild_DcbSet{Sh,Uc}RegistersIndirect_a-c`) are the same
  words with headers `0xc0036300` and `0xc0036400`.
- **On the board** (`tests/plans/graphics.tests` `uv-pairs`, `tests/graphics/tri_uv_test --load-pairs`,
  `20261107-213039-phase3`): the two SPI_PS_INPUT_CNTL entries of the varyings test as pairs
  `{0x191, v0} {0x192, v1}`, loaded after a SET_CONTEXT_REG of the swapped table: every judged
  pixel right (flat exact, smooth within one step), so both pairs reached their registers and the
  count is in pairs. The control (`uv-pairs-ctl-swap`: the pairs swapped, the SET_CONTEXT_REG right)
  wrong in every iteration, seen. SH (`uv-shpairs`, `20261107-213931-phase3`): the VS's six
  argument SGPRs (the triangle's corners) as pairs over a SET_SH_REG of the other triangle: every
  pixel right, the control (pairs of the other triangle) seen. Uconfig (`uv-ucpairs`,
  `20261107-214309-phase3`): VGT_PRIMITIVE_TYPE (`0x242`) = 4 (triangle list) as one pair over
  the SDK's SET_UCONFIG_REG_INDEX index 1 of a point list: every pixel right, the control (the
  pair a point list) seen. RADV writes that register only with index 1 on GFX10; the load has no
  index and one triangle list drew right (other primitive types not tried). What the CP does
  with an offset outside the space was not tried (it could hang the ring).
- **Title A**: the arrays it passes hold plain context offsets: the first call
  (`eboot.bin+0x11d6d8a`) 2 pairs `0x203 = 0` (DB_SHADER_CONTROL) and `0x8f = 0`
  (CB_SHADER_MASK), `gfx10.json`.
- Ariel (`agc_cb.c`): the console's words. As an observation it reads the pairs when the packet
  is written (only if the memory is mapped: the console reads nothing there), logs the first
  calls and reports an offset at or above `0x400` (outside the context space). The array's
  memory must be visible to the GPU when the buffer runs; that is checked at submission (not
  written yet).
- **Title A**'s first SH array (`eboot.bin+0x11d7216`, 11 pairs): a compute shader's
  `COMPUTE_PGM_LO/HI` (0x20c-0x20d), 0x22a twice (`COMPUTE_SHADER_CHKSUM`, first `0x280000f0` then a
  checksum-like value, as in the headers), `COMPUTE_PGM_RSRC1/2`, `COMPUTE_PGM_RSRC3` (0x228),
  `COMPUTE_NUM_THREAD_X/Y/Z` = 64, 1, 1 and `COMPUTE_TMPRING_SIZE` (0x218, `0xB860` in
  `gfx10.json`; this line said `COMPUTE_RESOURCE_LIMITS`, which is 0x215) = `0x500`.
- Test (`system/test_agc_cb.c`, 62 checks with the others): the three console rows for each of
  the three writers (the bogus addresses not read), a real array decoded with PAL's field
  positions, the array untouched; control: one console word changed gives exactly one mismatch.

## sceAgcCbSetShRegisterRangeDirect

- Signature: `uint32_t *f(CommandBuffer *buf, u32 offset, const u32 *values, u32 count)` (AnyPS5
  `Cb/src/Registers.cpp:25`). `count` consecutive SH registers from `offset` (dwords from
  `0xB000`). The packet is SET_SH_REG (`0x76`, [K-NVD] `PACKET3_SET_SH_REG`, the SDK's
  `ariel_cmd_set_sh_regs()`): count field `count`, dword 1 the offset, then the values.
- **What a console wrote** (prosper `agcbuild_CbSetShRegisterRangeDirect_c`): header
  `0xc0007600` for a count of 0 (AnyPS5 refuses that count), no shader-type bit, the offset kept to
  16 bits. GetSize answered `(count + 2) * 4`. Rows a and b (a bogus values pointer with a count)
  have no words: the console reads the values.
- **Title A** (`eboot.bin+0x3a5702`): `(buf, 0x240, values, 8)`, COMPUTE_USER_DATA_0-7
  (`gfx10.json` `0xB900`), after the compute shader's registers.
- **Title B**: its own wrapper around the call (its executable at `+0x16bba20`, read 2026-11-09)
  checks the values pointer for 4-byte alignment only, passes a null one through with a count, and
  hands the returned packet to its caller, which writes the values itself. That only works if the
  console skips the copy for a null pointer (level 3, read from the title, not measured).
- Ariel (`agc_cb.c`): as the console; a null values pointer reserves the body, zeroed (what the
  console leaves there is not known; the title writes it). Stops: a count above the header's 14
  bits (not measured). Test (`test_agc_cb.c`, 68 checks with the others): the
  console row, three values decoded with the kernel's layout, the two stops.

## sceAgcCbDispatch

- Signature: `uint32_t *f(CommandBuffer *buf, u32 x, u32 y, u32 z, u32 modifier)` (AnyPS5
  `Cb/src/Dispatch.cpp:11`); the modifier is the shader's (its specials `+ 0x10`). The packet is
  DISPATCH_DIRECT (`0x15`, [K-NVD]): x, y, z, then COMPUTE_DISPATCH_INITIATOR (`gfx10.json`: bit 0
  COMPUTE_SHADER_EN, 3-4 ORDERED_APPEND_ENBL / _MODE, 5 USE_THREAD_DIMENSIONS, 6 ORDER_MODE, 13
  TUNNEL_ENABLE, 15 CS_W32_EN).
- **What a console wrote** (prosper `agcbuild_CbDispatch_a-c`): header `0xc0031500`, x, y, z
  whole, the initiator `(modifier & 0xa038) | 0x41` (AnyPS5 throws on the other bits, the console
  drops them). **No SHADER_TYPE bit** in the header, which RADV sets on the gfx ring (mesa
  `radv_cmd_buffer.c` `PKT3_SHADER_TYPE_S(1)`) and the SDK too.
- **On the board** (`tests/agc/agc_cs --console-dispatch`, `tests/plans/agc.tests`): the console's packet
  runs two of title A's compute shaders right on the gfx ring, a 1M-dword copy and a
  1024-workgroup prefix sum (`20261107-215103-part2`). The copy shader's modifier `0x21` holds
  USE_THREAD_DIMENSIONS: with it the dimensions are **thread counts**: workgroup counts ran 1/64
  of the copy (16,384 of 1,048,576 dwords, `20261107-215017-part2`), thread counts all of it. A
  title passing that modifier passes threads.
- **Title A**'s first dispatch (`eboot.bin+0x11d7628`): `(buf, 96, 1, 1, 0x1)`.
- Ariel (`agc_cb.c`): the console's words. Test (`test_agc_cb.c`, 72 checks with the others): the
  three console rows, the kept initiator bits by name; control: one console word changed gives
  exactly one mismatch.

## sceAgcDcbPushMarker, sceAgcDcbPopMarker

- Signatures: `uint32_t *f(CommandBuffer *buf, const char *str, u32 color)` and `uint32_t
  *f(CommandBuffer *buf)` (AnyPS5 `DcbState/src/Marker.cpp:62,66`). Debug markers for a GPU
  capture.
- **Pop, what a console wrote** (prosper `agcbuild_DcbPopMarker_a-c`, the same for any argument):
  `0xc0017904 0x00000342 0xc2000000`: SET_UCONFIG_REG with RESET_FILTER_CAM (bit 2, mesa `sid.h`
  `PKT3_RESET_FILTER_CAM_S`) of SQ_THREAD_TRACE_USERDATA_2 (`0x30d08`, `gfx10.json`), the
  thread-trace user-data port that RADV writes the same way on GFX10 for its RGP markers (mesa
  `radv_dgc.c` `dgc_emit_sqtt_userdata`). The value's layout is the console's own, not mesa's
  `rgp_sqtt_marker_user_event`. The Acb form (`agcbuild_AcbPopMarker`) has header `0xc0017900`.
- **Push**: no console words (the oracle has no row; the string pointer is read). AnyPS5 writes a
  NOP with the text and flag bits of its own.
- **On the board** (`tests/agc/agc_cs --marker-pop`, `20261107-215626-part2`): the console's pop words
  before a dispatch, no thread trace running: the CP takes them, the copy right.
- **Title A** (`eboot.bin+0x11d7253`): `sceAgcDcbPushMarker(buf, "Sync", 0)` after its first
  dispatch.
- Ariel (`agc_cb.c`): Pop = the console's words. Push = a NOP ([K-NVD] `PACKET3_NOP`) holding the
  text, NUL-terminated and padded to dwords, which the CP skips: debug data a console capture
  tool would not read (a deviation of no effect on the GPU). A text of `0xfff0` bytes or more stops
  the run. Test (`test_agc_cb.c`, 79 checks with the others): the pop words, the push NOP's size,
  text and padding, a null text.

## sceAgcDcbEventWrite

- Signature: `uint32_t *f(CommandBuffer *buf, u8 eventType, const void *address)` (AnyPS5
  `DcbFlow/src/Sync.cpp:32`, Kyty `Graphics.cpp:1996`). One EVENT_WRITE ([K-NVD]
  `PACKET3_EVENT_WRITE`, 0x46); the type is a VGT_EVENT_TYPE (`gfx10.json`, 6 bits).
- **What a console wrote** (prosper `agcbuild_DcbEventWrite_a-c`): two dwords, `0xc0004600` and
  the type alone, the address (non-null in every row) not written. Type 1 is
  SAMPLE_STREAMOUTSTATS1, a sample event, written plainly too.
- **EVENT_INDEX** (bits 8-11): 4 for CS/VS/PS_PARTIAL_FLUSH (7, 15, 16), as mesa
  `ac_cmdbuf.h` `ac_cmdbuf_event_write_predicate` and AnyPS5 (`0x400`) both write; no console
  row covers them. 0 for the rest, as the console rows.
- **PIXEL_PIPE_STAT_CONTROL/DUMP** (0x38, 0x39): AnyPS5 writes index 1 and the address (three
  body dwords, GetSize 16), mesa writes CONTROL with index 1 and no address (`ac_cmdbuf.c`) and
  DUMP with an address only on GFX11 (`radv_query.c`). No console row: the run stops on them,
  as on a type above 0x3f.
- **Title A** (`eboot.bin+0x3ad9e1`): `sceAgcDcbEventWrite(buf, 0x10, NULL)`, a
  PS_PARTIAL_FLUSH after the "Sync" marker.
- Ariel (`agc_cb.c`) writes as above. Test (`test_agc_cb.c`, 89 checks with the others): the
  three console rows, index 4 on the three partial flushes, stops on 0x38, 0x39 and 0x40, no
  stop on 0x3f; control: one console word changed gives exactly one mismatch.

## sceAgcDcbSetIndexSize_0600

- Signature: `uint32_t *f(CommandBuffer *buf, u8 indexSize, u8 cachePolicy, u8
  perInstanceObjectId)` (AnyPS5 `DcbDraw/src/IndexBuffer.cpp:38`; the plain
  `sceAgcDcbSetIndexSize` at `:28` lacks the third argument).
- **What a console wrote** (prosper `agcbuild_DcbSetIndexSize_a-c`, the plain form): three dwords,
  `0xc0017a00 0x20000243` and `(indexSize & 3) | (cachePolicy & 3) << 6 | 0x400`:
  SET_UCONFIG_REG_INDEX (0x7a, mesa `sid.h`) with index 2 of VGT_INDEX_TYPE (`0x3090c`), the packet
  RADV writes for it on GFX9+ (`radv_cmd_buffer.c` `radeon_set_uconfig_reg_idx(..,
  R_03090C_VGT_INDEX_TYPE, 2, ..)`). The value is in the VGT_DMA_INDEX_TYPE layout (`gfx10.json`):
  INDEX_TYPE bits 0-1 (16, 32, 8 bits), RDREQ_POLICY bits 6-7 (LRU, stream, bypass), REQ_PATH bit
  10. RADV writes INDEX_TYPE only.
- perInstanceObjectId: AnyPS5 puts it in bit 14 (DISABLE_INSTANCE_PACKING in mesa's GFX10.3
  layout, not in `gfx10.json`); no console row. The run stops on a non-zero value, and on index
  type 3 (no enum value; AnyPS5 refuses it).
- **Title A** (`eboot.bin+0x11d6f29`): `(buf, 0, 0, 0)`, 16-bit indices, LRU: `0x400`. The
  console's RDREQ_POLICY and REQ_PATH bits, which RADV does not write, meet the board at the
  title's first indexed draw.
- Test (`test_agc_cb.c`, 100 checks with the others): the three console rows, the two stops, a
  control that 16-bit with bypass does not stop, and one console word changed gives exactly one
  mismatch.

## sceAgcDcbSetNumInstances

- Signature: `uint32_t *f(CommandBuffer *buf, u32 numInstances)` (AnyPS5
  `DcbDraw/src/Instancing.cpp:11`).
- **What a console wrote** (prosper `agcbuild_DcbSetNumInstances_a-c`): `0xc0002f00` and the
  count as it is (the low half of a 64-bit argument): NUM_INSTANCES (0x2f, mesa `sid.h`), the packet
  RADV writes before its draws (`radv_cmd_buffer.c`). Ariel writes the same.
- **Title A** (`eboot.bin+0x11d757d`): 1 instance.
- Test (`test_agc_cb.c`, 104 checks with the others): the header and the three rows.

## sceAgcDcbDrawIndex

- Signature: `uint32_t *f(CommandBuffer *buf, u32 indexCount, const void *indexAddress, u64
  modifier)` (AnyPS5 `DcbDraw/src/DrawIndexed.cpp:12`).
- **What a console wrote** (prosper `agcbuild_DcbDrawIndex_a-c`): six dwords, `0xc0042700`, the
  count, the address low and high as they are, the count again, the initiator. DRAW_INDEX_2 (0x27,
  mesa `sid.h`) in RADV's order on GFX10 (`radv_cmd_buffer.c`: max_index_count, index_va, index_va
  >> 32, index_count, DI_SRC_SEL_DMA | NOT_EOP); the console puts the count in max_index_count too.
- **The initiator** (VGT_DRAW_INITIATOR, `gfx10.json`): SOURCE_SELECT 0 (DMA) and NOT_EOP (bit 5)
  from the modifier's bit 8, AnyPS5's reading (`Command/src/Draw.cpp` `DrawInitiator`), which
  gives the three rows. RADV sets NOT_EOP on GFX10 between merged draws. AnyPS5 drops the flag
  when the modifier's bit 32 is set; no row covers bits above 31: the run stops on one.
- **Title A** (`eboot.bin+0x11d711a`): `(buf, 6, <index buffer>, 0x40000000)`: six 16-bit
  indices, two triangles; bit 30 does not reach the packet (initiator 0).
- Test (`test_agc_cb.c`, 110 checks with the others): the three rows, bit 8 alone gives NOT_EOP,
  every other low bit dropped, the stop on bit 32 and a control that `0xffffffff` does not stop;
  one console word changed gives exactly one mismatch.

## sceAgcDcbDrawIndexAuto

- NID `Yw0jKSqop+E`. Signature: `uint32_t *f(CommandBuffer *buf, u32 indexCount, u64 modifier)`
  (AnyPS5 `DcbDraw/src/DrawIndexed.cpp:22`): a draw of `indexCount` vertices with no index
  buffer.
- **What a console wrote** (prosper `agcbuild_DcbDrawIndexAuto_a-c`): three dwords, `0xc0012d00`,
  the count, and 2 for each modifier tried. DRAW_INDEX_AUTO (0x2D, mesa `sid.h`) as RADV writes it
  (`radv_cmd_buffer.c`: vertex_count, `V_0287F0_DI_SRC_SEL_AUTO_INDEX | use_opaque`): SOURCE_SELECT
  2 (AUTO_INDEX), and NOT_EOP from the modifier's bit 8 unless its bit 32 is set (AnyPS5
  `DrawInitiator`, which gives the three rows; none has bit 8 set). The console took row c's bits
  above 31, which AnyPS5 refuses: Ariel takes them, as the console did. The walk accepts the packet
  (3 dwords) and checks the programs it runs, as for DRAW_INDEX_2.
- **Title A** (`eboot.bin+0x11d733f`): `(buf, 4, 0x40000000)`, four times in its fourth buffer.
- Test (`test_agc_cb.c`, 188 checks with the others): the three rows word for word; the control,
  bit 8, gives NOT_EOP with AUTO_INDEX (`0x22`); bit 32 drops it.

## sceAgcCbNop

- NID `LtTouSCZjHM` (name: prosper `hle_agc.cpp`). Signature: `uint32_t *f(CommandBuffer *buf,
  u32 sizeInDwords)` (AnyPS5 `Cb/src/Sync.cpp:13`). Padding the CP skips.
- **What a console wrote** (prosper `agcbuild_CbNop_b`, size 1): `0xffff1000`, a NOP with count
  0x3fff, mesa `sid.h` `PKT3_NOP_PAD` ("header-only version"). `sceAgcCbNopGetSize(4)` is 16 on a
  console: the size counts the whole packet.
- Ariel (`agc_cb.c`): size 1 as the console; 2 to 0x4001 a NOP of that total size with a zero
  body (AnyPS5 `WriteNop`; the console's body words are not known, the CP does not read them);
  size 0 and sizes past the 14-bit count stop.
- **Title A** (`eboot.bin+0x3addf5`): 10 dwords, into a command-buffer structure on its stack
  (a region it then fills, it seems).
- Test (`test_agc_cb.c`, 116 checks with the others): size 1, size 4, the two stops, a control
  that size 2 does not stop.

## sceAgcDcbWriteData

- Signature: `uint32_t *f(CommandBuffer *buf, u8 dst, u8 cachePolicy, u64 address, const void
  *data, u32 numDwords, u8 increment, u8 writeConfirm)` (AnyPS5 `DcbFlow/src/Memory.cpp:59`,
  Kyty `Graphics.cpp:2061`).
- **No console words**: the oracle has only GetSize, 16 bytes + 4 per dword
  (`agc_size_DcbWriteData`): the 4-dword WRITE_DATA head and the data.
- **The packet**: WRITE_DATA (0x37, [K-NVD]); dw1 in PAL's `PM4_PFP_WRITE_DATA`: dst_sel bits 8-11
  (0 register, 2 TC_L2, 5 memory), addr_incr bit 16 (1 = do not increment), wr_confirm bit 20,
  cache_policy bits 25-26, engine_sel bits 30-31 (0 ME, 1 PFP); dw2-3 the address; then the
  data. The argument mapping is AnyPS5's (`Command/src/Memory.cpp` `WriteData`), level 2: dst bit
  0 -> engine_sel, dst bits 1-4 -> dst_sel, increment -> bit 16, writeConfirm -> bit 20,
  cachePolicy -> bits 25-26. RADV writes dst_sel 5 with wr_confirm (`ac_emit_cp_write_data`).
- **Title A** (`eboot.bin+0x3ade24`): `(scratch, 4, 0, 0, &value, 1, 0, 1)`: ME, TC_L2,
  confirm, one dword, address 0, into a command buffer on its stack after a 10-dword
  `sceAgcCbNop`, followed by `sceAgcCbReleaseMem` and `sceAgcDcbWaitRegMem` with null addresses:
  the fence pattern prosper's `hle_agc.cpp` records for another title (a label in a NOP, the
  three packets built with null addresses, then patched by the `*PatchAddress` functions).
- **On the board** (`tests/agc/agc_cs --label-write`, `20261107-223021-part2`): that WRITE_DATA (ME,
  TC_L2, confirm) after the console's dispatch writes the label; the control (the same packet
  with a NOP header, `--label-control`) leaves its first value.
- Ariel (`agc_cb.c`): as above, dst_sel 2 and 5 taken; register, GDS and preemption
  destinations, an unaligned address, no data, 0 dwords and a packet past the count field stop.
  Address 0 is written as it is; the submission must refuse a packet still pointing at 0.
- Test (`test_agc_cb.c`, 128 checks with the others): a PFP / memory / no-increment / confirm /
  bypass head, RADV's head, title A's call, four stops and a control that does not stop.

## sceAgcDcbWaitRegMem

- Signature: `uint32_t *f(CommandBuffer *buf, u8 size, u8 compareFunction, u8 operation, u8
  cachePolicy, const void *address, u64 reference, u64 mask, u32 pollCycles)` (AnyPS5
  `DcbFlow/src/Sync.cpp:24`).
- **What a console wrote** (prosper `agcbuild_DcbWaitRegMem_b`, a 64-bit wait; reference, mask and
  poll are stack arguments the oracle left undefined), 16 dwords: a thread-trace tag `0xc0027904
  0x342` (SET_UCONFIG_REG with RESET_FILTER_CAM of SQ_THREAD_TRACE_USERDATA_2/3: `0xc802 << 16 |
  address >> 32`, address low), WAIT_REG_MEM64 (0x93, PAL) of 9 dwords with dw1 = the function,
  MEM_SPACE bit 4, the operation as `(op & 1) << 8 | (op & 6) << 5` and `policy & 3`, the address
  with its low bits cleared, reference, mask, poll; and the closing tag `0xc0017904 0x342
  0xc8000000`.
- **Size 0** (no row): the same frame with WAIT_REG_MEM (0x3c, mesa `ac_emit_cp_wait_mem`, 7
  dwords), 14 dwords in all (the 56 bytes the console's WaitOnAddress size functions answer), under
  the tag `0xc801 << 16` (Ariel's reading: no row). The operation is encoded in both sizes as the
  64-bit row shows: bit 0 to ENGINE_SEL (bit 8), bits 1-2 to OPERATION (bits 6-7).
- **A size above 1** (rows a and c, sizes `0x11` and `0x22`): null, nothing written.
- **The poll interval** is `pollCycles / 40` held at `0xffff` in both sizes: the console's
  AcquireMem has that scale and clamp (`agcbuild_AcbAcquireMem_a`), and the wait row shows `0xffff`
  from an undefined stack value.
- **Title A** (`eboot.bin+0x3ade7c`): `(scratch, 0, 3, 0, 0, NULL, 1, 0xffffffff, 400)`: a
  32-bit wait for the label to equal 1, address to be patched (the fence of
  `sceAgcDcbWriteData`); its poll word is 10.
- Ariel (`agc_cb.c`, written again 2026-12-22 from `research/clean-room/av-agc/packet-writers.md` 3.6): the
  console's frame; the tag keeps the address as given, the poll address has its low bits cleared (3
  in the 64-bit form, 2 in the 32-bit one), so an unaligned address does not stop; null is kept for
  the patch; the policy is masked to 2 bits as the console did. Stops: compare above 6 (7 is
  reserved: the wait never ends) and an operation argument above 7.
- **At submission** (`agc_submit.c` `wait_operation_stop()`, decided 2026-12-22): a WAIT_REG_MEM or
  WAIT_REG_MEM64 whose OPERATION (dword 1 bits 6-7) is not 0 stops the run by name, with the
  operation, the engine and the address, and the buffer is not submitted. AMD PAL's
  `gfx9_plus_merged` headers list 1 on the ME and 2 on the PFP as undefined, and 1 on the PFP as a
  write, wait, write on registers, whose address dwords can be register offsets: it may hang the
  GPU, and none was measured on gfx1013. The title's argument reaches these bits from 2 up; 1 only
  selects the PFP. The known titles pass 0. Before, such a wait was left on the GPU
  (`sdk/PROPOSAL-compute-queue/amendment-2.md`, W3, superseded).
- Test: `test_agc_cb.c` (rows b of both forms word for word, the 32-bit frame, sizes above 1, the
  operation in both sizes, the cleared address bits, the poll's scale and clamp, the stops with
  controls); `test_agc_submit.c` (the operation stop on the MEC, the ME and the PFP; control m45,
  without it).

## sceAgcGetDataPacketPayloadAddress_0090

- Signature: `int f(uint32_t **addr, uint32_t *cmd, int type)` (AnyPS5
  `Misc/src/PacketInfo.cpp:20`, Kyty `Graphics.cpp:1699`, prosper `hle_agc.cpp`). No console words.
- **Type 1** (a register packet): `cmd + 2`, past the header and the register offset; the three
  references agree.
- **Type 0** (a NOP data packet): the references differ. AnyPS5 answers `cmd + 1` (null for the
  header-only `0xffff1000`); prosper answers `cmd + 2`, measured on another running title, whose
  writes overran a word it keeps in `cmd[1]` with `cmd + 1` and which ran with `cmd + 2`. Ariel
  follows that title's behaviour, `cmd + 2` (level 2).
- **Title A** (`eboot.bin+0x3adebd`; its wrapper clears `edx`, type 0) asks for the payload of
  its 10-dword `sceAgcCbNop` and rounds it up to 8 bytes for its fence label. With either answer
  the label lies in the NOP's body.
- Ariel (`agc_cb.c`): a null or unaligned pointer, a word that is not a type-3 packet, a type-0
  packet with no dword at `cmd + 2` and any other type stop (prosper refuses other types; no
  title has been seen asking).

## The fence's address patches

- `sceAgcWriteDataPatchSetAddressOrOffset(cmd, u64 address)` (`fPSCdQxgpSw`): WRITE_DATA dw2-3.
- `sceAgcWaitRegMemPatchAddress(cmd, address)` (`3KDcnM3lrcU`): `cmd` is the whole frame
  `sceAgcDcbWaitRegMem` returned; the tag (`0xc801/0xc802 << 16 | address >> 32`, address low)
  and the WAIT_REG_MEM(64) dw2-3.
- `sceAgcQueueEndOfPipeActionPatchAddress(cmd, address)` (`0fWWK5uG9rQ`): RELEASE_MEM dw3-4.
- Signatures and field positions: AnyPS5 `Patch/src/WaitRegMem.cpp` and
  `QueueEndOfPipeAction.cpp`; prosper `hle_agc.cpp` (~3480) records the same pattern for another
  title and checks each header before writing. No console words.
- **Title A** (`eboot.bin+0x3aded7..0x3adeed`): builds the label write, release and wait in a
  scratch buffer, copies them into its command buffer, finds the label and patches the three
  packets in that order.
- Ariel (`agc_cb.c`): each function checks that the packet is the one Ariel's writer built
  (the header; for the wait the whole frame, as AnyPS5's `ValidateWait`) and stops otherwise: a
  patch on the wrong words would corrupt the stream silently. An unaligned address (4 bytes, 8
  for a 64-bit wait or a 64-bit release) stops; the wait's writer clears the low bits instead, as
  the console's does, and no console row covers a patch.
- Test (`test_agc_cb.c`, 156 checks with the others): title A's fence built, its payload found,
  the label inside the NOP, the three patches, only the address words changed; each patch on
  the wrong packet, an unaligned label, a damaged closing tag, type 2 and the header-only NOP
  stop; the control (the three patches on the right packets) does not.

## sceAgcSuspendPoint

- NID `h9z6+0hEydk`. `int f(void)`. The point where the title lets the system suspend it
  (prosper `hle_agc.cpp`: a TRC suspend point, no out-parameters, no state the title sees;
  AnyPS5 `Misc/src/Suspend.cpp`: the driver's suspend point, then 0; Kyty: 0).
- Ariel (`agc.c`): no suspend and resume, answers 0. Test: `test_agc.c` (28 checks).
- **Title A** (`eboot.bin+0x11b3e38`) calls it after recording its first frame's work.

## sceAgcDcbSetFlip

- NID `YUeqkyT7mEQ`. Signature: `uint32_t *f(CommandBuffer *buf, u32 videoOutHandle, s32
  displayBufferIndex, u32 flipMode, s64 flipArg)` (AnyPS5 `DcbState/src/Display.cpp`, Kyty
  `Graphics.cpp:2134`). The flip the system carries out when the GPU reaches that point.
- **What a console did** (prosper `agcbuild_DcbSetFlip_a-c`, three handles, in a
  process that seems to have opened no video-out port): answered null and wrote
  nothing. Ariel does the same for a port that is not open (level 3 for that case). What a
  console writes for an open port is not known.
- Both emulators write a NOP of their own (AnyPS5 header `0xc004105c`, Kyty `IT_NOP` / `R_FLIP`,
  then handle, index, mode, argument) that their submission reads. Ariel writes its own NOP
  (`system/libs/agc_private.h`, `sdk/PROPOSAL-agc-runtime.md` 1A): 7 dwords, count 5, then a
  magic `0x50494c00` (its first byte 0, so no marker text can match it), handle, index, mode and
  the 64-bit argument. The CP skips it; Ariel's submission will call the video-out flip once the
  work before it is done (2A). A deviation of encoding only: the title never reads the words.
- **Title A** (`eboot.bin+0x11b3f85`): port 1, its buffer index, mode 4 or a mode from its
  settings (3 on the board), `flipArg` with bit 63 set; it ignores the result.
- Stops: a mode out of 1..6, an index out of -2..15 (`sceVideoOutSubmitFlip`'s checks). Whether
  the index names a registered buffer is checked when the flip is carried out: the title may
  register buffers between recording and submitting.
- Test (`test_agc_cb.c`, 170 checks with the others): the closed port's null with nothing
  written, the packet word by word, a blank flip, the stops, and two controls (an empty marker
  is 2 dwords; index -2 with mode 6 does not stop).

## sceAgcDcbWaitUntilSafeForRendering

- NID `MWiElSNE8j8`. Signature: `uint32_t *f(CommandBuffer *buf, u32 videoOutHandle, u32
  displayBufferIndex)` (AnyPS5 `DcbFlow/src/Control.cpp:57`). The work after it may write the
  display buffer only once that buffer is off the screen.
- **What a console did** (prosper `agcbuild_DcbWaitUntilSafeForRendering_a-c`, three
  handles, in a process that seems to have opened no video-out port): answered null and wrote
  nothing, as for `sceAgcDcbSetFlip`. Ariel does the same for a port not open (level 3). What a
  console writes for an open port is not known.
- AnyPS5 writes a NOP of its own (header `0xc0021018`, then handle, index, 0) that its submission
  reads. Ariel writes its own private NOP (`system/libs/agc_private.h`,
  `sdk/PROPOSAL-agc-runtime.md` 1A): 4 dwords, count 2, the magic `0x54494100` (first byte 0, as
  the flip's), handle, index. The CP skips it; the submission holds the work after it
  (libSceAgcDriver-spec, "The rendering wait").
- **Title A** (`eboot.bin+0x11d76d9`, after a marker "waitUntilSafeForRendering"): port 1, the
  buffer it renders into next (1, 2, 0, 1 in its first frames).
- Stops: an index past 15.
- Test (`test_agc_cb.c`, 185 checks with the others): the closed port's null with nothing
  written, the packet word by word, index 16 stops and the control, 15, does not.

## sceAgcDcbResetQueue

- NID `TRO721eVt4g`. Signature: `uint32_t *f(CommandBuffer *buf, u32 op, u32 state)` (AnyPS5
  `DcbFlow/src/Control.cpp:39`, Kyty `Graphics.cpp:1806`).
- **What a console wrote** (prosper `agcbuild_DcbResetQueue_b`), 13 dwords, the start returned:
  `0xffff1000` (a header-only NOP, mesa `sid.h` `PKT3_NOP_PAD`); a thread-trace tag `0xc0027904
  0x342` and two values (the frame of `sceAgcDcbWaitRegMem`); LOAD_CONTEXT_REG_INDEX `0xc0039f00 0 0
  0x80000000 0`: offset_and_data, address 0, **no pairs**, so it loads nothing (the layout of
  `sceAgcDcbSetCxRegistersIndirect`); the closing tag `0xc0017904 0x342 0xcea00000`. The Acb form
  (`agcbuild_AcbResetQueue_b`) is the two tags alone (headers `0xc0027900`, `0xc0017900`), no NOP
  and no load.
- **No word clears state.** The emulators differ from the console and from each other: AnyPS5
  writes CLEAR_STATE (`0x12`) with `state` as its body, Kyty a NOP (`R_DRAW_RESET`) that its own
  CP model reads as a reset to its default state. Ariel follows the console.
- Where op and state go in the tag is read from that one row: `0xce20 << 16 | op`, then `state <<
  2` fit it, and nothing separates that from other readings (level 3). The tag is thread-trace
  user data (SQ_THREAD_TRACE_USERDATA_2/3), inert with no trace running.
- **Title A** (`eboot.bin+0x11b4128`, through a wrapper at `0x3a5c10`): `(buf, 0x3ff, *state)`,
  `state` being the word whose address it gave `sceAgcInit_0090` (in its bss, which a console
  leaves 0: the call is `(0x3ff, 0)`, as Kyty's check expects), on each command buffer it has
  just rewound, before its first marker ("MainLoop 1").
- Stops: op past 12 bits, state past 4 (AnyPS5's checks; the console's are not known).
- **On the board** (`tests/agc/agc_cs --reset-queue`, `20261108-080230-part2`): title A's 13 words
  between the dispatch's SH state and its DISPATCH_DIRECT: the CP takes the empty load and the
  copy of 1 048 576 dwords is right.
- Test (`test_agc_cb.c`, 177 checks with the others): row b word for word, the start returned and
  nothing written past 13 dwords; title A's call differs in the two tag words only (the control:
  the check sees changed words); the stops and a control that does not stop.

