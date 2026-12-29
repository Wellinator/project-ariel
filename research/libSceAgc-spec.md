# libSceAgc specification (Part III step 5, 2026-11-07)

What Ariel's own libSceAgc (`system/libs/agc*.c`, approved by `sdk/PROPOSAL-agc-runtime.md`, option 1A) does
for each function a PS5 title imports: the signature, the packet or structure it writes, what a console
was seen to write, the sources and their evidence level, the board runs. Split by subject on
2026-11-23 (`docs/DOC-RULES.md`); the text is the original, in order. The sources and their ranks are
at the head of the first part.

Since 2026-12-22 the measured rows (prosper's `agcbuild_*` and `agc_size_*`) are not in the repository
(`THIRD-PARTY.md`). Where a "Test" line of these parts says that `test_agc_cb` compares a packet or a
size with the console's rows, that comparison runs only when `private/prosper-rows/agc_cb_rows.inc` is on
the PC (`workload_rows.inc` beside it for the workload markers' 12 packets, from a gist with no licence
stated). The check in the repository is `test_own_packets` and `test_packet_lengths`: Ariel's own
arguments against mesa's and the kernel's field definitions. The check counts are those of their dates.
Judged by the local rows alone: the values of the thread-trace tags (the pop marker, the queue reset, the
semaphore, the three multi draws) and `sceAgcDcbGetLodStatsGetSize`. Checked only against this
specification, no public source: the draw location `0x280` for "none", `0x80` and the opcode `0x3a` of
`sceAgcDcbDrawIndexMultiInstanced`, the jumps' VMID 15, and the workload markers' tags, table address,
atomic command and policies.

- [sources-and-init](libSceAgc-spec/sources-and-init.md): The sources and their ranks,
  `sceAgcInit_0090`, the register-default tables (provenance, which version gets which; the data is
  in `research/clean-room/agc-defaults.md`), `sceAgcGetIsTrinityMode`.
- [command-buffer-and-shaders](libSceAgc-spec/command-buffer-and-shaders.md): The command buffer object, `sceAgcCbReleaseMem`, `sceAgcDcbAcquireMem`, `sceAgcCreateShader`, `sceAgcCreatePrimState`, `sceAgcCreateInterpolantMapping_10000`.
- [packet-writers](libSceAgc-spec/packet-writers.md): The indirect register writers, dispatch, markers, event write, index size, draws, NOP, write data, wait reg mem, the fence patches, suspend point, flip, wait until safe for rendering, reset queue.
- [batch-1a-batch-3-lots-12a-12b](libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md): Batch 1a (2026-11-09), batch 3 for title H (`sceAgcInit`, `sceAgcGetRegisterDefaults`, `sceAgcLinkShaders`), lot 12a (the GetSize functions), lot 12b (the direct register and flow writers).
- [lots-12c-12d](libSceAgc-spec/lots-12c-12d.md): Lot 12c-1 (the compute COPY_DATA), lot 12d-1 (shader and state functions JobManager imports), lot 12d-2 (shader fusion), lot 12d-3 (patches, semaphore memory, SetNop, packet predicate).
- [fusion-and-pixel-pipe-stat](libSceAgc-spec/fusion-and-pixel-pipe-stat.md): Title I (2026-12-23): `sceAgcFuseShaderHalves`, the form before `_0200`; the occlusion counts, `sceAgcDcbEventWrite` of PIXEL_PIPE_STAT_DUMP and the system's set-up for it.
- [class-a](libSceAgc-spec/class-a.md): Class A steps 1 to 4 (2026-11-13 and 2026-11-14): the Acb markers and flow writers, atomic and semaphore writers, flip, rendering wait and workload markers, the two that stay unbound.
- [context-state-op-and-board](libSceAgc-spec/context-state-op-and-board.md): `sceAgcDcbContextStateOp_0100`, the four operations (read, not implemented), and "On the board" (the run identifiers of title A).
