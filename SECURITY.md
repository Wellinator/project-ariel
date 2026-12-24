# Security policy

## Reporting a vulnerability

Report it in private, not in an issue: on this repository's page on GitHub, open **Security** and choose
**Report a vulnerability** (GitHub's private vulnerability reporting). Say what an attacker can do, how
to repeat it, and the image you run (Settings > System > About shows its version and commit). Never
attach game files, keys or anything taken out of a game ([`CONTRIBUTING.md`](CONTRIBUTING.md)).

Fixes go into the next release; older versions are not updated.

## In scope

- ArielOS, the system image: its boot, its network services, how it reads USB drives.
- The launcher, `ariel-run`'s loader and Ariel's own libraries: for example a damaged file on a drive
  that runs code or deletes files before any game is started.
- The error report: an address, a serial number or a key left in the zip.
- The tools of this repository and the workflows that build a release.

A flaw in a bundled program (the Linux kernel, dropbear and others, [`THIRD-PARTY.md`](THIRD-PARTY.md))
belongs to its own project; report it here when it comes from how Ariel builds or configures it.

**A game is not sandboxed.** It runs as native code with full control of the system, so run only games
you dumped yourself. What a started program can do is not a vulnerability by itself.

## The default login is by design

The image accepts SSH and SFTP on the local network with a public login, user `ariel`, password `ariel`,
which has full control of the system. Anyone on the same network can use it, so this is not a
vulnerability by itself. To turn it off, add your own SSH key: with a key in `ARIEL/authorized_keys` on
the drive's boot partition no password is accepted. The steps are in
[`os/README/board.md`](os/README/board.md), "Booting the board", step 3.
