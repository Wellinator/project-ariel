# Proposal: an agent drives a title's pad on the board, looking at the screen (2026-12-02)

Status: **approved 2026-12-02** (the author: "Prossiga com as recomendações": 1 A, 2 yes, 3 (a), 4
on the PC with `texc`, 5 kept, 6 no). Proposed the same day by the title E track. Revised
the same day: the author prefers dynamic input, driven by looking at the screen, over a
prescribed script. The recommendation is now an interactive loop, and a script is a derived mode
of it. **Step 1 built 2026-12-02 (CPU only)**: the channel, the parser, the hook in
`system/libs/pad.c`, the client mode and the idle timeout (`system/libs/pad_control.c`,
`system/test_pad.c` with three controls; `--pad-script` not yet). **Step 2 built 2026-12-03 (CPU
only, then its cost measured on the board)**: `frame` (`system/libs/videoout.c` request, staging copy in the flip
worker, writer thread; `texc --scale`; `tools/ariel.py frame`), `system/test_videoout.c` with the
control "next buffer copied", `tools/texc/detile_check.py` with the control "rows dropped". The copy
time is printed per request. Board, 2026-12-03 (title E headless 240 s with --pad-control, run-20261203-pc2): five `frame` requests at the menu, 1920x1080 tiled, 8,847,360 bytes each; the flip worker's copy 5.05 ms for the first (first-touch page faults of the new staging copy, inside the timed memcpy; the malloc is outside it), then 0.54, 0.54, 0.63, 0.54 ms; flips steady at 268-274 per 5 s through the requests (as without them, run-20261203-s5); dmesg empty, no new refused line. The ssh round trip and the PC's texc time per request were not timed. **Step 3 built 2026-12-03 (CPU only)**: `status` carries `sig=<16 hex>`, a 64-bit FNV-1a over the sampler's 4096 pixels' colour bytes (`ariel_videoout_sample`, `system/libs/videoout.c`); `system/test_videoout.c`: the same buffer the same, one sampled pixel changed with the lit count kept a different one, a pixel between samples or alpha the same; control VO_SIG_MUTATION 1 (over the count) fails; landed 2026-12-04 (review PASS). The review's nits fixed with step 4: `lit` and `sig` read under one lock (`ariel_videoout_last_sample`), the stored sample tested against the shown buffer (control VO_SIG_MUTATION 2, not stored). **Step 4 passed on the board 2026-12-04** (title E headless 300 s, run-20261204-pc4): at the main menu, status A and B 10 s apart with no press had the same lit (3741) and opens (7112, 7113) but different signatures (an animated menu: a signature alone does not show input there); `press cross` answered `ok read record 2966`; the log has `the title read button bit(s) 0x4000` (printed once, at the first read: record 2938, the stray press below, the same cross through the same channel), then about 110 files opened (opens 7113 to 7225, UI textures), lit 3966, and status C and D 10 s apart had the same signature (a still screen); the frames before and after were fetched (paths printed; looked at for navigation only, secondary to the figures above). Not isolated: a driver script stopped earlier was still running, so two presses reached the title 0.55 s apart (records 2938 and 2966) and four frames were taken; the effect of one press alone is not measured. Frame copies 0.52-1.13 ms (5.06 ms the first), dmesg one stack-depth line. **Step 5 on the board 2026-12-04** (title E headless, run-20261204-nav5, one driver, one command at a time, a frame after each, ended by `end` at t=195 s, exit 0): from the main menu to gameplay in four presses, each read once (`[pad] press` records 1275, 1773, 2437, 2850): `press up` (the focus moved from the second entry to the first: one press alone, seen in the frame), `press cross` (the worlds list; opens 7110 to 7183), `press down` (the saved world), `press cross` (the world loads: opens 7183 to 14487, in the world by t=65 s). No system dialog on the route. In the world: `stick R 255 128` for 1.5 s turned the camera; `hold cross` raised the player; `stick L 128 0 3000` while airborne moved it forward. Open, not understood: on the ground in the first minute after spawn (t 73-131 s), `stick L` forward and left (status `left=128,0` and `left=0,128` during the hold) moved nothing visible. Eleven frames, copies 0.51-1.60 ms (3.87 ms the first). Frame pacing over the last 960 flips 53.9 fps, p99 116.67 ms (pc4, menu only: 54.0, 116.67). dmesg empty; the one `not supported` line is pc4's (trophy2 statistics). **`--pad-script` built and passed on the board 2026-12-04** (review PASS; control 9 for the pad at rest on a stop added after it): run-20261204-script1 (title E headless 300 s, the title-e tree at the 2026-12-04 commit built and put on the board by drive-script.sh at 18:16-18:20, the deployed commit not printed in the log; the 24-line route script `private/work/titleE/route-world.pad` put as /tmp/route.pad): all 24 lines answered ok with no intervention, the four presses read once each (records 2800, 3117, 3393, 3672), `wait opens 7000` met 6.98 s after the last cross (the world loaded), the stick reads `L 128,0` (record 5439) and `L 0,128` (5762), `end -> ok end` at 113 s, exit 0, dmesg empty, the same refused / not-supported set as nav11 (the trophy2 statistics line only); six frames fetched by `ariel frames` (looked at for navigation only: the menu, the worlds list with the world focused, in the world, after the forward and the sideways stick). The SDK API is
unchanged. The proposal still changes what a title
reads from `libScePad` during a run, and it asks for an exception to a project rule (the agent
looking at frames), so it is proposed before any code.

## Why

A measurement run must take a title through its menus and into gameplay: frame times, GPU time,
loading, and the imports only gameplay reaches. Today only the author can do this, with the pad in
hand and the screen in view (`tests/plans/system-kms.tests:33` `run-a-play`, "Play as long as you
like"). A headless run started by an agent stays wherever the title waits for a press.

An agent working alone, with the author remote and nobody at the screen or the pad, needs:

1. a way to give the title the presses a player would;
2. a way to see where the title is, so it can choose the next press, the way a player would.

A prescribed script cannot know in advance what a title shows: a load that takes longer, a notice
on first boot, a menu that remembers its last item. Looking at the screen after each step can.

## Facts

| Fact | Source |
|---|---|
| `ariel-run --until-trap` options: `--run-for SECONDS`, `--display [--fps]`, `--log FILE`, `--perf-csv FILE`, `--allow-tess`, `--profile`, `--control data-entry`, `--exec`, `--names` | `system/loader/ariel_run.c:7`, parsing `:884-905` |
| `--run-for` ends the run after SECONDS with a summary, exit 0. `--log` prints a `[status]` line every 10 s: flips, command buffers, files opened and the last one, pad bits seen | `ariel_run.c:58-65`, `run_for` `:438`, `watch` `:635-680` |
| Without `--display` the video out is headless: the flips run on a vblank clock | `ariel_run.c:36-41` |
| The PS (Home) button held 2 s ends any `--until-trap` run, and so do SIGTERM, SIGINT and SIGHUP. The watch thread polls `ariel_pad_home()` every 100 ms | `ariel_run.c:63-66`, `:641-649` |
| The title's pad is `system/libs/pad.c` over the SDK pad (`sdk/include/ariel/pad.h`), with one SDK pad per process, opened at the first standard `scePadOpen` | `system/libs/pad.c:1-14`, `:166-216` |
| `scePadReadState` / `scePadRead` call `ariel_pad_read_state` / `ariel_pad_read` (SDK), then `ariel_pad_widen` to the 120-byte PS5 record. After that comes `intercept()` while the system UI is overlaid, or `note()` | `system/libs/pad.c:313-335`, `:337-363`; widen `:70`; intercept `:96-113` |
| `note()` logs the first 64 presses (`[pad] press <bits> (record N) t=<CLOCK_MONOTONIC>`) and each button bit the title reads for the first time, and counts the records the title read | `system/libs/pad.c:255-292` |
| The SDK pad reads evdev. `ariel_pad_classify` refuses a device under `/devices/virtual/` ("a uinput copy (Steam's pad)") and any driver other than `xpad`. The records carry `CLOCK_MONOTONIC` time | `sdk/src/pad.c:208-221`, `:321-393`, `:374`; `sdk/include/ariel/pad.h:158`; `sdk/PROPOSAL-input.md:86` |
| The ArielOS kernel fragment enables `INPUT_EVDEV`, `INPUT_JOYSTICK` and `JOYSTICK_XPAD`, with no `INPUT_UINPUT` line. On the board, `/dev/input` holds `event5..7` and no `uinput` (2026-12-02) | `os/kernel/arielos.fragment:1-4`, `:84-89`; the board observation comes from the coordinator's brief and was not re-checked |
| `/tmp` on ArielOS is a tmpfs, `mode=1777`, `nosuid,nodev` | `os/init/init.c:6`, `:183` |
| The launcher already scripts input: `--auto-home T` and a table of timed menu presses | `shell/launcher/launcher.c:7-8`, `:71-77`, `:255-258`, `:1503-1508` |
| A system dialog (message, save data, IME, error) needs the launcher's dialog page (`ARIEL_DIALOG_FD`). With no page (headless), the dialog **stops the run by name** (G3). The launcher reads the pad for the dialog itself | `system/libs/ime_dialog.c:30-35`, `:130-167`; `system/libs/msg_dialog.c:386-397`; `shell/launcher/launcher.c:1511-1525` |
| **The flip worker's sampler:** about once a second it reads 4096 evenly spaced 32-bit pixels of port 1's flipped buffer through the title's own CPU mapping (`g_buf_data`), after the flip is published and while that buffer is the one shown. The title does not render into it until it leaves the screen | `system/libs/videoout.c:1075-1101`, `:2297-2310`, `:2346-2357`; `sample_target` `:2572-2586` |
| What the sampler relies on: (a) the two display formats R8G8B8A8 `0x8000000022000000` and B8G8R8A8 `0x8000000000000000` keep alpha in the top byte, so the colour is the low 24 bits (AnyPS5 `DisplayBuffer.cpp:29-30`); other formats are not sampled. (b) It counts pixels, and tiling moves pixels without changing how many are lit, so it needs no tiling knowledge. (c) A tiled buffer is padded past width x height, so the read stays inside it. (d) A DCC buffer is decompressed in place before the flip | `videoout.c:1075-1083`, `:2568-2570` |
| Tiling: `sample_target` reports pitch 0 for a tiled buffer and the pitch for a linear one. The frame dump treats a tiled display buffer as `SW_64KB_R_X` (64 KiB blocks of 128 x 128 pixels at 32 bpp) and writes it whole, padded to the blocks. **A linear read is possible only for a linear buffer.** A tiled one is made linear offline by `tools/texc --detile` (Mesa addrlib `ac_surface_addr_from_coord()`, 11 of 11 checks with controls) | `videoout.c:1104-1112`, `:2581`; `tools/texc/README.md:55-66` |
| `ARIEL_FRAME_DUMP=<dir>` writes flipped buffers at set seconds. Writing a large frame holds the flip worker, so a burst slows the title's flips. `tools/ariel.py` brings the frames to `private/frames/<run>/<case>/` and converts them in `ariel-mesa` | `videoout.c:1104-1240`, `:1156-1162`; `tools/ariel.py:1111-1143`; `docs/WORKFLOW/development-aids.md:21-33` |
| Project rule: the author looks at frames, and agents do not open or analyse PNGs | the author's standing rule (2026-11-10) |
| Board rules: screen and sudo runs are the author's; a headless title run needs the author's release; one run at a time; never leave the board hung unattended (the author can power-cycle it remotely) | `CLAUDE.md` rule 8; `docs/SESSION-CONTROL.md` 2.6; `docs/WORKFLOW/tests-and-commands.md:10-13` |
| On ArielOS, `ariel test` runs `gfx-ok` cases only; kms, sudo and bash/python3 commands are refused | `docs/WORKFLOW/tests-and-commands.md:101-106` |
| The PS5: no source in the project describes scripted or remote-driven input, on retail or development consoles. The pad library has a remote-control port (type 16, system user only); what it serves on a console is not established | `research/libScePad-spec.md:35`, `:48`; `system/libs/pad.c:40` |

**Consequences:**

- **Every driven run is a headless title run:** the author's release, one at a time, bounded by
  `--run-for`. A route into gameplay reaches GPU work no run has done before, which is the "may
  hang the board" case of `SESSION-CONTROL.md` 2.6.
- **No option is "the PS5's way".** The PS5 has no such feature in any source here. Every option
  is a development aid, like `ARIEL_FRAME_DUMP` and `--auto-home`: off by default and never seen in
  normal use. The PS5 question is only whether the title reads exactly the records a real pad
  would give (G1).

## Options

| | What it is | What changes (owner) | Cost | Risk | Against the PS5 model |
|---|---|---|---|---|---|
| **A** (recommended) | **An interactive loop.** `ariel-run --pad-control` opens a local channel. An agent sends commands over ssh (press, hold, stick, frame, status) and the commands' state replaces the SDK pad's state before `ariel_pad_widen`. A script file of the same commands is a derived mode | `system/libs/pad.c` (the libScePad claim, title track); `system/libs/videoout.c` (the frame request); `system/loader/ariel_run.c` (the option, the channel thread, the client mode); `system/test_pad.c`, `test_videoout.c`; `tools/texc` (a downscale). No `sdk/`, no `os/` | Medium: a socket thread, a command parser, one hook at the two read sites, a frame request in the flip worker | Low to medium. Local only. Home ends the run, and an idle timeout returns the pad to rest. A frame request holds the flip worker once (measured in step 2). A headless dialog still stops the run | The title reads the same 120-byte records; only their source differs, below the title's API. The evdev path is not exercised (the author's play runs cover it) |
| A-s | A alone with a prescribed script, the previous text's recommendation. Now the derived mode `--pad-script FILE` | the same, without the channel | Small | Low | Same as A. It cannot react to what the title shows |
| B | `CONFIG_INPUT_UINPUT` in the image and a board-side injector creating a virtual pad | `os/kernel/arielos.fragment` (main); `sdk/src/pad.c` classify must accept a virtual device it refuses today, an SDK behaviour change (main, its own proposal); a new program; `/dev/uinput` access (root by default, not measured on ArielOS) | Large: two tracks and a kernel rebuild | Medium. The refusal of virtual pads is on purpose (`PROPOSAL-input.md:86`). It needs root, and the runner refuses sudo | The real path for every reader, dialogs and Home included. Still a software device (the spirit of G2: a test aid only) |
| C | A network listener (TCP) in place of A's local channel | as A, plus a port open on the LAN | as A | Higher: a port open during a title run, for no gain, since ssh already reaches the board | as A |
| D | The launcher's `--auto` takes the commands and feeds the title and the dialogs | `shell/launcher/` (UI track's drawing, main's spine) | Medium-large | The launcher needs KMS and sudo (`launcher.c:7`): screen runs, which are the author's | It covers the system dialogs, which A cannot. It is not headless |

## Recommendation: A, the interactive loop

### 1. The channel: a Unix stream socket

`ariel-run --pad-control` creates `/tmp/ariel-ctl-<pid>/` with mode 0700, owned by the run's user,
and listens on `/tmp/ariel-ctl-<pid>/sock` (`AF_UNIX`, `SOCK_STREAM`). It prints the path in the
log and on the status terminal. **Why a socket and not a FIFO:**

- The status, the frame and a press's acknowledgement all need a reply. A FIFO is one way, so it
  would need a second FIFO for replies, with no pairing between a command and its reply.
- A FIFO's writer blocks when no reader has it open, and two writers can interleave. A stream
  socket gives each client its own connection.
- An `AF_UNIX` socket is local by construction, with no network port (unlike C). The 0700 directory
  keeps it private in the world-writable `/tmp` (`init.c:183`, `mode=1777`).

The client is `ariel-run --send <sock> '<command>'`, the same binary, so the board needs nothing
new (`ariel hot` already swaps `ariel-run`). The agent runs
`ssh <board> ./system/ariel-run --send /tmp/ariel-ctl-<pid>/sock 'press cross'`.
Whether busybox `nc` on the image can talk to a Unix socket was not checked, so the client does
not depend on it. One connection at a time is served. A second one gets `busy` and is closed.

### 2. The commands (one line each, one reply line each)

```
press   <buttons> [ms]         # down at least ms (default 100) AND until the title read it; then up
hold    <buttons>              # down until release
release [buttons]              # up (all when none named)
stick   L|R <x> <y> [ms]       # 0..255, 128 = rest (pad.h:66); for ms, or until the next stick
frame                          # write the last flipped buffer; reply: the file and its fields
status                         # t, flips, command buffers, files opened + last, title reads, pad state, lit, signature
end                            # the summary and exit 0, as --run-for
```

The button names are those of `sdk/include/ariel/pad.h:46-61`. A bad line gets `error <why>`, and
the run goes on.

- **Held until the title has read it.** A `press` stays down for `ms` **and** until the title has
  read at least one record with it down, then up until it has read one with it up. The reads are
  the ones `note()` counts. The reply comes after that: `ok read record N t=<s>`. If the title has
  not read it within 2 s, the reply is `not-read`, the button goes up, and the log says so. The
  agent gets proof the title received the press, not just that it was sent.
- **The records:** buttons and sticks come from the channel. Triggers are 0, or 255 for a pressed
  L2 / R2 (`pad.h:27`). `connected` is true and `connected_count` is 1. The timestamp is
  `CLOCK_MONOTONIC`, the SDK's clock (`sdk/src/pad.c:374`). `scePadRead` returns each transition
  since the previous read as one record, as the SDK queue does (since 2026-12-28 a read of one record
  gives the newest only). `note()` sees them, so the existing
  `[pad]` lines appear. `intercept()` still wins while the system UI is overlaid.
- **A script** (`--pad-script FILE`) is a file of the same commands, read by the same parser, with
  one more: `wait flips|lit|signature-change|opens|reads <value> <bound s>`. In that mode `frame`
  only writes the file, for the author afterwards.

### 3. The frame: the last flipped buffer, downscaled, on request only

- **On the board:** `frame` asks the flip worker for its next sample. The worker copies the shown
  buffer (the same pointer, size and format `sample_target` gives, `videoout.c:2572-2586`) into a
  staging copy in the process's own memory, while that buffer is on the screen, as the sampler
  does. A separate writer thread then writes `frame-<n>.bin` and `frame-<n>.txt` (the `frames.txt`
  fields, `videoout.c:1104-1112`) into the 0700 directory. The flip worker's only extra work is
  the copy. The file write happens off its path and off the title's. No GPU work is added: a GPU
  copy or detile would put new work on the queue during a title run, an untested GPU state
  (G4), for a picture the CPU can already make.
- **Tiled or linear:** a linear buffer could be downscaled on the board by a plain strided read.
  A tiled one (`SW_64KB_R_X`) needs addrlib's address math, which only exists in `tools/texc` on
  the PC (Mesa, in `ariel-mesa`). **Recommended:** the board writes the raw buffer (tiled or
  linear, as the frame dump does), and the PC detiles and downscales with
  `texc --detile ... --scale 480x270`. The `--scale` option is new, and a box filter is enough for
  navigation. A board-side point-sampled detile would move about 0.5 MB instead of about 9 MB
  (1920 x 1152 x 4 bytes, padded), but it needs a sourced, tested port of one addrlib swizzle.
  That goes to `docs/OPTIMIZATION-BACKLOG.md` if the transfer proves slow.
- **The agent's side:** `tools/ariel.py frame <sock>` sends `frame`, fetches the file over ssh into
  `private/frames/<run>/nav/`, runs `texc` in `ariel-mesa`, prints the PNG's path and deletes the
  board's copy. The agent reads the 480x270 PNG.
- **The cost to the title:** one copy of the shown buffer through the title's CPU mapping. Its
  time is **not measured**: the mapping's memory type and a full read's speed are unknown, and the
  existing note only says that writing a large frame "holds the flip worker for a while"
  (`videoout.c:1160-1162`). Step 2 measures it. Requests are serialised, at most one in flight.
- **The rule exception (for the author to approve):** frames fetched through `frame` may be
  looked at by the agent **for navigation only**: what screen it is on, which item has focus,
  whether a load ended. They are **never** used for visual-quality judgement (colour, artefacts,
  correctness of rendering), which stays the author's. They are title content: they stay under
  `private/`, are never committed, and only conclusions are written down.

### 4. Safety

- `--pad-control` and `--pad-script` require `--run-for`, so a forgotten run still ends.
- The real pad's Home still ends the run (`ariel_pad_home` unchanged). A real controller's other
  input is ignored while the channel is open, and one log line says so.
- **Idle timeout:** with no command for 30 s, the pad returns to rest (all buttons up, sticks at
  128, still connected), and the log says so. A held button never outlives a lost ssh session.
  The value is Ariel's own choice, long enough for a fetch-and-look loop.
- Local only: an `AF_UNIX` socket in a 0700 directory and no network listener. The directory is
  removed at the end of the run (every exit path that prints the summary).
- The board rules are unchanged: the author's release for each run, one at a time, from the
  track's folder.

### 5. Latency

One loop is: send a command (ssh about 0.2-0.5 s, not measured), request a frame, copy it and
write about 9 MB (unknown), fetch it (about 1 s on a LAN, not measured), detile and downscale in a
container (seconds), then the agent's look. That makes **a few seconds per step**. This is fit for
menus, loading screens and walking in a straight line. It is **not fit for real-time play**
(aiming, combat, timing). The objective signals cut the number of frames needed: `status`'s
signature (a 64-bit hash of the sampler's 4096 pixels, which changes when the screen changes), its
`lit` count, its files opened, and the `[pad]` lines.

## Steps

1. **The channel and the injection, CPU only.** The socket, the parser, the hook in
   `system/libs/pad.c`, the client mode, and the idle timeout. `system/test_pad.c` drives a fake
   title loop that reads records: `press` is held until a read sees it and its reply names the
   record, `not-read` comes after 2 s with no read, the idle timeout returns the pad to rest, and a
   second client gets `busy`. **Controls (mutations):** the hook disabled, the idle timeout
   disabled, and the "until read" rule cut to time only must each fail a check. A bad button name
   must get `error`.
2. **The frame, CPU only, then its cost on the board.** The request in `videoout.c` with the
   staging copy and the writer thread, and `texc --scale`. `system/test_videoout` with a fake
   tiled buffer: the file matches the buffer byte for byte, and `texc --detile --scale` gives the
   expected downscaled PNG (`detile_check.py` extended). **Controls:** a copy taken from the next
   buffer instead of the shown one, and a scale that drops rows, must fail. The copy time is then
   measured in one headless run (the author's release), printed per request.
3. **The signature in `status`.** A hash of the sampler's 4096 pixels. Two buffers differing in
   one sampled pixel give different hashes, and the same buffer gives the same hash.
   **Control:** a hash over the count instead of the pixels must fail.
4. **The board, the control test (the author's release, headless, gfx-ok, one run).** Title E
   with `--pad-control --run-for 300`. At the title's first screen: `status` twice, 10 s apart,
   with no press (the control: the signature and opens stable or cycling, no `[pad] press` line),
   then `press cross`. **Pass:** the reply is `ok read record N`; the log has `the title read button
   bit(s) 0x4000`; after the press the signature or the files opened differ from the control
   window; and a `frame` before and after gives two PNGs whose paths are printed. **Fail:**
   `not-read`, no `[pad]` line, or nothing changes.
5. **The first navigation.** The agent drives title E from its first screen toward gameplay, one
   command and one frame at a time, recording each step's command and reason in the run's notes
   (no frames in the notes). A route that meets a system dialog stops there by name (To decide 3).
   The route that worked can be saved as a `--pad-script` for repeat measurement runs.

Docs, in the same commits as the work: `docs/WORKFLOW/development-aids.md` (next to `ARIEL_FRAME_DUMP`),
`research/libScePad-spec.md` (the commands' source), `docs/PS5-ALIGNMENT.md` (a development aid,
not a console behaviour), `TODO.md`, and the frame rule exception wherever the author's rule is
recorded.

## Not verified here

- Whether `x86_64_defconfig` of 6.18.62 sets `CONFIG_INPUT_UINPUT` (no kernel tree at hand), and
  the board's module set.
- The permissions of `/dev/input/event*` for the user `ariel` on ArielOS
  (`docs/BOARD-FACTS/input-and-display.md:85-89` is about Bazzite).
- Whether busybox `nc` on the image supports Unix sockets. The client mode avoids depending on it.
- The cost of a full CPU read of a display buffer through the title's mapping (step 2), and the ssh
  and transfer times (step 4).
- Whether the board's launcher could host a driven run with nobody at the screen (rule 8, the
  author's).

## To decide

1. **A** (the interactive loop, with the script as its derived mode), A-s (script only), B
   (uinput and an SDK change), C (TCP) or D (the launcher, screen runs)?
2. **The rule exception:** may the agent look at `frame` PNGs for navigation only, never for
   visual-quality judgement, with the frames kept under `private/`?
3. Routes that cross a system dialog: (a) stop there, as today (recommended for now); (b) D later,
   in the author's screen runs; (c) a headless dialog answered through the channel, which needs
   its own proposal (G3: a dialog no one showed would be answered).
4. Where the frame is made linear: on the PC with `texc` (recommended), or a board-side detile
   later if the transfer proves slow?
5. The idle timeout (30 s) and the `not-read` bound (2 s): Ariel's own values. Keep them?
6. Title E's spoken menu text (its TTS calls follow menu focus,
   `research/libSceTextToSpeech2-spec.md:261-270`) in `status`, as a focus signal: no
   (recommended: it is the title's content), or only its length and a hash?
