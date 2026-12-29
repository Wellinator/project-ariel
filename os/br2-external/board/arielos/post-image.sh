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
# The system file: the kernel, then the CJK fonts compressed (sdk/PROPOSAL-font.md, Amendment 2), each on a multiple of
# 4096 bytes, in the order of the list the package ariel-run left, which is in the initramfs too. The running system finds
# them by the kernel's length, from its header: setup_sects at 0x1f1, syssize at 0x1f4 (Documentation/arch/x86/boot.rst);
# usr/lib/arielos/boot-fonts. Cut to that length first, so that a second run adds nothing.
kernel_bytes=$(( ($(od -An -tu1 -j497 -N1 "$images/bzImage") + 1) * 512 + $(od -An -tu4 -j500 -N4 "$images/bzImage") * 16 ))
[ "$(stat -c %s "$images/bzImage")" -ge "$kernel_bytes" ] || { echo "post-image: bzImage is shorter than its header says" >&2; exit 1; }
truncate -s "$kernel_bytes" "$images/bzImage"
[ -s "$images/boot-fonts.list" ] || { echo "post-image: no $images/boot-fonts.list" >&2; exit 1; }
while read -r _ name _; do
    truncate -s %4096 "$images/bzImage"
    cat "$images/boot-fonts-packed/$name.xz" >> "$images/bzImage"
done < "$images/boot-fonts.list"
# The boot partition's one system, named as an installed one is (usr/lib/arielos/system-slots, ss_name), and
# the boot loader's files, by the functions the running system uses: install number 1, no try counter.
. "$board/rootfs-overlay/usr/lib/arielos/boot-loader"
system="$version-$(sha256sum "$images/bzImage" | cut -c1-12)"
bl_conf > "$images/boot-loader.conf"
bl_entry "$system" "$version" 1 > "$images/boot-entry.conf"
# The boot partition's fonts, as the package ariel-run left them (boot-fonts/ and its list).
fonts=""
while read -r _ name _; do fonts="$fonts file ARIEL/fonts/$name { image = \"boot-fonts/$name\" }\\n"; done < "$images/boot-fonts.list"
sed "s/@VERSION@/$version/g; s/@SYSTEM@/$system/g; s|^[[:space:]]*@FONTS@\$|$fonts|" "$board/genimage.cfg" > "$images/genimage.cfg"
support/scripts/genimage.sh -c "$images/genimage.cfg"

cd "$images"
sha256sum "arielos-$version.img" > "arielos-$version.img.sha256"
# The resident cost of the system (proposal, point 4A): the uncompressed cpio stays in RAM.
echo "post-image: rootfs.cpio $(stat -c %s rootfs.cpio) bytes, bzImage $(stat -c %s bzImage) bytes, the kernel $kernel_bytes of them"
ls -l "arielos-$version.img"
