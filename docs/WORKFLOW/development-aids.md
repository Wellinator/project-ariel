# Workflow: development aids on the board: dumps, the pad channel, diagnosis switches

Part of [Workflow](../WORKFLOW.md), the how-to of the project (the board commands these aids run
with: [tests-and-commands.md](tests-and-commands.md), "Commands").

## Development aids

- What a title submits, for an offline reading: `ARIEL_SUBMIT_DUMP=<dir>` on `ariel-run` writes
  the chosen submissions (`ARIEL_SUBMIT_DUMP_AT`, default 1,2,3,64,512), their register arrays,
  pointed-at memory and shader code (to the first `s_endpgm` no forward branch jumps past: LLVM
  puts a pixel shader's null-export block after the main one), plus
  `ARIEL_SUBMIT_DUMP_VA=<va>:<bytes>,...` (hex) ranges
  (`system/libs/agc_dump.c`; plan `run-b-dump`). The dir is under the board's `private/`; copy
  it to the local `private/dumps/` (title content: never committed). By time instead:
  `ARIEL_SUBMIT_DUMP_SECONDS=<s>,...` writes the two submissions made first at each second
  since the start (two frames in a row, for a picture that changes between frames); with the
  same dir and seconds as `ARIEL_FRAME_DUMP` below, the frames and the submissions arrive
  together (plans `run-b-scene`, screen, and `run-b-scene-dry`, headless). At most 1024 memory
  ranges per submission, the rest counted in the log. A cut or fence stop always writes the pending
  buffers to `/system_data/priv/ariel/stop-dumps/` (`research/libSceAgcDriver-spec/submit-dcb.md`).
- What a headless title shows: `ARIEL_FRAME_DUMP=<dir>` on `ariel-run` writes the flipped buffer
  at the seconds in `ARIEL_FRAME_DUMP_AT` (default 3,15,30,44) as the GPU left it, with
  `frames.txt` (`system/libs/videoout.c`; plans `run-b-frames`, `run-b-load`). After the run,
  `tools/ariel.py` brings every dir under the board's `~/ariel-lab/private/frames/` with a
  `frames.txt` newer than the run's start to `private/frames/<run id>/<case>/` and runs
  `frames_png.sh` there in `ariel-mesa` (`ARIEL_MESA_IMAGE`, default `ariel-mesa:26.2.6-f44`;
  `texc --detile`, Mesa's addrlib for the tiled `SW_64KB_R_X` buffer), printing only each PNG's
  path. By hand: `sh frames_png.sh /work/private/frames/<dir>` in `/work/tools/texc`. Title
  content: never committed, never under `captures/`. `ARIEL_FRAME_DUMP_BURST=N` (at most 64)
  writes N flipped buffers in a row from each time (`frame-<s>s-<k>.bin`); then `frames_png.sh`
  also runs `tools/texc/frame_blocks` on the PNGs (blocks that go A -> B -> A between flips and
  solid squares there for one flip only, numbers only, `blocks.txt`) and `tools/ariel.py`
  prints them (plans `run-b-burst`, screen, and `run-b-burst-dry`, headless).
- Driving a headless title's pad (a development aid, `sdk/PROPOSAL-scripted-input.md`, step 1):
  `ariel-run --until-trap --run-for SECONDS --pad-control ...` (refused without `--run-for`) opens
  `/tmp/ariel-ctl-<pid>/sock` and prints the path in the log and on the status terminal; the real
  controller's input is ignored except its PS button. From the PC, one command per call:
  `ssh <board> ./system/ariel-run --send /tmp/ariel-ctl-<pid>/sock 'press cross'` (also `hold`,
  `release`, `stick L|R x y [ms]`, `status`, `end`, `frame`). A press is held
  until the title read it: the reply `ok read record N t=<s>` matches the log's `[pad] press`
  line, `not-read` after 2 s. No command for 30 s puts the pad back at rest. The commands, replies
  and exit codes: `research/libScePad-spec.md`, "`ariel-run --pad-control`". A driven run is a
  headless title run: the author's release, one at a time.
- What a driven run shows (step 2, CPU only): `frame` on the channel makes the flip worker copy
  the shown buffer (its next sampled flip) into a staging copy in the process, and a writer
  thread writes `frame-<n>.bin` and `frame-<n>.txt` (the `ARIEL_FRAME_DUMP` file and its
  `frames.txt` line) into the run's 0700 `/tmp/ariel-ctl-<pid>/` (`system/libs/videoout.c`); the
  reply `ok <path> <w> <h> <tiled|linear> <pitch> <pixel format> <bytes> <ms> copy_ms=<ms>`
  names the file and the copy's time, also in one `[videoout] pad-control frame-<n>` log line.
  From the PC: `python tools/ariel.py frame /tmp/ariel-ctl-<pid>/sock` asks the run's `status`,
  sends `frame` over SSH, fetches the two files into `private/frames/nav/ctl-<pid>/` (`--run NAME`
  for another folder), deletes the board's copy, makes `frame-<n>.png` with `texc --detile ...
  --scale 480x270` (a box filter; `--scale WxH`) in `ariel-mesa`, deletes the fetched `.bin` and
  `.txt` (8.8 MB a frame; kept if texc fails), appends one line to the run's `route.txt` (the
  PNG, the status before it, `--note TEXT`: the command sent and why), and prints the PNG's path
  and the copy time. A new run's first PNG then deletes the oldest folders under
  `private/frames/nav/` so that the last 5 runs stay (the author, 2026-12-04: the navigation captures kept to check,
  without piling up; only real folders there are deleted, never a link), counting only the
  folders this worktree's `frame` / `frames` made (each holds `.frame-owner` naming the
  worktree: `private/` is shared by every track, and a rotation once deleted title F's runs; an
  unmarked folder is never deleted). `--runner PATH`:
  the board's `ariel-run` that sends it (default `ariel-lab/src/system/ariel-run`, the deployed
  tree's). One request at a time: another `frame` while one is pending is refused naming it; no
  file within 5 s gets an error and the request stays pending until a flip is sampled. The PNG is
  title content (never committed); the agent may look at it for navigation only (the proposal,
  section 3). On the board (2026-12-03, title E, 1920x1080 tiled, 8.8 MB) the flip worker's copy
  took 0.54-0.63 ms, 5.05 ms the first time (first-touch page faults of the staging copy), with the
  title's flips steady. The run's end removes the frames, a pass repeated while the writer is
  still writing one (up to 3 s).
- Driving the launcher (the same channel, `shell/launcher/pad_ctl.h` over `system/libs/pad_control.c`;
  a development aid, off by default): `ariel_launcher --pad-control`, or on ArielOS with no restart
  `ssh root@<board> touch /run/ariel/launcher-control` (looked for about once a second; once open
  it stays open until the launcher ends; one `[pad-control] listening on ...; opened by <flag or file> ...` log line). The socket
  is `/tmp/ariel-ctl-<pid>/sock`, the pid in `/run/ariel/launcher.pid`; send with
  `/system/ariel/system/ariel-run --send <sock> '<command>'`, the same commands. The real pad stays
  live: buttons are real OR injected, a stick is the injected one while off rest (128). Every
  launcher pad read (menus, the Home menu over a title, a title's dialogs) goes through the
  wrapper; a press is held until one of them read it; `home` (PS) until a system-buttons read.
  `status`: `t= flips= screen=boot|launch|home|library|settings|title zone=content|bar layer=<what is
  open, - none; the bell's panel notif-list|notif-open|notif-options|notif-delete-all> focus=<index> (the bar: 0-2 the tabs, 3 the power button, 4 the bell "Notifications") item="<name>" menu=menu:<row>|menu:bell|ask:<answer>|notif-<list|open|options|delete-all>:<focus>|- dialog=keyboard|message|save|-
  title=<pid>:"<name>"|- pad=connected|none real=<hex>`, then the channel's `reads= buttons= left=
  right= last=-`. `frame`: the launcher's next flipped buffer, copied by its loop before the flip,
  written as `frame-<n>.bin` / `.txt` in ariel-run's format (linear, the scanout pitch, pixel format
  `0x8000000000000000`), so `python tools/ariel.py frame <sock> --runner /system/ariel/system/ariel-run`
  fetches it; the overlay plane (the Home menu over Home) is composed into it as the display shows it
  (read by the writer thread, premultiplied blend: the plane's default "pixel blend mode"; its state in
  the launcher's `[pad-control] frame-<n>` log line, the reply unchanged); a title on the screen, even
  with the overlay on: `error title on screen: not available`. Cost: the copy reads the scanout from VRAM on the launcher's main loop: 86.6 ms for 2560x1080 (11 MB) on the board, 2026-12-17 (the 107 MB/s of 2026-11-08 predicted it), so the UI drops about 5 vblanks per `frame`. `end` stops the launcher as SIGTERM does (PID 1 starts it
  again 1 s later, but gives up until the next boot after 3 ends within 60 s). Test:
  `make -C shell check-pad-ctl` (part of `check`).
- `ARIEL_DIAG_HTILE=off` (a diagnosis, not the console's way; `system/libs/agc_submit.c`):
  clears DB_Z_INFO.TILE_SURFACE_ENABLE in the title's register arrays and SET_CONTEXT_REGs; a
  `[diag]` line in the run's log says what it did (plans `run-b-burst-htile-off`, screen;
  `run-b-htile-off-dry`, headless). The `pipe-aligned` variant is retired (any other value
  stops): the system writes the internal register defaults after its preamble
  (`sdk/PROPOSAL-htile-surface.md`), and the log says how many (`[agcdriver] the internal
  defaults of version N: K context registers after the preamble`).
- `ARIEL_AGC_NOP_WORK=1` (a diagnosis, not the console's way; `system/libs/agc_submit.c`; any other
  value stops): every draw and dispatch of every buffer the title hands over, graphics and compute
  queues, jump targets included, becomes a NOP of the same length, so the title runs with none of its
  GPU programs; labels, waits, flips, events and register writes stay. One `[agc]` line at the start and
  a count per changed buffer (the first 8, then each 1000th). It stops by name, before the kernel gets
  the work, on:
  - a draw or dispatch that cannot become a NOP, a NOP of count 0x3fff other than the pad, and what the
    walk never follows (a predicated or conditional jump, an unknown opcode);
  - any packet that is no longer the one the walk accepted, compared just before each part's submission
    (the stop names the dword, its old and new value); only a NOP's body may change (labels). A title that
    legitimately changes a packet between the hand-over and its execution, or rewrites a held buffer,
    stops here too: accepted in a diagnosis;
  - a COND_EXEC range that ends inside a packet or past its run (a range over a release with an interrupt
    stops falsely: Ariel's cut ends the run there); a write (SET_*, LOAD_*, DMA_DATA) of
    VGT_DRAW_INITIATOR, COMPUTE_DISPATCH_INITIATOR, COMPUTE_RELAUNCH or COMPUTE_RELAUNCH2; a GPU write
    into the commands of a queued buffer (a label in a NOP's body passes);
  - what would make the GPU wait for missing work: a predicated wait on memory, a wait with mem_space 2 or
    3, a wait on a register unless its function is 0 (always), a SET_PREDICATION on ZPASS or PRIMCOUNT
    with HINT 0 or of an operation past 4.

  Every other wait of a command buffer is on memory and is carried on the CPU, wherever it is: its queue is
  held for ever with nothing on the GPU if only a shader writes the value (`[waits]` lines name it after
  2 s, then every 10 s). A wait of the title's CPU for such a value lasts for ever. Without the switch a
  wait after the buffer's opening is the GPU's: 2 s, then the stop and the kernel's ring reset.
  Ariel's own GPU work stays: preambles, marks, and the DCC decompress draw before a flip, which has a
  target only if a draw recorded one (none should here).
  The NOPs stay in the title's memory, so `ARIEL_SUBMIT_DUMP` shows them, not the draws.
  Still open (not seen): a CPU or GPU write that lands after the comparison, including one by a job already
  on the GPU when the buffer was handed over; one that lands between the walk's reading of a packet and
  its copy at the walk's end (a draw or dispatch among them still stops); a change of a LOAD_*'s register array after its check just before the
  submission (a change before it passes unless it names one of the four registers above).
  To bisect draws instead: `ARIEL_AGC_NOP_DRAWS="LO:HI[:MIN_DWORDS]"`, the draws
  (no dispatch, no jump target) at those dwords of each graphics buffer of at least MIN_DWORDS (30000).
- `ARIEL_AUDIO_TRACE=<seconds>` (a diagnosis; `system/libs/audio_trace.h`): per window on the run
  clock, one `[audiotrace]` line for every AudioOut port and every Ngs2 render buffer: blocks,
  blocks not silent (peak of at least one 16-bit step) and the peak (plans `run-b-audio`,
  screen with the pad; `run-b-audio-dry`, headless).
- `ARIEL_FONTS=<folder>` (`system/libs/font_files.c`): where libSceFont's font files are, in place of
  `/system/ariel/fonts`; `make -C system fonts` puts them in `system/build/fonts`.
  `make -C system font-picture` draws a line of text with them into `system/build/font-first-text.pgm`.
- `ARIEL_MEMORY_LOG=all` (a diagnosis; `system/libs/kernel_direct.c`): one `[memory]` line for
  every direct allocation, map, release, reservation and munmap. By default the first 256 of
  each kind are printed, then one `[memory] N s: ...` line a second sums them, and the run's
  summary ends with the last one and the calls' time by phase (`[run] direct memory's calls by
  phase`); errors, refusals and stops are always printed.
- `[gpu-alloc]` lines (always on; `system/libs/gpu_alloc_log.h`): one per GPU allocation Ariel
  makes for itself: `made [va, end) size bytes DOMAIN: purpose` (hex); one in the system's own VM
  reads `made in the system's own VM [va, end) ...`. Only the write-back VM's IB is ever freed
  (`freed ...`); the rest live as long as the process. A heap carved in pieces is one line for its
  whole range. Objects the kernel maps into the title's VM itself (CSA, seq64) are not logged.
- A graphics buffer that does not finish (`agc_submit.c`, always on) lists its jumps (`jump K at dword
  D: a call to X, N dwords; before cut C`, 64 kept) and tessellated draws (`...; before cut C, reached
  through the jump at dword D of the buffer handed over`, 32 kept; GE_CNTL, RSRC2/3_HS, the indirect
  count and arguments read `now`, at the stop; `unreadable` normally means an address in no mapping:
  a range the title reserved again `PROT_NONE` reads as its values, zeros when fresh, under the
  kernel's default `CONFIG_PROC_MEM_ALWAYS_FORCE`; the other causes of EIO, the `PROC_MEM` "ptrace"
  or "never" settings and a failed `ttm_bo_vm_access`, are in `system/libs/mem_peek.h`). The first tessellated draw of a
  run also prints its registers and HS table's V#.
