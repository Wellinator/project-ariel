# The fonts on the boot partition, and an update

Part of [boot-system.md](boot-system.md), "Updating the system". The design: `sdk/PROPOSAL-font.md`, Amendment 1; how the
image gets them: [packages.md](packages.md), "The system's fonts".

The three CJK fonts (57.7 MB) are files of the boot partition, `ARIEL/fonts/`, not part of the `.efi`. A name carries 8 digits
of its hash, so the two systems of a disk share a font that is the same and never take each other's. No update removes one.

**Who brings them** (2026-12-28):

| The update | The fonts |
|---|---|
| A drive written with the image | there |
| `ariel sync` | sent if the disk lacks them, and put in place before the system. To a system older than the fonts (0.1.0, 0.1.1) it sends `usr/lib/arielos/boot-fonts` along and runs it first |
| By hand, from a system that has `boot-fonts` | send `arielos-<version>.fonts` and the folder `fonts/` to the same place as the `.efi`. Also for a system that is there already: "nothing to do", and its missing fonts are written |
| By hand, from 0.1.0 or 0.1.1 | not looked at, and not said |
| From the launcher's screen, over the network, any version so far | **not brought**: the release's manifest names one file, the `.efi` |

Without them everything else works. A title that opens a Japanese, Korean or Chinese system font stops, and the message names
the missing file. In 0.1.0 and 0.1.1 such a title stopped earlier: they have no libSceFont.

**With the two systems:**
- `boot-fonts` runs before `ariel-update` takes the boot partition, and asks for the room of the system file beside what is
  there, the other system not counted as room.
- One writer at a time: `flock` on `/run/ariel/update.lock`, a file that stays. On 0.1.0 the lock is a folder of that name, and
  `boot-fonts` takes that kind there.
- A dropped SSH session (HUP, INT, PIPE, TERM) refuses the update and leaves no mount or half copy; in the move from
  0.1.0's layout and from the writing of the new entry on, signals are ignored and it ends. A killed one (SIGKILL) can leave
  the partition mounted: a title then waits 120 s for its font and stops. The next update, or a restart, ends that.
- While a title has one of these fonts open the kernel refuses a mount to write. An update is refused: close the title. The
  try counter of a new system, the mark of a failed start and the launcher's log are written all the same: the title's
  read-only mount is joined and made writable for that moment (`system-slots` `ss_join`, `os/init/init.c`). Otherwise a good
  system with such a title open at its 60th second would use up its three starts. The move from 0.1.0's layout reads its copies
  back from the drive, so it waits for the next start.

Checked: `os/image/update-test.sh` parts 8 and 9 (a folder in place of the partition, a stand-in for mount). `os/image/boot-fonts-test.sh`
(QEMU) was adapted to the two systems and not run since.
