# TODO: Part III, title E: its import coverage, library by library (a child of "Import coverage before play")

Part of [the index](../part3-storage-coverage-title-e.md); legend in [`TODO.md`](../../TODO.md).

## Part III: AnyPS5 → Ariel mini system

  - [x] Title E (a sandbox title, the author's dump; its executable, an HTML UI middleware pair, FMOD
        and a media decoder module, real-format SELFs with the segments in clear, no `fakelib/`),
        opened 2026-11-22 on its own track (`title-e`, `docs/WORKFLOW/parallel-tracks.md` "Parallel tracks") while
        `main` works on title D. Nothing of it has run yet.
        Closed 2026-12-07, the title E track closed: every module's imports have a provider
        (`tools/coverage.py`: 0), the walk runs near 60 fps with a controller (the author,
        2026-12-07); what stays open is handed over in the items below.
        - [x] Static coverage on the 2026-11-22 commit (`ariel-run --coverage`, CPU only): 137 functions + 2 data
              objects nothing supplies, in 30 libraries (`private/coverage/unbound-titleE.tsv`), all
              named. 39 of them are also in title D's list (libSceAjm 8, libSceNpWebApi2 8,
              libSceImeDialog 5, libSceMsgDialog 5, libSceSaveDataDialog 4, libSceAcm 3, six single
              rows); 100 are this title's alone
        - [x] libScePosix's 16 (`research/libkernel-spec/posix-title-e.md`): 14 are libkernel's
              functions under a libScePosix row, `pthread_rwlock_tryrdlock` is new, `inet_ntop` is
              `__inet_ntop`, which now zeroes the rest of the buffer for family 28 as the reference
              does (missed in the sockets lot). Recorded there, not fixed: a read lock held on
              another rwlock does not pass a waiting writer, `mprotect` answers EINVAL where the
              reference maps a host refusal to EACCES (both fixed since, the first on `main` in
              the 2026-11-22 commit, the second in lot 2 below). 137 -> 121 functions + 2 data objects
        - [x] libkernel's 7 and `mprotect`'s EACCES (`research/libkernel-spec/title-e-lot2.md`;
              review PASS 2026-11-23 after three fix rounds):
              `sceKernelAdd/DeleteRead/WriteEvent` on sockets, pipe read ends and regular files
              (other kinds and a low watermark are named stops, as the reference), a descriptor's
              events dropped on close, fclose, freopen and a successful dup2;
              `sceKernelGetEventUserData` (null is a stop); `sceKernelSync`;
              `sceKernelCheckReachability` answers as the reference's resolver plus `exists()`.
              Not run on the board; titles A-D not rerun after the shared close / dup2 change.
              Open items 1-9 in the spec (EFAULT, fds 0-2, the older accessors' null rule, ".."
              in the other file calls). Recount on the 2026-11-23 commit: 103 functions + 2 data objects in 28
              libraries, libkernel 0 (`main`'s Acm / Ajm / Agc lots count in it too)
        - [x] libSceSigninDialog's 7 (`research/libSceSigninDialog-spec.md`, review PASS
              2026-11-23): AnyPS5 5e58891's state machine and errors, the class C answer
              "cancelled by the user" (approved 2026-11-13), no dialog drawn; test_signin_dialog
              with a control. Open: an unmapped guest pointer faults (the reference answers
              0x80B8000D, its own note calls that unmeasured); title E's call site not read.
              Recount on the 2026-11-23 commit: 96 functions + 2 data objects
        - [x] libSceWebBrowserDialog's 8 (`research/libSceWebBrowserDialog-spec.md`,
              review PASS 2026-11-24): AnyPS5 5e58891's state machine, check order and errors
              (GetResult checks its argument before the status; Close outside RUNNING answers
              NOT_RUNNING), the class C answer "cancelled by the user", no dialog drawn;
              test_web_browser_dialog 93 with two controls. Open: BUSY and Close's success path
              unreachable (nothing enters RUNNING); title E's call site not read; the open
              param's layout has no source. Recount on the 2026-11-24 commit: 88 functions + 2 data objects
        - [x] libSceNpAuthAuthorizedAppDialog's 7 (`research/libSceNpAuthAuthorizedAppDialog-spec.md`,
              review PASS 2026-11-24): AnyPS5 5e58891's state machine; Open validates the
              whole parameter (magic, sizes, login user through the real user service, text up to
              1024 characters) before the state; class C "cancelled by the user", GetResult writes
              and returns USER_CANCELED (1, as the reference; unmeasured on the console);
              test_np_auth_authorized_app_dialog 77 with two controls. Open: BUSY unreachable;
              title E's call site not read. Recount on the 2026-11-24 commit: 81 functions + 2 data objects
        - [x] libSceNpAuth's request table (7: title E's 3 and titles A / C's CreateAsyncRequest,
              GetIdTokenV3, PollAsync, WaitAsync) with libSceNpAuthAuthorizedApp's
              GetAuthorizedAppCode (`research/libSceNpAuth-spec.md`, review PASS
              2026-11-24): AnyPS5 5e58891's table, class B offline SIGNED_OUT 0x80550006, nothing
              written; AbortRequest / SetTimeout imported by no title, left out with their
              branches; test_np_auth 113 with five library mutations in the check. Open: console
              answers unmeasured (level 3); the titles' call sites not read. Recount on the 2026-11-24 commit:
              77 functions + 2 data objects
        - [x] libSceNpCommerce 9 (`research/libSceNpCommerce-spec.md`, review PASS
              2026-11-24): the commerce dialog as AnyPS5 5e58891 Export.cpp:89-156, the full
              parameter validation then class C USER_CANCELED (the author's decision 2026-11-24);
              Show/HidePsStoreIcon answer 0 and keep the state for the UI track to draw (the
              author's decision), read through ariel_np_commerce_ps_store_icon; test_np_commerce
              627 with eight library mutations. Open: console answers unmeasured (level 3); the
              title's call sites not read; the pos values' meaning unknown. Recount on the 2026-11-24 commit:
              64 functions + 2 data objects
        - [x] libSceImeDialog 6 (`research/libSceImeDialog-spec.md`, review
              PASS 2026-11-24; titles D and F import the same rows): the runtime side of the dialog
              page (`sdk/PROPOSAL-ime-dialog-channel.md` 1A, kind 1), AnyPS5 5e58891
              Export.cpp:235-321; Init checks then sends the request, GetStatus never waits, the
              title's buffer written on OK only; no launcher or a refused request is a named stop;
              test_ime_dialog 136 with twelve mutations in the check. Open: the panel size
              1920x1080 and Init's error order unmeasured; the extended param, type and filter not
              carried by the page; the launcher side (K3 1c) not landed, no board run; the titles'
              call sites not read. Recount on the 2026-11-24 commit: 58 functions + 2 data objects
        - [x] libSceIme's panel 7 (`research/libSceIme-spec.md`, commits of 2026-11-24 and 2026-11-25, review PASS
              2026-11-25): the runtime side of `sdk/PROPOSAL-ime-dialog-channel.md` amendment 1 (5A,
              the author 2026-11-24): kind 2 on the dialog page, the launcher's live text block and
              the runtime's set block (the page 8236 -> 16460 bytes, additive); AnyPS5 5e58891
              Export.cpp:332-665, sceImeUpdate delivers Open / UpdateText / UpdateCaret / PressEnter /
              PressClose; no page, refused or an unknown end are named stops; test_ime_panel 285 with
              fifteen mutations; shell check unchanged. Open: the launcher side of kind 2 (UI track)
              does not exist, so the panel stops on the board; event ids level 3 (shadPS4); several
              edits between two Updates arrive as one UpdateText; static poll copies (spec). Recount
              on the 2026-11-25 commit: 51 functions + 2 data objects
        - [x] libSceTextToSpeech2 7 (claim released 2026-12-02; `sdk/PROPOSAL-text-to-speech.md` approved
              2026-11-25: 1A espeak-ng as a separate process, 2A, 3A;
              `research/libSceTextToSpeech2-spec.md` "Ariel's implementation (step 1)")
            - [x] Step 1, the state machine (`system/libs/text_to_speech2.c`; review PASS
                  2026-11-25): the 7 NIDs bound, Ariel's own states and values (3A), every call out of
                  order or value title E never passes a named stop, the engine behind one internal
                  call; test_text_to_speech2 with 22 mutations in the check. With no engine
                  Speak stops naming step 2; an empty text speaks nothing. Open: a Speak racing a language change
                  could hit the Close-while-speaking stop, no control for the lock. Recount not rerun: 51 - 7 = 44 functions + 2 data
                  objects expected
            - [x] Step 2, the engine: espeak-ng as its own process, its pipe from the runtime and
                  the mixing into the title's port (2A); `os/` and the SDK audio are main's,
                  coordinated with the main session first
                - [x] The runtime part (title E, 2026-12-01; amendment 1 approved, review PASS
                      and a re-review of its fixes PASS): `system/libs/system_audio.c` (the 1 s
                      ring, the 50 ms threshold, the consumer's attach / detach),
                      `system/libs/tts2_espeak.c` (posix_spawnp per utterance, one reader thread
                      with poll, the 320 x 24 Kaiser resampler, gain v / 100, done after the drain,
                      the text ended with a newline), the hooks at AudioOut2 Push and AudioOut
                      Output. test_tts2_engine 165 with 17 mutants, test_text_to_speech2 158.
                      Open: with no device, closing the
                      clock port that holds the speech while another clock port stays open makes
                      the next Speak stop on "no audio port open"; two threads pushing one context
                      can reorder the speech's frames
                - [x] The `os/` part (main, 2026-12-01; review PASS): eSpeak NG 1.52.0 in the
                      image (package `ariel-espeak-ng`, the 16 voices' data, image check, QEMU
                      judgement 19) and in `ariel-dev:f44` (Fedora's 1.52.0-3.fc44). For the
                      runtime: 1.52.0's `--stdin` drops the last byte, so each text ends with a
                      newline (the proposal, "The engine's output"); a script switch to a language
                      not shipped (Greek text, say) prints "Can't read dictionary file" on stderr
                      and keeps the current voice (translate.c:263-288), not an error. Review
                      notes, open: `voices/mb` (94 MBROLA definitions, unusable) is shipped and
                      could be dropped; judgement 19's "listed" matcher and "not silent" test
                      have no control of their own; the Dockerfile does not pin 1.52.0
            - [x] Step 3, the board with the author (2026-12-02, image from main of 2026-12-01 20:15,
                  `ariel-run` from the 2026-12-01 20:33 commit): PASS. Title E spoke its menu from the launcher, 60
                  utterances (7 to their end, 53 cancelled by the title on a new focus), 0 ring
                  underruns, no stop; the author heard it over the title's sound and turned it off
                  in the title's own options. The title speaks by itself from its first menu (no
                  accessibility call; system parameter 208 answered 0). Not judged: the latency
                  from Speak to sound, the level beyond "audible". The run reached the menu and
                  beyond with no stop, with stutters the author saw (not traced)
        - [x] libSceMsgDialog.native 10 and libSceErrorDialog 5 (claimed 2026-11-29, rows of titles
              A, C, D, E, F; `sdk/PROPOSAL-ime-dialog-channel.md` amendment 2, 6A 8A 10A): the
              runtime side of the dialog page's kinds 3 and 4 (`system/libs/msg_dialog.c`,
              `error_dialog.c`; `research/libSceMsgDialog-spec.md`, `libSceErrorDialog-spec.md`).
              The `.native` state machine and errors (level 3), the parameter's 0x88-byte layout and
              the progress bar parameter (bar type @0, text @8) read at titles A's, D's, E's and F's
              Open call sites, Back per 10A, the bar kept whole by the library; mode 3, button type 9
              (the titles' own labels), a parameter error, the launcher's refusal and every value no
              source gives are named stops; test_msg_dialog (46 mutations) and test_error_dialog (19
              mutations) in the check. Review 2026-11-29 FAIL (the errors before Initialize, GetResult's
              zeroed record and NULL order, ErrorDialog's INVALID_STATE / PARAM, missing mutants),
              fixed in the 2026-11-29 17:23 commit; second review FAIL (GetResult's order, ErrorDialog Open / Close polling, mutants), fixed in the 2026-11-29 17:35 commit; third review PASS; landed on main. Open: what the launcher shows is its own rules', its
              refusal a named stop; title C not read
        - [~] libSceMsgDialog button type 9, the titles' own two labels (2026-12-01; the UI track's
              page side, `sdk/PROPOSAL-ime-dialog-channel-amendment3.md` 11A 12A): userMsgParam @0x10
              a 0x30-byte block, @0 and @8 pointers to the two NUL-terminated labels (read at A's, E's
              and F's Open call sites), written to the page; GetResult answers 1, 2, Back 2; a label
              over 127 bytes cut at a UTF-8 boundary (Ariel's rule). test_msg_dialog 409, mutants
              47-51; review PASS (2026-12-01). Open: the board with the author (a type 9 dialog of A, E
              or F over the title); which button a PS5 draws first (inferred @0)
              Handed over when the title E track closed, 2026-12-07: the board check with the author
              goes to the next board batch (`main`), the drawing to the UI track.
        - [~] libSceSaveDataDialog 9 (2026-12-01; the runtime side of the page's kind 5,
              `sdk/PROPOSAL-ime-dialog-channel.md` 6A 7A): the common dialog states and errors, mode 1
              (the list) and mode 5 (the bar) through the page; the 0x98-byte parameter read at the
              titles' Open call sites (`research/libSceSaveDataDialog-spec.md`). Titles D and E open
              mode 3 only (a system message; another title also mode 4, an error code dialog): no
              source, named stops, so neither gets past Open yet. test_savedata_dialog 150, 46
              mutants; review FAIL (another title's executable read as D's), fixed, PASS (2026-12-01).
              Open: modes 3 and 4 (the author or the UI track, as MsgDialog's
              mode 3, D3b); the launcher shows kind 5 (DLG_SHOWS_SAVE beside DLG_SHOWS_ALL); A's, C's and
              F's call sites not read; IsReadyToDisplay a trap
              Handed over when the title E track closed, 2026-12-07: modes 3 and 4 wait for the
              author's decision (no source), then `main` or the UI track.
        - [~] libSceNpWebApi2 11 (2026-12-01; class B, the user signed out): requests and push
              contexts (`research/libSceNpWebApi2-spec.md` "Requests and push contexts"). A send and
              a push context create answer 0x80553407 `NOT_SIGNED_IN` (the name from title E's own
              error table, rank 2; AnyPS5 1891347 answers 0x80553406, which that table names
              `REQUEST_NOT_FOUND`; shadPS4 8317cf4 agrees with Ariel). Title E calls all 11 itself
              (not through the shipped libSceNpCppWebApi.prx, which it does not load) and treats any
              negative send as a generic failure. test_net 780, 4 mutants; review PASS. Open: the
              board; review nits (no test for a null request id before an unknown user context; the
              mutants built inside test_net's recipe); after 1024 ids of the shared counter the next
              non-request object stops (Ariel's table)
              Handed to `main` (the board check and the review nits) when the title E track closed,
              2026-12-07. `main` 2026-12-07: nit 1 done (test_net: a null request id on an unknown
              user context stops, the pointer checked first; control: the same context with a
              pointer answers, no stop); nit 2 kept as is (every mutant set in system/Makefile is
              built in its test's recipe: test_vclock, test_http2). Open: the board check; after 1024 ids
              of the shared counter the next non-request object stops (Ariel's table).
        - [x] The last three imports (2026-12-07, review PASS):
              `sceAgcSetRangePredication` (the PREDICATE bit over a range of packets, the walk
              where a stand-in and AnyPS5 agree, named stops elsewhere),
              `sceAjmBatchJobSetResampleParameters` (the Ex job with no change; FMOD's flags not
              used, a known deviation), `sceAjmBatchErrorDump` (prints the record Start filled).
              `tools/coverage.py` over all of title E's modules: 0 functions without a provider.
              None is on the board route yet (not rerun)
        - [x] The rows only this title asks for, by library: the single rows
              Closed 2026-12-07: none left (`tools/coverage.py` over all of title E's modules: 0
              functions without a provider).
        - [x] libSceHttp2's four WebSocket rows (CreateRequest, CloseAsync, SendText/DataMessageAsync;
              `research/libSceHttp2-spec/websocket.md`, review PASS 2026-11-24): AnyPS5
              5e58891 Export.cpp:494-535 (6c1efc7 the same code), a request that never connects,
              sends and close NOT_CONNECTED 0x817B1065 as the 13.40 console answers before the
              handshake; sending one or reading its exchange is a named stop (no handshake);
              test_http2 with five library mutations in the check. Open: the scheme read alone,
              not a full sceHttpUriParse; mutation 5 seen through a crash; the title's call site
              not read. Recount on the 2026-11-24 commit:
              73 functions + 2 data objects
        - [x] Seven single rows, review PASS (2026-11-25): libSceRtc GetTime_t, libSceCoredump
              UnregisterCoredumpHandler, libSceNet EtherNtostr, Shutdown (libfmod.prx) and the data
              objects in6addr_any / in6addr_loopback, libSceHttp UriEscape (libSceNpCppWebApi.prx);
              AnyPS5 5e58891 (6c1efc7 the same answers), level 3, no named stop needed; specs
              `research/libSceRtc-spec.md`, `libkernel-spec/batch3.md` "Coredump",
              `libSceNet-spec/title-e.md`, `libSceHttp-spec.md` "Title E"; tests test_rtc,
              test_kbatch3, test_net, test_http with in-test controls (these libraries have no
              mutation builds). Also named libSceWebBrowserDialog GetStatus (CFTG6a8TjOU) in
              nid_names.tsv. Open: the console's answers unmeasured; UriEscape past ASCII
              unmeasured (AnyPS5's note); the call sites not read; not run on the board. Recount
              not rerun: 5 functions and both data objects fewer expected
        - [x] Five single rows, lot 2, review PASS (2026-11-25): libSceNetCtl GetResult,
              libSceNpManager CheckNpReachability, libSceNpTrophy2 GetTrophyInfoArray,
              libSceSaveData_native TransferringMount and PrepareForTransferring; AnyPS5 5e58891
              (6c1efc7 the same answers), level 3, rank 6. GetResult: events 1-3 write 0, another
              event type a named stop; CheckNpReachability SIGNED_OUT; GetTrophyInfoArray the
              package in ascending id, each entry GetTrophyInfo's; TransferringMount NOT_FOUND (no
              transfer data); PrepareForTransferring a named stop (AnyPS5 throws, no source, and no
              transferring mount can exist). Call sites read statically: title E calls GetResult
              only for a NetCtl event 0, which Ariel never delivers (open: the console's
              numbering); reads CheckNpReachability's 0 as reachable; asks the trophy data only;
              uses TransferringMount for a request naming a title id. Specs
              `research/libSceNetCtl-spec.md`, `libSceNpManager-spec.md`,
              `libSceNpTrophy2-spec.md`, `libSceSaveData-spec.md` ("Title E"); tests test_net,
              test_user, test_np_trophy2, test_savedata, each new function with a control run on
              defective stand-ins (no mutation builds in these libraries). Open: the console's
              answers unmeasured; not run on the board. Recount not rerun: 5 functions fewer
              expected
        - [x] Four single rows, lot 3, review PASS 2026-11-25, author decisions D1/D2 applied: libSceAppContent
              TemporaryDataUnmount (A), libSceAudioIn AsyncOpen (B, libfmod.prx),
              libSceConvertKeycode GetVirtualKeycode (A, new `system/libs/convert_keycode.c`),
              libkernel_write_throttling WriteThrottlingStatus (A, its own library name, in
              `kernel_file.c`); AnyPS5 5e58891 / 6c1efc7, level 3, rank 6 (for ConvertKeycode,
              the rules only).
              Unmount: NOT_MOUNTED unless `/temp0` is mounted and named, the mount gone and the
              files kept; AsyncOpen: 48000 Hz then 128 frames, then Open's checks and port
              (silence); GetVirtualKeycode: availability and Y/Z swap from AnyPS5, the US
              table rebuilt clean-room from Chromium (BSD-3); the other 38 layouts a named stop
              (D1: Microsoft's MS-PL German and French samples not accepted), and so are the 30
              US key codes where AnyPS5 answers 255 (D2; `docs/DECISIONS.md`); Ariel reading the
              PS5 SDK field for a PS5 title (the same answers for title E);
              WriteThrottlingStatus: no throttling (`0xFFFFFFFF`, 0, 0, 0), null EINVAL. Call
              sites read statically: Unmount in a destructor, result not read; FMOD's record
              driver start passes type 0/1, 128, 48000, format 2 (only when recording starts);
              GetVirtualKeycode only for IME keyboard events, which Ariel never delivers (no
              keyboard); the throttling word times 64 KiB picks a tier, failure the top one.
              Specs `research/libSceAppContent-spec.md`, `libSceAudioIn-spec.md` (new),
              `libSceConvertKeycode-spec.md` (new), `libkernel-spec/write-throttling.md` (new);
              tests test_files, test_audio_in (new), test_convert_keycode (new), each new
              function with a control run on defective stand-ins; review notes M1 (`/temp0`'s
              descriptor published atomically) and M2 (a descriptor open across Unmount, tested)
              fixed. `tools/coverage.py` classes
              the four libraries. Open: the console's answers unmeasured; 6c1efc7 / 5e58891
              differ on AudioIn's types 2-5 and formats; the 30 disputed key codes undecided
              (answered from Chromium's table since 2026-12-22, `docs/DECISIONS.md`); not run on the board. Recount not
              rerun: 4 functions fewer expected
        - [x] Acm 2, review PASS 2026-11-25; clean-room rewrite of acm.c, title D's panner included
              (2026-11-25): libSceAcm ContextDestroy and
              ConvReverb_SharedInput (both libfmod.prx), in `system/libs/acm.c`; AnyPS5 5e58891
              Export.cpp:294-301, 303-381 (job 49-92, FFT stage 94-170), level 3, rank 6.
              Destroy: 0 / unknown 0x81940002, else the slot freed (no batch is ever in flight in
              Ariel); a later create gets a new number. The reverb builder writes the FFT input
              stage, the header and the jobs and descriptors exactly, moves the ring, checks in
              the source's order; 5e58891's two own ring guards (unmeasured, absent in 6c1efc7)
              are named stops; a batch holding the job stops at the start, as the panner's.
              FMOD (read statically): the context is made and destroyed by the Convolution Reverb
              DSP's register / deregister callbacks behind a switch that is on by default; the
              builder and the start run only if the title creates that DSP (not known). Spec
              `research/libSceAcm-spec.md` ("Title E's use", two new sections, "Gaps"). acm.c and
              test_acm.c rewritten whole, Ariel's own, from the spec's facts only (no other
              implementation's code, tables or test values). First review: provenance passed;
              two readings were wrong (B1: the per-position fields in slot order; B2: the FFT
              stage's check order) and gaps P1, R1-R8 closed by facts the reviewer recorded
              (Export.cpp lines in the spec); fixed in a second commit. Only gap P2 (a null
              buffer with room) stays a named stop. test_acm 844 checks, 14 controls on
              defective stand-ins (no mutation builds). Open: the console's answers unmeasured;
              what a reverb job computes; when FMOD deregisters
        - [x] The rows shared with title D: agree with `main` which track takes each library before
              starting it
              Closed 2026-12-07: none left for title E (the last three, `libSceAgc` and `libSceAjm`,
              landed the same day, claims released).
