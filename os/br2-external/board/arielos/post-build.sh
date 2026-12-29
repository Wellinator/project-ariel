#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Runs after the target tree is built and the overlay copied (BR2_ROOTFS_POST_BUILD_SCRIPT), with
# the target directory as $1. The overlay comes from a read-only Windows checkout, where the
# execute bit is not reliable, so the scripts' modes are set here (/init is the package
# ariel-init's program since 2026-11-19, installed 0755; set again, harmless).
set -euo pipefail
target="$1"
chmod 0755 "$target/init" "$target/usr/lib/arielos/bringup" "$target/usr/lib/arielos/launcher-stand-in"
chmod 0644 "$target/etc/arielos-version"
# The commit the image is built from, /etc/arielos-commit (commit-stamp.sh: from os/build.sh's
# ARIEL_COMMIT; a missing value fails the build). Run by bash: no execute bit from the checkout.
bash "$(dirname "$0")/commit-stamp.sh" "$target"
# The licence texts and the About page's list of projects (/usr/share/licenses/,
# /usr/share/arielos/about/projects; sdk/PROPOSAL-about-data.md step 1), from the legal-info os/build.sh
# makes before the image (BASE_DIR/legal-info) and Ariel's own entries (about-ariel.list). After the
# packages' install: it links the launcher's shell/font/OFL.txt with its copy.
bash "$(dirname "$0")/about-licences.sh" "$target"
chmod 0755 "$target/usr/lib/arielos/net-pick" "$target/usr/lib/arielos/gpu-clock-set" \
    "$target/usr/lib/arielos/usb-mount" "$target/usr/lib/arielos/find-label" \
    "$target/usr/lib/arielos/ext1-mount" "$target/usr/lib/arielos/ext1-write" \
    "$target/usr/lib/arielos/usb-write" "$target/usr/lib/arielos/image-mount"
chmod 0644 "$target/usr/lib/arielos/gpu-clock" "$target/etc/mdev.conf"
# The system update, on the PATH of an SSH session (TODO/part1-phase6-image.md "Image 0.4", item 7), and what
# it shares with the start of a new system (sdk/PROPOSAL-system-update.md, point 3).
chmod 0755 "$target/usr/bin/ariel-update" "$target/usr/lib/arielos/system-boot" \
    "$target/usr/lib/arielos/boot-fonts"
chmod 0644 "$target/usr/lib/arielos/system-slots" "$target/usr/lib/arielos/boot-loader"
# The default login (etc/arielos-login, "<user> <password>"): a second name of uid 0 with root's
# home and shell, and its SHA-512 crypt hash with a fixed salt (the same image from the same
# tree; the password is public anyway). The bring-up lets it in by password only while the boot
# partition holds no SSH key. root keeps no password ("*"). The lines are replaced, not added:
# the target tree outlives a build.
chmod 0755 "$target/usr/lib/arielos/login-hint"
chmod 0644 "$target/etc/arielos-login"
read -r login_user login_pass < "$target/etc/arielos-login"
[[ "$login_user" =~ ^[a-z][a-z0-9]*$ ]] && [ "$login_user" != root ] && [ -n "$login_pass" ]
sed -i "/^$login_user:/d" "$target/etc/passwd" "$target/etc/shadow"
sed -i "/^root:/a $login_user:x:0:0:ArielOS:/root:/bin/sh" "$target/etc/passwd"
echo "$login_user:$(openssl passwd -6 -salt ArielOS "$login_pass"):::::::" >> "$target/etc/shadow"
grep -q '^root:\*:' "$target/etc/shadow"
# SFTP (sdk/PROPOSAL-usb-sftp.md 4A): of OpenSSH's server option only sftp-server stays, run by
# dropbear as its subsystem. Its server, init script and configuration are never used here (the
# init starts dropbear), so they are removed; the sshd user and /var/empty are left (unused).
rm -f "$target/usr/sbin/sshd" "$target/usr/libexec/sshd-session" "$target/etc/init.d/S50sshd"
rm -rf "$target/etc/ssh"
test -x "$target/usr/libexec/sftp-server"
# The console's own paths, bound from the data partition by the init (proposal, point 5A).
mkdir -p "$target/mnt/ariel" "$target/mnt/esp" "$target/user" "$target/system_data" "$target/data"
