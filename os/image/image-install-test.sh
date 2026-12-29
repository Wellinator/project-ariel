#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# A disk image installed, started and ended on the image's own kernel and busybox, offline (sdk/PROPOSAL-pkg-install.md
# step P4a-3): ariel_copy "install", image-mount and usb-write as they are, in QEMU as image-mount-test.sh does. No board,
# no game file. About 40 s without KVM.
#
#   image-install-test.sh [OUT]   in the builder container; OUT: a finished build, only read (default /build/arielos)
#
# ariel_copy, and a small program around the launcher's launcher/title_image.h, are built here from this tree. The drive is
# an exFAT disk (/dev/sda, as a USB drive's) with the title's image in its top folder. Judged:
#   install to /user/app: the image's hash the same, the sce_sys files beside it, its mount gone;
#   install onto the drive the image is on (usb-write's remount): the same after the drive is mounted again;
#   the title's start: the mounted tree equal to the source's, its eboot.bin run from there; its end: no mount, no loop device;
#   a mount left by a killed launcher undone at the next start; a process of the title still there for a moment waited for;
#   a cut image refused with its reason, by the install and by the start.
# Control: the start given a plain folder mounts nothing.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"; tree="$(cd "$here/.." && pwd)"
[ -d "$tree/shell" ] || tree="$tree/tree"       # os/build.sh mounts it at /work/tree
out="${1:-/build/arielos}"
lib="$here/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos"
w="$(mktemp -d)"; trap 'rm -rf "$w"' EXIT
r="$w/root"
mkdir -p "$r"/{bin,lib64,proc,sys,dev,t,mnt/usb0,run,tmp,user/app,usr/lib/arielos}
cp "$out/target/bin/busybox" "$r/bin/"
for l in $(readelf -d "$r/bin/busybox" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p') ld-linux-x86-64.so.2; do
    cp -L "$(find "$out/target/lib" "$out/target/usr/lib" "$out/target/lib64" -name "$l" 2>/dev/null | head -1)" "$r/lib64/"
done
ln -s lib64 "$r/lib"
cp "$lib/image-mount" "$lib/usb-write" "$r/usr/lib/arielos/"; chmod 0755 "$r"/usr/lib/arielos/*
gcc -O2 -static -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -o "$r/bin/ariel_copy" "$tree/shell/ariel_copy.c"
cat > "$w/run.c" <<'C'
/* run <title folder> <title id>: the launcher's order around a title; its process: <run folder>/eboot.bin */
#define _GNU_SOURCE
#include "launcher/title_image.h"
int main(int argc, char **argv)
{
	struct title_image m = { 0 };
	char run[512], exe[600], why[256] = "";
	if (argc < 3 || !title_image_up(&m, argv[1], argv[2], run, sizeof run, why, sizeof why)) {
		printf("refused: %s\n", why);
		return 2;
	}
	printf("runs %s\n", run);
	fflush(stdout);
	snprintf(exe, sizeof exe, "%s/eboot.bin", run);
	const pid_t p = fork();
	if (!p) {
		execl(exe, exe, run, (char *)NULL);
		_exit(127);
	}
	int st = 0;
	waitpid(p, &st, 0);
	if (argc > 3)           /* a launcher killed while the title ran */
		_exit(0);
	title_image_down(&m);
	return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}
C
gcc -O2 -static -std=gnu11 -Wall -Wextra -I"$tree/shell" -o "$r/bin/run-title" "$w/run.c"
truncate -s 8M "$r/t.exfat"; mkfs.exfat "$r/t.exfat" > /dev/null
truncate -s 64M "$w/usb.img"; mkfs.exfat "$w/usb.img" > /dev/null
cat > "$r/init" <<'G'
#!/bin/busybox sh
/bin/busybox --install -s /bin
export PATH=/bin
mount -t proc p /proc; mount -t sysfs s /sys; mount -t devtmpfs d /dev
mount -t tmpfs t /t; mount -t tmpfs u /user; mkdir -p /user/app /run/ariel/usb /data/pkg
dmesg -n 1
ck() { if [ "$1" = 0 ]; then echo "PASS image-install: $2"; else echo "FAIL image-install: $2 [$(tail -c 300 /tmp/o | tr '\n' '|')]"; fi; }
loops() { cat /sys/block/loop*/loop/backing_file 2>/dev/null | wc -l; }
clean() { ! grep -q pfsmnt /proc/mounts && [ "$(loops)" = 0 ] && [ -z "$(ls /mnt/sandbox/pfsmnt 2>/dev/null)" ]; }
tree() { (cd "$1" && find . | sort && find . -type f | sort | while read -r f; do sha256sum "$f"; done); }
same() { [ "$(sha256sum < "$1/app.exfat")" = "$h" ] && cmp "$1/sce_sys/param.json" /t/src/sce_sys/param.json && cmp "$1/sce_sys/icon0.png" /t/src/sce_sys/icon0.png && [ "$(find "$1" -type f | wc -l)" = 3 ]; }

mkdir -p /t/src/sce_sys/about /t/src/data
printf '#!/bin/sh\necho "title runs in $1"\nfind "$1" | wc -l\n[ ! -e /t/linger ] || { sleep 1 < "$1/data/blob" & }\nexit 7\n' > /t/src/eboot.bin; chmod 0755 /t/src/eboot.bin
echo '{"titleId":"TEST00000","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"T"}}}' > /t/src/sce_sys/param.json
echo icon > /t/src/sce_sys/icon0.png; echo r > /t/src/sce_sys/about/right.sprx
dd if=/dev/urandom of=/t/src/data/blob bs=1M count=3 2>/dev/null
mkdir /t/m && mount -t exfat -o loop,iocharset=utf8 /t.exfat /t/m && cp -r /t/src/* /t/m/ && umount /t/m
tree /t/src > /t/want; h="$(sha256sum < /t.exfat)"
for i in 1 2 3 4 5 6 7 8 9 10; do [ -b /dev/sda ] && break; sleep 1; done
mount -t exfat -o iocharset=utf8 /dev/sda /mnt/usb0; cp /t.exfat "/mnt/usb0/A Game.exfat"; umount /mnt/usb0
usb() { mount -t exfat -o ro,nosuid,nodev,iocharset=utf8 /dev/sda /mnt/usb0; }
usb; echo 0 > /run/ariel/usb/sda

ariel_copy install "/mnt/usb0/A Game.exfat" console > /tmp/o 2>&1; rc=$?
[ $rc = 0 ] && same /user/app/TEST00000 && clean; ck $? "installed to /user/app: the image whole, its sce_sys files, its mount gone"
run-title /user/app/TEST00000 TEST00000 > /tmp/o 2>&1; rc=$?
[ $rc = 7 ] && grep -qx "title runs in /mnt/sandbox/pfsmnt/TEST00000-app0" /tmp/o && grep -qx "$(find /t/src | wc -l)" /tmp/o && clean; ck $? "started from its mounted image, unmounted at its end"
run-title /user/app/TEST00000 TEST00000 killed > /tmp/o 2>&1
tree /mnt/sandbox/pfsmnt/TEST00000-app0 > /t/got; cmp /t/want /t/got && grep -q " /mnt/sandbox/pfsmnt/TEST00000-app0 exfat ro,nosuid,nodev" /proc/mounts; ck $? "what the title sees equals the source ($(wc -l < /t/want) lines), read only"
run-title /user/app/TEST00000 TEST00000 > /tmp/o 2>&1; rc=$?; [ $rc = 7 ] && clean; ck $? "the mount left by a killed launcher undone at the next start"
: > /t/linger; run-title /user/app/TEST00000 TEST00000 > /tmp/o 2>&1; rc=$?; rm /t/linger
[ $rc = 7 ] && grep -q "disk image unmounted" /tmp/o && clean; ck $? "a process of the title still there for a moment: waited for"
ariel_copy install "/mnt/usb0/A Game.exfat" usb0 > /tmp/o 2>&1; rc=$?
ro="$(grep -c "^/dev/sda /mnt/usb0 exfat ro," /proc/mounts)"; umount /mnt/usb0; usb
[ $rc = 0 ] && [ "$ro" = 1 ] && same /mnt/usb0/TEST00000 && clean; ck $? "installed onto the drive it is on, the drive read only again"
run-title /mnt/usb0/TEST00000 TEST00000 > /tmp/o 2>&1; rc=$?; [ $rc = 7 ] && clean && umount /mnt/usb0; ck $? "started from the drive; the drive not kept busy after it"
dd if=/t.exfat of=/data/pkg/cut.exfat bs=512 count=16383 2>/dev/null
ariel_copy install /data/pkg/cut.exfat console > /tmp/o 2>&1; rc=$?
[ $rc = 1 ] && grep -qx "end damaged" /tmp/o && grep -q "^why image-mount: the image is cut" /tmp/o && clean; ck $? "a cut image not installed, its reason said"
cp /data/pkg/cut.exfat /user/app/TEST00000/app.exfat; run-title /user/app/TEST00000 TEST00000 > /tmp/o 2>&1; rc=$?
[ $rc = 2 ] && grep -q "^refused: the image is cut" /tmp/o && clean; ck $? "an installed image cut since: not started, its reason said"
run-title /t/src TEST00000 > /tmp/o 2>&1; rc=$?; [ $rc = 7 ] && grep -qx "runs /t/src" /tmp/o && ! grep -q "disk image" /tmp/o; ck $? "control: a plain folder runs from itself, nothing mounted"
echo "END image-install"
poweroff -f
G
chmod +x "$r/init"
(cd "$r" && find . | cpio -o -H newc 2>/dev/null) > "$w/i.cpio"
kvm=(); [ -w /dev/kvm ] && kvm=(-enable-kvm)
timeout 150 qemu-system-x86_64 -machine q35 "${kvm[@]}" -m 1024 -smp 2 -cpu max -nographic -no-reboot -nic none \
    -device qemu-xhci,id=xhci -drive if=none,id=stick,format=raw,file="$w/usb.img" -device usb-storage,bus=xhci.0,drive=stick \
    -kernel "${IMAGE_KERNEL:-$out/images/bzImage}" -initrd "$w/i.cpio" -append "console=ttyS0 quiet panic=-1" < /dev/null > "$w/log" 2>&1 || true
tr -d '\r' < "$w/log" | grep -aoE "(PASS|FAIL|END) image-install.*" > "$w/res" || true
cat "$w/res"
want=10
if ! grep -q "^END" "$w/res"; then tail -30 "$w/log"; echo "FAIL image-install: the guest did not finish"; exit 1; fi
n="$(grep -c "^PASS" "$w/res" || true)"
[ "$n" = "$want" ] && ! grep -q "^FAIL" "$w/res" || { echo "image-install-test: $n of $want passed"; exit 1; }
echo "image-install-test: all $n passed"
