#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - ariel_copy on a fake console tree (sdk/PROPOSAL-title-copy.md, step 1), CPU only.
#   bash copy_test.sh            (make -C shell check)
# The tree: R/user/app (console storage) and R/mnt/usb0..3, plain folders whose file system types
# are given by ARIEL_COPY_FS (usb0 and usb1 exFAT, usb2 NTFS, usb3 FAT32); "usb-write" is a fake
# that logs its calls. Judged: a copy in over a link, a clash, a move out, the refusals (NTFS, a
# 4 GiB file for FAT, no space, a link in the title, a folder that is not a title, one outside
# the storages, a second copy at once), a cancel, a source lost mid-copy, the sweep, the deletes;
# the console's own homebrew folders (deleted there, never copied) and an interrupted delete swept;
# every title folder deleted whatever it holds, wherever it is registered from and with no valid
# param.json, and what is never deleted (8d);
# ext1 and step 2b's link (Amendment 2; a move links before it deletes); the flush each 64 MiB
# and a syncfs error (Amendment 1); a delete's count and its closing state (11); a disk image installed (12); a package (13);
# a package's file deleted (14).
# The same folder by another spelling on a drive that ignores case (8i, casefold.c), a move cut after its
# rename (9b), a pipe where a file is read (before 8f).
# The other games inside a title and a scan root that is itself one (8d, 8j), with --with-nested as their control.
# The removal by descriptor (8f), the links and the name set aside (8g), the sweep's own folders only (8h), the
# evidence (8e), each with its control. Controls: a file written one byte short is caught by the length check, and with the check off
# it is this test's comparison that sees it; the swap with the link left in place fails; ext1 with
# no helper cannot land; the flush tree tells the per-chunk count from per-file and end-only; the
# syncfs error's predicate is false with no error; step 2b skipped is seen; the real folder's
# predicate is false for a link; a move onto ext1 that deletes before it links (the old order)
# is seen; the homebrew folders not known, any depth taken, a copy taken, a drive's title renamed
# beside itself and a sweep of the top folders only are each seen by their check's predicate, and so
# is each rule of 8d taken away.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
bin="$here/ariel_copy"
[ -x "$bin" ] || { echo "FAIL copy: $bin missing (make ariel_copy)"; exit 1; }
bad=0; n=0; ctl_bad=0; nctl=0
pass() { n=$((n + 1)); }
fail() { echo "FAIL copy: $*"; bad=$((bad + 1)); }
check() { if [ "$2" = ok ]; then pass; else fail "$1"; [ -n "${3:-}" ] && echo "$3" | tail -6; fi; }

T="$(mktemp -d)"; S="$(mktemp -d /dev/shm/copy-test-XXXXXX)"; trap 'rm -rf "$T" "$S"' EXIT
R="$T/root"; A="$R/user/app"; log="$T/usb-write.log"
mkdir -p "$A" "$R"/mnt/usb{0,1,2,3}
# its "end" fails (logged "held") while ariel_copy, its parent, still holds a descriptor under a
# staging folder: on the board that keeps the read-only remount busy
cat > "$T/usb-write" <<EOF
#!/bin/sh
held=""
[ "\$2" = end ] && for f in /proc/\$PPID/fd/*; do case "\$(readlink "\$f")" in */.copy-*) held=" held";; esac; done
echo "\$1 \$2\$held" >> "$log"
[ -z "\$held" ]
EOF
chmod 0755 "$T/usb-write"
export ARIEL_COPY_FS="console=ext4,usb0=exfat,usb1=exfat,usb2=ntfs3,usb3=vfat"
run() { "$bin" --root "$R" --usb-write "$T/usb-write" "$@" > "$T/out" 2>&1; rc=$?; out="$(cat "$T/out")"; last="$(tail -1 "$T/out")"; }
title() {   # $1 folder, $2 title id, $3 files of 1 MiB
    mkdir -p "$1/sce_sys" "$1/data/deep" && echo "code of $2" > "$1/eboot.bin" &&
        printf '{"titleId":"%s","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"Test %s"}}}\n' "$2" "$2" > "$1/sce_sys/param.json"
    echo "a small file" > "$1/data/deep/small.txt"
    for i in $(seq 1 "${3:-1}"); do head -c 1048576 /dev/urandom > "$1/data/blob$i.bin"; done
}
same() { diff -r "$1" "$2" > /dev/null 2>&1; }
nostage() { [ -z "$(find "$R" -name '.copy-*' ! -name .copy.lock 2>/dev/null)" ]; }

# 1. A copy in: the title on a drive under another folder name, its link in /user/app.
title "$R/mnt/usb0/homebrew/Some Game" PPSA00001 3
ln -s "$R/mnt/usb0/homebrew/Some Game" "$A/PPSA00001"
: > "$log"
run copy "$A/PPSA00001" console
bytes=$(find "$R/mnt/usb0/homebrew/Some Game" -type f -printf '%s\n' | awk '{s+=$1} END{print s}')
check "copy in: exit 0, 'end ok <bytes> <files>'" "$([ $rc = 0 ] && [ "$last" = "end ok $bytes 6" ] && echo ok)" "$out"
check "copy in: the first line names the op, the id and the resolved source" \
    "$(head -1 "$T/out" | grep -qx "ariel-copy 1 copy PPSA00001 $R/mnt/usb0/homebrew/Some Game" && echo ok)" "$out"
check "copy in: total, states in order, a last progress at the total" \
    "$(grep -qx "total $bytes 6" "$T/out" && [ "$(grep '^state' "$T/out" | tr '\n' ' ')" = "state copying state syncing state swapping " ] && grep -qx "progress $bytes $bytes -" "$T/out" && echo ok)" "$out"
check "copy in: /user/app/PPSA00001 is a real folder equal to the source, the source kept" \
    "$([ -d "$A/PPSA00001" ] && [ ! -L "$A/PPSA00001" ] && same "$A/PPSA00001" "$R/mnt/usb0/homebrew/Some Game" && echo ok)"
check "copy in: no staging left, the drive never made writable" "$(nostage && [ ! -s "$log" ] && echo ok)" "$(cat "$log")"

# 2. A clash: the same title again (the target name is a real folder now).
run copy "$R/mnt/usb0/homebrew/Some Game" console
check "clash: 'end exists', exit 1, nothing replaced" "$([ $rc = 1 ] && [ "$last" = "end exists $A/PPSA00001" ] && nostage && echo ok)" "$out"

# 3. A move out to an exFAT drive.
title "$A/PPSA00002" PPSA00002 2
cp -a "$A/PPSA00002" "$T/keep2"
: > "$log"
run move "$A/PPSA00002" usb1
check "move out: exit 0, the title at the drive's top level equal to the original" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && same "$R/mnt/usb1/PPSA00002" "$T/keep2" && echo ok)" "$out"
check "move out: the console's folder gone, no staging" "$([ ! -e "$A/PPSA00002" ] && nostage && echo ok)"
check "move out: the drive opened and closed once, in that order" "$([ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ] && echo ok)" "$(cat "$log")"
check "move out: the state line of the source's removal" "$(grep -qx 'state deleting' "$T/out" && echo ok)" "$out"

# 4. The refusals, each before anything is written.
title "$A/PPSA00003" PPSA00003 1
: > "$log"
run move "$A/PPSA00003" usb2
check "NTFS: 'end read-only ntfs3', never opened, the source kept" \
    "$([ $rc = 1 ] && [ "$last" = "end read-only ntfs3" ] && [ ! -s "$log" ] && [ -d "$A/PPSA00003" ] && [ -z "$(ls -A "$R/mnt/usb2")" ] && echo ok)" "$out"
title "$A/PPSA00004" PPSA00004 1
truncate -s 4294967296 "$A/PPSA00004/data/big.bin"          # 4 GiB, sparse
run move "$A/PPSA00004" usb3
check "FAT32: a 4 GiB file refused by name" "$([ $rc = 1 ] && [ "$last" = "end too-large-for-fat32 data/big.bin" ] && [ ! -s "$log" ] && [ -z "$(ls -A "$R/mnt/usb3")" ] && echo ok)" "$out"
truncate -s 4294967295 "$A/PPSA00004/data/big.bin"          # one byte under: the limit itself is allowed
ARIEL_COPY_CTL=free=1 run move "$A/PPSA00004" usb3
check "FAT32: one byte under 4 GiB is not refused for its size (stopped by the space check instead)" \
    "$(grep -q '^end no-space ' <<<"$last" && echo ok)" "$out"
rm -rf "$A/PPSA00004"
ARIEL_COPY_CTL=free=4096 run move "$A/PPSA00003" usb1
check "no space: 'end no-space <needed> 4096', nothing written, never opened" \
    "$([ $rc = 1 ] && grep -qE '^end no-space [0-9]+ 4096$' <<<"$last" && [ ! -e "$R/mnt/usb1/PPSA00003" ] && [ ! -s "$log" ] && nostage && echo ok)" "$out"
ln -s /etc/passwd "$A/PPSA00003/data/link"
run move "$A/PPSA00003" usb1
check "a link inside the title: 'end unsupported data/link'" "$([ $rc = 1 ] && [ "$last" = "end unsupported data/link" ] && nostage && echo ok)" "$out"
rm "$A/PPSA00003/data/link"
mkdir -p "$A/NotATitle" && echo x > "$A/NotATitle/file"
run delete "$A/NotATitle"
check "not a title: 'end not-a-title', the folder kept" "$([ $rc = 1 ] && [ "$last" = "end not-a-title no eboot.bin, no sce_sys, no link in user/app" ] && [ -f "$A/NotATitle/file" ] && echo ok)" "$out"
title "$R/elsewhere/PPSA00009" PPSA00009 1
run delete "$R/elsewhere/PPSA00009"
check "outside the storages: 'end outside', the folder kept" "$([ $rc = 1 ] && [ "$last" = "end outside" ] && [ -f "$R/elsewhere/PPSA00009/eboot.bin" ] && echo ok)" "$out"
run copy "$A/PPSA00003" console
check "the same storage: 'end same-storage'" "$([ $rc = 1 ] && [ "$last" = "end same-storage" ] && echo ok)" "$out"
run copy "$A/PPSA00003"
check "usage: exit 2, 'end usage'" "$([ $rc = 2 ] && grep -q '^end usage ' <<<"$last" && echo ok)" "$out"
( flock 9; sleep 3 ) 9> "$A/.copy.lock" &
holder=$!; sleep 0.3
run move "$A/PPSA00003" usb1
check "a second one at once: 'end busy'" "$([ $rc = 1 ] && [ "$last" = "end busy" ] && [ ! -e "$R/mnt/usb1/PPSA00003" ] && echo ok)" "$out"
kill $holder 2>/dev/null; wait $holder 2>/dev/null

# 5. A cancel mid-copy: SIGTERM, the staging removed, the drive closed, the source whole.
title "$A/PPSA00005" PPSA00005 12
cp -a "$A/PPSA00005" "$T/keep5"
: > "$log"
ARIEL_COPY_CTL=slow "$bin" --root "$R" --usb-write "$T/usb-write" move "$A/PPSA00005" usb0 > "$T/out" 2>&1 &
pid=$!; sleep 0.25
[ -d "$R/mnt/usb0/.copy-PPSA00005" ] && mid=ok || mid=""
kill -TERM $pid; wait $pid; rc=$?; last="$(tail -1 "$T/out")"
check "cancel: the staging folder was there mid-copy (the signal came during the copy)" "$mid"
check "cancel: 'end cancelled', exit 1" "$([ $rc = 1 ] && [ "$last" = "end cancelled" ] && echo ok)" "$(cat "$T/out")"
check "cancel: no staging, no target, the source whole, the drive closed" \
    "$(nostage && [ ! -e "$R/mnt/usb0/PPSA00005" ] && same "$A/PPSA00005" "$T/keep5" && [ "$(tr '\n' ' ' < "$log")" = "0 begin 0 end " ] && echo ok)" "$(cat "$log")"

# 6. The source lost mid-copy (a drive pulled): its files go while the copy runs.
title "$R/mnt/usb1/PPSA00006" PPSA00006 12
ARIEL_COPY_CTL=slow "$bin" --root "$R" --usb-write "$T/usb-write" copy "$R/mnt/usb1/PPSA00006" console > "$T/out" 2>&1 &
pid=$!; sleep 0.25
rm -rf "$R/mnt/usb1/PPSA00006"; wait $pid; rc=$?; last="$(tail -1 "$T/out")"
check "source lost: 'end source-gone', exit 1, no staging, no target" \
    "$([ $rc = 1 ] && [ "$last" = "end source-gone" ] && nostage && [ ! -e "$A/PPSA00006" ] && echo ok)" "$(cat "$T/out")"

# 7. The sweep: what an interrupted run of the version before the records left (no record), on console
# storage and on a writable drive.
mkdir -p "$A/.copy-PPSA00077/sce_sys" "$R/mnt/usb1/.copy-PPSA00078.del" "$R/mnt/usb2/.copy-PPSA00079"
ln -s "$R/mnt/ext1/PPSA00077" "$A/.copy-PPSA00077.link"
: > "$log"
run sweep
check "sweep: exit 0, the console's and the exFAT drive's leftovers gone, each named" \
    "$([ $rc = 0 ] && [ ! -e "$A/.copy-PPSA00077" ] && [ ! -L "$A/.copy-PPSA00077.link" ] && [ ! -e "$R/mnt/usb1/.copy-PPSA00078.del" ] && [ "$(grep -c '^swept ' "$T/out")" = 3 ] && echo ok)" "$out"
check "sweep: the NTFS drive's leftover left alone, only the exFAT drive opened" \
    "$([ -d "$R/mnt/usb2/.copy-PPSA00079" ] && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ] && echo ok)" "$(cat "$log")"
rmdir "$R/mnt/usb2/.copy-PPSA00079"

# 8. Deletes: on console storage; on a drive (its link in /user/app goes too); on NTFS refused.
run delete "$A/PPSA00003"
check "delete on console storage: gone, 'end ok', no staging" "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ ! -e "$A/PPSA00003" ] && nostage && echo ok)" "$out"
ln -s "$R/mnt/usb1/PPSA00002" "$A/PPSA00002"
: > "$log"
run delete "$A/PPSA00002"
check "delete on a drive: the folder and its link gone, the drive opened and closed" \
    "$([ $rc = 0 ] && [ ! -e "$R/mnt/usb1/PPSA00002" ] && [ ! -L "$A/PPSA00002" ] && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ] && nostage && echo ok)" "$out"
title "$R/mnt/usb2/PPSA00008" PPSA00008 1
: > "$log"
run delete "$R/mnt/usb2/PPSA00008"
check "delete on NTFS: 'end read-only ntfs3', kept, never opened" \
    "$([ $rc = 1 ] && [ "$last" = "end read-only ntfs3" ] && [ -f "$R/mnt/usb2/PPSA00008/eboot.bin" ] && [ ! -s "$log" ] && echo ok)" "$out"

# 8b. The console's own homebrew folders, R/data/homebrew and R/data/etaHEN/games: a title there is
# a link in /user/app (launcher/register.h). tree: every entry of R with its type and link target.
tree() { find "$R" -printf '%y %p %l\n' | sort; }
# only $1 (a title folder) and $2 (its link) went since $T/before
only_gone() { grep -vF "$1" "$T/before" | grep -vF " $2 " > "$T/want"; tree | cmp -s - "$T/want"; }
data_deleted() { [ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ ! -e "$1" ] && [ ! -L "$2" ] && only_gone "$1" "$2"; }
H="$R/data/homebrew"; E="$R/data/etaHEN/games"
title "$H/PPSA00060" PPSA00060 1; ln -s "$H/PPSA00060" "$A/PPSA00060"
title "$H/PPSA00061" PPSA00061 1; ln -s "$H/PPSA00061" "$A/PPSA00061"
title "$E/A Game" PPSA00062 1; ln -s "$E/A Game" "$A/PPSA00062"
tree > "$T/before"; : > "$log"
ARIEL_COPY_CTL=no-data-roots,no-link-place run delete "$A/PPSA00060"
if [ "$last" = "end outside" ] && ! data_deleted "$H/PPSA00060" "$A/PPSA00060"; then pass
else fail "control: with the homebrew folders not known the delete's check still passed (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
run delete "$A/PPSA00060"
check "delete in /data/homebrew: 'end ok', the folder and its link gone, nothing else, no drive opened" \
    "$(data_deleted "$H/PPSA00060" "$A/PPSA00060" && [ ! -s "$log" ] && echo ok)" "$out"
tree > "$T/before"
run delete "$A/PPSA00062"
check "delete in /data/etaHEN/games: 'end ok', the folder and its link gone, nothing else" \
    "$(data_deleted "$E/A Game" "$A/PPSA00062" && echo ok)" "$out"
# what is not a direct child of the two folders
refused() { [ $rc = 1 ] && [ "$last" = "end outside" ] && tree | cmp -s - "$T/before"; }
title "$H/Dir/PPSA00063" PPSA00063 1
title "$R/data/other/PPSA00064" PPSA00064 1
title "$R/data/homebrew2/PPSA00065" PPSA00065 1
title "$H/.copy-PPSA00066" PPSA00066 1
ln -s "$R/elsewhere/PPSA00009" "$H/PPSA00009"
title "$H" PPSA00067 1; title "$E" PPSA00068 1
tree > "$T/before"
for p in "$H/Dir/PPSA00063" "$R/data/other/PPSA00064" "$R/data/homebrew2/PPSA00065" "$H/.copy-PPSA00066" \
         "$H/PPSA00009" "$H" "$E" "$H/PPSA00061/../../homebrew"; do
    run delete "$p"
    check "delete of ${p#"$R"}: 'end outside', nothing touched" "$(refused && echo ok)" "$out"
done
ARIEL_COPY_CTL=deep-data run delete "$H/Dir/PPSA00063"
if [ $rc = 0 ] && ! refused; then pass
else fail "control: with any depth taken the refusal's check still passed (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
# the folder itself a link: what it leads to is not one of the two
mv "$R/data/etaHEN/games" "$R/data/other/games"; ln -s "$R/data/other/games" "$R/data/etaHEN/games"
title "$R/data/other/games/PPSA00069" PPSA00069 1
tree > "$T/before"
run delete "$R/data/etaHEN/games/PPSA00069"
check "delete through a link in the place of /data/etaHEN/games: 'end outside', nothing touched" "$(refused && echo ok)" "$out"
rm "$R/data/etaHEN/games"; mkdir "$R/data/etaHEN/games"
rm -rf "$R/data/other" "$R/data/homebrew2" "$H/Dir" "$H/.copy-PPSA00066" "$H/PPSA00009" "$H/eboot.bin" "$H/sce_sys" "$H/data"
# a copy or a move of a title there: refused, nothing written
tree > "$T/before"
for op in "copy usb1" "move usb1" "copy console" "move console" "copy ext1" "move ext1"; do
    run "${op% *}" "$A/PPSA00061" "${op#* }"
    check "${op% *} from /data/homebrew to ${op#* }: 'end outside', nothing touched" "$(refused && echo ok)" "$out"
done
ARIEL_COPY_CTL=copy-data run copy "$A/PPSA00061" usb1
if [ $rc = 0 ] && ! refused; then pass
else fail "control: with a copy taken the refusal's check still passed (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
rm -rf "$R/mnt/usb1/PPSA00061"

# 8c. An interrupted delete (killed right after its rename) is finished by the next sweep: in
# /data, and on a drive whatever the title's depth; what a delete before 2026-12-23 left beside a
# drive's title too. Not swept: another name, a name of no record under /data (no version left one there),
# a link, what a linked homebrew folder leads to.
interrupted() { ARIEL_COPY_CTL="kill-aside${2:-}" run delete "$1" 2>/dev/null; [ $rc = 137 ] && [ ! -e "$1" ]; }
dels() { find "$R" -name '.copy-*.del' -type d ! -path "$R/elsewhere/*"; }
leave() {
    title "$E/PPSA00070" PPSA00070 1
    interrupted "$E/PPSA00070" && [ "$(asides "$E")" = 1 ] &&
        mkdir -p "$R"/mnt/usb0/homebrew/.copy-PPSA00072.del/sce_sys "$R"/mnt/usb0/etaHEN/games/.copy-PPSA00073.del
}
asides() { find "$1" -maxdepth 1 -type d -regextype egrep -regex '.*/[.]copy-[0-9a-f]{16}[.]del' | wc -l; }
kept() { [ -d "$H/.copy-notes" ] && [ -d "$H/.copy-PPSA00074" ] && [ -L "$H/.copy-PPSA00075.del" ] && [ -d "$R/elsewhere/.copy-PPSA00076.del" ] && [ -f "$R/elsewhere/PPSA00009/eboot.bin" ]; }
mkdir -p "$H/.copy-notes" "$H/.copy-PPSA00074" "$R/elsewhere/.copy-PPSA00076.del"
ln -s "$R/elsewhere/PPSA00009" "$H/.copy-PPSA00075.del"
ln -s "$R/elsewhere" "$R/mnt/usb1/homebrew"
check "an interrupted delete in /data/etaHEN/games: the folder left aside" "$(leave && echo ok)" "$out"
swept() { [ $rc = 0 ] && [ -z "$(dels)" ] && kept; }
ARIEL_COPY_CTL=top-sweep run sweep
if [ $rc = 0 ] && ! swept; then pass
else fail "control: with only the top folders swept the sweep's check still passed (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
: > "$log"
run sweep
check "sweep: the deletes' leftovers in the homebrew folders of /data and of a drive gone, 3 named, only that drive opened; another name, a link and a linked folder's left alone" \
    "$(swept && [ "$(grep -c '^swept ' "$T/out")" = 3 ] && [ "$(tr '\n' ' ' < "$log")" = "0 begin 0 end " ] && echo ok)" "$out; $(cat "$log")"
title "$R/mnt/usb1/Games/Deep/PPSA00077" PPSA00077 1
interrupted "$R/mnt/usb1/Games/Deep/PPSA00077"; cut=$?
run sweep
check "an interrupted delete deep in a drive: the next sweep leaves nothing" "$([ $cut = 0 ] && swept && echo ok)" "$out"
title "$R/mnt/usb1/Games/Deep/PPSA00077" PPSA00077 1
interrupted "$R/mnt/usb1/Games/Deep/PPSA00077" ,aside-beside; cut=$?
run sweep
if [ $cut = 0 ] && [ $rc = 0 ] && ! swept; then pass
else fail "control: with the title renamed beside itself the sweep's check still passed (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
rm -rf "$R/mnt/usb1/Games" "$R/mnt/usb1/homebrew" "$R/elsewhere/.copy-PPSA00076.del" "$H/.copy-notes" "$H/.copy-PPSA00074" "$H/.copy-PPSA00075.del"
rm -f "$A"/.copy.rec-*                 # the control's, whose folder was removed by hand

# 8d. Any title folder of the user's can go (the author, 2026-12-23), on a tree of its own: whatever it
# contains, wherever the registration takes it from, with no valid param.json; and what never goes.
R1="$R"; A1="$A"; R="$T/root2"; A="$R/user/app"; H="$R/data/homebrew"
mkdir -p "$A" "$H" "$R/data/shadowmount" "$R"/mnt/usb{0,2} "$R/elsewhere" "$T/far/dir"
echo "far" > "$T/far/dir/file"
run sweep                                                       # the lock file made: the tree compared from here
gone() { [ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ ! -e "$1" ] && [ ! -L "$1" ] && only_gone "$1" "${2:-no link}"; }
stays() { [ $rc = 1 ] && [ "$last" = "end $1" ] && tree | cmp -s - "$T/before"; }
seen_not() { if "${@:2}"; then fail "control: $1: the check still passed (rc $rc, '$last')"; ctl_bad=1; else pass; fi; nctl=$((nctl + 1)); }
# links and special files inside: removed themselves; what they lead to is as it was
title "$H/PPSA00080" PPSA00080 1; ln -s "$H/PPSA00080" "$A/PPSA00080"
title "$H/PPSA00081" PPSA00081 1; ln -s "$H/PPSA00081" "$A/PPSA00081"
cp -a "$H/PPSA00081" "$T/keep81"; cp -a "$T/far" "$T/keepfar"
D="$H/PPSA00080/data"
ln -s "$T/far/dir" "$D/a-folder"; ln -s "$T/far/dir/file" "$D/a-file"; ln -s "$H/PPSA00081" "$D/a-title"
ln -s ../eboot.bin "$D/inner"; ln -s /nowhere "$D/dangling"; mkfifo "$D/fifo"
tree > "$T/before"
targets() { same "$T/far" "$T/keepfar" && same "$H/PPSA00081" "$T/keep81"; }
ARIEL_COPY_CTL=refuse-links run delete "$H/PPSA00080"
seen_not "a link refused" gone "$H/PPSA00080" "$A/PPSA00080"
run delete "$H/PPSA00080"
check "delete with links and a fifo inside: 'end ok', the folder and its own link gone, what the links lead to and the other title's link untouched" \
    "$(gone "$H/PPSA00080" "$A/PPSA00080" && targets && echo ok)" "$out"
# config.ini's scanpath two deep and manual.lst
printf 'scanpath=/data/mine/\nscanpath=/nowhere\nscan_depth=2\n' > "$R/data/shadowmount/config.ini"
printf '/data/solo/deep/One Game\n' > "$R/data/shadowmount/manual.lst"
M="$R/data/mine"; S="$R/data/solo/deep/One Game"
cfg_title() { title "$1" "$2" 1; ln -s "$1" "$A/$2"; tree > "$T/before"; }
i=82
for p in "$M/One" "$M/Group/Two" "$S" "$H/Still"; do
    id="PPSA000$i"; i=$((i + 1)); cfg_title "$p" "$id"
    if [ "$p" != "$H/Still" ]; then
        ARIEL_COPY_CTL=no-config,no-link-place run delete "$p"
        seen_not "the configuration not read, ${p#"$R"}" gone "$p" "$A/$id"
    fi
    run delete "$A/$id"
    check "delete of ${p#"$R"}, registered by the configuration (or a default root): 'end ok', only it and its link gone" "$(gone "$p" "$A/$id" && echo ok)" "$out"
done
"$bin" --root "$R" sweep 2> "$T/err" > "$T/out"
check "the reader's own lines go to stderr, the protocol's first line stays first" \
    "$(head -1 "$T/out" | grep -q '^ariel-copy 1 sweep ' && ! grep -q '^\[register\]' "$T/out" && grep -q '^\[register\] scanpath=/nowhere' "$T/err" && echo ok)" "$(cat "$T/out")"
# interrupted there: swept
left() {
    title "$M/Group/Two" PPSA00086 1; title "$S" PPSA00087 1; title "$M/One" PPSA00088 1
    for p in "$M/Group/Two" "$S" "$M/One"; do interrupted "$p" || return 1; done
    [ "$(asides "$M/Group")" = 1 ] && [ "$(asides "$R/data/solo/deep")" = 1 ] && [ "$(asides "$M")" = 1 ]
}
check "interrupted deletes in the configured places: left aside beside the titles" "$(left && echo ok)"
clean() { [ $rc = 0 ] && [ -z "$(dels)" ]; }
ARIEL_COPY_CTL=top-sweep run sweep
seen_not "only the top folders swept" clean
run sweep
check "sweep: the three gone, each named" "$(clean && [ "$(grep -c '^swept ' "$T/out")" = 3 ] && echo ok)" "$out"
# a folder inside a title is no place, however deep the scan
title "$M/Whole" PPSA00089 1; mkdir "$M/Whole/part"; echo x > "$M/Whole/part/eboot.bin"
tree > "$T/before"; cp -a "$M/Whole" "$T/keep89"
run delete "$M/Whole/part"
check "delete of a folder inside a title, two deep: 'end outside'" "$(stays outside && echo ok)" "$out"
ARIEL_COPY_CTL=in-title run delete "$M/Whole/part"
seen_not "a folder inside a title taken" stays outside
# no valid param.json: damaged, missing, a bad titleId, no eboot.bin, only a registration link
broken() {
    title "$1" PPSA00090 1
    case "$2" in
        damaged) echo '{"titleId":' > "$1/sce_sys/param.json" ;;
        no-param) rm "$1/sce_sys/param.json" ;;
        no-sce_sys) rm -r "$1/sce_sys" ;;
        bad-id) echo '{"titleId":"../x"}' > "$1/sce_sys/param.json" ;;
        no-eboot) rm "$1/eboot.bin" ;;
        link-only) rm -r "$1/eboot.bin" "$1/sce_sys" ;;
    esac
    [ "${3:-}" ] && ln -s "$1" "$3"
    tree > "$T/before"
}
for w in damaged no-param no-sce_sys bad-id no-eboot link-only; do
    broken "$H/Broken" $w "$A/PPSA00090"
    if [ $w = damaged ]; then
        ARIEL_COPY_CTL=need-param run delete "$H/Broken"
        seen_not "a readable titleId needed" gone "$H/Broken" "$A/PPSA00090"
    fi
    run delete "$A/PPSA00090"
    check "delete of a title in its place, $w: 'end ok', '-' or its id on the first line" \
        "$(gone "$H/Broken" "$A/PPSA00090" && head -1 "$T/out" | grep -qxE "ariel-copy 1 delete (-|PPSA00090) $H/Broken" && echo ok)" "$out"
    rm -f "$A/PPSA00090"
done
for p in "$A/PPSA00090" "$M/Group/Broken" "$S" "$R/mnt/usb0/Broken" "$R/mnt/usb0/homebrew/Broken"; do
    broken "$p" damaged
    run delete "$p"
    check "delete of ${p#"$R"} with a damaged param.json: 'end ok'" "$(gone "$p" && echo ok)" "$out"
done
broken "$R/mnt/usb2/Broken" damaged; : > "$log"
run delete "$R/mnt/usb2/Broken"
check "the same on NTFS: 'end read-only ntfs3', never opened" "$(stays "read-only ntfs3" && [ ! -s "$log" ] && echo ok)" "$out"
broken "$R/mnt/usb0/Some/Deep/Broken" damaged
run delete "$R/mnt/usb0/Some/Deep/Broken"
check "a damaged param.json out of a title's place on a drive: 'end not-a-title', kept" \
    "$([ $rc = 1 ] && grep -q '^end not-a-title sce_sys/param.json' <<<"$last" && tree | cmp -s - "$T/before" && echo ok)" "$out"
mkdir "$H/Photos"; echo x > "$H/Photos/one.png"; tree > "$T/before"
nothing="not-a-title no eboot.bin, no sce_sys, no link in user/app"
run delete "$H/Photos"
check "a folder nothing says is a title: '$nothing', kept" "$(stays "$nothing" && echo ok)" "$out"
ARIEL_COPY_CTL=any-folder run delete "$H/Photos"
seen_not "any folder taken" stays "$nothing"
# Never: a storage's top folder, a root, a parent of a root or of another title, the system's own, the
# way there by a link. Each has a title's own files, so only its place refuses it.
printf 'scanpath=/data\nscanpath=/data/mine\nscan_depth=2\nscanpath=/data/by-link\n' > "$R/data/shadowmount/config.ini"
mkdir -p "$R/mnt/usb0/etaHEN/games" "$R/mnt/usb0/homebrew" "$R/data/solo/deep/One Game"
ln -s "$R/elsewhere" "$R/data/by-link"
title "$R/elsewhere/PPSA00091" PPSA00091 1
for p in "$A" "$R/data" "$R/data/homebrew" "$R/data/mine" "$R/data/shadowmount" "$R/data/solo" "$R/data/solo/deep" "$R/data/solo/deep/One Game" "$R/user" \
         "$R/mnt/usb0" "$R/mnt/usb0/homebrew" "$R/mnt/usb0/etaHEN" "$R/mnt/usb0/etaHEN/games" "$R"; do
    title "$p" PPSA00092 0
done
mkdir "$R/data/shadowmount/part"; ln -s "$R/data/shadowmount/part" "$A/PPSA00119"
tree > "$T/before"
while read -r p want; do
    run delete "$R$p"
    check "never deleted: ${p:-/}: 'end $want'" "$(stays "${want//@/$R}" && echo ok)" "$out"
done <<EOF
/user/app outside
/user outside
/data outside
/mnt/usb0 outside
/elsewhere/PPSA00091 outside
/data/by-link/PPSA00091 outside
/data/homebrew/../../data outside
/data/homebrew outside holds @/data/homebrew
/data/mine outside holds @/data/mine
/data/solo/deep outside
/data/shadowmount outside system @/data/shadowmount
/data/shadowmount/part outside system @/data/shadowmount
/mnt/usb0/homebrew outside holds @/mnt/usb0/homebrew
/mnt/usb0/etaHEN outside holds @/mnt/usb0/etaHEN/games
/mnt/usb0/etaHEN/games outside holds @/mnt/usb0/etaHEN/games
EOF
ARIEL_COPY_CTL=skip-roots run delete "$A/PPSA00119"
seen_not "the registration's own folder taken" stays "outside system $R/data/shadowmount"
# a manual.lst folder in a title is no root: a game inside like any other, or a title of the library
ln -s "$R/data/solo/deep/One Game" "$A/PPSA00124"; tree > "$T/before"
run delete "$R/data/solo"
check "a title holding a manual.lst folder in the library: 'end outside holds', kept" "$(stays "outside holds $R/data/solo/deep/One Game" && echo ok)" "$out"
rm "$A/PPSA00124"; tree > "$T/before"
run --with-nested 1 delete "$R/data/solo"
check "two games inside, the user told of one: 'end nested <the first>', kept" "$(stays "nested $R/data/solo/deep" && echo ok)" "$out"
run --with-nested 2 delete "$R/data/solo"
check "the user told of both, one a manual.lst folder no link leads to: 'end ok'" "$(gone "$R/data/solo" && echo ok)" "$out"
mkdir -p "$R/data/solo/deep/One Game"; tree > "$T/before"
run delete "$R"
check "never deleted: the console's tree itself: 'end outside'" "$(stays outside && echo ok)" "$out"
ARIEL_COPY_CTL=skip-roots run --with-nested 1 delete "$R/mnt/usb0/etaHEN"
seen_not "a root's parent taken" stays "outside holds $R/mnt/usb0/etaHEN/games"
# games inside: refused before anything is touched, unless --with-nested says the user was told of them (each
# control: the same predicate with the option). One a link in /user/app leads to is refused with it too
title "$H/Outer" PPSA00093 1; mkdir -p "$H/Outer/x/Inner"; ln -s "$H/Outer/x/Inner" "$A/PPSA00094"
title "$H/Outer2" PPSA00095 1; title "$H/Outer2/x/Inner" PPSA00096 1
cp -a "$H/Outer2" "$H/Outer3"; echo '{' > "$H/Outer3/sce_sys/param.json"; ln -s "$H/Outer3" "$A/PPSA00095"
mkdir -p "$H"/Pack/{One,Two}/sce_sys; touch "$H/Pack/eboot.bin" "$H/Pack/One/eboot.bin" "$H/Pack/Two/eboot.bin"
for x in "Outer2|a readable titleId" "Outer3|an unreadable titleId, in the library"; do
    p="$H/${x%%|*}"; l=""; [ "${x%%|*}" = Outer3 ] && l="$A/PPSA00095"; tree > "$T/before"
    run delete "$p"
    check "a game inside, ${x#*|}: 'end nested', kept" "$(stays "nested $p/x/Inner" && echo ok)" "$out"
    run nested "$p"
    check "its listing: the game named with its titleId, nothing touched" \
        "$(grep -qx "nested PPSA00096 $p/x/Inner" "$T/out" && [ $rc = 0 ] && [ "$last" = "end ok 1 1" ] && tree | cmp -s - "$T/before" && echo ok)" "$out"
    run --with-nested 1 delete "$p"
    check "the same with --with-nested 1: 'end ok', the game with it" "$(gone "$p" "$l" && echo ok)" "$out"
    seen_not "--with-nested, ${x#*|}" stays "nested $p/x/Inner"
done
tree > "$T/before"
run delete "$H/Pack"
check "a folder of several games with a loose eboot.bin, in /data/homebrew: 'end nested', kept" \
    "$([ $rc = 1 ] && grep -q "^end nested $H/Pack/" <<<"$last" && tree | cmp -s - "$T/before" && echo ok)" "$out"
for op in "nested" "--with-nested 9 delete"; do
    run $op "$H/Outer"
    check "'$op' of a title holding one of the library: 'end outside holds', kept" "$(stays "outside holds $H/Outer/x/Inner" && echo ok)" "$out"
done
# the listing's bound, and a newline in a name; a folder with one mark is no game
nl2="$H/Pack/Three
end ok 9 9"
mkdir -p "$nl2/sce_sys" "$H/Pack/mark/sce_sys"; touch "$nl2/eboot.bin"
listed() { [ $rc = 0 ] && [ "$(grep -c '^nested ' "$T/out")" = "$1" ] && [ "$(grep -c '^end ' "$T/out")" = 1 ] && [ "$last" = "end ok $1 $2" ]; }
run nested "$H/Pack"
check "a listing with a newline in a name: three lines, that one's with '?', the folder with one mark not in it" \
    "$(listed 3 3 && grep -qxF "nested - $H/Pack/Three?end ok 9 9" "$T/out" && ! grep -q mark "$T/out" && echo ok)" "$out"
for i in $(seq 67); do mkdir -p "$H/Pack/g$i/sce_sys"; touch "$H/Pack/g$i/eboot.bin"; done
run nested "$H/Pack"
check "70 games inside: 64 listed, 'end ok 64 70'" "$(listed 64 70 && echo ok)" "$last"
rm -rf "$H/Pack"
# a move deletes its source: the same rule; a copy removes nothing
title "$A/PPSA00130" PPSA00130 0; title "$A/PPSA00130/x/Inner" PPSA00096 0; cp -a "$A/PPSA00130" "$T/keep130"; tree > "$T/before"
run move "$A/PPSA00130" usb0
check "a move with a game inside: 'end nested', nothing written" "$(stays "nested $A/PPSA00130/x/Inner" && echo ok)" "$out"
run --with-nested 1 move "$A/PPSA00130" usb0
check "the same with --with-nested 1: moved with the game" "$([ $rc = 0 ] && [ ! -e "$A/PPSA00130" ] && same "$R/mnt/usb0/PPSA00130" "$T/keep130" && echo ok)" "$out"
rm -rf "$R/mnt/usb0/PPSA00130"
# one mark in a folder inside is no title
for w in eboot.bin sce_sys/param.json; do
    broken "$H/Broken" damaged; mkdir -p "$(dirname "$H/Broken/part/$w")"; touch "$H/Broken/part/$w"; tree > "$T/before"
    run delete "$H/Broken"
    check "a damaged param.json and a folder inside with only $w: 'end ok'" "$(gone "$H/Broken" && echo ok)" "$out"
done
# a link to a file inside is no title
title "$H/Whole" PPSA00125 0; ln -s "$H/Whole/eboot.bin" "$A/PPSA00126"; tree > "$T/before"
run delete "$H/Whole"
check "a link in /user/app to a file inside: 'end ok'" "$([ $rc = 0 ] && [ ! -e "$H/Whole" ] && echo ok)" "$out"
rm "$A/PPSA00126"
tree > "$T/before"
run delete "$H/Outer"
check "a folder holding a registered title: 'end outside holds', kept" "$(stays "outside holds $H/Outer/x/Inner" && echo ok)" "$out"
# the way out: what the link leads to goes, wherever it stands on a storage, then the outer one
ARIEL_COPY_CTL=no-link-place run delete "$A/PPSA00094"
seen_not "a link's folder out of a place refused" gone "$H/Outer/x/Inner" "$A/PPSA00094"
run delete "$A/PPSA00094"
check "the registered folder inside: 'end ok', only it and its link" "$(gone "$H/Outer/x/Inner" "$A/PPSA00094" && echo ok)" "$out"
mkdir "$H/Outer/x/Inner"; ln -s "$H/Outer/x/Inner" "$A/PPSA00094"; tree > "$T/before"
ARIEL_COPY_CTL=skip-links run delete "$H/Outer"
seen_not "a registered title's parent taken" stays "outside holds $H/Outer/x/Inner"
rm "$A/PPSA00094"
printf 'scanpath=/data/mine\n' > "$R/data/shadowmount/config.ini"
for p in "$R/data/dropped/deep/Game" "$R/mnt/usb0/Some/Deep/Linked"; do
    title "$p" PPSA00099 1; rm "$p/eboot.bin"; ln -s "$p" "$A/PPSA00099"; tree > "$T/before"
    run delete "$A/PPSA00099"
    check "delete of ${p#"$R"}, which only its link names: 'end ok'" "$(gone "$p" "$A/PPSA00099" && echo ok)" "$out"
done

# 8e. The evidence: on a drive's top, in a scanpath root, one mark is not enough; a save is no title
mkdir -p "$R/mnt/usb0/Downloads" "$M/Loose" "$H/Save/sce_sys" "$A/Save/sce_sys"
touch "$R/mnt/usb0/Downloads/eboot.bin" "$R/mnt/usb0/Downloads/photo" "$M/Loose/eboot.bin" "$H/Save/sce_sys/param.sfo" "$A/Save/sce_sys/param.sfo"
mkdir -p "$R/mnt/usb0/SaveData/sce_sys"; touch "$R/mnt/usb0/SaveData/sce_sys/param.sfo"
tree > "$T/before"
both="not-a-title no eboot.bin and sce_sys, no link in user/app"
for p in "$R/mnt/usb0/Downloads" "$R/mnt/usb0/SaveData" "$M/Loose"; do
    run delete "$p"
    check "one mark in ${p#"$R"}: 'end $both', kept" "$(stays "$both" && echo ok)" "$out"
done
for p in "$H/Save" "$A/Save"; do
    run delete "$p"
    check "a save's folder, ${p#"$R"}: 'end $nothing', kept" "$(stays "$nothing" && echo ok)" "$out"
done
ARIEL_COPY_CTL=one-mark run delete "$R/mnt/usb0/Downloads"
seen_not "one mark enough on a drive's top" stays "$both"
tree > "$T/before"
ARIEL_COPY_CTL=one-mark run delete "$H/Save"
seen_not "a save's sce_sys enough" stays "$nothing"

# a pipe or a device where a file is read: never waited for (timeout: 137 when it hangs), no param.json
quick() { timeout -s KILL 5 "$bin" --root "$R" --usb-write none "$@" > "$T/out" 2>&1; rc=$?; out="$(cat "$T/out")"; last="$(tail -1 "$T/out")"; }
hung() { [ $rc = 137 ]; }
pipe_title() { title "$1" PPSA00127 0; rm "$1/sce_sys/param.json"; mkfifo "$1/sce_sys/param.json"; }
pipe_title "$H/Pipe"; pipe_title "$A/.copy-PPSA00127"; tree > "$T/before"
for c in "delete $H/Pipe" "sweep"; do
    ARIEL_COPY_CTL=open-any quick $c
    if hung; then pass; else fail "control: a pipe opened as a file did not hang '${c%% *}' (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
done
quick delete "$H/Pipe"
check "a pipe as param.json: the delete does not wait, 'end ok'" "$(gone "$H/Pipe" && echo ok)" "$out"
quick sweep
check "a pipe as an old leftover's param.json: the sweep does not wait and takes it" "$([ $rc = 0 ] && [ ! -e "$A/.copy-PPSA00127" ] && echo ok)" "$out"
pipe_title "$H/Pipe"; rm "$H/Pipe/sce_sys/param.json"; head -c 1048577 /dev/zero > "$H/Pipe/sce_sys/param.json"; tree > "$T/before"
quick copy "$H/Pipe" usb0
check "a param.json over 1 MiB: not read" "$(stays "not-a-title sce_sys/param.json: over 1 MiB, or not readable" && echo ok)" "$out"
quick delete "$H/Pipe"
check "the same title deleted: 'end ok'" "$(gone "$H/Pipe" && echo ok)" "$out"
mv "$R/data/shadowmount" "$T/sm"
for f in config.ini manual.lst; do
    mkdir "$R/data/shadowmount"; mkfifo "$R/data/shadowmount/$f"
    ARIEL_COPY_CTL=open-any quick sweep
    if hung; then pass; else fail "control: a pipe as $f opened did not hang the sweep (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
    quick sweep
    check "a pipe as $f: the sweep does not wait" "$([ $rc = 0 ] && echo ok)" "$out"
    rm -r "$R/data/shadowmount"
done
mv "$T/sm" "$R/data/shadowmount"
# a link in /user/app that cannot be followed (here a name too long for any file system): what it leads to is not
# known, so nothing goes. Control: a link to nowhere, which leads to no folder, stops nothing
title "$H/Plain" PPSA00132 0; ln -s "/$(printf 'n%.0s' $(seq 300))" "$A/PPSA00133"; tree > "$T/before"
run delete "$H/Plain"
unknown="io 36 follow the links in user/app"
check "a link in /user/app that cannot be followed: 'end $unknown', kept" "$(stays "$unknown" && echo ok)" "$out"
ln -sfn /nowhere "$A/PPSA00133"
run delete "$H/Plain"
seen_not "a link that leads nowhere" stays "$unknown"
rm "$A/PPSA00133"

# 8f. The removal by descriptor. The swaps are made while the program is stopped (ctl stop-*) or by the
# fake drive helper, never raced. $T/victim is what must not be touched.
stopped() { for _ in $(seq 200); do [ "$(sed 's/.*) //' "/proc/$1/stat" 2>/dev/null | cut -c1)" = T ] && return 0; sleep 0.05; done; return 1; }
held_run() {    # $1 the controls, $2 the folder; swap: what to do while it is stopped
    ARIEL_COPY_CTL="$1" "$bin" --root "$R" --usb-write "${3:-$T/usb-write}" delete "$2" > "$T/out" 2>&1 & pid=$!
    if stopped $pid; then swap; else echo "never stopped" >> "$T/out"; fi
    kill -CONT $pid; wait $pid; rc=$?; out="$(cat "$T/out")"; last="$(tail -1 "$T/out")"
}
victim() { rm -rf "$T/victim"; mkdir -p "$T/victim/T"; echo keep > "$T/victim/T/eboot.bin"; echo keep > "$T/victim/file"; }
whole() { [ -f "$T/victim/T/eboot.bin" ] && [ -f "$T/victim/file" ]; }
rm -rf "$M"; mkdir -p "$M"
swap() { mv "$M" "$M.was"; ln -s "$T/victim" "$M"; }
back() { rm "$M"; mv "$M.was" "$M"; }
for c in ",follow" ""; do
    victim; title "$M/T" PPSA00100 0
    held_run "stop-aside$c" "$M/T"; back
    if [ "$c" ]; then seen_not "links followed, the parent swapped" whole
    else check "the parent folder swapped for a link after the checks: 'end io', nothing removed on either side" \
        "$([ $rc = 1 ] && grep -q '^end io ' <<<"$last" && whole && [ -f "$M/T/eboot.bin" ] && [ -z "$(ls "$A"/.copy.rec-* 2>/dev/null)" ] && echo ok)" "$out"; fi
done
# the same on a drive, whose top folder opens: the error said is the parent's
title "$R/mnt/usb0/Up/T" PPSA00134 0; victim
swap() { mv "$R/mnt/usb0/Up" "$R/mnt/usb0/Up.was"; ln -s "$T/victim" "$R/mnt/usb0/Up"; }
held_run stop-aside "$R/mnt/usb0/Up/T"
check "the parent swapped on a drive: 'end io 20 open T', the parent's own error" \
    "$([ $rc = 1 ] && [ "$last" = "end io 20 open T" ] && whole && [ -f "$R/mnt/usb0/Up.was/T/eboot.bin" ] && echo ok)" "$out"
rm -rf "$R/mnt/usb0/Up" "$R/mnt/usb0/Up.was"
# another real folder in the title's place, on a drive, by the helper that opens it
cat > "$T/usb-swap" <<EOF
#!/bin/sh
[ "\$2" = begin ] && mv "$R/mnt/usb0/T" "$R/mnt/usb0/T.was" && mv "$T/other" "$R/mnt/usb0/T"
exit 0
EOF
chmod 0755 "$T/usb-swap"
title "$R/mnt/usb0/T" PPSA00101 0; mkdir "$T/other"; echo keep > "$T/other/file"
"$bin" --root "$R" --usb-write "$T/usb-swap" delete "$R/mnt/usb0/T" > "$T/out" 2>&1; rc=$?; last="$(tail -1 "$T/out")"
check "another folder in the title's place once the drive is open: 'end io 116', both kept" \
    "$([ $rc = 1 ] && [ "$last" = "end io 116 T is not the folder that was checked" ] && [ -f "$R/mnt/usb0/T/file" ] && [ -f "$R/mnt/usb0/T.was/eboot.bin" ] && echo ok)" "$(cat "$T/out")"
rm -rf "$R/mnt/usb0/T" "$R/mnt/usb0/T.was"
# a folder inside swapped for a link during the removal
swap() { local d; d="$(find "$M" -name swapme)"; mv "$d" "$T/moved"; ln -s "$T/victim" "$d"; }
for c in ",follow" ""; do
    victim; rm -rf "$T/moved"; title "$M/T" PPSA00102 0; mkdir "$M/T/swapme"
    held_run "stop-in=swapme$c" "$M/T"
    if [ "$c" ]; then seen_not "links followed, a folder inside swapped" whole; rm -rf "$M"/.copy-*; rm -f "$A"/.copy.rec-*
    else check "a folder inside swapped for a link during the removal: the link goes, what it leads to stays, 'end ok'" \
        "$([ $rc = 0 ] && whole && [ -z "$(ls -A "$M")" ] && echo ok)" "$out"; fi
done
# another mount of the same device met during the removal (made up: ctl other-mount)
title "$M/T" PPSA00103 0; mkdir -p "$M/T/disc/in"
ARIEL_COPY_CTL=other-mount=disc run delete "$M/T"
kept_disc() { [ $rc = 1 ] && [ "$last" = "end io 18 remove T" ] && [ -n "$(find "$M" -path '*/disc/in')" ]; }
check "a folder on another mount met during the removal: 'end io 18', not entered" "$(kept_disc && echo ok)" "$out"
run sweep
if [ $rc = 0 ] && ! kept_disc && [ -z "$(ls -A "$M")" ]; then pass
else fail "control: with no other mount the next sweep did not finish the removal (rc $rc, '$last')"; ctl_bad=1; fi
# deep trees under a small limit of open files
deep="$(printf 'd/%.0s' $(seq 300))"
for c in all-open ""; do
    title "$M/T" PPSA00104 0; mkdir -p "$M/T/$deep"
    ( ulimit -n 64; ARIEL_COPY_CTL=$c "$bin" --root "$R" delete "$M/T" > "$T/out" 2>&1 ); rc=$?; last="$(tail -1 "$T/out")"
    all_gone() { [ $rc = 0 ] && [ -z "$(ls -A "$M")" ]; }
    if [ "$c" ]; then seen_not "every level held open" all_gone; rm -rf "$M"/.copy-*; rm -f "$A"/.copy.rec-*
    else check "300 folders deep with 64 open files allowed: 'end ok'" "$(all_gone && echo ok)" "$(tail -3 "$T/out")"; fi
done

# 8g. The links and the name set aside
long="$(printf 'n%.0s' $(seq 250))"; jp="$(printf 'あ%.0s' $(seq 84))"
title "$M/$long" PPSA00105 0; ln -s "$M/$long" "$A/PPSA00105"
in_library() { [ $rc = 1 ] && [ -L "$A/PPSA00105" ] && [ -f "$A/PPSA00105/eboot.bin" ]; }
ARIEL_COPY_CTL=aside-name run delete "$A/PPSA00105"
check "a rename aside that fails: the title still in the library, no record left" "$(in_library && grep -q '^end io 36 ' <<<"$last" && [ -z "$(ls "$A"/.copy.rec-* 2>/dev/null)" ] && echo ok)" "$out"
tree > "$T/before"
seen_not "the title's name in the one set aside" gone "$M/$long" "$A/PPSA00105"
ARIEL_COPY_CTL=aside-name,links-first run delete "$A/PPSA00105"
seen_not "the links dropped before the rename" in_library
ln -sfn "$M/$long" "$A/PPSA00105"
for p in "$M/$long" "$M/$jp"; do
    [ -d "$p" ] || { title "$p" PPSA00105 0; ln -sfn "$p" "$A/PPSA00105"; }
    tree > "$T/before"
    run delete "$A/PPSA00105"
    check "a name of $(printf %s "${p##*/}" | wc -c) bytes: 'end ok'" "$(gone "$p" "$A/PPSA00105" && echo ok)" "$out"
done
# console storage too full for the record: a delete, which frees it, goes on
title "$M/T" PPSA00118 0; tree > "$T/before"
ARIEL_COPY_CTL=full-rec run delete "$M/T"
check "no space for the record: the title deleted, said on stderr" "$(gone "$M/T" && grep -q '^ariel_copy: no record of T: No space left' "$T/out" && echo ok)" "$out"
# a power loss between the rename and the links: the next start's sweep drops them, on a drive in another slot too
for c in no-relink ""; do
    title "$R/mnt/usb0/Far/Deep/T" PPSA00106 0; ln -s "$R/mnt/usb0/Far/Deep/T" "$A/PPSA00106"
    ln -s PPSA00106 "$A/PPSA00107"; ln -s "$H/Still here" "$A/PPSA00108"
    interrupted "$R/mnt/usb0/Far/Deep/T"; cut=$?
    mkdir -p "$R/mnt/usb1"; mv "$R"/mnt/usb0/.copy-*.del "$R/mnt/usb1/"
    ARIEL_COPY_CTL=$c run sweep
    resolved() { [ $cut = 0 ] && [ $rc = 0 ] && [ -z "$(dels)" ] && [ ! -L "$A/PPSA00106" ] && [ ! -L "$A/PPSA00107" ] && [ -L "$A/PPSA00108" ]; }
    if [ "$c" ]; then seen_not "the links not looked at by the sweep" resolved
    else check "power lost between the rename and the links, the drive then in another slot: the sweep removes the folder and its links, no other link" "$(resolved && echo ok)" "$out"; fi
    rm -f "$A/PPSA00106" "$A/PPSA00107" "$A/PPSA00108"
done

# 8h. The sweep takes only what is known to be ours
mine() {    # what a user may have
    mkdir -p "$R/mnt/usb0/.copy-notes" "$R/mnt/usb0/.copy-of my photos" "$H/.copy-holiday.del" "$R/mnt/usb0/.copy-PPSA00110" "$A/.copy-0123456789abcdef.del"
    touch "$R/mnt/usb0/.copy-notes/n" "$R/mnt/usb0/.copy-of my photos/p" "$H/.copy-holiday.del/h" "$R/mnt/usb0/.copy-PPSA00110/p" "$R/mnt/usb0/.copy-file"
    title "$R/mnt/usb0/.copy-PPSA00111" PPSA00112 0
    ln -sfn /nowhere "$A/.copy-mine.link"
}
mine; tree > "$T/before"
untouched() { [ $rc = 0 ] && tree | cmp -s - "$T/before"; }
run sweep
check "a user's .copy- folders, a file and a link: all left alone, each said on stderr" \
    "$(untouched && [ "$(grep -c '^ariel_copy: left alone' "$T/out")" = 8 ] && ! grep -q '^swept' "$T/out" && echo ok)" "$out"
ARIEL_COPY_CTL=loose-sweep run sweep
seen_not "any .copy- name taken" untouched
rm -rf "$R"/mnt/usb0/.copy-* "$H"/.copy-* "$A"/.copy-*
# a copy cut short on a drive that comes back in another slot, with another drive that has a folder of the same name
title "$A/PPSA00113" PPSA00113 12
for c in no-mark ""; do
    ARIEL_COPY_CTL=slow "$bin" --root "$R" --usb-write none copy "$A/PPSA00113" usb0 > "$T/out" 2>&1 & pid=$!
    for _ in $(seq 100); do [ -d "$R/mnt/usb0/.copy-PPSA00113/data" ] && break; sleep 0.05; done
    kill -KILL $pid; wait $pid 2>/dev/null
    mv "$R"/mnt/usb0/.copy-* "$R/mnt/usb1/"
    mkdir "$R/mnt/usb0/.copy-PPSA00113"; echo keep > "$R/mnt/usb0/.copy-PPSA00113/mine"
    run sweep       # the drive with the user's folder alone would be the same: slot 0 is looked at first
    [ "$c" ] && { mkdir -p "$R/mnt/usb0/.copy-PPSA00113"; echo keep > "$R/mnt/usb0/.copy-PPSA00113/mine"; }
    right() { [ $rc = 0 ] && [ -z "$(find "$R/mnt/usb1" -name '.copy-*')" ] && [ -f "$R/mnt/usb0/.copy-PPSA00113/mine" ] && [ -z "$(ls "$A"/.copy.rec-* 2>/dev/null)" ]; }
    if [ -z "$c" ]; then
        check "a copy cut short, its drive back in another slot: its staging folder swept, another drive's folder of that name kept" "$(right && echo ok)" "$out"
    else
        rm -rf "$R"/mnt/usb[01]/.copy-*
        ln -s "stage usb .copy-PPSA00113" "$A/.copy.rec-00000000000000aa"
        mkdir "$R/mnt/usb0/.copy-PPSA00113"; echo keep > "$R/mnt/usb0/.copy-PPSA00113/mine"
        ARIEL_COPY_CTL=no-mark run sweep
        seen_not "the record's name taken without its mark" right
        rm -rf "$A"/.copy.rec-* "$R"/mnt/usb[01]/.copy-*
    fi
done
run copy "$A/PPSA00113" usb0
check "a copy whose staging name a user's folder has: 'end ok', that folder kept, no staging of its own left" \
    "$([ $rc = 0 ] && same "$R/mnt/usb0/PPSA00113" "$A/PPSA00113" && [ "$(ls -A "$R/mnt/usb0" | grep '^[.]copy-')" = .copy-PPSA00113 ] && [ -f "$R/mnt/usb0/.copy-PPSA00113/mine" ] && echo ok)" "$out"
rm -rf "$R/mnt/usb0/PPSA00113" "$R/mnt/usb0/.copy-PPSA00113" "$A/PPSA00113"
# a root out of the configuration since: the record says where the folder is
title "$M/T" PPSA00114 0
interrupted "$M/T"; cut=$?; rm "$R/data/shadowmount/config.ini"
no_left() { [ $cut = 0 ] && [ $rc = 0 ] && [ -z "$(dels)" ]; }
ARIEL_COPY_CTL=top-sweep run sweep
seen_not "the record's place not looked at" no_left
run sweep
check "an interrupted delete in a root dropped from config.ini: swept" "$(no_left && echo ok)" "$out"
# one that cannot be removed does not stop the others
stuck() { mkdir -p "$A/.copy-PPSA00115" "$R/mnt/usb0/.copy-PPSA00116"; }
others() { [ $rc = 1 ] && [ "$last" = "end io 5 sweep $A/.copy-PPSA00115" ] && [ -d "$A/.copy-PPSA00115" ] && [ ! -e "$R/mnt/usb0/.copy-PPSA00116" ]; }
stuck; ARIEL_COPY_CTL=fail-rm=.copy-PPSA00115,stop-on-fail run sweep
seen_not "the sweep ended at the first failure" others
stuck; ARIEL_COPY_CTL=fail-rm=.copy-PPSA00115 run sweep
check "a leftover that cannot be removed: the others swept, the end names it" "$(others && echo ok)" "$out"
rmdir "$A/.copy-PPSA00115"
# the records of drives that are not here: one line a sweep, both kept; none once the folders are found
for k in aa bb; do ln -s "del usb /mnt/usb5/Game $k" "$A/.copy.rec-00000000000000$k"; done
waits() { [ $rc = 0 ] && [ "$(grep -c '^ariel_copy: 2 records kept for a drive that is not here' "$T/out")" = 1 ] && [ "$(ls "$A"/.copy.rec-* 2>/dev/null | wc -l)" = 2 ]; }
run sweep
check "two records of drives not plugged in: one line on stderr, both kept" "$(waits && echo ok)" "$out"
mkdir "$R"/mnt/usb1/.copy-00000000000000{aa,bb}.del
run sweep
seen_not "the drive is back" waits
check "the drive back: both folders swept, the records gone, no such line" "$([ $rc = 0 ] && nostage && ! grep -q 'kept for a drive' "$T/out" && echo ok)" "$out"
# a newline in a name makes no line of the protocol
nl="$H/x
end ok 9 9"
title "$nl" PPSA00117 0
one_end() { [ "$(grep -c '^end ' "$T/out")" = 1 ] && [ "$(wc -l < "$T/out")" = 7 ]; }
ARIEL_COPY_CTL=raw-lines run delete "$nl"
seen_not "a name printed as it is" one_end
title "$nl" PPSA00117 0
run delete "$nl"
check "a newline in the folder's name: one end line, the folder gone" "$([ $rc = 0 ] && one_end && [ ! -e "$nl" ] && echo ok)" "$out"
# a mount point inside, or the folder itself one (a made-up mount table, its spaces as the kernel's \040)
title "$H/A Disc" PPSA00098 1; mkdir "$H/A Disc/in"
tree > "$T/before"
mounted() { printf '%s %s ext4 rw 0 0\n' /dev/x / /dev/y "$(sed 's/ /\\040/g' <<<"$1")" > "$T/mounts"; }
for m in "$H/A Disc/in" "$H/A Disc"; do
    mounted "$m"
    ARIEL_COPY_MOUNTS="$T/mounts" run delete "$H/A Disc"
    check "a mount point at ${m#"$H/"}: 'end unsupported <path>', nothing touched" "$(stays "unsupported $m" && echo ok)" "$out"
done
ARIEL_COPY_MOUNTS="$T/mounts" ARIEL_COPY_CTL=skip-mounts run delete "$H/A Disc"
seen_not "mount points not looked for" stays "unsupported $H/A Disc"
# 8i. A drive that ignores case (casefold.c, LD_PRELOAD, stands for FAT and exFAT: a run here has no right to
# mount one): the same folder by another spelling is the same folder. Control: text-paths, the paths compared
# as text
fold="$T/casefold.so"; U="$R/mnt/usb0"; rm -rf "$U"/* "$R/data/shadowmount/config.ini"
${CC:-cc} -shared -fPIC -o "$fold" "$here/casefold.c" -ldl || fail "the case folding shim did not build"
frun() { CASEFOLD="$U" LD_PRELOAD="$fold" "$bin" --root "$R" --usb-write none "$@" > "$T/out" 2>&1; rc=$?; out="$(cat "$T/out")"; last="$(tail -1 "$T/out")"; }
pack() {
    title "$U/homebrew" PPSA00001 0
    for i in 2 3; do title "$U/homebrew/G$i" PPSA0000$i 0; ln -sfn "$U/homebrew/G$i" "$A/PPSA0000$i"; done
    ln -sfn "$U/homebrew" "$A/PPSA00001"; tree > "$T/before"
}
pack
for p in "$U/Homebrew" "$U/homebrew" "$A/PPSA00001"; do
    frun delete "$p"
    check "delete of ${p#"$R"}, a root with a stray title's files and two titles: refused, nothing touched" \
        "$([ $rc = 1 ] && grep -q "^end outside holds $U/homebrew" <<<"$last" && tree | cmp -s - "$T/before" && echo ok)" "$out"
done
frun move "$U/Homebrew" console
check "a move of it: refused the same" "$([ $rc = 1 ] && grep -q "^end outside holds $U/homebrew" <<<"$last" && tree | cmp -s - "$T/before" && echo ok)" "$out"
ARIEL_COPY_CTL=text-paths frun --with-nested 9 delete "$U/Homebrew"
seen_not "paths compared as text: a root taken by another spelling" [ -e "$U/homebrew/G2" ]
rm -f "$A"/PPSA0000[123]
# no root: only the links say what is inside
title "$U/Mine" PPSA00004 0; title "$U/Mine/in" PPSA00005 0; ln -s "$U/Mine/in" "$A/PPSA00005"; tree > "$T/before"
frun delete "$U/MINE"
check "a title in the library inside, the outer one spelled another way: 'end outside holds'" "$(stays "outside holds $U/Mine/in" && echo ok)" "$out"
ARIEL_COPY_CTL=text-paths frun --with-nested 9 delete "$U/MINE"
seen_not "paths compared as text: a library title's parent taken" [ -e "$U/Mine/in" ]
rm -f "$A/PPSA00005"
# the link of a title given by another spelling goes with it, in the run and in a sweep; a mount inside is seen
cut=137
for c in text-paths "" kill-aside; do
    title "$U/homebrew/G4" PPSA00006 0; ln -sfn "$U/homebrew/G4" "$A/PPSA00006"
    ARIEL_COPY_CTL=$c frun delete "$U/HomeBrew/g4" 2>/dev/null
    [ "$c" = kill-aside ] && { cut=$rc; frun sweep; }
    linkless() { [ $rc = 0 ] && [ ! -e "$U/homebrew/G4" ] && [ ! -L "$A/PPSA00006" ] && [ -z "$(dels)" ]; }
    if [ "$c" = text-paths ]; then seen_not "paths compared as text: the link left" linkless
    else check "a title by another spelling${c:+, its delete killed, then a sweep}: it and its link gone" "$(linkless && [ $cut = 137 ] && echo ok)" "$out"; fi
done
title "$U/homebrew/G5" PPSA00007 0; mkdir "$U/homebrew/G5/disc"; mounted "$U/homebrew/G5/disc"; tree > "$T/before"
ARIEL_COPY_MOUNTS="$T/mounts" frun delete "$U/HOMEBREW/G5"
check "a mount point inside, spelled another way: 'end unsupported'" "$(stays "unsupported $U/homebrew/G5/disc" && echo ok)" "$out"
ARIEL_COPY_MOUNTS="$T/mounts" ARIEL_COPY_CTL=text-paths frun delete "$U/HOMEBREW/G5"
seen_not "paths compared as text: the mount point missed" stays "unsupported $U/homebrew/G5/disc"
rm -rf "$U"/*
# 8j. A game unzipped straight into a scan root, in the library: all the folder holds would go, so only with
# --with-nested (the control of its refusal), and never with another title of the library or another root in it
root_title() { title "$1" PPSA00131 0; echo x > "$1/photo"; ln -sfn "$1" "$A/PPSA00131"; tree > "$T/before"; }
B="$U/homebrew"; root_title "$B"
for op in "delete" "move"; do
    run $op "$A/PPSA00131" $([ $op = move ] && echo console)
    check "$op of a scan root that is a title: 'end scan-root', kept" "$(stays "scan-root $B" && echo ok)" "$out"
done
run nested "$A/PPSA00131"
check "its listing: 'root <path>', no game inside, nothing touched" \
    "$(grep -qx "root $B" "$T/out" && [ $rc = 0 ] && [ "$last" = "end ok 0 0" ] && tree | cmp -s - "$T/before" && echo ok)" "$out"
run --with-nested 0 delete "$A/PPSA00131"
check "the same delete with --with-nested 0: 'end ok', the folder and its link gone" "$(gone "$B" "$A/PPSA00131" && echo ok)" "$out"
seen_not "--with-nested on a scan root" stays "scan-root $B"
root_title "$B"; cp -a "$B" "$T/keep131"
run --with-nested 0 move "$A/PPSA00131" console
check "the same move with --with-nested 0: on console storage, the root gone" "$([ $rc = 0 ] && [ ! -L "$A/PPSA00131" ] && same "$A/PPSA00131" "$T/keep131" && [ ! -e "$B" ] && echo ok)" "$out"
rm -rf "$A/PPSA00131"
title "$B/B" PPSA00135 0; root_title "$B"
run --with-nested 0 delete "$A/PPSA00131"
check "a game in it the user was not told of: 'end nested', kept" "$(stays "nested $B/B" && echo ok)" "$out"
ln -s "$B/B" "$A/PPSA00135"; tree > "$T/before"
run --with-nested 9 delete "$A/PPSA00131"
check "a title of the library in it: 'end outside holds' with the option too" "$(stays "outside holds $B/B" && echo ok)" "$out"
rm -rf "$A/PPSA00135" "$B/B"; mkdir "$B/sub"
printf 'scanpath=/mnt/usb0/homebrew\nscanpath=/mnt/usb0/homebrew/sub\n' > "$R/data/shadowmount/config.ini"; tree > "$T/before"
run --with-nested 9 delete "$A/PPSA00131"
check "another root in it: 'end outside holds' with the option too" "$(stays "outside holds $B/sub" && echo ok)" "$out"
rm "$R/data/shadowmount/config.ini"; rm -rf "$B"
mkdir -p "$R/data/etaHEN/games" "$R/mnt/ext1"
for p in "$A" "$U" "$R/mnt/ext1" "$R/data" "$R/data/homebrew" "$R/data/etaHEN/games"; do
    ln -sfn "$p" "$A/PPSA00131"; tree > "$T/before"
    run --with-nested 9 delete "$A/PPSA00131"
    check "a link to ${p#"$R"}: 'end outside system' with the option too" "$(stays "outside system $p" && echo ok)" "$out"
done
ARIEL_COPY_CTL=skip-roots run --with-nested 9 delete "$A/PPSA00131"
seen_not "a folder the console keeps taken" stays "outside system $R/data/etaHEN/games"
rm -f "$A/PPSA00131"; rmdir "$R/mnt/ext1"
# console storage too full for a record: the copy names it, not the drive
title "$A/PPSA00008" PPSA00008 0; tree > "$T/before"
ARIEL_COPY_CTL=full-rec run copy "$A/PPSA00008" usb0
check "a copy with console storage too full for its record: 'end no-space <block> 0 console'" \
    "$([ $rc = 1 ] && grep -qxE 'end no-space [0-9]+ 0 console' <<<"$last" && tree | cmp -s - "$T/before" && echo ok)" "$out"
rm -rf "$A/PPSA00008"
R="$R1"; A="$A1"; H="$R/data/homebrew"

# 9. ext1, the board's SSD (sdk/PROPOSAL-nvme-games.md step 3b). Its read-only view R/mnt/ext1 is
# a link to the folder the fake helper keeps aside ($T/ext1-store); "begin" moves that folder to
# R/run/ariel/ext1-rw (the only place ariel_copy writes ext1) and "end" moves it back, so a write
# outside the window has nowhere to go. A flag file makes begin refuse, as the image's helper
# does for a volume with a log to replay.
mkdir -p "$T/ext1-store" "$R/run/ariel"
ln -s "$T/ext1-store" "$R/mnt/ext1"
elog="$T/ext1-write.log"
cat > "$T/ext1-write" <<EOF
#!/bin/sh
[ "\$1" = begin ] && [ -e "$T/ext1-refuse" ] && { echo "begin refused" >> "$elog"; echo "ext1-write: a log to replay" >&2; exit 1; }
# a descriptor of ariel_copy's under a staging folder keeps the real helper's umount busy
[ "\$1" = end ] && for f in /proc/\$PPID/fd/*; do case "\$(readlink "\$f")" in */.copy-*) echo "end held" >> "$elog"; exit 1;; esac; done
echo "\$1 \$(ls -A "$T/ext1-store" "$R/run/ariel/ext1-rw" 2>/dev/null | grep -v : | grep . | tr '\n' ' ')" >> "$elog"
[ "\$1" = begin ] && mv "$T/ext1-store" "$R/run/ariel/ext1-rw"
[ "\$1" = end ] && mv "$R/run/ariel/ext1-rw" "$T/ext1-store"
exit 0
EOF
chmod 0755 "$T/ext1-write"
export ARIEL_COPY_FS="$ARIEL_COPY_FS,ext1=btrfs"
erun() { "$bin" --root "$R" --usb-write "$T/usb-write" --ext1-write "$T/ext1-write" "$@" > "$T/out" 2>&1; rc=$?; out="$(cat "$T/out")"; last="$(tail -1 "$T/out")"; }
title "$R/mnt/usb0/homebrew/SSD Game" PPSA00020 3
: > "$elog"; : > "$log"
erun copy "$R/mnt/usb0/homebrew/SSD Game" ext1
check "ext1 copy: exit 0, 'end ok', the title in the SSD's folder equal to the source" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && same "$T/ext1-store/PPSA00020" "$R/mnt/usb0/homebrew/SSD Game" && echo ok)" "$out"
check "ext1 copy: the helper opened once and closed once, the title written inside that window, the drive never opened" \
    "$([ "$(tr '\n' ';' < "$elog")" = "begin ;end PPSA00020 ;" ] && [ ! -s "$log" ] && [ ! -e "$R/run/ariel/ext1-rw" ] && nostage && echo ok)" "$(cat "$elog")"
# step 2b (Amendment 2): /user/app/<id> absent before, a link to the SSD's read-only view after
points_ext1() { [ -L "$A/$1" ] && [ "$(readlink "$A/$1")" = "$R/mnt/ext1/$1" ] && [ ! -e "$A/.copy-$1.link" ]; }
check "ext1 copy, step 2b: /user/app/PPSA00020 was absent, now a link to R/mnt/ext1/PPSA00020, no stderr" \
    "$(points_ext1 PPSA00020 && ! grep -q '^ariel_copy:' "$T/out" && echo ok)" "$out"
erun copy "$R/mnt/usb0/homebrew/SSD Game" ext1
check "ext1 clash: 'end exists' with the writable path, the helper closed again" \
    "$([ $rc = 1 ] && [ "$last" = "end exists $R/run/ariel/ext1-rw/PPSA00020" ] && [ -d "$T/ext1-store/PPSA00020" ] && [ ! -e "$R/run/ariel/ext1-rw" ] && echo ok)" "$out"
title "$R/mnt/usb1/PPSA00021" PPSA00021 1
: > "$elog"; touch "$T/ext1-refuse"
erun copy "$R/mnt/usb1/PPSA00021" ext1
check "ext1 refused by its helper: 'end io 0 ext1-write begin: exit 1', its reason on stderr, nothing written" \
    "$([ $rc = 1 ] && [ "$last" = "end io 0 ext1-write begin: exit 1" ] && grep -q '^ext1-write: a log to replay' <<<"$out" && [ ! -e "$T/ext1-store/PPSA00021" ] && [ "$(cat "$elog")" = "begin refused" ] && echo ok)" "$out"
rm -f "$T/ext1-refuse"
mkdir -p "$T/ext1-store/.copy-PPSA00022/sce_sys"
: > "$elog"
erun sweep
check "ext1 sweep: the leftover seen on the view, removed through the helper's path, named" \
    "$([ $rc = 0 ] && [ ! -e "$T/ext1-store/.copy-PPSA00022" ] && grep -qx "swept $R/run/ariel/ext1-rw/.copy-PPSA00022" "$T/out" && [ "$(wc -l < "$elog")" = 2 ] && echo ok)" "$out"
: > "$elog"
erun sweep
check "ext1 sweep with nothing left: the helper never called" "$([ $rc = 0 ] && [ ! -s "$elog" ] && echo ok)" "$(cat "$elog")"
mkdir -p "$T/ext1-store/homebrew/.copy-PPSA00023.del/sce_sys"
: > "$elog"
erun sweep
check "ext1 sweep: a delete's leftover in its homebrew folder removed through the helper's path" \
    "$([ $rc = 0 ] && [ ! -e "$T/ext1-store/homebrew/.copy-PPSA00023.del" ] && grep -qx "swept $R/run/ariel/ext1-rw/homebrew/.copy-PPSA00023.del" "$T/out" && [ "$(wc -l < "$elog")" = 2 ] && echo ok)" "$out"
rmdir "$T/ext1-store/homebrew"
ln -sfn "$R/mnt/ext1/PPSA00020" "$A/PPSA00020"     # step 2b made it already; made again by hand
: > "$elog"
erun move "$R/mnt/ext1/PPSA00020" console
check "ext1 move to console: the title on console storage, gone from the SSD (through the helper), its link replaced" \
    "$([ $rc = 0 ] && [ -d "$A/PPSA00020" ] && [ ! -L "$A/PPSA00020" ] && [ ! -e "$T/ext1-store/PPSA00020" ] && same "$A/PPSA00020" "$R/mnt/usb0/homebrew/SSD Game" && [ "$(cut -d' ' -f1 "$elog" | tr '\n' ' ')" = "begin end " ] && nostage && echo ok)" "$out"
echo "console copy" > "$A/PPSA00020/marker"
erun copy "$A/PPSA00020" ext1
real_kept() { [ -d "$A/$1" ] && [ ! -L "$A/$1" ] && [ -f "$A/$1/marker" ] && [ ! -e "$A/.copy-$1.link" ]; }
check "ext1 copy, step 2b: a real folder /user/app/PPSA00020 (a console copy) left alone, no stderr" \
    "$([ $rc = 0 ] && real_kept PPSA00020 && ! grep -q '^ariel_copy:' "$T/out" && echo ok)" "$out"
erun delete "$R/mnt/ext1/PPSA00020"
check "ext1 delete: gone through the helper's path, no staging" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ ! -e "$T/ext1-store/PPSA00020" ] && [ ! -e "$R/run/ariel/ext1-rw" ] && nostage && echo ok)" "$out"
title "$T/ext1-store/homebrew/Broken" PPSA00024 1; echo '{' > "$T/ext1-store/homebrew/Broken/sce_sys/param.json"
erun delete "$R/mnt/ext1/homebrew/Broken"
check "ext1 delete in its homebrew folder with a damaged param.json: gone through the helper's path, no staging" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ ! -e "$T/ext1-store/homebrew/Broken" ] && [ ! -e "$R/run/ariel/ext1-rw" ] && nostage && echo ok)" "$out"
rmdir "$T/ext1-store/homebrew"
# step 2b over a link to a drive's folder (the title registered from usb0): replaced in place
title "$R/mnt/usb0/PPSA00040" PPSA00040 1
ln -s "$R/mnt/usb0/PPSA00040" "$A/PPSA00040"
ARIEL_COPY_CTL=count-sync erun copy "$R/mnt/usb0/PPSA00040" ext1
check "ext1 copy, step 2b: the link /user/app/PPSA00040 to the drive now points at R/mnt/ext1/PPSA00040" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && points_ext1 PPSA00040 && same "$A/PPSA00040" "$R/mnt/usb0/PPSA00040" && nostage && echo ok)" "$out"
check "ext1 copy: one syncfs (the final), no drive fsync (btrfs's syncfs commits and flushes itself)" \
    "$(grep -qx 'ariel_copy: syncfs calls 1 fsync calls 0' "$T/out" && echo ok)" "$out"
# a move from console storage: the folder deleted first, then the name pointed at the SSD's copy
title "$A/PPSA00044" PPSA00044 1
cp -a "$A/PPSA00044" "$T/keep44"
erun move "$A/PPSA00044" ext1
check "ext1 move from console, step 2b: the console's folder gone, /user/app/PPSA00044 a link to R/mnt/ext1/PPSA00044, equal to the original" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && points_ext1 PPSA00044 && same "$A/PPSA00044" "$T/keep44" && nostage && echo ok)" "$out"
# the link cannot be made (its dot name taken by a folder): the copy still stands, said on stderr
title "$R/mnt/usb0/PPSA00045" PPSA00045 1
ln -s "$R/mnt/usb0/PPSA00045" "$A/PPSA00045"
mkdir -p "$A/.copy-PPSA00045.link/x"
erun copy "$R/mnt/usb0/PPSA00045" ext1
check "ext1 copy, step 2b failing: exit 0 'end ok', a stderr line, the old link kept, the copy on the SSD" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && grep -q '^ariel_copy: the link user/app/PPSA00045 not pointed at ext1: unlink .*: Is a directory$' "$T/out" && [ "$(readlink "$A/PPSA00045")" = "$R/mnt/usb0/PPSA00045" ] && same "$T/ext1-store/PPSA00045" "$R/mnt/usb0/PPSA00045" && echo ok)" "$out"
rm -rf "$A/.copy-PPSA00045.link"
# step 2b's rename failing (ctl fail-link): the dot-named link it made is removed again
title "$R/mnt/usb0/PPSA00046" PPSA00046 1
ln -s "$R/mnt/usb0/PPSA00046" "$A/PPSA00046"
ARIEL_COPY_CTL=fail-link erun copy "$R/mnt/usb0/PPSA00046" ext1
check "ext1 copy, step 2b's rename failing: 'end ok', the stderr line, the old link kept, no .copy-PPSA00046.link left" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && grep -q '^ariel_copy: the link user/app/PPSA00046 not pointed at ext1: rename .*: Input/output error$' "$T/out" && [ "$(readlink "$A/PPSA00046")" = "$R/mnt/usb0/PPSA00046" ] && [ ! -e "$A/.copy-PPSA00046.link" ] && [ ! -L "$A/.copy-PPSA00046.link" ] && echo ok)" "$out"
# a move onto ext1 whose end is not ok after the copy stood (the source on NTFS, never deleted):
# step 2b is for an ok end only, so the link to the drive stays
title "$R/mnt/usb2/PPSA00048" PPSA00048 1
ln -s "$R/mnt/usb2/PPSA00048" "$A/PPSA00048"
erun move "$R/mnt/usb2/PPSA00048" ext1
check "ext1 move ending 'read-only ntfs3' after the copy: the link to the drive kept (no step 2b on a failed end)" \
    "$([ $rc = 1 ] && [ "$last" = "end read-only ntfs3" ] && [ "$(readlink "$A/PPSA00048")" = "$R/mnt/usb2/PPSA00048" ] && echo ok)" "$out"
rm -rf "$R/mnt/usb2/PPSA00048" "$A/PPSA00048"
# a failed copy onto ext1 (a syncfs error): no link change, and the helper's end finds no
# descriptor held under the staging folder (the fake's "end held")
title "$R/mnt/usb0/PPSA00047" PPSA00047 1
ln -s "$R/mnt/usb0/PPSA00047" "$A/PPSA00047"
: > "$elog"
ARIEL_COPY_CTL=fail-sync erun copy "$R/mnt/usb0/PPSA00047" ext1
check "ext1 copy failing: 'end io 5 sync', the helper's end not held, the link to the drive kept, nothing on the SSD" \
    "$([ $rc = 1 ] && [ "$last" = "end io 5 sync" ] && [ "$(cut -d' ' -f1 "$elog" | tr '\n' ';')" = "begin;end;" ] && ! grep -q '^end held' "$elog" && [ "$(readlink "$A/PPSA00047")" = "$R/mnt/usb0/PPSA00047" ] && [ ! -e "$T/ext1-store/PPSA00047" ] && [ ! -e "$R/run/ariel/ext1-rw" ] && nostage && echo ok)" "$out; $(cat "$elog")"
# A move onto ext1 points /user/app/<id> at the SSD's copy BEFORE its source goes (step 2b,
# Amendment 2): a link that cannot be made stops the move with the source kept, so the title never
# leaves /user/app. $1 id, $2 the source folder, $3 its saved copy.
link_failed_drive() { [ $rc = 1 ] && [ "$last" = "end io 5 link user/app/$1 (the source kept)" ] && same "$2" "$3" &&
    [ -L "$A/$1" ] && [ "$(readlink "$A/$1")" = "$2" ] && [ "$(cd "$A/$1" && pwd -P)" = "$(cd "$2" && pwd -P)" ] &&
    same "$T/ext1-store/$1" "$3" && [ ! -e "$A/.copy-$1.link" ] && [ ! -L "$A/.copy-$1.link" ] && nostage; }
title "$R/mnt/usb0/PPSA00050" PPSA00050 1
ln -s "$R/mnt/usb0/PPSA00050" "$A/PPSA00050"
cp -a "$R/mnt/usb0/PPSA00050" "$T/keep50"
ARIEL_COPY_CTL=fail-link erun move "$R/mnt/usb0/PPSA00050" ext1
check "ext1 move from a drive, step 2b's link failing: 'end io 5 link user/app/PPSA00050 (the source kept)', the source intact, /user/app/PPSA00050 still resolving to it, the copy on the SSD" \
    "$(link_failed_drive PPSA00050 "$R/mnt/usb0/PPSA00050" "$T/keep50" && echo ok)" "$out"
rm -rf "$T/ext1-store/PPSA00050"
erun move "$R/mnt/usb0/PPSA00050" ext1
check "ext1 move from a drive: 'end ok', /user/app/PPSA00050 a link to R/mnt/ext1/PPSA00050, equal to the original, the source gone" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && points_ext1 PPSA00050 && same "$A/PPSA00050" "$T/keep50" && [ ! -e "$R/mnt/usb0/PPSA00050" ] && nostage && echo ok)" "$out"
# from console storage: the source is /user/app/<id> itself, renamed aside and back
title "$A/PPSA00051" PPSA00051 1
cp -a "$A/PPSA00051" "$T/keep51"
ARIEL_COPY_CTL=fail-link erun move "$A/PPSA00051" ext1
check "ext1 move from console, step 2b's link failing: 'end io 5 link user/app/PPSA00051 (the source kept)', the console's folder back as a real folder, the copy on the SSD" \
    "$([ $rc = 1 ] && [ "$last" = "end io 5 link user/app/PPSA00051 (the source kept)" ] && [ -d "$A/PPSA00051" ] && [ ! -L "$A/PPSA00051" ] && same "$A/PPSA00051" "$T/keep51" && same "$T/ext1-store/PPSA00051" "$T/keep51" && [ ! -e "$A/.copy-PPSA00051.del" ] && [ ! -L "$A/.copy-PPSA00051.link" ] && nostage && echo ok)" "$out"
rm -rf "$T/ext1-store/PPSA00051"
erun move "$A/PPSA00051" ext1
check "ext1 move from console: 'end ok', /user/app/PPSA00051 a link to R/mnt/ext1/PPSA00051, equal to the original, the folder gone" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && points_ext1 PPSA00051 && same "$A/PPSA00051" "$T/keep51" && [ ! -e "$A/.copy-PPSA00051.del" ] && nostage && echo ok)" "$out"

# 9b. A move killed right after its source's rename, then the next sweep: the source goes only with its copy
# found whole and, onto ext1, the library's link made; else it is back under its name. $1 the source, $2 the
# target, $3 the copy's folder. Control: trust-copy (the source taken with no look at the copy, no link)
S9="$T/ext1-store"
cut_move() {
    rm -rf "$T/keep9" "$S9/PPSA00055" "$R/mnt/usb1/PPSA00055" "$A/PPSA00055"; title "$1" PPSA00055 1; cp -a "$1" "$T/keep9"
    [ "$1" = "$A/PPSA00055" ] || ln -s "$1" "$A/PPSA00055"
    ARIEL_COPY_CTL=kill-aside erun move "$1" "$2" 2>/dev/null
    [ $rc = 137 ] && [ ! -e "$1" ] && same "$3" "$T/keep9" || fail "the interrupted move of $1 is not as meant (rc $rc)"
    [ -d "$R/run/ariel/ext1-rw" ] && mv "$R/run/ariel/ext1-rw" "$S9"       # a restart unmounts it
}
norec() { nostage && [ -z "$(ls "$A"/.copy.rec-* 2>/dev/null)" ]; }
finished() { [ $rc = 0 ] && [ ! -e "$1" ] && same "$2" "$T/keep9" && norec; }
back9() { [ $rc = 0 ] && [ ! -L "$1" ] && same "$1" "$T/keep9" && same "$A/PPSA00055" "$T/keep9" && norec; }
mkdir -p "$R/data/shadowmount"; echo 'scanpath=/data/homebrew' > "$R/data/shadowmount/config.ini"      # no ext1
in_lib() { [ $rc = 0 ] && points_ext1 PPSA00055 && same "$A/PPSA00055" "$T/keep9" && norec; }
for c in trust-copy ""; do
    cut_move "$A/PPSA00055" ext1 "$S9/PPSA00055"
    ARIEL_COPY_CTL=$c erun sweep
    if [ "$c" ]; then seen_not "a cut move onto ext1 swept with no link" in_lib
    else check "a cut move console to ext1, no scanpath to ext1: the sweep makes the link, then removes the source" "$(in_lib && echo ok)" "$out"; fi
done
srcs=("$A/PPSA00055|ext1|$S9/PPSA00055" "$A/PPSA00055|usb1|$R/mnt/usb1/PPSA00055" "$R/mnt/usb0/homebrew/Mv|ext1|$S9/PPSA00055"
      "$R/mnt/usb0/homebrew/Mv|console|$A/PPSA00055" "$R/mnt/usb0/homebrew/Mv|usb1|$R/mnt/usb1/PPSA00055"
      "$R/mnt/ext1/Mv|console|$A/PPSA00055" "$R/mnt/ext1/Mv|usb1|$R/mnt/usb1/PPSA00055")
for x in "${srcs[@]}"; do
    IFS='|' read -r src dst cp <<<"$x"; what="${src#"$R"} to $dst"
    cut_move "$src" "$dst" "$cp"; erun sweep
    check "a cut move of $what, the copy whole: the source removed" "$(finished "$( [ "$src" = "$A/PPSA00055" ] && [ $dst = ext1 ] && echo /none || echo "$src")" "$cp" && echo ok)" "$out"
    for how in gone short; do
        cut_move "$src" "$dst" "$cp"
        if [ $how = gone ]; then rm -rf "$cp"; else truncate -s 1000 "$cp/data/blob1.bin"; fi
        # a copy on console storage is a real folder there, which keeps its name
        erun sweep
        if [ $how = short ] && [ $dst = console ]; then
            check "a cut move of $what, the copy short: the source back" "$([ $rc = 0 ] && same "$src" "$T/keep9" && norec && echo ok)" "$out"
        else
            check "a cut move of $what, the copy $how: the source back and in the library" "$(back9 "$src" && echo ok)" "$out"
        fi
    done
    cut_move "$src" "$dst" "$cp"; rm -rf "$cp"
    ARIEL_COPY_CTL=trust-copy erun sweep
    seen_not "the source of $what taken with no copy" back9 "$src"
    rm -rf "$src" "$cp"; rm -f "$A/PPSA00055"
done
# part of the source removed already: never put back as a title; it waits for its copy
cut_move "$A/PPSA00055" ext1 "$S9/PPSA00055"; mv "$S9/PPSA00055" "$T/hidden9"; rm "$A"/.copy-*.del/eboot.bin
erun sweep
check "a cut move with part of the source gone and no copy seen: left aside with its record, not under its name" \
    "$([ $rc = 0 ] && [ ! -d "$A/PPSA00055" ] && [ -f "$(ls -d "$A"/.copy-*.del)/data/blob1.bin" ] && ls "$A"/.copy.rec-* > /dev/null 2>&1 && grep -q '^ariel_copy: left alone, the rest of a moved title' "$T/out" && echo ok)" "$out"
mv "$T/hidden9" "$S9/PPSA00055"; erun sweep
check "the copy seen again: the rest removed, the link made" "$(in_lib && echo ok)" "$out"
rm -rf "$S9/PPSA00055" "$A/PPSA00055" "$R/data/shadowmount" "$R/mnt/usb0/homebrew/Mv"

# 10. The flush (Amendment 1, C1A): no fsync per file, a syncfs each 64 MiB written, counted after
# every 1 MiB chunk, and the final one. The tree: 261 MiB in whole MiB (one 200 MiB file, three of
# 20 MiB, blob1 of 1 MiB) and three files of a few bytes, so the count does not hang on the order.
B=$((64 * 1048576))
title "$R/mnt/usb0/PPSA00030" PPSA00030 1
truncate -s 200M "$R/mnt/usb0/PPSA00030/data/huge.bin"
for i in 1 2 3; do truncate -s 20M "$R/mnt/usb0/PPSA00030/data/mid$i.bin"; done
sizes="$(find "$R/mnt/usb0/PPSA00030" -type f -printf '%s\n')"
# the expected count under three policies, from the same sizes in the walk's order (find's)
per_chunk=$(awk -v B=$B -v C=1048576 '{ s = $1; while (s > 0) { c = s < C ? s : C; p += c; s -= c; if (p >= B) { n++; p = 0 } } } END { print n + 1 }' <<<"$sizes")
per_file=$(awk -v B=$B '{ p += $1; if (p >= B) { n++; p = 0 } } END { print n + 1 }' <<<"$sizes")
end_only=1
ARIEL_COPY_CTL=count-sync run copy "$R/mnt/usb0/PPSA00030" console
seen="$(sed -n 's/^ariel_copy: syncfs calls \([0-9]*\) fsync calls 0$/\1/p' "$T/out")"
check "flush: 'end ok', the copy equal, syncfs called $per_chunk times (4 each 64 MiB + the final), no fsync (console storage), said before the end line" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ "$seen" = "$per_chunk" ] && [ "$per_chunk" = 5 ] && [ "$(tail -2 "$T/out" | head -1)" = "ariel_copy: syncfs calls $per_chunk fsync calls 0" ] && same "$A/PPSA00030" "$R/mnt/usb0/PPSA00030" && echo ok)" "seen '$seen', per chunk $per_chunk; $out"
# the image test's key (os/image/qemu-test.sh, judgement 17's kill mid-copy): "sync-every=<KiB>"
# stands for the 64 MiB, the same walk counted with 32 MiB
per_32=$(awk -v B=$((32 * 1048576)) -v C=1048576 '{ s = $1; while (s > 0) { c = s < C ? s : C; p += c; s -= c; if (p >= B) { n++; p = 0 } } } END { print n + 1 }' <<<"$sizes")
rm -rf "$A/PPSA00030"
ARIEL_COPY_CTL=count-sync,sync-every=32768 run copy "$R/mnt/usb0/PPSA00030" console
check "flush: ctl sync-every=32768 (KiB) syncs $per_32 times (8 each 32 MiB + the final; 64 MiB gave $per_chunk), the copy equal" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ "$per_32" = 9 ] && grep -qx "ariel_copy: syncfs calls $per_32 fsync calls 0" "$T/out" && same "$A/PPSA00030" "$R/mnt/usb0/PPSA00030" && echo ok)" "per 32 MiB $per_32; $out"
check "flush: a file written one byte short still caught with no fsync per file (the length from the inode)" \
    "$(ARIEL_COPY_CTL="short=data/huge.bin" run copy "$R/mnt/usb0/PPSA00030" usb1; [ $rc = 1 ] && grep -q '^end io 5 data/huge.bin is 209715199 bytes, the source 209715200$' <<<"$last" && nostage && echo ok)"
# a syncfs error ends "io 5 sync" through the write errors' path: the move out of the 261 MiB copy
# fails at the first 64 MiB, the staging removed, the drive closed, the source kept
: > "$log"
ARIEL_COPY_CTL=fail-sync,count-sync run move "$A/PPSA00030" usb1
sync_failed() { [ $rc = 1 ] && [ "$last" = "end io 5 sync" ] && nostage && [ ! -e "$R/mnt/usb1/PPSA00030" ] && same "$A/PPSA00030" "$R/mnt/usb0/PPSA00030" && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ]; }
check "flush: a syncfs error inside the copy: 'end io 5 sync' before the copy's end (no 'state syncing'), no staging, no target, the source kept, the drive closed" \
    "$(sync_failed && grep -qx 'ariel_copy: syncfs calls 0 fsync calls 0' "$T/out" && ! grep -qx 'state syncing' "$T/out" && echo ok)" "$out"
title "$R/mnt/usb0/PPSA00031" PPSA00031 1
ARIEL_COPY_CTL=fail-sync run copy "$R/mnt/usb0/PPSA00031" console
check "flush: a syncfs error at the final one (a title under 64 MiB): 'end io 5 sync', no staging, no target" \
    "$([ $rc = 1 ] && [ "$last" = "end io 5 sync" ] && grep -qx 'state syncing' "$T/out" && nostage && [ ! -e "$A/PPSA00031" ] && echo ok)" "$out"
# the drive's fsync of the staging folder failing (ctl fail-fsync): the move ends before the swap
title "$A/PPSA00032" PPSA00032 1
cp -a "$A/PPSA00032" "$T/keep32"
: > "$log"
ARIEL_COPY_CTL=fail-fsync run move "$A/PPSA00032" usb1
fsync_failed() { [ $rc = 1 ] && [ "$last" = "end io 5 fsync" ] && nostage && [ ! -e "$R/mnt/usb1/PPSA00032" ] && same "$A/PPSA00032" "$T/keep32" && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ]; }
check "flush: a drive's fsync failing: 'end io 5 fsync', no staging, no target, the source kept, the drive closed" \
    "$(fsync_failed && echo ok)" "$out"
# the target folder's fsync after the swap failing (ctl fail-dirsync): a move stops with the copy
# under its final name and the source not deleted; a plain copy ends ok (its source is never at risk)
: > "$log"
ARIEL_COPY_CTL=fail-dirsync run move "$A/PPSA00032" usb1
dirsync_failed() { [ $rc = 1 ] && [ "$last" = "end io 5 fsync $R/mnt/usb1 (the source kept)" ] && same "$R/mnt/usb1/PPSA00032" "$T/keep32" && same "$A/PPSA00032" "$T/keep32" && nostage && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ]; }
check "flush: the target folder's fsync failing after the swap: 'end io 5 fsync R/mnt/usb1 (the source kept)', the copy in place, the source kept, the drive closed" \
    "$(dirsync_failed && echo ok)" "$out"
rm -rf "$R/mnt/usb1/PPSA00032"
ARIEL_COPY_CTL=fail-dirsync run copy "$A/PPSA00032" usb1
check "flush: the same failure on a plain copy: 'end ok' (the source kept by a copy anyway)" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && same "$R/mnt/usb1/PPSA00032" "$T/keep32" && echo ok)" "$out"
rm -rf "$R/mnt/usb1/PPSA00032"
# C1A, no fsync per file: every fsync and fdatasync counted by an LD_PRELOAD shim (fsync_count.c);
# a copy of 4 files to a drive fsyncs folders only (the staging folder, the target's folder)
shim="$T/fsync_count.so"
${CC:-cc} -shared -fPIC -o "$shim" "$here/fsync_count.c" -ldl || fail "the fsync counter did not build"
: > "$T/fsyncs"
LD_PRELOAD="$shim" FSYNC_COUNT_LOG="$T/fsyncs" run copy "$A/PPSA00032" usb1
check "flush: no file fsync'ed (an LD_PRELOAD count: $(grep -c '^file$' "$T/fsyncs") files, $(grep -c '^dir$' "$T/fsyncs") folders), 'end ok'" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ "$(grep -c '^file$' "$T/fsyncs")" = 0 ] && [ "$(grep -c '^dir$' "$T/fsyncs")" -ge 1 ] && echo ok)" "$out; $(sort "$T/fsyncs" | uniq -c | tr '\n' ' ')"
rm -rf "$R/mnt/usb1/PPSA00032" "$A/PPSA00032"

# 11. What a delete says while it goes: "removed <gone> <files>" from 0 to the total, never back, at most one each
# 100 ms, then "state closing", said before the drive's window closes, then the end. $1 the least lines, $2 the most.
cat > "$T/usb-tell" <<EOF
#!/bin/sh
[ "\$2" = end ] && tail -1 "$T/out" > "$T/at-end"
exit 0
EOF
chmod 0755 "$T/usb-tell"
tell() { rm -f "$T/at-end"; "$bin" --root "$R" --usb-write "$T/usb-tell" "$@" > "$T/out" 2>&1; rc=$?; out="$(cat "$T/out")"; last="$(tail -1 "$T/out")"; }
told() {
    awk -v lo="$1" -v hi="$2" '
        /^total /{files=$3} /^state deleting$/{on=1; next} !on{next}
        /^removed /{ if (closing || NF!=3 || $3!=files || $2+0<was+0 || (!k && $2!=0) || (k && $2==was)) bad=1; was=$2; k++; next }
        /^state closing$/{ if (closing || was!=files) bad=1; closing=1; next }
        /^end ok /{ ended=closing; next } {bad=1}
        END{ exit !(!bad && ended && k>=lo && k<=hi) }' "$T/out"
}
fill() { title "$1" "$2" 0; mkdir -p "$1/many"; for i in $(seq 1 "$3"); do echo $i > "$1/many/f$i"; done; ln -s nowhere "$1/many/link"; }
fill "$R/mnt/usb1/PPSA00070" PPSA00070 47                   # 50 files at 20 ms: 1 s, about 10 lines
ARIEL_COPY_CTL=rm-linger tell delete "$R/mnt/usb1/PPSA00070"
check "a delete's lines: 0 first, never back, the last the total, then closing, then the end; one each 100 ms" \
    "$([ $rc = 0 ] && told 4 14 && echo ok)" "$out"
check "a delete's lines: 'state closing' is said before the drive's window closes" "$(grep -qx 'state closing' "$T/at-end" && echo ok)" "$(cat "$T/at-end")"
for c in rm-quiet rm-each; do
    fill "$R/mnt/usb1/PPSA00070" PPSA00070 47
    ARIEL_COPY_CTL=rm-linger,$c tell delete "$R/mnt/usb1/PPSA00070"
    if [ $rc = 0 ] && ! told 4 14; then pass; else fail "control $c: the lines' check does not see it (rc $rc)"; ctl_bad=1; fi; nctl=$((nctl + 1))
    if [ $c = rm-quiet ]; then
        if ! grep -qx 'state closing' "$T/at-end"; then pass; else fail "control rm-quiet: closing said"; ctl_bad=1; fi; nctl=$((nctl + 1))
        grep -v '^progress' "$T/out" > "$T/before"
    fi
done
grep -v '^progress' "$T/out" | grep -v '^removed \|^state closing$' > "$T/after"
check "a reader from before sees the lines it knows, unchanged" "$(cmp -s "$T/before" "$T/after" && echo ok)" "$(diff "$T/before" "$T/after")"
# a move: its copy's lines as ever, then the same for its source
fill "$A/PPSA00071" PPSA00071 20; rm "$A/PPSA00071/many/link"
tell move "$A/PPSA00071" usb1
check "a move's delete says the same" "$([ $rc = 0 ] && told 2 9 && [ "$(grep '^state' "$T/out" | tr '\n' ' ')" = \
    "state copying state syncing state swapping state deleting state closing " ] && echo ok)" "$out"
# a removal that fails: the count where it stopped, no closing
fill "$A/PPSA00072" PPSA00072 20; mkdir -p "$A/PPSA00072/disc"; echo x > "$A/PPSA00072/disc/kept"
ARIEL_COPY_CTL=other-mount=disc tell delete "$A/PPSA00072"
stopped() { [ $rc = 1 ] && [ "$last" = "end io 18 remove PPSA00072" ] && ! grep -q 'state closing' "$T/out" && ! grep -qx 'removed 24 24' "$T/out" &&
    grep -qx 'removed 0 24' "$T/out"; }
check "a removal that fails: never its total, no 'state closing', 'end io 18'" "$(stopped && echo ok)" "$out"
tell sweep
check "the sweep that finishes it counts nothing" "$([ $rc = 0 ] && ! grep -q '^removed\|closing' "$T/out" && echo ok)" "$out"
# a delete cut right after its rename: the count at 0, nothing more
fill "$A/PPSA00073" PPSA00073 20
ARIEL_COPY_CTL=kill-aside tell delete "$A/PPSA00073"
check "a delete cut short: 'removed 0 23' is its last line" "$([ $rc != 0 ] && [ "$(grep -v Killed "$T/out" | tail -1)" = "removed 0 23" ] && echo ok)" "$out"
tell sweep
check "and the next sweep takes it" "$([ $rc = 0 ] && [ -z "$(ls -A "$A" | grep '^\.copy-')" ] && echo ok)" "$(ls -A "$A")"

# Controls.
# ext1 without its helper ("none"): its writable folder never exists, so the copy cannot land.
"$bin" --root "$R" --ext1-write none copy "$R/mnt/usb0/homebrew/SSD Game" ext1 > "$T/out" 2>&1; rc=$?; last="$(tail -1 "$T/out")"
if [ $rc = 1 ] && [ "$last" = "end io 2 $R/run/ariel/ext1-rw" ] && [ ! -e "$T/ext1-store/PPSA00020" ]; then
    pass
else fail "control: ext1 with no helper wrote or did not fail as expected (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
title "$R/mnt/usb0/PPSA00010" PPSA00010 2
ARIEL_COPY_CTL="short=data/blob2.bin" run copy "$R/mnt/usb0/PPSA00010" console
if [ $rc = 1 ] && grep -q '^end io [0-9]* data/blob2.bin is 1048575 bytes, the source 1048576$' <<<"$last" && [ ! -e "$A/PPSA00010" ] && nostage; then
    pass
else fail "control: a file written one byte short was not caught by the length check"; echo "$out" | tail -4; ctl_bad=1; fi; nctl=$((nctl + 1))
ARIEL_COPY_CTL="short=data/blob2.bin,no-verify" run copy "$R/mnt/usb0/PPSA00010" console
if [ $rc = 0 ] && ! same "$A/PPSA00010" "$R/mnt/usb0/PPSA00010"; then
    pass
else fail "control: with the check off, this test's comparison does not see the short file (rc $rc)"; ctl_bad=1; fi; nctl=$((nctl + 1))
rm -rf "$A/PPSA00010"
ln -s "$R/mnt/usb0/PPSA00010" "$A/PPSA00010"
ARIEL_COPY_CTL=keep-link run copy "$R/mnt/usb0/PPSA00010" console
if [ $rc = 1 ] && grep -q '^end io [0-9]* rename ' <<<"$last" && [ -L "$A/PPSA00010" ] && nostage; then
    pass
else fail "control: the swap with the link left in place did not fail"; echo "$out" | tail -4; ctl_bad=1; fi; nctl=$((nctl + 1))
# The flush count: a copy that flushed only between files, or only at the end, would print another
# number for section 10's tree, so the check's equality sees either defect.
if [ "$per_chunk" != "$per_file" ] && [ "$per_chunk" != "$end_only" ]; then
    pass
else fail "control: section 10's tree does not tell the per-chunk count ($per_chunk) from per-file ($per_file) or end-only ($end_only)"; ctl_bad=1; fi; nctl=$((nctl + 1))
# The syncfs error's predicate: the same move with no injected error succeeds, and the predicate
# must then be false (so it is the injected error it sees); the move's own count is the same 5.
: > "$log"
ARIEL_COPY_CTL=count-sync run move "$A/PPSA00030" usb1
check "flush: a move to a drive: 'end ok', $per_chunk syncfs and one fsync of the staging folder (the device flush FAT and exFAT's syncfs lacks), the drive opened and closed once" \
    "$([ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && grep -qx "ariel_copy: syncfs calls $per_chunk fsync calls 1" "$T/out" && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ] && same "$R/mnt/usb1/PPSA00030" "$R/mnt/usb0/PPSA00030" && echo ok)" "$out"
if [ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && ! sync_failed; then
    pass
else fail "control: the syncfs error's predicate holds for a move with no error (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
rm -rf "$R/mnt/usb1/PPSA00030" "$R/mnt/usb0/PPSA00030"
# Step 2b skipped (ctl no-app-link): the link to the drive stays, and the check's predicate sees it.
title "$R/mnt/usb0/PPSA00041" PPSA00041 1
ln -s "$R/mnt/usb0/PPSA00041" "$A/PPSA00041"
ARIEL_COPY_CTL=no-app-link erun copy "$R/mnt/usb0/PPSA00041" ext1
if [ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ "$(readlink "$A/PPSA00041")" = "$R/mnt/usb0/PPSA00041" ] && ! points_ext1 PPSA00041; then
    pass
else fail "control: with step 2b skipped the link check still passed (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
# The real folder's predicate is false for a name step 2b replaced with a link (PPSA00040's).
if ! real_kept PPSA00040; then
    pass
else fail "control: the real folder's predicate holds for a link"; ctl_bad=1; fi; nctl=$((nctl + 1))
# The old order (ctl link-after-delete: the source deleted, then finish's link): a failing link
# then leaves the title out of /user/app, and the link check's predicate must be false.
title "$R/mnt/usb0/PPSA00052" PPSA00052 1
ln -s "$R/mnt/usb0/PPSA00052" "$A/PPSA00052"
cp -a "$R/mnt/usb0/PPSA00052" "$T/keep52"
ARIEL_COPY_CTL=fail-link,link-after-delete erun move "$R/mnt/usb0/PPSA00052" ext1
if [ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && [ ! -e "$R/mnt/usb0/PPSA00052" ] && ! link_failed_drive PPSA00052 "$R/mnt/usb0/PPSA00052" "$T/keep52"; then
    pass
else fail "control: with the old order (delete, then link) the link check still passed (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
rm -rf "$T/ext1-store/PPSA00052" "$A/PPSA00052"
# The drive fsync's and the folder fsync's predicates: the same move with no injected error ends
# ok (the source deleted, the copy on the drive), and both predicates must then be false.
cp -a "$T/keep32" "$A/PPSA00032"
: > "$log"
run move "$A/PPSA00032" usb1
if [ $rc = 0 ] && grep -q '^end ok ' <<<"$last" && ! fsync_failed && ! dirsync_failed; then
    pass
else fail "control: a fsync error's predicate holds for a move with no error (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
rm -rf "$R/mnt/usb1/PPSA00032" "$A/PPSA00032"
# The fsync counter sees a regular file's fsync (dd conv=fsync under the same shim).
: > "$T/fsyncs"
LD_PRELOAD="$shim" FSYNC_COUNT_LOG="$T/fsyncs" dd if=/dev/zero of="$T/one.bin" bs=4k count=1 conv=fsync 2>/dev/null
if [ "$(grep -c '^file$' "$T/fsyncs")" -ge 1 ]; then
    pass
else fail "control: the fsync counter did not see dd's fsync of a file ($(tr '\n' ' ' < "$T/fsyncs"))"; ctl_bad=1; fi; nctl=$((nctl + 1))

# The drive's helper refuses (what the launcher's toast and log take their reason from): its last stderr line comes as
# "why <text>" before the end line, the end line as ever, and still reaches this program's stderr. A refused begin leaves
# the title whole; a refused end comes after the work. A process the helper leaves behind is not waited for.
cat > "$T/usb-refuse" <<EOF
#!/bin/sh
echo "usb-write: a first line" >&2
[ "\$2" = "\$(cat "$T/refuse")" ] || exit 0
sleep 3 &
echo "usb-write: \$2 refused here" >&2
exit 1
EOF
chmod 0755 "$T/usb-refuse"
rrun() { "$bin" --root "$R" --usb-write "$T/usb-refuse" "$@" > "$T/out" 2> "$T/err"; rc=$?; out="$(cat "$T/out")"; last="$(tail -1 "$T/out")"; }
said() { [ "$(tail -2 "$T/out" | head -1)" = "why usb-write: $1 refused here" ] && [ "$(grep -c '^why ' "$T/out")" = 1 ] && [ "$(cat "$T/err")" = "$2" ]; }
title "$R/mnt/usb0/PPSA00061" PPSA00061 1
echo begin > "$T/refuse"
t0=$SECONDS
rrun delete "$R/mnt/usb0/PPSA00061"
begin_said() { [ $rc = 1 ] && [ "$last" = "end io 0 usb-write 0 begin: exit 1" ] && said begin "$(printf 'usb-write: a first line\nusb-write: begin refused here')"; }
check "a refused begin: its reason as 'why', the end line as ever, the title whole, no wait for what the helper left" \
    "$(begin_said && [ -f "$R/mnt/usb0/PPSA00061/eboot.bin" ] && [ $((SECONDS - t0)) -lt 3 ] && echo ok)" "$out"
ARIEL_COPY_CTL=no-why rrun delete "$R/mnt/usb0/PPSA00061"
if [ "$last" = "end io 0 usb-write 0 begin: exit 1" ] && ! begin_said; then
    pass
else fail "control: with no 'why' line the reason's check still passed (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
echo end > "$T/refuse"
rrun delete "$R/mnt/usb0/PPSA00061"
check "a refused end: the title gone, 'end io 0 usb-write end: exit 1', its reason as 'why'" \
    "$([ $rc = 1 ] && [ ! -e "$R/mnt/usb0/PPSA00061" ] && [ "$last" = "end io 0 usb-write end: exit 1" ] && grep -qx "why usb-write: end refused here" "$T/out" && echo ok)" "$out"

# --at: the folder the user's question was on. Another mount's: "end changed", nothing touched, for a delete, a move, a
# copy and the list. (The same folder and another inode at its path: copy_run_test 45 to 47, which read the mount id.)
title "$A/PPSA00062" PPSA00062 1
for op in "delete $A/PPSA00062" "move $A/PPSA00062 usb0" "copy $A/PPSA00062 usb0" "nested $A/PPSA00062"; do
    run --at 1:0 $op
    check "--at of another mount, ${op%% *}: 'end changed', the title whole" \
        "$([ $rc = 1 ] && [ "$last" = "end changed" ] && [ -f "$A/PPSA00062/eboot.bin" ] && [ ! -e "$R/mnt/usb0/PPSA00062" ] && nostage && echo ok)" "$out"
done
for at in 5 0:1 1:2x; do
    run --at $at delete "$A/PPSA00062"
    check "--at $at is no folder: 'end usage', the title whole" \
        "$([ $rc != 0 ] && [ -f "$A/PPSA00062/eboot.bin" ] && grep -q '^end usage' <<<"$last" && echo ok)" "$out"
done
ARIEL_COPY_CTL=any-at run --at 1:0 delete "$A/PPSA00062"
if [ $rc = 0 ] && [ ! -e "$A/PPSA00062" ]; then
    pass
else fail "control: with --at not compared the title is still there (rc $rc, '$last')"; ctl_bad=1; fi; nctl=$((nctl + 1))
# "nested" names the games it lists, from their param.json, on the line after each; none for a game without one.
title "$A/PPSA00063" PPSA00063 1
title "$A/PPSA00063/x/Inner" PPSA00064 1
run nested "$A/PPSA00063"
check "'nested' gives the game's name after its line" \
    "$(grep -A1 -x "nested PPSA00064 $A/PPSA00063/x/Inner" "$T/out" | grep -qx "name Test PPSA00064" && [ "$last" = "end ok 1 1" ] && echo ok)" "$out"
rm "$A/PPSA00063/x/Inner/sce_sys/param.json"
run nested "$A/PPSA00063"
check "no name line for a game with no param.json" "$([ "$last" = "end ok 1 1" ] && ! grep -q '^name ' "$T/out" && echo ok)" "$out"
rm -rf "$A/PPSA00063"

# 12. install (sdk/PROPOSAL-pkg-install.md 2C): a disk image kept whole as app.exfat, its sce_sys files beside it. The
# image here is a file with what it holds in "<file>.d", which the stand-in "mounts" by copying it (the real one, a real
# exFAT image and the kernel: os/image/image-install-test.sh). It refuses while a run's mount is there.
export IM="$R/mnt/sandbox/pfsmnt" IMLOG="$T/im.log"
cat > "$T/image-mount" <<'EOF'
#!/bin/sh
echo "$*" >> "$IMLOG"
if [ "$1" = -u ]; then [ -d "$IM/$2-app0" ] && rm -rf "$IM/$2-app0"; exit; fi
[ ! -e "$IM/$2-app0" ] || { echo "image-mount: the name is already mounted" >&2; exit 1; }
case "$(head -c 3 "$1" | tr -d '\0')" in cut) echo "image-mount: the image is cut" >&2; exit 3 ;; not) exit 2 ;; odd) exit 1 ;; esac
mkdir -p "$IM" && cp -r "$1.d" "$IM/$2-app0"; [ ! -e "$IMLOG.slow" ] || sleep 1
eval "$IM_AFTER"
EOF
chmod 0755 "$T/image-mount"
image() {   # $1 file, $2 title id: the image and what it holds
    head -c "${3:-3000000}" /dev/urandom > "$1"; mkdir -p "$(dirname "$1")"; title "$1.d" "$2" 1
    mkdir "$1.d/sce_sys/trophy2"; echo t > "$1.d/sce_sys/trophy2/t.ucp"; echo icon > "$1.d/sce_sys/icon0.png"
}
inst() { run --ext1-write "$T/ext1-write12" --image-mount "$T/image-mount" install "$@"; }
unmounted() { [ -z "$(ls -A "$IM" 2>/dev/null)" ]; }
installed() { cmp -s "$1" "$2/app.exfat" && [ "$(cd "$2" && find . -type f | sort | tr '\n' ' ')" = "./app.exfat ./sce_sys/icon0.png ./sce_sys/param.json " ] &&
    cmp -s "$1.d/sce_sys/param.json" "$2/sce_sys/param.json"; }
printf '#!/bin/sh\nmkdir -p "%s/run/ariel"\n[ "$1" = begin ] && mv "%s/mnt/ext1" "%s/run/ariel/ext1-rw" || mv "%s/run/ariel/ext1-rw" "%s/mnt/ext1"\n' "$R" "$R" "$R" "$R" "$R" > "$T/ext1-write12"
chmod 0755 "$T/ext1-write12"
mkdir -p "$R/data/pkg" "$R/mnt/ext1"
I="$R/mnt/usb0/A Game.exfat"; image "$I" PPSA00070
: > "$log"; inst "$I" console
check "install: 'end ok', the image whole and its sce_sys files, nothing unpacked, the drive never written" \
    "$([ $rc = 0 ] && installed "$I" "$A/PPSA00070" && [ ! -s "$log" ] && nostage && unmounted && echo ok)" "$out"
check "install: the first line, the total and the states of a copy" \
    "$(head -1 "$T/out" | grep -qx "ariel-copy 1 install PPSA00070 $I" && grep -qx "total $((3000000 + $(cat "$I.d"/sce_sys/*.* | wc -c))) 3" "$T/out" && [ "$(grep '^state' "$T/out" | tr '\n' ' ')" = "state copying state syncing state swapping state closing " ] && echo ok)" "$out"
check "install: the image unmounted before it is copied: mounted once, unmounted once" "$([ "$(wc -l < "$IMLOG")" = 2 ] && tail -1 "$IMLOG" | grep -qx -- "-u install" && echo ok)" "$(cat "$IMLOG")"
inst "$I" console
check "install again: 'end exists', the installed one kept" "$([ $rc = 1 ] && [ "$last" = "end exists $A/PPSA00070" ] && installed "$I" "$A/PPSA00070" && unmounted && echo ok)" "$out"
: > "$log"; inst "$I" usb0
check "install onto the drive the image is on: opened and closed once" "$([ $rc = 0 ] && installed "$I" "$R/mnt/usb0/PPSA00070" && [ "$(tr '\n' ' ' < "$log")" = "0 begin 0 end " ] && unmounted && echo ok)" "$out"
image "$R/data/pkg/b.exfat" PPSA00071
inst "$R/data/pkg/b.exfat" ext1
check "install from /data/pkg onto ext1: the library's link points at it" \
    "$([ $rc = 0 ] && installed "$R/data/pkg/b.exfat" "$R/mnt/ext1/PPSA00071" && [ "$(readlink "$A/PPSA00071")" = "$R/mnt/ext1/PPSA00071" ] && unmounted && echo ok)" "$out"
# the folder made is a title for the other operations
run move "$A/PPSA00070" usb1
check "an installed image moved: whole on the drive, gone from the console" "$([ $rc = 0 ] && installed "$I" "$R/mnt/usb1/PPSA00070" && [ ! -e "$A/PPSA00070" ] && echo ok)" "$out"
run delete "$R/mnt/usb1/PPSA00070"
check "an installed image deleted, its source kept" "$([ $rc = 0 ] && [ ! -e "$R/mnt/usb1/PPSA00070" ] && [ -f "$I" ] && nostage && echo ok)" "$out"
no() {      # what, the end's text (a regular expression), then the arguments
    local what="$1" end="$2"; shift 2; inst "$@"
    check "install refused: $what" "$([ $rc = 1 ] && grep -qE "^end $end\$" <<<"$last" && nostage && unmounted && [ ! -e "$A/PPSA00072" ] && echo ok)" "$out"
}
X="$R/mnt/usb0/x.exfat"; image "$X" PPSA00072
no "no such file" "source-gone" "$R/mnt/usb0/none.exfat" console
mkdir "$R/mnt/usb0/sub"; cp "$X" "$R/mnt/usb0/sub/"; no "a file in a drive's folder" "outside" "$R/mnt/usb0/sub/x.exfat" console
cp "$X" "$R/data/y.exfat"; no "a file elsewhere under /data" "outside" "$R/data/y.exfat" console
echo "not an image" > "$R/mnt/usb0/n.exfat"; no "not exFAT" "unknown-format" "$R/mnt/usb0/n.exfat" console
echo "cut" > "$R/mnt/usb0/c.exfat"; no "a cut image" "damaged" "$R/mnt/usb0/c.exfat" console
check "install refused: the reason in a 'why' line, after the first line" \
    "$([ "$(grep -v '^image-mount: ' "$T/out")" = "ariel-copy 1 install - $R/mnt/usb0/c.exfat
why image-mount: the image is cut
end damaged" ] && echo ok)" "$out"
echo "odd" > "$R/mnt/usb0/o.exfat"; no "any other failure" "io 0 image-mount: exit 1" "$R/mnt/usb0/o.exfat" console
no "NTFS" "read-only ntfs3" "$X" usb2
ARIEL_COPY_CTL=free=4096 no "no space" "no-space [0-9]+ 4096" "$X" console
mv "$X.d/eboot.bin" "$X.d/e"; no "an image with no title" "not-a-title no eboot.bin" "$X" console; mv "$X.d/e" "$X.d/app.exfat"
no "an image that holds only an image" "not-a-title no eboot.bin" "$X" console; mv "$X.d/app.exfat" "$X.d/eboot.bin"
ARIEL_COPY_CTL="short=app.exfat" no "written one byte short (control: the length check sees it)" "io 5 app.exfat is .*" "$X" console
( flock 9; no "another run" "busy" "$X" console; [ $bad = 0 ] ) 9> "$A/.copy.lock" && pass || fail "install beside another run"
mkdir -p "$IM/install-app0"; inst "$X" console
check "a mount left by a killed run is undone first" "$([ $rc = 0 ] && installed "$X" "$A/PPSA00072" && unmounted && echo ok)" "$out"
rm -rf "$A/PPSA00072"; image "$R/mnt/usb0/big.exfat" PPSA00072 20000000
ARIEL_COPY_CTL=slow "$bin" --root "$R" --image-mount "$T/image-mount" install "$R/mnt/usb0/big.exfat" console > "$T/out" 2>&1 & p=$!
for i in $(seq 1 100); do [ -s "$A/.copy-PPSA00072/app.exfat" ] && break; sleep 0.02; done
seen="$([ -s "$A/.copy-PPSA00072/app.exfat" ] && echo yes)"; kill $p; wait $p; rc=$?; last="$(tail -1 "$T/out")"
check "install cancelled in the middle: 'end cancelled', nothing left" "$([ "$seen" = yes ] && [ $rc = 1 ] && [ "$last" = "end cancelled" ] && nostage && unmounted && [ ! -e "$A/PPSA00072" ] && echo ok)" "$(tail -3 "$T/out")"

# Ctrl-C at a terminal: SIGINT to the whole process group, while image-mount is between its mount and its end
group_int() {
    : > "$IMLOG.slow"
    setsid "$bin" --root "$R" --image-mount "$T/image-mount" install "$X" console > "$T/out" 2>&1 & p=$!
    for i in $(seq 1 100); do [ -e "$IM/install-app0/sce_sys/param.json" ] && break; sleep 0.02; done; sleep 0.2
    kill -INT -- -$p; wait $p; rc=$?; last="$(tail -1 "$T/out")"; rm -f "$IMLOG.slow"
}
group_int
check "install, Ctrl-C during the mount: 'end cancelled', unmounted" "$([ $rc = 1 ] && [ "$last" = "end cancelled" ] && unmounted && nostage && [ ! -e "$A/PPSA00072" ] && echo ok)" "$(cat "$T/out")"
export ARIEL_COPY_CTL=one-group; group_int; unset ARIEL_COPY_CTL
if ! unmounted; then pass; else fail "control: with image-mount in the same group nothing was left"; ctl_bad=1; fi; nctl=$((nctl + 1))
rm -rf "$IM/install-app0"

# the same while usb-write opens the drive: it is let finish, then the drive is closed
printf '#!/bin/sh\necho "$1 $2" >> "%s"\n[ "$2" = end ] || sleep 1\necho "$1 $2 done" >> "%s"\n' "$log" "$log" > "$T/usb-slow"; chmod 0755 "$T/usb-slow"
usb_int() {     # the arguments after the options
    : > "$log"
    setsid "$bin" --root "$R" --usb-write "$T/usb-slow" --image-mount "$T/image-mount" "$@" > "$T/out" 2>&1 & p=$!
    for i in $(seq 1 100); do [ -s "$log" ] && break; sleep 0.02; done; sleep 0.2
    kill -INT -- -$p; wait $p; rc=$?; last="$(tail -1 "$T/out")"
}
title "$A/PPSA00073" PPSA00073 1
for op in "install $X usb1" "copy $A/PPSA00073 usb1"; do
    usb_int $op
    check "${op%% *}, Ctrl-C while the drive is opened: 'end cancelled', the drive closed" \
        "$([ $rc = 1 ] && [ "$last" = "end cancelled" ] && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 begin done 1 end 1 end done " ] && unmounted && nostage && [ -z "$(ls "$R/mnt/usb1" | grep 'PPSA0007[23]')" ] && echo ok)" "$(cat "$T/out" "$log")"
done
export ARIEL_COPY_CTL=one-group; usb_int copy "$A/PPSA00073" usb1; unset ARIEL_COPY_CTL
if ! grep -q "begin done" "$log" && [ "$last" != "end cancelled" ]; then pass; else fail "control: with usb-write in the same group it was not cut"; ctl_bad=1; fi; nctl=$((nctl + 1))
rm -rf "$A/PPSA00073"

# 13. install of a package (step P4c): kept whole as app.pkg, looked at and checked by the real system/pkg-check. The packages
# are written by os/image/pkg-make.c; mounted and started with the kernel in os/image/image-install-test.sh.
PC="$here/../system/pkg-check"; PM="$here/pkg-make"; PF="$here/pkg-check-fake"; PT="$here/pkg-try"; K="$T/pkg"; U="$R/mnt/usb0"
for f in "$PC" "$PM" "$PF" "$PT"; do [ -x "$f" ] || { echo "FAIL copy: $f missing (make pkg-make pkg-check-fake pkg-try ../system/pkg-check)"; exit 1; }; done
mkdir -p "$K"/{g/sce_sys/about,g/data,e5,e4,none,noparam,case}
head -c 300000 /dev/urandom > "$K/g/eboot.bin"; head -c 5000000 /dev/urandom > "$K/g/data/blob"
echo own > "$K/g/sce_sys/icon0.png"; echo r > "$K/g/sce_sys/about/right.sprx"; echo x > "$K/none/x"
printf '{"titleId":"PPSA00080","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"A package"}}}\n' > "$K/e5/param.json"
echo entry > "$K/e5/icon0.png"; echo pic > "$K/e5/pic0.png"; echo pic > "$K/noparam/pic0.png"; echo pic > "$K/e4/pic0.png"
cp "$K/e5/param.json" "$K/case/"; echo entry > "$K/case/ICON0.PNG"
sfo() { "$PM" sfo "$1/param.sfo" "$2" CUSA00080 "A \"PS4\" title" 01.02; }
sfo "$K/e4" gd
at5="$("$PM" 5 "$K/g" "$U/five.pkg" entries="$K/e5" block=data/blob)"
at4="$("$PM" 4 "$K/g" "$U/four.pkg" entries="$K/e4" shift block=data/blob)"
[ -n "$at5" ] && [ -n "$at4" ] || fail "the packages were not made"
pinst() { run --ext1-write "$T/ext1-write12" --image-mount "$T/image-mount" --pkg-check "${CHECKER:-$PC}" install "$@"; }
files() { (cd "$1" && find . -type f | sort | tr '\n' ' '); }
checkers() { for q in /proc/[0-9]*; do case "$(tr '\0' ' ' 2>/dev/null < "$q/cmdline")" in "$PC "*) echo "${q#/proc/}" ;; esac; done; }
alone() { for i in $(seq 1000); do [ -n "$(checkers)" ] || return 0; sleep 0.02; done; return 1; }       # no pkg-check left
: > "$IMLOG"; : > "$log"; pinst "$U/five.pkg" console; D="$A/PPSA00080"
check "package PS5: 'end ok', whole, its sce_sys files, the image's own before the container's; nothing mounted, the drive never written" \
    "$([ $rc = 0 ] && cmp -s "$U/five.pkg" "$D/app.pkg" && [ "$(files "$D")" = "./app.pkg ./sce_sys/icon0.png ./sce_sys/param.json ./sce_sys/pic0.png " ] &&
       cmp -s "$K/e5/param.json" "$D/sce_sys/param.json" && [ "$(cat "$D/sce_sys/icon0.png" "$D/sce_sys/pic0.png")" = "own
pic" ] && [ ! -s "$IMLOG" ] && [ ! -s "$log" ] && nostage && alone && echo ok)" "$out"
sz=$(($(wc -c < "$U/five.pkg") + $(cat "$D"/sce_sys/* | wc -c)))
u5="$(sed -n 's/^blocks [1-9][0-9]* //p' "$T/out")"
check "package: the lines of a copy" "$(head -1 "$T/out" | grep -qx "ariel-copy 1 install PPSA00080 $U/five.pkg" && grep -qx "total $sz 4" "$T/out" && [ "$last" = "end ok $sz 4" ] && grep -qx "progress $sz $sz -" "$T/out" &&
    [ "$(grep '^state' "$T/out" | tr '\n' ' ')" = "state copying state syncing state swapping state closing " ] && echo ok)" "$out"
pinst "$U/five.pkg" console
check "package again: 'end exists', the installed one kept" "$([ $rc = 1 ] && [ "$last" = "end exists $D" ] && cmp -s "$U/five.pkg" "$D/app.pkg" && nostage && echo ok)" "$out"
pinst "$U/four.pkg" console; F="$A/CUSA00080"
check "package PS4 (its image not at a 64 KiB edge): param.sfo kept, and a param.json made from it; its blocks with no digest counted, a PS5 one has none" \
    "$([ $rc = 0 ] && cmp -s "$U/four.pkg" "$F/app.pkg" && [ "$(files "$F")" = "./app.pkg ./sce_sys/icon0.png ./sce_sys/param.json ./sce_sys/param.sfo ./sce_sys/pic0.png " ] && cmp -s "$K/e4/param.sfo" "$F/sce_sys/param.sfo" &&
       [ "$u5" = 0 ] && grep -qE "^blocks [1-9][0-9]* [1-9][0-9]*$" "$T/out" &&
       python3 -I -c 'import json,sys; j=json.load(open(sys.argv[1])); assert (j["titleId"], j["contentVersion"], j["localizedParameters"]["en-US"]["titleName"]) == ("CUSA00080", "01.02", "A \"PS4\" title")' "$F/sce_sys/param.json" && echo ok)" "$out"
: > "$log"; pinst "$U/five.pkg" usb0
check "package onto the drive it is on: opened and closed once" "$([ $rc = 0 ] && cmp -s "$U/five.pkg" "$U/PPSA00080/app.pkg" && [ "$(tr '\n' ' ' < "$log")" = "0 begin 0 end " ] && echo ok)" "$out"
cp "$U/five.pkg" "$R/data/pkg/"; rm -rf "$D"; pinst "$R/data/pkg/five.pkg" ext1
check "package from /data/pkg onto ext1, the library's link" "$([ $rc = 0 ] && cmp -s "$U/five.pkg" "$R/mnt/ext1/PPSA00080/app.pkg" && [ "$(readlink "$D")" = "$R/mnt/ext1/PPSA00080" ] && echo ok)" "$out"
run move "$F" usb1; a=$rc; run copy "$R/mnt/usb1/CUSA00080" console; b=$rc; run delete "$R/mnt/usb1/CUSA00080"
check "an installed package moved, copied, deleted" "$([ $a$b$rc = 000 ] && cmp -s "$U/four.pkg" "$F/app.pkg" && [ ! -e "$R/mnt/usb1/CUSA00080" ] && [ -f "$U/four.pkg" ] && nostage && echo ok)" "$out"
rm -rf "$F" "$D" "$R/mnt/ext1/PPSA00080" "$U/PPSA00080"

pno() {     # what, the end, a part of the reason ("": none), then the arguments
    local what="$1" end="$2" w="$3"; shift 3; pinst "$@"
    check "package refused: $what" "$([ $rc = 1 ] && grep -qE "^end $end\$" <<<"$last" && { [ -z "$w" ] || grep -q "^why pkg-check: .*$w" "$T/out"; } && ! grep -q "^state" "$T/out" && nostage && alone && [ ! -e "$A/PPSA00080" ] && [ ! -e "$A/CUSA00080" ] && echo ok)" "$out"
}
put() { printf "$3" | dd of="$1" bs=1 seek="$2" conv=notrunc 2>/dev/null; }
flip() { put "$1" "$2" "\\$(printf %o $(( $(od -A n -t u1 -j "$2" -N 1 "$1") ^ 64 )))"; }
X="$U/x.pkg"
cp "$U/five.pkg" "$X"; put "$X" 5 '\200'; pno "a store package" encrypted-store "PlayStation Store" "$X" console
"$PM" 5 "$K/none" "$X" add-on; put "$X" 5 '\200'; pno "a store add-on: the store before the kind" encrypted-store "" "$X" console
cp "$U/five.pkg" "$X"; put "$X" 1 L; pno "an update of changed blocks" update-not-supported "changed blocks" "$X" console
"$PM" 5 "$K/g" "$U/up.pkg" entries="$K/e5" update; pno "an update" update-not-supported "an update" "$U/up.pkg" console
"$PM" 5 "$K/g" "$U/add.pkg" entries="$K/e5" add-on; pno "an add-on" add-on-not-supported "an add-on" "$U/add.pkg" console
"$PM" 5 "$K/g" "$U/odd.pkg" entries="$K/e5" odd; pno "an unknown kind" unknown-format "kind" "$U/odd.pkg" console
for c in gp:update-not-supported ac:add-on-not-supported xx:unknown-format; do
    sfo "$K/e4" "${c%:*}"; "$PM" 4 "$K/g" "$U/ps4-${c%:*}.pkg" entries="$K/e4"; pno "PS4 CATEGORY ${c%:*}" "${c#*:}" "" "$U/ps4-${c%:*}.pkg" console
done
sfo "$K/e4" gd; put "$K/e4/param.sfo" 16 '\377\377'; "$PM" 4 "$K/g" "$X" entries="$K/e4"; pno "PS4, a param.sfo whose rows pass its end" damaged "param.sfo" "$X" console; sfo "$K/e4" gd
"$PM" 5 "$K/g" "$U/pass.pkg" entries="$K/e5" pass; pno "another passcode" encrypted-image "passcode" "$U/pass.pkg" console
"$PM" 5 "$K/g" "$X" entries="$K/e5" wrong-digest; pno "a container's file that is not its digest's" damaged "container" "$X" console
head -c 4000000 "$U/five.pkg" > "$X"; pno "a cut package" damaged "" "$X" console
cp "$X" "$U/game_0.pkg"; pno "the first part of a split one" incomplete-split "" "$U/game_0.pkg" console
head -c 9999 /dev/urandom > "$U/game_1.pkg"; pno "a later part of a split one" incomplete-split "" "$U/game_1.pkg" console
tail -c +$(($(od -A n -t u8 -j 88 -N 8 "$U/five.pkg") + 1)) "$U/five.pkg" > "$X"; pno "a PS5 container alone" incomplete-split "" "$X" console
echo "hello, this is no package" > "$X"; pno "a file only named .pkg" unknown-format "not a package" "$X" console
: > "$X"; pno "an empty file" unknown-format "" "$X" console
"$PM" 5 "$K/none" "$X" entries="$K/e5"; pno "an image with no eboot.bin" "not-a-title no eboot.bin" "" "$X" console
"$PM" 5 "$K/g" "$X" entries="$K/noparam"; pno "no param.json" "not-a-title sce_sys/param.json: .*" "" "$X" console
mkdir -p "$U/sub"; cp "$U/five.pkg" "$U/sub/"; pno "a file in a drive's folder" outside "" "$U/sub/five.pkg" console
pno "NTFS" "read-only ntfs3" "" "$U/five.pkg" usb2
ARIEL_COPY_CTL=free=4096 pno "no space" "no-space [0-9]+ 4096" "" "$U/five.pkg" console
cp "$U/five.pkg" "$X"; truncate -s 4294967296 "$X"; pno "4 GiB for FAT32" "too-large-for-fat32 app.pkg" "" "$X" usb3
CHECKER=/none pno "no pkg-check" "io 0 pkg-check stopped" "it could not run: No such file" "$U/five.pkg" console

# two names that are one on a drive that ignores case: the image's own is kept
"$PM" 5 "$K/g" "$U/case.pkg" entries="$K/case"; pinst "$U/case.pkg" console
check "a name of the image and one of the container that differ in case: one file" "$([ $rc = 0 ] && [ "$(files "$D")" = "./app.pkg ./sce_sys/icon0.png ./sce_sys/param.json " ] && [ "$(cat "$D/sce_sys/icon0.png")" = own ] && echo ok)" "$out"; rm -rf "$D"

# a pkg-check that was taken over (pkg_check_fake.c): root believes none of it
fake() { export PKG_FAKE="$1"; CHECKER="$PF"; shift; "$@"; unset PKG_FAKE CHECKER; }
fake plain pinst "$U/five.pkg" console
if [ $rc = 0 ] && cmp -s "$U/five.pkg" "$D/app.pkg" && grep -qx "blocks 7 2" "$T/out"; then pass; else fail "control: the stand-in that does not lie installs"; echo "$out"; ctl_bad=1; fi; nctl=$((nctl + 1)); rm -rf "$D"
fake slash pno "a name outside the folder" "io 0 pkg-check stopped" "outside sce_sys" "$U/five.pkg" console
fake case pno "a name twice, in another case" "io 0 pkg-check stopped" "one file twice" "$U/five.pkg" console
fake huge pno "a size that makes the sum small" "io 0 pkg-check stopped" "over 32 MiB" "$U/five.pkg" console
fake many pno "more files than there may be" "io 0 pkg-check stopped" "not an answer" "$U/five.pkg" console
fake print pinst "$U/five.pkg" console
check "a copy whose digests are not the package's: refused" "$([ "$last" = "end io 5 the copy is not the package that was checked" ] && nostage && [ ! -e "$D" ] && echo ok)" "$out"
fake gone pinst "$U/five.pkg" console
check "pkg-check ends in the middle: its last words are the why, no control character in them" "$([ "$last" = "end io 5 pkg-check stopped" ] && grep -qxF "why pkg-check: the block's?[2J reason" "$T/out" && ! grep -q $'\033' "$T/out" && nostage && [ ! -e "$D" ] && echo ok)" "$out"
fake loud pinst "$U/five.pkg" console
check "pkg-check writes on stderr without end: stopped at 64 KiB" "$([ "$last" = "end io 5 pkg-check stopped" ] && [ "$(wc -c < "$T/out")" -lt 70000 ] && nostage && [ ! -e "$D" ] && echo ok)" "$(tail -c 500 "$T/out")"
# one in a loop reads no more, so the end of its pipe does not end it: ariel_copy's end must, or it holds the drive
looping() { for q in /proc/[0-9]*; do case "$(tr '\0' ' ' 2>/dev/null < "$q/cmdline")" in "$PF "*) echo "${q#/proc/}" ;; esac; done; }
PKG_FAKE=loop setsid "$bin" --root "$R" --usb-write "$T/usb-write" --pkg-check "$PF" install "$U/five.pkg" console > "$T/out" 2>&1 & p=$!
for i in $(seq 1 1000); do grep -q "^state copying" "$T/out" && [ -n "$(looping)" ] && break; sleep 0.01; done
sleep 0.2; q="$(looping)"; kill -KILL $p; wait $p 2>/dev/null; for i in $(seq 1 100); do [ -n "$(looping)" ] || break; sleep 0.02; done
check "pkg-check in a loop, ariel_copy killed: it ends too" "$([ -n "$q" ] && [ -z "$(looping)" ] && echo ok)" "it was $q, now $(looping)"; for q in $(looping); do kill -KILL $q; done; run sweep

# sizes whose sum does not fit in 64 bits (sparse files, on a file system that has them): no copy, and a delete all the same
mkdir -p "$S/user/app" "$S/mnt/usb0"; title "$S/mnt/usb0/Big" PPSA00081 0
truncate -s 9223372036854775807 "$S/mnt/usb0/Big/data/"{a,b}
ARIEL_COPY_CTL=free=1000000,fail-sync,sync-every=1024 "$bin" --root "$S" --usb-write none copy "$S/mnt/usb0/Big" console > "$T/out" 2>&1; rc=$?
check "sizes that would wrap their sum: 'end no-space'" "$([ $rc = 1 ] && grep -qx "total 9223372036854775807 5" "$T/out" && grep -qE "^end no-space 92233720368[0-9]* 1000000$" "$T/out" && ! grep -q "^state" "$T/out" && echo ok)" "$(cat "$T/out")"
"$bin" --root "$S" --usb-write none delete "$S/mnt/usb0/Big" > "$T/out" 2>&1; rc=$?
check "the same title deleted" "$([ $rc = 0 ] && [ ! -e "$S/mnt/usb0/Big" ] && echo ok)" "$(cat "$T/out")"

# the kinds: one rule here and in tools/pkg/pkgread.py
seen=0; bad13=""
for f in "$U"/*.pkg; do
    a="$("$PC" --kind "$f" | cut -d' ' -f1,2)"; case "$a" in "?"*) continue ;; esac
    b="$(python3 -I "$here/../tools/pkg/pkgread.py" "$f" | tail -1 | awk '{print $3, $4}')"; seen=$((seen + 1))
    [ "$a" = "$b" ] || bad13="$bad13 $(basename "$f"): $a, pkgread $b;"
done
check "the kinds of $seen packages are pkgread.py's" "$([ -z "$bad13" ] && [ $seen -ge 8 ] && echo ok)" "$bad13"

# a passcode
pc=Ariel-test-passcode-0123456789AB
run --pkg-check "$PC" --passcode "$pc" install "$U/pass.pkg" console
check "--passcode: installed, the passcode beside it for root alone" "$([ $rc = 0 ] && [ "$(cat "$D/app.passcode")" = $pc ] && [ "$(stat -c %a "$D/app.passcode")" = 600 ] && cmp -s "$U/pass.pkg" "$D/app.pkg" && echo ok)" "$out"
rm -rf "$D"; run --pkg-check "$PC" --passcode "$pc" install "$U/five.pkg" console
check "--passcode not needed: nothing kept" "$([ $rc = 0 ] && [ ! -e "$D/app.passcode" ] && [ -f "$D/app.pkg" ] && echo ok)" "$out"
rm -rf "$D"; run --pkg-check "$PC" --passcode "${pc%B}C" install "$U/pass.pkg" console
check "a wrong passcode: encrypted-image" "$([ "$last" = "end encrypted-image" ] && nostage && [ ! -e "$D" ] && echo ok)" "$out"
run --passcode short install "$U/pass.pkg" console; check "a passcode of another length: usage" "$([ $rc = 2 ] && echo ok)" "$out"

# a drive pulled: the reads fail before its device goes (ariel_copy.c "pulled"). "fail-read=" fails the second read of a file,
# and a folder stands for /sys/dev/block; the drive's entry there goes half a second after the first line, or stays
SB="$T/sys-block"; dv="$SB/$(stat -c %Hd:%Ld "$U")"; mkdir -p "$SB"; PX="$U/pull.exfat"; image "$PX" PPSA00080; cp "$U/five.pkg" "$R/data/pkg/pull.pkg"
pull() {    # goes|stays|none, the switches, the file, the target: the end in $last, the time in $ms
    local q=""; rm -rf "$dv"; [ "$1" = none ] || mkdir "$dv"; : > "$T/out"
    if [ "$1" = goes ]; then (for i in $(seq 1 3000); do [ -s "$T/out" ] && break; sleep 0.01; done; sleep 0.5; rmdir "$dv") & q=$!; fi
    : > "$log"; ms=$(date +%s%3N); ARIEL_COPY_CTL="sys-block=$SB,$2" pinst "$3" "${4:-console}"; ms=$(($(date +%s%3N) - ms)); [ -z "$q" ] || wait $q
}
clean() { [ $rc = 1 ] && nostage && unmounted && alone && [ ! -e "$D" ] && [ ! -e "$R/mnt/usb1/PPSA00080" ]; }
for f in "$U/five.pkg:app.pkg" "$PX:app.exfat" "$PX:sce_sys/icon0.png"; do
    r="${f##*:}"; f="${f%:*}"
    pull goes "fail-read=$r" "$f" usb1
    check "pulled while $r is read: 'end source-gone', nothing left, the target closed" "$(clean && [ "$last" = "end source-gone" ] && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ] && echo ok)" "$out"
    pull goes "no-pull,fail-read=$r" "$f" usb1
    if clean && [ "$last" = "end io 5 read $r" ]; then pass; else fail "control: with the device not looked at, $r ends io 5"; echo "$out"; ctl_bad=1; fi; nctl=$((nctl + 1))
    pull stays "fail-read=$r" "$f" usb1
    check "$r not read, the drive still there: 'end io 5' after 2 s" "$(clean && [ "$last" = "end io 5 read $r" ] && [ $ms -ge 2000 ] && echo ok)" "$ms ms
$out"
done
fake sick pull goes "" "$U/five.pkg"; check "pulled while the package is looked at: 'end source-gone'" "$(clean && [ "$last" = "end source-gone" ] && echo ok)" "$out"
fake sick pull goes no-pull "$U/five.pkg"
if clean && [ "$last" = "end io 5 read the package" ]; then pass; else fail "control: with the device not looked at, the look ends io 5"; echo "$out"; ctl_bad=1; fi; nctl=$((nctl + 1))
pull none fail-read=app.pkg "$U/five.pkg"; check "a drive with no such entry: 'end io 5', no wait" "$(clean && [ "$last" = "end io 5 read app.pkg" ] && [ $ms -lt 2000 ] && echo ok)" "$ms ms
$out"
pull stays fail-read=app.pkg "$R/data/pkg/pull.pkg"; check "a source on console storage: 'end io 5', no wait" "$(clean && [ "$last" = "end io 5 read app.pkg" ] && [ $ms -lt 2000 ] && echo ok)" "$ms ms
$out"
mkdir -p "$dv"; ms=$(date +%s%3N); ARIEL_COPY_CTL="sys-block=$SB,fail-read=app.pkg" "$bin" --root "$R" --usb-write "$T/usb-write" --pkg-check "$PC" install "$U/five.pkg" console > "$T/out" 2>&1 & p=$!
for i in $(seq 1 3000); do [ -s "$A/.copy-PPSA00080/app.pkg" ] && break; sleep 0.01; done; sleep 0.3; kill $p; wait $p; rc=$?; ms=$(($(date +%s%3N) - ms)); last="$(tail -1 "$T/out")"
check "cancelled during the wait: 'end cancelled', at once" "$(clean && [ "$last" = "end cancelled" ] && [ $ms -lt 2000 ] && echo ok)" "$ms ms
$(cat "$T/out")"
rm -rf "$SB" "$PX" "$PX.d" "$R/data/pkg/pull.pkg"

# the copy itself: a damaged block in the middle, a copy that is not what was checked, a source that changes
for k in 5:five:PPSA00080 4:four:CUSA00080; do
    IFS=: read -r k f id <<<"$k"; cp "$U/$f.pkg" "$X"; eval "flip '$X' \$at$k"
    pinst "$X" console
    check "PS$k, a damaged block in the middle: 'damaged' while it is copied, nothing installed" \
        "$([ $rc = 1 ] && [ "$last" = "end damaged" ] && grep -q "^state copying" "$T/out" && ! grep -q "^state syncing" "$T/out" && grep -q "^why pkg-check: a block does not match" "$T/out" && nostage && alone && [ ! -e "$A/$id" ] && echo ok)" "$out"
    ARIEL_COPY_CTL=no-check pinst "$X" console
    if [ $rc = 0 ] && [ -e "$A/$id/app.pkg" ]; then pass; else fail "control: PS$k, without the blocks' check the damaged package is installed"; ctl_bad=1; fi; nctl=$((nctl + 1)); rm -rf "$A/$id"
done
c=$(($(od -A n -t u8 -j 88 -N 8 "$U/five.pkg") + 0x2A00 + 40))       # in entry 0x40A
ARIEL_COPY_CTL=flip=$c pinst "$U/five.pkg" console
check "a copy that is not the package that was checked: refused" "$([ "$last" = "end io 5 the copy is not the package that was checked" ] && nostage && [ ! -e "$D" ] && echo ok)" "$out"
ARIEL_COPY_CTL=flip=$c,no-look pinst "$U/five.pkg" console
if [ $rc = 0 ] && [ -f "$D/app.pkg" ] && ! cmp -s "$U/five.pkg" "$D/app.pkg"; then pass; else fail "control: without the second look the changed copy is installed"; ctl_bad=1; fi; nctl=$((nctl + 1)); rm -rf "$D"
# the copy held at a place of the package (ariel_copy's "hold=", SIGSTOP): what the test does then is always at that place
hold() {    # the place, the arguments
    ARIEL_COPY_CTL="hold=$1" setsid "$bin" --root "$R" --usb-write "$T/usb-write" --pkg-check "${CHECKER:-$PC}" install "$X" "${2:-console}" > "$T/out" 2>&1 & p=$!
    for i in $(seq 1 6000); do case "$(sed 's/.*) //' /proc/$p/stat 2>/dev/null)" in T*) return 0 ;; Z* | "") break ;; esac; sleep 0.01; done
    fail "the copy was not held at $1: $(tail -1 "$T/out")"; return 1
}
ended() { kill -CONT $p 2>/dev/null; wait $p; rc=$?; last="$(tail -1 "$T/out")"; }
for how in "touch '$X'" "truncate -s 3000000 '$X'"; do
    cp "$U/five.pkg" "$X"; hold 1048576; eval "$how"; ended
    check "a source that changes in the middle (${how%% *})" "$([ "$last" = "end io 116 the package changed while it was copied" ] && nostage && alone && [ ! -e "$D" ] && echo ok)" "$(cat "$T/out")"
done
# the image's first and last blocks with a digest, damaged after pkg-check looked and before the copy reads them, the file's time put
# back: only the check of the bytes copied can see it. PS4's block 0 is the superblock, which has none
be64() { od -A n -t u8 --endian=big -j "$2" -N 8 "$1" | tr -d ' '; }
for k in 5:five:0 4:four:1; do
    IFS=: read -r k f first <<<"$k"; h=0; [ $k = 4 ] || h=$(($(od -A n -t u8 -j 88 -N 8 "$U/$f.pkg")))
    base=$(be64 "$U/$f.pkg" $((h + 0x410))); blocks=$(($(be64 "$U/$f.pkg" $((h + 0x418))) / 65536))
    for b in $first $((blocks - 1)); do
        cp "$U/$f.pkg" "$X"; touch -r "$X" "$T/time"; hold 0; flip "$X" $((base + b * 65536 + 40000)); touch -r "$T/time" "$X"; ended
        check "PS$k, block $b of 0 to $((blocks - 1)) damaged: 'damaged' while it is copied" "$([ "$last" = "end damaged" ] && grep -q "^why pkg-check: a block does not match.*(block $b)$" "$T/out" && nostage && alone && [ -z "$(ls "$A" | grep 00080)" ] && echo ok)" "$(cat "$T/out")"
    done
done

# --to: the drive an install was asked for. Another in its slot is never written, whenever it came there: before the start, while
# usb-write opens it, in the middle of the copy (then even with a whole copy of that name on it, left by a run before). (A mount of
# its own as the option gives it: pkg_queue_test, which reads the mount id. Here the file system's: statfs's f_fsid)
to="$(mktemp -d /dev/shm/copy-test-XXXXXX)"; trap 'rm -rf "$T" "$S" "$to"' EXIT
other="$to/other"; fsid() { python3 -I -c 'import os,sys; print(os.statvfs(sys.argv[1]).f_fsid)' "$1"; }
to1="0:$(fsid "$R/mnt/usb1")"; cp "$U/five.pkg" "$X"
fresh() { rm -rf "$other" "$R/was"; mkdir -p "$other"; [ ! -L "$R/mnt/usb1" ] || rm "$R/mnt/usb1"; rm -rf "$R/mnt/usb1"; mkdir "$R/mnt/usb1"; }
taken() { mv "$R/mnt/usb1" "$R/was" && ln -s "$other" "$R/mnt/usb1"; }
tinst() { run --pkg-check "$PC" --to "$1" install "$X" "$2"; }
clear1() { [ -z "$(ls -A "$other")" ] && [ -z "$(ls -A "$R/was" 2>/dev/null)" ] && nostage && alone; }
[ "$(fsid "$R/mnt/usb1")" != "$(fsid "$to")" ] || fail "--to: both folders are on one file system: nothing would be judged"
fresh; : > "$log"; tinst "$to1" usb1
check "--to, the right one: installed, the drive opened and closed once" "$([ $rc = 0 ] && cmp -s "$X" "$R/mnt/usb1/PPSA00080/app.pkg" && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ] && echo ok)" "$out"
gone_before() { fresh; taken; : > "$log"; tinst "$to1" usb1; seen="$([ $rc = 1 ] && [ "$last" = "end target-gone" ] && clear1 && [ ! -s "$log" ] && echo ok)"; }
gone_before; check "--to, another drive there: 'end target-gone', it is not even opened" "$seen" "$out"
ARIEL_COPY_CTL=any-to gone_before
if [ -z "$seen" ] && [ -f "$other/PPSA00080/app.pkg" ]; then pass; else fail "control: with --to not compared the title is on the other drive"; echo "$out"; ctl_bad=1; fi; nctl=$((nctl + 1))
fresh; rmdir "$R/mnt/usb1"; tinst "$to1" usb1; check "--to, no drive there: 'end target-gone'" "$([ "$last" = "end target-gone" ] && echo ok)" "$out"
fresh; tinst 1:0 usb1; check "--to another mount: 'end target-gone', nothing written" "$([ "$last" = "end target-gone" ] && [ -z "$(ls -A "$R/mnt/usb1")" ] && echo ok)" "$out"
printf '#!/bin/sh\necho "$1 $2" >> "%s"\n[ $2 = end ] || { mv "%s/mnt/usb1" "%s/was"; ln -s "%s" "%s/mnt/usb1"; }\n' "$log" "$R" "$R" "$other" "$R" > "$T/usb-swap"; chmod 0755 "$T/usb-swap"
fresh; : > "$log"; "$bin" --root "$R" --usb-write "$T/usb-swap" --pkg-check "$PC" --to "$to1" install "$X" usb1 > "$T/out" 2>&1; last="$(tail -1 "$T/out")"
check "--to, the drive changed while it is opened: 'end target-gone', the window closed" "$([ "$last" = "end target-gone" ] && clear1 && [ "$(tr '\n' ' ' < "$log")" = "1 begin 1 end " ] && echo ok)" "$(cat "$T/out")"
for c in "" ",fail-sync,sync-every=2048"; do      # the drive that was held still takes the writes, and one that does not
    fresh; mkdir -p "$other/.copy-PPSA00080/sce_sys"; cp "$X" "$other/.copy-PPSA00080/app.pkg"; before="$(files "$other")"
    ARIEL_COPY_CTL="hold=1048576$c" setsid "$bin" --root "$R" --usb-write "$T/usb-write" --pkg-check "$PC" --to "$to1" install "$X" usb1 > "$T/out" 2>&1 & p=$!
    for i in $(seq 1 6000); do case "$(sed 's/.*) //' /proc/$p/stat 2>/dev/null)" in T* | Z* | "") break ;; esac; sleep 0.01; done
    there="$(ls -A "$R/mnt/usb1" | grep -cx .copy-PPSA00080)"; taken; ended
    check "--to, the drive changed in the middle${c:+, its writes failing}: 'end target-gone', the other as it was, nothing left on the first" \
        "$([ "$there" = 1 ] && [ "$last" = "end target-gone" ] && [ "$(files "$other")" = "$before" ] && [ ! -e "$other/PPSA00080" ] && [ -z "$(ls -A "$R/was")" ] && echo ok)" "$(cat "$T/out")"
done
fresh; tinst "0:$(fsid "$R/mnt/ext1")" usb2; check "--to and NTFS: read-only as ever" "$([ "$last" = "end read-only ntfs3" ] && echo ok)" "$out"
for o in 5 0:0 1:2x; do tinst $o usb1; check "--to $o is no drive: usage" "$([ $rc = 2 ] && echo ok)" "$out"; done
run --to "$to1" copy "$R/mnt/usb0/none" usb1; check "--to is install's alone: usage" "$([ $rc = 2 ] && echo ok)" "$out"
ARIEL_COPY_CTL=fail-dirsync tinst "$to1" usb1
check "the title's entry not known to be on the disk: no 'state closing'" "$([ $rc = 0 ] && ! grep -q "^state closing" "$T/out" && echo ok)" "$out"
fresh; rm -rf "$to"

# its rights, while it works
cp "$U/five.pkg" "$X"; hold 1048576; s="$(cat "/proc/$(checkers | head -1)/status")"; kill $p; ended
check "pkg-check has its own user, no capability, no new privileges, a system call filter" "$(grep -q "^Uid:.990.990.990.990" <<<"$s" && grep -q "^CapPrm:.0*$" <<<"$s" && grep -q "^CapBnd:.0*$" <<<"$s" && grep -q "^NoNewPrivs:.1" <<<"$s" && grep -q "^Seccomp:.2" <<<"$s" && echo ok)" "$s"
# and what its code may ask of the kernel, made to try (os/image/pkg-try.c). Here both have one user with no rights and the one that
# drives is the other's parent, which needs no right either; with root's given up: os/image/image-install-test.sh
mkfifo "$T/ask"; exec 7<>"$T/ask"; head -c 32 /dev/zero >&7; truncate -s 1M "$T/room"; chmod 0666 "$T/room"; cp "$PC" "$PT" "$T/"; chmod 0711 "$T"
low=(); [ "$(id -u)" != 0 ] || low=(setpriv --reuid 990 --regid 990 --clear-groups)
cat > "$T/drive" <<'EOF'
# drive <folder> <program...>: starts it as ariel_copy does, waits until it asks for its next request, and becomes pkg-try
t="$1"; shift
"$@" < "$t/ask" 7>&- 5>&- & p=$!
for i in $(seq 1 6000); do [ -s "$t/head" ] && [ "$(sed 's/.*) //; s/ .*//' /proc/$p/stat)" = S ] && break; sleep 0.01; done
exec "$t/pkg-try" calls $p >&5 7>&-
EOF
tried="$("${low[@]}" bash "$T/drive" "$T" "$T/pkg-check" five.pkg 5>&1 > "$T/head" 3< "$U/five.pkg" 4<> "$T/room")"; rc=$?
free="$("${low[@]}" bash "$T/drive" "$T" sleep 5 5>&1 > /dev/null 3>&-)"
exec 7>&-; [ $rc = 0 ] || tried="$tried (exit $rc)"
if grep -q "cannot be driven" <<<"$free"; then echo "copy_test: not judged here, no ptrace: pkg-check's system calls (os/image/image-install-test.sh does)"
else
    check "pkg-check, made to try: no file, process, socket or executable memory" "$([ -z "$tried" ] && echo ok)" "$tried"
    if [ "$(wc -l <<<"$free")" = 15 ]; then pass; else fail "control: a process without the filter fails the same check"; echo "$free"; ctl_bad=1; fi; nctl=$((nctl + 1))
fi

# a cancel and a kill in each phase: the look and the second look (a pkg-check that waits for "go" before it starts), the copy
cat > "$T/slow-check" <<EOF
#!/bin/sh
i=0
[ "\$1" != "\$SLOW_AT" ] || { echo \$\$ > "$T/slow"; while [ ! -e "$T/go" ] && [ \$i -lt 1200 ]; do i=\$((i + 1)); sleep 0.05; done; }
exec "$PC" "\$@"
EOF
chmod 0755 "$T/slow-check"
for phase in look copy second; do
    for sig in INT KILL; do
        rm -f "$T/slow" "$T/go"; CHECKER="$T/slow-check"
        case $phase in look) export SLOW_AT=x.pkg ;; copy) export SLOW_AT=none ;; second) export SLOW_AT=app.pkg ;; esac
        if [ $phase = copy ]; then hold 1048576 usb1
        else
            setsid "$bin" --root "$R" --usb-write "$T/usb-write" --pkg-check "$CHECKER" install "$X" usb1 > "$T/out" 2>&1 & p=$!
            for i in $(seq 1 6000); do [ -s "$T/slow" ] && break; sleep 0.01; done
        fi
        : > "$log"; kill -$sig $p; ended 2>/dev/null; left="$(find "$R" -name '.copy-*' ! -name .copy.lock | wc -l)"
        if [ $sig = INT ]; then
            check "package, SIGINT in the $phase: 'end cancelled', nothing left, the drive closed" "$([ "$last" = "end cancelled" ] && nostage && alone && [ ! -e "$R/mnt/usb1/PPSA00080" ] && { [ $phase = look ] || [ "$(cat "$log")" = "1 end" ]; } && echo ok)" "$(cat "$T/out" "$log")"
        else
            : > "$T/go"; q="$(cat "$T/slow" 2>/dev/null)"           # the one that waited starts now, with no one to answer to
            [ -z "$q" ] || for i in $(seq 1 1000); do [ -n "$(tr -d '\0' 2>/dev/null < /proc/$q/cmdline)" ] || break; sleep 0.02; done
            run sweep
            check "package, killed in the $phase ($left left): the sweep takes it all, no pkg-check stays" "$([ $rc = 0 ] && { [ $phase = look ] || [ "$left" -gt 0 ]; } && nostage && alone && [ ! -e "$R/mnt/usb1/PPSA00080" ] && { [ -z "$q" ] || [ -z "$(tr -d '\0' 2>/dev/null < /proc/$q/cmdline)" ]; } && echo ok)" "$out"
        fi
    done
done
unset CHECKER SLOW_AT
pinst "$X" usb1; check "control: the same package installs when it is let" "$([ $rc = 0 ] && cmp -s "$X" "$R/mnt/usb1/PPSA00080/app.pkg" && echo ok)" "$out"

# 14. delete-package (sdk/CONTRACT-package-installer.md section 5): the file goes, and it alone. --is as launcher/pkg_list.h reads it.
cat > "$T/isof.py" <<'EOF'
import ctypes, os, sys
b = ctypes.create_string_buffer(256)
for want in (0x4000, 0x1000):           # STATX_MNT_ID_UNIQUE, STATX_MNT_ID: ariel_copy's place_id; 332: statx on x86-64
    if not ctypes.CDLL(None).syscall(332, -100, os.path.dirname(sys.argv[1]).encode(), 0, want, b) and int.from_bytes(b[0:4], "little") & want:
        break
s = os.lstat(sys.argv[1])
print("%d:%d:%d:%d.%09d" % (int.from_bytes(b[144:152], "little"), 0 if sys.argv[2:] else s.st_ino, s.st_size, *divmod(s.st_mtime_ns, 10**9)))
EOF
isof() { python3 -I "$T/isof.py" "$@"; }
# its "end" says "held" while ariel_copy holds anything of the drive: a deleted file still open keeps the real remount busy
cat > "$T/usb-del" <<EOF
#!/bin/sh
held=""
for f in /proc/\$PPID/fd/*; do case "\$(readlink "\$f")" in "$R"/mnt/usb*) held=" held";; esac; done
echo "\$1 \$2\$held" >> "$log"
[ "\$2" = end ] || eval "\$AT_BEGIN"
EOF
chmod 0755 "$T/usb-del"
U1="$R/mnt/usb1"; rm -rf "$U1"; mkdir -p "$U1/sub"; G="$U1/a game.pkg"; opened="1 begin held 1 end "
fill() { rm -rf "$G"; echo "the package" > "$G"; echo "another one" > "$U1/b.pkg"; : > "$log"; }
del() { "$bin" --root "$R" --usb-write "$T/usb-del" --image-mount "$T/image-mount" --is "$@" > "$T/out" 2>&1; rc=$?; out="$(cat "$T/out")"; last="$(tail -1 "$T/out")"; }
asked() { del "$(isof "$1")" delete-package "$1"; }
logged() { [ "$(tr '\n' ' ' < "$log")" = "$1" ]; }
kept() { [ "$last" = "end $1" ] && [ -e "$G" ] && logged "${2-}"; }
control() { if [ -n "$2" ]; then pass; else fail "control: $1 (rc $rc, '$last')"; echo "$out" | tail -4; ctl_bad=1; fi; nctl=$((nctl + 1)); }

fill; asked "$G"
check "delete-package: the file alone, its lines, the drive opened and closed with nothing of it held" \
    "$([ $rc = 0 ] && [ ! -e "$G" ] && [ -f "$U1/b.pkg" ] && logged "$opened" && [ "$(tr '\n' '|' < "$T/out")" = "ariel-copy 1 delete-package - $G|total 12 1|state deleting|state closing|end ok 12 1|" ] && nostage && echo ok)" "$out$(cat "$log")"
fill; is="$(isof "$G" fat)"; del "$is" delete-package "$G"; check "an inode of 0 is not compared (FAT, exFAT)" "$([ $rc = 0 ] && [ ! -e "$G" ] && echo ok)" "$is: $out"
for f in "$U1/B.PKG" "$U1/c.ExFat" "$R/data/pkg/d.pkg" "$R/mnt/usb3/e.exfat"; do
    echo x > "$f"; : > "$log"; asked "$f"
    check "deleted: ${f#"$R"}" "$([ $rc = 0 ] && [ ! -e "$f" ] && { [ "$(wc -l < "$log")" = 2 ] || { [ ! -s "$log" ] && [ "${f%/*}" = "$R/data/pkg" ]; }; } && echo ok)" "$out"
done
echo x > "$R/data/pkg/d.pkg"; is="$(isof "$R/data/pkg/d.pkg")"; (cd "$R" && "$bin" --root . --is "$is" delete-package ./data/pkg/d.pkg > "$T/out" 2>&1)
check "the root as it was given" "$([ ! -e "$R/data/pkg/d.pkg" ] && echo ok)" "$(cat "$T/out")"

# another file of that name: told apart by its inode, its size or its time alone
other_ino() { mv "$G" "$G.was"; echo "the pakcage" > "$G"; touch -r "$G.was" "$G"; }
other_size() { cp -p "$G" "$T/was"; echo more >> "$G"; touch -r "$T/was" "$G"; }
other_time() { touch -d "2001-01-01" "$G"; }
export G T; export -f other_ino other_size other_time
for how in other_ino other_size other_time; do
    fill; is="$(isof "$G")"; $how; del "$is" delete-package "$G"
    check "another file ($how): 'end changed', it stays, the drive not opened" "$(kept changed && echo ok)" "$out"
    fill; is="$(isof "$G")"; AT_BEGIN="bash -c $how" del "$is" delete-package "$G"
    check "the same as the drive is opened ($how): 'end changed', it stays, the drive closed" "$(kept changed "$opened" && echo ok)" "$out$(cat "$log")"
    fill; is="$(isof "$G")"; $how; ARIEL_COPY_CTL=any-is del "$is" delete-package "$G"
    control "--is not compared, and the other file stays" "$([ $rc = 0 ] && [ ! -e "$G" ] && echo ok)"
    fill; is="$(isof "$G")"; ARIEL_COPY_CTL=any-is AT_BEGIN="bash -c $how" del "$is" delete-package "$G"
    control "--is not compared again, and the other file stays" "$([ $rc = 0 ] && [ ! -e "$G" ] && echo ok)"
done
rm -f "$G.was"; export -n G T
fill; is="$(isof "$G")"; rm "$G"; del "$is" delete-package "$G"; check "no such file: 'end changed'" "$([ "$last" = "end changed" ] && [ ! -s "$log" ] && echo ok)" "$out"
fill; is="$(isof "$G")"; AT_BEGIN="rm '$G'" del "$is" delete-package "$G"; check "gone as the drive is opened: 'end changed', closed" "$([ "$last" = "end changed" ] && logged "$opened" && echo ok)" "$out"

# the drive pulled, or another there
fill; is="$(isof "$G")"; del "1:${is#*:}" delete-package "$G"; check "its folder on another mount: 'end source-gone', not opened" "$(kept source-gone && echo ok)" "$out"
ARIEL_COPY_CTL=any-is del "1:${is#*:}" delete-package "$G"; control "the mount not compared, and it stays" "$([ $rc = 0 ] && [ ! -e "$G" ] && echo ok)"
fill; is="$(isof "$G")"; mv "$U1" "$R/was"; del "$is" delete-package "$G"; check "no such drive: 'end source-gone'" "$([ "$last" = "end source-gone" ] && [ -f "$R/was/a game.pkg" ] && [ ! -s "$log" ] && echo ok)" "$out"
ln -s ../was "$U1"; del "$is" delete-package "$G"; check "the source's folder a link: 'end source-gone'" "$(kept source-gone && echo ok)" "$out"; rm "$U1"; mv "$R/was" "$U1"
fill; is="$(isof "$G")"; AT_BEGIN="mv '$U1' '$R/was'" del "$is" delete-package "$G"
check "pulled as it is opened: 'end source-gone', nothing deleted by the folder held" "$([ "$last" = "end source-gone" ] && [ -f "$R/was/a game.pkg" ] && echo ok)" "$out"; mv "$R/was" "$U1"

# not a source's file: refused by the path, the file whole; the same file in its place goes (the control)
usage() { [ $rc != 0 ] && [[ "$last" = "end usage "* ]] && [ ! -s "$log" ]; }
fill; mkdir -p "$R/data/pkg/sub" "$R/mnt/usb8" "$R/mnt/ext1"
for f in "$U1/sub/in.pkg" "$U1/sub/../a game.pkg" "$U1/./a game.pkg" "$U1//a game.pkg" "$R/mnt/usb0/../usb1/a game.pkg" "$U1/note.txt" "$U1/pkg" "$U1/.hid.pkg" "$U1/x.pkg.d" \
    "$R/data/x.pkg" "$R/data/pkg/sub/x.pkg" "$R/user/app/x.pkg" "$R/mnt/ext1/x.pkg" "$R/mnt/usb8/x.pkg" "$R/x.pkg" "$T/x.pkg"; do
    [ -e "$f" ] || echo x > "$f"; asked "$f"
    check "not a source's file, ${f#"$R"}: 'end usage'" "$(usage && [ $rc = 2 ] && [ -e "$f" ] && echo ok)" "$out"
done
rm -rf "$R/mnt/usb8" "$R/data/x.pkg" "$R/data/pkg/sub" "$A/x.pkg" "$R/mnt/ext1/x.pkg" "$R/x.pkg" "$U1"/{note.txt,pkg,.hid.pkg,x.pkg.d}
asked "$G"; control "a file in its place is refused too" "$(! usage && [ ! -e "$G" ] && echo ok)"
ln -s "b.pkg" "$U1/l.pkg"; mkdir "$U1/d.pkg"; mkfifo "$U1/p.pkg"
for f in l d p; do
    : > "$log"; asked "$U1/$f.pkg"; check "a link, a folder, a pipe ($f.pkg): 'end changed', not opened" "$([ "$last" = "end changed" ] && [ ! -s "$log" ] && { [ -L "$U1/$f.pkg" ] || [ -e "$U1/$f.pkg" ]; } && [ -f "$U1/b.pkg" ] && echo ok)" "$out"
done
ARIEL_COPY_CTL=any-kind asked "$U1/l.pkg"; control "a link taken, and it stays" "$([ ! -L "$U1/l.pkg" ] && [ -f "$U1/b.pkg" ] && echo ok)"; rm -rf "$U1"/{l,d,p}.pkg
fill; is="$(isof "$G")"
for o in "" "--is 5" "--is 0:${is#*:}" "--is ${is}x" "--at 1:0 --is $is" "--with-nested 0 --is $is" "--to 1:0 --is $is"; do
    run $o delete-package "$G"; check "delete-package with '${o%%:*}': 'end usage'" "$(usage && [ -f "$G" ] && echo ok)" "$out"
done
run --is "$is" delete "$G"; check "--is is delete-package's alone" "$(usage && [ -f "$G" ] && echo ok)" "$out"

# an install's --is: compared before a byte is read, a disk image's again once mounted; the same file is installed
P="$R/mnt/usb1/asked.pkg"; Q="$R/mnt/usb1/asked.exfat"; image "$Q" PPSA00090; cp "$U/five.pkg" "$P"
none() { nostage && unmounted && [ ! -e "$A/PPSA00080" ] && [ ! -e "$A/PPSA00090" ] && ! grep -q "^state" "$T/out"; }
asks() { : > "$IMLOG"; run --ext1-write "$T/ext1-write12" --image-mount "$T/image-mount" --pkg-check "$PC" --is "$1" install "$2" console; }
export G T
for f in "$P" "$Q"; do
    k="${f##*.}"; G="$f"; [ $k = pkg ] && D="$A/PPSA00080" || D="$A/PPSA00090"
    for how in other_ino other_size other_time; do
        cp -p "$G" "$T/kept"; is="$(isof "$G")"; ( other_ino() { cp -p "$G" "$G.new"; mv "$G.new" "$G"; }; $how )
        asks "$is" "$G"; check "install of a .$k, another file ($how): 'end changed', never mounted" "$([ $rc = 1 ] && [ "$last" = "end changed" ] && [ ! -s "$IMLOG" ] && none && echo ok)" "$out"
        ARIEL_COPY_CTL=any-is asks "$is" "$G"; control "--is not compared, and the other .$k is not installed ($how)" "$([ "$last" != "end changed" ] && echo ok)"
        rm -rf "$D"; cp -p "$T/kept" "$G"
    done
    is="$(isof "$G")"; mv "$G" "$T/kept"; asks "$is" "$G"; check "install of a .$k that is gone: 'end changed'" "$([ "$last" = "end changed" ] && none && echo ok)" "$out"
    asks "1:${is#*:}" "$G"; check "gone, and another drive there: 'end source-gone'" "$([ "$last" = "end source-gone" ] && none && echo ok)" "$out"; mv "$T/kept" "$G"
    is="$(isof "$G")"; asks "1:${is#*:}" "$G"; check "install of a .$k, another drive there: 'end source-gone'" "$([ "$last" = "end source-gone" ] && [ ! -s "$IMLOG" ] && none && echo ok)" "$out"
    asks "$(isof "$G" fat)" "$G"; check "install of a .$k: an inode of 0 is not compared" "$([ $rc = 0 ] && [ -d "$D" ] && echo ok)" "$out"; rm -rf "$D"
    asks "$is" "$G"; check "install of a .$k: the file asked for is installed" "$([ $rc = 0 ] && [ -d "$D" ] && nostage && echo ok)" "$out"; rm -rf "$D"
done
is="$(isof "$Q")"; IM_AFTER="touch -d 2001-01-01 '$Q'"; export IM_AFTER
asks "$is" "$Q"; check "a disk image swapped as it is mounted: 'end changed'" "$([ "$last" = "end changed" ] && none && echo ok)" "$out"
touch -d "@$(echo "$is" | cut -d: -f4)" "$Q"; ARIEL_COPY_CTL=one-is asks "$is" "$Q"; control "not compared once mounted, and it is not installed" "$([ $rc = 0 ] && [ -d "$A/PPSA00090" ] && echo ok)"
export -n G T IM_AFTER; unset IM_AFTER; rm -rf "$A/PPSA00090" "$P" "$Q" "$Q.d" "$T/kept"; G="$U1/a game.pkg"; fill

# another run; NTFS; a device that takes no writes
exec 8> "$A/.copy.lock"; flock -n 8; asked "$G"; check "another run works: 'end busy'" "$(kept busy && echo ok)" "$out"
exec 8>&-; asked "$G"; control "the lock free, and it is busy" "$([ $rc = 0 ] && [ ! -e "$G" ] && echo ok)"
N="$R/mnt/usb2/n.pkg"; echo x > "$N"; : > "$log"; asked "$N"; check "NTFS: 'end read-only ntfs3', never opened" "$([ "$last" = "end read-only ntfs3" ] && [ -f "$N" ] && [ ! -s "$log" ] && echo ok)" "$out"
ARIEL_COPY_CTL=any-type asked "$N"; control "NTFS not looked at, and it stays" "$([ ! -e "$N" ] && echo ok)"
fill; ARIEL_COPY_CTL=ro-device asked "$G"; check "a read-only drive: 'end read-only exfat', never opened" "$(kept "read-only exfat" && echo ok)" "$out"
ARIEL_COPY_CTL=ro-device,any-type asked "$G"; control "its device not looked at, and it stays" "$([ ! -e "$G" ] && echo ok)"

# the drive refuses to open, and to close
fill; is="$(isof "$G")"; echo begin > "$T/refuse"; rrun --is "$is" delete-package "$G"
check "a refused begin: nothing deleted, its reason" "$([ "$last" = "end io 0 usb-write 1 begin: exit 1" ] && grep -qx "why usb-write: begin refused here" "$T/out" && ! grep -q ^state "$T/out" && [ -f "$G" ] && echo ok)" "$out"
echo end > "$T/refuse"; rrun --is "$is" delete-package "$G"
check "a refused end: the file gone and said so, the drive not closed" "$([ $rc = 1 ] && [ "$last" = "end io 0 usb-write end: exit 1" ] && grep -qx "state closing" "$T/out" && grep -qx "why usb-write: end refused here" "$T/out" && [ ! -e "$G" ] && echo ok)" "$out"
fill; ARIEL_COPY_CTL=fail-gone asked "$G"; check "gone, and not known to be on the disk: 'end io 5 fsync', no 'state closing'" "$([[ "$last" = "end io 5 fsync "* ]] && ! grep -q "^state closing" "$T/out" && [ ! -e "$G" ] && logged "$opened" && echo ok)" "$out"

# cut between begin and end: the file is whole or gone, a sweep has nothing to do, and the next run opens and closes as ever
for at in kill-open kill-gone; do
    fill; ARIEL_COPY_CTL=$at asked "$G" 2>/dev/null; was="$([ -e "$G" ] && echo whole || echo gone)"; cut="$(cat "$log")"; before="$(cd "$R" && find mnt data | sort)"
    run sweep; swept="$out"
    check "$at, then the sweep: the file $was, nothing else touched" "$([ "$cut" = "1 begin held" ] && [ $was = "$([ $at = kill-open ] && echo whole || echo gone)" ] && ! grep -q "^swept" <<<"$swept" && [ $rc = 0 ] && [ "$(cd "$R" && find mnt data | sort)" = "$before" ] && [ -f "$U1/b.pkg" ] && nostage && echo ok)" "$cut / $swept"
    : > "$log"; asked "$U1/b.pkg"; check "$at: the next deletion goes" "$([ $rc = 0 ] && logged "$opened" && echo ok)" "$out"
done
fill; is="$(isof "$G")"; usb_int --is "$is" delete-package "$G"
check "Ctrl-C while the drive is opened: 'end cancelled', the file whole, the drive closed" "$([ "$last" = "end cancelled" ] && [ -f "$G" ] && logged "1 begin 1 begin done 1 end 1 end done " && echo ok)" "$(cat "$T/out" "$log")"

# an install that was killed left its image mounted: unmounted before the drive is opened
for c in "" keep-image; do
    fill; mkdir -p "$IM/install-app0"; : > "$IMLOG"; AT_BEGIN="[ ! -e '$IM/install-app0' ] || echo mounted >> '$log'" ARIEL_COPY_CTL=$c asked "$G"
    if [ -z "$c" ]; then check "a killed install's mount: taken away first" "$([ $rc = 0 ] && [ ! -e "$G" ] && unmounted && [ "$(cat "$IMLOG")" = "-u install" ] && logged "$opened" && echo ok)" "$out$(cat "$log")"
    else control "it is left there, and not seen" "$(! unmounted && grep -q mounted "$log" && echo ok)"; fi
done
rm -rf "$IM/install-app0" "$U1"; mkdir "$U1"

# The words launcher/copy_run.h copy_window_of looks for are still the image's usb-write's: a refusal worded anew would
# lose its reason on the screen.
uw="$here/../os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/usb-write"
for w in "a copy is already open" "a copy is being opened" "is marked dirty" "the drive is gone" "dirty mark is still set" "boot sector could not be read"; do
    check "usb-write and copy_run.h share the words '$w'" "$(grep -v '^#' "$uw" | grep -qF "$w" && grep -qF "\"$w\"" "$here/launcher/copy_run.h" && echo ok)"
done

ew="$here/../os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/ext1-write"
check "ext1-write and copy_run.h share the words 'an earlier end failed'" \
    "$(grep -v '^#' "$ew" | grep -qF "an earlier end failed" && grep -qF '"an earlier end failed"' "$here/launcher/copy_run.h" && echo ok)"
check "ext1-write and copy_run.h share the words 'has a log to replay'" \
    "$(grep -v '^#' "$ew" | grep -qF "has a log to replay" && grep -qF '"has a log to replay"' "$here/launcher/copy_run.h" && echo ok)"

echo "copy_test: $n passed, $bad failed ($nctl controls$([ $ctl_bad = 0 ] && echo ', each seen'))"
[ "$bad" = 0 ]
