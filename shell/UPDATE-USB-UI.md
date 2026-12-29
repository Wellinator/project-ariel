# Contract for the UI track: the system updated from a USB drive (2026-12-29)

The plan and its reasons: `sdk/PROPOSAL-system-update-usb.md`, approved 2026-12-29. The state is
`shell/launcher/update_run.h`, built; the page (`update_screen.h`, `update_draw.h`; its approved design: `DESIGN/screens.md`,
"Settings, System Software") does not offer it yet. The layout, the words of rows and heads and the motion are the UI's, shown to
the author before the commit. The network's states, rows and words stay as approved.

## What the user does

Copies `arielos-update.txt` and the system file it names from the releases page to the folder `ARIEL/UPDATE` of a USB
drive (exFAT or FAT32), connects it, and asks for it in Settings > System > System Software. The console looks, copies the file to its
memory, checks it, asks, installs. After the copy the drive can be removed. No network is needed or used.

Nothing starts, and nothing is announced, because a drive was plugged in (decided by the author). The check at start asks
the network only.

## The calls

`r` is the launcher's `g_upd`, for the page `state.upd` (read only). The page asks with `NAV_UPDATE` and an `enum upp_act`; `launcher.c`
`update_act` carries it out.

| The page asks | The call | Today |
|---|---|---|
| Look on the drives | `upd_start(r, UPD_OP_CHECK, UPD_S_USB, ...)` | **missing**: a new act, one line in `update_act` as `UPP_CHECK`'s with `src = UPD_S_USB` |
| Look on the network | the same with `UPD_S_NETWORK` | `UPP_CHECK` |
| Copy, or download | `upd_start(r, UPD_OP_DOWNLOAD, r->from.src, ...)` | `UPP_DOWNLOAD`, done: the source of the version shown |
| Install | `upd_start(r, UPD_OP_INSTALL, ...)`, the source is not looked at | `UPP_START` |
| Try Again | `upd_start(r, upd_retry(r), r->from.src, ...)` | `UPP_RETRY`, done: the same source |
| Cancel, close a failure | `upd_cancel(r)`, `upd_dismiss(r)` | done |

- Looking on the drives can be asked in every state but while an operation goes (`UPD_F_GOING`) and after
  `UPD_INSTALLED` (`UPD_F_RESTART`). The silent check at start does not stand in its way: it is ended.
- A look on the drives does not remove a file that is in memory. A copy or a download does, when it begins.
- With several drives the highest version wins; the user does not choose the drive.

## The fields

| Field | What it is |
|---|---|
| `r->from.src` | `UPD_S_NETWORK`, `UPD_S_USB` or, in one case (the end of this file), `UPD_S_UNKNOWN`: the source of what `r->at` names, as `r->version` and `r->bytes` are |
| `r->from.drive` | the slot, 0 to 7, of `/mnt/usb<N>`; -1 while not known, and always for the network. 7 is usually the system disk's `ARIEL-GAMES`, which counts as a drive |
| `r->from.name` | the drive's name in UTF-8, at most 63 bytes; "" when not known. A drive with no label is "USB drive 1". It stays after the drive is removed |

The source changes by itself when the state goes back: a file copied from a drive, then a check of the network, then Cancel: the
file and its drive again. Read it each time, keep no copy.

## The states, with `UPD_S_USB`

The wordings are proposals; those of the page today name the server or a download and must not be shown for a drive.

| `r->at` | Known | Proposed |
|---|---|---|
| `UPD_CHECKING` | the drive, near the end | Head "Looking on the USB drives" |
| `UPD_UP_TO_DATE` | version (that of the drive), drive | "The drive KEY has ArielOS 0.1.1. There is no newer version on it." |
| `UPD_AVAILABLE` | version, bytes, drive | Row "Copy Update", its size. "ArielOS 0.1.2 is on the drive KEY. Nothing is installed before you confirm." |
| `UPD_DOWNLOADING` | bytes, done, the drive after its first moment | Row "Cancel Copy", the percent; head "Copying ArielOS 0.1.2"; "Do not remove the drive until the copy ends." |
| `UPD_DOWNLOADED` | version, bytes, drive | "The copy is complete. The drive can be removed." It is lost at a restart: "must be copied again" |
| `UPD_INSTALLING`, `UPD_INSTALLED` | version, drive | As for the network |
| `UPD_FAILED` | `fail`, `fail_op`, `detail`, drive | Below. The head for `UPD_OP_DOWNLOAD`: "The copy did not finish" |

System's row value "Downloading 45%" (`upp_row_value`) needs its own word too.

## The failures

`upd_fail_text(r, f, out, n)` gives the sentence, for the source; write no other. With the longest names it has
193 bytes: the panel must take it. "the drive KEY" is "the USB drive" when the name is not known. `r->detail` is the program's own
words, for the details line. Try Again is offered when `upd_retry(r)` is not `UPD_OP_NONE`.

| `r->fail` | The sentence, from a drive | Try Again |
|---|---|---|
| `UPD_F_NO_UPDATE` | No update was found. Copy arielos-update.txt and the system file to the folder ARIEL/UPDATE of a USB drive and try again. | the same |
| `UPD_F_NO_MANIFEST` | The file arielos-update.txt is missing in the folder ARIEL/UPDATE of the drive KEY. Copy it there and try again. | the same |
| `UPD_F_NO_SYSTEM` | The file arielos-0.1.2.efi is missing in the folder ARIEL/UPDATE of the drive KEY. Copy it there and try again. | the same |
| `UPD_F_DRIVE_LOST` | The update stopped because the drive KEY was removed or could not be read. Connect it and try again. | the same |
| `UPD_F_MANIFEST` | The file arielos-update.txt on the drive KEY is not valid. Copy the update's files to the folder ARIEL/UPDATE again. | the same |
| `UPD_F_SIZE` | The system file on the drive KEY does not have the right size. Copy the update's files to the drive again. | the same |
| `UPD_F_HASH` | The system file on the drive KEY is damaged. Copy the update's files to the drive again. | the same |
| `UPD_F_NOT_EFI` | The system file on the drive KEY is not an ArielOS system. Copy the update's files to the drive again. | the same |
| those four, in an install | The copy of the update in the console's memory is damaged. Connect the drive KEY and try again. | copies again |
| `UPD_F_NO_FILE` | The copy of the update in the console's memory is no longer there. Connect the drive KEY and try again. | copies again |
| `UPD_F_ROOM` | There is not enough free memory to copy the update. Close any open game and try again. | the same |
| `UPD_F_MIN_VERSION`, `UPD_F_DATA_VERSION`, `UPD_F_VERSION` | the network's | no |
| `UPD_F_BUSY`, `UPD_F_REFUSED`, `UPD_F_IO`, `UPD_F_LOST`, `UPD_F_LOST_INSTALL` | the network's | the same |

"The same" repeats the operation that failed, on the drives. The other failures come from the network alone. Where Try Again is
not offered the page's first row today is "Check for Updates", the network's: the option for the drives must still be reachable.

## The warning

`UPD_USB_WARNING`: "Use only files from the official ArielOS releases page. The console cannot check who made them."

- It **must** be on the screen, readable, before the user confirms an install, each time `upd_warns(r)` where
  the install is asked for: the question of Install Update, and that of Try Again after an install that failed.
- It is not shown for a file from the network, and no setting turns it off.
- Do not soften it: there is no signature, and the check of the file only proves that it is whole. Never say that a file from
  a drive is "safe" or "verified".

## What the UI decides

- Where the option is inside System Software (a row of its own, or a choice after "Check for Updates"), its name
  (proposal: "Update from USB Drive") and its panel's text, which should say the folder and the two files.
- The looks, every head and row wording, and how the warning is set in the question.
- Whether the drive's name is a fact of the panel.

## What is not in it

- No choice among drives, no list of what they hold, no file browser; no notification.
- Whether the drives have an update before the user asks: not known, nothing reads them.
- A pulled out drive and one that cannot be read are the same failure: the program cannot tell them apart.
- After a restart of the launcher during an install the source is not known (`UPD_S_UNKNOWN`): `upd_warns(r)` is true, as
  it may be a drive's. If its file is then damaged or gone the sentence is "The update in the console's memory is damaged or no longer
  there. Look for the update again.", with no Try Again: the user chooses the network or the drives.
