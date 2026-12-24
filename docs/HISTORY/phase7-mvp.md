# History: Phase 7 MVP slice, closed (2026-11-06, tag `phase7-mvp-done`)

Part of the history record: see [`docs/HISTORY.md`](../HISTORY.md) (the index).

## Phase 7 MVP slice, closed (2026-11-06, tag `phase7-mvp-done`)

  - [x] **MVP slice on the current Bazzite, before Phases 4-6** (decided 2026-11-05, done 2026-11-06,
        `docs/ROADMAP.md` section 2a)
    - [x] Gamepad survey over ssh: `xpad`, `event4`, the codes, the ranges, the uaccess ACL,
          Steam's second reader and virtual pad (`docs/BOARD-FACTS/input-and-display.md`, "Input devices")
    - [x] Input proposal (`sdk/PROPOSAL-input.md`, approved 2026-11-05): the PS5's pad model on `evdev`
    - [x] Input step 1, CPU: `pad.h` / `pad.c`, `shell/pad_test` (0 failures, 6/6 controls; Y rest fixed after the first board run)
    - [x] Input step 2, the board: `tests/plans/shell-pad.tests` 3/3 (`20261105-204239`, `-204500`,
          `-205056-phase7-pad`); xpad's Y is a bitwise NOT (rest -1); dead zone 0
    - [x] Launcher drawn with the SDK: quads, text from the R8 atlas, blending, KMS flips
          (`sdk/PROPOSAL-launcher.md`, approved 2026-11-05)
      - [x] Step 1, CPU: `tools/fontc` (atlas + `.afn`), `shell/ui.vert` / `ui.frag` = RADV's code,
            `launcher/ui.h` (layout, vertices, reference), `ui_cpu_test` (2/2 controls)
      - [x] Step 2, board offscreen: `tests/plans/shell.tests` 4/4 (`20261105-211218-phase7`)
      - [x] Step 3, on screen: `ariel_launcher`, 3/3, visual yes (`20261105-212128-phase7-kms`)
      - [ ] Time the launcher's frame stages: 58.2 flips/s against `cube_kms`'s 60.0 (the CPU
            side; the per-frame check likely); make the checks optional. 2026-11-06: 56.3 and
            55.1 flips/s with ~30 moves; the frames lost track the reference rebuilds (about 3
            per rebuild with or without the audio thread, the mute run included), not the audio;
            not measured directly
    - [x] Title launch with the display handed over; the launcher back on exit or crash
          (`sdk/PROPOSAL-title-launch.md`, done 2026-11-05: a DRM lease, `ARIEL_DISPLAY_FD`,
          Home held 1.0 s)
      - [x] Step 1, CPU: `title_test` 0 failures, 4 controls seen (`shell/README.md`)
      - [x] Step 2, the board: `title-exit`, `-crash`, `-hang`, `-no-modeset`, 4/4, visual yes
            (`20261105-215244-phase7-kms`): amdgpu takes a lessee's KMS, back in 6-39 ms
      - [x] Step 3, with the pad: `title-pad` 1/1, visual yes (`20261105-215940-phase7-kms`)
      - [x] Step 4: `docs/PS5-ALIGNMENT.md` rows, `docs/BOARD-FACTS.md`
      - [ ] A title sees the system's revoke as a failed flip (`ENOENT`) and ends with an error
            before `SIGTERM`: a video-out port in the SDK (register buffers, submit flip, the
            system's mode) would make it a clean end. A proposal, later
      - [ ] Home still held when the launcher returns is counted as a menu press (harmless now;
            matters when Home gets a menu action)
    - [x] ALSA audio: a tone (`sdk/PROPOSAL-audio.md`, done 2026-11-06: the PS5's port model on
          the kernel's PCM ioctls)
      - [x] Step 0, the board survey: one card, the monitor on `hw:0,3` (`docs/BOARD-FACTS.md`)
      - [x] Step 1, CPU: `audio.h` / `audio.c`, `audio_test` 0 failures, 7/7 controls
      - [x] Step 2, the board, heard: `tests/plans/shell-audio.tests` 5/5
            (`20261106-072208-phase7-audio`: 48 kHz within 0.0005 %, 0 underruns at 4 and 2 periods)
      - [x] Step 3, the launcher's beep: `launcher-audio` and the mute control, 3/3, heard
            (`20261106-080348-phase7-kms`): 3 opens, 0 underruns, 30 of 30 beeps; the DP audio
            plays after the launcher's own modeset; PipeWire still runs in the `kms` mode
      - [ ] A system mixer (one port per process now): on the Phase 6 image, with
            `sceAudioOutOutputs` over several ports and system sounds over a title
      - [~] 2 periods: 0 underruns idle and under GPU load (`20261106-125208-phase4-audio-load`);
            not under CPU load. Lowering the default of 4 changes the SDK: a proposal first
