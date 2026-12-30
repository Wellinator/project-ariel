# Contract for the UI track: Debug Settings and the Package Installer

Status: **approved by the author, 2026-12-29** ("concordo": the five points of section 10 as recommended).
The decisions behind it: `sdk/PROPOSAL-pkg-install.md` and `docs/DECISIONS.md`. This document gives state, rules, texts and
examples. **It has no layout**: the drawing, the motion and the final place of every item are the UI track's (`DESIGN.md`).

Names, sizes and titles in the examples are invented.

## What exists and what does not

| Part | State on 2026-12-29 |
|---|---|
| Opening a package, its files, its kind, its verdict (`system/libs/pkg_*.c`) | done, reviewed; read on the board |
| `ariel_copy install <file> <storage>` for an exFAT image | done, reviewed; never run on the board |
| The same for a `.pkg` | done, reviewed; never run on the board |
| The mount when the title starts | done, reviewed; needs an image with FUSE; never run on the board |
| The list, `launcher/pkg_list.h` | written, reviewed and corrected, tested on the PC; in the launcher |
| The queue, `launcher/pkg_queue.h` | written, reviewed, tested on the PC; in the launcher |
| The Installation Location setting, `launcher/pkg_place.h` | written, reviewed, tested on the PC; in the launcher |
| Deleting a package's file, `ariel_copy delete-package` and `pkg_queue_delete` | written, reviewed, tested on the PC; in the launcher; never run on the board |
| The three in the launcher, and the page's calls, `launcher/pkg_wire.h` (section 9) | written, tested on the PC; not reviewed; no page calls it yet; never run on the board |
| Add-ons, then updates | after the first version |

## 1. The screens, as facts

1. **Settings > Debug Settings**: an item of its own in the first list, always visible, nothing to enable (5A). It holds
   **Game**, which holds **Package Installer**. No other entry: what else the PS5 has there is not known.
2. **Package Installer**: a source, the list of packages of that source, and the running job.
3. **Settings > Storage > Installation Location** (3A): where packages are installed.
4. **The library**: an installed title is a title like any other. Two differences: section 7.

## 2. The source

| Source | Folder | Shown when |
|---|---|---|
| USB drive `<N>` | the drive's root | the drive is mounted. One source per drive |
| Console storage | `/data/pkg` | always; the folder may be missing: then the list is empty |

Subfolders are not searched. Files taken: `*.pkg` and `*.exfat`, in any case. **The extension only finds the file**; what it is comes from its
contents. The source chosen last is kept while the page is open. A drive pulled takes its source and rows away at once.
A drive that stops answering keeps its rows, and the source says so (`not-answering`, as Storage does today). 256 files at most are listed; `more` says there are others.

## 3. A row

| Field | Values | Notes |
|---|---|---|
| `file` | the file's name | the row's identity, with its storage |
| `name` | the title's name, or the file's name | the file's when the metadata cannot be read |
| `title_id`, `version` | text, may be empty | |
| `icon` | a picture, or none | may arrive after the row; 256 px a side at most, as the list can hold 256 of them |
| `size` | bytes | of the file: what will be copied |
| `platform` | `ps5`, `ps4`, unknown | |
| `kind` | `base`, `update`, `add-on`, `disk-image`, unknown | |
| `state` | `reading`, `ready`, `refused`, `installed`, `queued`, `installing` | below |
| `reason` | section 6 | only with `refused` |
| `locked` | yes / no | yes only for `encrypted-store` and `encrypted-image`: **the padlock in the corner of the icon** |

- **Order**: by `name`, ignoring case; two equal names by `file`.
- **`reading`**: the file is there and has not been opened yet. The row shows the file's name. A package took 0.01 to 0.41 s to open on
  the board, from a USB hard disk, one after another, so rows fill in while the list is on screen. A row that moves when its name arrives must not move the focus to
  another package: the focus follows the file.
- **`refused`** rows stay in the list and can take the focus: choosing one gives the reason. They never start anything.
- **A row with `io`** was not read because of the drive or of time; it is looked at again when the page is opened again.
  A file whose entry on the drive is damaged, so that not even its size can be read, has no row; one that already had a row keeps it.
- **Changing the source** while a drive does not answer can leave the new source empty for up to 15 s: the list says `known` is false, which is not "no packages".
- **`unread`**: the source's folder, or every package in it, could not be read. The rows of before stay, and it is tried again by itself. With no rows: "The packages on this drive could not be read." (the text is new, after the author's approval of the others).
- **`installed`**: a base title whose id is already installed, in any version, on any storage. Choosing it gives the text of `already-installed`.
- **`ready` is not a promise that every byte is good**: the list opens the package and does not read it whole. Damage further in is found while it is copied.
- An **exFAT image** is not opened for the list (mounting is not done for a list): it is `ready` with its file's name, no icon, and what it is becomes
  known when it is installed (`not-a-title` is possible then).

## 4. Installation Location

- **Choices**: Console storage, each USB drive that can be written, the internal SSD when it is mounted. NTFS is never offered (read only).
- **Per choice**: its name (as Storage names it today), file system, free bytes, and `can`: `yes`, `read-only`, `not-answering`.
- **Default**: Console storage on an installed system; `ARIEL-GAMES` on a live disk (Console storage when the disk has none).
- **The drive that was chosen is not there**: state `missing`. The setting keeps it, and an install is refused with `location-missing`.
  Ariel never installs somewhere else by itself.
  Its name is then "The drive for installations" (approved with the previews, 2026-12-29: its old number may be another drive's by now).
  When the setting itself cannot be read, the location is `missing` too, named "The chosen location" (a new text), and no place is chosen in its stead.
- The drive is remembered by its volume, not by its USB number, which changes when it is plugged in again. Two connected drives with the same serial number: the one chosen stays while it is
  connected; after that it is `missing` until the person chooses again. Console storage and the internal SSD are remembered as places.
- The source and the location may be the same drive.
- The drive in a slot changed while its job runs: the title never goes to another drive; the job ends `location-missing`.
- Changing the setting affects the next jobs. A queued or running job keeps the location it was given.

## 5. Installing

1. The person chooses a `ready` row. What the UI needs for the question: the name, the size, the location and its free space. Whether a question is asked is
   the UI's; **a blind press must not start a copy of 100 GB**, as in Storage's questions.
2. The job enters the queue. **One runs at a time.** Others are `queued`, in the order they were chosen.
3. The job's states:

| State | Meaning | Fields | Cancel |
|---|---|---|---|
| `queued` | waits for the job before it | its place in the queue | yes: leaves the queue, nothing was written |
| `checking` | the package is opened, before anything is written | none: no share | yes |
| `installing` | copied, and each block checked as it passes | bytes done, bytes total | yes |
| `finishing` | the copy is opened again and put in its place | none: no share | no |
| `paused` | a title is running | the bytes, standing still | yes |
| `done` | in the library | the title | - |
| `cancelled` | nothing is left of it | - | - |
| `failed` | nothing is left of it | the reason, section 6 | - |

- **Time**: the copy is as fast as the slower drive. The author's USB hard disk reads 111 MB/s: about 1 minute for 6.9 GB, 16 for 104 GB. No time is
  promised on screen; the bytes are true.
- `installing` can end in `damaged` near the end: a bad block is found when it is copied.
- **A title started while a job runs**: the job pauses and goes on when the title ends, as a copy today.
- **Leaving the page** does not stop the queue. The end is told by a notification, wherever the person is.
- **The console turned off, or the power lost**: the queue is not kept. What was half copied is removed at the next start. The title is never half there.
- **The same file, or another file of the same title, asked for again while its job is in the queue**: `busy`, and the job there stays as it was. So is a full queue (64 jobs).
- A location that does not answer is refused as `location-missing`; a source that does not answer when its job's turn comes ends it as `source-gone`.
- Copy, move and delete in Storage and an install share one worker: while one runs, the other waits or says why, as today.
- **The package file stays** after the install, always: nothing deletes it by itself (the author, 2026-12-29). Deleting it is an action of its own on the row, with a confirmation that names the file and
  says that the installed title stays. Not possible on NTFS.

**Deleting a package's file.** Asked for on a row of any state, after its question; it answers at once, accepted or a reason.

- It is a job of the same queue, with `remove`: `queued`, then `deleting` (no share, no cancel, a moment long; `paused` while a title runs, no cancel either), then `done`,
  `cancelled` (while it waited, or the console was turned off) or `failed`. It goes before the installs that wait, and nothing else starts meanwhile. Its row keeps its state until the list is read again.
- `busy`: a job runs, Storage copies, moves or deletes, the file is in the queue, or the queue is full. `source-gone`: the source is not there or does not answer. `read-only`:
  NTFS, or a drive that takes no writes.
- **Keep a copy of the whole `struct pkg_row` when the question opens, and hand that copy in.** The view's rows are made anew each turn, and a row looked for again by its name can be another file.
- What goes is the file the row showed. Another one put there under its name since, or none: `changed`, and nothing is deleted.
- `failed` with `maybe`: cut in its middle, the file may be gone.
- A drive marked as damaged, or busy with another write, does not open: `io 0`, nothing deleted.

The texts. **Approved by the author, 2026-12-29**: the question with the previews, the others as they are here, both as told by the UI track (its `docs/DECISIONS.md`) (`<file>`: the file's name; `<source>`: as section 2 names it; `<name>`: the title's):

| When | Text |
|---|---|
| the question | Delete <file>? Answers: Keep, Delete. Its panel: Deletes this file from <source> and frees <size>. The installed game, <name>, stays. This cannot be undone. |
| `done` | <file> deleted from <source> |
| `cancelled` | <file> was not deleted. |
| `changed` | <file> was not deleted: it was removed or changed. |
| `read-only` | <file> was not deleted: <source> cannot be written. |
| `source-gone` | <file> was not deleted: <source> is not connected or does not answer. |
| `busy` | <file> was not deleted: another task is running. Try again when it ends. |
| `io <number>` | <file> was not deleted: a read or write error (io <number>). |
| `io <number>` with `maybe` | Deleting <file> did not finish. Look in the list: it may still be there. |

**Approved by the author, 2026-12-29**, both in the launcher: Storage's refusal while an install runs, "<name> is installing: one at a time", and the one of a title kept on the internal SSD
while a package is installed there, "<name> is installing on the internal SSD: try again when it ends" (with a title kept open: "close the open game first").

## 6. The reasons, with their texts

The texts are approved by the author (2026-12-29; "game" for "title" and the empty list's text with the previews, as told by the UI track); the UI track may shorten them to fit, without changing what they say. `<name>` is the row's name.

| Reason | When known | Text |
|---|---|---|
| `encrypted-store` (padlock) | list | This is a PlayStation Store package. Ariel cannot install it. |
| `encrypted-image` (padlock) | list | Ariel cannot open this package. It may be a store package or be damaged. |
| `damaged` | list, or while copying | This package is damaged or incomplete. Nothing was installed. |
| `incomplete-split` | list | This is one part of a package split into several files. Ariel cannot install it. |
| `unknown-format` | list, or `checking` for a disk image | This file is not a package Ariel knows. |
| `not-a-title` | list; `checking` for a disk image | There is no game in this file that Ariel can start. |
| `update-not-supported` | list | This is an update. Ariel cannot install updates yet. |
| `add-on-not-supported` | list | This is an add-on. Ariel cannot install add-ons yet. |
| `already-installed` | list (the state `installed`) | <name> is already installed. |
| `no-space` | before the job, and while copying | Not enough space on <location>: <needed> needed, <free> free. |
| `location-missing` | before the job | <location> is not connected. Connect it or change the Installation Location. |
| `too-large-for-fat32` | before the job | <location> is FAT32: it cannot hold a file of 4 GB or more. |
| `read-only` | before the job | <location> cannot be written. |
| `source-gone` | while copying | <source> was removed: the installation stopped. Nothing was installed. |
| `busy` | before the job | Another task is running. Try again when it ends. |
| `changed` | before the copy | <name> was not installed: its file was removed or changed. |
| `io <number>` | list | This package could not be read (io <number>). |
| `io <number>` | while copying | The installation stopped: a read or write error (io <number>). Nothing was installed. |
| `io <number>` with `maybe` | while finishing | The installation was cut at its end. Look in the library: <name> may be there. |

- `busy` was "Another copy is running" until 2026-12-29 (changed by the author, with the page). The text of `changed` is new (2026-12-30), after the deletion's: approved by the author the same day.
- No PlayStation error code (CE-, 0x80A3) is shown: these reasons are Ariel's own.
- The text of `maybe` is new, after the author's approval of the others: when the program is cut in the instant the title is put in its place, "nothing was installed" could be false.
- `ariel_copy` says `exists` for `already-installed`; the queue translates it. Any status of `ariel_copy` not in this table is shown as `io 0`.
- The end that went well: "<name> installed on <location>". Cancelled: "Installation cancelled: nothing was kept".

## 7. After the install

- The title is in the library with its name, icon and pictures, on the storage of the location. Storage counts it and deletes it like any
  other title; deleting it deletes the installed package and not the file it came from.
- **A PS4 title** is installed and listed, and cannot be started: state `cannot-run-yet`. The Play action does not run it. Text: "Ariel
  cannot run PS4 games yet." It can be deleted.
- **When a title starts**, its package is mounted first. It can fail, and the title then does not start:

| Case | Text |
|---|---|
| the drive does not answer within 10 s | <name> did not start: its drive does not answer. |
| the installed package is damaged | <name> did not start: its package is damaged. Delete it and install it again. |
| any other failure | <name> did not start: its package could not be opened. |

- **Installed does not mean it runs**: that depends on what the title uses of the system. The installer promises only the copy.

## 8. Examples, one per state

The list of USB drive 1, in order; Installation Location: Internal SSD, 120.8 GB free.

| name | platform, kind | size | state | reason | locked |
|---|---|---|---|---|---|
| Amber Coast | ps5, base | 6.9 GB | `installing` 2.3 of 6.9 GB | | no |
| Amber Coast: Night Pack | ps5, add-on | 1.6 MB | `refused` | `add-on-not-supported` | no |
| Blue Harbor | ps5, base | 104 GB | `queued`, 1st | | no |
| Cinder | ps4, base | 21.6 GB | `ready` | | no |
| Drift Lines | ps5, base | 48.2 GB | `installed` | | no |
| Echo Vale | ps5, base | 31.0 GB | `refused` | `encrypted-store` | **yes** |
| Fern (its image does not open) | ps4, unknown | 12.4 GB | `refused` | `encrypted-image` | **yes** |
| Glass Tide 1.04 | ps5, update | 2.2 GB | `refused` | `update-not-supported` | no |
| harvest.exfat | unknown, disk-image | 35.7 GB | `ready` | | no |
| old-backup.pkg | unknown | 3.1 GB | `refused` | `damaged` | no |
| zephyr.pkg | not known yet | 8.8 GB | `reading` | | no |

Other states of the page to draw:

1. No drive connected: only Console storage is a source.
2. A source with no package: "No packages found. Put .pkg or .exfat files in the root of a USB drive or in /data/pkg."
3. Every row still `reading`: just after a drive was plugged in.
4. One package alone, `ready`.
5. More rows than fit: a drive with 60 packages.
6. A name of 120 characters; a name in Japanese; a row with no icon.
7. `checking` and `finishing`: a job with no share.
8. `paused`, seen from the Home menu's side when the title ends.
9. The drive being read is pulled: `source-gone`, and its rows go.
10. The location: `missing`; with too little space for one row and enough for another; FAT32 with a package over 4 GB.
11. The question that deletes a package file.
12. Each end told by a notification: installed, cancelled, failed.

## 9. The interface planned for the drawing

The list is in `shell/launcher/pkg_list.h` and `pkg_look.h`, which are the truth for its fields: `struct pkg_view` (the sources, the one shown, `known`, `unread`, `more`, the rows
in order, how many are still `reading`), one `struct pkg_row` per file, the icon's picture on request at the side the drawing asks for, and the focus that
follows its file. No drive is touched on the menu's thread. What a view points at
is good until the next `pkg_list_turn`, `pkg_list_show` or `pkg_list_stop`. A row's `io` is the number of the `io` text; a file's name can take 765 bytes.

The queue is in `shell/launcher/pkg_queue.h`, which is the truth for its fields: `struct pkg_queue_job` (its row's source and file, its name, the name of the
location it was given, its state, bytes done and total, needed and free with `no-space`, the reason, `io`, `maybe`), `pkg_queue_add`, `pkg_queue_cancel` (no: it is
finishing), `pkg_queue_delete` (a row's file deleted: section 5; the job has `remove`, no location, and the state `PKG_JOB_DELETING`), `pkg_queue_mark` (gives a row of the list its job's state and place), and one end per job from `pkg_queue_turn`, for the notification.

The setting is in `shell/launcher/pkg_place.h`, which is the truth for its fields: the choices, each a `struct pkg_place` (its name, its file system, its
free bytes, `can`: yes, read-only, not-answering, missing; its `id`, which the queue needs and the screen does not show), the one chosen, `known` (false: the
drives are still being looked at, so `missing` is not shown yet) and `games` (which choice is `ARIEL-GAMES`). `pkg_loc_set` answers at once: accepted, or
`location-missing`, `read-only`, `io`. Why a drive is read-only is not told.

Added on 2026-12-29 for the UI track's drawing:

- `pkg_view.count`, one for each source as `at`: `known`, how many packages, and `more` (there are more than the list takes). A source not shown is
  counted once each time the page opens, and with the page closed once from when its drive is there (`pkg_list_closed_turn`), by its files' names, refused ones included; draw no number while it is not `known`.
- `pkg_row.last`: how the last job of that file failed (the reason, `io`, `maybe`, its `location`, `needed` and `free` with `no-space`, and `remove` when it was its deletion); reason 0: it did not. The row's `state` stays
  what it is, so it can be asked for again. It goes when that is done, when the file is another, and when the page closes (`pkg_queue_forget`); a job that fails while it is closed shows when it opens.
- `pkg_queue_needed`: the bytes the queue still takes of a location. A package that does not fit in what is left is refused at once, `no-space`: needed are
  its size and that sum, `free` is the location's. A job can still end in `no-space`: something else may fill the drive.
- `win` of a job that ended `done`, an install or a deletion: `at` is not 0 when the drive was not closed after the work. `copy_run.h copy_window_text` makes the line, as for
  a copy in Storage ("... is still open: turn the console off before removing it"): shown in place of the end that went well.
- `unread` of the location's view: the setting is there and could not be read, so no place is chosen; else a place that is not there is a drive that is missing.
- `target` of a job and of a location says which kind of place it is: `console`, `ext1` (the internal SSD), `usb0` to `usb7`; empty when there is none.

The jobs are handed over as an array in the queue's order: the running one first, then the `queued` ones; a job's index among the `queued` is its place.
Two rows can have the same name: a job is matched to its row by `source` and `file`. (These fields: the UI track's reading of 2026-12-29.)

### The page's calls

They are in `shell/launcher/pkg_wire.h`, on the launcher's one `struct pkg_wire` (`g_pkg`). All are made on the menu's thread, after the loop's `pkg_turn`: the input and the drawing already come after it.
None looks at a drive; `pkg_wire_place` writes the setting's file on console storage. With a library that is not the console's (`--games`) each does nothing, and an answer is `busy`.

| Moment | Call | What it gives |
|---|---|---|
| the page opens | `pkg_wire_page_open` | the list is read from the next turn on |
| the page closes | `pkg_wire_page_close` | its look ends, and no row says any more how its last job failed. The queue goes on |
| each turn, to draw | `pkg_wire_view` | `struct pkg_view`, its rows with their jobs' state and place already in them. Good until the next turn |
| | `w->q.job[0 .. n - 1]`, `w->loc.view` | the jobs, the running one first; the Installation Location and its choices |
| | `pkg_list_icon`, `pkg_focus_set`, `pkg_focus_turn` | a row's picture; the focus that follows its file |
| | `pkg_wire_silent` | which drive of the running job does not answer, or `SLOW_NONE` |
| another source chosen | `pkg_list_show(&w->list, i)` | |
| the question opens | (a copy of the row and of `at[source]`) | what the two calls below are given |
| the question is answered | `pkg_wire_install(w, &row, source)`, `pkg_wire_delete(w, &row, source)` | `PKG_R_NONE`: accepted, else the reason |
| a job is cancelled | `pkg_wire_cancel(w, source, file)` | `PKG_R_NONE`, or `PKG_R_BUSY`: it cannot be now, or it is over. No text here is for that |
| a location is chosen | `pkg_wire_place(w, &choice)` | `PKG_R_NONE`, or the reason; `PKG_R_IO`: not written. No text here is for that |
| a reason is shown | `pkg_wire_row_text`, `pkg_wire_delete_text` | the line of section 6, or of section 5, with its names in, the same words as the notifications |

- The page tells no end: the launcher does, once, with a notification.
- While a title is open, or its launch screen is there, the view has the sources and no rows, and `known` is false: "reading", not "no packages".
- A deletion is also `busy` while an answer of Storage waits for its turn.

What the person can ask: show a source, install a row, cancel a job (running or queued), delete a package's file, set the location. Each
answers at once with accepted or a reason of section 6; a job's end can also be `changed`: the file is not the one the row showed when it was asked for, or is gone.

## 10. Decided by the author, 2026-12-29

Each as recommended.

1. **The texts of section 6 and 7.** Recommended: as written.
2. **A package with a passcode of its own** (none seen: every package tried opens with the default one). Recommended: not in the first version; it shows as
   `encrypted-image`. The installer underneath already takes a passcode, so a field to type it can come later.
3. **The queue after a power-off.** Recommended: not kept, as above.
4. **`installed` in any version is refused.** Recommended: yes in the first version; putting another version over it belongs with updates.
5. **exFAT images in the same list.** Recommended: yes, by file name, as the installing of them was approved.
