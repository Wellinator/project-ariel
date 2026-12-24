# Import coverage: the functions nothing supplies, class C (dialogs) and class D (heavy data path)

Part of [import-coverage](../import-coverage.md). Same format as [class A](functions-class-a.md).

**libSceSaveDataDialog.native** (C, 10): sceSaveDataDialogClose {A C}, sceSaveDataDialogGetResult {A
C}, sceSaveDataDialogGetStatus {A}, sceSaveDataDialogInitialize {A B C},
sceSaveDataDialogIsReadyToDisplay {A C}, sceSaveDataDialogOpen {A B C},
sceSaveDataDialogProgressBarInc {A}, sceSaveDataDialogProgressBarSetValue {A C},
sceSaveDataDialogTerminate {A B C}, sceSaveDataDialogUpdateStatus {A B C}.

**libSceMsgDialog.native** (C, 9): sceMsgDialogClose {A}, sceMsgDialogGetResult {A C},
sceMsgDialogInitialize {A C}, sceMsgDialogOpen {A C}, sceMsgDialogProgressBarInc {A},
sceMsgDialogProgressBarSetMsg {A}, sceMsgDialogProgressBarSetValue {A}, sceMsgDialogTerminate {A C},
sceMsgDialogUpdateStatus {A C}.

**libSceWebBrowserDialog** (C, 9): sceWebBrowserDialogClose {C}, sceWebBrowserDialogGetResult {A C},
sceWebBrowserDialogInitialize {A C}, sceWebBrowserDialogOpen {A C},
sceWebBrowserDialogOpenForPredeterminedContent {A C}, sceWebBrowserDialogResetCookie {A C},
sceWebBrowserDialogSetCookie {A}, sceWebBrowserDialogTerminate {A C},
sceWebBrowserDialogUpdateStatus {A C}.

**libSceImeDialog** (C, 6): sceImeDialogAbort {A C H}, sceImeDialogGetPanelSizeExtended {C},
sceImeDialogGetResult {A C H}, sceImeDialogGetStatus {A C H}, sceImeDialogInit {A C H},
sceImeDialogTerm {A C H}.

**libSceSigninDialog** (C, 6): sceSigninDialogClose {C}, sceSigninDialogGetResult {A C},
sceSigninDialogInitialize {A C}, sceSigninDialogOpen {A C}, sceSigninDialogTerminate {A C},
sceSigninDialogUpdateStatus {A C}.

**libSceVrSetupDialog** (C, 6): sceVrSetupDialogClose {A}, sceVrSetupDialogGetResult {A},
sceVrSetupDialogInitialize {A}, sceVrSetupDialogOpen {A}, sceVrSetupDialogTerminate {A},
sceVrSetupDialogUpdateStatus {A}.

**libScePlayGoDialog** (C, 5): scePlayGoDialogGetResult {C}, scePlayGoDialogInitialize {C},
scePlayGoDialogOpen {C}, scePlayGoDialogTerminate {C}, scePlayGoDialogUpdateStatus {C}.

**libScePlayerInvitationDialog** (C, 5): scePlayerInvitationDialogGetResult {A},
scePlayerInvitationDialogInitialize {A C}, scePlayerInvitationDialogOpen {A C},
scePlayerInvitationDialogTerminate {A C}, scePlayerInvitationDialogUpdateStatus {A C}.

**libSceErrorDialog** (C, 4): sceErrorDialogInitialize {A}, sceErrorDialogOpen {A},
sceErrorDialogTerminate {A}, sceErrorDialogUpdateStatus {A}.

**libSceAjm** (D, 11): sceAjmBatchCancel {A}, sceAjmBatchErrorDump {A C}, sceAjmBatchInitialize {A
C}, sceAjmBatchJobClearContext {C}, sceAjmBatchJobDecode {A C}, sceAjmBatchJobGetCodecInfo {A},
sceAjmBatchJobInitialize {A C}, sceAjmBatchJobSetGaplessDecode {A}, sceAjmBatchStart {A C},
sceAjmBatchWait {A C}, sceAjmStrError {C}.

**libSceVideodec2** (D, 10): sceVideodec2GetPictureInfo (NtXRa3dRzU0) {C},
sceVideodec2QueryComputeMemoryInfo (RnDibcGCPKw) {C}, sceVideodec2DeleteDecoder (jwImxXRGSKA) {C},
sceVideodec2AllocateComputeQueue {C}, sceVideodec2CreateDecoder
{C}, sceVideodec2Decode {C}, sceVideodec2Flush {C}, sceVideodec2QueryDecoderMemoryInfo {C},
sceVideodec2ReleaseComputeQueue {C}, sceVideodec2Reset {C}.

**libSceAcm** (D, 6): sceAcmBatchStartBuffers {C}, sceAcmBatchWait {C}, sceAcmContextCreate {C},
sceAcmContextDestroy {C}, sceAcm_ConvReverb_SharedInput {C}, sceAcm_FFT {C}.

**libSceAudiodec** (D, 5): sceAudiodecClearContext {C}, sceAudiodecCreateDecoder {C},
sceAudiodecDecode {C}, sceAudiodecDeleteDecoder {C}, sceAudiodecInitLibrary {C}.

**libSceAvPlayer** (D, 5): sceAvPlayerAddSource {C}, sceAvPlayerDisableStream {C},
sceAvPlayerGetStreamInfo {C}, sceAvPlayerInit {C}, sceAvPlayerSetTrickSpeed {C}.

**libSceJpegDec** (D, 4): sceJpegDecCreate {B}, sceJpegDecDecode {B}, sceJpegDecDelete {B},
sceJpegDecQueryMemorySize {B}.

**libSceFont** (D, 2): sceFontGraphicsDrawupFillTextureImageObject {A C},
sceFontGraphicsDrawupFillTexturePatternObject {A C}.
