#!/bin/sh
# SPDX-License-Identifier: MIT
# Project Ariel - power track, S6: debugfs for the reading's cases (research/bc250-power-telemetry-reading.md
# section 2, route A, approved 2026-11-27). busybox sh (ArielOS has no bash).
#
#   sh tests/perf/smuread_dbg.sh mount     mount debugfs (if it is not mounted yet), then check
#   sh tests/perf/smuread_dbg.sh check     the check alone
#   sh tests/perf/smuread_dbg.sh umount    unmount debugfs (each run's last case)
#
# ArielOS's init mounts no debugfs (os/init/init.c mounts()); the kernel has CONFIG_DEBUG_FS=y
# (os/README/kernel-image/kernel-patches.md). The check reads no file: it only stats them, so it sends nothing to
# the firmware. For each of patch 0002's files (amdgpu_smu_gfxclk_freq, amdgpu_smu_gfxclk_query;
# os/br2-external/patches/linux/0002-*.patch, debugfs_create_file(..., 0444, ...)) every match of
# <root>/dri/*/<file> is resolved to its real directory (dri/0 and dri/128 are symlinks to the
# PCI-named one, drm_debugfs.c lines 401-443): exactly one real path must remain, and its mode must
# be -r--r--r-- (0444). The real path and the mode are printed.
#
# DBG_ROOT=DIR replaces /sys/kernel/debug (offline fakes only; mount and umount then do nothing).
#
# Exit: 0 ok; 1 usage or the mount / umount failed; 4 a file has no or more than one real path, or
# another mode.

root="${DBG_ROOT:-/sys/kernel/debug}"

mounted() { grep -qs " /sys/kernel/debug debugfs " /proc/mounts; }

check() {
    rc=0
    for name in amdgpu_smu_gfxclk_freq amdgpu_smu_gfxclk_query; do
        real=""
        for f in "$root"/dri/*/"$name"; do
            [ -e "$f" ] || continue
            d="$(cd "$(dirname "$f")" && pwd -P)" || continue
            p="$d/$name"
            case " $real " in *" $p "*) ;; *) real="$real $p" ;; esac
        done
        set -- $real
        if [ $# -ne 1 ]; then
            echo "[error] $name: $# real paths under $root/dri/*/ (exactly one expected):$real"
            rc=4
            continue
        fi
        mode="$(ls -lL "$1" | cut -c1-10)"
        if [ "$mode" != "-r--r--r--" ]; then
            echo "[error] $name: mode $mode at $1 (-r--r--r--, 0444, expected)"
            rc=4
            continue
        fi
        echo "[ok] $name: one real path $1, mode $mode"
    done
    return $rc
}

case "$1" in
mount)
    if [ -z "$DBG_ROOT" ]; then
        if mounted; then
            echo "debugfs already mounted at /sys/kernel/debug"
        else
            mount -t debugfs debugfs /sys/kernel/debug || { echo "[error] mount -t debugfs failed"; exit 1; }
            echo "debugfs mounted at /sys/kernel/debug"
        fi
    fi
    check
    ;;
check)
    check
    ;;
umount)
    if [ -z "$DBG_ROOT" ]; then
        if mounted; then
            umount /sys/kernel/debug || { echo "[error] umount /sys/kernel/debug failed"; exit 1; }
            echo "debugfs unmounted"
        else
            echo "debugfs was not mounted"
        fi
        mounted && { echo "[error] debugfs still mounted"; exit 1; }
    fi
    exit 0
    ;;
*)
    echo "usage: sh tests/perf/smuread_dbg.sh mount|check|umount"
    exit 1
    ;;
esac
