#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# image-mount on the image's own kernel and busybox, offline: QEMU boots the built kernel with a small
# initramfs (the target's busybox and its libraries, the script, this test), so the loop device and exFAT
# are the real ones (the PC's WSL kernel has no exFAT). No board, no disk, no game file. About 40 s without KVM.
#
#   image-mount-test.sh [OUT]    in the builder container; OUT: a finished build, only read
#                                (default /build/arielos)
#   IMAGE_MOUNT=<file>           another script in place of the overlay's
#   IMAGE_KERNEL=<bzImage>       another kernel than the build's
#
# The exFAT image is made here (mkfs.exfat, 8 MiB) and filled by the guest: an eboot.bin of 3 MiB, sce_sys, an
# empty file, a name that is not ASCII. Judged, on a tmpfs:
#   mounted: exit 0, the PS5's place, exfat ro,nosuid,nodev; every file's hash and the list equal to the source's; a
#   write refused; two images at once; an image on a read only file system; unmounted: nothing in /proc/mounts, no
#   loop device kept, no folder left; the image file's hash unchanged by all of it;
#   refused, each with its reason, its exit code (2 not exFAT, 3 cut or damaged, else 1) and nothing mounted: cut by one sector, wrong name, wrong signature, a wrong sector
#   size, a volume length with bit 63 set, an exFAT boot sector with nothing behind it, no file, a folder, a name with
#   '/', one of 33 letters, a name in use, an unmount of a name in use by a process, an unmount of nothing.
# Controls: the script without its length check no longer says "cut"; without "ro" the mount is refused by the check
# on /proc/mounts.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
out="${1:-/build/arielos}"
script="${IMAGE_MOUNT:-$here/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/image-mount}"
w="$(mktemp -d)"
trap 'rm -rf "$w"' EXIT
r="$w/root"
mkdir -p "$r"/{bin,lib64,proc,sys,dev,t,mnt,run,tmp}
cp "$out/target/bin/busybox" "$r/bin/"
for l in $(readelf -d "$r/bin/busybox" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p') ld-linux-x86-64.so.2; do
    cp -L "$(find "$out/target/lib" "$out/target/usr/lib" "$out/target/lib64" -name "$l" 2>/dev/null | head -1)" "$r/lib64/"
done
ln -s lib64 "$r/lib"
cp "$script" "$r/image-mount"
truncate -s 8M "$r/t.exfat"
mkfs.exfat "$r/t.exfat" > /dev/null
cat > "$r/init" <<'G'
#!/bin/busybox sh
/bin/busybox --install -s /bin
export PATH=/bin
mount -t proc p /proc; mount -t sysfs s /sys; mount -t devtmpfs d /dev
mount -t tmpfs t /t; mkdir -p /run/ariel
dmesg -n 1   # no kernel line in the middle of a result
P=/mnt/sandbox/pfsmnt
ck() { if [ "$1" = 0 ]; then echo "PASS image-mount: $2"; else echo "FAIL image-mount: $2 [$(cat /tmp/err)]"; fi; }
im() { sh /image-mount "$@" 2> /tmp/err; }
loops() { cat /sys/block/loop*/loop/backing_file 2>/dev/null | wc -l; }
clean() { ! grep -q pfsmnt /proc/mounts && [ "$(loops)" = 0 ] && [ -z "$(ls $P 2>/dev/null)" ]; }
no() {   # what, the reason, then the arguments
    what="$1"; why="$2"; shift 2
    im "$@"; rc=$?
    want=1; case "$why" in *"not an exFAT"* | "sector size" | "length is 0") want=2 ;; "is cut" | damaged) want=3 ;; esac
    [ "$rc" = "$want" ] && grep -q "$why" /tmp/err && clean; ck $? "refused: $what"
}
put() { printf "$3" | dd of="$1" bs=1 seek="$2" conv=notrunc 2>/dev/null; }
tree() { (cd "$1" && find . | sort && find . -type f | sort | while read -r f; do sha256sum "$f"; done); }

mkdir -p /t/src/sce_sys /t/src/data
dd if=/dev/urandom of=/t/src/eboot.bin bs=1M count=3 2>/dev/null
echo '{"titleId":"TEST00000"}' > /t/src/sce_sys/param.json
: > /t/src/data/empty; echo x > "/t/src/data/ação ü.txt"
cp /t.exfat /t/a.exfat
mkdir /t/m && mount -t exfat -o loop,iocharset=utf8 /t/a.exfat /t/m && cp -r /t/src/* /t/m/ && umount /t/m
tree /t/src > /t/want
h="$(sha256sum < /t/a.exfat)"

im /t/a.exfat TEST00000; rc=$?
[ "$rc" = 0 ] && grep -q "^/dev/loop[0-9]* $P/TEST00000-app0 exfat ro,nosuid,nodev," /proc/mounts; ck $? "mounted read only at the PS5's place"
tree $P/TEST00000-app0 > /t/got; [ -s /t/want ] && cmp -s /t/want /t/got; ck $? "its files and folders equal the source's ($(wc -l < /t/want) lines)"
! touch $P/TEST00000-app0/new 2>/dev/null; ck $? "a write into it refused"
im /t/a.exfat TEST00000; rc=$?; [ "$rc" = 1 ] && grep -q "already mounted" /tmp/err && [ "$(loops)" = 1 ]; ck $? "the same name again refused"
cp /t/a.exfat /t/b.exfat; im /t/b.exfat TEST00001; rc=$?; [ "$rc" = 0 ] && [ "$(loops)" = 2 ]; ck $? "a second image at the same time"
im -u TEST00001; rc=$?; [ "$rc" = 0 ] && [ "$(loops)" = 1 ]; ck $? "unmounted, the first one stays"
sleep 100 < $P/TEST00000-app0/eboot.bin & s=$!
im -u TEST00000; rc=$?; [ "$rc" = 1 ] && grep -q "in use" /tmp/err && grep -q "$P/TEST00000-app0" /proc/mounts; ck $? "an unmount while a file is open refused"
kill $s; wait $s 2>/dev/null
im -u TEST00000; rc=$?; [ "$rc" = 0 ] && clean; ck $? "unmounted: no mount, no loop device, no folder left"
mkdir /t/ro; mount -t tmpfs r /t/ro; cp /t/a.exfat "/t/ro/a name.exfat"; mount -o remount,ro /t/ro
im "/t/ro/a name.exfat" probe; rc=$?; tree $P/probe-app0 > /t/got 2>/dev/null; im -u probe
[ "$rc" = 0 ] && cmp -s /t/want /t/got && clean; ck $? "an image on a read only file system, a space in its name"
[ "$h" = "$(sha256sum < /t/a.exfat)" ]; ck $? "the image file unchanged"
! grep -q "TEST0000\|probe\|/t/\|a name" /run/ariel/init.log && grep -q "an image mounted read only" /run/ariel/init.log && grep -q "an image unmounted" /run/ariel/init.log; ck $? "the log says what happened, no file and no name"

cp /t/a.exfat /t/-n.exfat; cd /t; im -n.exfat TEST00000; rc=$?; cd /; im -u TEST00000; [ "$rc" = 0 ] && clean; ck $? "a file whose name starts with -"
printf '#!/bin/sh\necho "mount: mounting /dev/loop0 on x failed: Cannot allocate memory" >&2; exit 1\n' > /t/nomount
sed 's/(mount -t exfat/(sh \/t\/nomount/' /image-mount > /t/other
sh /t/other /t/a.exfat TEST00000 2> /tmp/err; rc=$?
[ "$rc" = 1 ] && grep -q "could not be mounted: Cannot allocate memory" /tmp/err && ! grep -q damaged /tmp/err && clean; ck $? "refused: the kernel's own trouble is not called damage"
no "an unmount of nothing" "not mounted" -u TEST00000
no "no such file" "not a file" /t/none TEST00000
no "a folder" "not a file" /t/src TEST00000
no "a name with /" "not a name" /t/a.exfat ../x
no "no name" "usage" /t/a.exfat
no "a name of 33" "longer than 32" /t/a.exfat 123456789012345678901234567890123
bad() { cp /t/a.exfat /t/bad; }
bad; put /t/bad 3 X; no "another file system's name" "not an exFAT" /t/bad TEST00000
bad; put /t/bad 510 X; no "no signature" "not an exFAT" /t/bad TEST00000
bad; put /t/bad 108 '\015'; no "a sector size of 2^13" "sector size" /t/bad TEST00000
bad; dd if=/dev/zero of=/t/bad bs=1 seek=72 count=8 conv=notrunc 2>/dev/null; no "a volume of no length" "length is 0" /t/bad TEST00000
bad; put /t/bad 79 '\200'; no "a volume length with bit 63" "is cut" /t/bad TEST00000
: > /t/bad; no "an empty file" "not an exFAT" /t/bad TEST00000
bad; dd if=/dev/zero of=/t/bad bs=512 seek=1 count=8000 conv=notrunc 2>/dev/null; no "a boot sector and nothing behind it" "damaged" /t/bad TEST00000
dd if=/t/a.exfat of=/t/bad bs=512 count=16383 2>/dev/null; no "cut by one sector" "is cut" /t/bad TEST00000

sed 's/ && \[ "$sectors" -le [^]]*\]//' /image-mount > /t/ctl; cmp -s /t/ctl /image-mount && echo "FAIL image-mount: control 1 changed nothing"
sh /t/ctl /t/bad TEST00000 2> /tmp/err; ! grep -q "is cut" /tmp/err; ck $? "control: without the length check the cut image is not called cut"
umount $P/TEST00000-app0 2>/dev/null; rmdir $P/TEST00000-app0 2>/dev/null
sed 's/loop,ro,/loop,/' /image-mount > /t/ctl; cmp -s /t/ctl /image-mount && echo "FAIL image-mount: control 2 changed nothing"
sh /t/ctl /t/b.exfat TEST00000 2> /tmp/err; rc=$?; [ "$rc" = 1 ] && grep -q "not mounted read only" /tmp/err && clean; ck $? "control: a mount that is not read only is refused and undone"
echo "END image-mount"
poweroff -f
G
chmod +x "$r/init"
(cd "$r" && find . | cpio -o -H newc 2>/dev/null) > "$w/i.cpio"
kvm=(); [ -w /dev/kvm ] && kvm=(-enable-kvm)
timeout 150 qemu-system-x86_64 "${kvm[@]}" -m 1024 -smp 2 -cpu max -nographic -no-reboot -nic none \
    -kernel "${IMAGE_KERNEL:-$out/images/bzImage}" -initrd "$w/i.cpio" -append "console=ttyS0 quiet panic=-1" < /dev/null > "$w/log" 2>&1 || true
tr -d '\r' < "$w/log" | grep -aoE "(PASS|FAIL|END) image-mount.*" > "$w/res" || true   # the first line follows the firmware's escape codes
cat "$w/res"
want=29
if ! grep -q "^END" "$w/res"; then tail -30 "$w/log"; echo "FAIL image-mount: the guest did not finish"; exit 1; fi
n="$(grep -c "^PASS" "$w/res" || true)"
[ "$n" = "$want" ] && ! grep -q "^FAIL" "$w/res" || { echo "image-mount-test: $n of $want passed"; exit 1; }
echo "image-mount-test: all $n passed"
