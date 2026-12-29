# Proposal: the system updates itself from the GitHub releases, the data kept (2026-12-26)

Status: **approved 2026-12-26** with the author's choices ("Decided", at the end): no signature
(2B), two systems with an automatic way back (3A), the check at every start and by hand, out as
soon as possible as **0.1.1**, which carries steps 1 to 5. Steps 1 and 2 are done: `research/system-update-loader.md`,
`os/README/boot-system.md` "Updating the system without writing the pendrive". Steps 3, 4 and the backend of 5 are written
and tested offline (`shell/README.md`, "The system update"); the screens of 5
are written (approved by the author on 2026-12-27; `DESIGN/screens.md` "Settings, System Software") and made a whole update in QEMU. **On the
board, 2026-12-28: the loader's way back and the update from the published 0.1.0 with real saves** (step 6 below).
Step 6 ended the same day: the published 0.1.1 installed from the launcher's screen, from the real GitHub.

## Why

The author, 2026-12-26, after 0.1.0 was published: a USB drive gets a new version only by writing
the image again, which erases the saves and the games. The system must find a new version in the
GitHub repository and install it without losing files or progress, on a live USB disk and on a
system installed on the internal SSD.

## Facts

### Ariel today

| Fact | Source |
|---|---|
| The whole system is one file (kernel, initramfs, command line), `EFI/BOOT/BOOTX64.EFI` on `ARIELBOOT`; it runs from RAM. Saves, settings and databases are on `ARIEL-DATA`, games on `ARIEL-GAMES`. **Replacing the file updates the system and touches no user data** | `os/br2-external/board/arielos/genimage.cfg`; `sdk/PROPOSAL-ssd-install.md`, "Ariel today" |
| 0.1.0 carries `ariel-update FILE [SHA256]`: hash, copy, read back after a remount, swap. Used on the board since 2026-11-22 (21 s for a 30.5 MB file) | `rootfs-overlay/usr/bin/ariel-update`; `os/README/boot-system.md`, "Updating the system without writing the pendrive" |
| Its three limits, as written there: a power cut between its two renames leaves nothing to boot; no way back after the swap; the hash proves the transfer, not the origin ("An online update needs a signature") | same section |
| The 0.1.0 release has the `.img.xz`, its `.sha256`, the sources and `compatibility.json`, **not the system file alone** (41,116,672 bytes in the build) | the release's assets, read 2026-12-26 |
| The ESP is 256 MiB (512 on disks before 2026-12-16); the image check fails when two system files plus 16 MiB of logs do not fit | `os/image/check-image.py`, `check_esp_room` |
| The disk the firmware booted is known (`ariel.bootpart`, kernel patch 0006) and its ESP is in `/run/ariel/esp-dev`, which is what an update must write, USB or SSD. An NVMe system disk is still refused by the bring-up until the install exists | `bringup`, step 2; `sdk/PROPOSAL-ssd-install.md`, steps 8 and 9 |
| The image has OpenSSL 3 and the CA bundle. Buildroot 2025.02.19's `busybox.config` leaves `FEATURE_WGET_HTTPS` off and Ariel's fragment does not turn it on, so 0.1.0's `wget` cannot download from GitHub | `arielos_defconfig:92-98`; `busybox.fragment`; Buildroot's file, read 2026-12-26 |
| libSceHttp's engine stops the run on failures no PS5 source explains: right for a title, wrong for a system tool | `system/libs/http_xfer.h:28-29` |
| PID 1 arms the hardware watchdog before the bring-up. The kernel fragment sets no panic timeout | `os/init/init.c:8`; `os/kernel/arielos.fragment` |
| The user data has no version number yet (planned, not written) | `sdk/PROPOSAL-ssd-install.md`, point 6 |

### GitHub

| Fact | Source |
|---|---|
| `/releases/latest/download/<asset name>` leads to that asset of the latest release. Seen 2026-12-26 on ours: two redirects, the second to `release-assets.githubusercontent.com` | docs.github.com, "Linking to releases"; `curl -I` |
| "Latest" is "the most recent non-prerelease, non-draft release, sorted by the created_at attribute": daily builds and drafts are never offered, but a later fix of an **older** version could become "latest" | docs.github.com, REST "Releases" |
| The REST API allows 60 requests an hour per IP address without a login. The link above is not a REST API address | docs.github.com, REST "Rate limits" |

### The PS5 (level 4, official support pages, read 2026-12-26 through a fetch tool)

- Settings > System > System Software > "System Software Update and Settings"; "Update Available"
  appears when there is a newer version, then "Update System Software".
- "Don't turn off your console during the installation."
- From USB, in Safe Mode: `PS5/UPDATE/PS5UPDATE.PUP` on a FAT32 or exFAT drive.
- Two system copies with a fallback: **no official source**. Point 3 is Ariel's choice.

### The boot loader candidate

systemd-boot counts tries in an entry's file name (`+3`, then `+2-1`). An entry with none left is
"bad" and sorts after the others, so the previous system starts; the running system marks a boot
good by renaming the entry without the counter (systemd.io/AUTOMATIC_BOOT_ASSESSMENT;
`man/systemd-boot.xml`). Buildroot offers it only inside systemd (`depends on BR2_INIT_SYSTEMD`),
so Ariel would package the loader alone. **Not known, to be read in its source or tried**: which
EFI variables it writes (Ariel's rule: no firmware write), whether `ariel.bootpart` still reaches
the kernel through it, and whether the board's firmware runs it.

## The design (as decided)

### 1. What a release publishes

Two files more:

| File | What |
|---|---|
| `arielos-update.txt` | the manifest: format, version, commit, size, SHA-256, data version, the lowest version that can update to it |
| `arielos-<version>.efi` | the system file |

The manifest has a fixed name, so the "latest" link finds it. The console reads it
there, then takes the system file from that version's own link. It installs only a **higher**
version, whatever GitHub calls latest.

### 2. What an update is trusted on

No signature (the author, 2026-12-26). The console trusts HTTPS, with GitHub's certificate checked
against the image's CA bundle (never turned off), and the size and SHA-256 of the manifest. This
proves that the file is the one published in the repository. It does not protect against somebody
who controls the GitHub account or the workflow. A signature can be added by a later version, for
the updates after it.

### 3. The swap and the way back

- **3A (recommended)**: two system files on the ESP and a small loader in `BOOTX64.EFI` that an
  update does not change. The new system is written beside the running one, which is never
  touched, and gets 3 tries (a choice). It is marked good once the launcher is up. One that does
  not get there gives way to the previous system, and the launcher says so. No later update has
  the power cut window of today's swap. Up = its first frame reached the screen; a start without a
  monitor, or with a screen the launcher cannot use, is no evidence and costs no try; a monitor that comes later in the same
  start is waited for, and what follows counts (`os/README/boot-system.md`, "A start on trial").
- 3B: today's swap, keeping the old file for a repair on a PC. Less work, but a bad release leaves
  users with a drive that does not boot.

A system that hangs before the watchdog is armed needs the user to cut the power for the next try;
a kernel panic timeout, to be added, covers the panics. If systemd-boot fails one of the unknowns
above, the alternative is a small EFI program of our own with the same rule.

### 4. Checking and installing

- One helper, `ariel-system-update` (`check`, `download`, `install`), with the line protocol of
  `ariel_copy`; the launcher runs it and never waits on the network. It uses libcurl, added to the
  image (its size is measured in the step).
- The download goes to RAM, so a cut one leaves nothing on the disk. Size and hash are
  checked before the ESP is opened, and the hash again from the drive.
- **The check**: at every start, once the launcher is up and the network has an address, and by hand
  from Settings. A new version gives a notification. A start without a network says nothing; a
  check by hand names its failure. The request carries no identifier of the console; GitHub sees
  the IP address, as for any visit. A switch turns the check at start off.
- **The install: always confirmed on the screen**, never with a title open.
- Failures are named: no network, GitHub not answering, wrong clock (certificates need the date),
  wrong hash, no room.

### 5. Without a network (after 0.1.1)

The same two files in `ARIEL/UPDATE/` on a USB drive or on the disk's own `ARIEL-GAMES`, with the
same checks: the PS5's update from USB.

Its design, its cases and what was decided on 2026-12-29: `sdk/PROPOSAL-system-update-usb.md`.

### 6. The user's data

An update never writes `ARIEL-GAMES`, nor changes what is on `ARIEL-DATA`. A future version that
must change the data's layout needs the data version of `sdk/PROPOSAL-ssd-install.md` (step 4
there) first, plus one rule: **the conversion runs only after the new system is marked good**, so
that the previous system can still read the data if it comes back. Until then the manifest says
data version 1 and the helper refuses any other.

### 7. The SSD

The same code: it writes the ESP of the disk that booted. The installer (paused) will copy the
loader and the system file. A live and an installed system on one board update separately.

## From 0.1.0

**0.1.0 has no updater, so its users need one manual step, with no data lost**: download the new
`.efi` on a PC, `scp` it to the board's `/tmp` and run `ariel-update --reboot` over SSH. The release
notes carry the commands. After its first good boot the new system moves itself to the layout of
point 3; that single move ends in one rename onto the existing name, which FAT writes in one sector (step 2). Until that move this first
update has no way back. From then on, updates are on the screen.

## Steps

Each with a test, a control and the review gate. All but the board parts of 1 and 6 are offline.

1. **The loader's facts**: its variable writes, `ariel.bootpart`, a QEMU boot. Then, early, on the
   board: does the firmware run it. This decides 3A's form.
2. **Two systems and the way back** (QEMU): a good update; a system that panics and one whose
   launcher never starts both return to the previous one; a cut at each write of an update still
   boots; the move from a 0.1.0 disk; a planted save and a planted game unchanged by an update.
3. **Manifest and release scripts**: the two files made, checked and attached by the release
   workflow; a manifest that disagrees with the file is refused.
4. **The helper** against a local HTTPS server: redirects, a cut download, a wrong certificate, a
   wrong clock, no network, a lower version, a wrong hash. `install` gives the file to `ariel-update`.
5. **The launcher's contract** (`shell/launcher/update_run.h`, `system/libs/update_state.h`) for the UI track,
   which owns the screens: Settings > System > System Software, the notification, progress, "the previous
   system was restored". Written, the screens too.
6. **The board**: from the published 0.1.0, with real saves, to a test build; one update from the
   screen; a deliberately broken system that must give way. A daily build is never "latest", so
   the test points the helper at its tag.
   Done on 2026-12-28: the broken system gave way to 0.1.0 after three tries (`research/system-update-loader.md`); the
   published 0.1.0 on the author's old drive, its real saves and a 1.8 GB game, updated to 0.1.1-dev (70b9014) by `scp` and
   0.1.0's own `ariel-update --reboot`: 49 s from the copy's start to SSH again; the system then moved itself to the loader's
   layout, and the next restart came through it. All 1509 files of the data partition and 335 of the games partition had the
   same SHA-256 before the update, after it and after that restart. The same day 0.1.1's own `ariel-update`, by hand in that
   system, installed the 0.1.1 image of 2200163 beside it in 11 s: one restart, marked good after 60 s, the 1509 data files
   the same, About shows 0.1.1 and a game opened (the author). Last, with 0.1.1 published,
   the author's official drive went from 0.1.1-dev to it from the launcher's screen, from the real GitHub: the installed file
   has the published SHA-256, marked good, About shows 0.1.1 and title E opened. Not seen on the board: the way back when it
   is the launcher that fails.
7. After 0.1.1: **the USB folder** (point 5), and **the SSD** (QEMU, with steps 8 and 9 of the
   paused install).

## Decided (2026-12-26, the author)

1. "sem assinatura": 2B.
2. "Volta automática": 3A.
3. "Procura atualização ao ligar e manualmente".
4. "essa função deve sair o mais rápido possível, ela destrava as futuras atualizações, verifique
   qual a melhor versão semantica prefiro uma 0.1.x": **0.1.1**, steps 1 to 6. The project's rule
   (`docs/DECISIONS.md`, 2026-12-20) gives 0.2.0 to a release with new features; this is an
   exception to it, taken because the public API that rule versions (the SDK, the image's
   interfaces) keeps working unchanged. The rule stays for the releases after it.

## After 0.1.1 (left by the reviews of step 2, none blocks the release)

- One launcher failure followed by three "a screen I cannot use" ends gives the try back and drops the failure ("no monitor" no longer does).
- After a try given back for "no monitor", a kernel panic or a power cut in the same start costs no try.
- A boot partition with no free cluster: neither "good" nor "again" can be written, so a working system could use up its tries.
- A cut inside the rename that puts a new system's first entry in place could leave two names on one cluster; a later clean-up may
  then refuse one update (by reasoning, not seen). Nothing checks or repairs the boot partition's FAT after a power cut.
- If the `.why` file cannot be written, a second entry of the same system is not removed: a few more starts are possible.
- A screen the launcher cannot use (the display refuses its picture scaled down to the mode, and would take it unscaled) keeps a new system on trial, and further updates are refused.
- Said in `docs/RELEASE-NOTES-0.1.1.md`: the first update from 0.1.0 has no way back, and a power cut between the two renames of 0.1.0's own
  updater leaves nothing to start (repaired on a PC by renaming `BOOTX64.OLD`).
