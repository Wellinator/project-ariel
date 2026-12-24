# Import coverage: the functions nothing supplies, class B libraries (libSceNet to libSceNpTrophy2)

Part of [import-coverage](../import-coverage.md). Same format as [class A](functions-class-a.md).

**libSceNet** (B, 35): sceNetHtonl (9T2pDF2Ryqg) {C}, sceNetNtohs (Rbvt+5Y2iEw) {A C},
sceNetHtons (iWQWrwiSt8A) {A C}, sceNetNtohl (pQGpHYopAIY) {C}, sceNetAccept {A}, sceNetBind
{A C}, sceNetConnect {A H}, sceNetEpollControl {A C}, sceNetEpollCreate {A C}, sceNetEpollDestroy {A
C}, sceNetEpollWait {A C}, sceNetErrnoLoc {A C}, sceNetGetMacAddress {C}, sceNetGetMemoryPoolStats
{C}, sceNetGetSockInfo {A C}, sceNetGetsockname {A C}, sceNetGetsockopt {A}, sceNetInetNtop {A B C},
sceNetInetPton {A B C}, sceNetListen {A}, sceNetPoolDestroy {A C H}, sceNetRecv {A C H},
sceNetRecvfrom {A C}, sceNetResolverCreate {A C H}, sceNetResolverDestroy {A C H},
sceNetResolverGetError {A}, sceNetResolverStartAton {A}, sceNetResolverStartNtoa {A H},
sceNetResolverStartNtoaMultipleRecords {C}, sceNetSend {A H}, sceNetSendto {A C}, sceNetSetsockopt
{A C H}, sceNetSocket {A C H}, sceNetSocketAbort {A}, sceNetSocketClose {A C H}.

**libSceHttp2** (B, 31): sceHttp2AbortRequest {A C}, sceHttp2AddRequestHeader {A C},
sceHttp2CookieFlush {A}, sceHttp2CreateCookieBox {A}, sceHttp2CreateRequestWithURL {A C},
sceHttp2CreateTemplate {A C}, sceHttp2DeleteRequest {A C}, sceHttp2DeleteTemplate {A C},
sceHttp2GetAllResponseHeaders {A C}, sceHttp2GetMemoryPoolStats {C},
sceHttp2GetResponseContentLength {A C}, sceHttp2GetStatusCode {A C}, sceHttp2ReadData {A},
sceHttp2ReadDataAsync {C}, sceHttp2SendRequest {A}, sceHttp2SendRequestAsync {C},
sceHttp2SetAuthEnabled {A}, sceHttp2SetConnectTimeOut {A C}, sceHttp2SetCookieBox {A},
sceHttp2SetRecvTimeOut {A C}, sceHttp2SetRedirectCallback {A C}, sceHttp2SetRequestContentLength
{A}, sceHttp2SetRequestNoContentLength {A}, sceHttp2SetResolveRetry {C}, sceHttp2SetResolveTimeOut
{C}, sceHttp2SetSendTimeOut {A C}, sceHttp2SetSslCallback {A}, sceHttp2SslDisableOption {A},
sceHttp2SslEnableOption {A}, sceHttp2Term {A C}, sceHttp2WaitAsync {C}.

**libSceNpWebApi2** (B, 23): sceNpWebApi2AbortRequest {A C}, sceNpWebApi2AddHttpRequestHeader {A C},
sceNpWebApi2CheckTimeout {C}, sceNpWebApi2CreateRequest {A C}, sceNpWebApi2DeleteRequest {A C},
sceNpWebApi2DeleteUserContext {A C}, sceNpWebApi2GetHttpResponseHeaderValue {A C},
sceNpWebApi2GetHttpResponseHeaderValueLength {A C}, sceNpWebApi2PushEventCreateFilter {A C},
sceNpWebApi2PushEventCreateHandle {A C}, sceNpWebApi2PushEventCreatePushContext {A C},
sceNpWebApi2PushEventDeleteFilter {A C}, sceNpWebApi2PushEventDeleteHandle {A},
sceNpWebApi2PushEventDeletePushContext {A C}, sceNpWebApi2PushEventRegisterCallback {A C},
sceNpWebApi2PushEventRegisterPushContextCallback {A C},
sceNpWebApi2PushEventStartPushContextCallback {A C}, sceNpWebApi2PushEventUnregisterCallback {A C},
sceNpWebApi2PushEventUnregisterPushContextCallback {A C}, sceNpWebApi2ReadData {A C},
sceNpWebApi2SendRequest {A C}, sceNpWebApi2SetRequestTimeout {C}, sceNpWebApi2Terminate {A C}.

**libSceHttp** (B, 22): sceHttpAbortRequest {H}, sceHttpAddRequestHeader {H},
sceHttpCreateConnectionWithURL {H}, sceHttpCreateRequestWithURL {H}, sceHttpCreateTemplate {H},
sceHttpDeleteConnection {H}, sceHttpDeleteRequest {H}, sceHttpDeleteTemplate {H},
sceHttpGetAllResponseHeaders {H}, sceHttpGetStatusCode {H}, sceHttpInit {A H}, sceHttpReadData {H},
sceHttpSendRequest {H}, sceHttpSetAutoRedirect {H}, sceHttpSetConnectTimeOut {H},
sceHttpSetRecvTimeOut {H}, sceHttpSetResolveTimeOut {H}, sceHttpSetSendTimeOut {H}, sceHttpTerm {A
H}, sceHttpUriEscape {A C}, sceHttpUriParse {A}, sceHttpsEnableOption {H}.

**libSceShare** (B, 16): sceShareCaptureScreenshot {A}, sceShareCaptureScreenshotExtended {A},
sceShareCaptureVideoClip {A}, sceShareCaptureVideoClipExtended {A}, sceShareFeaturePermit {A C},
sceShareFeatureProhibit {A C}, sceShareGetCurrentStatus {A}, sceShareGetRunningStatus {A},
sceShareInitialize {A C}, sceShareOpenMenuForContent {A}, sceShareRegisterContentEventCallback {A},
sceShareSetCaptureSource {A}, sceShareSetContentParam {A},
sceShareSetContentParamForApplicationTitle {A}, sceShareSetScreenshotOverlayImage {A},
sceShareTerminate {A C}.

**libScePlayGo** (B, 15): scePlayGoClose {C}, scePlayGoGetChunkId {C}, scePlayGoGetEta {C},
scePlayGoGetInstallChunkId {C}, scePlayGoGetInstallSpeed {C}, scePlayGoGetLocus {C},
scePlayGoGetOptionalChunk {C}, scePlayGoGetProgress {C}, scePlayGoGetSupportedOptionalChunk {C},
scePlayGoInitialize {C}, scePlayGoOpen {C}, scePlayGoPrefetch {C}, scePlayGoPrefetchOptionalChunk
{C}, scePlayGoSetInstallSpeed {C}, scePlayGoTerminate {C}.

**libSceVoiceQoS** (B, 12): sceVoiceQoSConnect {C}, sceVoiceQoSCreateLocalEndpoint {C},
sceVoiceQoSCreateRemoteEndpoint {C}, sceVoiceQoSDeleteLocalEndpoint {C},
sceVoiceQoSDeleteRemoteEndpoint {C}, sceVoiceQoSDisconnect {C}, sceVoiceQoSEnd {C},
sceVoiceQoSGetLocalEndpointAttribute {C}, sceVoiceQoSInit {C}, sceVoiceQoSReadPacket {C},
sceVoiceQoSSetLocalEndpointAttribute {C}, sceVoiceQoSWritePacket {C}.

**libSceSsl** (B, 11): sceSslFreeCaCerts {A}, sceSslFreeSslCertName {A}, sceSslGetCaCerts {A C},
sceSslGetIssuerName {A}, sceSslGetMemoryPoolStats {A C}, sceSslGetNameEntryCount {A},
sceSslGetNameEntryInfo {A}, sceSslGetPem {A}, sceSslGetSerialNumber {A}, sceSslGetSubjectName {A},
sceSslTerm {A C H}.

**libSceNpCommerce** (B, 9): sceNpCommerceDialogGetResult {A C}, sceNpCommerceDialogGetStatus {B},
sceNpCommerceDialogInitialize {A B C}, sceNpCommerceDialogOpen {A B C}, sceNpCommerceDialogTerminate
{A B C}, sceNpCommerceDialogUpdateStatus {A B C}, sceNpCommerceHidePsStoreIcon {A B C},
sceNpCommerceSetPsStoreIconLayout {A}, sceNpCommerceShowPsStoreIcon {A B C}.

**libSceNetCtl** (B, 6): sceNetCtlCheckCallback {C}, sceNetCtlGetNatInfo {A C}, sceNetCtlGetState
{C}, sceNetCtlRegisterCallback {C}, sceNetCtlTerm {C}, sceNetCtlUnregisterCallback {C}.

**libSceNpAuth** (B, 6): sceNpAuthCreateAsyncRequest {A C}, sceNpAuthDeleteRequest {A C},
sceNpAuthGetAuthorizationCodeV3 {A C}, sceNpAuthGetIdTokenV3 {A C}, sceNpAuthPollAsync {C},
sceNpAuthWaitAsync {A}.

**libSceGameLiveStreaming** (B, 4): sceGameLiveStreamingGetCurrentStatus2 {C},
sceGameLiveStreamingGetProgramInfo {C}, sceGameLiveStreamingInitialize {C},
sceGameLiveStreamingTerminate {C}.

**libSceNpUtility** (B, 4): sceNpBandwidthTestGetStatus {A}, sceNpBandwidthTestInitStartDownload
{A}, sceNpBandwidthTestInitStartUpload {A}, sceNpBandwidthTestShutdown {A}.

**libSceNpManager** (B, 3): sceNpCheckNpReachability {C}, sceNpGetOnlineId {C},
sceNpGetUserIdByAccountId {C}.

**libSceNpTrophy2** (B, 1): sceNpTrophy2GetTrophyInfoArray {C}.
