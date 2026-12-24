#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# usb-write with a drive that does not answer (shell/docs/slow-drives.md), offline: a fake mount whose
# remount of a named drive waits until the test lets it go (what state D is to its caller), a fake
# /proc/mounts and dd, the paths under a temporary folder. Needs no device; run as root (the
# script asks for it) or with the fake id. What the script does on real exFAT and FAT is os/image/qemu-test.sh's.
#
#   usb-write-test.sh [SCRIPT]    (default: the rootfs overlay's usr/lib/arielos/usb-write)
#
# Judged:
#   1  begin and end on a drive that answers: read-write, then read only, the record gone, no sync(1)
#   2  its end while the drive does not answer: it waits; the drive pulled meanwhile: exit 1, "the drive is gone"
#   3  a dead owner's copy on a drive that does not answer: a begin on ANOTHER drive is done within CLOSE_S + 3 s,
#      the stuck one's record kept apart; a begin on the stuck drive itself is refused, saying so
#   4  the stuck drive answers: it is read only by itself, and written again
#   5  a dead owner's copy on a drive that answers: closed and taken over, as before
#   6  an end that waits for its drive, its ariel_copy killed and another drive's copy opened meanwhile, then the drive
#      answers: the end removes its own record, the other copy's stays, a third writer is refused and that copy ends well
#   7  many ends and begins at once on the record: never a copy whose record is gone, never two open
# Control: CLOSE_S set past the test's patience, case 3's begin is still waiting.
set -uo pipefail
src="${1:-$(cd "$(dirname "$0")/.." && pwd)/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/usb-write}"
w="$(mktemp -d)"
trap 'rm -f "$w"/hold*; sleep 0.3; rm -rf "$w"' EXIT
bad=0
ck() { if [ "$1" = 0 ]; then echo "PASS usb-write: $2"; else echo "FAIL usb-write: $2"; bad=$((bad + 1)); fi; }
mkdir -p "$w/bin" "$w/run/usb"
script() { sed -e "s|/run/ariel|$w/run|g; s|/proc/mounts|$w/mounts|g; s|^CLOSE_S=.*|CLOSE_S=$1|; s|/dev/kmsg|/dev/null|; s|/dev/ttyS0|/dev/null|" "$src" > "$w/usb-write"; }
printf '#!/bin/sh\necho 0\n' > "$w/bin/id"
printf '#!/bin/sh\necho sync >> %s/synced\n' "$w" > "$w/bin/sync"
# a clean exFAT boot sector: zeros
printf '#!/bin/sh\nfor a; do case "$a" in of=*) head -c 4096 /dev/zero > "${a#of=}" ;; esac; done\n' > "$w/bin/dd"
cat > "$w/bin/mount" <<EOF
#!/bin/sh
o="\$2"; m="\$3"
while [ -e "$w/hold\${m##*usb}" ]; do sleep 0.1; done
sed -i "s#^\\([^ ]* \$m [^ ]*\\) r[ow],#\\1 \${o##*,},#" "$w/mounts"
EOF
chmod +x "$w"/bin/*
export PATH="$w/bin:$PATH"
drives() {
    rm -rf "$w"/run/usb-write* "$w"/hold* "$w/synced"
    printf '/dev/sda1 /mnt/usb0 exfat ro,nosuid 0 0\n/dev/sdb1 /mnt/usb1 exfat ro,nosuid 0 0\n' > "$w/mounts"
    echo 0 > "$w/run/usb/sda1"; echo 1 > "$w/run/usb/sdb1"
}
run() { sh "$w/usb-write" "$@" > "$w/out" 2> "$w/err"; }
mode() { awk -v m="/mnt/usb$1" '$2 == m { print substr($4, 1, 2) }' "$w/mounts"; }
script 2

drives
run 0 begin; r=$?; a="$(mode 0)"; run 0 end; e=$?
[ "$r$e" = 00 ] && [ "$a" = rw ] && [ "$(mode 0)" = ro ] && [ ! -d "$w/run/usb-write" ] && [ ! -e "$w/synced" ]
ck $? "begin $r ($a), end $e ($(mode 0)), no global sync"

drives
run 0 begin; touch "$w/hold0"
run 0 end & p=$!; sleep 1
kill -0 $p 2>/dev/null; waits=$?
sed -i '/usb0/d' "$w/mounts"; rm -f "$w/run/usb/sda1" "$w/hold0"
wait $p; e=$?
[ "$waits" = 0 ] && [ "$e" = 1 ] && grep -q "the drive is gone" "$w/err" && [ ! -d "$w/run/usb-write" ]
ck $? "pulled while its end waited: exit $e, $(cat "$w/err")"

# a copy whose owner is gone: this shell began it, so its record says a pid that is no ariel_copy
drives
run 0 begin; touch "$w/hold0"
t=$SECONDS; run 1 begin; r=$?; t=$((SECONDS - t))
[ "$r" = 0 ] && [ "$(mode 1)" = rw ] && [ "$t" -le 5 ] && [ -d "$w/run/usb-write.0" ]
ck $? "a dead owner's drive does not answer: another drive opened in $t s"
run 1 end; e=$?; run 0 begin; r=$?
[ "$e" = 0 ] && [ "$r" = 1 ] && grep -q "does not answer: its last copy is still being closed" "$w/err"
ck $? "the stuck drive itself: exit $r, $(cat "$w/err")"
rm -f "$w/hold0"; sleep 0.5; m="$(mode 0)"
run 0 begin; r=$?
[ "$m" = ro ] && [ "$r" = 0 ] && [ "$(mode 0)" = rw ] && [ ! -d "$w/run/usb-write.0" ]
ck $? "it answers: read only by itself ($m), written again ($r)"
run 0 end

drives
run 0 begin; run 1 begin; r=$?
[ "$r" = 0 ] && [ "$(mode 0)" = ro ] && [ "$(mode 1)" = rw ] && [ ! -d "$w/run/usb-write.0" ]
ck $? "a dead owner's drive that answers: closed and taken over"

# the owner's name is read in /proc/<pid>/comm: a shell under the name ariel_copy runs what it is told, then waits
cp "$(command -v bash)" "$w/bin/ariel_copy"
owner() {   # $1: a file made once its commands are done; the rest: the commands
    ariel_copy -c "$2; echo \$? > $1; while [ -d $w ] && [ ! -e $w/leave ]; do sleep 0.1; done" &
}
drives; rm -f "$w/leave" "$w"/did*
owner "$w/did0" "sh $w/usb-write 0 begin"; sleep 1
o0="$(cat "$w/run/usb-write/owner")"
touch "$w/hold0"
sh "$w/usb-write" 0 end > /dev/null 2> "$w/err0" & p=$!; sleep 1
kill -9 "$o0"; wait "$o0" 2>/dev/null
owner "$w/did1" "sh $w/usb-write 1 begin"; sleep 4
r="$(cat "$w/did1" 2>/dev/null)"; o1="$(cat "$w/run/usb-write/owner" 2>/dev/null)"
rm -f "$w/hold0"; wait $p; e=$?
[ "$r" = 0 ] && [ -n "$o1" ] && [ "$o1" != "$o0" ] && [ "$e" = 0 ] && [ ! -d "$w/run/usb-write.0" ] &&
    [ "$(cat "$w/run/usb-write/slot" 2>/dev/null)" = 1 ]
ck $? "a late end of drive 0 (exit $e): drive 1's record is '$(cat "$w/run/usb-write/slot" 2>/dev/null)', drive 0's set aside gone"
run 0 begin; r=$?
[ "$r" = 1 ] && grep -q "a copy is already open on /mnt/usb1" "$w/err"
ck $? "a second writer meanwhile: exit $r, $(cat "$w/err")"
run 1 end; e=$?; touch "$w/leave"
[ "$e" = 0 ] && [ "$(mode 1)" = ro ]
ck $? "drive 1's own end: exit $e ($(mode 1)) $(cat "$w/err")"

drives; rm -f "$w/leave" "$w"/did*
cat > "$w/turns" <<EOF
for k in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
    sh $w/usb-write \$1 begin 2>/dev/null || { sleep 0.0\$1; continue; }
    [ "\$(cat $w/run/usb-write/slot)" = "\$1" ] && ! [ -e $w/open ] || echo "\$1: not alone" >> $w/did
    touch $w/open; sleep 0.02; rm -f $w/open
    sh $w/usb-write \$1 end 2>> $w/did || echo "\$1: its end failed" >> $w/did
    echo "\$1" >> $w/done
done
EOF
touch "$w/did" "$w/done"
ariel_copy "$w/turns" 0 & a=$!; ariel_copy "$w/turns" 1 & b=$!; wait $a $b
[ ! -s "$w/did" ] && [ "$(sort -u "$w/done" | wc -l)" = 2 ] && [ ! -d "$w/run/usb-write" ]
ck $? "two writers in turns, $(wc -l < "$w/done") copies: $(sort "$w/did" | uniq -c | head -3 | tr '\n' ' ')none beside another, none lost its record"

script 60
drives
run 0 begin; touch "$w/hold0"
run 1 begin & p=$!; sleep 6
kill -0 $p 2>/dev/null; ck $? "control: with no limit the begin on another drive still waits after 6 s"
rm -f "$w/hold0"; wait $p
echo "usb-write-test: $bad failure(s)"
[ "$bad" = 0 ]
