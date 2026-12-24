# ArielOS image, games and storage: Copying games over the network with SFTP

Part of [the games and storage document](../storage.md).

## Copying games over the network: SFTP (image 0.4, queue step 3)

The SSH key you put in `ARIEL/authorized_keys` also opens SFTP. From Windows, WinSCP or FileZilla
(protocol SFTP, user `root`, the board's address, port 22, your private key) copy a dump folder
into `/user/app/`; so does Windows' own `scp -r PPSA01234 root@<address>:/user/app/` (OpenSSH's
scp speaks SFTP since 9.0). With a key there no password is accepted; with no key, the default
login (user `ariel`, below, "Logging in" ([boot-system.md](../boot-system.md))) opens SFTP by its password.

How the image does it (`sdk/PROPOSAL-usb-sftp.md` 4A): dropbear, the SSH server already running,
answers a client's SFTP request by running `/usr/libexec/sftp-server` (dropbear
`src/default_options.h:354-359`). That one program comes from Buildroot's OpenSSH 9.9p2 with its
server option (`package/openssh/openssh.mk`, `OPENSSH_INSTALL_SERVER_PROGRAMS`); `post-build.sh`
removes the rest (`sshd`, `sshd-session`, `S50sshd`, `/etc/ssh`). No new port, no new login.

- `check-image.py`: `sftp-server` is an x86-64 executable whose interpreter and `NEEDED`
  (`libssl.so.3`, `libcrypto.so.3`, `libc.so.6`) are in the image, and OpenSSH's server and
  configuration are absent.
- QEMU judgement 12 (the first boot): `sftp -b` with the test key puts a file in `/user/app`,
  and so does `scp` in its SFTP mode. Control: the other key is refused (`Permission denied`) and
  its file never arrives.

Result 2026-11-19, without the board: `test` 0 failures, 56 PASS; `selftest` 0 failures,
`check-image.py` 59 checks; `board-plan-smoke` 0 failures. Cost: `sftp-server` 161,856 bytes;
`rootfs.cpio` 36,561,920 -> 36,724,224 bytes; the `.img.xz` 30,224,768 bytes.
