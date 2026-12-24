#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# nvme-disk-test.sh: the NVMe stand-in layouts of os/image/nvme-disk.py read back by an independent
# reader, util-linux's partx (libblkid's GPT prober, which checks both CRCs; the builder's Debian
# bookworm package). Run by os/build.sh selftest, check 21, in the builder container.
#
# Judged per layout, on a 512 MiB sparse file: partx lists exactly the expected partitions with
# the type GUIDs and names of the table below (written here, not taken from nvme-disk.py), and the
# starts and sizes nvme-disk.py printed; every start 1 MiB aligned. "blank": partx finds no table
# and blkid -p no PTTYPE. "bazzite-free": the free region printed lies after the last partition and
# the last partition ends before the disk's middle. The default (no layout) prints what "ariel"
# prints. A disk too small for "windows" (64 MiB) is refused with nothing written.
# Controls: both GPT headers' CRC fields changed -> partx lists nothing (so it does check CRCs and
# the comparison fails); the "bazzite" image judged as "bazzite-free" fails the free-space check.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
nd="python3 -I $here/nvme-disk.py"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
bad=0
pass() { echo "PASS nvme-disk: $*"; }
fail() { echo "FAIL nvme-disk: $*"; bad=$((bad + 1)); }

ESP=c12a7328-f81f-11d2-ba4b-00a0c93ec93b; LIN=0fc63daf-8483-4772-8e79-3d69d8477de4
MSR=e3c9e316-0b5c-4db8-817d-f92df00215ae; BAS=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
REC=de94bba4-06d1-4d40-a16a-bfd50179d6ac
declare -A want=(
    [ariel]="$ESP|ARIELBOOT stand-in $LIN|ARIEL-DATA stand-in $LIN|Bazzite stand-in"
    [windows]="$ESP|EFI system partition $MSR|Microsoft reserved partition $BAS|Basic data partition $REC|Windows recovery stand-in"
    [bazzite]="$ESP|EFI System Partition $LIN|Bazzite /boot stand-in $LIN|Bazzite btrfs stand-in"
    [bazzite-free]="$ESP|EFI System Partition $LIN|Bazzite /boot stand-in $LIN|Bazzite btrfs stand-in")

read_parts() {   # $1 image: "start sectors type|name" per partition, from partx
    partx -g -P -o START,SECTORS,TYPE,NAME "$1" 2>/dev/null | while read -r line; do
        eval "$line"; echo "$START $SECTORS $TYPE|$NAME"; done
}
judge() {   # $1 image, $2 layout, $3 nvme-disk.py's output: 0 when partx agrees with both
    local got exp="" i=0 g e
    got="$(read_parts "$1")"
    while read -r p first n; do
        [ "${p#p}" != "$p" ] || continue
        e="$(sed 's/ \([0-9a-f]\{8\}-\)/\n\1/g' <<<"${want[$2]}" | sed -n "$(( ${p#p} ))p")"
        [ -n "$e" ] || return 1
        [ $(( first % 2048 )) -eq 0 ] || return 1
        exp+="$first $n $e"$'\n'
    done <<<"$3"
    [ "$(sed -n '$=' <<<"$got")" = "$(sed 's/ \([0-9a-f]\{8\}-\)/\n\1/g' <<<"${want[$2]}" | sed -n '$=')" ] || return 1
    [ "$got" = "${exp%$'\n'}" ] || return 1
    if [ "$2" = bazzite-free ]; then
        local sectors=$(( $(stat -c %s "$1") / 512 )) last free_first
        last="$(tail -1 <<<"$got" | awk '{print $1 + $2 - 1}')"
        free_first="$(awk '$1 == "free" {print $2}' <<<"$3")"
        [ -n "$free_first" ] && [ "$free_first" -eq $(( last + 1 )) ] && [ "$last" -lt $(( sectors / 2 )) ] || return 1
    fi
    return 0
}

for l in ariel windows bazzite bazzite-free; do
    truncate -s 512M "$t/$l.img"
    if ! out="$($nd "$t/$l.img" "$l" 2>&1)"; then fail "$l: nvme-disk.py failed: $out"; continue; fi
    printf '%s\n' "$out" > "$t/$l.out"
    if judge "$t/$l.img" "$l" "$out"; then
        pass "$l: partx reads $(read_parts "$t/$l.img" | wc -l) partitions, types, names, starts and sizes as expected"
    else fail "$l: partx '$(read_parts "$t/$l.img" | tr '\n' ';')', nvme-disk.py '$(tr '\n' ';' <<<"$out")'"; fi
done

truncate -s 512M "$t/default.img"
if [ "$($nd "$t/default.img" 2>&1 | awk '{print $1, $2, $3}')" = "$(awk '{print $1, $2, $3}' "$t/ariel.out")" ]; then
    pass "no layout argument prints the ariel layout (judgement 16's call unchanged)"
else fail "the default layout differs from ariel"; fi

truncate -s 512M "$t/blank.img"; $nd "$t/bazzite.img" bazzite >/dev/null; cp "$t/bazzite.img" "$t/blank.img"
if $nd "$t/blank.img" blank >/dev/null 2>&1 && [ -z "$($nd "$t/blank.img" blank 2>&1)" ] &&
   ! partx -g -P "$t/blank.img" >/dev/null 2>&1 && [ -z "$(blkid -p -o value -s PTTYPE "$t/blank.img" 2>/dev/null)" ]; then
    pass "blank: a disk that held the bazzite layout has no partition table left (partx, blkid -p)"
else fail "blank: a table is still read: $(blkid -p -o value -s PTTYPE "$t/blank.img" 2>&1)"; fi

truncate -s 64M "$t/small.img"
if ! $nd "$t/small.img" windows >/dev/null 2>&1 && [ "$(tr -d '\0' < "$t/small.img" | wc -c)" = 0 ]; then
    pass "windows on a 64 MiB disk is refused, nothing written"
else fail "windows on a 64 MiB disk: not refused, or bytes written"; fi

# Control 1: both headers' CRC32 (offset 16 of LBA 1 and of the last LBA) changed.
cp "$t/windows.img" "$t/crc.img"
sectors=$(( $(stat -c %s "$t/crc.img") / 512 ))
for lba in 1 $(( sectors - 1 )); do
    printf '\xde\xad\xbe\xef' | dd of="$t/crc.img" bs=1 seek=$(( lba * 512 + 16 )) conv=notrunc status=none
done
if [ -z "$(read_parts "$t/crc.img")" ] && ! judge "$t/crc.img" windows "$(cat "$t/windows.out")"; then
    pass "control: both GPT headers' CRCs broken: partx lists nothing and the judge fails"
else fail "control: broken CRCs still read: $(read_parts "$t/crc.img" | tr '\n' ';')"; fi

# Control 2: the bazzite image (its btrfs to the disk's end) judged as bazzite-free.
if ! judge "$t/bazzite.img" bazzite-free "$(sed '$a free 0 0' "$t/bazzite.out")"; then
    pass "control: a layout with no free space fails the bazzite-free judge"
else fail "control: the bazzite layout passes as bazzite-free"; fi

echo "nvme-disk-test: $bad failure(s)"
[ "$bad" -eq 0 ]
