#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The NVMe guards of the bring-up and usb-mount (sdk/PROPOSAL-nvme-games.md step 1), offline, on
# a fake blkid and a fake mount. Run by `os/build.sh selftest` (check 19) in the builder, as a
# user. The QEMU test (os/image/qemu-test.sh, judgement 16) boots the image with an emulated NVMe
# disk; this test is where a guard removed is seen to fail, without a second image.
#
#   disk-guard-test.sh [SCRIPT_DIR]   (default: the rootfs overlay's usr/lib/arielos)
#
# The fake blkid answers `-t LABEL=<l> -o device` from a table "<device> <label>", in the table's
# order (an NVMe device listed first: the order the SSD, probed before USB storage, would take).
# Judged:
#   1  ARIEL-DATA on nvme0n1p2 and sda2: find-label prints /dev/sda2, exit 0, and names
#      nvme0n1p2 as refused on stderr
#   2  ARIELBOOT only on nvme0n1p1: nothing printed, exit 3, "only on NVMe: nvme0n1p1, refused"
#   3  a label on no device: nothing printed, exit 1
#   4  usb-mount with MDEV=nvme9n9p9 (ACTION=add): the refusal line, mount never run
# Controls, each must show what the guard prevents:
#   find-label with its nvme* line removed takes /dev/nvme0n1p2 in case 1 and nvme0n1p1 in case 2;
#   usb-mount with its nvme* line removed and its sd* filter widened runs mount on the NVMe
#   device; usb-mount unchanged with MDEV=sdzz (a USB name) runs mount (the fake mount is reached).
# ext1-mount (step 3), on a fake btrfs mount (FAKE_HOMES, FAKE_ARIEL) and umount:
#   5  home/ariel on sdb and nvme0n1p3: nvme0n1p3 shown, every btrfs mount with
#      ro,rescue=nologreplay,subvol=home,nosuid,nodev, sdb never mounted, the bind remounted ro
#   6  only sdb: none, no mount; 7  two NVMe volumes with home: none, no bind; 8  no home
#      subvolume: none; 9  home without ariel, and with ariel a symbolic link: none, home unmounted
#   Controls: its nvme* filter widened mounts /dev/sdb; ro taken out of its options fails the
#   read-only judgement.
# usb-mount's reading state (sdk/PROPOSAL-usb-state.md step 1, 1A), its paths under a temporary
# folder, a fake /proc/mounts kept by the fake mount and umount, a fake /sys/class/block, the label
# and type from FAKE_LABELS, the arrival token from a file the test writes, each slot file renamed
# into place logged by a fake mv:
#   10 an exFAT drive: slot0 written SEEN, MOUNTING, MOUNTED in that order, the label as name, the
#      token the fourth line, the record and the log line as before; a second drive with no label:
#      slot1 "USB drive 2", its own token; a label "-x 100% a\b c": the name line exact
#   11 its removal: slot0, the record and the folder gone, slot1 kept
#   12 a whole disk no driver mounts: SEEN, MOUNTING, FAILED "not exFAT, FAT or NTFS", three mounts
#      tried, the folder gone, the record "failed 0"; its removal deletes slot0, unmounts nothing
#   13 a failed drive's slot taken by another drive: the failed drive's removal leaves slot0
#   14 a partition of no type (a Microsoft reserved one) and a swap partition: no slot file, no
#      record, their mounts tried and logged; an ext4 partition: FAILED
#   15 the system disk's ARIEL-GAMES: slot7
#   16 the slot writes failing (mv): one line logged each, no .slot<N> left
#   17 a reader between a slot write's first line and the rest (a slowed writer) sees only
#      whole files, over 10 to 12
#   and two reads of /proc/sys/kernel/random/uuid differ (the token's source, when readable)
#   Controls: the mv replaced by a write in place, the reader sees a half file (17); the FAILED
#   write removed, case 12's slot0 is not FAILED; the failed record never forgotten, case 13's
#   slot0 deleted; the partition rule removed, case 14's partitions write slot files; ARIEL-GAMES's
#   slot moved to 6, case 15 fails.
#
# ARIEL_SH: the shell that runs the scripts (default sh, Debian's dash). The selftest passes the
# image's own busybox through the target's loader when the build tree has it.
set -uo pipefail
shell="${ARIEL_SH:-sh}"
echo "disk-guard-test: shell '$shell'"
dir="${1:-/work/os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
bad=0
pass() { echo "PASS disk-guard: $*"; }
fail() { echo "FAIL disk-guard: $*"; bad=$((bad + 1)); }

mkdir -p "$work/bin"
# The fake blkid: "-t LABEL=<l>" lists the table's devices with that label, "-t TYPE=<t>" the
# devices of FAKE_TYPES ("<device> <type>") with that type, "-s LABEL" / "-s TYPE" DEV's label
# or type from FAKE_LABELS; anything else, nothing.
cat > "$work/bin/blkid" <<'EOF'
#!/bin/sh
want=""
tag=""
while [ "$#" -gt 0 ]; do
    case "$1" in -t) want="$2"; shift ;; -s) tag="$2"; shift ;; esac
    dev="$1"
    shift
done
# "-s PARTUUID -o value DEV": the table's third column for DEV (find-label --partuuid)
if [ "$tag" = PARTUUID ]; then
    while read -r d l u; do [ "$d" = "$dev" ] && [ -n "$u" ] && { echo "$u"; exit 0; }; done < "$FAKE_TABLE"
    exit 2
fi
# "-o value -s LABEL|TYPE DEV" (usb-mount): DEV's field of FAKE_LABELS ("<device>|<label>|<type>"),
# as is (util-linux prints the value unescaped in this mode); none: nothing, exit 2
if [ "$tag" = LABEL ] || [ "$tag" = TYPE ]; then
    f=2; [ "$tag" = TYPE ] && f=3
    v="$(grep -F "$dev|" "${FAKE_LABELS:-/dev/null}" | grep "^$dev|" | head -1 | cut -d'|' -f"$f")"
    [ -n "$v" ] || exit 2
    printf '%s\n' "$v"
    exit 0
fi
case "$want" in
    LABEL=*) table="$FAKE_TABLE"; want="${want#LABEL=}" ;;
    TYPE=*) table="$FAKE_TYPES"; want="${want#TYPE=}" ;;
    *) exit 2 ;;
esac
found=1
while read -r d l _; do
    [ "$l" = "$want" ] && { echo "$d"; found=0; }
done < "$table"
exit "$found"
EOF
# The fake mount: records its arguments, succeeds. A btrfs mount (ext1-mount's) succeeds only for
# a device named in FAKE_HOMES (a volume with a home subvolume), and leaves in its target what
# FAKE_ARIEL says of that device: "<name> dir" an ariel folder, "<name> link" a symbolic link.
# Another typed mount (usb-mount's) fails when FAKE_MOUNT_FAIL is set (no driver takes the drive),
# else adds "<device> <target> <type> ro 0 0" to FAKE_PROCMOUNTS when that is set (its /proc/mounts).
cat > "$work/bin/mount" <<'EOF'
#!/bin/sh
echo "mount $*" >> "$FAKE_MOUNTS"
typ=""; prev=""
for a in "$@"; do [ "$prev" = -t ] && typ="$a"; prev="$a"; dev="$tgt"; tgt="$a"; done
case "$typ" in
    btrfs)
        grep -qx "${dev##*/}" "$FAKE_HOMES" 2>/dev/null || exit 32
        case "$(grep "^${dev##*/} " "$FAKE_ARIEL" 2>/dev/null | cut -d' ' -f2)" in
            dir) mkdir -p "$tgt/ariel" ;;
            link) ln -s /etc "$tgt/ariel" ;;
        esac
        ;;
    "") ;;
    *)
        [ -n "${FAKE_MOUNT_FAIL:-}" ] && exit 32
        [ -n "${FAKE_PROCMOUNTS:-}" ] && echo "$dev $tgt $typ ro 0 0" >> "$FAKE_PROCMOUNTS"
        ;;
esac
exit 0
EOF
# The fake umount: records its arguments, empties the folder (what a real unmount shows), takes its
# line out of FAKE_PROCMOUNTS when that is set, succeeds.
cat > "$work/bin/umount" <<'EOF'
#!/bin/sh
echo "umount $*" >> "$FAKE_MOUNTS"
for a in "$@"; do tgt="$a"; done
rm -rf "$1/ariel"
if [ -n "${FAKE_PROCMOUNTS:-}" ]; then
    grep -v " $tgt " "$FAKE_PROCMOUNTS" > "$FAKE_PROCMOUNTS.new"
    cat "$FAKE_PROCMOUNTS.new" > "$FAKE_PROCMOUNTS"
fi
exit 0
EOF
# The fake mv (usb-mount's slot files): a file renamed over a slot file (its source .slot<N>) has
# its content logged to FAKE_SLOTLOG as "slot<N>: <line>|<line>|<line>|<line>|", then the real mv
# runs; with FAKE_MV_FAIL set it fails instead (a write that cannot complete).
cat > "$work/bin/mv" <<'EOF'
#!/bin/sh
for a in "$@"; do src="$dst"; dst="$a"; done
case "${src##*/}" in
    .slot*)
        [ -n "${FAKE_MV_FAIL:-}" ] && exit 1
        [ -n "${FAKE_SLOTLOG:-}" ] && echo "${dst##*/}: $(tr '\n' '|' < "$src")" >> "$FAKE_SLOTLOG" ;;
esac
exec "$FAKE_REALMV" "$@"
EOF
# The peek: a reader that looks at every slot file while a write is under way (the slow writer
# below calls it between a file's first line and the rest), logging each to FAKE_PEEKS.
cat > "$work/bin/peek" <<'EOF'
#!/bin/sh
for f in "$FAKE_REC"/slot*; do
    [ -f "$f" ] && echo "${f##*/}: $(tr '\n' '|' < "$f")" >> "$FAKE_PEEKS"
done
exit 0
EOF
chmod 0755 "$work/bin/blkid" "$work/bin/mount" "$work/bin/umount" "$work/bin/mv" "$work/bin/peek"
export FAKE_REALMV="$(command -v mv)"
printf '/dev/nvme0n1p1 ARIELBOOT\n/dev/nvme0n1p2 ARIEL-DATA\n/dev/nvme0n1p3 BAZZITE\n/dev/sda2 ARIEL-DATA\n' > "$work/table"
export FAKE_TABLE="$work/table" FAKE_MOUNTS="$work/mounts" PATH="$work/bin:$PATH"

fl() {   # $1 script, $2 label: sets out, err, rc
    out="$($shell "$1" "$2" 2>"$work/err")"; rc=$?; err="$(cat "$work/err")"
}
# The guard removed: find-label without its nvme* case line.
sed '/^        nvme\*) nvme=/d' "$dir/find-label" > "$work/find-label-noguard"
if cmp -s "$dir/find-label" "$work/find-label-noguard"; then
    fail "the control's copy: no nvme* line removed from find-label"
fi

fl "$dir/find-label" ARIEL-DATA
if [ "$rc" = 0 ] && [ "$out" = /dev/sda2 ] && [ "$err" = "ARIEL-DATA also on NVMe: nvme0n1p2, refused" ]; then
    pass "ARIEL-DATA on nvme0n1p2 and sda2 (NVMe first): /dev/sda2, '$err'"
else fail "ARIEL-DATA on both: rc $rc, out '$out', err '$err'"; fi
fl "$work/find-label-noguard" ARIEL-DATA
if [ "$out" = /dev/nvme0n1p2 ]; then
    pass "control: without the nvme* line find-label takes /dev/nvme0n1p2"
else fail "control: without the guard: rc $rc, out '$out'"; fi

fl "$dir/find-label" ARIELBOOT
if [ "$rc" = 3 ] && [ -z "$out" ] && [ "$err" = "ARIELBOOT only on NVMe: nvme0n1p1, refused" ]; then
    pass "ARIELBOOT only on nvme0n1p1: nothing taken, exit 3, '$err'"
else fail "ARIELBOOT only on NVMe: rc $rc, out '$out', err '$err'"; fi
fl "$work/find-label-noguard" ARIELBOOT
if [ "$out" = /dev/nvme0n1p1 ]; then
    pass "control: without the nvme* line find-label takes /dev/nvme0n1p1"
else fail "control: without the guard: rc $rc, out '$out'"; fi

fl "$dir/find-label" ARIEL-NONE
if [ "$rc" = 1 ] && [ -z "$out" ] && [ -z "$err" ]; then
    pass "a label on no device: nothing, exit 1"
else fail "a label on no device: rc $rc, out '$out', err '$err'"; fi

# The system disk (sdk/PROPOSAL-ssd-install.md step 2b): find-label --partuuid GUID (the bring-up's
# ariel.bootpart) and --disk NAME (ARIEL-DATA on the ESP's disk), on a table of four USB disks and
# the NVMe: sda and sdb with their own GUIDs, sdc and sdd written from one image and never booted
# (the same GUID). Partitions' parents from a fake /sys/class/block (FL_SYS).
GA=11111111-1111-4111-8111-111111111111; GB=22222222-2222-4222-8222-222222222222
GS=33333333-3333-4333-8333-333333333333; GN=44444444-4444-4444-8444-444444444444
printf '%s\n' "/dev/nvme0n1p1 ARIELBOOT $GN" "/dev/nvme0n1p2 ARIEL-DATA" "/dev/sda1 ARIELBOOT $GA" \
    "/dev/sda2 ARIEL-DATA" "/dev/sdb1 ARIELBOOT $GB" "/dev/sdb2 ARIEL-DATA" "/dev/sdc1 ARIELBOOT $GS" \
    "/dev/sdd1 ARIELBOOT $GS" > "$work/systable"
for p in nvme0n1/nvme0n1p1 nvme0n1/nvme0n1p2 sda/sda1 sda/sda2 sdb/sdb1 sdb/sdb2 sdc/sdc1 sdd/sdd1; do
    mkdir -p "$work/sys/$p" && ln -s "$p" "$work/sys/${p#*/}"
done
sd() {   # $1 script, then find-label's arguments: sets out, err, rc (the system disk table)
    local s="$1"; shift
    out="$(FAKE_TABLE="$work/systable" FL_SYS="$work/sys" $shell "$s" "$@" 2>"$work/err")"; rc=$?; err="$(cat "$work/err")"
}
sd "$dir/find-label" ARIELBOOT --partuuid "$GB"
if [ "$rc" = 0 ] && [ "$out" = /dev/sdb1 ] && [ "$err" = "ARIELBOOT also on NVMe: nvme0n1p1, refused" ]; then
    pass "--partuuid: the ARIELBOOT with that GUID (/dev/sdb1, not the first one, sda1), '$err'"
else fail "--partuuid GB: rc $rc, out '$out', err '$err'"; fi
sd "$dir/find-label" ARIELBOOT --partuuid "$GS"
if [ "$rc" = 4 ] && [ -z "$out" ] && [ "$err" = "ARIELBOOT with PARTUUID $GS on several devices: sdc1 sdd1" ]; then
    pass "--partuuid on two disks of one image: nothing taken, exit 4, '$err'"
else fail "--partuuid GS: rc $rc, out '$out', err '$err'"; fi
sd "$dir/find-label" ARIELBOOT --partuuid "$GN"
if [ "$rc" = 3 ] && [ -z "$out" ] && [ "$err" = "ARIELBOOT only on NVMe: nvme0n1p1, refused" ]; then
    pass "--partuuid of the NVMe's ESP: refused, exit 3, '$err'"
else fail "--partuuid GN: rc $rc, out '$out', err '$err'"; fi
sd "$dir/find-label" ARIELBOOT --partuuid 55555555-5555-4555-8555-555555555555
if [ "$rc" = 1 ] && [ -z "$out" ]; then
    pass "--partuuid of no device: nothing, exit 1"
else fail "--partuuid unknown: rc $rc, out '$out', err '$err'"; fi
sd "$dir/find-label" ARIEL-DATA --disk sdb
if [ "$rc" = 0 ] && [ "$out" = /dev/sdb2 ] && [ "$err" = "ARIEL-DATA also on NVMe: nvme0n1p2, refused" ]; then
    pass "--disk sdb: /dev/sdb2 (not sda2, found first), '$err'"
else fail "--disk sdb: rc $rc, out '$out', err '$err'"; fi
sd "$dir/find-label" ARIEL-DATA --disk sdc
if [ "$rc" = 1 ] && [ -z "$out" ]; then
    pass "--disk sdc (no ARIEL-DATA there): nothing, exit 1, not 'only on NVMe'"
else fail "--disk sdc: rc $rc, out '$out', err '$err'"; fi
# Controls: each filter removed from a copy, its case takes the wrong device.
ctl_fl() {   # $1 name, $2 sed, $3 expected out of the copy, then find-label's arguments
    local n="$1" e="$2" want="$3"; shift 3
    sed "$e" "$dir/find-label" > "$work/fl-$n"
    if cmp -s "$dir/find-label" "$work/fl-$n"; then fail "control $n: the change did not apply"; return; fi
    sd "$work/fl-$n" "$@"
    if [ "$out" = "$want" ]; then pass "control: find-label with $n takes '$want'"
    else fail "control $n: rc $rc, out '$out' (expected '$want')"; fi
}
ctl_fl "no GUID filter" '/PARTUUID -o value "$d"/d' "" ARIELBOOT --partuuid "$GB"
ctl_fl "no several-devices check" 's/if \[ -n "$uuid" \] && \[ "$#" -gt 1 \]; then/if false; then/' /dev/sdc1 ARIELBOOT --partuuid "$GS"
ctl_fl "no disk filter" 's/if \[ -n "$disk" \] && \[ "$(basename/if false \&\& [ "$(basename/' /dev/sda2 ARIEL-DATA --disk sdb

um() {   # $1 script, $2 MDEV: sets out, rc; the fake mount's calls in $work/mounts
    rm -f "$work/mounts"
    out="$(ACTION=add MDEV="$2" $shell "$1" 2>&1)"; rc=$?
}
# usb-mount logs to /run/ariel/init.log; the copies here log to $work/log (that line changed only).
sed "s|^LOG=/run/ariel/init.log$|LOG=$work/log|" "$dir/usb-mount" > "$work/usb-mount"
um "$work/usb-mount" nvme9n9p9
if [ "$rc" = 0 ] && [ ! -e "$work/mounts" ] && grep -qx "ARIEL-USB: nvme9n9p9: an NVMe device, never mounted here" "$work/log"; then
    pass "usb-mount with MDEV=nvme9n9p9: '$(cat "$work/log")', mount never run"
else fail "usb-mount with an NVMe device: rc $rc, log '$(cat "$work/log" 2>/dev/null)', mounts '$(cat "$work/mounts" 2>/dev/null)'"; fi
um "$work/usb-mount" sdzz
if grep -q "^mount -t exfat -o ro,nosuid,nodev,iocharset=utf8 /dev/sdzz /mnt/usb0$" "$work/mounts" 2>/dev/null; then
    pass "control: usb-mount with MDEV=sdzz reaches the fake mount ($(head -1 "$work/mounts"))"
else fail "control: usb-mount with sdzz did not run mount: '$(cat "$work/mounts" 2>/dev/null)' $out"; fi
sed -e '/^    nvme\*) say /d' -e 's/^    sd\*) ;;$/    *) ;;/' "$work/usb-mount" > "$work/usb-mount-noguard"
um "$work/usb-mount-noguard" nvme9n9p9
if grep -q "^mount -t exfat .* /dev/nvme9n9p9 /mnt/usb0$" "$work/mounts" 2>/dev/null; then
    pass "control: usb-mount without its nvme* line and sd* filter runs mount on /dev/nvme9n9p9"
else fail "control: usb-mount without the guard: '$(cat "$work/mounts" 2>/dev/null)'"; fi

# usb-mount's reading state (sdk/PROPOSAL-usb-state.md step 1, 1A): its log, records and slot files,
# mount points, /proc/mounts, /sys/class/block, the system disk's name, the games-unready mark and
# the arrival token moved under $work (those eight lines changed only). Node names no real disk
# has (a container's /sys may list sda..sdh); the partitions' parents from a fake /sys tree.
st="$work/st"
fsys="$work/fsys"
sed -e "s|^LOG=/run/ariel/init.log$|LOG=$work/log|" -e "s|^REC=/run/ariel/usb$|REC=$st/usb|" \
    -e "s|^MNT=/mnt$|MNT=$st/mnt|" -e "s|^MOUNTS=/proc/mounts$|MOUNTS=$st/mounts|" \
    -e "s|^SYS=/sys/class/block$|SYS=$fsys|" -e "s|^SYSDISK=/run/ariel/system-disk$|SYSDISK=$work/sysdisk|" \
    -e "s|^UNREADY=/run/ariel/games-unready$|UNREADY=$work/unready|" \
    -e "s|^TOKEN=/proc/sys/kernel/random/uuid$|TOKEN=$work/token|" "$dir/usb-mount" > "$work/usb-mount-st"
[ "$(diff "$dir/usb-mount" "$work/usb-mount-st" | grep -c '^>')" = 8 ] || fail "the usb-mount state copy: not exactly its eight path lines changed"
# disk sdzq: sdzq1 a Microsoft reserved partition (no type), sdzq2 swap, sdzq3 ext4; the system
# disk sdzg: sdzg3 its ARIEL-GAMES
for p in sdzq/sdzq1 sdzq/sdzq2 sdzq/sdzq3 sdzg/sdzg3; do
    mkdir -p "$fsys/$p" && : > "$fsys/$p/partition" && ln -s "$p" "$fsys/${p#*/}"
done
echo sdzg > "$work/sysdisk"
printf '%s\n' "/dev/sdzx1|MY GAMES|exfat" "/dev/sdzq2||swap" "/dev/sdzq3|LINUX|ext4" "/dev/sdzg3|ARIEL-GAMES|exfat" \
    '/dev/sdzo|-x 100% a\b c|exfat' > "$work/labels"
st_reset() {
    rm -rf "$st" "$work/log" "$work/mounts" "$work/slotlog" "$work/peeks"
    mkdir -p "$st/mnt"
    : > "$st/mounts"
}
mvfail=""
us() {   # $1 add|remove, $2 MDEV, $3 script, $4 FAKE_MOUNT_FAIL ("" or 1), $5 the arrival token
    [ -n "${5:-}" ] && echo "$5" > "$work/token"
    ACTION="$1" MDEV="$2" FAKE_MOUNT_FAIL="${4:-}" FAKE_PROCMOUNTS="$st/mounts" FAKE_LABELS="$work/labels" FAKE_MV_FAIL="$mvfail" \
        FAKE_SLOTLOG="$work/slotlog" FAKE_PEEKS="$work/peeks" FAKE_REC="$st/usb" $shell "$3" > /dev/null 2>&1
}
slotf() { [ -f "$st/usb/slot$1" ] && tr '\n' '|' < "$st/usb/slot$1"; }   # a slot file as one line
# 10. an exFAT drive: SEEN, MOUNTING, MOUNTED in that order, each a whole file, the label as name,
#     the arrival's token the fourth line
st_reset
us add sdzx1 "$work/usb-mount-st" "" T1
want="slot0: SEEN|MY GAMES||T1|;slot0: MOUNTING|MY GAMES||T1|;slot0: MOUNTED|MY GAMES||T1|;"
got="$(tr '\n' ';' 2>/dev/null < "$work/slotlog")"
if [ "$got" = "$want" ] && [ "$(slotf 0)" = "MOUNTED|MY GAMES||T1|" ] && [ "$(cat "$st/usb/sdzx1" 2>/dev/null)" = 0 ] &&
   grep -qx "/dev/sdzx1 $st/mnt/usb0 exfat ro 0 0" "$st/mounts" && [ -d "$st/mnt/usb0" ] &&
   grep -qx "ARIEL-USB: sdzx1: exfat at $st/mnt/usb0, read only" "$work/log"; then
    pass "usb-mount, an exFAT drive labelled 'MY GAMES': slot0 written $got the record 0, the log line kept"
else fail "usb-mount, an exFAT drive: slot writes '$got' (expected '$want'), slot0 '$(slotf 0)', log '$(cat "$work/log" 2>/dev/null)'"; fi
#     a second drive with no label: slot1, named by its slot ("USB drive 2", the Settings page's
#     numbering), its own token
us add sdzy "$work/usb-mount-st" "" T2
if [ "$(slotf 1)" = "MOUNTED|USB drive 2||T2|" ] && [ "$(slotf 0)" = "MOUNTED|MY GAMES||T1|" ]; then
    pass "usb-mount, a second drive with no label: slot1 'MOUNTED|USB drive 2||T2|', slot0 unchanged"
else fail "usb-mount, a second drive: slot1 '$(slotf 1)', slot0 '$(slotf 0)'"; fi
#     a label with a leading dash, a space, % and a backslash: the name line exactly the label
us add sdzo "$work/usb-mount-st" "" T3
if [ "$(sed -n 2p "$st/usb/slot2" 2>/dev/null)" = '-x 100% a\b c' ]; then
    pass "usb-mount, the label '-x 100% a\\b c': the name line exact"
else fail "usb-mount, an odd label: the name line '$(sed -n 2p "$st/usb/slot2" 2>/dev/null)'"; fi
# 11. its removal: the slot file, the record and the folder gone, the other drive's slot kept
us remove sdzx1 "$work/usb-mount-st"
if [ ! -e "$st/usb/slot0" ] && [ ! -e "$st/usb/sdzx1" ] && [ ! -e "$st/mnt/usb0" ] && [ "$(slotf 1)" = "MOUNTED|USB drive 2||T2|" ] &&
   ! grep -q " $st/mnt/usb0 " "$st/mounts" && grep -qx "ARIEL-USB: sdzx1: removed, /mnt/usb0 detached" "$work/log"; then
    pass "usb-mount, the removal: slot0, its record and /mnt/usb0 gone, slot1 kept"
else fail "usb-mount, the removal: slot0 '$(slotf 0)', record '$(cat "$st/usb/sdzx1" 2>/dev/null)', slot1 '$(slotf 1)', log '$(tail -1 "$work/log")'"; fi
# 12. a whole disk no driver mounts (no type): SEEN, MOUNTING, FAILED with the reason, the three
#     drivers tried, the folder gone, the record not a bare number (usb-write takes one as a slot's
#     node); its removal deletes the slot file
st_reset
us add sdzz9 "$work/usb-mount-st" 1 T4
want="slot0: SEEN|USB drive 1||T4|;slot0: MOUNTING|USB drive 1||T4|;slot0: FAILED|USB drive 1|not exFAT, FAT or NTFS|T4|;"
got="$(tr '\n' ';' 2>/dev/null < "$work/slotlog")"
if [ "$got" = "$want" ] && [ "$(slotf 0)" = "FAILED|USB drive 1|not exFAT, FAT or NTFS|T4|" ] && [ ! -e "$st/mnt/usb0" ] &&
   [ "$(grep -c '^mount -t' "$work/mounts")" = 3 ] && [ "$(cat "$st/usb/sdzz9" 2>/dev/null)" = "failed 0" ] &&
   grep -qx "ARIEL-USB: sdzz9: not exFAT, FAT or NTFS, not mounted" "$work/log"; then
    pass "usb-mount, a whole disk no driver mounts: slot0 written $got 3 mounts tried, the folder gone, the record 'failed 0'"
else fail "usb-mount, a whole disk no driver mounts: slot writes '$got', slot0 '$(slotf 0)', record '$(cat "$st/usb/sdzz9" 2>/dev/null)', folder $(ls -d "$st/mnt/usb0" 2>/dev/null)"; fi
us remove sdzz9 "$work/usb-mount-st"
if [ ! -e "$st/usb/slot0" ] && [ ! -e "$st/usb/sdzz9" ] && ! grep -q '^umount' "$work/mounts" &&
   grep -qx "ARIEL-USB: sdzz9: removed, it was not mounted" "$work/log"; then
    pass "usb-mount, the failed drive's removal: its slot file and record gone, nothing unmounted"
else fail "usb-mount, the failed drive's removal: slot0 '$(slotf 0)', record '$(cat "$st/usb/sdzz9" 2>/dev/null)', mounts '$(tr '\n' ';' < "$work/mounts")'"; fi
# 13. a failed drive's slot taken by another drive: the failed one's record forgotten, so its
#     removal leaves the other drive's slot file
taken_kept() {   # $1 copy
    st_reset
    us add sdzz9 "$1" 1 T5
    us add sdzx1 "$1" "" T6
    us remove sdzz9 "$1"
    [ "$(slotf 0)" = "MOUNTED|MY GAMES||T6|" ] && [ ! -e "$st/usb/sdzz9" ] && [ "$(cat "$st/usb/sdzx1" 2>/dev/null)" = 0 ]
}
if taken_kept "$work/usb-mount-st"; then
    pass "usb-mount, a failed drive's slot taken by another: its removal leaves slot0 'MOUNTED|MY GAMES||T6|'"
else fail "usb-mount, a failed drive's slot taken: slot0 '$(slotf 0)', records $(ls "$st/usb" | tr '\n' ' ')"; fi
# 14. partitions: one of no type (a GPT disk's Microsoft reserved partition) and a swap area get no
#     slot file (their mounts still tried and logged, no record); an ext4 partition gets FAILED
parts() {   # $1 copy: sets got (the slot writes of sdzq1 then sdzq2), mt (their mount calls)
    st_reset
    us add sdzq1 "$1" 1 T7
    us add sdzq2 "$1" 1 T8
    got="$(tr '\n' ';' 2>/dev/null < "$work/slotlog")"
    mt="$(grep -c '^mount -t' "$work/mounts")"
}
parts "$work/usb-mount-st"
if [ -z "$got" ] && [ ! -e "$st/usb/slot0" ] && [ "$mt" = 6 ] && [ ! -e "$st/usb/sdzq1" ] && [ ! -e "$st/usb/sdzq2" ] &&
   [ "$(grep -c "not exFAT, FAT or NTFS, not mounted" "$work/log")" = 2 ]; then
    pass "usb-mount, a partition of no type and a swap partition: no slot file, no record, $mt mounts tried, both logged"
else fail "usb-mount, the silent partitions: slot writes '$got', mounts $mt, records $(ls "$st/usb" | tr '\n' ' ')"; fi
st_reset
us add sdzq3 "$work/usb-mount-st" 1 T9
if [ "$(slotf 0)" = "FAILED|LINUX|not exFAT, FAT or NTFS|T9|" ] && [ "$(cat "$st/usb/sdzq3" 2>/dev/null)" = "failed 0" ]; then
    pass "usb-mount, an ext4 partition: slot0 '$(slotf 0)'"
else fail "usb-mount, an ext4 partition: slot0 '$(slotf 0)'"; fi
# 14b. a partition of no type that mounts after all (blkid read no type, the mount found one), in a
#      slot a failed drive left: it claims the slot and writes MOUNTED; the failed record is forgotten
quiet_mounts() {   # $1 copy
    st_reset
    us add sdzz9 "$1" 1 T5
    us add sdzq1 "$1" "" T12
    [ "$(slotf 0)" = "MOUNTED|USB drive 1||T12|" ] && [ ! -e "$st/usb/sdzz9" ] && [ "$(cat "$st/usb/sdzq1" 2>/dev/null)" = 0 ]
}
if quiet_mounts "$work/usb-mount-st"; then
    pass "usb-mount, a partition of no type that mounts: slot0 'MOUNTED|USB drive 1||T12|', the failed record forgotten"
else fail "usb-mount, a partition of no type that mounts: slot0 '$(slotf 0)', records $(ls "$st/usb" | tr '\n' ' ')"; fi
# 15. the system disk's ARIEL-GAMES: its slot file is slot7
st_reset
us add sdzg3 "$work/usb-mount-st" "" T10
if [ "$(slotf 7)" = "MOUNTED|ARIEL-GAMES||T10|" ] && [ ! -e "$st/usb/slot0" ]; then
    pass "usb-mount, the system disk's ARIEL-GAMES: slot7 '$(slotf 7)'"
else fail "usb-mount, ARIEL-GAMES: slot7 '$(slotf 7)', $(ls "$st/usb" | tr '\n' ' ')"; fi
# 16. a slot write that fails (its mv): one line logged per write, no temporary file left
st_reset
mvfail=1
us add sdzx1 "$work/usb-mount-st" "" T11
mvfail=""
if [ "$(grep -c '^ARIEL-USB: sdzx1: slot0 not written' "$work/log")" = 3 ] && [ -z "$(ls -A "$st/usb" | grep '^\.slot')" ] &&
   [ ! -e "$st/usb/slot0" ] && grep -qx "ARIEL-USB: sdzx1: exfat at $st/mnt/usb0, read only" "$work/log"; then
    pass "usb-mount, the slot writes failing: 3 lines logged, no .slot0 left, the drive still mounted"
else fail "usb-mount, the slot writes failing: log '$(tr '\n' ';' < "$work/log")', $(ls -A "$st/usb" | tr '\n' ' ')"; fi
# 17. a reader never sees half a slot file: the writer slowed (its first line, then the peek reads
#     every slot file, then the rest: a reader scheduled between two writes), over cases 10 to 12.
#     The slow writer replaces the printf of the slot write only (one line changed).
echo 'slow4() { echo "$1"; peek; echo "$2"; echo "$3"; echo "$4"; }' > "$work/slow4"
sed -e "1a . $work/slow4" \
    -e 's|^    printf .* \(> "\$REC/\.slot\$n" && mv \)|    slow4 "$1" "$name" "${2:-}" "$token" \1|' "$work/usb-mount-st" > "$work/usb-mount-slow"
[ "$(diff "$work/usb-mount-st" "$work/usb-mount-slow" | grep -c '^>')" = 2 ] || fail "the slow writer's copy: not its two lines"
peeks_whole() {   # $1 copy: cases 10-12 run on it; every peek a whole file (four lines), and some peeks
    st_reset
    us add sdzx1 "$1" "" T1; us add sdzy "$1" "" T2; us remove sdzx1 "$1"; us add sdzz9 "$1" 1 T4
    [ -s "$work/peeks" ] && ! awk -F'|' 'NF != 5 { bad = 1 } END { exit !bad }' "$work/peeks"
}
if peeks_whole "$work/usb-mount-slow" && [ "$(slotf 0)" = "FAILED|USB drive 1|not exFAT, FAT or NTFS|T4|" ]; then
    pass "usb-mount, a reader during each slot write: $(wc -l < "$work/peeks") looks, every one a whole file"
else fail "usb-mount, a reader during the slot writes: $(tr '\n' ';' 2>/dev/null < "$work/peeks")"; fi
# Controls, each seen failing its case:
#   the mv replaced by a direct write (the slot file written in place): the peek sees a half file (17)
sed 's|> "\$REC/\.slot\$n" && mv -f "\$REC/\.slot\$n" "\$REC/slot\$n" &&|> "$REC/slot$n" \&\&|' "$work/usb-mount-slow" > "$work/usb-mount-direct"
cmp -s "$work/usb-mount-slow" "$work/usb-mount-direct" && fail "the direct write control's copy: the mv not taken out"
if ! peeks_whole "$work/usb-mount-direct"; then
    pass "control: the slot file written in place, a reader sees '$(awk -F'|' 'NF != 5' "$work/peeks" | head -1)'"
else fail "control: the slot file written in place: no half file seen ($(tr '\n' ';' 2>/dev/null < "$work/peeks"))"; fi
#   the FAILED write removed: the failed drive's slot stays at MOUNTING, the sign reads on (12)
sed '/^    slot FAILED /d' "$work/usb-mount-st" > "$work/usb-mount-nofail"
cmp -s "$work/usb-mount-st" "$work/usb-mount-nofail" && fail "the no-FAILED control's copy: the line not taken out"
st_reset
us add sdzz9 "$work/usb-mount-nofail" 1 T4
if [ "$(slotf 0)" != "FAILED|USB drive 1|not exFAT, FAT or NTFS|T4|" ]; then
    pass "control: the FAILED write removed leaves slot0 '$(slotf 0)'"
else fail "control: the FAILED write removed: slot0 still '$(slotf 0)'"; fi
#   the loop that forgets a failed drive's record removed: its removal deletes the other drive's file (13)
sed 's/\(= "failed \$n" \] && \)rm -f "\$f"$/\1: kept/' "$work/usb-mount-st" > "$work/usb-mount-noforget"
[ "$(diff "$work/usb-mount-st" "$work/usb-mount-noforget" | grep -c '^>')" = 1 ] || fail "the no-forget control's copy: not its one line"
if ! taken_kept "$work/usb-mount-noforget"; then
    pass "control: the failed record not forgotten, the failed drive's removal leaves slot0 '$(slotf 0)'"
else fail "control: the failed record not forgotten: slot0 still '$(slotf 0)'"; fi
#   the partition rule removed: the reserved partition shows FAILED (14)
sed '/^    case "\$type" in "" | swap | swsuspend)/d' "$work/usb-mount-st" > "$work/usb-mount-noquiet"
cmp -s "$work/usb-mount-st" "$work/usb-mount-noquiet" && fail "the partition rule control's copy: the line not taken out"
parts "$work/usb-mount-noquiet"
if [ -n "$got" ]; then
    pass "control: the partition rule removed, the reserved partition and the swap area write '$(echo "$got" | cut -d';' -f3)'"
else fail "control: the partition rule removed: still no slot write"; fi
#   the claim on a quiet partition's mount removed: the other drive's FAILED stays in slot0 (14b)
sed '/^            \[ -z "\$quiet" \] || { claim; quiet=""; }$/d' "$work/usb-mount-st" > "$work/usb-mount-noclaim"
cmp -s "$work/usb-mount-st" "$work/usb-mount-noclaim" && fail "the claim control's copy: the line not taken out"
if ! quiet_mounts "$work/usb-mount-noclaim"; then
    pass "control: no claim on a quiet partition's mount, slot0 '$(slotf 0)'"
else fail "control: no claim on a quiet partition's mount: slot0 still MOUNTED"; fi
#   ARIEL-GAMES's fixed slot moved to 6: case 15 fails
sed 's/^        n=7$/        n=6/' "$work/usb-mount-st" > "$work/usb-mount-slot6"
cmp -s "$work/usb-mount-st" "$work/usb-mount-slot6" && fail "the slot-7 control's copy: the line not changed"
st_reset
us add sdzg3 "$work/usb-mount-slot6" "" T10
if [ "$(slotf 7)" != "MOUNTED|ARIEL-GAMES||T10|" ]; then
    pass "control: ARIEL-GAMES's slot moved, slot7 '$(slotf 7)', $(ls "$st/usb" | tr '\n' ' ')"
else fail "control: ARIEL-GAMES's slot moved: slot7 still '$(slotf 7)'"; fi
# The token's source on this machine: two reads of /proc/sys/kernel/random/uuid differ (the header's
# claim, drivers/char/random.c:1701-1703: no data, a fresh UUID each read).
if [ -r /proc/sys/kernel/random/uuid ]; then
    if [ "$(cat /proc/sys/kernel/random/uuid)" != "$(cat /proc/sys/kernel/random/uuid)" ]; then
        pass "the token's source: two reads of /proc/sys/kernel/random/uuid differ"
    else fail "the token's source: two reads of /proc/sys/kernel/random/uuid are equal"; fi
fi

# ext1-mount (step 3): its folders and its device file moved under $work (those four lines
# changed only).
sed -e "s|^HOME_MP=/run/ariel/ext1-home$|HOME_MP=$work/run/ext1-home|" \
    -e "s|^PROBE=/run/ariel/ext1-probe$|PROBE=$work/run/ext1-probe|" \
    -e "s|^EXT1=/mnt/ext1$|EXT1=$work/mnt/ext1|" \
    -e "s|^DEVF=/run/ariel/ext1-device$|DEVF=$work/run/ext1-device|" "$dir/ext1-mount" > "$work/ext1-mount"
[ "$(diff "$dir/ext1-mount" "$work/ext1-mount" | grep -c '^>')" = 4 ] || fail "the ext1-mount copy: not exactly its four path lines changed"
mkdir -p "$work/run" "$work/mnt"
export FAKE_TYPES="$work/types" FAKE_HOMES="$work/homes" FAKE_ARIEL="$work/ariel"
ex() {   # $1 script, $2 "<device> ..." btrfs devices, $3 names with a home subvolume, $4 FAKE_ARIEL
         # lines (";" between them): sets out, rc; the mount and umount calls in $work/mounts
    rm -rf "$work/mounts" "$work/run/"* "$work/mnt/"*
    : > "$FAKE_TYPES"; for d in $2; do echo "$d btrfs" >> "$FAKE_TYPES"; done
    printf '%s\n' $3 > "$FAKE_HOMES"
    tr ';' '\n' <<<"$4" > "$FAKE_ARIEL"
    out="$($shell "$1" 2>&1)"; rc=$?
}
opts=ro,rescue=nologreplay,subvol=home,nosuid,nodev
all_ro() {   # every btrfs mount with ext1-mount's read-only options; no other mount but the bind
             # and its read-only remount; nothing read-write
    [ -s "$work/mounts" ] || return 1
    ! grep '^mount ' "$work/mounts" | grep -v "^mount -t btrfs -o $opts /dev/[a-z0-9]* $work/run/ext1-\(probe\|home\)$" |
        grep -v "^mount -o bind $work/run/ext1-home/ariel $work/mnt/ext1$" |
        grep -qv "^mount -o remount,bind,ro,nosuid,nodev $work/mnt/ext1$" &&
        ! grep -q '[ ,]rw\([ ,]\|$\)' "$work/mounts"
}
ex "$work/ext1-mount" "/dev/sdb /dev/nvme0n1p3" "sdb nvme0n1p3" "sdb dir;nvme0n1p3 dir"
if [ "$rc" = 0 ] && [ "$out" = "nvme0n1p3 home/ariel ro" ] && all_ro && ! grep -q /dev/sdb "$work/mounts" &&
   grep -qx "mount -o bind $work/run/ext1-home/ariel $work/mnt/ext1" "$work/mounts" &&
   [ "$(tail -1 "$work/mounts")" = "mount -o remount,bind,ro,nosuid,nodev $work/mnt/ext1" ]; then
    pass "ext1-mount, btrfs with home/ariel on sdb and nvme0n1p3: '$out', $(grep -c '^mount -t btrfs' "$work/mounts") btrfs mounts all $opts, sdb never mounted, the bind remounted ro"
else fail "ext1-mount with sdb and nvme0n1p3: rc $rc, out '$out', mounts '$(tr '\n' ';' 2>/dev/null < "$work/mounts")'"; fi
sed 's/^        nvme\*) cands=/        *) cands=/' "$work/ext1-mount" > "$work/ext1-mount-noguard"
cmp -s "$work/ext1-mount" "$work/ext1-mount-noguard" && fail "the control's copy: no nvme* line changed in ext1-mount"
ex "$work/ext1-mount-noguard" "/dev/sdb /dev/nvme0n1p3" "sdb nvme0n1p3" "sdb dir;nvme0n1p3 dir"
if grep -q "^mount -t btrfs .* /dev/sdb " "$work/mounts"; then
    pass "control: ext1-mount without its nvme* filter mounts /dev/sdb (answer '$out')"
else fail "control: ext1-mount without the filter: out '$out', mounts '$(tr '\n' ';' 2>/dev/null < "$work/mounts")'"; fi
sed "s/^OPTS=ro,/OPTS=/" "$work/ext1-mount" > "$work/ext1-mount-rw"
ex "$work/ext1-mount-rw" "/dev/nvme0n1p3" "nvme0n1p3" "nvme0n1p3 dir"
if [ "$out" = "nvme0n1p3 home/ariel ro" ] && ! all_ro; then
    pass "control: ext1-mount with ro taken out of its options fails the read-only judgement"
else fail "control: without ro: out '$out', mounts '$(tr '\n' ';' 2>/dev/null < "$work/mounts")'"; fi
ex "$work/ext1-mount" "/dev/sdb" "sdb" "sdb dir"
if [ "$rc" = 1 ] && [ "$out" = "none (no btrfs file system on an NVMe device)" ] && [ ! -e "$work/mounts" ]; then
    pass "ext1-mount, btrfs with home/ariel only on sdb: '$out', no mount run"
else fail "ext1-mount with only sdb: rc $rc, out '$out', mounts '$(tr '\n' ';' 2>/dev/null < "$work/mounts")'"; fi
ex "$work/ext1-mount" "/dev/nvme0n1p3 /dev/nvme1n1" "nvme0n1p3 nvme1n1" "nvme0n1p3 dir;nvme1n1 dir"
if [ "$rc" = 1 ] && [ "$out" = "none (2 btrfs volumes with a home subvolume on NVMe: nvme0n1p3 nvme1n1)" ] &&
   all_ro && ! grep -q "bind" "$work/mounts" && [ ! -e "$work/mnt/ext1" ]; then
    pass "ext1-mount, two NVMe volumes with home: '$out', no bind, no /mnt/ext1"
else fail "ext1-mount with two volumes: rc $rc, out '$out', mounts '$(tr '\n' ';' 2>/dev/null < "$work/mounts")'"; fi
ex "$work/ext1-mount" "/dev/nvme0n1p3" "" ""
if [ "$rc" = 1 ] && [ "$out" = "none (no btrfs volume with a home subvolume on NVMe: nvme0n1p3)" ] && [ ! -e "$work/mnt/ext1" ]; then
    pass "ext1-mount, an NVMe btrfs volume with no home subvolume: '$out'"
else fail "ext1-mount with no home: rc $rc, out '$out'"; fi
for kind in none link; do
    ex "$work/ext1-mount" "/dev/nvme0n1p3" "nvme0n1p3" "nvme0n1p3 $kind"
    if [ "$rc" = 1 ] && [ "$out" = "none (no ariel folder in home on nvme0n1p3)" ] && all_ro &&
       [ "$(tail -1 "$work/mounts")" = "umount $work/run/ext1-home" ] && [ ! -e "$work/mnt/ext1" ] && [ ! -e "$work/run/ext1-home" ]; then
        pass "ext1-mount, home with $( [ "$kind" = link ] && echo 'ariel a symbolic link' || echo 'no ariel folder'): '$out', home unmounted, no /mnt/ext1"
    else fail "ext1-mount with ariel '$kind': rc $rc, out '$out', mounts '$(tr '\n' ';' 2>/dev/null < "$work/mounts")'"; fi
done

echo "disk-guard-test: $bad failure(s)"
[ "$bad" -eq 0 ]
