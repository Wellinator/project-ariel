# Import coverage: the table, the order of the batches and "To decide"

Part of [import-coverage](../import-coverage.md).

## The table

The recount of 2026-11-09 (`private/coverage/unbound5.tsv`), after batches 1a to 3, 2c, libc 1-2
and lot 3 of libSceRtc, with title H: functions nothing supplies, per title and in any title
("union"); "data": data objects. The first count (three titles, before any batch) was 575
functions + 2 data objects: A 385, B 100, C 468.

| Class | A | B | C | H | Union | Data | Library |
|---|---:|---:|---:|---:|---:|---:|---|
| A | 77 | 2 | 85 | 0 | 86 | 0 | libSceAgc |
| A | 27 | 0 | 28 | 0 | 28 | 0 | libSceJson2 |
| A | 18 | 0 | 18 | 0 | 18 | 0 | libSceAgcDriver |
| A | 0 | 0 | 8 | 0 | 8 | 0 | libSceAmpr |
| A | 1 | 2 | 3 | 0 | 6 | 0 | libSceVideoOut |
| A | 2 | 2 | 2 | 5 | 5 | 0 | libSceLibcInternalExt |
| A | 2 | 0 | 2 | 0 | 4 | 0 | libSceSaveData_native |
| A | 3 | 0 | 1 | 0 | 3 | 0 | libScePosix |
| A | 3 | 0 | 3 | 0 | 3 | 0 | libSceRazorCpu |
| A | 2 | 0 | 2 | 0 | 2 | 0 | ulobjmgr |
| A | 0 | 0 | 1 | 0 | 1 | 0 | libSceAudioOut2 |
| A | 0 | 0 | 1 | 0 | 1 | 0 | libScePad |
| A | 1 | 0 | 1 | 1 | 1 | 0 | libSceSystemService |
| A | 0 | 0 | 0 | 1 | 1 | 0 | libSceUserService |
| B | 30 | 2 | 26 | 10 | 35 | 0 | libSceNet |
| B | 25 | 0 | 20 | 0 | 31 | 0 | libSceHttp2 |
| B | 21 | 0 | 22 | 0 | 23 | 0 | libSceNpWebApi2 |
| B | 4 | 0 | 1 | 20 | 22 | 0 | libSceHttp |
| B | 16 | 0 | 4 | 0 | 16 | 0 | libSceShare |
| B | 0 | 0 | 15 | 0 | 15 | 0 | libScePlayGo |
| B | 0 | 0 | 12 | 0 | 12 | 0 | libSceVoiceQoS |
| B | 11 | 0 | 3 | 1 | 11 | 0 | libSceSsl |
| B | 8 | 7 | 7 | 0 | 9 | 0 | libSceNpCommerce |
| B | 1 | 0 | 6 | 0 | 6 | 0 | libSceNetCtl |
| B | 5 | 0 | 5 | 0 | 6 | 0 | libSceNpAuth |
| B | 0 | 0 | 4 | 0 | 4 | 0 | libSceGameLiveStreaming |
| B | 4 | 0 | 0 | 0 | 4 | 0 | libSceNpUtility |
| B | 0 | 0 | 3 | 0 | 3 | 0 | libSceNpManager |
| B | 0 | 0 | 1 | 0 | 1 | 0 | libSceNpTrophy2 |
| C | 10 | 4 | 8 | 0 | 10 | 0 | libSceSaveDataDialog.native |
| C | 9 | 0 | 5 | 0 | 9 | 0 | libSceMsgDialog.native |
| C | 8 | 0 | 8 | 0 | 9 | 0 | libSceWebBrowserDialog |
| C | 5 | 0 | 6 | 5 | 6 | 0 | libSceImeDialog |
| C | 5 | 0 | 6 | 0 | 6 | 0 | libSceSigninDialog |
| C | 6 | 0 | 0 | 0 | 6 | 0 | libSceVrSetupDialog |
| C | 0 | 0 | 5 | 0 | 5 | 0 | libScePlayGoDialog |
| C | 5 | 0 | 4 | 0 | 5 | 0 | libScePlayerInvitationDialog |
| C | 4 | 0 | 0 | 0 | 4 | 0 | libSceErrorDialog |
| D | 9 | 0 | 8 | 0 | 11 | 0 | libSceAjm |
| D | 0 | 0 | 10 | 0 | 10 | 0 | libSceVideodec2 |
| D | 0 | 0 | 6 | 0 | 6 | 0 | libSceAcm |
| D | 0 | 0 | 5 | 0 | 5 | 0 | libSceAudiodec |
| D | 0 | 0 | 5 | 0 | 5 | 0 | libSceAvPlayer |
| D | 0 | 4 | 0 | 0 | 4 | 0 | libSceJpegDec |
| D | 2 | 0 | 2 | 0 | 2 | 0 | libSceFont |
| **all** | **324** | **23** | **362** | **43** | **468** | **0** | 45 libraries |

By class (functions):

| Class | A | B | C | H | Union |
|---|---:|---:|---:|---:|---:|
| A pure behaviour | 136 | 6 | 155 | 7 | 167 |
| B offline / no device | 125 | 9 | 129 | 31 | 198 |
| C system UI | 52 | 4 | 42 | 5 | 60 |
| D heavy data path | 11 | 4 | 36 | 0 | 43 |

Since the first count: libSceAgc 121 -> 86, libkernel 36 + 1 data -> 0, libScePosix 31 -> 3,
libSceRtc 8 -> 0, libSceCoredump 4 -> 0, libSceVideoOut 9 -> 6, libSceNgs2 15 -> 0, the
libSceLibcInternal data object -> 0. Title H adds 22 functions no other title imports (libSceHttp
18, libSceLibcInternalExt 3, libSceUserService 1) and shares 21 with the others. B, C and H's
static counts equal what their runs count at start-up (board `20261109-215729-system`: B 23, C 362,
H 43); A's 324 is 240 at start-up plus the modules it loads later. The recount hashed the AnyPS5
and Kyty identifiers again (`--candidates private/references`): 20 more names, H's libSceHttp 18,
`posix_memalign` (libSceLibcInternalExt) and `sceUserServiceGetForegroundUser`, added to
`system/libs/nid_names.tsv`. libSceUserService has class A in `tools/coverage.py`, like the
UserService functions Ariel already supplies.

The class is the library's default. Single functions move when a batch is specified; the ones
already visible:

- **libScePosix**: its sockets were the console's own on loopback (batch 2c,
  `research/libkernel-spec/sockets.md`); the 3 left (`inet_pton`, `recvmsg`, `sendmsg`) belong to
  the same family.
- **libSceAjm** is D for its decoders, but its context and batch calls are the same A work as
  the libSceAjm already written (`research/libSceAjm-spec.md`).
- **libSceRazorCpu** (profiler markers): A, with AnyPS5's answer for no profiler attached (rank 6,
  one emulator alone; not a console measurement).
- **libScePlayGo** (install chunks): B, the answer of a title that is fully installed.

Seven functions had no name at the first count: 4 in libSceNet, 3 in libSceVideodec2. All are
named since 2026-11-15 (class B step 6: the four are libSceNet's byte-order calls; that recount
named two of Videodec2's, the third was named before).

## Proposed order of the batches

Most titles first, then most functions; each batch in the lib cycle (spec, closest to the PS5,
test with control, headless run of every title, commit):

1. **libSceAgc** (121, all three titles; B and C stop in it): the command-buffer builders are
   pure packet writers, the same work as the 37 done for title A.
2. **libkernel + libScePosix** (67, all three; C's first trap is here): memory figures, AIO,
   events, TSC, the POSIX threads still missing, sockets as offline.
3. **libSceAgcDriver, libSceVideoOut, libSceAmpr, libSceRtc, libSceJson2** and the small A
   libraries (about 80).
4. **The B group** (180): one batch per family: network (Net, NetCtl, Http, Http2, Ssl), NP
   (Auth, Commerce, Utility, WebApi2, Manager, Trophy2), then Share, PlayGo, VoiceQoS,
   GameLiveStreaming.

C's answers approved 2026-11-13 (the status line of [status](status.md)); D still takes one proposal per library.

## To decide

1. **The classes**: is each library's class right? In particular PlayGo as B (fully installed),
   RazorCpu and Coredump as A with "nothing attached", the POSIX sockets as B.
2. **Class C, the dialogs** (60 functions, 9 libraries): a deterministic answer first, no UI, as
   `research/libSceCommonDialog-spec.md` does for the dialogs already there. Proposed answers:
   the save-data dialog reports "no item / finished, OK"; the message dialog "OK pressed"; sign-in,
   web browser, player invitation, VR setup, error dialog "cancelled by the user"; the IME dialog
   returns the text it was given; PlayGo's dialog "finished". A real dialog drawn by the system
   UI later, per dialog, as the launcher grows.
3. **Class D, one proposal each, in this order**: libSceNgs2 (title B's whole audio, 15),
   libSceAjm decoders and libSceAudiodec (A and C's audio), libSceVideodec2 + libSceAvPlayer
   (C's videos; AvPlayer already plays through FFmpeg for A), libSceFont (2 calls), libSceJpegDec
   (4, title B), libSceAcm (6, title C; its purpose is not in the sources read yet).
4. **Batch order** as above, or another.
