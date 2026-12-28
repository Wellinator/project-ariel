#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Runs after the root file system is packed and the kernel rebuilt with it as its initramfs
# (BR2_ROOTFS_POST_IMAGE_SCRIPT), from the Buildroot tree, the images directory as $1.
# Makes the disk image with genimage (Buildroot's own wrapper) and its SHA256. Writes files only.
set -euo pipefail
images="$1"
board="$(dirname "$0")"
version="$(cat "$board/rootfs-overlay/etc/arielos-version")"

cp "$board/ARIEL-README.txt" "$images/ARIEL-README.txt"
# The boot partition's one system, named as an installed one is (usr/lib/arielos/system-slots, ss_name), and
# the boot loader's files, by the functions the running system uses: install number 1, no try counter.
. "$board/rootfs-overlay/usr/lib/arielos/boot-loader"
system="$version-$(sha256sum "$images/bzImage" | cut -c1-12)"
bl_conf > "$images/boot-loader.conf"
bl_entry "$system" "$version" 1 > "$images/boot-entry.conf"
# The boot partition's fonts, as the package ariel-run left them (boot-fonts/ and its list).
fonts=""
while read -r _ name; do fonts="$fonts file ARIEL/fonts/$name { image = \"boot-fonts/$name\" }\\n"; done < "$images/boot-fonts.sha256"
[ -n "$fonts" ] || { echo "post-image: no fonts in $images/boot-fonts.sha256" >&2; exit 1; }
sed "s/@VERSION@/$version/g; s/@SYSTEM@/$system/g; s|^[[:space:]]*@FONTS@\$|$fonts|" "$board/genimage.cfg" > "$images/genimage.cfg"
support/scripts/genimage.sh -c "$images/genimage.cfg"

cd "$images"
sha256sum "arielos-$version.img" > "arielos-$version.img.sha256"
# The resident cost of the system (proposal, point 4A): the uncompressed cpio stays in RAM.
echo "post-image: rootfs.cpio $(stat -c %s rootfs.cpio) bytes, bzImage $(stat -c %s bzImage) bytes"
ls -l "arielos-$version.img"
