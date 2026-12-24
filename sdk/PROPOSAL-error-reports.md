# Proposal: saving an error report from the error screen (2026-12-18)

Status: **approved 2026-12-19** ("Atualize o next_prompt e prossiga": the recommended options 1A, 2A, 3 as listed, 4A, 5A, 6A, and 7 "Save report" between Close and Details). Step 1 done on the CPU 2026-12-19: `shell/ariel_report.c` and `shell/zipw.h`, `shell/report_test.sh` 50 checks (51 as a user) and 6 controls seen (`crc`, `cdir`, `ldate`, `month`, `cap`, `bin`); the zip's names checked (APPNOTE 4.4.17.1 and the writer's rule); the title id never refused (the author, 2026-12-19: it is how a problem is replicated): `--out-dir` names the file from its safe form (`[A-Za-z0-9_-]`, else `_`; `unknown-title` when empty or dots only), `report.txt` keeps the id as given; read back by Python's `zipfile` and a hand walk (no `unzip` in `ariel-dev:f44`; the host's `unzip -t` once); the 4A check: `dcb-*.txt` quotes no program bytes, nothing dropped (`shell/README.md`, "The error report"). One deviation from point 3: `system.txt`'s GPU clock is the pair last written through `gpu-clock-set` (`/run/ariel/gpu-clock-pair`), not a clock read at save time (the launcher reads none from sysfs). Step 2 done on the CPU 2026-12-19: `privacy_pass()` in `shell/ariel_report.c`, seven rules (`ipv4`, `ipv6`, `mac`, `uniq`, `serial`, `pass`, `key`; markers `<ip>`, `<mac>`, `<serial>`, `<removed>`), plain scanners; `shell/report_test.sh` 68 checks (69 as a user) and 14 controls seen (the 6 of step 1; `noipv4`, `noipv6`, `nomac`, `nouniq`, `noserial`, `nopass`, `nokey`, each failing its own rule's checks with the other groups clean; `precut`, the caps applied before the pass, putting 4 files past their caps); the caps applied after the pass, each file read as a window of twice its cap; negatives kept (a kernel version, times, PCI and HID addresses, GPU addresses, a module+offset, the title id); a bare four-part version reads as an address (`<ip>`); the forms of udhcpc, the kernel's USB lines and dropbearkey are upstream's, not checked against a board log (`shell/README.md`, "The error report"). Step 3 done on 2026-12-19, without the board: `ariel_report` in the image (package `ariel-launcher`, beside `ariel_copy`, linked with the image's zlib; `check-image.py` names it); it opens its own window (`--usb N`, `--usb-write P`, as `ariel_copy` does: `usb-write` records its caller, so a launcher-opened window would name the launcher, never the writer), makes the folder, closes every file before `end`; `usb-write` accepts a living `ariel_report` as an owner beside `ariel_copy`, its refusal names the owner's program, a dead owner's window still taken over; `shell/report_test.sh` 73 checks (case 11, the window through a stand-in helper; control `openend`); QEMU judgement 26 (`os/README/kernel-image/image-and-boot-test.md`): 9 new PASS, the whole test 248 PASS, 0 failures; control: `usb-write` with the old owner check takes a living `ariel_report`'s window over; selftest 0 failures, 0 skipped. Step 4a done on the CPU 2026-12-19 (the review of step 3 asked for it; the image not rebuilt): `ariel_report`'s own care of the reports folder, all with `--usb N` inside the window: a signal there sets a flag (as `ariel_copy`'s does) and the next safe point closes the zip, removes the tmp, runs `end`, exits 1; stale report tmps (`<report name>.tmp`) swept before writing; at most 20 reports kept after a save, the oldest by the name's UTC stamp and then its suffix removed first, only files of the report's name form, never the save just made; a name taken in the same second gets `-1`, `-2`, ... (up to `-99`); `--usb N` refuses (exit 2) a folder not under `R/mnt/usb<N>` after `realpath` (a folder not made yet judged by its parent). `shell/report_test.sh` 92 checks (93 as a user), 14 fault controls and 8 privacy controls seen; the 7 new controls (`oldsig`, `nosweep`, `mtime`, `namesort`, `nokeep`, `nosuffix`, `nousbcheck`) each seen failing its case (`shell/README.md`, "The error report"). QEMU judgement 26 to be rerun with step 4's launcher work (its test folder must sit under `/mnt/usb7`, as it does). Step 4b done on the CPU 2026-12-19 (the launcher's side, `shell/launcher/report_run.h`, `launcher.c` `report_save`, `report_turn`): the notice's rows Close, Save report, Details (`note_focus` 0/1/2) and a status line, neutral stand-ins for the UI track (`NOTE_SAVE`, `NOTE_SAVING`, `NOTE_SAVED`, `NOTE_SAVED_USB`, `NOTE_SAVE_FAIL`, `NOTE_NO_DRIVE`; `TODO/part1-phase7-shell.md`); the target of 6A from `/proc/mounts` and `/run/ariel/system-disk` (`/mnt/usb7` when its source is a partition of the system disk, else the first `/mnt/usbN` mounted exFAT or FAT, else "Plug in a USB drive to save the report", nothing written); the facts the notice lacks taken at the title's start (the id, the folder, where it ran from, the launcher log's length, the pid); the helper's stdout and stderr one pipe, its lines logged as `[report] ...`, the reason `usb-write`'s own line when there is one; Save while saving does nothing; Save after this notice's Saved does nothing (a second zip of the same end would only fill the 20 kept), after a failure or no drive it tries again; Close while saving leaves the helper to finish, its end then a toast; Save on a newer notice while an older save runs says "A report is still being saved"; a save past 60 s (a budget of the caps, deflate and a slow stick, about 35 s, with a margin; not measured on the board) is sent SIGTERM, then SIGKILL 20 s later, and fails "timed out after 60 s"; at the launcher's exit SIGTERM to its pid only, with the copy's budget, both helpers waited for against one deadline and one SIGKILL window (3.0 s at most for both); the log under Details cut so it ends above the hint row (after the review of step 4b, PASS with should-fix items, all fixed). `shell/report_run_test` 17 checks, 17 controls each seen failing its own check (the real `ariel_report` among them, saving under a fake root's `mnt/usb7/ARIEL-REPORTS`); `ui_layout_test` 31 judges Edge's two rows as the launcher's rows 0 and 2 (Details and the log one row step lower) and the status line by the layout's rule (control `notice-no-status`), 110/110 controls; `make -C shell check` passes (`D:/BC-250/check-timing/er4b-shell-check.log`). The image rebuilt and the whole QEMU test rerun: 248 PASS, 0 failures, judgement 26 unchanged (it calls `ariel_report` directly: QEMU has no GPU, so the launcher's Save path is not exercised there); selftest 0 failures. Not judged: the toast after a closed notice. Step 5 passed on the board 2026-12-19 (image of the same day, ARIEL-GAMES on the pendrive): a title copied by the PC stopped with AR-203 (a missing register-defaults table); the author chose Save report with the pad; the launcher logged `[report] Save: ... /mnt/usb7/ARIEL-REPORTS (usb7, ARIEL-GAMES), title id <title id>, log offset 13281, pid 761`; Windows found `ARIEL-REPORTS\AR-203_<title id>_<UTC>.zip` (37675 bytes) on the drive. Read on the PC with Python's `zipfile`: `testzip` clean; `report.txt`, `run.log` (the launcher log from the run's start), `init.log`, `kernel.log`, `system.txt`, in one folder named like the zip; no `stop/` (no GPU stop dump for that pid); `report.txt` names the code, the trap line, the title id, name, version and content id, where it ran from and the image commit; no IPv4 address, MAC or SSH key left in any file. Not measured: the time a save takes (the 60 s limit is still the estimate). The UI track's drawing of the row and the status line landed on `main` (2026-12-19, review PASS); the board owed.

## Why

The author, 2026-12-18, before the first public release (the live USB disk of
`sdk/PROPOSAL-ssd-install.md` is the release's format): users need a way to share logs and
report errors. The author's choice: a third option on the error screen, beside Close and
Details, that **saves** the report as a zip on the games partition (`ARIEL-GAMES`), in a folder
of a fixed name, so a user takes the pendrive to a PC and attaches the file to a report. The
report carries enough to fix the error: a missing import, an Ariel fault, a GPU stop.

The PS5's model: an error code on the screen and a crash report the system keeps and sends to
Sony with the user's consent (level 3, Sony support; `docs/PS5-ALIGNMENT.md` has no row yet).
Ariel has no server, so the user carries the file; the code and the report's content follow the
console's model.

## Facts

| Fact | Level, source |
|---|---|
| The error screen holds `struct home_notice`: `title`, `code` ("AR-201"), `summary`, `subject`, `detail[768]`; its options are `NOTE_CLOSE` and `NOTE_DETAILS` (`NOTE_HIDE` when open) | 1, `shell/launcher/home.h:43-52` |
| The two rows are fixed in `notice_scene()` (`const char *rows[2]`); focus is `note_focus` 0 or 1; Confirm / Back in `launcher.c` | 1, `shell/launcher/home.h:3229-3253`, `shell/launcher/launcher.c:3115-3119, 3212-3224` |
| The failure reaches the launcher as one record on the pipe `ARIEL_END_FD`: "AR-<code>" TAB subject TAB detail, at most 768 bytes; without a record, AR-303 (signal) or AR-304 (nonzero exit) | 1, `sdk/include/ariel/title_end.h:13-30`, `shell/launcher/title.h:122-222, 270-289` |
| The notice does not hold the title id or any log position; the launcher knows the id (`titles[run_i].id`) and the child's pid | 1, `shell/launcher/home.h:35`, `title.h` |
| "Missing instruction" on the screen is a missing import: `[trap] the title called <lib>:<nid> <name> from <place>; nothing provides it yet`, AR-201 (AR-202 a data import). Shaders are not translated, so there is no missing-shader-instruction class; a refused shader is AR-203 | 1, `system/libs/trap.c:365, 394`, `system/libs/agc_shader.c:10, 113-121`, `docs/ERROR-CODES.md` |
| A CPU fault: `[fault] SIGSEGV at <module+offset>, address ..., in <thread>`, AR-301 | 1, `system/libs/trap.c:403` |
| A GPU stop (a fence not signalled in 2 s, a cancelled submission): an `[agcdriver]` line and a stop dump in `/system_data/priv/ariel/stop-dumps/<pid>-<UTC>/` (`stop.txt`, `dcb-*.bin`, `dcb-*.txt`), at most 16 MiB and 2.5 s | 1, `system/libs/agc_submit.c:2338-2353, 2991-3002`, `system/libs/agc_dump.c:339-357, 414-417, 1358` |
| A run's lines (ariel-run's, the title's, the launcher's `[title] ... AR-...`) go to `/run/ariel/launcher.log` through ariel-logd, rotated to `.1` at 32 MiB; ariel-run's first line names the image and its own build | 1, `os/logd/ariel-logd.c:7-10`, `shell/titles.conf:10`, `system/loader/ariel_run.c:1180-1183`, `launcher.c:2046-2050` |
| `/run/ariel/init.log` (init and scripts), `ARIEL/boot.log` on the ESP (init.log plus the kernel log), `ARIEL-REPORT:` lines (kernel, memory, VRAM, ppfeaturemask, disks); the image's commit in `/etc/arielos-commit` | 1, `bringup:42-50, 288-314`, `os/br2-external/board/arielos/commit-stamp.sh:11-21`; the scripts under `os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/` |
| zlib is in the image and the launcher links it (inflate only today); no zip writer exists in the repository; no Python on the image | 1, `os/br2-external/configs/arielos_defconfig:75-76`, `ariel-launcher.mk:25`, `shell/launcher/png.h:36` |
| A drive is written only between `usb-write <N> begin` and `end` (remount rw, then sync, remount ro, the dirty bit checked); one session at a time; an owner counts as alive only if its `comm` is `ariel_copy`, so any other writer's session would be taken over | 1, `usr/lib/arielos/usb-write:101-170` (the line 111 check), `shell/ariel_copy.c:165-191, 385-435` |
| `ARIEL-GAMES` is the system disk's games partition, mounted read only at `/mnt/usb7`; on the author's Windows PC it is the one partition with a drive letter (B0, 2026-12-18) | 1, `os/README/storage/games-and-live-disk.md` "The live disk's games partition"; `TODO/part1-phase6-image.md` |
| Private data in those logs: the board's IP address (`network ok`, `ARIEL-LEASE:`), the default login's password line, `dropbearkey`'s output (host key fingerprint), folder paths of drives; the kernel log likely holds MAC addresses and USB serial numbers (not checked: no sample outside `captures/`) | 1, `bringup:377, 386, 409`, `usr/share/udhcpc/default.script.d/ariel-lease:9`, `launcher.c:1729-1731` |

## Options

### 1. Who writes the zip

- **1A (recommended).** A small program, `ariel_report` (C, links zlib), started by the launcher
  when Save is chosen; the launcher keeps drawing and shows "Saving", then the result.
  `usb-write` accepts `ariel_report` as a live owner beside `ariel_copy`. A crash of the writer
  never takes the launcher with it, and it runs the same from SSH for a test.
- 1B. Inside the launcher. Simpler to call, but the launcher blocks or needs a thread, and a
  fault while reading a large log stops the system UI.

### 2. The zip format

- **2A (recommended).** Deflate through zlib (`deflateInit2` with raw deflate, `crc32`), a plain
  zip writer (local headers, central directory, no Zip64: the report is capped far below 4 GiB).
  Windows' Explorer opens it; logs compress well.
- 2B. Stored (no compression): less code, larger files.

### 3. What the report holds

A folder inside the zip, one file each:

| File | Content | Cap |
|---|---|---|
| `report.txt` | the code, summary, subject and detail as on the screen; the title id, name, version and content id from its `param.json`; the image commit, ariel-run's build, the board's uptime, the UTC time; where the title ran from (`/user/app`, `/mnt/ext1`, `/mnt/usbN`) | small |
| `run.log` | the run's own part of `launcher.log`: from the launcher's start line for that run to its end line (the launcher keeps the log offset when it starts the title) | last 8 MiB |
| `init.log`, `kernel.log` | `/run/ariel/init.log`; `dmesg` | last 1 MiB each |
| `system.txt` | the `ARIEL-REPORT:` lines, `/proc/meminfo`, the GPU clock and temperature read at save time, the mounts, the input devices (`/proc/bus/input/devices`: names, ids and drivers; a pad the SDK refused is how a new pad's table is written) | small |
| `stop/` | the run's stop dump, when one exists (found by the child's pid): see point 4 | 16 MiB (its own cap) |

**Never in the report:** game files, `eboot.bin`, saves, shader code (the rule of `CLAUDE.md`,
"Limits that never move"). The privacy pass (point 5) runs on every text file.

### 4. The stop dump's command buffers

- **4A (recommended).** `stop.txt` and the decoded `dcb-*.txt` only, no `dcb-*.bin`. The text is
  Ariel's own reading of the packets (opcodes, registers, addresses) and is what a GPU stop is
  diagnosed from; the binaries are the title's own command buffers, closer to the title's data.
  To check in step 1: whether `dcb-*.txt` quotes shader code bytes; if it does, those lines are
  dropped.
- 4B. The whole stop dump. Complete, but the user publishes the title's command buffers.
- 4C. No stop dump. Safe, but a GPU stop cannot be diagnosed from the report.

### 5. Privacy

- **5A (recommended).** One pass over every text file before it is written: IPv4 and IPv6
  addresses, MAC addresses (`xx:xx:xx:xx:xx:xx`, and the input devices' `Uniq=`), USB serial
  numbers (`SerialNumber:`), the default login's password line and `dropbearkey`'s output, each
  replaced by a fixed marker (`<ip>`, `<mac>`, `<serial>`, `<removed>`). A host test with a
  sample of each and a control that disables each rule.
- 5B. Show the report on screen before it is saved. More honest for the user, but a long text
  screen for every save; 5A keeps one press.

### 6. Where it is saved

- **6A (recommended).** `ARIEL-GAMES` (`/mnt/usb7`) in the folder `ARIEL-REPORTS`, the file
  `AR-<code>_<titleId>_<UTC yyyymmdd-hhmmss>.zip` (one name a user can read in Explorer). At most
  20 reports: the oldest is deleted first. The folder has no `eboot.bin`, so the launcher's scan
  never lists it. Without `ARIEL-GAMES` (an installed system, step 8 of the SSD plan, or a disk
  without the partition) the first writable USB drive (exFAT or FAT) gets the same folder; with
  none, the screen says "Plug in a USB drive to save the report" and nothing is written.
- 6B. The data partition, reached over SFTP. No PC-readable path for most users.

### 7. The screen

Main ships the option and its states (Save; Saving; "Saved to ARIEL-GAMES\ARIEL-REPORTS\<file>";
failed, with the reason); the UI track draws the row and the states (`DESIGN.md`). The order
proposed: Close, Save report, Details. No SDK header changes: the title id, the log offset and
the pid are the launcher's own.

## Steps (with 1A, 2A, 3, 4A, 5A, 6A)

1. `ariel_report` and its zip writer on the host: a report built from sample logs, read back by
   Python's `zipfile` and `unzip -t` (CRCs, names, sizes, the caps); controls: a wrong CRC, a
   central directory off by one, a cap ignored. The `dcb-*.txt` check of 4A.
2. The privacy pass: each rule with a sample and a control.
3. The image: `ariel_report` in the launcher's package, `usb-write` accepting it as an owner;
   QEMU judgement: a fake failed run, the save, the zip on `ARIEL-GAMES` read back on the host,
   the partition read only and clean after; control: the old owner check takes the session over.
4. The launcher: the third option and its states (CPU tests in `shell/`), then the UI track's
   drawing.
5. The board, with the author: a title that stops on a missing import, Save, the zip opened on
   the Windows PC.

## To decide

1. Who writes the zip: **1A** (a separate program) or 1B.
2. Zip compression: **2A** (deflate) or 2B.
3. The report's content of point 3, as listed, or changes.
4. The stop dump: **4A** (text only), 4B or 4C.
5. Privacy: **5A** (automatic removal) or 5B.
6. Where: **6A** (`ARIEL-GAMES\ARIEL-REPORTS`, 20 at most, a USB drive as fallback) or 6B.
7. The option's name and order on the screen: "Save report" between Close and Details.
