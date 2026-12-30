# The launcher and a drive that does not answer

How `ariel_launcher` keeps drawing and answering the pad whatever a storage device does. Part of
[the console shell](../README.md). Code: `launcher/slow_at.h`, `launcher/slow_io.h`.

## Why

On 2026-12-23 a USB disk stopped answering after a delete. The kernel gave each command 30 s
(`SD_TIMEOUT`, `drivers/scsi/sd.h`), reset the device and tried again, for minutes. The launcher's
only thread was in `newfstatat()` on that disk, in state D: no picture, no pad, no word. A call in
state D cannot be cancelled and its process cannot be killed until the device answers or is removed.

## The rule

1. The menu thread makes no file call that can reach `/mnt/usb<N>` or `/mnt/ext1`, also not through
   a link of `/user/app`, and takes no lock and joins no thread that may be waiting for one.
2. Such work is a job (`slow_job`) on a thread of its own, on its own copy of what it needs. The menu
   thread looks once a turn whether it ended. There is one job at a time for each task.
3. The code that makes the calls says `slow_at(path)` before them. That names the storage the thread
   may wait for, and refuses one that does not answer. Outside a job it does nothing, so `ariel_copy`
   and the tests share the code.
4. What the menu thread needs to know of a path is read from its text, or from the text of the link
   in `/user/app` (console storage).

Console storage is not covered: the launcher itself, its record and its settings live there.

## Not answering

- A call that has not returned after 15 s (`SLOW_LIMIT_NS`) makes its storage "not answering". Why 15 s:
  a sleeping hard disk needs 5 to 10 s to spin up and must not be taken for a dead one, and the kernel's
  first reset comes at 30 s. A drive that passes it costs the user something: the start or the answer
  given meanwhile is refused and must be given again. No file is lost by it.
- The job is left behind. It frees itself when its call returns, and nothing it found is used.
- Also asked, by a probe: a storage where a call ended with an error, and the drives of an
  `ariel_copy` or `ariel_report` that has said nothing for 15 s.
- While the state lasts, one probe reads the storage's folder and 4 KiB of its device past the cache
  (`O_DIRECT`), again every 5 s. The state ends when it succeeds and no thread left behind there still
  waits: the first block may answer while the read that hung goes on hanging.
- **A drive that comes and goes.** Silent again within 10 min of the state's last end is the same
  episode: no second pop-up, and before the state ends its probes must succeed for 15 s, then for twice
  as long each time, 5 min at most. A new mount begins anew.
- `/proc/self/mountinfo` touches no drive. A storage removed or mounted again ends the state at once,
  gets a new number (`slow_store.gen`), and the jobs that were in it are left behind: no result of
  one drive is used for the next one in its slot.

At most one thread of each task and one probe wait for a silent storage, however often it comes and goes.

**The storage's name** (`slow_key`) comes from the path's text. Links are followed by their text, also
relative ones and a link to a link (16 at most), but only those in the library's folder, `/user`,
`/data`, `/system_data` and `/mnt/ariel` are read. A folder on a storage with no name here (a link in
`/` or `/mnt`, a file system mounted by hand) still has the 15 s limit for a start, a question and an
answer, and is called "its storage"; at most 4 threads are left behind there.

## What the user sees while a drive is waited for

- **After Play**: the launch screen, its loading bar's segment moving, until the drive answers (then the
  title starts) or for 15 s (then Home, and a pop-up: "<title> cannot start: USB drive 1 is not
  answering"). Back does nothing there, as before.
- **After an answer to Delete, Move or Copy**: from 0.5 s on, the page and Storage's list say "Waiting
  for USB drive 1", chip "Waiting" (a delete's page has no bar and no chip). Cancel ends it, and Back
  and the rest of the menu work. Past 15 s: a pop-up, nothing was started.
- **Another title chosen while one is open**: the launch screen with the moving segment while the open one
  closes. If a drive does not let it go, Home and "<title> is still closing: a drive is not answering".

## What the launcher does then

| Part | While a storage does not answer | Afterwards |
|---|---|---|
| Library, registration (`lib_look.h`) | its titles stay listed as they were read, with their cards; its registrations stay (an error is not "the folder is gone") | its folders scanned and the library read again |
| Start of a title (`place_look.h`) | refused, with a pop-up. A start first reads 4 KiB of `eboot.bin` past the cache while the launch screen fades in, so a drive that just stopped is found before the title has the screen | |
| Options, Information, a question | the actions are off, "Not answering"; the size is not counted | counted |
| An answer to Delete, Move, Copy | the folder is looked at on a job first; nothing starts, a pop-up says so | |
| Storage (`drive_space.h`) | the row says "Not answering", or "Busy, not answering" while `ariel_copy` works there | the room again |
| The page and list of a run | "USB drive 1 is not answering": not said to be finished or failed | the run's own end |
| Damaged titles, pictures | what was listed stays; no picture | read again |
| Save report | refused, with the reason | |
| A title that does not end | 1 s after its `SIGKILL` the launcher shows Home. The title stays there, closing, and no other one starts | it ends |

## A helper that is stuck

- `ariel_copy` holds `/user/app/.copy.lock` (`flock`, closed on exec) until it exits. It waits for
  `usb-write <N> end`, whose `mount -o remount,ro` waits for the drive. So the lock is held as long as
  the drive neither answers nor is pulled, and no other copy, move or delete can start.
- Pulled: `usb-mount` detaches the mount, the remount ends, `usb-write` says "the drive is gone" and
  exits 1, `ariel_copy` ends "io 0 usb-write end", and the launcher shows that end.
- The launcher stopped meanwhile: `ariel_copy` gets `SIGTERM`, then `SIGKILL`. Its lock goes with it.
  `usb-write` can stay in state D as an orphan, with its record in `/run/ariel/usb-write`.
- The next start's sweep takes the lock. If the old `ariel_copy` is itself in state D, the sweep ends
  "busy" and runs at a later start.
- The next `usb-write begin` finds a record whose owner is gone. It closes that drive first, for 10 s
  at most, then sets its record aside and goes on with another drive. The stuck drive itself is
  refused until it is read only or gone. The late `end` of that drive removes its own record only: the
  record is compared and removed under one lock (`flock`, `/run/ariel/usb-write.lock`), never held
  while a drive is waited for.
- `ariel_copy`, `usb-write` and `ext1-write` (the internal SSD's window) do not call `sync(2)`, which
  waits for every drive. `ext1-write` calls `sync -f`, `syncfs(2)` of the SSD alone (busybox
  `CONFIG_FEATURE_SYNC_FANCY`, `os/br2-external/board/arielos/busybox.fragment`). Nothing needed the wider
  one: what the copy writes on console storage it writes with `fsync`.

## Restart and power off (`os/init/init.c`)

The launcher gets 5 s after `SIGTERM`, then `SIGKILL` and 2 s. Then:

1. Console storage (`/data`, `/system_data`, `/user`, `/mnt/ariel`) is written back with `syncfs(2)`, 30 s
   at most, before anything that a drive can hold up.
2. The drives and the internal SSD are unmounted together, each in a child, 30 s at most.
3. Console storage is unmounted. `umount(2)` writes a file system back only with its last mount, and
   `reboot(2)` writes nothing, so one that stays (`EBUSY`: an SSH session or a program holds a file open)
   is written back again.
4. If a drive was left, `reboot(2)` runs in a child for 20 s, since the kernel's own device shutdown may
   wait for the drive. Then `/proc/sysrq-trigger` `b` restarts the board without it. A power off then ends
   as a restart.

The worst case is about one minute, half a minute more if console storage itself does not answer.
`reboot` and `poweroff` typed over SSH are busybox's: they call `sync` before they ask PID 1, so with a
stuck drive they wait for it. `kill -TERM 1` (restart) and `kill -USR2 1` (power off) do not.

## Not covered

- A title that is running and reads a silent drive waits as before; only leaving it is covered.
- Console storage on the same USB stick as `ARIEL-GAMES`: if the stick stops, so does the launcher.
- `reboot` and `poweroff` over SSH, and `ariel-update --reboot`: above.
- The library's walk on a file system mounted by hand under a console folder has no limit: new titles
  are not found until it answers. The menu goes on.

## The calls the menu thread made (commit of 2026-12-23, `launcher/launcher.c`)

| Where | What for | Now |
|---|---|---|
| 389 `library_load`, from 614 and 3186 | each title's files, its cards | `lib_look.h` |
| 597, 619, 3194 | the library's signature, folders that moved | `lib_look.h` |
| 585, 2648, 3182, 3755, 3813, 3823, 4411 | scans of the game folders, folder watches | `lib_look.h` |
| 758 `storage_refresh`, once a second and at seven places | `statvfs` of the drives, `stat` of each title | `drive_space.h`, the link's text |
| 1465 `quest_turn` | an open question's folder | `place_look.h` |
| 1513, 1515, 1540 `copy_begin` | an answer's folder and target | `place_look.h`, `slow_store.gen` |
| 1574 `copy_wait_go` | the same, before the start | the same |
| 1179 `report_src_take` | where a title ran from | the start's `place_look.h` |
| 2081 `dialog_begin` | the title id of its saves | the start's `place_look.h` |
| 3235 `--auto` | which title a path is | the library's own places |
| 4847 `backdrop_stop` | joins the pictures' threads | waits 1.5 s at most |
| 2648, 2829 | wait for a killed title's end | 1 s after `SIGKILL` |

## Checks

- `slow_drive_test`: the launcher's functions in its loop's order while a drive's calls block for real
  (a seccomp user notification holds them), answer late or end with EIO. It judges the longest turn
  (33 ms at most), that the menu thread makes no call on a drive, that each job names the storage it is
  in, and what is listed, said and used: also of a drive that comes and goes, of links and of a storage
  with no name. It also judges that a delete waiting for its drive can be cancelled, and that the 15 s are more
  than a disk's spin-up. Each test has a control.
- `ui_layout_test`: the launch screen's segment while it waits.
- `menu_calls.py`: the table below against the source; its controls put a call back.
- `os/image/usb-write-test.sh`, `os/init/in_time_test.c`: the bounded waits and the late `end`.
- `os/image/stuck-drive-test.sh` (QEMU, judgement 27 of the boot test): a restart with `/user` busy, with and
  without a stuck USB drive, keeps a file written with no `fsync`; `ext1-write end` beside a stuck drive.
- Not run by a test: `launcher.c`'s own loop (it needs the screen), and a real drive in state D.

## Every function with file calls, locks or waits for a process (151)

`menu_calls.py --list` prints it. 49 run on a job (two also when a title starts, `title_exe.h`), 43 on console storage or system files, 7 only at
the start, 10 only by the tests. 33 take a lock (`pthread_mutex_lock`): none is held during a call that
can reach a drive. 9 look whether a process ended: each `waitpid` has `WNOHANG` (one without is listed as
`waitpid_waits`; there is one, on a job, after `SIGKILL`).

| File | Function | Calls | Why it may |
|---|---|---|---|
| `about.h` | `about_first_line` | `fopen` | menu, console or system files: the image's licence list |
| `about.h` | `about_data_read_at` | `fopen` | menu, console or system files: the image's licence list |
| `about_draw.h` | `about_text_sync` | `fopen` | menu, console or system files: the image's licence texts |
| `appdb.h` | `appdb_own` | `access chown` | menu, console or system files: `/system_data/priv/mms/app.db` |
| `appdb.h` | `appdb_open_one` | `stat` | menu, console or system files: `/system_data/priv/mms/app.db` |
| `appdb.h` | `appdb_open_` | `chown mkdir` | menu, console or system files: `/system_data/priv/mms/app.db` |
| `appdb.h` | `appdb_rename` | `rename` | menu, console or system files: `/system_data/priv/mms/app.db` |
| `appdb.h` | `appdb_import_` | `fopen stat (3)` | menu, console or system files: `/system_data/priv/mms/app.db` |
| `backdrop.h` | `backdrop_load` | `lib_read` | a job: a title's `pic0.png` |
| `backdrop.h` | `back_copy_read_into` | `fopen` | a job: the pictures' copies, console storage |
| `backdrop.h` | `back_copy_write_as` | `chown fopen mkdir rename unlink (6)` | a job: the same |
| `backdrop.h` | `backdrop_get` | `backdrop_load stat (3)` | a job: the same |
| `backdrop.h` | `back_on_mount` | `readlink` | menu, console or system files: the link's text in `/user/app` |
| `backdrop.h` | `backdrop_main` | `backdrop_get pthread_mutex_lock (4)` | a job: the pictures' two threads |
| `backdrop.h` | `backdrop_turn` | `pthread_mutex_lock (2)` | menu, a short lock: the pictures' list in memory; their threads let it go before they read or write a file |
| `backdrop.h` | `backdrop_want` | `pthread_mutex_lock` | menu, a short lock: the pictures' list in memory; their threads let it go before they read or write a file |
| `backdrop.h` | `backdrop_hold` | `pthread_mutex_lock` | menu, a short lock: the pictures' list in memory; their threads let it go before they read or write a file |
| `backdrop.h` | `backdrop_take` | `pthread_mutex_lock (2)` | menu, a short lock: the pictures' list in memory; their threads let it go before they read or write a file |
| `backdrop.h` | `backdrop_stop` | `pthread_mutex_lock` | menu, a short lock: the pictures' list in memory; their threads let it go before they read or write a file |
| `copy_nested.h` | `copy_quest_step` | `copy_place_of` | the tests only: only with the control `COPY_WCTL_QUEST_OPEN` |
| `copy_nested.h` | `copy_quest_turn` | `copy_place_of` | the tests only: the launcher gives `copy_quest_step` what `place_look.h` found |
| `copy_nested.h` | `copy_quest_same` | `copy_place_of` | the tests only: the same, `copy_quest_is` |
| `copy_nested.h` | `copy_nest_reap` | `waitpid` | menu, never waits: `WNOHANG` |
| `copy_run.h` | `copy_start_is` | `access open` | menu, console or system files: `ariel_copy`'s program |
| `copy_run.h` | `copy_poll` | `waitpid` | menu, never waits: `WNOHANG` |
| `copy_run.h` | `copy_shutdown_finish` | `waitpid` | menu, never waits: `WNOHANG` |
| `copy_wait.h` | `copy_target_mount` | `copy_mount_of` | the tests only: the launcher compares `slow_store.gen` |
| `copy_wait.h` | `copy_ask_check` | `copy_place_of copy_target_mount` | the tests only: the launcher calls `copy_wait_check` with what `place_look.h` found |
| `copy_wait.h` | `copy_log_add` | `mkdir open rename unlink (7)` | menu, console or system files: `copy.log`, on its own thread |
| `copy_wait.h` | `copy_log_thread` | `pthread_mutex_lock (2)` | menu, a short lock: the lines of `copy.log` still to write; their thread lets it go before it writes |
| `copy_wait.h` | `copy_log_post` | `pthread_mutex_lock` | menu, a short lock: the lines of `copy.log` still to write; their thread lets it go before it writes |
| `copy_wait.h` | `copy_log_flush` | `pthread_mutex_lock` | menu, a short lock: the lines of `copy.log` still to write; their thread lets it go before it writes |
| `damaged.h` | `dmg_param` | `lib_read` | a job: the damaged titles' walk |
| `damaged.h` | `dmg_is` | `lstat` | a job: the damaged titles' walk |
| `damaged.h` | `dmg_why` | `reg_is_file (2)` | a job: the damaged titles' walk |
| `damaged.h` | `dmg_one` | `copy_place_of lstat realpath (4)` | a job: the damaged titles' walk |
| `damaged.h` | `dmg_below` | `dmg_below dmg_one lstat realpath` | a job: the damaged titles' walk |
| `damaged.h` | `dmg_walk` | `dmg_below dmg_one realpath stat (5)` | a job: the damaged titles' walk |
| `damaged.h` | `dmg_run` | `dmg_walk` | a job: the damaged titles' walk |
| `dirsize.h` | `dirsize_walk_until` | `nftw realpath` | a job: a title's size |
| `dirsize.h` | `dirsize_walk` | `dirsize_walk_until` | menu, the start: `--dump` only |
| `dirsize.h` | `dirsize_run` | `dirsize_walk_until` | a job: a title's size |
| `drive_space.h` | `space_run` | `statvfs` | a job: the room on each drive |
| `drive_space.h` | `space_facts_now` | `fopen` | menu, console or system files: `/proc/mounts` |
| `hud_live.h` | `hud_read_mc` | `open` | menu, console or system files: sysfs |
| `hud_live.h` | `hud_live_machine_read` | `pthread_mutex_lock` | menu, a short lock: state in memory; the HUD's thread lets it go before it draws |
| `hud_live.h` | `hud_live_osk_set` | `pthread_mutex_lock` | menu, a short lock: state in memory; the HUD's thread lets it go before it draws |
| `hud_live.h` | `hud_live_osk_move` | `pthread_mutex_lock` | menu, a short lock: state in memory; the HUD's thread lets it go before it draws |
| `hud_live.h` | `hud_live_msg_set` | `pthread_mutex_lock` | menu, a short lock: state in memory; the HUD's thread lets it go before it draws |
| `hud_live.h` | `hud_live_save_infos` | `pthread_mutex_lock` | menu, a short lock: state in memory; the HUD's thread lets it go before it draws |
| `hud_live.h` | `hud_live_menu_set` | `pthread_mutex_lock` | menu, a short lock: state in memory; the HUD's thread lets it go before it draws |
| `hud_live.h` | `hud_live_nb_set` | `pthread_mutex_lock` | menu, a short lock: state in memory; the HUD's thread lets it go before it draws |
| `hud_live.h` | `hud_live_menu_turn` | `pthread_mutex_lock` | menu, a short lock: state in memory; the HUD's thread lets it go before it draws |
| `hud_live.h` | `hud_live_stop` | `pthread_join` | menu, console or system files: joins the HUD's thread, which reads sysfs and memory |
| `hud_opacity.h` | `uset_load` | `stat` | menu, console or system files: `/user/home` settings |
| `hud_opacity.h` | `uset_save` | `mkdir (2)` | menu, console or system files: `/user/home` settings |
| `launcher.c` | `gclk_reaped` | `pthread_mutex_lock` | menu, a short lock: the clock's and the temperature's files (sysfs) |
| `launcher.c` | `gclk_watcher` | `pthread_mutex_lock` | menu, a short lock: the clock's and the temperature's files (sysfs) |
| `launcher.c` | `load_titles` | `fopen` | menu, the start: `titles.conf` |
| `launcher.c` | `copy_prog` | `readlink` | menu, console or system files: `/proc/self/exe` |
| `launcher.c` | `read_all` | `fopen` | menu, the start: the fonts |
| `launcher.c` | `title_start` | `pthread_mutex_lock (2)` | menu, a short lock: the clock's and the temperature's files (sysfs) |
| `launcher.c` | `main` | `backdrop_load dirsize_walk fopen realpath stat (8)` | menu, the start: the root, `--auto`'s path, `--dump`'s sizes and picture, all before the loop |
| `lib_look.h` | `lib_look_run` | `lib_scan_keep lib_signature_keep place_moved reg_scan reg_scan_root reg_watch_drain reg_watch_sync` | a job: the scans, the library, the watches |
| `library.h` | `lib_read` | `open stat` | a job: a title's files, in `lib_look.h`'s job |
| `library.h` | `lib_load_cover` | `lib_read` | a job: a title's files, in `lib_look.h`'s job |
| `library.h` | `lib_is_file` | `stat` | a job: a title's files, in `lib_look.h`'s job |
| `library.h` | `lib_scan_keep` | `copy_place_of lib_file_at lib_load_cover lib_read opendir (7)` | a job: a title's files, in `lib_look.h`'s job |
| `library.h` | `lib_scan` | `lib_scan_keep` | the tests only: `lib_scan_keep` with nothing kept |
| `library.h` | `lib_signature_keep` | `opendir stat` | a job: a title's files, in `lib_look.h`'s job |
| `library.h` | `lib_signature` | `lib_signature_keep` | the tests only: the same |
| `on_screen.h` | `on_screen_say` | `fopen rename unlink` | menu, console or system files: the word to PID 1 in `/run/ariel`, once |
| `overlay_probe.h` | `probe_crc` | `fopen open` | menu, console or system files: debugfs, `--overlay-probe` only |
| `overlay_probe.h` | `probe_hud_stop` | `pthread_join` | menu, console or system files: debugfs, `--overlay-probe` only |
| `pad_ctl.h` | `ariel_pad_inject_begin` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `ariel_pad_inject_active` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `ariel_pad_inject_set` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `ariel_pad_inject_get` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `ariel_pad_inject_seen` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `ariel_pad_reads` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pad_ctl_read` | `pthread_mutex_lock (2)` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pad_ctl_read_state` | `pthread_mutex_lock (2)` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pad_ctl_system_buttons` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pc_ops_status` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pad_ctl_overlay_drawing` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pc_frame_writer` | `open pthread_mutex_lock (4)` | menu, console or system files: `/run/ariel`, `--pad-control` only |
| `pad_ctl.h` | `pc_ops_frame_ask` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pc_ops_frame_poll` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pad_ctl_frame_copy` | `pthread_mutex_lock` | menu, a short lock: state in memory, `--pad-control` only; the frame's file is written without it |
| `pad_ctl.h` | `pad_ctl_turn` | `access pthread_mutex_lock` | menu, console or system files: `/run/ariel`, `--pad-control` only |
| `pkg_list.h` | `pkg_folder_run` | `fstatat open` | a job: the folder of one source of the Package Installer, after `slow_at` |
| `pkg_list.h` | `pkg_look_run` | `open` | a job: one package looked at, after `slow_at` |
| `pkg_look.h` | `pkg_ask_check` | `open waitpid_waits` | a job: the same, `pkg-check` in a child; waited for after its end or its `SIGKILL` (10 s at most) |
| `pkg_place.h` | `pkg_loc_save` | `mkdir open (3)` | menu, console or system files: the setting's file, when the person sets it |
| `pkg_place.h` | `pkg_loc_sector` | `open` | a job: the Installation Location's look, a volume's first sector |
| `pkg_place.h` | `pkg_loc_usb` | `copy_mount_of stat statfs` | a job: the same, a USB drive |
| `pkg_place.h` | `pkg_loc_console` | `fopen realpath statvfs` | a job: the same, console storage |
| `pkg_place.h` | `pkg_loc_run` | `access copy_mount_of statfs` | a job: the same, every storage mounted |
| `place.h` | `copy_place_of` | `copy_mount_of realpath stat statfs` | a job: a folder's place |
| `place.h` | `place_moved` | `copy_place_of` | a job: a folder's place |
| `place_look.h` | `place_job_run` | `ariel_title_id_dir copy_place_of open` | a job: an open question's, its answer's, a start's folder |
| `played.h` | `played_load` | `fopen` | menu, console or system files: the old record of plays |
| `played.h` | `played_save` | `chown fopen mkdir rename unlink (6)` | menu, console or system files: the old record of plays |
| `power.h` | `power_guard` | `access readlink` | menu, console or system files: `/etc`, `/proc/1` |
| `register.h` | `reg_is_file` | `stat` | a job: the registrations and the folder watches |
| `register.h` | `reg_config_ctl` | `fopen reg_is_file (4)` | menu, the start: `/data/shadowmount`, console storage |
| `register.h` | `reg_app` | `fopen reg_is_file (3)` | a job: the registrations and the folder watches |
| `register.h` | `reg_one` | `chown lchown lstat mkdir readlink reg_app stat symlink` | a job: the registrations and the folder watches |
| `register.h` | `reg_prune` | `lstat opendir readlink reg_is_file unlink` | a job: the registrations and the folder watches |
| `register.h` | `reg_scan_root_only` | `reg_app reg_one (3)` | a job: the registrations and the folder watches |
| `register.h` | `reg_scan_root` | `reg_prune reg_scan_root_only` | a job: the registrations and the folder watches |
| `register.h` | `reg_scan` | `reg_one reg_prune reg_scan_root_only` | a job: the registrations and the folder watches |
| `register.h` | `reg_is_dir` | `stat` | a job: the registrations and the folder watches |
| `register.h` | `reg_watch_add` | `inotify_add_watch` | a job: the registrations and the folder watches |
| `register.h` | `reg_watch_tree` | `reg_is_dir` | a job: the registrations and the folder watches |
| `register.h` | `reg_watch_sync` | `reg_is_dir (2)` | a job: the registrations and the folder watches |
| `register.h` | `reg_watch_drain` | `reg_is_dir reg_watch_sync` | a job: the registrations and the folder watches |
| `register.h` | `reg_live_init` | `reg_watch_sync` | the tests only: `reg_live_open`, then the job's first sync |
| `register.h` | `reg_live_step` | `reg_scan reg_scan_root reg_watch_drain reg_watch_sync` | the tests only: `look_turn` and the job |
| `report_run.h` | `report_target_of` | `fopen (2)` | menu, console or system files: `/proc/mounts` and the slot files in `/run/ariel/usb` |
| `report_run.h` | `report_log_offset_of` | `stat` | menu, console or system files: the launcher's log in `/run/ariel` |
| `report_run.h` | `report_start` | `access open` | menu, console or system files: `ariel_report`'s program |
| `report_run.h` | `report_poll` | `waitpid` | menu, never waits: `WNOHANG` |
| `report_run.h` | `report_shutdown_finish` | `waitpid` | menu, never waits: `WNOHANG` |
| `report_run.h` | `helpers_shutdown_finish` | `waitpid (2)` | menu, never waits: `WNOHANG` |
| `save_list.h` | `save_list_du_` | `lstat opendir stat` | menu, console or system files: the saves, `/user/home` |
| `save_list.h` | `save_list_read_` | `stat` | menu, console or system files: the saves, `/user/home` |
| `save_list.h` | `save_list_load` | `stat` | menu, console or system files: the saves, `/user/home` |
| `settings.h` | `sys_facts_read_console` | `fopen realpath statvfs` | menu, console or system files: the console's room and the system's files |
| `settings.h` | `sys_facts_read_os` | `fopen (2)` | menu, console or system files: the console's room and the system's files |
| `slow_at.h` | `slow_key` | `readlink` | menu, console or system files: the link's text in `/user/app` |
| `slow_at.h` | `slow_opendir` | `opendir` | a job: after `slow_at` |
| `slow_io.h` | `slow_probe_run` | `open opendir` | a job: a storage that does not answer, tried |
| `slow_io.h` | `slow_open` | `open` | menu, the start: `/proc/self/mountinfo`, read again on a change |
| `sound.h` | `sound_stop` | `pthread_join` | menu, console or system files: joins the sound's thread, which reads no file |
| `title.h` | `title_poll` | `waitpid` | menu, never waits: `WNOHANG` |
| `title_exe.h` | `title_exe_name` | `lstat stat` | a job: the library, the registration, a place's look, the damaged titles; menu, when a title starts or did not: `title_image.h` |
| `title_exe.h` | `title_magic` | `open` | the same: a file kept whole, its first bytes |
| `title_image.h` | `title_image_run` | `open waitpid` | menu, 10 s at most, when a title kept as one file starts or ends: `/dev/null` in the child; `WNOHANG`, then `image-mount` is left behind |
| `title_image.h` | `title_image_up` | `access` | menu, console or system files: `/mnt/sandbox`, a mount left by a killed launcher |
| `title_options.h` | `title_opts_load` | `fopen` | menu, console or system files: `/user/home` settings |
| `title_options.h` | `topts_write` | `chown fopen mkdir rename unlink (6)` | menu, console or system files: the options' file and the titles' hashes, in `/system_data` |
| `update_run.h` | `upd_lock_of` | `faccessat open` | menu, console or system files: the folder `/run/ariel/update` (RAM), once at the start, once when an install failed after it began to write, then once a second only while it may still write; its `flock` (not in the script's list) has `LOCK_NB` |
| `update_run.h` | `upd_reap` | `waitpid` | menu, never waits: `WNOHANG` |
| `update_run.h` | `upd_auto_turn` | `access open` | menu, console or system files: `/run/ariel/update-checked`, once a second at most until the check at start. Not seen by the script, in `system/libs/update_state.h`: the record `update-returned` (console storage) is read, or removed, once before the loop (`update_begin`); after that it is written and removed only on a thread (`upd_said_thread`), which also takes its lock |
| `title_tune_look.h` | `tune_slurp` | `open` | a job: after `slow_at`; the menu, the start: the titles' hashes, in `/system_data` |
| `title_tune_look.h` | `tune_hash_of` | `open` | a job: after `slow_at`, before each MiB too |
| `title_tune_look.h` | `title_tune_open` | `realpath` | menu, the start: `ariel-run`'s own path, console storage |
| `usb_reg.h` | `usb_reg_step` | `reg_live_step` | the tests only: the same |
| `usb_state.h` | `usb_watch_set` | `inotify_add_watch (2)` | menu, console or system files: `/run/ariel/usb` |
| `usb_state.h` | `usb_file_read` | `fopen` | menu, console or system files: the slot files in `/run/ariel/usb` |
