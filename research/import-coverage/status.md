# Import coverage: status and progress log (Part III, 2026-11-09)

Part of [import-coverage](../import-coverage.md): batches, lots and steps with the unbound counts.

Status: **approved 2026-11-09 (the author: "Prossiga", every recommended option in "To decide" of [the table](table.md))**;
**2026-11-13, "prossiga" again: class C's deterministic answers (item 2) approved, and the order
of what is left: class A (libSceAgc's 20), then class B by library (the network first: libSceNet,
libSceHttp2, libSceSsl), then class C, then class D with one proposal per library**;
**2026-11-24, the author ("Sim"): title E's libSceNpAuthAuthorizedAppDialog (7) is class C with
the answer "cancelled by the user", as sign-in and web browser; libSceNpAuthAuthorizedApp's
`sceNpAuthGetAuthorizedAppCode` (1) is class B, the PS5's real offline error code, with a source**;
the batches are under way, libSceAgc first, title B's 37 before the rest. **Progress:** batch
1a (35 libSceAgc) and batches 2a-2b (libkernel, POSIX threads, AIO:
`research/libkernel-spec/batch2.md`) done: unbound functions A 341, B 53, C 393, 492 in all
(the first count was 575). libSceNgs2 (class D, B's 15): step 1 done,
`research/libSceNgs2-spec.md`.
Title H (an open-source homebrew store, `docs/DECISIONS.md` 2026-11-09) joins the coverage: 180
functions + 4 data unbound (libkernel 106, libSceHttp 20, libSceLibcInternal 16 + 4, libSceNet
10, ...), the union of the four titles 648 (`private/coverage/unbound4.tsv`). Batch 3a
(`research/libkernel-spec/batch3.md`): H's libkernel 106 -> 21, the sockets left for batch 2c; its
unnamed `fyPeCKJ94Hg` is `__inet_pton`, libSceLibcInternal's `5G2ONUzRgjY` `memrchr` and
`yDnwZsMnX0Q` `__srget` (the names hashed). Batch 3b (same file): H's 16 libSceLibcInternal and 4
libSceKeyboard functions supplied; H's next stop is not a missing import but its stub `libc.prx`
(158 libc imports answered 0): `sdk/PROPOSAL-libc-internal.md`, approved and done (batches
"libc 1" and "libc 2", `research/libkernel-spec/libc1.md`, `libc2.md`). Batch 3, H's part of
libSceAgc (4), libSceAgcDriver (3) and libSceVideoOut (4) (`research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md`,
`libSceAgcDriver-spec/batch-3-and-lot-4.md`, `libSceVideoOut-spec.md`, "Batch 3"): H draws its first frame on the
GPU and stops at its network (libSceHttp `sceHttpInit`, or libSceNet `sceNetSocket` when its
`/data` holds an earlier run's files), class B. Batch 2c (`research/libkernel-spec/sockets.md`):
the POSIX sockets on loopback, H's 21 libkernel rows and A / B / C's 16 libScePosix rows;
unbound at start-up A 247 -> 240, B 38 -> 23, C 386 -> 370, H 64 -> 43. Lot 3 of libSceRtc
(`research/libSceRtc-spec.md`, "Lot 3"): A and C's 8; C goes on to libScePlayGo
`scePlayGoInitialize`. The recount with the four titles (2026-11-09, [the table](table.md)): 468
functions, A 324, B 23, C 362, H 43, no data object. Lot 4 (`research/libSceAgcDriver-spec/batch-3-and-lot-4.md`,
"Lot 4"): A and C's job manager, libSceAgcDriver 16, libSceRazorCpu 3, ulobjmgr 2; 468 -> 447
(A 303, C 341). Lot 5 (`research/libSceVideoOut-spec.md`, "Lot 5"): libSceVideoOut's 6 class A
rows (C's vblank event and status and output options, B's gamma, A's attribute change); 447 ->
441 (A 302, B 21, C 338; `private/coverage/unbound6.tsv`). Lot 6 (`research/libkernel-spec/apr.md`,
"Lot 6"): libSceAmpr's 8 (C); 441 -> 433 (C 330; `private/coverage/unbound7.tsv`). Lot 7
(`research/libSceJson2-spec.md`, "Lot 7"): libSceJson2's 28 (A, C); 433 -> 405 (A 275, C 302;
`private/coverage/unbound8.tsv`). Lot 8 (`research/libSceSaveData-spec.md`, "Lot 8"):
libSceSaveData_native's 4 (A, C); 405 -> 401 (A 273, C 300; `private/coverage/unbound9.tsv`).
Lot 9 (`research/libkernel-spec/libc-ext.md`): libSceLibcInternalExt's 5 (A, B, C, H); 401 -> 396
(A 271, B 19, C 298, H 38; `private/coverage/unbound10.tsv`). Lot 10
(`research/libkernel-spec/sockets.md`, "Lot 10"): libScePosix's 3 (A, C); 396 -> 393 (A 268,
C 297; `private/coverage/unbound11.tsv`). Lot 11: the four single rows (AudioOut2 PortGetState,
Pad bias correction, SystemService LoadExec, UserService GetForegroundUser); 393 -> 389 (A 267,
C 294, H 36; `private/coverage/unbound12.tsv`). Lot 12a (`research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md`, "Lot
12a"): libSceAgc's 40 `*GetSize` (A, C); 389 -> 349 (A 232, C 254;
`private/coverage/unbound13.tsv`). Lot 12b (same file, "Lot 12b"): libSceAgc's 9 direct
register and flow writers (A, C), `sceAgcCbMemsetExclusive` left unbound (an internal compute
shader no source describes); 349 -> 340 (A 223, C 245; `private/coverage/unbound14.tsv`).
Lot 12d-1 (same file, "Lot 12d-1"): libSceAgc's 6 shader / state functions JobManager imports
(A, C); 340 -> 334 (A 217, C 239; `private/coverage/unbound15.tsv`).
libScePlayGo (`research/libScePlayGo-spec.md`): title C's 15, class B fully installed;
334 -> 319 (C 224; `private/coverage/unbound16.tsv`). C goes on to libSceHttp2
`sceHttp2CreateTemplate`. libSceHttp2 (`research/libSceHttp2-spec/basics.md`, "Templates and
requests"): C's 13 local functions (templates, requests, settings, headers, pool stats; sending
stays unbound); 319 -> 306 (A 207, C 211; `private/coverage/unbound17.tsv`). C goes on to
libSceNpWebApi2 `sceNpWebApi2PushEventCreateHandle`. libSceNpWebApi2
(`research/libSceNpWebApi2-spec.md`, "Push events"): C's ten local push-event and teardown
functions (push contexts and requests stay unbound); 306 -> 296 (A 197, C 202;
`private/coverage/unbound18.tsv`). C goes on to libSceVoiceQoS `sceVoiceQoSInit`.
libSceVoiceQoS (`research/libSceVoiceQoS-spec.md`): C's 12, no peer offline (packets and device
attributes stop, named); 296 -> 284 (C 190; `private/coverage/unbound19.tsv`). C goes on to
libSceNet `sceNetGetMacAddress`.
libSceNet (`research/libSceNet-spec/pool-mac.md`): `sceNetGetMacAddress` (the board's wired adapter),
`sceNetPoolDestroy`, `sceNetGetMemoryPoolStats`; 284 -> 281 (A 196, C 187, H 35;
`private/coverage/unbound20.tsv`). C goes on to libSceShare `sceShareInitialize`.
libSceShare (`research/libSceShare-spec.md`): C's 4 (Initialize, Terminate, FeaturePermit,
FeatureProhibit; no capture feature in Ariel); 281 -> 277 (A 192, C 183;
`private/coverage/unbound21.tsv`). C goes on to libSceNetCtl `sceNetCtlRegisterCallback`.
libSceNetCtl (`research/libSceNetCtl-spec.md`): C's 6 (callbacks, state, NAT info, Term; no link
until the sockets leave loopback); 277 -> 271 (A 191, C 177; `private/coverage/unbound22.tsv`).
C goes on to libSceAgc `sceAgcAcbCopyData`.
Lot 12d-2 (`research/libSceAgc-spec/lots-12c-12d.md`, "Lot 12d-2"): libSceAgc's 2 shader-fusion functions
(A, B, C); 253 -> 251 (A 184, B 17, C 172; `private/coverage/unbound26.tsv`).
Lot 12d-3 (`research/libSceAgc-spec/lots-12c-12d.md`, "Lot 12d-3"): libSceAgc's 8 patches, semaphore-memory,
SetNop and predicate functions (A, C); 251 -> 243 (A 180, C 165; `private/coverage/unbound27.tsv`).
The network, step 1 (`sdk/PROPOSAL-net.md`; `research/libSceNet-spec/sockets-resolver.md`, "Sockets"): libSceNet's
sockets on the kernel's and its errno cell, 7 functions (A, C, H); 243 -> 236 (A 173, C 160,
H 14; `private/coverage/unbound28.tsv`).
The network, step 2 (`sdk/PROPOSAL-net.md`, the switch; `research/libSceNet-spec/sockets-resolver.md`, "The
resolver"): `sceNetResolverCreate`, `Destroy`, `StartNtoa` (A, C, H); 236 -> 233 (A 170, C 158,
H 11; `private/coverage/unbound29.tsv`).
The network, step 3 (`sdk/PROPOSAL-net.md` 4A; `research/libSceHttp-spec.md`, "Sending and
reading"): libSceHttp `sceHttpSendRequest`, `ReadData`, `GetStatusCode`, `GetAllResponseHeaders`,
`AbortRequest` (H); 233 -> 228 (H 6; `private/coverage/unbound30.tsv`).
The network, step 4 (`sdk/PROPOSAL-net.md` 5A; `research/libSceSsl-spec.md`, "TLS for
libSceHttp"): `https://` over the board's OpenSSL and libSceSsl `sceSslTerm` (A, C, H); 228 -> 227
(A 169, C 157, H 5; `private/coverage/unbound31.tsv`).
Class A, step 1 (`research/libSceAgc-spec/class-a.md`, "Class A, step 1"): the ten Acb markers and flow
writers (A, C); 227 -> 217 (A 159, C 147; class A 20 -> 10; `private/coverage/unbound32.tsv`).
Class A, step 2 (same spec, "Class A, step 2"): AcbAtomicMem and AcbMemSemaphore (A, C); 217 ->
215 (A 157, C 145; class A 10 -> 8; `private/coverage/unbound33.tsv`).
Class A, step 3 (same spec, "Class A, step 3"): AcbSetFlip, AcbWaitUntilSafeForRendering and the
three AcbSetWorkload* (A, C); 215 -> 210 (A 152, C 140; class A 8 -> 3;
`private/coverage/unbound34.tsv`). Step 4 (same spec, "Class A, step 4"), no code: AcbAtomicGds_0900
and AcbPrimeUtcl2 stay unbound for lack of a source, like `sceAgcCbMemsetExclusive`. Class A
is closed at 3; class B (network first) is next.
Class B, step 1 (`research/libSceNet-spec/class-b-steps-1-3.md`, "Class B, step 1"): libSceNet's Bind, Listen,
Accept, Getsockname, Getsockopt, Sendto, Recvfrom, InetPton, InetNtop (A, B, C); 210 -> 201
(A 143, B 15, C 134, H 5; class B 104 -> 95; `private/coverage/unbound35.tsv`).
Class B, step 2 (same spec, "Class B, step 2"): libSceNet's four epoll calls on the board's
kernel epoll (A, C); 201 -> 197 (A 139, C 130; class B 95 -> 91;
`private/coverage/unbound36.tsv`).
Class B, step 3 (same spec, "Class B, step 3"): the resolver's GetError, StartAton and
StartNtoaMultipleRecords (A, C); 197 -> 194 (A 137, C 129; class B 91 -> 88;
`private/coverage/unbound37.tsv`).
Class B, step 4 (same spec, "Class B, step 4", 2026-11-15): libSceNet's GetSockInfo (A, C: both
read only the receive queue); 194 -> 193 (A 136, C 128; class B 88 -> 87;
`private/coverage/unbound38.tsv`).
Class B, step 5 (same spec, "Class B, step 5", 2026-11-15): `sceNetSocketAbort` (A), after
`sdk/PROPOSAL-net-abort.md` (approved; its step 1 made every blocking socket call
interruptible); 193 -> 192 (A 135; class B 87 -> 86; `private/coverage/unbound39.tsv`).
Class B, step 6 (same spec, "Class B, step 6", 2026-11-15): the four unnamed libSceNet NIDs are
the byte-order calls (Htonl, Htons, Ntohl, Ntohs; A, C); libSceNet complete; 192 -> 188 (A 133,
C 124; class B 86 -> 82; `private/coverage/unbound40.tsv`). `tools/coverage.py --candidates` now
drops AnyPS5's `_nid_postfix` / `_nid_disambig<N>` suffixes, which named two libSceVideodec2
NIDs too: every unbound import has a name.
Class B, step 7, part 1 (`research/libSceHttp2-spec/sending-and-reading.md`, "Sending and reading", 2026-11-15):
libSceHttp2's 8 synchronous calls (`sdk/PROPOSAL-http2.md` step 1); 188 -> 180 (A 125, C 120;
class B 82 -> 74; `private/coverage/unbound41.tsv`, made from `unbound40.tsv` without the 8
NIDs now in `nid_table.c`, not a new `coverage.py` run: binding adds no import).
Class B, step 7, part 2 (`research/libSceHttp2-spec/https.md`, "https://", 2026-11-15): libSceHttp2's
SSL options, SSL callback and authentication setting (proposal step 2); 180 -> 176 (A 121, C 120;
class B 74 -> 70; `private/coverage/unbound42.tsv`, made from `unbound41.tsv` the same way).
Class B, step 7, part 3 (`research/libSceHttp2-spec/cookies.md`, "Cookies", 2026-11-15): libSceHttp2's
cookie box calls (proposal step 3); 176 -> 173 (A 118, C 120; class B 70 -> 67;
`private/coverage/unbound43.tsv`, made from `unbound42.tsv` the same way).
Class B, step 7, part 4 (`research/libSceHttp2-spec/async.md`, "Asynchronous calls", 2026-11-16):
libSceHttp2's asynchronous send, read and wait (proposal step 4, only C imports them); 173 -> 170
(A 118, C 117; class B 67 -> 64; `private/coverage/unbound44.tsv`, made from `unbound43.tsv` the
same way). libSceHttp2 has no unbound import left in A and C.
The decision behind it: `docs/DECISIONS.md` 2026-11-09, "Import coverage before play".
