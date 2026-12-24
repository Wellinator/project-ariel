#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# amdgpu-firmware.sh KERNEL_SRC LINUX_FIRMWARE_SRC DEST
#
# Installs exactly the Cyan Skillfish (BC-250) firmware the pinned kernel names, taken from the
# kernel source itself, never typed by hand (sdk/PROPOSAL-system-image.md, point 8):
#   every "amdgpu/cyan_skillfish..." string in KERNEL_SRC/drivers/gpu/drm/amd (the
#   MODULE_FIRMWARE lines and any #define they use) is copied from LINUX_FIRMWARE_SRC to
#   DEST/amdgpu/. A name linux-firmware lacks fails, unless it is in the allow list below.
# ARIEL_FW_EXTRA="amdgpu/x.bin ..." adds names to the list: only for the control in
# `os/build.sh selftest` (an invented name, not allowed, must fail).
set -euo pipefail

[ "$#" -eq 3 ] || { echo "usage: $0 KERNEL_SRC LINUX_FIRMWARE_SRC DEST" >&2; exit 2; }
ksrc="$1"; fwsrc="$2"; dest="$3"
[ -d "$ksrc/drivers/gpu/drm/amd" ] || { echo "amdgpu-firmware: no kernel tree at $ksrc" >&2; exit 2; }
[ -d "$fwsrc/amdgpu" ] || { echo "amdgpu-firmware: no linux-firmware tree at $fwsrc" >&2; exit 2; }

# Names the kernel asks for that linux-firmware does not ship, each with its reason.
allowed_missing=(
    # Absent from linux-firmware's amdgpu/ (checked in 20250211 and in the git tree, 2026-11-10).
    # amdgpu_device_parse_gpu_info_fw() returns before asking for it when the IP discovery table
    # is present, and requests it as AMDGPU_UCODE_OPTIONAL otherwise (amdgpu_device.c, 6.18.62).
    amdgpu/cyan_skillfish_gpu_info.bin
)

# Where each name comes from, for the log: "file:line:name".
mapfile -t found < <(cd "$ksrc" && grep -rnoE --include='*.[ch]' '"amdgpu/cyan_skillfish[^"]*"' \
                     drivers/gpu/drm/amd | tr -d '"' | sort -t: -k3,3 -u)
[ "${#found[@]}" -gt 0 ] || { echo "amdgpu-firmware: no cyan_skillfish name in the kernel tree" >&2; exit 1; }

names=()
for f in "${found[@]}"; do names+=("${f##*:}"); echo "amdgpu-firmware: kernel names ${f##*:} (${f%:*})"; done
for x in ${ARIEL_FW_EXTRA:-}; do names+=("$x"); echo "amdgpu-firmware: extra name $x (ARIEL_FW_EXTRA)"; done

mkdir -p "$dest/amdgpu"
bad=0; copied=0
for name in "${names[@]}"; do
    if [ -f "$fwsrc/$name" ]; then
        install -m 0644 "$fwsrc/$name" "$dest/$name"
        echo "amdgpu-firmware: copied $name sha256 $(sha256sum "$dest/$name" | cut -d' ' -f1)"
        copied=$((copied+1))
    elif printf '%s\n' "${allowed_missing[@]}" | grep -qxF -- "$name"; then
        echo "amdgpu-firmware: absent, allowed: $name"
    else
        echo "amdgpu-firmware: FAIL $name is named but not in linux-firmware"
        bad=$((bad+1))
    fi
done

if [ "$bad" -ne 0 ]; then echo "amdgpu-firmware: $bad missing file(s)"; exit 1; fi
echo "amdgpu-firmware: $copied file(s) installed in $dest/amdgpu"
