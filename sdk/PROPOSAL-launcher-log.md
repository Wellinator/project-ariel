# Proposal: the launcher log, bounded on the board and whole over the network (2026-12-02)

Status: **approved 2026-12-02, the recommended options** (the author, after the design was
laid out in the conversation: "Ótimo! Era isso que eu precisava. Prossiga": 1A, 2A, 3A, 4A, 5A).
**Implemented 2026-12-02 offline:** `os/logd/ariel-logd.c` and `ariel-logcat.c`, the pipe and
ariel-logd's supervision in `os/init/init.c`, the `ariel-init` package, `ariel log`;
`os/logd/test_logd.sh` passes (each check with its control). QEMU boot test 204 passed, 0
failed, on the image of the reviewed code and again on the image of the 2026-12-02 commit (2026-12-02; the
per-start judgement updated to the size rotation). Not run on the board yet: it waits for the
next board batch (`docs/WORKFLOW/parallel-tracks.md`, "Board sessions").
After review (same day): PID 1 reads the pipe into the file whenever ariel-logd is not running
(also after a give-up: no fallback to the unbounded file then), a new client replaces the old,
the `[memory]` lines name the log's share (129 MiB of the floor).

## Why

Title D run from the launcher was killed by the kernel for lack of memory (run `h1`,
2026-12-01, TODO/part3-title-d.md): the launcher log, a file on the RAM root, had grown to
569 MB and ate the 512 MiB the direct pool leaves free. With the stale diagnosis removed from
the build (os/README/packages.md), run `h2` still wrote 835 MB in 1416 s, and free memory fell to
about 104 MB mid-run. The log has no bound, and every byte of it is RAM the title loses. Headless
runs never hit this: their output goes to the PC over SSH.

The author's requirement: the whole log available on the PC, and a fixed size on the board.

## Facts

| Fact | Source |
|---|---|
| PID 1 opens `/run/ariel/launcher.log` (`O_TRUNC`) and dup2s it into the launcher's stdout and stderr; the previous start's file is renamed `launcher.log.1` | `os/init/init.c:425-445` (`start_launcher`) |
| Titles inherit that descriptor: `ariel-run` is the launcher's child and writes to the same file | `os/README/board.md` "Hot swap of ariel-run"; run `h2` log |
| `/run` is a tmpfs, the root is the initramfs: the log is RAM (shmem) | `os/init/init.c:6`; `mount` on the board (`rootfs on / type rootfs`) |
| On a give-up and at shutdown PID 1 copies the tail of both logs (`LOG_KEEP`, 256 KiB each, `init.c:75`) to `ARIEL/launcher.log` on the ESP | `os/init/init.c:368-420` (`copy_tail`) |
| The direct pool takes MemAvailable at start less `ARIEL_RAM_FLOOR` (512 MiB) less the display and flexible reserves | `system/libs/process.h:68`; `[memory] VRAM ... RAM floor` line of each run |
| Run `h1`: OOM kill with shmem about 586 MB, free about 85 MB | `private/games/titleD-logs/launcher-20261201-h1.oom.txt` |
| Run `h2`: 835 MB in 1416 s (0.6 MB/s on average), no kill | `launcher-20261201-h2.log` |
| SSH on the board: dropbear, root by key only | `os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/bringup:257-260` |
| The board's link is 1 Gbps Ethernet (RTL8168h, `r8169`), about 110 MB/s against 0.6 MB/s of log on average | `docs/BOARD-FACTS/sound-titles-image.md:178`; `/sys/class/net/eth0/speed` 1000 on 2026-12-02 |

On the PS5 the system's own log does not live in the game's memory. Whether a development kit
streams a title's output to the host is not sourced in this repository; this proposal does not
rest on it.

## The rule every option keeps

**The log never holds the title.** A title's write to stdout or stderr must not wait on the
network, the PC, or a log file being rotated. When something has to give, the network copy
drops lines and says how many, and the board's own file keeps the newest lines.

## Options

**1. Where the log is read.**
- **1A (recommended):** a small process, `ariel-logd`, started by PID 1 before the launcher and
  started again 1 s after any end. PID 1 makes the pipe and keeps its read end open, so a write
  never fails with EPIPE while `ariel-logd` restarts; the launcher's stdout and stderr are the
  pipe's write end (size raised to 1 MiB with `F_SETPIPE_SZ`). PID 1 stays free of network code.
- 1B: the reader inside PID 1's poll loop. One process less; a bug there panics the kernel.
- 1C: the reader inside the launcher. The launcher's own end loses the log of its last moments.

**2. The board's file.**
- **2A (recommended):** `launcher.log` rotated by size: at 32 MiB it is renamed
  `launcher.log.1` (the older one removed) and a new one opened; at most 64 MiB on the board.
  A launcher start writes its `ARIEL-LAUNCHER: start N` line into the stream, as today. The
  ESP copy keeps working on both files.
- 2B: one file truncated in place. Simpler; loses the lines just before the truncation.

**3. The network copy.**
- **3A (recommended):** `ariel-logd` serves a Unix socket, `/run/ariel/log.sock`, to one client
  at a time; the PC reaches it through the SSH it already uses (`ssh board ariel-logcat`, a few
  lines that connect to the socket and copy to stdout). Authenticated by the board's key, no new
  port open on the network, no PC address set on the board.
- 3B: a TCP port on the board. No SSH cost; anyone on the LAN reads the title's log.
- 3C: the board pushes to a PC address set in a file. Needs that address on the board.

**4. The network buffer.**
- **4A (recommended):** a 64 MiB ring in `ariel-logd` for the client: lines go to it as they are
  read; the socket is written non-blocking from it. When it fills (no client, or a slow one), the
  oldest unsent bytes are dropped and the next line sent is `[log] N bytes lost (network)`. A
  client that connects late gets the ring first: the last 64 MiB at most.
- 4B: no ring, write straight to the socket and drop on EAGAIN. Loses lines on any burst.

**5. The cost in the title's memory budget.**
- **5A (recommended):** the log's fixed cost (64 MiB of files, a 64 MiB ring, a 1 MiB pipe:
  129 MiB at most) fits inside the 512 MiB `ARIEL_RAM_FLOOR`; the floor stays, and the
  `[memory]` budget line names the log's share.
- 5B: raise the floor by 129 MiB. Costs the title the same amount of direct memory for a
  cost that is already bounded.

## Concretely (1A, 2A, 3A, 4A, 5A)

- `os/logd/ariel-logd.c` (new, C, no library beyond libc): `poll` on the pipe, the listening
  socket and the client; reads in 64 KiB blocks; writes the file, rotates at 32 MiB; keeps the
  64 MiB ring; counts dropped bytes. Installed by the `ariel-init` package.
- `os/init/init.c`: the pipe made once at boot, `F_SETPIPE_SZ` 1 MiB, the read end kept; spawn
  and supervise `ariel-logd` like the launcher; the launcher's stdout and stderr on the write
  end. If the pipe or `ariel-logd` cannot start, the old file path (`O_TRUNC` file) is used and
  a FAIL marker says so.
- `ariel-logcat` (busybox sh or C, a few lines) on the image.
- `tools/ariel.py log`: runs `ssh board ariel-logcat` and writes under `private/logs/`
  (title names appear in the log: never outside `private/` unless `--out` says where).
- Tests in `os/image/qemu-test.sh`: the launcher stand-in writes 100 MiB; the board's files stay
  at 64 MiB at most, the newest line is in `launcher.log`; `ariel-logcat` connected from the
  start gets every line in order (a counter in each line); a stalled client makes the writer go
  on and a `[log] N bytes lost` line appear; `ariel-logd` killed mid-run comes back and the
  writer is not killed. A control for each: the old `O_TRUNC` path exceeds the bound; a
  blocking ring stalls the writer.
- Docs: `os/README/board.md` (the log), `docs/MINI-SYSTEM.md` memory plan, `docs/DECISIONS.md`.

## Not in this proposal

- The volume of `[memory]` per-call lines (72 MB in `h1`): with a bounded log they cost CPU,
  not memory. Reducing them is a separate decision (`docs/OPTIMIZATION-BACKLOG.md`).
- Headless runs (`run-title.sh`): unchanged, their output already goes over SSH.

## To decide

1. Where the log is read: 1A.
2. The board's file: 2A, 32 MiB twice.
3. The network copy: 3A, a Unix socket reached over SSH.
4. The network buffer: 4A, a 64 MiB ring, losses counted.
5. The budget: 5A, inside the 512 MiB floor.

All five answered by the approval above.
