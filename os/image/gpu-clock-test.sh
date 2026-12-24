#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The init's GPU clock stage (usr/lib/arielos/gpu-clock-set) on fake /sys trees, offline. Run by
# `os/build.sh selftest` (check 13) in the builder, as a user (not root: the read-only control
# relies on file permissions, which root passes; started as root, as in ariel-dev, it runs itself
# again as uid 65534). QEMU has no AMD GPU, so this is where the writes are judged; the
# board's read-back (OD_VDDC) is judged on the board (research/bc250-gpu-clock-plan.md, A5).
#
#   gpu-clock-test.sh [SCRIPT_DIR]   (default: the rootfs overlay's usr/lib/arielos)
#
# The fake pp_od_clk_voltage is a regular file holding the kernel's text (v6.18
# cyan_skillfish_print_clk_levels: OD_SCLK, OD_VDDC, OD_RANGE). A write replaces its content, so
# "the file is unchanged" means "nothing was written", and a run that writes "vc" then "c" leaves
# "c". Judged:
#   1  the board's case: the built-in pair (1000 1000) gives "vc 0 1000 1000 ok, c ok", exit 0,
#      and the file holds "c" (the last write)
#   2  QEMU's case (a 0x1234 VGA device, no AMD one): "skipped: no amdgpu", exit 2, nothing written
#   3  amdgpu without overdrive (no pp_od_clk_voltage): FAIL, exit 1
# Controls, each must FAIL (exit 1) with the file unchanged: a voltage of 1050; a clock of 2000
# (above the unattended ceiling); a clock of 900 (below OD_RANGE); a malformed pair; no pair file;
# and a file the kernel refuses to write ("vc" fails, so no "c" follows).
# A test run's ceiling (ARIEL_GPU_CEIL, research/bc250-ps5-power-model.md S3): 2000 with the pair
# "2000 1000" gives "vc 0 2000 1000 ok, c ok"; controls, each refused with the file unchanged:
# 2001 MHz under ceiling 2000 (above OD_RANGE's 2000 too, the ceiling's line first), a ceiling of
# 2100, a ceiling that is not a number.
#
# ARIEL_SH: the shell that runs the script (default sh, Debian's dash). The selftest passes the
# image's own busybox through the target's loader when the build tree has it.
set -uo pipefail
if [ "$(id -u)" = 0 ]; then
    if command -v setpriv >/dev/null; then
        exec setpriv --reuid 65534 --regid 65534 --clear-groups bash "$0" "$@"
    fi
    echo "FAIL gpu-clock: started as root with no setpriv: run it as a user (root writes a read-only file, so the refused write cannot be judged)"
    exit 1
fi
shell="${ARIEL_SH:-sh}"
echo "gpu-clock-test: shell '$shell'"
dir="${1:-/work/os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos}"
set_clock="$dir/gpu-clock-set"
builtin_pair="$dir/gpu-clock"
work="$(mktemp -d)"
trap 'chmod -R u+w "$work"; rm -rf "$work"' EXIT
bad=0
pass() { echo "PASS gpu-clock: $*"; }
fail() { echo "FAIL gpu-clock: $*"; bad=$((bad + 1)); }

od_text() {   # the kernel's text for the file, as printed on the board's yaml state
    printf 'OD_SCLK:\n0: 37Mhz *\nOD_VDDC:\n0: 899mV *\nOD_RANGE:\nSCLK:    1000Mhz       2000Mhz\nVDDC:     700mV        1129mV\n'
}
tree() {   # $1 root, $2 vendor, $3 "amdgpu" | "none", $4 "od" | "no-od": a fake /sys
    local r="$1/sys" pci="$1/sys/bus/pci/devices/0000:01:00.0"
    mkdir -p "$pci" "$1/sys/bus/pci/drivers/amdgpu" "$r/class/drm/card0"
    echo "$2" > "$pci/vendor"; echo 0x030000 > "$pci/class"
    [ "$3" = amdgpu ] && ln -s ../../../../bus/pci/drivers/amdgpu "$pci/driver"
    [ "$3" = amdgpu ] && ln -s ../../../bus/pci/devices/0000:01:00.0 "$r/class/drm/card0/device"
    [ "$4" = od ] && od_text > "$pci/pp_od_clk_voltage"
    return 0
}
ceil=""   # ARIEL_GPU_CEIL for run(); empty: not set (the boot's default)
run() {   # $1 root, $2 pair file: sets out, rc
    if [ -n "$ceil" ]; then out="$(ARIEL_GPU_WAIT=0 ARIEL_GPU_CEIL="$ceil" $shell "$set_clock" "$2" "$1" 2>&1)"; rc=$?
    else out="$(ARIEL_GPU_WAIT=0 $shell "$set_clock" "$2" "$1" 2>&1)"; rc=$?; fi
}
od_of() { echo "$1/sys/bus/pci/devices/0000:01:00.0/pp_od_clk_voltage"; }

# 1. The board's case with the built-in pair.
tree "$work/board" 0x1002 amdgpu od
run "$work/board" "$builtin_pair"
if [ "$rc" = 0 ] && grep -q "^card0: vc 0 1000 1000 ok, c ok" <<<"$out" \
   && [ "$(cat "$(od_of "$work/board")")" = c ]; then
    pass "the built-in pair: '$out'"
else fail "the built-in pair: rc $rc, '$out', file '$(head -c 40 "$(od_of "$work/board")")'"; fi

# 2. QEMU's case.
tree "$work/qemu" 0x1234 none no-od
run "$work/qemu" "$builtin_pair"
if [ "$rc" = 2 ] && [ "$out" = "skipped: no amdgpu" ]; then pass "no AMD device: '$out' (exit 2)"
else fail "no AMD device: rc $rc, '$out'"; fi

# 3. amdgpu bound, overdrive off.
tree "$work/nood" 0x1002 amdgpu no-od
run "$work/nood" "$builtin_pair"
if [ "$rc" = 1 ] && grep -q "no pp_od_clk_voltage for 0000:01:00.0 (driver amdgpu)" <<<"$out"; then
    pass "overdrive off: '$out'"
else fail "overdrive off: rc $rc, '$out'"; fi

# Controls: refused, the file unchanged.
refused() {   # $1 what, $2 pair text ("" = no file), $3 expected text in the line
    local root="$work/ctl$((++n))" p
    tree "$root" 0x1002 amdgpu od
    p="$root/pair"; [ -n "$2" ] && printf '%s\n' "$2" > "$p"
    run "$root" "$p"
    if [ "$rc" = 1 ] && grep -qF -- "$3" <<<"$out" && [ "$(cat "$(od_of "$root")")" = "$(od_text)" ]; then
        pass "control: $1 refused, nothing written: '$out'"
    else fail "control: $1: rc $rc, '$out', file changed: $([ "$(cat "$(od_of "$root")")" = "$(od_text)" ] && echo no || echo yes)"; fi
}
n=0
refused "1050 mV" "1000 1050" "refused: 1050 mV, only the board's 1000 mV"
refused "2000 MHz" "2000 1000" "refused: 2000 MHz above the unattended ceiling 1000 MHz"
refused "900 MHz" "900 1000" "refused: 900 MHz outside OD_RANGE 1000-2000"
refused "a malformed pair" "1000 1000mV" "is not 'MHZ MV'"
refused "three words" "1000 1000 1" "is not 'MHZ MV'"
refused "no pair file" "" "is not 'MHZ MV'"

# Control: the kernel refuses the write ("vc" fails): no "c" after it, the file unchanged.
root="$work/ro"
tree "$root" 0x1002 amdgpu od
chmod a-w "$(od_of "$root")"
run "$root" "$builtin_pair"
if [ "$rc" = 1 ] && grep -qF "'vc 0 1000 1000' failed" <<<"$out" && grep -qF "nothing else written" <<<"$out" \
   && [ "$(cat "$(od_of "$root")")" = "$(od_text)" ]; then
    pass "control: a refused 'vc' stops the stage: '$out'"
else fail "control: a refused 'vc': rc $rc, '$out'"; fi

# A test run's ceiling.
ceil=2000
tree "$work/ceil" 0x1002 amdgpu od
printf '2000 1000
' > "$work/ceil/pair"
run "$work/ceil" "$work/ceil/pair"
if [ "$rc" = 0 ] && grep -q "^card0: vc 0 2000 1000 ok, c ok" <<<"$out" && [ "$(cat "$(od_of "$work/ceil")")" = c ]; then
    pass "ARIEL_GPU_CEIL 2000 with 2000 MHz: '$out'"
else fail "ARIEL_GPU_CEIL 2000 with 2000 MHz: rc $rc, '$out'"; fi
refused "2001 MHz under ceiling 2000" "2001 1000" "refused: 2001 MHz above the unattended ceiling 2000 MHz"
ceil=2100
refused "a ceiling of 2100" "2000 1000" "refused: ARIEL_GPU_CEIL 2100 outside 1000-2000"
ceil=fast
refused "a ceiling that is not a number" "1000 1000" "refused: ARIEL_GPU_CEIL 'fast' is not MHz"
ceil=""

echo "gpu-clock-test: $bad failure(s)"
[ "$bad" -eq 0 ]
