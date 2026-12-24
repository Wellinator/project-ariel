# Import coverage: the functions nothing supplies, class A libraries (libSceAgc to libSceUserService)

Part of [import-coverage](../import-coverage.md).

## The functions, by library

Every function nothing supplies at the recount, by name; `{A C}` marks the titles that import it
when it is not all four; `[data]` a data object.

**libSceAgc** (A, 86): sceAgcAcbAcquireMemGetSize {A C}, sceAgcAcbAtomicGdsGetSize {A C},
sceAgcAcbAtomicGds_0900 {A C}, sceAgcAcbAtomicMem {A C}, sceAgcAcbAtomicMemGetSize {A C},
sceAgcAcbCondExec {A C}, sceAgcAcbCondExecGetSize {A C}, sceAgcAcbCopyData {A C},
sceAgcAcbCopyDataGetSize {A C}, sceAgcAcbDispatchIndirect {A C}, sceAgcAcbDispatchIndirectGetSize {A
C}, sceAgcAcbDmaDataGetSize {A C}, sceAgcAcbEventWriteGetSize {A C}, sceAgcAcbJump {A C},
sceAgcAcbJumpGetSize {A C}, sceAgcAcbMemSemaphore {A C}, sceAgcAcbPopMarker {A C},
sceAgcAcbPrimeUtcl2 {A C}, sceAgcAcbPrimeUtcl2GetSize {A C}, sceAgcAcbPushMarker {A C},
sceAgcAcbPushMarkerSpan {A C}, sceAgcAcbQueueEndOfShaderActionGetSize {A C}, sceAgcAcbResetQueue {A
C}, sceAgcAcbRewind {A C}, sceAgcAcbRewindGetSize {A C}, sceAgcAcbSetFlip {A C}, sceAgcAcbSetMarker
{A C}, sceAgcAcbSetMarkerSpan {A C}, sceAgcAcbSetWorkloadComplete {A C},
sceAgcAcbSetWorkloadStreamInactive {A C}, sceAgcAcbSetWorkloadsActive {A C},
sceAgcAcbWaitOnAddressGetSize {A C}, sceAgcAcbWaitUntilSafeForRendering {A C},
sceAgcBranchPatchSetThenTarget_0300 {C}, sceAgcCbBranch {A C}, sceAgcCbBranchGetSize {A C},
sceAgcCbCondWrite {A C}, sceAgcCbCondWriteGetSize {A C}, sceAgcCbMemsetExclusive {A C},
sceAgcCbQueueEndOfPipeActionGetSize {A C}, sceAgcCbSetShRegistersDirectGetSize {A C},
sceAgcCbSetUcRegisterRangeDirect {A C}, sceAgcCbSetUcRegisterRangeDirectGetSize {A C},
sceAgcCbSetUcRegistersDirect {A C}, sceAgcCbSetUcRegistersDirectGetSize {A C},
sceAgcDcbAcquireMemGetSize {A C}, sceAgcDcbCopyData {A C}, sceAgcDcbCopyDataGetSize {C},
sceAgcDcbDispatchIndirectGetSize {C}, sceAgcDcbDmaDataGetSize {A C}, sceAgcDcbDrawIndexAutoGetSize
{A C}, sceAgcDcbDrawIndirectGetSize {A C}, sceAgcDcbEventWriteGetSize {C}, sceAgcDcbJumpGetSize {A
C}, sceAgcDcbRewind {A C}, sceAgcDcbRewindGetSize {A C}, sceAgcDcbSetBaseDrawIndirectArgsGetSize {A
C}, sceAgcDcbSetCxRegisterDirect {A C}, sceAgcDcbSetCxRegisterDirectGetSize {A C},
sceAgcDcbSetCxRegistersIndirectGetSize {A C}, sceAgcDcbSetNumInstancesGetSize {A C},
sceAgcDcbSetPredicationDisableGetSize {A C}, sceAgcDcbSetShRegisterDirect {A C},
sceAgcDcbSetShRegisterDirectGetSize {A C}, sceAgcDcbSetShRegistersIndirectGetSize {A C},
sceAgcDcbSetUcRegisterDirect {A C}, sceAgcDcbSetUcRegisterDirectGetSize {A C},
sceAgcDcbSetUcRegistersIndirectGetSize {C}, sceAgcDcbStallCommandBufferParserGetSize {A C},
sceAgcDcbWaitOnAddressGetSize {C}, sceAgcDcbWriteDataGetSize {A C}, sceAgcFuseShaderHalves_0200 {A B
C}, sceAgcGetFusedShaderSize_0080 {A B C}, sceAgcGetGsOversubscription {A C}, sceAgcGetGsPrimPayload
{A C}, sceAgcGetSemaphoreLabel {A C}, sceAgcGetShaderInstrumentation {A C},
sceAgcJumpPatchSetTarget_0300 {A C}, sceAgcSetAmmSemaphoreMemory {A C},
sceAgcSetCxRegIndirectPatchSetNumRegisters {C}, sceAgcSetNop {A}, sceAgcSetPacketPredication {C},
sceAgcSetSemaphoreMemory {C}, sceAgcSetShaderInstrumentation {A C},
sceAgcUpdateInterpolantMapping_10000 {A C}, sceAgcUpdatePrimState {A C}. The 40 `*GetSize`
supplied in lot 12a (2026-11-10); the other 46 split into lots 12b-d (`TODO/part3-title-h-libc-agc.md`).

**libSceJson2** (A, 28): _ZN3sce4Json11Initializer9terminateEv {C},
_ZN3sce4Json5Array9push_backERKNS0_5ValueE {A C}, _ZN3sce4Json5Value10referArrayEv {A C},
_ZN3sce4Json5Value11referObjectEv {A C}, _ZN3sce4Json5Value3setENS0_9ValueTypeE {A C},
_ZN3sce4Json5Value9serializeERNS0_6StringE {A C}, _ZN3sce4Json5ValueC1EPKc {A C},
_ZN3sce4Json5ValueC1ERKNS0_6ObjectE {A C}, _ZN3sce4Json5ValueC1Eb {A C}, _ZN3sce4Json5ValueC1Ed {A
C}, _ZN3sce4Json5ValueC1El {A C}, _ZN3sce4Json5ValueC1Ev {A C}, _ZN3sce4Json6Object5clearEv {A C},
_ZN3sce4Json6ObjectaSERKS1_ {A C}, _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm {A C},
_ZN3sce4Json6StringC1Ev {A C}, _ZN3sce4Json6StringaSERKS1_ {A C}, _ZNK3sce4Json5Array4backEv {A C},
_ZNK3sce4Json5Array4sizeEv {A C}, _ZNK3sce4Json5Value10getBooleanEv {A C},
_ZNK3sce4Json5Value10getIntegerEv {A C}, _ZNK3sce4Json5Value7getRealEv {A C},
_ZNK3sce4Json5Value7getTypeEv {A C}, _ZNK3sce4Json5Value8getArrayEv {A C},
_ZNK3sce4Json5Value9getObjectEv {A C}, _ZNK3sce4Json5ValueixEPKc {A C}, _ZNK3sce4Json5ValueixEm {A
C}, _ZNK3sce4Json6String6lengthEv {A C}. All 28 supplied in lot 7 (2026-11-10).

**libSceAgcDriver** (A, 18): sceAgcDriverAgrSubmitMultiDcbs {A C},
sceAgcDriverGetShaderDebuggingStatus {A C}, sceAgcDriverGetSubmitValidationConfig {A C},
sceAgcDriverGetSubmitValidationMode {A C}, sceAgcDriverIsCaptureInProgress {A C},
sceAgcDriverIsSubmitValidationEnabled {A C}, sceAgcDriverIsTraceInProgress {A C},
sceAgcDriverRegisterWorkloadStream {A C}, sceAgcDriverRequestCaptureStart {A C},
sceAgcDriverRequestCaptureStop {A C}, sceAgcDriverSetSubmitValidationConfig {A C},
sceAgcDriverSetSubmitValidationMode {A C}, sceAgcDriverSetValidationErrorOutputFrequency {A C},
sceAgcDriverSubmitAcb {A C}, sceAgcDriverSubmitMultiAcbs {A C}, sceAgcDriverSubmitMultiDcbs {A C},
sceAgcDriverTriggerCapture {A C}, sceAgcDriverUnregisterWorkloadStream {A C}.

**libSceAmpr** (A, 8): sceAmprAprCommandBufferDestructor {C}, sceAmprCommandBufferClearBuffer {C},
sceAmprCommandBufferDestructor {C}, sceAmprCommandBufferGetCurrentOffset {C},
sceAmprCommandBufferGetSize {C}, sceAmprCommandBufferWriteKernelEventQueue_04_00 {C},
sceAmprMeasureCommandSizeReadFile {C}, sceAmprMeasureCommandSizeWriteKernelEventQueue_04_00 {C}.
All eight supplied in lot 6 (2026-11-10).

**libSceVideoOut** (A, 6): sceVideoOutAddVblankEvent {C}, sceVideoOutAdjustColor_ {B},
sceVideoOutColorSettingsSetGamma_ {B}, sceVideoOutGetVblankStatus {C},
sceVideoOutInitializeOutputOptions {C}, sceVideoOutSubmitChangeBufferAttribute2 {A}. All six
supplied in lot 5 (2026-11-10).

**libSceLibcInternalExt** (A, 5): free {H}, malloc {H}, posix_memalign {H},
sceLibcInternalBacktraceForGame, sceLibcInternalHeapErrorReportForGame. All 5 supplied in lot 9
(2026-11-10).

**libSceSaveData_native** (A, 4): sceSaveDataBackup {A}, sceSaveDataConvert {C},
sceSaveDataGetConvertProgress {C}, sceSaveDataTransferringMountPs4 {A}. All 4 supplied in lot 8
(2026-11-10).

**libScePosix** (A, 3): inet_pton {A C}, recvmsg {A}, sendmsg {A}. All 3 supplied in lot 10
(2026-11-10).

**libSceRazorCpu** (A, 3): sceRazorCpuJobManagerDispatch {A C}, sceRazorCpuJobManagerJob {A C},
sceRazorCpuJobManagerSequence {A C}.

**ulobjmgr** (A, 2): _sceUlobjmgrRegisterObject {A C}, _sceUlobjmgrUnregisterObject {A C}.

**libSceAudioOut2** (A, 1): sceAudioOut2PortGetState {C}. Supplied in lot 11 (2026-11-10).

**libScePad** (A, 1): scePadSetAngularVelocityBiasCorrectionState {C}. Supplied in lot 11
(2026-11-10).

**libSceSystemService** (A, 1): sceSystemServiceLoadExec {A C H}. Supplied in lot 11 (2026-11-10).

**libSceUserService** (A, 1): sceUserServiceGetForegroundUser {H}. Supplied in lot 11 (2026-11-10).
