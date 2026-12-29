#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# A community package mounted read only (usr/lib/arielos/image-mount and system/pkg_mount.c, sdk/PROPOSAL-pkg-install.md
# step P4b) on the image's own kernel, busybox and libraries, offline, in QEMU as image-mount-test.sh does. No board, no
# game file: the packages are written here (pkg-make.c) from a folder this test fills. 4 to 6 min without KVM, longer on a busy PC.
#
#   pkg-mount-test.sh [OUT]     in the builder container; OUT: a finished build, only read (default /build/arielos)
#   IMAGE_KERNEL=<bzImage>      another kernel than the build's
#
# pkg-mount is built here from this tree with the build's own compiler and libraries. Judged, for a PS4 and a PS5 package:
#   mounted at the PS5's place, ro,nosuid,nodev; every file's hash, the lists, a name in the wrong case absent; private maps;
#   8 readers at once; a write refused; the container's files in sce_sys, the image's own winning;
#   the server: its own user, no capability, no new privileges, a system call filter that refuses what it is made to try, its lock's file read only
#     for it (root kills the pid written there); gone after the unmount;
#   a damaged block: EIO there alone, one log line, the rest right; an unmount while in use refused; the server killed: reads
#   fail, the next mount and -u undo it; image-mount killed at any moment: nothing mounted, or a whole mount;
#   refused, with the reason and the exit code: store, changed blocks, another passcode, cut, a wrong digest, half a header;
#   the launcher's start and end of a title kept as a package (launcher/title_image.h); PID 1's shutdown (init.c
#   unmount_images): the file system the package is on can be unmounted after it, the server stopped or dead included.
#   the container: an encrypted file of it not shown; files of 96 MiB together accepted, more refused.
# Controls: a process without the filter fails its check; the digests' check left out gives wrong bytes where the real one gives EIO; the shutdown without its wait leaves
# the file system busy; a changed source is seen.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"; tree="$(cd "$here/.." && pwd)"
[ -d "$tree/shell" ] || tree="$tree/tree"       # os/build.sh mounts it at /work/tree
out="${1:-/build/arielos}"
w="$(mktemp -d)"; trap 'rm -rf "$w"' EXIT
r="$w/root"; sys="$tree/system"
mkdir -p "$r"/{bin,lib64,proc,sys,dev,t,mnt,run,tmp,p,usr/lib/arielos}
cp "$here/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/image-mount" "$r/usr/lib/arielos/"

export BR2_USE_CCACHE=0
tcc="$out/host/bin/x86_64-buildroot-linux-gnu-gcc -std=gnu11 -O2 -Wall -Wextra -Werror"
src=(pkg_mount.c libs/pkg_entries.c libs/pkg_files.c libs/pkg_image.c libs/kraken.c)
cd "$sys"
$tcc -fPIE -pie -Ilibs -o "$r/usr/lib/arielos/pkg-mount" "${src[@]}" -lcrypto -lz -lpthread
printf '#include "pkg_image.h"\n__attribute__((constructor)) static void c(void) { pkg_controls = PKG_C_NO_CHECK4; }\n' > "$w/c.c"
mkdir "$r/ctl"; cp "$r/usr/lib/arielos/image-mount" "$r/ctl/"
$tcc -fPIE -pie -DPKG_CONTROLS -Ilibs -o "$r/ctl/pkg-mount" "${src[@]}" "$w/c.c" -lcrypto -lz -lpthread
cat > "$w/ends.c" <<'C'
/* ends title <folder> <id> <source>: the launcher's order around a title; ends shutdown [old]: PID 1's, of the images alone */
#define main init_main
#include "init.c"
#undef main
#include "launcher/title_image.h"
int main(int argc, char **argv)
{
	char failed[512] = "", run[512], why[256] = "", cmd[1200];
	struct title_image m = { .wait_ms = 60000 };   /* the launcher's 10 s are the board's: judged here is the order */
	if (argc == 5 && !strcmp(argv[1], "title")) {
		if (!title_image_up(&m, argv[2], argv[3], run, sizeof run, why, sizeof why))
			return printf("refused: %s\n", why), 2;
		snprintf(cmd, sizeof cmd, "cmp %s/eboot.bin %s/eboot.bin", run, argv[4]);
		const int same = !system(cmd);
		title_image_down(&m);
		return same ? 7 : 1;
	}
	if (argc > 2) {         /* as before this step: no wait for the server */
		snprintf(cmd, sizeof cmd, IMAGES_TOP "%s-app0", argv[2]);
		return unmount_do(cmd);
	}
	const unsigned left = unmount_images(failed, sizeof(failed));
	return left || failed[0] ? (void)printf("left %u %s\n", left, failed), 1 : 0;
}
C
$tcc -Wno-unused-function -Wno-unused-result -Wno-misleading-indentation -I"$here/init" -Ilibs -I"$tree/shell" -o "$r/bin/ends" "$w/ends.c"
gcc -O2 -static -std=gnu11 -Wall -Wextra -o "$r/bin/pkg-try" "$here/image/pkg-try.c" -lpthread
gcc -O2 -std=gnu11 -DPKGF_CONTROLS -DKRAKEN_CONTROLS -DTEST_KRAKEN_ENCODER -I. -Ilibs -I"$out/host/include" -o "$w/pkg-make" "$here/image/pkg-make.c" \
    test_kraken.c libs/pkg_files.c libs/pkg_image.c libs/kraken.c "$out/host/lib/libcrypto.a" "$out/host/lib/libz.a" -lpthread -ldl

cp "$out/target/bin/busybox" "$r/bin/"
for f in "$r/bin/busybox" "$r/usr/lib/arielos/pkg-mount"; do readelf -d "$f" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'; done | sort -u | while read -r l; do
    cp -L "$(find "$out/target/lib" "$out/target/usr/lib" "$out/target/lib64" -name "$l" 2>/dev/null | head -1)" "$r/lib64/"
done
cp -L "$(find "$out/target/lib" "$out/target/lib64" -name ld-linux-x86-64.so.2 | head -1)" "$r/lib64/"
ln -s lib64 "$r/lib"

# the title: its folder, and what the container has
s="$r/src"; mkdir -p "$s/sce_sys/about" "$s/data/deep/er" "$s/many" "$w/ent" "$w/small"
head -c 3000000 /dev/urandom > "$s/eboot.bin"
for i in 1 2 3 4; do cat "$sys"/libs/kernel_*.c "$sys"/libs/agc*.c; done > "$s/data/text.bin"
{ cat "$out/target/bin/busybox"; head -c 700000 /dev/zero; head -c 600000 /dev/urandom; } > "$s/data/mixed.bin"
: > "$s/data/empty"; echo x > "$s/data/ação ü.txt"; echo y > "$s/data/deep/er/Name.TXT"; echo r > "$s/sce_sys/about/right.sprx"
for i in $(seq 700); do echo "$i" > "$s/many/a-file-with-a-long-name-$i"; done
echo own > "$s/sce_sys/icon0.png"
echo '{"titleId":"TEST00000"}' > "$w/ent/param.json"; echo entry > "$w/ent/icon0.png"; head -c 70000 /dev/urandom > "$w/ent/trophy2+trophy00.ucp"
echo small > "$w/small/eboot.bin"
at5="$("$w/pkg-make" 5 "$s" "$r/p/5" entries="$w/ent" block=data/mixed.bin)"
at4="$("$w/pkg-make" 4 "$s" "$r/p/4" block=eboot.bin)"
"$w/pkg-make" 5 "$w/small" "$r/p/pass" pass
"$w/pkg-make" 5 "$w/small" "$r/p/digest" entries="$w/ent" wrong-digest
"$w/pkg-make" 5 "$w/small" "$r/p/named" entries="$w/ent" no-digests
"$w/pkg-make" 5 "$w/small" "$r/p/plain" entries="$w/ent" no-names no-digests
cp -r "$w/ent" "$r/ent"
echo "at5=$at5 at4=$at4" > "$r/at"

cat > "$r/init" <<'G'
#!/bin/busybox sh
/bin/busybox --install -s /bin
export PATH=/bin
mount -t proc p /proc; mount -t sysfs s /sys; mount -t devtmpfs d /dev
mount -t tmpfs t /t; mkdir -p /run/ariel; : > /run/ariel/init.log
dmesg -n 1; exec < /dev/null
. /at
P=/mnt/sandbox/pfsmnt; L=/run/ariel/init.log; N=TEST00000; M=$P/$N-app0; K=/run/ariel/pkg-mount
ck() { if [ "$1" = 0 ]; then echo "PASS pkg-mount: $2"; else echo "FAIL pkg-mount: $2 [$(tail -c 300 /tmp/err | tr '\n' '|')]"; fi; }
im() { /usr/lib/arielos/image-mount "$@" 2> /tmp/err; }
alive() { for q in $(pidof pkg-mount); do grep -q "^State:.Z" /proc/$q/status 2>/dev/null || return 0; done; return 1; }   # one PID 1 has not collected yet is over
clean() { ! grep -q pfsmnt /proc/mounts && [ -z "$(ls $P 2>/dev/null)" ] && [ -z "$(ls $K 2>/dev/null)" ] && ! alive; }
tree() { (cd "$1" && find . | sort && find . -type f -print0 | sort -z | xargs -0 sha256sum); }
put() { printf "$3" | dd of="$1" bs=1 seek="$2" conv=notrunc 2>/dev/null; }
flip() { put "$1" "$2" "\\$(printf %o $(( $(od -A n -t u1 -j "$2" -N 1 "$1") ^ 64 )))"; }
no() {   # what, the exit code, the reason, the file
    im "$4" $N; rc=$?; [ "$rc" = "$2" ] && grep -q "^image-mount: $3" /tmp/err && [ "$(wc -l < /tmp/err)" = 1 ] && clean; ck $? "refused: $1"
}
grep -q fuse /proc/filesystems; ck $? "the kernel has FUSE"

cp -r /src /t/want5; mkdir /t/want5/sce_sys/trophy2; cp /ent/param.json /t/want5/sce_sys/; cp /ent/trophy2+trophy00.ucp /t/want5/sce_sys/trophy2/trophy00.ucp
tree /src > /t/list4; tree /t/want5 > /t/list5
for k in 5 4; do
    h="$(sha256sum < /p/$k)"
    im /p/$k $N; rc=$?; [ $rc = 0 ] && grep -q "^ariel-pkg $M fuse.ariel-pkg ro,nosuid,nodev," /proc/mounts; ck $? "PS$k: mounted read only at the PS5's place"
    tree $M > /t/got; [ "$(wc -l < /t/list$k)" -gt 1400 ] && cmp /t/list$k /t/got > /tmp/err 2>&1; ck $? "PS$k: files, folders and bytes equal the source's ($(wc -l < /t/list$k) lines)"
    [ -e $M/data/deep/er/Name.TXT ] && [ ! -e $M/data/deep/er/name.txt ] && [ ! -e $M/EBOOT.BIN ]; ck $? "PS$k: a name in another case is not there"
    pkg-try map $M/data/mixed.bin /src/data/mixed.bin && pkg-try map $M/eboot.bin /src/eboot.bin; ck $? "PS$k: private maps, executable ones too; none shared and writable"
    echo 3 > /proc/sys/vm/drop_caches; pkg-try readers $M /src 8 150 > /tmp/err; ck $? "PS$k: 8 readers at once, any place and length"
    ! touch $M/new 2>/dev/null && ! rm -f $M/eboot.bin 2>/dev/null && [ "$h" = "$(sha256sum < /p/$k)" ]; ck $? "PS$k: a write refused, the package unchanged"
    s=/proc/$(cat $K/$N)/status
    grep -q "^Uid:.990.990.990.990" $s && grep -q "^CapPrm:.0*$" $s && grep -q "^CapBnd:.0*$" $s && grep -q "^NoNewPrivs:.1" $s && grep -q "^Seccomp:.2" $s; ck $? "PS$k: the server has its own user and no right ($(grep VmHWM $s | tr -d '\t'))"
    s=$(cat $K/$N); grep -q "^flags:.*0$" /proc/$s/fdinfo/100 && [ "$(readlink /proc/$s/fd/100)" = $K/$N ] && ! ls -l /proc/$s/fd | grep "^l.w.*$K"; ck $? "PS$k: the server cannot write the pid root would kill"
    pkg-try calls $s > /tmp/err && cmp $M/eboot.bin /src/eboot.bin; ck $? "PS$k: no file, process, socket or executable memory for the server's code, made to try"
    [ "$(cat /sys/class/bdi/$(stat -c %d $M 2>/dev/null | sed 's/^/0:/')/read_ahead_kb 2>/dev/null || cat /sys/class/bdi/0:*/read_ahead_kb | sort -n | tail -1)" = 2048 ]; ck $? "PS$k: its readahead set"
    im /p/$k $N; rc=$?; [ $rc = 1 ] && grep -q "already mounted" /tmp/err; ck $? "PS$k: the same name again refused"
    sleep 100 < $M/eboot.bin & s=$!
    im -u $N; rc=$?; [ $rc = 1 ] && grep -q "in use" /tmp/err && cmp $M/eboot.bin /src/eboot.bin; ck $? "PS$k: an unmount while a file is open refused, the mount goes on"
    kill $s; wait $s 2>/dev/null
    im -u $N; rc=$?; [ $rc = 0 ] && clean; ck $? "PS$k: unmounted: no mount, no folder, no process"
done
im /p/5 one && im /p/4 two && cmp $P/one-app0/eboot.bin $P/two-app0/eboot.bin && im -u one && cmp $P/two-app0/eboot.bin /src/eboot.bin && im -u two && clean; ck $? "two packages at once"
im /p/plain $N; rc=$?; [ $rc = 0 ] && cmp $M/sce_sys/param.json /ent/param.json && cmp $M/sce_sys/icon0.png /ent/icon0.png && [ "$(ls $M/sce_sys | wc -l)" = 2 ] && im -u $N; ck $? "a container without a name table: param.json and icon0.png, sce_sys made for them"

row() { echo $(($(od -A n -t u8 -j 88 -N 8 $1) + 8192 + 32 * $2)); }      # the place of a row of the container's table
cp /p/plain /t/x; i=0; while [ $i -lt 8 ] && [ "$(od -A n -t x1 -j $(row /t/x $i) -N 4 /t/x)" != " 00 00 12 00" ]; do i=$((i + 1)); done
put /t/x $(($(row /t/x $i) + 8)) '\200'; im /t/x $N; rc=$?; ls $M/sce_sys > /t/got; im -u $N; [ $rc = 0 ] && [ "$(cat /t/got)" = param.json ]; ck $? "an encrypted file of the container is not shown"
cp /p/named /t/x; dd if=/dev/zero bs=1M count=33 >> /t/x 2>/dev/null; for i in 3 4 5; do put /t/x $(($(row /t/x $i) + 20)) '\2\0\0\0'; done
b=$(($(row /t/x 0) - 8192)); v=$(($(wc -c < /t/x) - b - 8192)); for i in 0 1 2 3; do put /t/x $((b + 44 + i)) "\\$(printf %o $((v >> (24 - 8 * i) & 255)))"; done      # the body's length
im /t/x $N; rc=$?; [ $rc = 0 ] && [ "$(wc -c < $M/sce_sys/icon0.png)" = 33554432 ] && im -u $N; ck $? "files of the container of 96 MiB together"
dd if=/t/x of=/t/row bs=1 skip=$(row /t/x 5) count=32 2>/dev/null; dd if=/t/row of=/t/x bs=1 seek=$(row /t/x 7) conv=notrunc 2>/dev/null
put /t/x $(($(row /t/x 7) + 7)) "\\$(printf %o $(($(od -A n -t u1 -j 7 -N 1 /t/row) + 1)))"; put /t/x $((b + 19)) '\10'; put /t/x $((b + 23)) '\10'
no "files of the container of 128 MiB together" 3 "damaged: a file of the container is not valid" /t/x
sleep 100 & s=$!; sleep 1; ! pkg-try calls $s > /t/got; rc=$?; kill $s; [ $rc = 0 ] && [ "$(wc -l < /t/got)" = 15 ]; ck $? "control: a process without the filter fails the same check"

cp /p/5 /t/bad5; flip /t/bad5 $at5; cp /p/4 /t/bad4; flip /t/bad4 $at4
for k in 5 4; do
    f=data/mixed.bin; [ $k = 5 ] || f=eboot.bin
    : > $L; im /t/bad$k $N; set -- $(pkg-try bad $M/$f /src/$f); echo "right $1, EIO $2, wrong $3; $(cat $L)" > /tmp/err
    [ "$1" -gt 200 ] && [ "$2" -gt 0 ] && [ "$2" -lt 300 ] && [ "$3" = 0 ] && cmp $M/data/text.bin /src/data/text.bin && [ "$(grep -c "a read of the mounted package fails" $L)" = 1 ]
    ck $? "PS$k: a damaged block: EIO there ($2 of $(($1 + $2 + $3)) pages), one log line, the rest right"
    im -u $N
done
: > $L; /ctl/image-mount /t/bad4 $N; set -- $(pkg-try bad $M/eboot.bin /src/eboot.bin); im -u $N; [ "$2" = 0 ] && [ "$3" -gt 0 ]; ck $? "control: without the digests' check the same block gives wrong bytes ($3 pages)"

im /p/5 $N; sleep 100 < $M/eboot.bin & s=$!; sleep 1; kill -9 $(cat $K/$N); sleep 1
cat $M/data/text.bin > /dev/null 2> /tmp/err; a=$?; ls $M/data > /dev/null 2>> /tmp/err; b=$?; echo "$a $b" >> /tmp/err; [ $a != 0 ] && [ $b != 0 ]; ck $? "the server killed: reads fail, none waits"
im /p/5 $N; rc=$?; [ $rc = 0 ] && cmp $M/eboot.bin /src/eboot.bin; ck $? "the next mount undoes the dead one, a file of it still open"
kill -9 $(cat $K/$N) $s; wait $s 2>/dev/null; im -u $N; rc=$?; [ $rc = 0 ] && clean; ck $? "a dead mount unmounted"
up() { tr -d . < /proc/uptime | cut -d' ' -f1; }      # hundredths of a second
t=$(up); im /p/5 $N; im -u $N; im /p/5 $N; t=$((($(up) - t) / 2 + 1)); im -u $N
none=0; whole=0; bad=0; i=0
while [ $i -lt 30 ]; do
    /usr/lib/arielos/image-mount /p/5 $N 2>/dev/null & s=$!
    usleep $((i * t * 10000 * 13 / 300)); kill -9 $s 2>/dev/null; wait $s 2>/dev/null; sleep 0.3
    if grep -q "$M " /proc/mounts; then
        cmp $M/data/deep/er/Name.TXT /src/data/deep/er/Name.TXT && im -u $N && whole=$((whole + 1)) || bad=$((bad + 1))
    elif alive; then bad=$((bad + 1)); else none=$((none + 1)); fi
    i=$((i + 1))
done
echo "$none nothing, $whole whole, $bad bad" > /tmp/err; [ $bad = 0 ] && [ $none -gt 2 ] && [ $whole -gt 2 ]; ck $? "image-mount killed 30 times, after 0 to $((t * 126 / 10)) ms: $(cat /tmp/err)"
rm -rf $K; rmdir $P/* 2>/dev/null

cp /p/plain /t/x; put /t/x 5 '\200'; no "a store package" 1 "encrypted-store: a PlayStation Store package" /t/x
cp /p/plain /t/x; put /t/x 1 L; no "an update of changed blocks" 1 "update-not-supported: " /t/x
no "another passcode" 1 "encrypted-image: the passcode does not open this package" /p/pass
dd if=/p/5 of=/t/x bs=1000 count=$(($(wc -c < /p/5) / 1500)) 2>/dev/null; no "a cut package" 3 "damaged: " /t/x
no "a container's file that is not its digest's" 3 "damaged: a file of the container is not valid" /p/digest
dd if=/p/5 of=/t/x bs=50 count=1 2>/dev/null; no "fifty bytes of a package" 2 "unknown-format: " /t/x
echo hello > /t/x; no "neither an image nor a package" 2 "not an exFAT image" /t/x
! grep -q "TEST0000\|/t/\|/p/" $L; ck $? "the log has no file and no name"

mkdir -p /t/title; cp /p/5 /t/title/app.exfat; ends title /t/title $N /src > /tmp/err 2>&1; rc=$?; [ $rc = 7 ] && grep -q "disk image unmounted" /tmp/err && clean; ck $? "the launcher starts and ends a title kept as a package"
mkdir /t/drive; pack() { mount -t tmpfs x /t/drive && cp /p/5 /t/drive/ && im /t/drive/5 $N; }
off() { umount /t/drive 2>> /tmp/err; }
pack; ends shutdown > /tmp/err; rc=$?; [ $rc = 0 ] && off && ! alive; ck $? "PID 1's shutdown: unmounted, the package's file system free"
pack; kill -STOP $(cat $K/$N); ends shutdown old $N 2>/dev/null || ends shutdown $N > /dev/null; ! off; rc=$?; kill -9 $(cat $K/$N); sleep 1; off; ck $rc "control: without the wait for the server it is still busy"
pack; kill -STOP $(cat $K/$N); ends shutdown > /tmp/err; rc=$?; [ $rc = 0 ] && off; ck $? "a server that does not end: killed after 3 s"
pack; sleep 100 < $M/eboot.bin & s=$!; sleep 1; kill -9 $(cat $K/$N); ends shutdown > /tmp/err; rc=$?; [ $rc = 0 ] && off; ck $? "a dead server's mount, a file of it still open: detached"
kill $s
im /p/4 $N; echo z >> /src/data/deep/er/Name.TXT; tree /src > /t/x; tree $M > /t/got; im -u $N; ! cmp -s /t/x /t/got; ck $? "control: a changed source is seen"
echo "END pkg-mount"
poweroff -f
G
chmod +x "$r/init" "$r"/usr/lib/arielos/* "$r"/ctl/*
(cd "$r" && find . | cpio -o -H newc 2>/dev/null) > "$w/i.cpio"
# tsc=reliable: without KVM on a busy PC the kernel finds the emulated clock unstable and rewrites its own scheduler code for
# it while it runs, which the emulator does not survive (int3 in sched_clock_cpu, seen twice on 2026-12-29)
kvm=(); [ -w /dev/kvm ] && kvm=(-enable-kvm)
timeout "${ARIEL_PKG_TEST_TIMEOUT:-1200}" qemu-system-x86_64 "${kvm[@]}" -m 1024 -smp 4 -cpu max -nographic -no-reboot -nic none \
    -kernel "${IMAGE_KERNEL:-$out/images/bzImage}" -initrd "$w/i.cpio" -append "console=ttyS0 quiet panic=-1 tsc=reliable" < /dev/null > "$w/log" 2>&1 || true
tr -d '\r' < "$w/log" | grep -aoE "(PASS|FAIL|END) pkg-mount.*" > "$w/res" || true
cat "$w/res"
want=54
if ! grep -q "^END" "$w/res"; then tail -30 "$w/log"; echo "FAIL pkg-mount: the guest did not finish"; exit 1; fi
n="$(grep -c "^PASS" "$w/res" || true)"
[ "$n" = "$want" ] && ! grep -q "^FAIL" "$w/res" || { echo "pkg-mount-test: $n of $want passed"; exit 1; }
echo "pkg-mount-test: all $n passed"
