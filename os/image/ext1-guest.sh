#!/bin/sh
# SPDX-License-Identifier: MIT
# The guest's side of QEMU judgement 17 (os/image/qemu-test.sh; sdk/PROPOSAL-nvme-games.md step
# 3b): copied to the guest over SSH and run there by root. Read only unless the command says so.
#
#   ext1-guest.sh state <disk>         the NVMe disk's sectors written (the 7th field of
#                                      /sys/block/<disk>/stat), the device ext1-mount chose, and
#                                      one "mount <point> <mount options> <root> <source>
#                                      <super options>" line per mount of an NVMe device
#                                      (/proc/self/mountinfo)
#   ext1-guest.sh list <dev> <file>    every path of the btrfs volume on /dev/<dev> (all its
#                                      subvolumes) with its mode, uid, gid and size (a folder's
#                                      size left out: on btrfs it counts the names inside), from
#                                      a read-only mount of the top level (subvolid=5,
#                                      rescue=nologreplay: nothing replayed) at /tmp/top, unmounted
#                                      after; sorted, into <file>
#   ext1-guest.sh feats <dev>          the volume's /sys/fs/btrfs/<uuid>/features, one line
#   ext1-guest.sh sb <dev>             the superblock's magic (byte 0x10040) and log_root
#                                      (0x10060, 8 bytes as stored, little endian)
#   ext1-guest.sh kernel <dev>         the two ways ext1-write does not take, each tried once on
#                                      the read-only state of step 3: "mount -o remount,rw" of
#                                      /run/ariel/ext1-home, and a second read-write mount of
#                                      the same subvolume at /tmp/rw2; each one's exit code and
#                                      message (a success is unmounted or remounted read only
#                                      again at once and said)
#   ext1-guest.sh own <path>           "<mode> <uid>:<gid>" of the path
#   ext1-guest.sh owners <folder>      every "<uid>:<gid>" found in the folder's tree, once each
#   ext1-guest.sh same <a> <b>         every regular file of folder a compared with b's byte for
#                                      byte (cmp): "differs <file>" for each one that is not equal
#                                      or missing, then "compared <files> <bytes>"
#   ext1-guest.sh xattrs <folder>      the number of lines getfattr -d prints over every path of the
#                                      folder's tree (every extended attribute, btrfs.* included)
#   ext1-guest.sh facts <dev>          the volume's sysfs answers ext1-write reads: its
#                                      exclusive_operation, "qgroups" or "-", and its devinfo ids
#   ext1-guest.sh plant <name> <byte> <and> <or>
#                                      a control of ext1-write's superblock checks: the device's
#                                      superblock block (4 KiB at 64 KiB, the one ext1-mount chose)
#                                      copied to /tmp/sb.<name> with its byte <byte> set to
#                                      (byte & <and>) | <or>, a copy of ext1-write reading that file
#                                      instead of the device (one line changed: said), and its begin
#                                      run: "<name> rc <exit> <output>". Nothing is mounted read-write
#                                      when begin refuses
#   ext1-guest.sh fakesys <name> <file> <content>
#                                      the same for its sysfs checks: a copy of the volume's sysfs
#                                      answers (features, exclusive_operation, devinfo) under
#                                      /tmp/fsys.<name>, with <file> written there (<content> "dir":
#                                      made a folder), and a copy of ext1-write reading it (its SYS
#                                      line changed); its begin run
#   ext1-guest.sh try <uuid>...        for each volume: its device (blkid -U) written to
#                                      /run/ariel/ext1-device as ext1-mount would, and the image's
#                                      ext1-write begin run: "try <uuid> <device> rc <exit> <output>";
#                                      then each NVMe disk's sectors written and the NVMe mounts
cmd="$1"; shift
case "$cmd" in
try)
    for u in "$@"; do
        d="$(blkid -c /dev/null -U "$u")"; echo "${d##*/}" > /run/ariel/ext1-device
        o="$(/usr/lib/arielos/ext1-write begin 2>&1)"; echo "try $u ${d##*/} rc $? $o"
    done
    for b in /sys/block/nvme*; do set -- $(cat "$b/stat"); echo "written ${b##*/} $7"; done
    echo "nvme mounts $(grep -c '^/dev/nvme' /proc/self/mounts)"
    ;;
xattrs)
    find "$1" | while read -r f; do getfattr -d "$f" 2>&1; done | grep -c .
    ;;
facts)
    u="$(blkid -c /dev/null -s UUID -o value "/dev/$1")"
    q=-; [ -e "/sys/fs/btrfs/$u/qgroups" ] && q=qgroups
    echo "$(cat "/sys/fs/btrfs/$u/exclusive_operation") $q $(ls "/sys/fs/btrfs/$u/devinfo" | tr '\n' ' ')"
    ;;
plant)
    w=/usr/lib/arielos/ext1-write; d="$(cat /run/ariel/ext1-device)"; s="/tmp/sb.$1"
    dd if="/dev/$d" of="$s" bs=4096 skip=16 count=1 iflag=direct 2>/dev/null
    v="$(od -A n -t u1 -j "$2" -N 1 "$s" | tr -d ' ')"; v=$(( (v & $3) | $4 ))
    printf "\\$(printf %03o "$v")" | dd of="$s" bs=1 seek="$2" conv=notrunc 2>/dev/null
    sed "s|^    dd if=\"/dev/\$dev\" of=\"\$SB\" bs=4096 skip=16 count=1 iflag=direct|    dd if=$s of=\"\$SB\" bs=4096 count=1|" "$w" > "/tmp/w.$1"
    echo "$1 changed $(diff "$w" "/tmp/w.$1" | grep -c '^+[^+]')"
    o="$(sh "/tmp/w.$1" begin 2>&1)"; echo "$1 rc $? $o"
    ;;
fakesys)
    w=/usr/lib/arielos/ext1-write; d="$(cat /run/ariel/ext1-device)"
    u="$(blkid -c /dev/null -s UUID -o value "/dev/$d")"; f="/tmp/fsys.$1/$u"
    rm -rf "/tmp/fsys.$1"; mkdir -p "$f/features" "$f/devinfo"
    for x in $(ls "/sys/fs/btrfs/$u/features"); do : > "$f/features/$x"; done
    for x in $(ls "/sys/fs/btrfs/$u/devinfo"); do mkdir "$f/devinfo/$x"; done
    cat "/sys/fs/btrfs/$u/exclusive_operation" > "$f/exclusive_operation"
    if [ "$3" = dir ]; then mkdir -p "$f/$2"; else echo "$3" > "$f/$2"; fi
    sed "s|^SYS=/sys/fs/btrfs\$|SYS=/tmp/fsys.$1|" "$w" > "/tmp/w.$1"
    echo "$1 changed $(diff "$w" "/tmp/w.$1" | grep -c '^+[^+]')"
    o="$(sh "/tmp/w.$1" begin 2>&1)"; echo "$1 rc $? $o"
    ;;
own)
    ls -lnd "$1" | awk '{ print $1 " " $3 ":" $4 }'
    ;;
owners)
    find "$1" | while read -r f; do ls -lnd "$f"; done | awk '{ print $3 ":" $4 }' | sort -u | tr '\n' ' '; echo
    ;;
same)
    n=0; b=0
    for f in $(cd "$1" && find . -type f | sort); do
        cmp -s "$1/$f" "$2/$f" || echo "differs $f"
        n=$((n + 1)); b=$((b + $(wc -c < "$1/$f")))
    done
    echo "compared $n $b"
    ;;
state)
    set -- "$1" $(cat "/sys/block/$1/stat")
    echo "written $8"
    echo "ext1dev $(cat /run/ariel/ext1-device 2>/dev/null)"
    awk '{ for (i = 7; $i != "-"; i++); if ($(i + 2) ~ /^\/dev\/nvme/) print "mount " $5 " " $6 " " $4 " " $(i + 2) " " $(i + 3) }' /proc/self/mountinfo
    ;;
list)
    mkdir -p /tmp/top
    mount -t btrfs -o ro,rescue=nologreplay,subvolid=5 "/dev/$1" /tmp/top || { echo "list: mount failed"; exit 1; }
    (cd /tmp/top && find . | sort | while read -r f; do
        ls -lnd "$f" | awk -v f="$f" '{ print f, $1, $3, $4, ($1 ~ /^d/ ? "-" : $5) }'
    done) > "$2"
    umount /tmp/top && echo "listed $(wc -l < "$2") paths"
    ;;
feats)
    ls "/sys/fs/btrfs/$(blkid -c /dev/null -s UUID -o value "/dev/$1")/features" | tr '\n' ' '; echo
    ;;
sb)
    echo "magic $(dd if="/dev/$1" bs=1 skip=65600 count=8 2>/dev/null)"
    echo "log_root $(dd if="/dev/$1" bs=1 skip=65632 count=8 2>/dev/null | od -A n -t x1 | tr -d ' \n')"
    ;;
kernel)
    msg="$(mount -o remount,rw /run/ariel/ext1-home 2>&1)"; rc=$?
    echo "remount rc $rc $msg"
    [ "$rc" = 0 ] && mount -o remount,ro /run/ariel/ext1-home
    mkdir -p /tmp/rw2
    msg="$(mount -t btrfs -o rw,subvol=home "/dev/$1" /tmp/rw2 2>&1)"; rc=$?
    echo "second rc $rc $msg"
    [ "$rc" = 0 ] && umount /tmp/rw2
    dmesg | grep -i "nologreplay must be used with ro" | tail -2 | sed 's/^/kernel: /'
    ;;
*)
    echo "usage: ext1-guest.sh state|list|feats|sb|kernel|own|owners|same|xattrs|facts|plant|fakesys ..." >&2; exit 2 ;;
esac
