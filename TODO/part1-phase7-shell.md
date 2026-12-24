# TODO: Part I: Phase 7, shell, MVP, overlay, title end

Part of the TODO index: [`TODO.md`](../TODO.md). Part I, Phase 7: console shell, MVP slice, overlay plane, title end notice (up to the system UI's design item).

- [ ] **Phase 7:** console shell, independent of Part III
  - [~] The USB drives' reading state (`sdk/PROPOSAL-usb-state.md`, approved 2026-12-19): steps 1
        and 2 done on the CPU (review PASS each; `shell/README.md`, "USB drives' reading state").
    - [ ] Step 3, the board (the author's batch, a new image): a drive with titles, one with none,
          one ext4; the sign, the toasts, the time from the plug to the titles
    - [ ] Older, found by step 2's review: the parent watch on `/mnt` is one inotify watch for
          every root under it, mapped to the last root added (`shell/launcher/register.h:589-593`),
          so a drive's creation never makes its roots due (only the 15 s full resync). Before
          fixing it: a test that a parent event drained after `usb_reg_read` does not push a fresh
          drive's immediate scan back by the wait (`register.h:514`)
    - [ ] Minor (step 2's review): a title copied to a drive less than 10 s before the plug is left
          out of the toast's count and registered silently later (`shell/launcher/usb_reg.h:91`);
          a failed `library_reload` lets the drive's count come from the old library
          (`launcher.c` ~3263); `usb_reg_test` has no title-end step + reload and counts by path
  - [ ] Native controllers (planned 2026-11-09, `docs/ROADMAP.md` section 6; a proposal first): DualSense in full
        (motion, touchpad, LEDs, adaptive triggers, USB haptics / speaker / mic), DualShock 4, Xbox, generic pads
    - [x] Sony pads over USB for the first release (`sdk/PROPOSAL-sony-pads.md`, approved 2026-12-19:
          1A 2A 3A 4A). Step 1 (CPU) done 2026-12-19: the `playstation` table, the touch pad's
          click from the sibling Touchpad node, Create as `ARIEL_PAD_SYSTEM_CREATE`;
          `pad_sony_test` 0 failures, 9/9 controls (`shell/README.md`, "Sony pads"); review PASS.
      - [x] Step 2, the board with the author's DualShock 4, done 2026-12-19: every `sony-*` case
            passes (`docs/BOARD-FACTS/input-and-display.md`, "A DualShock 4 over USB"); up and
            left = 0, L2 / R2 bits on at analog 2..13, dead zones 8 / 10 (2026-12-19), the
            Machenike unchanged
      - [x] Step 3, docs: `docs/PS5-ALIGNMENT.md` (the Create row, the point-5 deviation, the pad
            API row) and `docs/BOARD-FACTS/input-and-display.md`, 2026-12-19
      - [ ] Not checked: the launcher's own process opening the Touchpad node on the image (the
            board step read it as the test runner's user)
    - [ ] Generic USB pads through SDL's controller database for the first release
          (`sdk/PROPOSAL-sdl-pads.md`, approved 2026-12-20: 1A 2A 3A, point 4's table, 5A).
          Step 1 (CPU) done 2026-12-20: `pad_sdl_test` 0 failures, 10/10 controls
          (`shell/README.md`, "SDL pads"). Step 2 (image) done 2026-12-20: the
          package `ariel-gamecontrollerdb`, 582 Linux USB lines, About 30 entries.
      - [ ] Step 3, the board with a listed generic USB pad (the author's pad not named yet; the
            Machenike's HID mode `2345:e02e` is not listed), in the single board batch
      - [x] For the UI track: a generic pad's labels. Settled 2026-12-22: the PlayStation's, as on
            every pad (`docs/DECISIONS.md`)
      - [ ] A DualSense (054c:0ce6) or DualSense Edge (0df2) never run (the author has none,
            2026-12-19): same driver and key list by the source, but `sony-device`,
            `sony-deadzone` and `sony-all` owed on a real one; the dead zones 8 / 10 are the DS4's
            and `ariel_pad_get_info` reports them for every `playstation` pad until then
      - [x] For the UI track: the PlayStation shapes. Settled 2026-12-22: every pad shows them, by
            position, with no family rule (`docs/DECISIONS.md`; `shell/launcher/prompt.h`).
            `ARIEL_PAD_SYSTEM_CREATE` exists, unused until screenshots
      - [ ] After the release (point 5): touch contacts and motion in `ariel_pad_data`, rumble
            (`CONFIG_PLAYSTATION_FF` is off in the image), light bar and player LEDs, adaptive
            triggers: each its own proposal or amendment
  - [x] **MVP slice on the current Bazzite** (decided 2026-11-05, tag `phase7-mvp-done`,
        2026-11-06): gamepad input, the launcher, the title launch over a DRM lease, audio out
        (`shell/README.md`; full record: `docs/HISTORY/phase7-mvp.md`, "Phase 7 MVP slice, closed").
        Open follow-ups:
    - [ ] Time the launcher's frame stages: 58.2 flips/s against `cube_kms`'s 60.0 (the CPU
          side; the per-frame check likely); make the checks optional. 2026-11-06: 56.3 and
          55.1 flips/s with ~30 moves; the frames lost track the reference rebuilds (about 3
          per rebuild with or without the audio thread, the mute run included), not the audio;
          not measured directly
    - [ ] A title sees the system's revoke as a failed flip (`ENOENT`) and ends with an error
          before `SIGTERM`: a video-out port in the SDK (register buffers, submit flip, the
          system's mode) would make it a clean end. A proposal, later
    - [ ] Home still held when the launcher returns is counted as a menu press (harmless now;
          matters when Home gets a menu action)
    - [ ] A system mixer (one port per process now): on the Phase 6 image, with
          `sceAudioOutOutputs` over several ports and system sounds over a title
    - [ ] 2 periods: 0 underruns idle and under GPU load (`20261106-125208-phase4-audio-load`);
          not under CPU load. Lowering the default of 4 changes the SDK: a proposal first
  - [ ] The full shell: launcher listing the titles found, `evdev` input, ALSA audio (a stream)
    - [x] The library (`sdk/PROPOSAL-game-library.md`, approved 2026-11-09): `ariel_launcher --games DIR`
          lists the titles of `~/ariel-lab/games/` (copied once; the third title copied 2026-11-09) with
          their `icon0.png` covers and `param.json` names, Cross runs `ariel-run` on the folder. CPU and
          offscreen done (`20261109-102448-phase7`, 7/7); **on screen done: `launcher-games`
          `20261109-123313-phase7-kms`** (PASS, the author "y"): title A started from the launcher on the
          lease (`ariel-run`'s atomic commits on the leased primary plane), played 372 s, Home held, the
          launcher back in 38.7 ms with the scanout check right; 3534 menu frames right before their flip,
          0 audio underruns, no trap, no kernel message. `launcher-game-auto` not run (the pad case covered it)
      - [ ] ~~Lease the overlay plane too, so `ariel-run --fps` works under the launcher~~ replaced
            2026-11-17: the launcher keeps the overlay plane and draws the HUD and the Home menu on
            it (`sdk/PROPOSAL-home-menu-over-title.md` 1A, `sdk/PROPOSAL-frame-telemetry.md`); the
            steps are in "Frame telemetry and the Home menu over a title" (Now)
      - [ ] The backdrop (`pic0`), the 2:3 hero card, blur and motion of `DESIGN.md`'s Home
      - [ ] `icon0.dds` (BC7) straight to the GPU instead of the PNG: BC formats in the SDK first
      - [x] Title C headless: `run-c` in `tests/plans/system.tests`; past `n1-v6FgU7MQ` (batch 2a), it
            stopped at `sceCoredumpRegisterCoredumpHandler` (`eboot.bin+0xaf2f`,
            `20261109-170530-system`); libSceCoredump's four written (`coredump.c`, batch3.md
            "Coredump", the handler recorded, never called): now stops at libSceRtc
            `sceRtcGetCurrentClockLocalTime` (`eboot.bin+0x1afb4`, `20261109-182436-system`)
      - [x] libSceRtc lot 3 (`research/libSceRtc-spec.md`, "Lot 3"): A and C's 8 (the local
            clock, the calendar, ticks, RFC 3339 both ways); test_rtc 40 + 2 controls. Board
            `20261109-215729-system`: run-c to libScePlayGo `scePlayGoInitialize`
            (`eboot.bin+0xeb3c`); run-a, run-b 45 s exit 0, run-h unchanged
      - [x] libScePlayGo, title C's 15, fully installed (`playgo.c`,
            `research/libScePlayGo-spec.md`): the chunk table's count (`playgo-chunk.dat` +0x0A),
            every chunk local fast, ETA 0, nothing queued; pgo_stub's codes and check order,
            AnyPS5 where pgo_stub states its own extension; no table = a named stop.
            test_playgo 74 + 2 controls. Unbound 334 -> 319 (C 224). Board
            `20261111-103403-system`: C past PlayGo (1 chunk), through its engine start, to
            libSceHttp2 `sceHttp2CreateTemplate` (`eboot.bin+0x13fbd65`), 1 s in
      - [x] libSceHttp2, C's 13 local functions (`http2.c`, `research/libSceHttp2-spec/basics.md`):
            templates, requests, their settings and headers, delete / term, pool stats; one id
            counter for every handle (AnyPS5); what no source answers stops. test_net 91 + 3
            controls. Unbound 319 -> 306 (A 207, C 211). Board `20261111-105355-system`: C
            creates template 2 (version 2, proxy flag 1) and stops at libSceNpWebApi2
            `sceNpWebApi2PushEventCreateHandle` (`eboot.bin+0x67f9a71`)
      - [x] libSceNpWebApi2 push events, C's local ten (`np_web_api2.c`,
            `research/libSceNpWebApi2-spec.md`, "Push events"): handles, filters, both kinds of
            callback (kept, never called: signed out), delete user context, terminate; where
            AnyPS5 and shadPS4 differ on an unknown id, a named stop. test_net 131 (+40, with
            controls). Unbound 306 -> 296 (A 197, C 202). Board `20261111-115305-system`: C
            creates push handle 2 and stops at libSceVoiceQoS `sceVoiceQoSInit`
            (`eboot.bin+0x6802b05`), 1 s in
      - [x] libSceVoiceQoS, C's 12 (`voice_qos.c`, `research/libSceVoiceQoS-spec.md`): Init /
            End, the local endpoint's two ports (volume, mute), remote endpoint and connection
            slots (7 for a game); packets, device attributes (selectors 5, 6, 8), a non-finite
            volume and a connect to an endpoint never created stop, named (no source).
            test_voice_qos 114 + 2 controls. Unbound 296 -> 284 (C 190). Board
            `20261111-163027-system`: C's Init gets 0, nothing else of the lot is called; C stops
            at libSceNet `sceNetGetMacAddress` (`eboot.bin+0x1955c`), 1 s in
      - [x] libSceNet `sceNetGetMacAddress` and C's two pool calls (`net.c`,
            `research/libSceNet-spec/pool-mac.md`): the board's wired adapter's address (decision
            2026-11-10; AnyPS5 makes one up); `sceNetPoolDestroy`, `sceNetGetMemoryPoolStats`
            (4 bytes in use, as a PS5 reports). C keeps 6 bytes on 0, an empty array on an error
            (`eboot.bin+0x1955c`). test_net 154 (+23, a control). Unbound 284 -> 281 (A 196,
            C 187, H 35). Board `20261111-165406-system`: C gets the address of `enp4s0` and
            stops at libSceShare `sceShareInitialize` (`eboot.bin+0x6882471`), 1 s in
      - [x] libSceShare, C's 4 (`share.c`, `research/libSceShare-spec.md`): Initialize,
            Terminate, FeaturePermit / FeatureProhibit keep the prohibited-feature mask; no
            capture feature in Ariel. C only logs an error (`eboot.bin+0x6882420`). The result 0
            is AnyPS5's silent stub (level 6); a second Initialize, a call before it, other heap
            or priority and flags 0 stop, named. Sysmodule `0x10f` named. test_share 32 + 2
            controls. Unbound 281 -> 277 (A 192, C 183). Board `20261111-171813-system`: C's
            Initialize(0x20000, 700, 0x1fff) gets 0, nothing else of the lot is called; C stops
            at libSceNetCtl `sceNetCtlRegisterCallback` (`eboot.bin+0x50f5e7`), 1 s in
      - [x] libSceNetCtl, C's 6 (`net_ctl.c`, `research/libSceNetCtl-spec.md`): eight
            callback slots, one event per change of state, GetState, GetNatInfo's size
            word, Term a no-op. No link until the sockets leave loopback (the author's
            choice 2026-11-11; one function, `net_ctl_connected()`, for the real-network
            batch; the board's link since 2026-11-13, `sdk/PROPOSAL-net.md` step 2).
            test_net 206 (+52, 1 control). Unbound 277 -> 271 (A 191, C 177).
            Board `20261111-173848-system`: Register, Check, the callback's GetState,
            GetInfo(4) `NOT_CONNECTED`; C stops at libSceAgc `sceAgcAcbCopyData`
            (`eboot.bin+0x5e60109`), 1 s in: lot 12c below
      - [x] libSceAgc `sceAgcAcbCopyData`, lot 12c-1 (`agc_cb.c` `copy_data()`,
            `research/libSceAgc-spec/lots-12c-12d.md`, "Lot 12c-1"): the console's compute form, selectors
            unshifted; RADV's timestamp words checked with a control. test_agc_cb 273. Unbound
            271 -> 270 (A 190, C 176). Board `20261111-175810-system`: C writes four GPU
            timestamps (TIMESTAMP to TC_L2, 64 bits) and stops at libSceAgcDriver
            `sceAgcDriverSubmitAcb` (`eboot.bin+0x6888000`), 1 s in: the compute queue in the
            submission, lot 12c below
      - [x] `/download0` has no mount for C ("no mount for this path" on an open and a mkdir
            under it, seen in `20261111-163027-system`). Read 2026-11-12: C declares
            `downloadDataSize` 0, so no mount is right (AnyPS5 the same); ENOENT is the POSIX
            answer of three of its four calls; only `mkdir("/download0")` has no source (any
            error leads C the same way, it goes on); recorded in
            `research/storage-layout-spec.md`, "Disagreements and gaps". No code change
      - [ ] libSceVoiceQoS selector 5 of `GetLocalEndpointAttribute` (C reads it at
            `eboot.bin+0x6804952`): libSceVoice port attribute 1001 of an input device port with
            no device; no source for the value. Reached only if C creates a local endpoint
      - [x] libSceNpWebApi2 push contexts and requests, title E's 11 (2026-12-01,
            `research/libSceNpWebApi2-spec.md` "Requests and push contexts"): a send and a push
            context create answer 0x80553407 `NOT_SIGNED_IN`, the name from title E's own error
            table (rank 2; AnyPS5's 0x80553406 is `REQUEST_NOT_FOUND` there); response reads and
            Start / Delete of a push context are named stops. Not run on the board
      - [ ] libSceNpWebApi2 `SetRequestTimeout`, `CheckTimeout` (title C only): unbound
      - [ ] **Title C stops at a predicated jump** (AR-203, 9.25 s, the author's run from the launcher,
            2026-12-24, image 0.1.0-dev at the 2026-12-24 commit; `private/` log
            `title-runs-20261224/run3/launcher.log`, lines 129370-132680): `sceAgcDriverSubmitDcb`
            refuses it by name (`system/libs/agc_submit.c`, "the submission does not follow
            SET_PREDICATION", there since 2026-11-13). The buffer sets predication
            (`sceAgcDcbSetPredication` condition 1, op 3, waitOp 1, an address), writes a
            `sceAgcDcbJump` to a 195-dword target, sets that packet's PREDICATE bit
            (`sceAgcSetPacketPredication`), then turns predication off (op 0, no address). The
            INDIRECT_BUFFER (0xc0023f01) is at dword 94 of a 120-dword buffer that is itself reached
            by a jump. To do: how the submission, which follows jumps on the CPU
            (`sdk/PROPOSAL-dcb-jump.md`), carries out a predicated one; a proposal first
      - [x] libSceHttp's sending and reading for plain `http://` (H: `sceHttpSendRequest`,
            `ReadData`, `GetStatusCode`, `GetAllResponseHeaders`, `AbortRequest`; `http.c`,
            `research/libSceHttp-spec.md` "Sending and reading", `sdk/PROPOSAL-net.md` step 3,
            2026-11-13); `https://` since step 4 (2026-11-13, `ssl.c` on the board's OpenSSL,
            "https://" in the spec; the console's CA list `/system/common/cert/CA_LIST.cer`,
            which H looks for, stays absent); keep-alive reuse per connection handle since
            2026-11-13 ("Keep-alive" in the spec, Ariel's reading: no source has the console's
            pool rules; test_http 221)
      - [ ] libSceHttp2 sending and reading: `sdk/PROPOSAL-http2.md`, approved; step 1 (the
            synchronous calls on the shared engine), step 2 (SSL options and callback,
            authentication) and step 3 (cookie boxes) done 2026-11-15, step 4 (the asynchronous
            calls) 2026-11-16 (Class B step 7 below). Amendment 1 (calling the redirect
            callback, which C sets on every request) approved and done 2026-11-16. Not run on
            the board: `run-a` / `run-c` headless
      - [ ] libScePlayGo open: the install speed a console starts at (AnyPS5 full, pgo_stub
            trickle), the console's answer for a package without a chunk table (Ariel stops)
  - [ ] Title launch with the reserved slice; display handed back on exit or crash (watchdog)
  - [x] System overlay on a KMS plane (`sdk/PROPOSAL-overlay-plane.md`, approved A): the SDK display's
        overlay plane (plane 69, AR24 linear, every CRTC: `20261108-145807-part2`) and its first use, the
        `ariel-run --fps` counter (CPU `test_fps` 10/10). `tests/agc/scanout --overlay`: transparent = the
        reference, the counter seen on a flip and by an overlay-only commit (`20261108-164552-part2-kms`);
        the counter on the screen in `20261108-164741-system-kms`. Open: the Home menu over a running
        title on the same plane
  - [ ] Why a title ended (`sdk/PROPOSAL-title-end-notice.md`, decided 2026-11-13): the end
        record and Ariel's error codes (`docs/ERROR-CODES.md`) done, the launcher's notice with
        Close / Details done on the CPU (`shell/README.md`, "Why a title ended"). Open: the board
        run (`launcher-games`, a title that stops: H); the notice's design done in the prototype
        and `DESIGN.md` ("Why a title ended", approved 2026-11-19) and followed by the launcher
        (`ui_layout_test` section 31 against Edge); a third
        action, sending the error log to Ariel's server (not designed)
      - [ ] For the UI track (note from the main track, 2026-12-19; `sdk/PROPOSAL-error-reports.md`
            step 4b; here because `TODO/part1-phase7-ui-design-b.md` is at the 500-line limit): the
            notice has a **third row, "Save report"** (`NOTE_SAVE`), between Close and Details
            (`note_focus` 0 / 1 / 2), and a **status line** under the rows while a save is going or
            after it: `NOTE_SAVING`, `NOTE_SAVED` + "ARIEL-GAMES\ARIEL-REPORTS\<file>",
            `NOTE_SAVED_USB` + "<N>: ARIEL-REPORTS\<file>", `NOTE_SAVE_FAIL` + the reason,
            `NOTE_NO_DRIVE`, `NOTE_SAVE_BUSY` (`shell/launcher/report_run.h`; the text from `report_status_text`,
            handed in `struct state` `note_status`). Drawn now as a neutral stand-in (Settings'
            row; the line in Label, dim, `NOTE_COL_GAP` under the rows, the log under it, cut to
            end above the hint row's top: 7 lines of the 10 in the long sample, 5 with the line);
            `ui_layout_test` 31 judges the prototype's two rows with Details one row step lower.
            Owed: the row and the line in `home.html` and `DESIGN.md` ("Why a title ended"), a
            new Edge measure (`te.mjs`), and whether the log's cut at the hint row is the look
            wanted; `--dump-notice save` draws the Saving state
            **The look done** (UI track, 2026-12-19, the author's choices): the line keeps main's
            sentences; a pulsing mint dot (the USB sign's) in the column's pad while saving; the
            result in ink, no drive and busy dim; the row reads "Report saved" once saved, Enter's
            hint gone (DESIGN/overlays.md "Why a title ended"; `note_at_of` in home.h). Still
            owed: the third row and the line in `home.html` with a new Edge measure, the log's
            cut at the hint row, the board (`launcher-games`, a title that stops)
  - [ ] **Notifications** (`sdk/PROPOSAL-notifications.md`, approved 2026-12-22): step 1 the keyed store
        and queue in the launcher (UI session), step 2 the banner (UI), step 3 a title's
        `sceKernelSendNotificationRequest` through the dialog page (main, `system/`), step 4 over a
        title in the HUD thread's layer (UI, the board in a batch), step 5 the list (UI); step 6
        trophies in the **next version** after 0.1.0 (`research/libSceNpTrophy2-spec.md`).
        Steps 1, 2, 4 and 5 are on `main` (2026-12-23); step 3 open; the board by hand, pending
    - [x] Steps 1 and 2 done and wired into the launcher (2026-12-22)
    - [x] Settings > Notifications (2026-12-22, review fixes of 2026-12-22): Allow Pop-Up, Show Preview,
          Display Time, per-type "not during games" rows (stored now, read by step 4)
    - [x] Step 4, the banner over a title in the HUD thread's layer, with the title's icon
          (review fixes of 2026-12-23; review PASS 2026-12-23); the board in a batch
    - [x] Step 5, the list behind a bell beside the power button with an unseen counter (the
          author's change of 6A, 2026-12-23: no Settings category, no Home menu row),
          review fixes of the same day; review PASS 2026-12-23; the board in a batch
    - [ ] Play Sound and Haptic rows once audio cues and vibration exist
    - [ ] The bell in the design prototype `shell/design/home.html` (ui_layout_test's bar has no bell)
    - [x] The card ran past the right edge on 16:10 modes: the whole launcher scaled by height
          only; now the grid is fitted and centred on screens narrower than 16:9 (layout.h
          `ui_grid_h/ox/oy`, bands above and below; 16:9 and wider unchanged); 2026-12-23, test
          fixes of 2026-12-23 (ui_layout_test section 37); the author approved the
          previews and the review PASSed 2026-12-23. Not drawn narrow in the test: the title-ended
          notice, boot_scene, the loading bar, the OSK name form; the board in a batch
    - [x] The notification banner and the bell's list decluttered (the author, 2026-12-23): no
          line that repeats the type's name, "+N" and the Home cue in one cluster, the cue in the
          hint ring, no keys in the list's footer that the hint row shows, test
          of 2026-12-23; previews approved, review PASS 2026-12-23
    - [x] The banner's shadow no longer bands: one smooth profile baked into the atlas
          (`shadow.h`), 9 quads on the GPU, the same texels on the CPU path over a title;
          2026-12-23, follow-ups of 2026-12-23; previews approved, review PASS 2026-12-23; the board
          (the stretched one-texel quads on the real GPU) in the next batch
    - [ ] The Home menu's bell note (`HMD_BELL_NOTE`, home_menu_draw.h:129) still names Square
          and Options: look at it in the next declutter pass
