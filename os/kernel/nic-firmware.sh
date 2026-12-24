#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# nic-firmware.sh KERNEL_SRC LINUX_FIRMWARE_SRC DEST CHIP
#
# Installs the firmware the pinned kernel's r8169 driver asks for on the board's NIC, the name
# taken from the kernel source, never typed by hand (the same rule as amdgpu-firmware.sh):
#   CHIP is the name r8169 prints for the board's NIC ("eth0: RTL8168h/8111h, <MAC>, XID 541" in
#   the board's boot log, captures/2026-11-13-os-boot3). Its entry in rtl_chip_infos[]
#   (drivers/net/ethernet/realtek/r8169_main.c) names a FIRMWARE_* macro; the macro's
#   "rtl_nic/..." string is copied from LINUX_FIRMWARE_SRC to DEST/rtl_nic/.
# Fails when CHIP is not in the table, when its entry names no firmware, or when linux-firmware
# lacks the file. The control in `os/build.sh selftest` passes an invented CHIP.
set -euo pipefail

[ "$#" -eq 4 ] || { echo "usage: $0 KERNEL_SRC LINUX_FIRMWARE_SRC DEST CHIP" >&2; exit 2; }
ksrc="$1"; fwsrc="$2"; dest="$3"; chip="$4"
src="drivers/net/ethernet/realtek/r8169_main.c"
[ -f "$ksrc/$src" ] || { echo "nic-firmware: no $src in $ksrc" >&2; exit 2; }
[ -d "$fwsrc/rtl_nic" ] || { echo "nic-firmware: no linux-firmware tree at $fwsrc" >&2; exit 2; }

# The table's entries: { mask, val, RTL_GIGA_MAC_VER_nn, "name"[, FIRMWARE_X] }, possibly over two
# lines. Print "name<TAB>macro" (macro empty when the entry has none) for every entry.
entries="$(perl -0777 -ne '
    while (/\{\s*0x[0-9a-fA-F]+,\s*0x[0-9a-fA-F]+,\s*RTL_GIGA_MAC_VER_\w+,\s*"([^"]+)"\s*(?:,\s*(FIRMWARE_\w+)\s*)?\}/g) {
        print "$1\t", ($2 // ""), "\n";
    }' "$ksrc/$src")"
[ -n "$entries" ] || { echo "nic-firmware: no rtl_chip_infos entry parsed in $src" >&2; exit 1; }
echo "nic-firmware: $(wc -l <<<"$entries") chip entries in $src"

line="$(awk -F'\t' -v c="$chip" '$1 == c { print; exit }' <<<"$entries")"
if [ -z "$line" ]; then echo "nic-firmware: FAIL chip '$chip' is not in rtl_chip_infos"; exit 1; fi
macro="${line#*$'\t'}"
if [ -z "$macro" ]; then echo "nic-firmware: FAIL chip '$chip' names no firmware"; exit 1; fi
name="$(sed -n "s/^#define[[:space:]]\+$macro[[:space:]]\+\"\([^\"]*\)\".*/\1/p" "$ksrc/$src")"
[ -n "$name" ] || { echo "nic-firmware: FAIL no #define for $macro"; exit 1; }
echo "nic-firmware: chip '$chip' names $macro = $name ($src)"

if [ ! -f "$fwsrc/$name" ]; then echo "nic-firmware: FAIL $name is named but not in linux-firmware"; exit 1; fi
install -D -m 0644 "$fwsrc/$name" "$dest/$name"
echo "nic-firmware: copied $name sha256 $(sha256sum "$dest/$name" | cut -d' ' -f1)"
