# Proposal: the system updated from a USB drive, with no network (2026-12-29)

Status: **approved 2026-12-29** ("Prossiga": the plan and both recommendations). It details point 5 of
`sdk/PROPOSAL-system-update.md`. Steps 1 and 2 are
written, tested offline and reviewed; the screen (`shell/UPDATE-USB-UI.md`) and the board are not done.

## Why

A console with no network can only be updated by writing its drive again, which erases the saves and the games
(the author, 2026-12-28: "sistemas ofline não devem ser impedidos de usar o ArielOS").

## Facts

| Fact | Source |
|---|---|
| PS5: `PS5/UPDATE/PS5UPDATE.PUP` on a FAT32 or exFAT drive; when it is not recognized, check the upper case names | playstation.com support, "PS5 system software", "Reinstall system software" (level 4, read 2026-12-29 through a fetch tool) |
| PS5: the USB path is described under Safe Mode only (Update System Software > Update from USB Storage Device); the Settings steps name no USB option | the same pages and "Safe Mode" |
| An equal or older version, two drives, a drive pulled out: **not stated** on those three pages. The rules below are Ariel's | the same |
| Drives and the system disk's `ARIEL-GAMES` are mounted read only at `/mnt/usb0..7`; `ARIEL-GAMES` always at 7, which a drive can also take when it is free. A drive's name is line 2 of `/run/ariel/usb/slot<N>` | `usr/lib/arielos/usb-mount` |
| A drive pulled out is detached with `umount -l` | the same, "remove" |
| `install` reads only the file and manifest in RAM | `shell/ariel_system_update.c`, `recheck` |

## The design

`ariel-system-update` gets a second source for the same two files, `ARIEL/UPDATE/arielos-update.txt` and the system
file it names. `check` and `download` take the source; `install` does not change. The manifest's reader and
judgement, the size, the SHA-256, the `MZ`, the room, the folder in RAM and its lock are the network's own code,
not a copy. With the USB source libcurl is not started and no socket is opened. Files on a drive are only read.

| Case | Answer |
|---|---|
| The same version, or a lower one | `none`, as over the network, with the version found |
| No drive has the folder, or it holds neither file | named: nothing found |
| Only the system file, or only the manifest | named: which file is missing |
| A cut or a longer file; a wrong hash; not an EFI program | `size`, `hash`, `not-efi` |
| Several drives | the highest version this system can take; a tie goes to the lowest slot, so a drive comes before `ARIEL-GAMES`. A bad manifest on one does not hide a good one on another; it is reported when no other holds an update, also beside an old good file, which must not hide that the new drive is damaged |
| The chosen system file is bad | refused, naming the drive; no silent change to another one |
| The drive pulled out during the copy | named: drive removed. The boot partition was not touched, nothing is left in RAM |
| The drive pulled out after the copy | no effect |

The screen (the UI track's) is given the source, the drive's name, the new refusals and sentences that do not say
"download".

## Decided (2026-12-29, the author)

1. **No signature here either.** Over the network HTTPS proves that the file came from the repository. On a drive the
   manifest's hash proves only that the file is whole: who prepares a false drive can have another system installed.
   The screen tells the user to use only files from the official page, before the install is confirmed.
2. **Only when the user asks**, in Settings > System > System Software; plugging a drive in announces nothing. Ariel has
   no Safe Mode, so this place is a deviation from the PS5.

## Limits

- A FAT drive pulled out between its manifest and its system file may be told as "the system file is missing" and not as
  "removed": Linux's FAT code skips a folder block it cannot read (`fs/fat/dir.c` `fat__get_entry`, v6.18, by the review). Nothing is installed.
- 0.1.0 and 0.1.1 do not have this: the first version that does is reached over the network or SSH.

## Steps

1. The program and its tests: a test for each case above, with a control; also no network access, and the drive's files
   unchanged.
2. The launcher's state (`shell/launcher/update_run.h`) and its contract for the UI track, in a versioned file. Then the
   screen, on the track `usb-update-ui`.
3. The review and the landing; then the author's test on the board, in the next batch.
