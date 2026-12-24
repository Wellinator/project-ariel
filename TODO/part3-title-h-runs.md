# TODO: Part III: title H, play findings and later batches

Part of the TODO index: [`TODO.md`](../TODO.md). Part III, title H third part: play-session findings (titles A, B, H on screen), the real network, VideoOut, later libc / libkernel batches.

    - [x] Title A "did not start" from the launcher (`20261110-131859-phase7-kms`): its first
          `sceAgcDriverSubmitDcb` never returned. Registering the display buffers moves each to
          VRAM, and that move (like `sceKernelMunmap`) waited for the GPU queue with the run's
          end wait, `ariel_agc_submit_settle`, which closes the queue for good (since
          the 2026-11-09 commit): every later submission waited forever, the render thread with it (the
          engine's "suspendPoint" lines). Headless the same stop came later, at A's first
          munmap (`20261110-123906-system`: flips 138 272 300 202 0 1 per 5 s, 912 buffers).
          Fixed: `ariel_agc_submit_idle`, the same wait with the queue left open; test_agc_submit
          29 (settle as the control), test_direct 50 (munmap calls the idle wait). Board
          `20261110-133803-system`: run-a 2088 buffers, 300 flips per 5 s from 25 s to the end. The
          report's empty table: the run was interrupted during the test (no `[end]`, no
          sensors.post); the runner now writes the interrupted test's row (FAIL, 130). On
          screen again: the author's `launcher-games`
    - [ ] LoadExec of another executable (titles A and C, on a relaunch request): ariel-run
          replaces itself with a run of the new `/app0` executable and its arguments; what
          the console passes for a null list and its limits are not known
    - [ ] Title H's path depends on its `/data`: with the files of an earlier run it starts its
          store worker first and stops at libSceNet `sceNetSocket` (`20261109-212832-system`);
          fresh, it draws first (above). A run-h that starts from an empty `/data` each time
          (an `ariel-run` option, or the bench clearing the title's data) would make it
          repeatable (the earlier data is kept on the board beside the title's `data` folder)
    - [ ] Title H on the screen (launcher `20261110-134849-phase7-kms`): it registers its buffers
          as B8G8R8A8 (`0x8000000000000000`, AnyPS5 `DisplayBuffer.cpp:29`) and `videoout.c`
          stops at anything but R8G8B8A8. C at `scePlayGoInitialize` as expected in the same
          round. Done offline 2026-11-10: B8G8R8A8 -> DRM XRGB8888 (`ariel_videoout_drm_format()`,
          `test_videoout` with a control); still to see on the screen (an author run: H through
          the launcher, the log's `display buffer N = framebuffer M (XR24, ...)` and the picture).
          Headless H stops earlier, at `sceNetSocket`.
          Ran (the author, 2026-11-11, `20261111-201846-phase7-kms`, H's `/data` emptied first,
          the old one kept in `~/ariel-lab/kept/`): the buffers registered as XR24 (`display
          buffer 0 = framebuffer 112 (XR24, ..., modifier 0x200000000801b02)`, buffer 1 = 113),
          one command buffer done (a draw, no flip), then at 0.79 s the trap libSceHttp
          `sceHttpInit` (`eboot.bin+0xbafcf`), before H's first flip: nothing on the screen, the
          colours not judged. The second launch (its `/data` made again by the first) went to
          its store worker and `sceNetSocket` (0.27 s), as before.
          Done offline (2026-11-12): libSceHttp's 15 handle and setting functions (`http.c`,
          `research/libSceHttp-spec.md`, test_http 89 checks, 2 controls): init,
          term, template, connection, request, the deletes, the four timeouts, auto redirect,
          `sceHttpsEnableOption`, `sceHttpAddRequestHeader`; what no source answers stops the
          run. Not run on the board. Next for H: headless `run-h` to see how far it gets (the
          send stays a trap), then the screen again from an empty `/data`
    - The author's play of title B from the launcher (`20261110-192957-phase7-kms`, 212 s):
      in game, the performance good (the author). Three findings:
      - [x] No sound: B opens its pad speaker port (type 4) before its main port (type 0),
            and the pad speaker took the process's one SDK port; the main port was paced
            on the clock, not heard. The pad speaker (and vibration) no longer take it
            (`research/libSceAudioOut-spec.md`). test_audio_out 62 (B's order; the old code
            fails it). Heard (the author, `run-b-scene`, `20261110-203857-system-kms`): the
            background music and some sound effects, but many effects are silent
      - [x] Many of B's sound effects silent. FIXED by the reverb voice (2026-11-12): the author
            heard the effects 2026-11-13 (`run-b-audio`, `20261113-135905-system-kms`, 76 s in a
            level, pad on; 32 `[ngs2] reverb trace` lines: sampler voices 1, 2, 4 patched to
            reverb voice 0, I3DL2 set 26 times). History below. Suspect then (not shown): B plays
            them through its pad speaker port (port 1, type 4), which Ariel paces on the clock
            and never plays ("not heard (pad speaker, no pad output)"); the console sends that
            port to the DualSense speaker. Where a pad speaker port goes with no pad speaker is
            a decision for the author (a deviation either way), after the call trace shows
            which voices go to which port.
            Meter made (2026-11-11): `ARIEL_AUDIO_TRACE=<s>` (`system/libs/audio_trace.h`,
            a diagnosis): per window, every AudioOut port's and every Ngs2 render buffer's
            blocks, blocks not silent and peak. Headless, no pad (`run-b-audio-dry`,
            `20261111-090837-system`, 90 s to the menu): B opens the main port only (no pad, no
            pad speaker port); Ngs2 renders one stereo buffer per grain and the main port
            carries it unchanged (the same blocks, not-silent counts and peaks in all nine
            windows); 17 sampler voices start. So the Ngs2 mix is B's main-port sound; what B
            writes to the pad speaker port when a pad is there is not seen yet: the screen
            plan `run-b-audio` (pad connected) answers it. Second suspect (not shown): the
            effects routed through B's reverb rack, whose voice passes nothing yet
            ("[ngs2] declared: param 0x20010000 (reverb: the voice passes nothing yet)").
            With a pad (`run-b-audio`, `20261111-134016-system-kms`, 152 s in a level; effects
            still silent, the author): B opened its pad speaker port and wrote no block with
            data to it; the main port carried the Ngs2 mix unchanged. The pad speaker suspect is
            REFUTED (and the author's decision on its route is not needed for this). Next: the
            reverb rack suspect (which of B's voices route through it, and what the reverb's
            voice must pass, with a source). Still silent at the 2026-11-11 commit (the author,
            `20261111-200118-phase7-kms`, B from the launcher, 281 s): B's only open problem.
            Again 2026-11-12 (`run-b-audio`, `20261112-132212-system-kms`, 143 s, pad on; still
            missing effects, the author): the same picture. Pad speaker (port 1) and vibration
            (port 2) open, no block with data; the main port carries the Ngs2 mix, not silent in
            every 10 s window after the first (peaks 0.04-0.28); 1-8 sampler voices at a time,
            all PCM (type 0x12) at 44100 Hz; racks: custom sampler (256 voices), mastering, reverb
            "Reverb0" (16 voices). Next is still the reverb routing above (offline: log once which
            voice is patched to which rack and at what level). 2026-11-12: the log is in
            (`[ngs2] reverb trace:`, the patches, port volumes and I3DL2 values into a reverb
            voice). The reverb voice now reverberates (`sdk/PROPOSAL-ngs2-reverb.md` A,
            approved 2026-11-12: Ariel's own I3DL2 reverberator, AnyPS5's being GPL;
            test_ngs2 140). Headless on the board (`run-b-audio-dry`, `20261112-140345-system`,
            90 s, PASS): headless B never reaches its reverb. It creates "Reverb0" but sends it
            no setup, no I3DL2, no patch (no trace line; 4 VoiceControl calls in all, as in
            `20261112-123832-system`), and the main port's 10 s windows are the same as before
            (peaks 0.0034, 0.109-0.168). The reverb's setup and I3DL2 only come in a level
            (`20261112-132212-system-kms`, the author with the pad). So the only test left is the
            screen one: the author enters a level (`run-b-audio`) and listens; the trace lines in
            its full log give B's graph and values
      - [ ] No frame-rate counter (the way chosen 2026-11-17: the launcher's HUD,
            `sdk/PROPOSAL-frame-telemetry.md`; the stall below is in its board probe): under the
            launcher a title runs without `--fps`, because the lease holds the CRTC's primary and cursor planes only (decision 2026-11-09,
            point 6, "for now"). The author (2026-11-10): the counter in every title. Needs
            the launcher to lease an overlay plane of the CRTC too (universal planes) and
            the `game =` line to pass `--fps`. Before that, a stop to understand: with
            `--fps` on the screen directly (`run-b-scene`, `20261110-203213-system-kms`), B
            stopped at buffer #51, about 1 s after its first flip, "a rendering wait on a buffer
            that does not leave the screen": port 1 buffer 2 still current after 2 s, no DRM
            error in the log or dmesg. Not diagnosed. Suspect (not shown): the first flip that
            carries the counter turns the overlay plane on in a nonblocking commit beside B's
            3840x2160 buffers scaled on the primary (A, 1920x1080 unscaled, runs with `--fps`),
            and its flip event comes late or never; the flip worker waits up to ~3 s
            (`wait_queued` 1 s, then 20 x 100 ms), longer than the submission's 2 s, so the
            submission's stop speaks first
      - [x] Flickering squares on the walls, at the edges of the platforms' surfaces. Not
            diagnosed: a frame dump of the scene and the draws' state (DCC / HTILE / the
            depth test, texture tiling) first. The run for it: `tests/plans/system-kms.tests`
            `run-b-scene` (a frame and two submissions in a row every 15 s from 60 s to 240 s;
            headless check `run-b-scene-dry`, `20261110-200550-system`, PASS). Ran
            (`20261110-203857-system-kms`, 214 s, no stop): the author saw that the squares
            come where the map's fog passes over the floor and other objects, and that the
            11 dumped frames (60-210 s) do not show them; 22 submissions dumped beside them.
            Not known yet: are the squares in the rendered buffer at all (a render defect: read
            the fog's draws against RADV, suspects HTILE / the depth read of a soft particle,
            blending, DCC) or only on the screen (the scanout and the rendering in a race: the
            buffer shown while the GPU still writes it)? One frame every 15 s cannot answer.
            Made for it: `ARIEL_FRAME_DUMP_BURST` (N flipped buffers in a row,
            `system/libs/videoout.c`; `test_videoout` 217, control: burst 1 writes one of three
            flips) and `tools/texc/frame_blocks` (regions that go A -> B -> A between flips;
            `frame_blocks_check.py`, 6 checks, controls: a moving gradient alone and squares that
            turn on and stay find nothing). Headless `run-b-burst-dry`
            (`20261110-210621-system`, PASS): 8 frames 15-22 ms apart (consecutive flips at
            ~60 Hz, 33 MB each), no region (the loading screen at 10 s). The author's
            `run-b-burst` (`20261110-211700-system-kms`, 216 s, PASS; ended before 240 s, so
            two bursts): the author saw the glitches in this run, and the bursts hold them. At
            120 s, 691 flicker blocks of 8x8 in 296 regions (the largest 88x96 px, d up to 62);
            at 180 s, 114 in 33; none at 64x64 (the regions are 8 to 96 px). So the squares are
            IN THE RENDERED BUFFER, not a race of the scanout. Caveat: on the screen the burst
            frames came about 167 ms apart (the writes held the flip worker; headless 16 ms),
            still consecutive flips. The author checked two regions: the one at x 3112 y 1000
            (frame 4 of 120 s) is a glitch, the one at x 2376 y 528 (frame 2) is not; the
            glitches are not only in the fog and always have that square shape. Measured on the
            confirmed one (pixel level, a scratch script): solid squares of ONE colour, RGB
            (9, 33, 50) +-3, 48 px wide, in a staircase (rows ~998-1045 at x 3156-3203, rows
            ~1046-1093 at x 3108-3155, more above and below), absent at that place in frames 3
            and 5. The rejected region is a diagonal streak of varied colours
            (motion). So frame_blocks' A -> B -> A also counts motion; a glitch is a transient
            solid square. The suspect "32x32 tiles of a 2560x1440 target, a fast clear / DCC /
            CMASK key read as data" is REFUTED by the submissions at 120 s and 180 s
            (`dcb-6686`, `6687`, `10210`, register state replayed with the Mesa gfx10.json):
            every colour target is uncompressed (CB_COLORn_INFO COMPRESSION, FAST_CLEAR and
            DCC_ENABLE 0, no CMASK / DCC base) and none is 2560x1440: the targets are 3840x2160
            (the display buffer), 642x362 (eight of them, one 16-bit-per-channel), 636x420 and
            718x288. The title clears with libSceAgc's own fill shader (a 36-byte
            `buffer_store_format_xyzw` of a constant; copy: a 32-byte load + store), each
            dispatch followed by the title's CS_PARTIAL_FLUSH + ACQUIRE_MEM; no fill value is
            (9, 33, 50) (0, 1.0 half, 0xff008080, all ones, 0xfffffff0). What fits instead
            (not shown): 642x362 is 1/6 of 3840x2160 plus 2 texels, and 8x8 of its texels
            scaled by 6 are 48 px; the squares' edges sit on one 48 px grid (x 3108, 3156 =
            6 x (8k - 2)). 8x8 is both a 32 bpp 256-byte micro block and an HTILE tile. Its
            depth (Z_32_FLOAT, HTILE on: DB_Z_INFO.TILE_SURFACE_ENABLE 1, TILE_STENCIL_DISABLE
            1, the HTILE filled with 0xfffffff0 = cleared to 1.0, DB_DEPTH_CLEAR 1.0) runs with
            DB_HTILE_SURFACE never written by the title, so the clear-state value 0
            (PIPE_ALIGNED 0; Linux clearstate_gfx10.h; neither AnyPS5's initial context nor
            Ariel's preamble sets it; RADV writes PIPE_ALIGNED 1 on GFX10, `sdk/src/draw.c`
            `db_htile_surface`). Not known: what the PS5 holds there, and whether the fog draws
            (Z test LEQUAL, no Z write) lose whole 8x8 tiles. Only one of the readers' T# was in
            the dumped memory (a 642x362 target, COMPRESSION_EN 0). The glitch is now counted:
            `frame_blocks` also prints the solid squares there for one flip only (8x8 blocks of
            one colour, every channel within 6, `d >= T` to the flip before and after, joined by
            colour; a square = both sides >= 32 px; checks: a 40 px square in place and colour,
            a 48 px one off the 8 px grid seen by its whole blocks; controls: the moving gradient,
            a solid square that comes and stays, a textured square for one flip). On the author's
            bursts: at 120 s, 8 squares (per middle frame 0 1 1 3 1 2), all dark blue (R 6-12,
            G 21-43, B 39-60), the confirmed staircase among them (frame 4, x 3160 y 1000 and
            x 3112 y 1048, colour 9 33 50); at 180 s, 0 (its 33 A -> B -> A regions were
            motion). Squares under 32 px are not counted (544 small regions at 120 s, not
            judged). Made for the A/B run (2026-11-11): `ARIEL_DIAG_HTILE` (a diagnosis, not
            the console's way; `system/libs/agc_submit.c`): `off` clears
            DB_Z_INFO.TILE_SURFACE_ENABLE in the title's register arrays (every depth target, not
            only the 642x362 one; the title's HTILE clears then no longer clear depth, so other
            damage is expected), `pipe-aligned` makes the preamble write RADV's GFX10
            DB_HTILE_SURFACE 0x40002 and counts the title undoing it (its own write or a
            CLEAR_STATE; B's dumped buffers have none). `test_agc_submit` 71 (+12; controls: no
            key and the other variant leave DB_Z_INFO, no write counts nothing). Headless
            `20261111-083834-system` (`run-b-htile-off-dry`, `run-b-htile-pipe-dry`, 20 s each,
            PASS): `off` cleared 2 values in buffer #1, `pipe-aligned` undone 0 times, B lit and
            at 300 flips per 5 s in both. Not yet in a level. Next: the author's
            `tests/plans/system-kms.tests` `run-b-burst-htile-pipe` and `run-b-burst-htile-off`
            (screen); criterion: `frame_blocks`' "squares >= 32 px" against run-b-burst's 8 at
            120 s, over several bursts (the scene differs between runs).
            Ran (2026-11-11, `docs/BOARD-FACTS.md`): `off` (`20261111-134016-system-kms`) lost
            most of the scene, as expected, and ended at about 80 s, before the first burst: not
            judged. `pipe-aligned` (`20261111-134930-system-kms`, 189 s): no square seen by the
            author, the picture right; `frame_blocks` counted 27 at 120 s with the camera
            moving, and the three largest were scenery (the author), so its solid-square count
            needs a still camera (or a motion filter, open). The control is in the same session
            and build (2026-11-11): in `run-b-audio` (no key, 13:40) the author saw the squares
            as always; with `pipe-aligned` (13:49) none, also at the places where they always
            showed. The squares are not intermittent (the author): they always show, more in
            some places. So the cause is DB_HTILE_SURFACE left at the clear state's 0
            (PIPE_ALIGNED 0) on B's HTILE depth: seen by eye, one run each, the bursts not
            usable as numbers. Approved (2026-11-11, `sdk/PROPOSAL-htile-surface.md`, 1A 2B 3A)
            and implemented (2026-11-11): after the system preamble, the context registers of
            the internal default groups of the title's `sceAgcInit` version
            (`ariel_agc_internal_ctx`, `system/libs/agc_submit.c`; DB_HTILE_SURFACE 0x00040000;
            version 10, B's, 9 registers, 11 and 13 8; none for 8, title H's: no table in
            Ariel). `pipe-aligned` retired. Headless `20261111-155600-system` PASS. **Left: one
            screen run of B without a key by the author** (`run-b-burst`): expected no square,
            also where they always show; if they show, option 1B (0x00040002) next.
            Ran (2026-11-11, the author, from the launcher, `20261111-200118-phase7-kms`
            `launcher-games`, build of the same day, no key): B played 281 s, ended by Home; the
            author saw no visual problem. Fixed by 0x00040000, judged by eye in one run (no
            burst, no `frame_blocks` count)
      - [x] The same step moved two more registers to the internal groups' values,
            PA_SC_NGG_MODE_CNTL and SPI_INTERP_CONTROL_0 (both changed 2026-12-22, to RADV's
            words; the board waits: `research/clean-room/agc-defaults.md` section 10); headless
            `20261111-155600-system` judged no change: A 2091 buffers, flips 112 296 297 103 94
            298 298 297 295 (as `20261111-100742-system`), B lit (4068-4070) at 300 flips per 5 s
      - [x] The SH banks of the internal groups differ from the preamble (compared
            2026-11-11, reported only; writing them needs an amendment to
            `sdk/PROPOSAL-htile-surface.md`): SPI_SHADER_PGM_RSRC4_PS, COMPUTE_DESTINATION_EN_SE2
            / SE3 and COMPUTE_DISPATCH_TUNNEL; the checksums, SPI_SHADER_PGM_RSRC4_{GS,HS} and
            GE_PC_ALLOC are not written by the preamble. The values: rewritten 2026-12-22,
            `research/clean-room/agc-defaults.tsv` (of the first three only SE2 / SE3 still
            differs from the preamble). Amendment 1 to
            `sdk/PROPOSAL-htile-surface.md` proposed 2026-11-12 (write every SH / uconfig
            register of the version's internal groups; compute queue its `COMPUTE_*` ones;
            approved 2026-11-12, A1 A, A2 A, A3 A). Implemented 2026-11-12:
            `ariel_agc_internal_regs` (`system/libs/agc_submit.c`) writes the SH and uconfig
            banks after the context bank; the compute queue's preamble its `COMPUTE_*` ones
            (SH 0x200-0x27f, the 65 `COMPUTE_*` of `gfx10.json` and nothing else);
            `test_agc_submit` 153 checks (controls: one expected value changed = 1 mismatch;
            the graphics and the compute preamble alone seen to differ). Not run on the board:
            expected logs "the internal defaults of version 8: 4 context, 15 SH, 0 uconfig registers
            after the preamble"
            (H), "... version 13: 8 context, 12 SH, 1 uconfig ..." (A), "queue 0x..: the
            internal defaults of version N: K COMPUTE_* SH registers after the compute
            preamble" (C, run-c with the author); A's buffers and flips, B lit, H where it
            stopped. If one regresses: option A1 B for SE2/SE3 first
      - [x] The internal defaults of `sceAgcInit` version 8 (title H), 2026-11-12:
            22 groups (the data rewritten 2026-12-22, `system/libs/agc_regdefs.c`); H's
            preamble now writes 4 context registers, DB_HTILE_SURFACE 0x00040000 among them; `test_agc_submit` 135 checks.
            Not run on the board (expected log: "the internal defaults of version 8: 4 context
            registers after the preamble"). No public table for 8: H does not ask for it
      - The run ended in Ariel's stop "a rendering wait on a buffer that does not leave the
        screen" right after the lease was revoked (Home): the end of the session, to make
        quiet (the title's last buffers after the display is gone)
      - [x] Switching the monitor's input stops the run: the same stop ("a rendering wait on a
            buffer that does not leave the screen", the flip still pending after 2 s) and a
            black screen (the author; `20261111-134016-system-kms`, twice). The console keeps a
            title running with no display. Researched 2026-11-12 (offline queue F6):
            `sdk/PROPOSAL-display-hotplug.md`, **A approved 2026-11-12, implemented 2026-11-12**
            (`ariel_display_connected` / `_hotplug_fd` / `_hotplug_read`, the flip worker's
            "away" state; `system/test_videoout` on a fake display, 33 checks and a control).
            Left: the board case `tests/plans/system-kms.tests` `run-b-away` (the author's window),
            and question 3, the debug board case, still open. amdgpu's DM leaves the
            CRTC alone when the sink goes (uevent only, "let userspace tell us what to do"), and
            on its return verifies a DP link destructively (streams DPMS off) and commits a full
            modeset by itself; the page flip's event did not come for ~2 s. Recommended A: no
            event in 1 s or the connector gone -> the screen "away", the title's flips on the
            vblank clock; connected again -> a modeset of the latest buffer. Not known: whether
            the monitor drops HPD and whether the old flip's event ever comes (a board case with
            `drm.debug=0x4`, question 3 of the proposal)
        - [ ] The board case `run-b-away` (`tests/plans/system-kms.tests`, the author's window) and
              question 3 of the proposal (`drm.debug=0x4`, sudo)
        - [x] A time bound on `ariel_display_flip()`'s EBUSY retries (review C6): done
              2026-11-13 (`sdk/PROPOSAL-display-flip-bound.md` A): `timeout_ms` bounds the whole
              call, `-EBUSY` past it, the flip worker takes it as the screen away within its 1 s
              bound (counted from before the flip). `sdk/test_display_flip` and
              `system/test_videoout` with controls; on the board only through `run-b-away`
    - [ ] Title B's black screen: its flips run (986 in 45 s headless; on the screen ~16.7 ms per
          buffer, the "4 flips" was the call trace's first-four limit), but every flipped buffer
          sampled is black (`docs/BOARD-FACTS/scanout-formats.md`, "Title B flips black buffers";
          `20261110-144704-system`, A lit as the control). Cause found 2026-11-10: B never
          writes `CB_COLOR_CONTROL`, and after CLEAR_STATE it is `CB_DISABLE`; written by the
          system preamble, B's buffers light up (experiment and control in
          `docs/BOARD-FACTS/scanout-formats.md`, "Why B's buffers are black"). Done 2026-11-10:
          `sdk/PROPOSAL-initial-context.md` approved and implemented (81 registers in the
          system preamble, 92 since 2026-12-22; `20261110-164109-system`: B lit in every 5 s window,
          A, C, H as before). The fall to 6-12 lit pixels after 10 s is B's loading screen (frames
          by `ARIEL_FRAME_DUMP`, `docs/BOARD-FACTS/scanout-formats.md`, "B's fall after 10 s"). Done 2026-11-10
          (`run-b-load`, 120 s): B leaves "Loading..." at ~50 s and flips at 60 Hz after it;
          no silent wait, it allocates and registers resources the whole time
          (`docs/BOARD-FACTS/scanout-formats.md`, "B leaves Loading..."). Done 2026-11-10: every `ARIEL_CALL`
          times its call and the run summary lists the 20 functions with the most time
          (`system/libs/call_time.c`, `test_call_time` + 2 controls); 45.6 s of B's load is
          Ariel's flexible-map address search (the `choose_va` item above), not the title
    - [x] The call trace printed every `sceAgcDriverGetResourceRegistrationMaxNameLength` (2.08 M
          lines, 152 MB in 120 s of B): it used `ARIEL_CALL`, which had no limit (only
          `ARIEL_CALL_HOT` had one). Now `ARIEL_CALL` logs the first 256 calls of each function
          and one line that the rest are only counted; B's log is 0.9 MB
    - [ ] The real network (`docs/DECISIONS.md` 2026-11-10: network real, PSN refused): the
          sockets past loopback (batch 2c's `ENETUNREACH` removed, the bind on the asked
          address), then libSceNet (10), libSceHttp (20), libSceSsl (1) on the board's network
          with DNS and TLS, so H browses and downloads from the internet; PSN calls keep the
          signed-out answers. A spec per batch; a proposal where it touches the system (the
          certificate store, what a title sees with no link): `sdk/PROPOSAL-net.md`
          (approved 2026-11-13, four steps: sockets [x] 2026-11-13, the switch [x] 2026-11-13
          (sockets past loopback, NetCtl from the board's default route, the resolver on
          `getaddrinfo`; test_net 297, test_ksocket 102; unbound 236 -> 233, H 11; not run on
          the board), HTTP [x] 2026-11-13, TLS [x] 2026-11-13 (the board's OpenSSL and CA
          bundle; test_http 190; unbound 228 -> 227, H 5; not run on the board)).
          Follow-ups: `getifaddrs` with the board's interfaces [x] 2026-11-17; connection reuse for
          keep-alive [x] 2026-11-13 (per connection handle, test_http 221); the image (branch `os`) needs OpenSSL and a CA bundle on the target
          (BR2_PACKAGE_OPENSSL / CA_CERTIFICATES, the os track)
    - [ ] VideoOut: `sceVideoOutWaitVblank` with the screen waits on the clock grid, not the
          CRTC's vblank (`drmWaitVBlank` when a title's timing needs it)
    - [x] Batch 2c, the POSIX sockets on loopback (`research/libkernel-spec/sockets.md`,
          `system/libs/kernel_socket.c`): H's 21 libkernel rows (sockets, select, poll, fcntl,
          ioctl FIONBIO / FIONREAD, the address text) and A / B / C's 16 libScePosix rows;
          FreeBSD 11's values translated by name, loopback only, V6ONLY by default, no SIGPIPE;
          tcgetattr on a socket revisited; `bsd_errno` knows the network's errnos.
          `test_ksocket` 82 + control. Board `20261109-214844-system`: run-a, run-b 45 s exit 0,
          run-c unchanged, run-h to libSceNet `sceNetSocket`; unbound at start-up A 247 -> 240,
          B 38 -> 23, C 386 -> 370, H 64 -> 43
    - [x] Batch 3b, H's libSceLibcInternal (16) and libSceKeyboard (4)
          (`research/libkernel-spec/batch3.md`, "Batch 3b"): basename, memrchr, the environment
          (empty at start), gethostname, syslog, utime, opendir / readdir / closedir, realpath,
          getifaddrs (loopback only), makecontext, `__srget` (the instance's fgetc); the keyboard
          a stub like the mouse. `test_libc_internal` 86 + control (the host's environment
          unseen), test_kbatch3 130, test_pad 151; three mutations seen; `make check` refuses a
          second TLS symbol in ariel-run (the first board run, `20261109-180943-system`, refused
          every title at `[tls]` over a `__thread` buffer). Board `20261109-181256-system`:
          run-a, run-b 45 s exit 0, run-c unchanged, run-h past `sceKeyboardInit` to the stub
          libc above
    - [x] libSceLibcInternal's data (`system/libs/libc_internal.c`): `__stdinp`, `__stdoutp`,
          `__stderrp` (H; Ariel's pointers aimed by the loader at the `_Stdin` / `_Stdout` /
          `_Stderr` FILE objects of the libc.prx instance serving the library, a `[check]` line
          each) and `Need_sceLibcInternal` = 1 (A and C's modules). Board
          `20261109-171240-system`: 0 data traps in all four titles; run-a and run-b 45 s, run-c
          unchanged, run-h past it to libkernel `9JYNqN6jAKI` (`eboot.bin+0xbb8ea`)
    - [x] Batch 3a, H's libkernel (`research/libkernel-spec/batch3.md`): 39 POSIX rows Ariel had
          under libScePosix only, now under libkernel too; 46 new (`sceKernelDebugOutText`, the
          notification, the version, ids, kill, system, getrlimit, sysconf, sysctl and by name,
          sigaction and the sets, mmap / munmap / mprotect / madvise / mlock, lstat, access,
          pread, `_fstatfs`, pipe, the terminal calls, getcontext / setcontext, the barriers,
          timed lock, getcpuclockid, set_name_np, usleep, `_umtx_op`'s waits, dl*);
          `system/test_kbatch3` 118 + control (seen to catch a dropped register load),
          test_files 249. Board `20261109-174216-system`: run-h to libSceKeyboard `wadT3QBCGY0`
          (`eboot.bin+0xb683e`), H's libkernel 106 -> 21 (the sockets, batch 2c); run-a, run-b
          45 s, run-c unchanged. Not yet: file / shared mmap, `_umtx_op`'s lock operations (both
          stop naming themselves)
