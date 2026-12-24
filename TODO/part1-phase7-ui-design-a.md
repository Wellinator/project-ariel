# TODO: Part I: Phase 7, system UI design, first half

Part of the TODO index: [`TODO.md`](../TODO.md). Part I, Phase 7: the system UI's design item, first half (steps 1 and 2, Library, title page, Settings, Home menu, first run, Users, Dialogs).

  - [ ] The system UI's design (`PRODUCT.md`): home and library, the Home menu, settings,
        boot / first run, prototyped as static HTML within what the renderer draws
    - [x] Step 1: the product record, `PRODUCT.md` (2026-11-06)
    - [x] Step 2 (2026-11-06): direction "Field Grid" chosen; the home screen prototype
          `shell/design/home.html`, two review rounds (8 fixes, 3 regressions fixed)
    - [x] Revision 2 (target UI: title art, rounded, blur, particles); the author chose
          "Aurora", the other two kept as themes; revision 3: light through water
    - [x] The Library (2026-11-06): structure "Toolbar and grid" chosen; filters, sort, favorites
    - [x] The title page (2026-11-06): structure "Hero with an action row" chosen; Play,
          Favorite, Options (illustrative values), Information (only what the system knows)
    - [x] Settings (2026-11-06): structure "Rail, list and preview" chosen; Appearance (the
          theme previews as the focus lands, reduce motion), Display, Sound, Controllers (a
          button test), System; board values where they exist, the rest marked illustrative
      - [x] Display, Mode as a list (2026-11-07): the monitor's modes, the detected one
            tagged; another one is tried under the first run's 15 s keep-or-revert question
            (one shared implementation). Key test 16/16 (`modetest.mjs`; the previous
            version fails 14). Hooks `?sec=settings&smode=1`, `?sec=settings&sconf=1`
    - [x] The Home menu over a title, the prototype (2026-11-07): the PS5's model, researched
          first (`docs/PS5-ALIGNMENT.md`, "The system over a running title"): a press opens the
          menu over the running title (dimmed), held 1 s goes to Home with the title open, the
          title is closed from the menu after a question. Structure "Settings columns over the
          title" chosen of three: This title (Resume, Go to Home, Settings, Close title), Sound,
          Controller, Power; all marked illustrative. Home shows the open title first ("Open",
          "Resume"); another title is refused until it is closed. Key test 33/33
          (`hmtest.mjs`); finish review "ship" after three rounds (3 fixes, then the sample-art
          note made legible over bright art). Hooks `?run=1&hmenu=1`, `?run=1&hhome=1`.
          Code review (2026-11-07): 9 defects fixed (modes left open behind a title, the Power
          message, the Library's focus, Home held on the system's screens, a tap shorter than a
          frame, the rail cleared by a theme change, no art fallback, the miniature's lead, the
          header's clock); key test 47/47, the previous version fails 10 of them
      - [~] The overlay proposal (written and approved 2026-11-17,
            `sdk/PROPOSAL-home-menu-over-title.md`: the system's plane, the launcher's): a system display plane or the display taken back with the
            title paused (`System overlay on a KMS plane` above), and a title kept open behind
            Home (today holding Home ends it); also the status a title reads
            (`is_system_ui_overlaid`, level 3)
    - [x] First run (2026-11-06, reworked the same day at the author's request): after the
          boot on the first power-on, setup in Settings' three columns (the first version's
          centred card was dropped as generic). Language (six Latin-1 languages, English the
          default; the panel shows the tab bar and the question in the focused language),
          Screen (the monitor's modes, the detected one chosen, another one kept or reverted
          under a 15 s confirmation, Revert focused; Sound and name dropped), then a welcome:
          the boot's mark over the water, "Welcome", Home by itself after about 7.7 s. Two
          finish-review rounds, all fixes closed. Language also a row of Settings, System
          (illustrative); Settings rows scroll past nine. Hooks `?first=1&fstep=0..2`,
          `?first=play`
    - [ ] Users (the author, 2026-11-13; `PRODUCT.md`, "Users on the console"): web prototype
          first, the launcher in C when the board is back; one step per session
      - [x] U1: the record (2026-11-13): pre-baked avatars (three generic ones first), no guest,
            no passcode, log in automatically with one user (on by default), names of at most
            16 bytes, a gamepad-first on-screen keyboard; open: byte or character count, user
            numbering and how many users the console keeps
      - [x] U2: the three generic avatars (original, sea motif) in `shell/design/avatars/`
            (2026-11-13): nautilus / teal, jellyfish / indigo, manta / coral; one rounded line
            over a lit ground; all inside a radius-48 safe circle, asserted by `avatars.py`.
            The author: "ficaram perfeitos"; the crop is the circle (closest to the PS5, chosen
            under "prossiga")
      - [x] U3: "Who is playing?" after the boot (2026-11-13; `DESIGN.md`, "Who is playing"):
            the users (three examples, `?users=1..4`) and "Add user" at x 96, 192 px avatar
            circles, the system's focus ring; one user with log in automatically goes straight
            to Home (`?autologin=0` asks anyway); the first run comes first. Key test 20/20
            (`whotest.mjs`, local); controls: the previous page fails 16 of 18, and a copy
            without the section-key guard fails "E: no sections yet" (the first version of the
            test pressed E then Q, which cancel out, and missed it). Regressions: hmtest 47/47,
            settest 39/39, pagetest 23/23, firsttest 35/35 (settest and pagetest now open with
            `?users=1&boot=play`); modetest 15/16, the same step fails on the previous page (the
            count already at 3 under headless timing, not this change). Hooks `?who=1&wsel=N`.
            "Add user" answered "not in the prototype yet" until U4
      - [x] U4: the on-screen keyboard (2026-11-14; `DESIGN.md`, "On-screen keyboard"): two
            review rounds (three layouts with the consoles' conventions by source, then three
            compositions of the chosen one); the author chose A1, one plate with a subtle tile
            per key. In the prototype "Add user" opens it; Done adds the user (in memory) and
            focuses it. Key test 37/37 (`kbtest.mjs`, local); controls: the previous page fails
            36 of 37, and a copy whose hold never fires fails 15 (the hold and what follows).
            The test caught two defects on the way: a wide key lost its column going up, and
            the release after a layer change typed a second letter. Regressions: whotest 21/21
            (its Add user steps now open and close the keyboard), hmtest 47/47, settest 39/39,
            pagetest 23/23, firsttest 35/35, modetest 15/16 (the old timing step). Hook
            `?kbd=1&kname=TEXT`. Not tested: the pad path (no gamepad under headless Edge)
            Review (2026-11-14, a new session): code review found a pending letter that survived
            Close / Done and typed itself when the keyboard reopened, no first capital on the
            `àé` layer, the strip 10 px past the content edge, and the key tiles teal in every
            theme (now from `surface-line`); a fresh visual reviewer over captures in the three
            themes found the hint row naming inert actions with the strip open, the strip's key
            unmarked, the strip on the plate's top edge on row 0, and Done saving signs alone.
            All eight fixed; kbtest 46/46, the page before the review fails 8 of the 9 new steps
            (the ninth checks the closed state, true before too). Regressions unchanged.
      - [x] U5: create a user: a first-run step and "Add user" (name with U4, avatar from U2).
            The author's order (2026-11-14): the avatar first, then the name; the first run
            gets a third step, User, after Language and Screen.
            - [x] U5a: "Add user" asks the avatar first (2026-11-14; `DESIGN.md`, "Who is
                  playing"): the set in the users' row, focus on the next of the set, then the
                  keyboard; the keyboard's Close comes back to the avatars. `addtest.mjs` 14/14
                  (local); controls: the page before fails 14, a copy whose Close returns to the
                  users fails the 2 steps that check it. kbtest 46/46 and whotest 21/21 updated
                  to the new flow; hmtest, settest, pagetest, firsttest unchanged, modetest 15/16
            - [x] U5b: the first run's User step (2026-11-14; `DESIGN.md`, "First run"): a new
                  console starts with no users; Choose an avatar in the first run's column, then
                  the keyboard over it; Done makes the first user, logs it in and starts the
                  welcome. firsttest 43/43 (8 new steps); controls: the page before fails 14, a
                  copy that routes arrows to the step behind the keyboard fails the step that
                  checks it (and 2 after). kbtest 46, addtest 14, whotest 21, hmtest 47, settest
                  39, pagetest 23, modetest 15/16 (the old timing step)
      - [x] U6: Settings, Users: rename, change avatar, log in automatically, delete (asks first)
        - [x] U6a (2026-11-14): the Users category (after Controllers; the author's choice), a
              row per user ("Playing" on the one logged in) and "Log in automatically" (On by
              default, switches), the panel with the avatar or every user and what the boot does
              next (`DESIGN.md`, "Settings, Users"). usertest.mjs 14/14 (12 + 2 with
              ?users=1); controls: the page before 0/14, a copy with the rows frozen at the
              first read and the switch unwired fails the 3 + 1 steps that check them. settest
              39 (the System step now passes Users), the other regressions unchanged
        - [x] U6b (2026-11-15): Select on a user opens a glass list like the Theme's (Change
              avatar, Rename, Delete; the author's choice): Change avatar goes over Who is
              playing's avatar row with the user's avatar focused, Choose or Back return to the
              user's row; Rename opens the keyboard with the name, caret at its end (Close keeps
              it, Done saves); Delete only drawn (a toast) until U6c. Hook ?umenu=1 [&usel=N].
              usertest.mjs 22/22 (20 + 2 with ?users=1); controls: the page before 0/20 (weak:
              the state read breaks without #k-label), a copy whose avatar Choose does not save
              and whose Close saves the name fails the 2 + 1 steps that check them (and 2
              after). settest 39, pagetest 23, hmtest 47, firsttest 43, whotest 21, kbtest 46,
              addtest 14, modetest 15/16 (the old timing step)
        - [x] U6c (2026-11-15): delete, asking "Delete <name>?" in place of the rows with Keep
              focused, no countdown; the panel says the saves go too and fades the avatar. The
              author's choices: the user playing can be deleted (the console then asks who is
              playing, or logs the one user left in by itself); the last user cannot (a toast).
              Hook ?udel=1 [&dsel=1]. usertest.mjs 36/36 (33 + 3 with ?users=1); controls: the
              page before fails 20 of 33; a copy without the playing user's path or the
              last-user guard fails 5; a copy without the index shift of the user playing
              fails 2. Regressions unchanged (modetest 15/16, the old timing step)
      - [ ] U7: the user in the session: the current user in the status bar; switch user and
            log out in the Home menu; a second pad asks who is playing (up to 4 logged in)
        - [x] U7a (2026-11-15): the user playing in the status pill, avatar (40 px inside the
              48 px pill) and name before the clock (the input dropped 2026-11-18), on Home and in the Home
              menu (the author's choice); nobody logged in: no avatar, no name. Follows a
              rename, an avatar, a delete and a log-in at once (read every frame, written on
              change). usertest.mjs 36/36 (pill checks added to 8 steps); controls: the page
              before fails all 33 (weak: the state reads .stx), a copy that reads the user
              once at load fails the 5 steps that check a change. hmtest's pill check now
              includes the user; regressions unchanged (modetest 15/16)
        - [x] U7b (2026-11-15): switch user and log out in the Home menu: a User category
              before Power (the author's choice; the PS5 keeps user switching in its Control
              Center, from memory, no source read). Both ask first like "Close <title>?" (Keep
              playing focused), close the title (it is the leaving user's) and open Who is
              playing with nobody logged in; Switch user focuses the next user, Log out the
              one who left; always asked, even with one user and auto log-in. Outside a title:
              later (the author's choice). hmtest.mjs 60/60 (13 new steps, 6 adjusted to the
              5th category); controls: the page before fails 18, a copy that keeps the user
              logged in and focuses the leaving user fails 5. Regressions green (modetest
              15/16, the old timing step)
        - [x] U7d (2026-11-17): switch user / log out with no title running; the author:
              Settings > Users and Home too. The status pill past Settings in the tab bar
              opens a menu with both; Settings > Users ends with the same two rows. No title
              open: no question; a title open behind Home: asked first, Keep the title
              focused. u7dtest.mjs 21/21; controls: the page before fails 22, a copy that
              does not ask with a title open and lands on the pill with nobody logged in
              fails 9. usertest updated for the two rows (33 + 3). Regressions green
              (hmtest 60, dlgtest 81 + 6 hooks, settest 39, pagetest 23, firsttest 43,
              whotest 21, kbtest 46, addtest 14); modetest 15/16, the count's timing, the
              page before U7d the same
        - [ ] U7c: a second pad asks who is playing (up to 4 logged in); deferred to a later
              version (the author, 2026-11-15)
      - [ ] The system side (SDK track, proposal first): `user_service.c` reads the users, their
            names and login / logout events from the system; the pad-to-user assignment
    - [ ] Dialogs (the author, 2026-11-15; `DESIGN.md`, "Message dialog"): the common dialogs a
          title asks the system for (libSceMsgDialog, libSceSaveDataDialog, libSceErrorDialog,
          libSceImeDialog, ...), drawn by the system over the title; web prototype first, one
          step per session; the title's libraries are the SDK track's
      - [x] D1 (2026-11-15): the message dialog, user message mode, over the running title
            (the author's choices: the message dialog first; the Home menu's veil and the
            column at x 96, no centred card; the prototype only). The five button types (OK,
            Yes / No, None, OK / Cancel, Yes / No with No focused) and the ids (place + 1)
            from AnyPS5 `6c1efc7` `MsgDialogParam.hpp`, `MsgDialogRequest.hpp` (level 3);
            Back answers the second button, nothing with OK alone (Ariel's, not measured); the
            message kept while the Home menu or Home is over the title, gone with the title.
            D on the running title opens one; hook `?run=1&dlg=TYPE`. dlgtest.mjs 25/25 + 1
            (hook); controls: the page before fails 23, a copy whose Home drops the message and
            whose Back answers the first button fails 4. Regressions green (hmtest 60, usertest
            33 + 3, settest 39, pagetest 23, firsttest 43, modetest 16/16, whotest 21, kbtest
            46, addtest 14; firsttest and kbtest alone, timing under parallel load)
      - [x] D2 (2026-11-15): the message dialog's progress bar mode (ModeProgressBar 2)
            (the author's choices: the bar in the buttons' place, 740 px, the rate at the
            right; P opens one, D unchanged). SetValue (up to 100), Inc, SetMsg on target 0,
            only while a bar runs (AnyPS5 `6c1efc7` `libSceMsgDialog/Export.cpp`, level 3); no
            buttons, the title closes it; Inc stopping at 100 is Ariel's. The stand-in title
            fills it in 5 s, a new message at 50 %. Hook `?run=1&dlg=progress&dbar=N&dhold=1`.
            dlgtest.mjs 38/38 + 1 + 1 (hooks); controls: the page before fails 12, a copy
            whose SetValue takes 101, whose Inc passes 100 and whose title sends no SetMsg
            fails 3. Regressions green (hmtest 60, usertest 33 + 3, settest 39, pagetest 23,
            firsttest 43, modetest 16/16 alone, whotest 21, kbtest 46, addtest 14)
      - [x] D3a (2026-11-15): the error dialog (libSceErrorDialog) over the running title
            (the recommended options, the author's "Prossiga"): the message dialog's layout,
            "<title> · error", the code in a dim Label line under the text, one OK. Facts
            (AnyPS5 `6c1efc7` `libSceErrorDialog/Export.cpp`, level 3): a 16-byte parameter
            (size, error code, user), one at a time, no result (only finished), closed by the
            title too; the words and the code's writing (0x + eight hex digits) are Ariel's. R
            on the running title; hook `?run=1&dlg=error&dcode=HEX`. dlgtest.mjs 48/48 + 3
            hooks; controls: the page before fails 10, a copy that opens a second one, drops
            the leading zeros and reports a button fails 4. Regressions green (hmtest 60,
            usertest 33 + 3, settest 39, pagetest 23, firsttest 43, modetest 16/16 alone
            (15/16 once in the sequence, the count's timing), whotest 21, kbtest 46, addtest 14)
      - [ ] D3b: the system message mode (ModeSystemMsg 3)
            - [x] Type 6 (2026-12-22, AR-203: title E's Friends tab; approved by the author): one
              OK and Ariel's own words, the request on the page's `sys_type`
              (`sdk/PROPOSAL-ime-dialog-channel.md`, Amendment 6; that 6 is the PSN communication
              restriction is inferred, `research/libSceMsgDialog-spec.md`, "Mode 3")
            - [ ] Type 6 seen on the board, before 0.1.0: Friends tab, OK, the menu goes on, the tab
              entered a second time
            - [ ] The other types (0, 4 and any other): a stop by name until a title asks one; types
              0, 1, 2, 4, 5 have PS4 names, no source gives their words
      - [x] D4a (2026-11-15): the save data dialog's list (libSceSaveDataDialog, mode 1)
            (the recommended options, the author's "Prossiga"): Settings rows in the column
            at x 96 (title, date), the focused save's params in the preview panel's place.
            Facts (AnyPS5 `6c1efc7`, level 3): the items (user, title id, 32-byte directory
            names), the result (mode, result 0, button 1, the directory), a save's title /
            sub-title / detail / mtime (`libSceSaveData.native/SaveData.hpp`); Back as a
            cancel, an empty list as one OK, the words and the date are Ariel's. S on the
            running title; hook `?run=1&dlg=save&dsel=N&dempty=1`. dlgtest.mjs 62/62 + 4
            hooks; controls: the page before fails 12, a copy without the scroll, without the
            name filter and whose Back returns a directory fails 4. Regressions green (hmtest 60,
            usertest 33 + 3, settest 39, pagetest 23, firsttest 43, modetest 16/16, whotest
            21, kbtest 46, addtest 14)
      - [x] D4b (2026-11-15): the save data dialog's progress bar (mode 5) (the recommended
            options, the author's "Prossiga"): the D2 bar under Ariel's words, the save being
            written in the panel; choosing a save in the S list leads to it. Facts (AnyPS5
            `6c1efc7` `tests/GuestSaveDataDialog.cpp`, level 3): the same items; runs until
            the title closes it, at 100 % too; one at a time; SetValue / Inc on target 0, up
            to 100; no SetMsg; the result after the close carries mode 5, result 0 and the
            directory. Hook `?run=1&dlg=saving&dbar=N&dhold=1`. dlgtest.mjs 68/68 + 5 hooks;
            controls: the page before fails 7, a copy that takes SetMsg and drops the
            directory fails 3. Regressions green (hmtest 60,
            usertest 33 + 3, settest 39, pagetest 23, firsttest 43, modetest 16/16, whotest
            21, kbtest 46, addtest 14)
      - [ ] D4c: the display types (save / load / delete: their values are not in a source
            read) and the confirmations (overwrite, delete): user / system message and error
            code parameters whose layouts AnyPS5 says have no source
      - [x] D5 (2026-11-17): the IME dialog (the recommended options, the author's
            "Prossiga"): the U4 keyboard over the running title, "<title> · text" on top, the
            field's label, the title's enter label on Done; T opens a "Name" field. Facts
            (AnyPS5 `6c1efc7` `libSceImeDialog`, level 3): size 1..2048 UTF-16 units, typing
            stops at it, line breaks dropped, one at a time, end statuses 0 / 1 / 2, a cancel
            or an abort keeps the buffer, enter labels Done / Send / Search / Go, the keyboard
            starts small. Hook `?run=1&dlg=ime&dtext=&dmax=&denter=`. dlgtest.mjs 81/81 + 6
            hooks; controls: the page before fails 12, a copy that writes the buffer on a
            cancel, takes any size and keeps line breaks fails 4. Regressions green: hmtest 60, usertest
            33 + 3, settest 39, pagetest 23, firsttest 43, modetest 16, whotest 21,
            kbtest 46, addtest 14
      - [ ] D5b: the IME dialog's open parts: the field types (number, password, URL, mail:
            Param.type is read but not applied in AnyPS5), multiline (option 1; AnyPS5 drops
            line breaks even then), the title's text filter, the panel size and position
            (AnyPS5 reports 1920 x 1080, unmeasured), and what Home does over a title's
            keyboard on a PS5
      - [ ] D6: the message, error and save data dialogs in C over the title. The page and the
            launcher's share: sdk/PROPOSAL-ime-dialog-channel.md, Amendment 2, proposed 2026-11-25
            (6A blocks on the one page, 7A the launcher reads the saves' .param, 8A UTF-8 kept,
            10A Back answers OK alone; review PASS on the 3rd round), approved 2026-11-25 ("Aprovado, prossiga"). Then
            MsgDialog with ErrorDialog (page + rules, drawing with previews, wiring), then
            SaveDataDialog; the libraries a title track's, with a claim
        - [x] Step 1 (2026-11-25, review PASS): kinds 3 and 4 on dialog_page.h (18548
              bytes; the common request, the bar block, ans_button) and dialog_host.h's rules
              (refused cases, buttons by type, Back 10A, the bar taken whole, `shows`: the
              launcher keeps showing the keyboard kinds only until the drawing lands);
              dialog_test 130 checks, 7 new controls. Open (review): kind 4 over 1024 bytes, a
              stale bar block of an earlier request and a second progress bar not tested
        - [x] Step 2 (2026-11-25, review PASS): the drawing, shell/launcher/msg_draw.h
              (veil, from line, text pre-wrap cut at 14 lines, 740 px rows, mode 2's bar, the
              error code, Back / OK hints by 10A); msg_draw_test 37 checks, 5 controls; previews
              approved by the author; the prototype's Back follows 10A. Open (review): row labels
              and the hints' place not checked in pixels; the text's left edge checked only
              through the code line; not drawn: Menu / Move hints, the fill's 240 ms ease
        - [x] Step 3 (2026-11-29, review PASS): the wiring. `shows` = DLG_SHOWS_ALL;
              the pad to the buttons while the menu is closed (shell/launcher/msg_pad.h on
              osk_pad.h: Up / Down, Cross on its press, Circle the cancel button); Home not taken
              over a message (press: the menu over it, hold: Home, the dialog kept); the HUD
              thread draws msg_draw under the menu, the HUD hidden under it (hud_live_msg_set),
              redrawn on open, a pad action, a bar change. msg_pad_test 20 checks, 3 controls;
              hud_test 11 new checks, control HUD_LIVE_CTL_MSG_OVER_MENU. Open (review): the
              title_loop / dialog_turn wiring has no CPU test (Home not suppressed, the keyboard
              fed nothing, the overlaid bit, the bar redraw, Home and back); a bar of another
              request redraws once for nothing; nothing seen on the board (kms with the author)
        - [x] Step 4: kind 5, SaveDataDialog (7A: the launcher reads the saves' .param)
          - [x] 4a (2026-11-29, review PASS): the page (save_count, save_names[256][32],
                ans_dir; 26776 bytes, earlier offsets unchanged) and dialog_host.h's kind 5 rules
                (modes 1 and 5; over 256 names or a name with no NUL refused; rows the non-empty
                names; Choose OK + ans_dir + button 1, Back canceled, the empty list one OK row;
                mode 5 the bar's rate, the title closes it); struct sd_param in
                system/libs/savedata_param.h. dialog_test 169 checks, 5 new controls. Open
                (review): ariel_dialog_request_save with names NULL and count > 0 leaves old
                names; no test of a request replacing an open kind 5, of the title ending under
                it, or of ariel_dialog_answered_save's NUL on the runtime side; Back on the empty
                list answers OK (DESIGN.md's one OK row, Ariel's, not in the proposal's table)
          - [x] 4b (2026-11-29, review PASS): shell/launcher/save_draw.h (heading, rows
                with dates scrolled in 560 px, the preview panel, the empty list's OK, mode 5's
                bar; Cancel / Choose) and save_list.h (each save's .param, 7A); the list's box
                10 px padded so the ring shows whole (the author; home.html matched); Back on the
                empty list answers canceled (the prototype). save_draw_test 28 checks, 6
                controls; previews approved by the author. Open (review): the panel's text places
                checked only against the code and the previews; no test of ".", "..", '/' names,
                the "..." cut, tabs as spaces, the dateless row; the library's id against the
                runtime's ariel_title_id() unchecked (4c)
          - [x] 4c (2026-11-29, the 2026-11-29 22:53 commit + fixes of 2026-11-29 23:10, review FAIL then PASS): kind 5 shown; the
                loop reads the saves' .param at the open (the root by root_rule.h, the title id by
                the runtime's own rule, now system/libs/title_id_rule.h shared with kernel_file.c)
                and hands them to the HUD thread once per request; the pad as over a message, Home
                works over it; drawn under the menu, HUD hidden, the scroll kept per request (also
                back from Home); about 1 MiB of static buffers held under a title (stated).
                hud_test 16 save steps, 5 controls; param_test 13 checks, 1 control. Open
                (review): the launcher.c wiring only read, not tested; nothing on the board
        - [x] Step 5: message type 9 (amendment 3, sdk/PROPOSAL-ime-dialog-channel-amendment3.md,
              11A, 12A, approved 2026-11-30): btn_label[2][128] on the page (27032 bytes, earlier
              offsets unchanged; ariel_dialog_request_msg_labels, every other request clears
              them), dialog_host.h's type 9 (two buttons, the first focused, Back the second, an
              empty label or one with no NUL refused), msg_draw.h's labels cut with "..." in the
              rows and hints. dialog_test case 20 (21 new checks, 4 controls), msg_draw_test
              check 13 (5 checks, 2 controls), previews msg-type9 and msg-type9-long. Review gaps: no control removes the no-NUL refusal alone (LABEL_ANY lifts both, the plain check still catches it); the UTF-8 label check compares with cv_text on the same bytes (its Latin-1 control proves the comparison, not the decoding). Then the
              title E track's library, then a type 9 dialog of title A, E or F on the board
        - [x] Step 6 (2026-12-09, review FAIL then PASS): kind 5,
              amendments 4 and 5, UI side (sdk/PROPOSAL-ime-dialog-channel-amendment4.md 13A-18,
              -amendment5.md 19A-26): the page's kind 5 fields (27096 bytes), modes 1, 3, 5 in
              dialog_host.h, the words, new item row, item styles and mode 3 in save_draw.h, the
              folder's size in save_list.h. dialog_test case 21 (297 checks, 11 new controls),
              save_draw_test 15-20 (5 controls); both make checks pass. The 1st review's FAIL:
              DLG_CTL_SAVE_ANY_MODE had lost its meaning and test_savedata_dialog failed 27
              checks (fixed, 561 checks 0 bad). Title F's step (2026-12-09) dropped
              DLG_CTL_SAVE_ANY_MODE from test_savedata_dialog; the disp_type 0 interim removed
              after it (every mode refuses 0, ariel_dialog_request_save gone; dialog_test 299
              checks). Open (review): no control swaps the value line of styles 0 and 1 (the "as drawn
              alone" checks only); focus_pos 6 naming a hidden save not tested (falls back to the
              first row by reading); today's lists of titles A and C now hide names with no whole
              .param (23A), not rerun on the board. Next: the board (title F's save, load and
              delete)
    - [ ] The on-screen keyboard in C, a first-release blocker (the author, 2026-11-24): the
          rules, then the drawing over the title, then libSceImeDialog (main's library), then
          the users' name entry once users exist in C
      - [x] K1 (2026-11-24, review PASS): the rules in `shell/launcher/osk.h`
            (DESIGN.md "On-screen keyboard" and the prototype's home.html, no drawing, no I/O):
            a caller-given maximum 1..2048, time an input for the 400 ms hold, abstract actions;
            the opening text loses its line breaks before the cut (imeOpen). osk_test 71 checks
            in `make -C shell check` (kbtest's rule steps), 5 controls each seen failing. Open
            (review): no control for the hold edge, the first capital or the release typing; the
            column rule tested only through Done
      - [x] K2 (2026-11-24): the drawing `launcher/osk_draw.h` on the canvas (a title's field and
            the name entry), osk_draw_test 49 checks, 5 controls, previews approved by the author.
            Open: the avatar is a stand-in disc until users exist (K4); no strip shadow
      - [ ] K3: libSceImeDialog over the title: the library's logic is the title track's, the
            drawing and input the UI's (CLAUDE.md rule 10). The channel: sdk/PROPOSAL-ime-dialog-
            channel.md, approved 2026-11-24 (1A a dialog page, 2A UTF-16 kept, 3A the overlaid bit);
            its step 1 (UI) in three parts: (a) done 2026-11-24: osk.h / osk_draw.h hold UTF-16
            units (a pair one character, the caret never inside one; beyond Latin-1 drawn '?'),
            osk_test 87 checks, osk_draw_test 51, 3 new controls; review FAIL then PASS. Open
            (review): no test of the window / cut with a long text beyond Latin-1; the cut at open
            splits a pair as H's slice does (the PS5's rule unknown); "%u characters at most" while
            the maximum counts units. (b) done 2026-11-24: system/libs/dialog_page.h (the page, 8236
            bytes, req_seq a sequence count after Linux's seqcount) + shell/launcher/dialog_host.h
            (the launcher's rules) + shell/dialog_test (61 checks, 6 controls each seen failing).
            Open (review): no two-process stress test (the ordering rests on reasoning and the
            single-thread hooks); ariel_dialog_answered does not re-check ans_seq after its copy
            (left to the library: never ask again before reading the answer). (c1) done 2026-11-24:
            a page per title in ARIEL_DIALOG_FD, title_loop polls it each turn, the pad
            to the keyboard by DESIGN.md "Buttons by position" (shell/launcher/osk_pad.h, edges
            only, Ariel's), Home does nothing over it, the overlaid bit the union of the menu and
            the dialog (home_menu.h), the answer on Done / Close, dlg_host_title_ended on every
            end path; osk_pad_test 45 checks, 6 controls; title_test's ARIEL_DIALOG_FD block;
            review PASS. Open (review): the title_loop wiring itself has no test (Home ignored,
            presses dropped at a request, held buttons at resume); with no HUD ring the title is
            never told it is overlaid (as the menu); no end-to-end run with a real runtime.
            (c2) done 2026-11-24: osk_draw on the HUD thread (hud_live_osk_set, its own
            generation count, redrawn at osk_draw's time for the caret's blink); the menu above
            the keyboard; the HUD hidden while the keyboard is up (the author); the page made only
            with a drawing layer (the HUD thread now starts before the lease); a held direction
            repeats, 400 ms then 120 ms (the author; per direction, a late turn delays the cadence:
            Ariel's); hud_test 103 checks, osk_pad_test 53, 10 controls; previews approved; review
            PASS. Open (review): the no-layer branch and the repeat on turns with no new record are
            checked by reading title_loop only; nothing seen on the board yet (the look over a real
            title, the blink's CPU cost).
            The IME panel's launcher side (amendment 1, 5A) done 2026-11-25: the
            kind 2 layout of dialog_page.h adopted as the title E track drafted it (2026-11-25);
            kind 2 opens the same keyboard; the live block rewritten after every change of text or
            caret (none at open, as ime.c expects); a whole set for the current request applied
            (breaks dropped, cut to max, caret clamped and out of a pair: Ariel's) and written back
            to the live block; Done OK / Close CANCELED / abort; dialog_test 85 checks, 11 new
            controls; review PASS. Open (review): no test runs ime.c and the launcher together;
            a multiline panel would lose its breaks: the library stops on IME_OPTION_MULTILINE
            before the page (title E track, 2026-11-25, review PASS); tell that track to lift it when
            D5b gives the keyboard a multiline mode; a set with breaks keeps the
            caret's index unshifted, and the cut to max can split a pair (both unreachable while
            the library sends single-line sets within max).
      - [ ] K5: the PS5's grid and the compact panel over a title (the author, 2026-12-22, from a
            picture of the PS5's and PS4's keyboards; `DESIGN/overlays.md` "On-screen keyboard")
        - [x] The prototype (`home.html`), previews approved by the author (2026-12-22)
        - [x] The rules, the pad and the drawing in C (`osk.h`, `osk_pad.h`, `osk_draw.h`; K4's name
              entry gets the same grid). The keys and the hints show the
              PlayStation's labels on every pad (`docs/DECISIONS.md`, 2026-12-22); not seen on the board
        - [ ] The board: read from the sofa, a title that opens the keyboard (the author)
        - [ ] Hint shapes no test judges yet, in `home.h`: the Library's "Play", the title page's
              Options menu ("Choose"), its questions and "Cancel copy", Settings' Done, licence
              text, WGP map and delete rows, the top bar's "Select", its power menu and that menu's
              question. For some of these the words or the place are not judged either. The helper
              is `ui_layout_test`'s `hints_ok`
        - [x] Step 1 of moving the panel with the right stick (`sdk/PROPOSAL-osk-move.md`, approved
              2026-12-22: 1A to 5A): the rules, the drawing and the hand-over in C
              (`launcher/osk_move.h`, `osk_move_test`) and in the prototype; CPU tests only
        - [x] A move copies the drawn panel and writes only the rectangle around both places
              (`hud_live.h` `hud_live_osk_slide`), instead of drawing it all; the still zone at least 34
              of 127 (XInput's), for the pads that report 0 as the board's does. CPU tests only
        - [ ] Its step 2, the board: the cost of a move while a title runs, and of the whole drawing a
              caret's blink still asks for during one (on the dev PC over a 60 Hz frame: an
              indication). Then the author tries it with a title, R3 too, and judges the speed
        - [ ] Tests the review (PASS, 2026-12-22) found missing: `hud_test` with the Home menu opening
              over a moved keyboard; `launcher.c`'s wiring (the owner, back from Home) by any test;
              the control HUD_LIVE_CTL_OSK_FIXED compares no picture
        - [ ] Its step 3 (5A): the title's own `posx` / `posy`, an amendment to the dialog channel
      - [ ] K4: the users' name entry in the launcher (needs users in C)
      - [ ] Open: a message longer than the box (1024 bytes reach about 19 lines at Body 32;
            the box shows 14, then cuts); how a PS5 scrolls it is not known
    - [x] The top bar's focus (the author, 2026-12-02; the 2026-12-02 11:58 commit + review fix of 2026-12-02 12:11, review FAIL
          then PASS): left / right move the focus over the tabs without switching; Cross or down
          on a tab switches and enters; L1 / R1 at once; up from a tab reaches the power button
          (a fresh press: a held repeat stops on the tab); the current tab underlined under
          another's focus; the bar's own hint (Open / Select). DESIGN.md "Navigation". Not seen
          on the board; launcher.c's repeat flag has no unit test of its own.
    - [x] Home's titles ordered by "recently played" (the author, 2026-12-02: the UI track does
          it all; the 2026-12-10 10:47 commit + review fix of 2026-12-10 10:53, review FAIL then PASS): one system record,
          `<root>/system_data/priv/mms/ariel-played` (the author, 2026-12-10: the PS5's app.db
          folder, rank 4; Ariel's text form, `launcher/played.h`), written at each end of a title
          that ran, read at start; its line order (the order of ends) makes the row, never played
          last in the library's order; the Library keeps its order. Previews seen by the author
          (2026-12-10). Open: the run-end path (`title_finish`, save, `home_reorder`) not run, needs
          the board; a title whose exec fails is recorded (what the PS5 does: a gap); two folders
          with one titleId share a key (untested).
      - [ ] SQLite for the record, later (the author, 2026-12-10: keep the text file now). The
            gain is the PS5's form: tools that read or write app.db, one transactional list of
            installed apps (register.h, ariel_copy, the launcher). Trigger: step 1 finds a schema
            with a source. 1. research the app.db schema (tables, columns, time form) from
            permissive sources with evidence levels, `research/appdb-spec.md`, nothing from GPL
            projects (AnyPS5); 2. `sdk/PROPOSAL-appdb.md`: the whole schema, the tables used, or
            keep text, and whether register.h writes app.db rows; 3. the image (main's `os/`):
            `BR2_PACKAGE_SQLITE`, `Config.in` select, `libsqlite3-dev` in the dev container,
            THIRD-PARTY.md (public domain); 4. `played.h` on SQLite, a one-time import of
            ariel-played, tests with controls; 5. the board: the record across a reboot and an
            `ariel update`.
            Step 1 done 2026-12-10 (`research/appdb-spec.md`, review PASS): verdict
            partial. Nine rank-4 permissive sources show the shape (app.db `tbl_contentinfo`,
            `tbl_conceptmetadata`, per-user `tbl_iconinfo_<n>` with the last-played time under
            one of three firmware-dependent names; appinfo.db `tbl_appinfo`), enough to read the
            file, not to write rows as the PS5 does (gaps G1-G8: installer row, SQL types, status
            codes, order rule, date form, add-ons). Steps 2-5 wait: the author decides whether a
            proposal leads with the shape and leaves the gaps "to decide", or waits for one dump
            of app.db + appinfo.db (`.schema` + one title's rows) from a PS5 of known firmware.
            Licence note for the author: ps5-pkg-manager, cited for paths in
            `research/storage-layout-spec.md:17,51`, is GPL-3.0.
            2026-12-10, the author: "implement the complete plan, closest to the PS5". Done the
            same day on main: research round 2 + `sdk/PROPOSAL-appdb.md` (2026-12-10, 1A-7A), the
            image's SQLite (2026-12-10), `launcher/appdb.h` (2026-12-10, review PASS), the
            launcher on it (2026-12-10, review PASS); `played.h` is only the old record's parser.
            2026-12-11, the author: no dump of the console (account data); go on with public
            sources and support the official format. Research round 3
            (`research/appdb-schema.md`: listings from real consoles; GPL and unlicensed
            repositories read for facts only) and the proposal's Amendment 1 (A1 to A8): the
            user's table is `tbl_iconinfo_0268435456` (ten decimal digits), created tables have
            the console's 60 and 88 columns with types and key, a start raises `lastAccessIndex`
            (the Home row's order), an end writes both last-play dates and the foreground
            seconds, new rows carry the values seen on consoles (`appdb_test` 280 checks, 28
            controls).
      - [ ] app.db on the board (the proposal's step 3, next batch): a new image built from main
            (the one of the 2026-12-11 commit holds the first form: not for the board), a title started
            (`[appdb] ... started: ...`, first on Home) and ended (`[appdb] ... ended:
            lastPlayedDateOnConsole, lastPlayedDate = ...`, the seconds without the time behind
            Home), the record across a reboot and an `ariel update`, the old ariel-played
            imported once.
      - [ ] app.db, what the sources do not show (Amendment 1, "Not changed"): a PS5 game's own
            row values and `appinfo.db` keys (G1); the installer writing the rows and an
            uninstall deleting them (`register.h`, `ariel_copy`: a proposal of its own); the
            Library read from app.db; which console user maps to Ariel's when a PS5's own file
            is put in the tree. From the review of the 2026-12-11 commit (PASS): a console also mirrors the
            index in `tbl_contentinfo.lastAccessIndex` and `AppInfoJson`'s `#_access_index` /
            `#_access_index_<hex user>` / `#_last_access_time` (S13 shows them equal); a start
            does not update them yet (a proposal amendment: the flat `#_` form against round 1's
            `{"TITLE":...}` is not reconciled, and the rebuild adds `TITLE` to a console's own
            object, untested); foreground seconds are rounded per run (the console's rule is not
            sourced).
