#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# A disk image and a package installed, started and ended on the image's own kernel and busybox, offline (sdk/PROPOSAL-
# pkg-install.md steps P4a-3 and P4c): ariel_copy "install", image-mount, pkg-mount, pkg-check and usb-write as they are, in
# QEMU as image-mount-test.sh does. No board, no game file: the packages are pkg-make.c's. About 4 min without KVM.
#
#   image-install-test.sh [OUT]   in the builder container; OUT: a finished build, only read (default /build/arielos)
#   IMAGE_KERNEL=<bzImage>        another kernel than the build's
#
# ariel_copy, and a small program around the launcher's launcher/title_image.h, are built here from this tree. The drive is
# an exFAT disk (/dev/sda, as a USB drive's) with the title's image in its top folder. Judged:
#   install to /user/app: the image's hash the same, the sce_sys files beside it, its mount gone;
#   install onto the drive the image is on (usb-write's remount): the same after the drive is mounted again;
#   the title's start: the mounted tree equal to the source's, its eboot.bin run from there; its end: no mount, no loop device;
#   a mount left by a killed launcher undone at the next start; a process of the title still there for a moment waited for;
#   a cut image refused with its reason, by the install and by the start.
# Control: the start given a plain folder mounts nothing.
# A package (PS5) the same: installed to /user/app and onto its drive, what the title sees equal to its source and its
#   container's files, no mount and no server after its end; a PS4 one installed and refused at its start; one with a damaged
#   block in its middle not installed; one with a passcode of its own installed, its start refused (pkg-mount has no way to it yet).
# pkg-check, with root's rights given up: the system calls its code can still make.
# The power cut (the guest stopped at once, nothing written back) in each phase of a package's install, to /user on ext4 and
#   onto the exFAT drive, a boot each, judged by the next: before the swap, no title and nothing left after a sweep; after "end
#   ok", the title whole. The control: the same check says no when there is no title.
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
export BR2_USE_CCACHE=0
(cd "$tree/system"
tcc="$out/host/bin/x86_64-buildroot-linux-gnu-gcc -std=gnu11 -O2 -Wall -Wextra -Werror -fPIE -pie -Ilibs"
libs=(libs/pkg_entries.c libs/pkg_files.c libs/pkg_image.c libs/kraken.c)
$tcc -o "$r/usr/lib/arielos/pkg-mount" pkg_mount.c "${libs[@]}" -lcrypto -lz -lpthread
$tcc -o "$r/usr/lib/arielos/pkg-check" pkg_check.c libs/pkg_kind.c "${libs[@]}" -lcrypto -lz
gcc -O2 -std=gnu11 -DPKGF_CONTROLS -DKRAKEN_CONTROLS -DTEST_KRAKEN_ENCODER -I. -Ilibs -I"$out/host/include" -o "$w/pkg-make" "$here/image/pkg-make.c" \
    test_kraken.c libs/pkg_files.c libs/pkg_image.c libs/kraken.c "$out/host/lib/libcrypto.a" "$out/host/lib/libz.a" -lpthread -ldl)
for l in $(readelf -d "$r"/usr/lib/arielos/pkg-* | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p' | sort -u); do
    [ -e "$r/lib64/$l" ] || cp -L "$(find "$out/target/lib" "$out/target/usr/lib" "$out/target/lib64" -name "$l" 2>/dev/null | head -1)" "$r/lib64/"
done
g="$r/p/src"; mkdir -p "$g/sce_sys/about" "$g/data" "$w/e5" "$w/e4" "$r/p/want"
printf '#!/bin/sh\necho "title runs in $1"\nfind "$1" | wc -l\nexit 7\n' > "$g/eboot.bin"; chmod 0755 "$g/eboot.bin"
head -c 4000000 /dev/urandom > "$g/data/blob"; echo r > "$g/sce_sys/about/right.sprx"
echo '{"titleId":"TEST00005","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"P"}}}' > "$w/e5/param.json"; echo icon > "$w/e5/icon0.png"
"$w/pkg-make" sfo "$w/e4/param.sfo" gd TEST00004 "A PS4 title" 01.00
cp -r "$g/." "$r/p/want/"; cp "$w"/e5/* "$r/p/want/sce_sys/"
at="$("$w/pkg-make" 5 "$g" "$r/p/5.pkg" entries="$w/e5" block=data/blob)"; echo "at=$at" > "$r/p/at"
"$w/pkg-make" 4 "$g" "$r/p/4.pkg" entries="$w/e4"
"$w/pkg-make" 5 "$g" "$r/p/pass.pkg" entries="$w/e5" pass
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
gcc -O2 -static -std=gnu11 -Wall -Wextra -o "$r/bin/pkg-try" "$here/image/pkg-try.c" -lpthread
truncate -s 8M "$r/t.exfat"; mkfs.exfat "$r/t.exfat" > /dev/null
truncate -s 64M "$w/usb.img"; mkfs.exfat "$w/usb.img" > /dev/null
cat > "$r/init" <<'G'
#!/bin/busybox sh
/bin/busybox --install -s /bin
export PATH=/bin
grep -q cut= /proc/cmdline 2>/dev/null || { mount -t proc x /proc; grep -q cut= /proc/cmdline && exec /cut; umount /proc; }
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

# a package
. /p/at; P5=/user/app/TEST00005
pclean() { clean && ! pidof pkg-mount pkg-check > /dev/null && [ -z "$(ls /run/ariel/pkg-mount 2>/dev/null)" ]; }
psame() { cmp /p/5.pkg "$1/app.pkg" && cmp /p/want/sce_sys/param.json "$1/sce_sys/param.json" && cmp /p/want/sce_sys/icon0.png "$1/sce_sys/icon0.png" && [ "$(find "$1" -type f | wc -l)" = 3 ]; }
mount -t exfat -o iocharset=utf8 /dev/sda /mnt/usb0; cp /p/*.pkg /mnt/usb0/; umount /mnt/usb0; usb
ariel_copy install /mnt/usb0/5.pkg console > /tmp/o 2>&1; rc=$?; [ $rc = 0 ] && psame $P5 && pclean; ck $? "package: installed to /user/app, whole, its sce_sys files"
run-title $P5 TEST00005 > /tmp/o 2>&1; rc=$?
[ $rc = 7 ] && grep -qx "title runs in /mnt/sandbox/pfsmnt/TEST00005-app0" /tmp/o && grep -qx "$(find /p/want | wc -l)" /tmp/o && pclean; ck $? "package: started from its mount; no mount and no server after its end"
run-title $P5 TEST00005 killed > /tmp/o 2>&1; tree /p/want > /t/want5; tree /mnt/sandbox/pfsmnt/TEST00005-app0 > /t/got
cmp /t/want5 /t/got && grep -q " /mnt/sandbox/pfsmnt/TEST00005-app0 fuse.ariel-pkg ro,nosuid,nodev" /proc/mounts; ck $? "package: what the title sees equals the source ($(wc -l < /t/want5) lines), read only"
run-title $P5 TEST00005 > /tmp/o 2>&1; rc=$?; [ $rc = 7 ] && pclean; ck $? "package: the mount left by a killed launcher undone at the next start"
ariel_copy install /mnt/usb0/5.pkg usb0 > /tmp/o 2>&1; rc=$?
ro="$(grep -c "^/dev/sda /mnt/usb0 exfat ro," /proc/mounts)"; umount /mnt/usb0; usb
[ $rc = 0 ] && [ "$ro" = 1 ] && psame /mnt/usb0/TEST00005 && pclean; ck $? "package: installed onto the drive it is on, the drive read only again"
run-title /mnt/usb0/TEST00005 TEST00005 > /tmp/o 2>&1; rc=$?; [ $rc = 7 ] && pclean && umount /mnt/usb0; ck $? "package: started from the drive; the drive not kept busy after it"
usb; ariel_copy install /mnt/usb0/4.pkg console > /tmp/o 2>&1; rc=$?; run-title /user/app/TEST00004 TEST00004 >> /tmp/o 2>&1; r2=$?
[ $rc = 0 ] && cmp /p/4.pkg /user/app/TEST00004/app.pkg && [ $r2 = 2 ] && grep -qx "refused: Ariel cannot run PS4 titles yet" /tmp/o && pclean; ck $? "a PS4 package: installed, its start refused with its reason"
cp /p/5.pkg /data/pkg/bad.pkg; printf "\\$(printf %o $(( $(od -A n -t u1 -j $at -N 1 /p/5.pkg) ^ 64 )))" | dd of=/data/pkg/bad.pkg bs=1 seek=$at conv=notrunc 2>/dev/null
rm -rf $P5; ariel_copy install /data/pkg/bad.pkg console > /tmp/o 2>&1; rc=$?
[ $rc = 1 ] && grep -qx "end damaged" /tmp/o && grep -q "^state copying" /tmp/o && [ ! -e $P5 ] && [ -z "$(ls -A /user/app | grep '^.copy-')" ] && pclean; ck $? "package: a damaged block in its middle: not installed, nothing left"
ariel_copy --passcode Ariel-test-passcode-0123456789AB install /mnt/usb0/pass.pkg console > /tmp/o 2>&1; rc=$?; run-title $P5 TEST00005 >> /tmp/o 2>&1; r2=$?
[ $rc = 0 ] && [ "$(cat $P5/app.passcode)" = Ariel-test-passcode-0123456789AB ] && [ $r2 = 2 ] && grep -q "^refused: encrypted-image: " /tmp/o && pclean; ck $? "package with its own passcode: installed; its start still refused, with the reason"
# pkg-check run as ariel_copy runs it, then made to try system calls (pkg-try.c)
mkfifo /t/ask; exec 7<>/t/ask; head -c 32 /dev/zero >&7; dd if=/dev/zero of=/t/room bs=1M count=1 2>/dev/null
/usr/lib/arielos/pkg-check 5.pkg < /t/ask > /t/head 3< /p/5.pkg 4<> /t/room 7>&- & s=$!
i=0; until [ -s /t/head ] && grep -q "^State:.S" /proc/$s/status || [ $i = 600 ]; do i=$((i + 1)); usleep 50000; done
grep -q "^Uid:.990.990.990.990" /proc/$s/status && pkg-try calls $s > /tmp/o; ck $? "pkg-check, made to try: no file, process, socket or executable memory"
kill $s; exec 7>&-
echo "END image-install"
poweroff -f
G
cat > "$r/cut" <<'G'
#!/bin/busybox sh
# cut=<target>:<phase>: the last boot's cut judged (/user/last says which), then the install cut there; "none": no install
mount -t sysfs s /sys; mount -t devtmpfs d /dev; mount -t tmpfs t /tmp; mount -t tmpfs r /run; mkdir -p /run/ariel/usb
dmesg -n 1; exec < /dev/null
for i in 1 2 3 4 5 6 7 8 9 10; do [ "$(ls -d /sys/block/sd* 2>/dev/null | wc -l)" = 2 ] && break; sleep 1; done
for d in /sys/block/sd*; do [ "$(cat $d/size)" = 131072 ] && S=${d##*/} || U=${d##*/}; done
mount -t ext4 /dev/$U /user; mount -t exfat -o ro,nosuid,nodev,iocharset=utf8 /dev/$S /mnt/usb0; echo 0 > /run/ariel/usb/$S
mkdir -p /user/app
whole() { cmp /p/5.pkg "$1/app.pkg" 2>> /tmp/o && cmp /p/want/sce_sys/param.json "$1/sce_sys/param.json" 2>> /tmp/o && [ "$(find "$1" -type f | wc -l)" = 3 ]; }
left() { ls -A "$@" | grep '^\.copy' | grep -vx '\.copy\.lock'; }
if [ -f /user/last ]; then
    IFS=: read -r t phase < /user/last; [ $t = console ] && D=/user/app/TEST00005 || D=/mnt/usb0/TEST00005
    before="$(left /user/app /mnt/usb0 | wc -l)"; there=no; [ ! -e $D ] || there=yes
    ariel_copy sweep > /tmp/o 2>&1; rc=$?
    # syncing: the swap may have passed when the cut comes, so no title or a whole one. A drive's record in /user/app may outlive
    # what it names (its removal had not reached the disk): kept, as for any copy, so there only the drive is looked at
    case $phase:$there in ended:yes | syncing:yes) whole $D ;; ended:no) false ;; *:no) ! whole $D ;; *) false ;; esac && [ $rc = 0 ] && [ -z "$(left ${D%/*})" ]
    [ $? = 0 ] && echo "PASS image-install: power cut, $t, $phase: $([ $there = yes ] && echo "the title whole" || echo "no title; $before left"), swept" ||
        echo "FAIL image-install: power cut, $t, $phase: title $there, $before left, now $(left ${D%/*} | wc -l) [$(tr '\n' '|' < /tmp/o)]"
    ariel_copy delete $D > /dev/null 2>&1
fi
c="$(sed 's/.*cut=\([^ ]*\).*/\1/' /proc/cmdline)"; phase="${c#*:}"; t="${c%:*}"
[ "$c" != none ] || { umount /user; echo "END image-install"; poweroff -f; }
echo "$c" > /user/last; sync
printf '#!/bin/sh\n[ "$1" != "$SLOW_AT" ] || { : > /tmp/slow; sleep 5; }\nexec /usr/lib/arielos/pkg-check "$@"\n' > /tmp/check; chmod 0755 /tmp/check
export SLOW_AT=none ARIEL_COPY_CTL=slow,sync-every=1024
case $phase in look) SLOW_AT=5.pkg ;; second) SLOW_AT=app.pkg ;; esac
echo "CUT image-install"        # said before: the cut leaves the serial line no time
ariel_copy --pkg-check /tmp/check install /p5/5.pkg $t > /tmp/o 2>&1 &
seen() {
    case $phase in
        look | second) [ -e /tmp/slow ] ;;
        copying) [ "$(sed -n 's/^progress \([0-9]*\) .*/\1/p' /tmp/o | tail -1)" -gt 2500000 ] ;;
        syncing) grep -q "^state syncing" /tmp/o ;;
        ended) grep -q "^end ok" /tmp/o ;;
    esac 2>/dev/null
}
i=0; until seen || [ $i = 600 ]; do i=$((i + 1)); usleep 20000; done
seen || { echo "FAIL image-install: power cut, $c: the phase was not seen [$(tail -3 /tmp/o | tr '\n' '|')]"; sleep 1; }
echo b > /proc/sysrq-trigger; reboot -f -n
G
sed -i 's|/p5/5.pkg|/data/pkg/5.pkg|; s|^mkdir -p /user/app$|mkdir -p /user/app; mkdir -p /data/pkg; cp /p/5.pkg /data/pkg/|' "$r/cut"
mkdir -p "$r/data/pkg"
chmod +x "$r/init" "$r/cut" "$r"/usr/lib/arielos/*
(cd "$r" && find . | cpio -o -H newc 2>/dev/null) > "$w/i.cpio"
kvm=(); [ -w /dev/kvm ] && kvm=(-enable-kvm)
guest() {        # $1 the seconds, $2 the kernel's words, then more of QEMU's
    local t="$1" k="$2"; shift 2
    timeout "$t" qemu-system-x86_64 -machine q35 "${kvm[@]}" -m 1024 -smp 2 -cpu max -nographic -no-reboot -nic none \
        -device qemu-xhci,id=xhci -drive if=none,id=stick,format=raw,file="$w/usb.img" -device usb-storage,bus=xhci.0,drive=stick "$@" \
        -kernel "${IMAGE_KERNEL:-$out/images/bzImage}" -initrd "$w/i.cpio" -append "console=ttyS0 quiet panic=-1 $k" < /dev/null > "$w/log" 2>&1 || true
    tr -d '\r' < "$w/log" | grep -aoE "(PASS|FAIL|END|CUT) image-install.*" > "$w/res1" || true
    grep -v "^CUT" "$w/res1" | tee -a "$w/res" || true
}
: > "$w/res"
guest 300 ""
if ! grep -q "^END" "$w/res"; then tail -30 "$w/log"; echo "FAIL image-install: the guest did not finish"; exit 1; fi
sed -i '/^END/d' "$w/res"
truncate -s 64M "$w/usb.img"; mkfs.exfat "$w/usb.img" > /dev/null
truncate -s 96M "$w/user.img"; "$out/host/sbin/mkfs.ext4" -q "$w/user.img"
for c in console:{look,copying,second,syncing,ended} usb0:{look,copying,second,syncing,ended} none; do
    guest 120 "cut=$c" -drive if=none,id=user,format=raw,file="$w/user.img" -device usb-storage,bus=xhci.0,drive=user
    grep -q "^CUT\|^END" "$w/res1" || { tail -30 "$w/log"; echo "FAIL image-install: the guest of $c did not finish"; exit 1; }
    fsck.exfat -y "$w/usb.img" > /dev/null 2>&1 || true       # a drive cut in a write is marked dirty, and Ariel does not write to one (usb-write): repaired elsewhere
done
want=30
n="$(grep -c "^PASS" "$w/res" || true)"
[ "$n" = "$want" ] && ! grep -q "^FAIL" "$w/res" || { echo "image-install-test: $n of $want passed"; exit 1; }
echo "image-install-test: all $n passed"
