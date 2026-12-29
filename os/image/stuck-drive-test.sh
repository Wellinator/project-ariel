#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# What must not wait for, or be lost to, a USB drive that does not answer (shell/docs/slow-drives.md). In QEMU, on copies
# of the image:
#
#   stuck-drive-test.sh IMAGE [DIR]
#
# IMAGE: the disk image, its bzImage beside it. DIR: files to use in place of the image's, by their paths from / (init: a
# static build of os/init/init.c; bin/busybox; usr/lib/arielos/ext1-write), older ones as a control: given to the kernel
# as a second initramfs, unpacked over its own.
#
#   answers  a restart while a process holds a file open on /user ("unmount FAIL /user" on the serial line): 1 MiB written
#            there with no fsync is on the disk after it (read with debugfs, no guest running). Every drive answers
#   stuck    the same with a USB drive that has unwritten data and stops answering before the restart (QEMU lets 1 byte a
#            second through): the end is the forced one (sysrq), within 150 s
#            A disk image on that drive is mounted too (image-mount); in "answers" a process is still in it
#   images   a restart with two titles' disk images left mounted (image-mount), one's file on /user, one's on the USB
#            drive: "unmount ok", so neither kept its file system busy, and no title's name on the serial line. An init
#            from before 2026-12-28 as DIR is the control: "unmount FAIL /mnt/usb0 /user"
#   ssd      a copy's window on the internal SSD (a btrfs stand-in) closed by ext1-write end while such a USB drive is
#            stuck: ended within 60 s, read only again, what was copied read back from the disk
# ONLY="images ssd": these cases alone. Exit 0: all as said.
set -uo pipefail
img="$(readlink -f "$1")"; new="${2:+$(readlink -f "$2")}"
bz="$(dirname "$img")/bzImage"; here="$(cd "$(dirname "$0")" && pwd)"
port=2223
timeout="${ARIEL_QEMU_TIMEOUT:-180}"
bad=0
ck() { if [ "$1" = 0 ]; then echo "PASS stuck-drive: $2"; else echo "FAIL stuck-drive: $2"; bad=$((bad + 1)); fi; }
w="$(mktemp -d)"; cd "$w" || exit 2
qemu_pid=""
trap 'kill -9 $qemu_pid 2>/dev/null; cd /; rm -rf "$w"' EXIT
accel=tcg,thread=single; cpu=max       # os/image/qemu-test.sh says why
[ -w /dev/kvm ] && { accel=kvm; cpu=host; }
ssh-keygen -q -t ed25519 -N '' -C ariel-test -f key
gssh() { ssh -i key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o ConnectTimeout=30 \
    -o LogLevel=ERROR -p "$port" root@127.0.0.1 "$@"; }
over=()
if [ -n "$new" ]; then
    cp -r "$new" over && find over -type f -exec chmod 0755 {} +
    ( cd over && find . -type f | sed 's|^\./||' | cpio -o -H newc --quiet -R 0:0 ) > over.cpio
    over=(-initrd over.cpio)
fi
truncate -s 64M usb.src && mkfs.exfat -L GAMES usb.src > /dev/null
truncate -s 8M image.exfat && mkfs.exfat image.exfat > /dev/null
cp --sparse=always "$img" base.img
mcopy -i base.img@@1M key.pub ::ARIEL/authorized_keys || exit 2
: > no-launcher; mcopy -i base.img@@1M no-launcher ::ARIEL/no-launcher
truncate -s +1G base.img
hmp() {   # a command for QEMU's human monitor
    python3 -I - "$1" "$2" <<'PY'
import socket, sys, time
s = socket.socket(socket.AF_UNIX)
s.connect(sys.argv[1])
time.sleep(0.5)
s.sendall(sys.argv[2].encode() + bytes([10]))
time.sleep(0.5)
PY
}
serial() { { tr -d '\r' < "$1.serial"; } 2>/dev/null; }
boot() {   # $1 name, then QEMU's further arguments; 0 when the system is ready
    local n="$1" t0; shift
    [ -z "$qemu_pid" ] || { kill -9 $qemu_pid; wait $qemu_pid; } 2>/dev/null         # a case that ended early left it
    cp --sparse=always base.img disk.img; cp usb.src usb.img
    qemu-system-x86_64 -machine q35 -accel "$accel" -cpu "$cpu" -m 4G -smp 4 -display none -no-reboot \
        -monitor "unix:$n.mon,server=on,wait=off" -serial "file:$n.serial" -kernel "$bz" "${over[@]}" \
        -device qemu-xhci,id=xhci -nic "user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:$port-:22" \
        -device i6300esb -action watchdog=debug \
        -drive if=none,id=boot,format=raw,file=disk.img -device usb-storage,bus=xhci.0,drive=boot \
        -drive if=none,id=stick,format=raw,file=usb.img -device usb-storage,bus=xhci.0,drive=stick "$@" > "$n.qemu" 2>&1 &
    qemu_pid=$!
    t0=$SECONDS
    until serial "$n" | grep -q "ARIEL-INIT: ready"; do
        [ $((SECONDS - t0)) -lt "$timeout" ] && kill -0 $qemu_pid 2>/dev/null ||
            { ck 1 "$n: not ready"; serial "$n" | tail -5; cat "$n.qemu"; return 1; }
        sleep 1
    done
}
stick() { hmp "$1.mon" "block_set_io_throttle stick 1 0 0 0 0 0"; }     # the USB drive stops answering
# in the guest: an empty exFAT disk image copied to $1 and mounted under the name $2
image='img() { cp /tmp/i.exfat "$1" && sh /usr/lib/arielos/image-mount "$1" "$2" && echo "image-$2"; }'
# in the guest: the USB drive with 8 MiB not written yet, and its own limit (SCSI, 30 s) far away: its reset cancels the
# held request, which QEMU does with the whole guest stopped until that request ends
usb_dirty='echo 0 > /proc/sys/vm/dirty_writeback_centisecs
        mount -o remount,rw /mnt/usb0 && head -c 8388608 /dev/urandom > /mnt/usb0/late && echo usb-dirty
        d=$(sed -n "s|^/dev/\([^ ]*\) /mnt/usb0 .*|\1|p" /proc/mounts)
        echo 100000 > /sys/block/$d/device/timeout && echo no-reset'
run() {   # $1 name, $2 1: the USB drive stops answering
    local n="$1" stuck="$2" t0 out k
    boot "$n" || return
    # the writeback timers off, so that nothing but the shutdown writes the file; the holder outlives its session
    gssh 'cat > /tmp/i.exfat' < image.exfat
    out="$(gssh "$image; mount -o remount,rw /mnt/usb0; img /mnt/usb0/i.exfat TEST00001; $usb_dirty"'
        echo held > /user/held; setsid sh -c "exec 3< /user/held; exec sleep 1000" > /dev/null 2>&1 < /dev/null &
        head -c 1048576 /dev/urandom > /user/save.bin; md5sum < /user/save.bin' 2>&1)"
    k="$(sed -n 's/^\([0-9a-f]\{32\}\) .*/\1/p' <<<"$out")"
    [ -n "$k" ] && grep -q usb-dirty <<<"$out" && grep -q no-reset <<<"$out" && grep -q image-TEST00001 <<<"$out" || { ck 1 "$n: the guest's files: $out"; return; }
    if [ "$stuck" = 1 ]; then stick "$n"
    else gssh 'setsid sh -c "cd /mnt/sandbox/pfsmnt/TEST00001-app0 && exec sleep 1000" > /dev/null 2>&1 < /dev/null & sleep 1'; fi
    t0=$SECONDS
    # as the launcher asks it (launcher/power.h). busybox's reboot calls sync first (init/halt.c): it would write the file,
    # and wait for the stuck drive
    timeout 10 ssh -i key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o LogLevel=ERROR \
        -p "$port" root@127.0.0.1 "kill -TERM 1" > /dev/null 2>&1      # its session may never be closed
    # over: QEMU ended (-no-reboot), or the forced restart began (QEMU may wait for the held request as it ends)
    until ! kill -0 $qemu_pid 2>/dev/null || serial "$n" | grep -q "sysrq: Resetting" || [ $((SECONDS - t0)) -ge 150 ]; do sleep 1; done
    local took=$((SECONDS - t0)) up=0
    [ "$took" -lt 150 ] || up=1
    sleep 2; kill -9 $qemu_pid 2>/dev/null; wait $qemu_pid 2>/dev/null
    serial "$n" | grep "ARIEL-INIT: \(unmount\|shutdown\)" | sed "s/^/    $n: /"
    [ "$up" = 0 ] && serial "$n" | grep -q "ARIEL-INIT: unmount FAIL.* /user (Device or resource busy)"
    ck $? "$n: ended in $took s, /user was busy"
    if [ "$stuck" = 0 ]; then
        serial "$n" | grep -q "unmount FAIL a title's disk image (Device or resource busy) /mnt/usb0 (Device or resource busy) /user"
        ck $? "$n: a disk image still in use is said, and the drive it keeps busy"
    else
        serial "$n" | grep -q "ARIEL-INIT: shutdown: a drive holds the kernel's"
        ck $? "$n: the drive held the kernel's restart, the forced one was used"
    fi
    # ARIEL-DATA is partition 2; its journal replayed on the copy, as the next boot's mount does
    local at; at="$(python3 -I -c 'import struct,sys
d=open(sys.argv[1],"rb"); d.seek(1024+128+32); print(struct.unpack("<Q",d.read(8))[0]*512)' disk.img)"
    dd if=disk.img of=data.ext4 bs=1M iflag=skip_bytes,sparse skip="$at" status=none 2>/dev/null ||
        dd if=disk.img of=data.ext4 bs=1M iflag=skip_bytes skip="$at" status=none
    e2fsck -fy data.ext4 > fsck.log 2>&1
    rm -f save.bin; debugfs -R "dump $(debugfs -R 'ls -p /' data.ext4 2>/dev/null | grep -q '/user/' && echo /user)/save.bin save.bin" data.ext4 > /dev/null 2>&1
    [ -s save.bin ] && [ "$(md5sum < save.bin | cut -c1-32)" = "$k" ]
    ck $? "$n: the file written with no fsync, after the restart: $(stat -c %s save.bin 2>/dev/null || echo no) bytes of 1048576, $([ -s save.bin ] && [ "$(md5sum < save.bin | cut -c1-32)" = "$k" ] && echo the same || echo NOT the same)"
}
images() {
    local n=images out t0
    boot "$n" || return
    gssh 'cat > /tmp/i.exfat' < image.exfat
    out="$(gssh "$image"'; mount -o remount,rw /mnt/usb0; img /user/i.exfat TEST00000; img /mnt/usb0/i.exfat TEST00001
        grep -c " /mnt/sandbox/pfsmnt/TEST0000[01]-app0 exfat ro," /proc/mounts' 2>&1)"
    grep -qx 2 <<<"$out" || { ck 1 "$n: the guest's images: $out"; return; }
    t0=$SECONDS
    timeout 10 ssh -i key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o LogLevel=ERROR \
        -p "$port" root@127.0.0.1 "kill -TERM 1" > /dev/null 2>&1
    while kill -0 $qemu_pid 2>/dev/null && [ $((SECONDS - t0)) -lt 150 ]; do sleep 1; done
    kill -9 $qemu_pid 2>/dev/null && out="$out, not ended"; wait $qemu_pid 2>/dev/null
    serial "$n" | grep "ARIEL-INIT: \(unmount\|shutdown\)" | sed "s/^/    $n: /"
    serial "$n" | grep -q "ARIEL-INIT: shutdown: 2 of 2 disk images unmounted" && serial "$n" | grep -q "ARIEL-INIT: unmount ok" &&
        ! grep -q "not ended" <<<"$out"
    ck $? "$n: two images left mounted, on /user and on the USB drive: both unmounted, neither file system busy"
    ! serial "$n" | grep -q TEST0000; ck $? "$n: no title's name on the serial line"
}
ssd() {
    local n=ssd out t0 took
    truncate -s 256M nvme.img && mkfs.btrfs -q -f -L bazzite nvme.img > /dev/null &&
        gcc -O2 -static -o btrfs-subvol "$here/btrfs-subvol.c" || { ck 1 "$n: the stand-in"; return; }
    boot "$n" -drive if=none,id=nv,format=raw,file=nvme.img -device nvme,serial=ARIELNVME1,drive=nv || return
    gssh 'cat > /tmp/btrfs-subvol && chmod 0755 /tmp/btrfs-subvol' < btrfs-subvol
    # the volume as os/image/qemu-test.sh makes it (judgement 16), then ext1-mount again, as at a boot
    out="$(gssh "$usb_dirty"'
        mkdir -p /tmp/b && mount -t btrfs -o compress=zstd:1 /dev/nvme0n1 /tmp/b && /tmp/btrfs-subvol /tmp/b root home var > /dev/null &&
            mkdir -p /tmp/b/root/ostree/deploy /tmp/b/var/lib /tmp/b/home/ariel && mkdir -m 0700 /tmp/b/home/bazzite &&
            chown 1000:1000 /tmp/b/home/bazzite /tmp/b/home/ariel && umount /tmp/b && echo "ext1 $(/usr/lib/arielos/ext1-mount)"
        /usr/lib/arielos/ext1-write begin && mkdir /run/ariel/ext1-rw/T && head -c 4194304 /dev/urandom > /run/ariel/ext1-rw/T/f &&
            echo "sum $(md5sum < /run/ariel/ext1-rw/T/f)"' 2>&1)"
    local k; k="$(sed -n 's/^sum \([0-9a-f]\{32\}\) .*/\1/p' <<<"$out")"
    [ -n "$k" ] && grep -q usb-dirty <<<"$out" && grep -q no-reset <<<"$out" || { ck 1 "$n: the window: $out"; return; }
    stick "$n"
    t0=$SECONDS
    out="$(timeout 60 ssh -i key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o LogLevel=ERROR \
        -p "$port" root@127.0.0.1 '/usr/lib/arielos/ext1-write end; echo "end $?"; grep -c " /mnt/ext1 btrfs ro," /proc/mounts
        echo 3 > /proc/sys/vm/drop_caches; echo "owner $(ls -lnd /mnt/ext1/T | awk "{ print \$3 }")"; md5sum < /mnt/ext1/T/f' 2>&1)"
    took=$((SECONDS - t0))
    grep -qx "end 0" <<<"$out" && grep -qx 1 <<<"$out" && grep -qx "owner 1000" <<<"$out" && grep -q "^$k " <<<"$out"
    ck $? "$n: ext1-write end beside a stuck USB drive, after $took s (60 at most): $(tr '\n' ' ' <<<"$out")"
    kill -9 $qemu_pid 2>/dev/null; wait $qemu_pid 2>/dev/null
}
for c in ${ONLY:-answers stuck images ssd}; do
    case "$c" in answers) run answers 0 ;; stuck) run stuck 1 ;; images) images ;; ssd) ssd ;; *) ck 1 "no case $c" ;; esac
done
echo "stuck-drive-test: $bad failure(s)"
[ "$bad" = 0 ]
