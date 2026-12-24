#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The bring-up's live layout (usr/lib/arielos/live-layout, sdk/PROPOSAL-ssd-install.md point 1,
# step 2) on fake trees, offline. Run by `os/build.sh selftest` (check 13c) in the builder, as
# os/image/wgp-check-test.sh is; QEMU (os/image/qemu-test.sh, judgements 2 and 24) judges the
# real tools on one disk size, a cut first boot and an old disk; this test judges the size rule
# over many disk sizes and the paths QEMU does not reach.
#
#   live-layout-test.sh [SCRIPT_DIR]   (default: the rootfs overlay's usr/lib/arielos)
#
# The plan (layout_plan DISK_SECTORS P2_FIRST): ARIEL-DATA 1/16 of the disk aligned down to 1 MiB,
# at least 256 MiB, at most 4 GiB, never past the disk; ARIEL-GAMES from its end to the GPT's
# last usable sector (disk - 34), none when less than 64 MiB is left.
# The step (live_layout) with fakes in PATH that append one line per call to a calls file
# (sfdisk with its arguments and its stdin script, blockdev, e2fsck, resize2fs, mkfs.exfat, mount,
# umount), a fake /sys/class/block tree that sfdisk's fake updates as the kernel would after a
# re-read, and the bring-up's mark / find_label as shell functions. Cases:
#   fresh     8 GiB disk: relocate, -N 2 to 512 MiB, --append ARIEL-GAMES (basic data type, the
#             name), re-read, e2fsck, resize2fs, mkfs.exfat sda3, then the marker: in that order;
#             grow ok; no games-unready
#   resumed   the table already the plan's (a boot cut after it): no sfdisk call; e2fsck, resize2fs,
#             mkfs.exfat, marker; grow ok
#   cut       the switch layout-test-cut: the table written, then "b" to sysrq, nothing after (no
#             e2fsck, no mkfs, no marker)
#   older     ARIEL-DATA larger than the plan (grown to the end by an older system): no call at
#             all, no marker, grow ok naming the older layout
#   foreign   a partition 3 at another start: grow FAIL, no call, no mkfs, games-unready
#   small     2 MiB after ARIEL-DATA: -N 2 only (no --append), no mkfs, marker "none"
#   noesp     the ESP does not mount: grow FAIL, games-unready, no marker
#   kept      the table the plan's and ARIEL-GAMES already exFAT with its label, ARIEL/grown lost:
#             no mkfs, the marker says "kept" (a laid-out disk never loses its titles)
#   foreigntype  a partition 3 at the planned start but of another GPT type: grow FAIL, no call
#   renamed   as kept, but the exFAT's label is GAMES (renamed on a PC): grow FAIL, no mkfs
#   ntfs      as kept, but partition 3 holds NTFS: grow FAIL, no mkfs (only an empty one is made)
#   nested    as kept, but partition 3 holds only a partition table (wipefs lists it, blkid no TYPE)
#   twofs     as kept, but two file systems' signatures (blkid: ambivalent, no TYPE): refused
#   wipefsfail  as kept, wipefs fails with an empty list: refused
#   p13       a first boot on a disk with a partition 13 too: partition 3 found by number, made
#   fsck1     e2fsck exits 1 (errors corrected: a journal replayed after an unclean stop): goes on
#   fsck4     e2fsck exits 4: grow FAIL, no resize, no format, no marker
# Controls, each a copy of live-layout with one change its case must FAIL on: the 4 GiB cap
# removed (plan 128 GiB); the 256 MiB floor removed (plan 2 GB); the cut switch ignored
# (cut); the never-shrink guard removed (older); the foreign partition guard removed (foreign);
# the marker written before the format (fresh); the "already exFAT" check ignored (kept); the
# type check removed (foreigntype); e2fsck's 1 taken as a failure (fsck1); any file system
# formatted (renamed); blkid's TYPE taken as the emptiness test (nested); wipefs's exit code
# ignored (wipefsfail); partition 3 found by another number, as a name glob would (p13); sfdisk's
# --wipe-partitions always dropped (fresh).
set -u
dir="${1:-$(cd "$(dirname "$0")/.." && pwd)/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos}"
SH="${ARIEL_SH:-sh}"
echo "live-layout-test: shell '$SH'"
bad=0
pass() { echo "PASS $*"; }
fail() { echo "FAIL $*"; bad=$((bad + 1)); }
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
MIB=2048
P2=$((257 * MIB))   # the image's ARIEL-DATA starts after 1 MiB + the 256 MiB ESP

plan() {   # $1 script, $2 disk sectors -> the plan's line
    $SH -c '. "$1"; layout_plan "$2" "$3"' plan "$1" "$2" "$P2"
}
judge_plan() {   # $1 script, $2 name, $3 disk sectors, $4 expected p2 MiB, $5 expected p3 (yes/no)
    local out want p3
    out="$(plan "$1" "$3")"
    want="p2_size=$(($4 * MIB))"
    if [ "$5" = yes ]; then p3=" p3_first=$((P2 + $4 * MIB)) p3_last=$(($3 - 34))"
    else p3=" p3_first=0 p3_last=0"; fi
    [ "$out" = "$want$p3" ]
}
ll="$dir/live-layout"
# name, disk sectors, ARIEL-DATA MiB, ARIEL-GAMES
cases=(
    "image-sized $(( (514 * MIB) + 34 )) 256 no"
    "1-GB $((1000 * 1000 * 1000 / 512)) 256 yes"
    "2-GB $((1900 * MIB)) 256 yes"
    "4-GiB $((4096 * MIB)) 256 yes"
    "8-GiB $((8192 * MIB)) 512 yes"
    "8-GB $((8000 * 1000 * 1000 / 512)) 476 yes"
    "64-GiB $((65536 * MIB)) 4096 yes"
    "128-GiB $((131072 * MIB)) 4096 yes"
    "2-TB $((2000 * 1000 * 1000 * 1000 / 512)) 4096 yes"
    "small $(( (257 + 256 + 63) * MIB + 34 )) 256 no"
    "edge-64 $(( (257 + 256 + 64) * MIB + 34 )) 256 yes"
)
for c in "${cases[@]}"; do
    set -- $c
    if judge_plan "$ll" "$1" "$2" "$3" "$4"; then pass "plan $1 ($2 sectors): ARIEL-DATA $3 MiB, ARIEL-GAMES $4"
    else fail "plan $1 ($2 sectors): '$(plan "$ll" "$2")', expected ARIEL-DATA $3 MiB, ARIEL-GAMES $4"; fi
done

# The fakes: commands in $work/bin, each one line in $CALLS; sfdisk updates the fake sysfs.
mkdir -p "$work/bin"
for c in blockdev e2fsck resize2fs mkfs.exfat umount sync; do
    printf '#!/bin/sh\necho "%s $*" >> "$CALLS"\n' "$c" > "$work/bin/$c"
done
# e2fsck answers the case's E2FSCK_RC (default 0): 1 = errors corrected (a journal replayed)
printf '#!/bin/sh\necho "e2fsck $*" >> "$CALLS"\nexit "${E2FSCK_RC:-0}"\n' > "$work/bin/e2fsck"
cat > "$work/bin/mount" <<'EOF'
#!/bin/sh
echo "mount $*" >> "$CALLS"
[ -f "$CASE/esp-fails" ] && exit 32
exit 0
EOF
cat > "$work/bin/sfdisk" <<'EOF'
#!/bin/sh
# --relocate gpt-bak-std DISK | --no-tell-kernel -N N DISK (stdin ", SIZE") |
# --no-tell-kernel --append DISK (stdin "start=S, size=Z, type=T, name=N") |
# --no-tell-kernel --disk-id DISK G | --no-tell-kernel --part-uuid DISK N G (no stdin; recorded as
# "sfdisk-guid", so a sequence shows them apart)
case "$*" in
    *--disk-id*|*--part-uuid*) echo "sfdisk-guid $*" >> "$CALLS"; exit 0 ;;
esac
in=""
case "$*" in *--relocate*) ;; *) in="$(cat)" ;; esac
echo "sfdisk $* <$in>" >> "$CALLS"
case "$*" in
    *-N*) z="$(echo "$in" | sed -n 's/^, *\([0-9]*\)$/\1/p')"; echo "$z" > "$LL_SYS/sda2/size" ;;
    *--append*)
        s="$(echo "$in" | sed -n 's/^start=\([0-9]*\),.*/\1/p')"
        z="$(echo "$in" | sed -n 's/.* size=\([0-9]*\),.*/\1/p')"
        mkdir -p "$LL_SYS/sda/sda3" "$LL_SYS/sda3"; echo "$s" > "$LL_SYS/sda3/start"; echo "$z" > "$LL_SYS/sda3/size"
        echo 3 > "$LL_SYS/sda/sda3/partition"; : > "$LL_SYS/sda3/wipefs"
        t="$(echo "$in" | sed -n 's/.* type=\([^,]*\),.*/\1/p' | tr 'A-F' 'a-f')"
        echo "PART_ENTRY_TYPE=$t" > "$LL_SYS/sda3/blkid" ;;
esac
exit 0
EOF
# blkid -p -o export DEV: the case's answer for DEV ($LL_SYS/<name>/blkid); not a call in CALLS
cat > "$work/bin/blkid" <<'EOF'
#!/bin/sh
for a; do d="$a"; done
cat "$LL_SYS/${d##*/}/blkid" 2>/dev/null
exit 0
EOF
# wipefs --no-act ... DEV: the case's signatures for DEV ($LL_SYS/<name>/wipefs, one per line) and
# its exit code ($LL_SYS/<name>/wipefs-rc, default 0); not a call in CALLS (it writes nothing)
cat > "$work/bin/wipefs" <<'EOF'
#!/bin/sh
for a; do d="$a"; done
case "$*" in *--no-act*) ;; *) echo "wipefs without --no-act: $*" >> "$CALLS"; exit 1 ;; esac
cat "$LL_SYS/${d##*/}/wipefs" 2>/dev/null
exit "$(cat "$LL_SYS/${d##*/}/wipefs-rc" 2>/dev/null || echo 0)"
EOF
chmod +x "$work/bin"/*

# run_case SCRIPT NAME DISK P2SIZE [P3START P3SIZE]: a fresh tree, live_layout sourced and run.
run_case() {
    local s="$1" name="$2" disk="$3" p2size="$4"
    CASE="$work/$name"; rm -rf "$CASE"; mkdir -p "$CASE/sys/sda/sda2" "$CASE/sys/sda2" "$CASE/sys/sda1" "$CASE/run" "$CASE/esp"
    echo 1 > "$CASE/sys/sda1/partition"
    echo "$disk" > "$CASE/sys/sda/size"
    echo "$P2" > "$CASE/sys/sda2/start"; echo "$p2size" > "$CASE/sys/sda2/size"
    if [ $# -ge 6 ]; then
        mkdir -p "$CASE/sys/sda/sda3" "$CASE/sys/sda3"; echo "$5" > "$CASE/sys/sda3/start"; echo "$6" > "$CASE/sys/sda3/size"
        echo 3 > "$CASE/sys/sda/sda3/partition"
        echo "PART_ENTRY_TYPE=${P3TYPE:-ebd0a0a2-b9e5-4433-87c0-68b6b72699c7}" > "$CASE/sys/sda3/blkid"
        # P3FS="TYPE LABEL": the file system blkid finds in partition 3 (none when unset), also in
        # wipefs's list; P3SIGS: more signatures only wipefs lists (blkid names no TYPE for them);
        # WIPEFS_RC: wipefs's exit code
        : > "$CASE/sys/sda3/wipefs"
        [ -n "${P3FS:-}" ] && printf 'TYPE=%s\nLABEL=%s\n' "${P3FS%% *}" "${P3FS#* }" >> "$CASE/sys/sda3/blkid" &&
            echo "${P3FS%% *}" >> "$CASE/sys/sda3/wipefs"
        for g in ${P3SIGS:-}; do echo "$g" >> "$CASE/sys/sda3/wipefs"; done
        [ -n "${WIPEFS_RC:-}" ] && echo "$WIPEFS_RC" > "$CASE/sys/sda3/wipefs-rc"
    fi
    # P13=START: a partition 13 at START (its name ends in 3; partition 3 is found by number)
    if [ -n "${P13:-}" ]; then
        mkdir -p "$CASE/sys/sda/sda13" "$CASE/sys/sda13"; echo 13 > "$CASE/sys/sda/sda13/partition"
        echo "$P13" > "$CASE/sys/sda13/start"; echo $((100 * MIB)) > "$CASE/sys/sda13/size"
        echo "PART_ENTRY_TYPE=0fc63daf-8483-4772-8e79-3d69d8477de4" > "$CASE/sys/sda13/blkid"
    fi
    : > "$CASE/calls"
    [ "${CUT:-0}" = 1 ] && : > "$CASE/run/layout-test-cut"
    [ "${ESP_FAILS:-0}" = 1 ] && : > "$CASE/esp-fails"
    CASE="$CASE" CALLS="$CASE/calls" LL_SYS="$CASE/sys" LL_RUN="$CASE/run" LL_SYSRQ="$CASE/sysrq" \
        PATH="$work/bin:$PATH" ESP="$CASE/esp" LOG="$CASE/log" \
        $SH -c '
        mark() { echo "ARIEL-INIT: $*" >> "$CASE/marks"; }
        find_label() { echo "$*" >> "$CASE/find_label"; echo /dev/sda2; }
        sleep() { echo "sleep (the restart)" >> "$CALLS"; exit 0; }
        disk=/dev/sda; data_dev=/dev/sda2; partnum=2; esp_dev=/dev/sda1; DATA_LABEL=ARIEL-DATA
        . "$1"
        live_layout; echo "return $?" >> "$CASE/marks"' case "$s" > "$CASE/out" 2>&1
}
calls() { cut -d' ' -f1 "$CASE/calls" | tr '\n' ' '; }
G="sfdisk sfdisk-guid sfdisk-guid sfdisk-guid "   # the relocate and ll_new_guids, before any table change
guids_ok() {   # the three GUID calls: the disk, the ESP (1), ARIEL-DATA (2), each a distinct UUID
    local a b c
    a="$(sed -n 's|^sfdisk-guid --no-tell-kernel --disk-id /dev/sda \([0-9a-f-]\{36\}\)$|\1|p' "$CASE/calls")"
    b="$(sed -n 's|^sfdisk-guid --no-tell-kernel --part-uuid /dev/sda 1 \([0-9a-f-]\{36\}\)$|\1|p' "$CASE/calls")"
    c="$(sed -n 's|^sfdisk-guid --no-tell-kernel --part-uuid /dev/sda 2 \([0-9a-f-]\{36\}\)$|\1|p' "$CASE/calls")"
    [ -n "$a" ] && [ -n "$b" ] && [ -n "$c" ] && [ "$a" != "$b" ] && [ "$b" != "$c" ] && [ "$a" != "$c" ]
}

D8=$((8192 * MIB))
case_fresh() {   # $1 script
    run_case "$1" fresh "$D8" $((256 * MIB))
    local seq; seq="$(calls)"
    [ "$seq" = "${G}sfdisk sfdisk blockdev e2fsck resize2fs mkfs.exfat mount sync umount " ] && guids_ok &&
    grep -qx "ARIEL-DATA --disk sda" "$CASE/find_label" &&
    grep -q "^sfdisk --relocate gpt-bak-std /dev/sda" "$CASE/calls" &&
    grep -q "^sfdisk --no-tell-kernel -N 2 /dev/sda <, $((512 * MIB))>" "$CASE/calls" &&
    grep -q "^sfdisk --no-tell-kernel --wipe-partitions always --append /dev/sda <start=$((P2 + 512 * MIB)), size=$((D8 - 34 - P2 - 512 * MIB + 1)), type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name=ARIEL-GAMES>" "$CASE/calls" &&
    grep -q "^mkfs.exfat -L ARIEL-GAMES /dev/sda3" "$CASE/calls" &&
    grep -q "^live layout .*: ARIEL-DATA $((256 * MIB)) -> $((512 * MIB)) sectors, ARIEL-GAMES /dev/sda3 " "$CASE/esp/ARIEL/grown" 2>/dev/null &&
    grep -q "^ARIEL-INIT: grow ok /dev/sda2: $((256 * MIB)) -> $((512 * MIB)) sectors, ARIEL-GAMES /dev/sda3" "$CASE/marks" &&
    grep -qx "return 0" "$CASE/marks" && [ ! -e "$CASE/run/games-unready" ]
}
case_resumed() {
    run_case "$1" resumed "$D8" $((512 * MIB)) $((P2 + 512 * MIB)) $((D8 - 34 - P2 - 512 * MIB + 1))
    [ "$(calls)" = "${G}blockdev e2fsck resize2fs mkfs.exfat mount sync umount " ] && guids_ok &&
    [ -f "$CASE/esp/ARIEL/grown" ] && grep -q "^ARIEL-INIT: grow ok " "$CASE/marks" && grep -qx "return 0" "$CASE/marks"
}
case_cut() {
    CUT=1 run_case "$1" cut "$D8" $((256 * MIB))
    [ "$(calls)" = "${G}sfdisk sfdisk blockdev sync sleep " ] &&
    [ "$(cat "$CASE/sysrq" 2>/dev/null)" = b ] && [ ! -e "$CASE/esp/ARIEL/grown" ] &&
    grep -q "^ARIEL-INIT: grow test: ARIEL/layout-test-cut" "$CASE/marks"
}
case_older() {
    run_case "$1" older "$D8" $((D8 - 34 - P2 + 1))
    [ ! -s "$CASE/calls" ] && [ ! -e "$CASE/esp/ARIEL/grown" ] &&
    grep -q "^ARIEL-INIT: grow ok /dev/sda2: [0-9]* sectors, larger than the live layout's $((512 * MIB)) (an older layout): left as it is" "$CASE/marks"
}
case_foreign() {
    run_case "$1" foreign "$D8" $((256 * MIB)) $((P2 + 300 * MIB)) $((100 * MIB))
    [ ! -s "$CASE/calls" ] && [ -e "$CASE/run/games-unready" ] && [ ! -e "$CASE/esp/ARIEL/grown" ] &&
    grep -q "^ARIEL-INIT: grow FAIL /dev/sda: partition sda3 is not the live layout's" "$CASE/marks" &&
    grep -qx "return 1" "$CASE/marks"
}
case_small() {
    local d=$(( (257 + 256 + 2) * MIB + 34 ))
    run_case "$1" small "$d" $((200 * MIB))
    [ "$(calls)" = "${G}sfdisk blockdev e2fsck resize2fs mount sync umount " ] &&
    grep -q "^live layout .*, none (only 2 MiB after ARIEL-DATA)" "$CASE/esp/ARIEL/grown" 2>/dev/null &&
    grep -q "^ARIEL-INIT: grow ok .*none (only 2 MiB after ARIEL-DATA)" "$CASE/marks"
}
case_noesp() {
    ESP_FAILS=1 run_case "$1" noesp "$D8" $((512 * MIB)) $((P2 + 512 * MIB)) $((D8 - 34 - P2 - 512 * MIB + 1))
    [ -e "$CASE/run/games-unready" ] && [ ! -e "$CASE/esp/ARIEL/grown" ] &&
    grep -q "^ARIEL-INIT: grow FAIL .*ARIEL/grown not written" "$CASE/marks" && grep -qx "return 1" "$CASE/marks"
}
case_kept() {   # a laid-out disk whose ARIEL/grown was lost: ARIEL-GAMES kept, not formatted
    P3FS='exfat ARIEL-GAMES' run_case "$1" kept "$D8" $((512 * MIB)) $((P2 + 512 * MIB)) $((D8 - 34 - P2 - 512 * MIB + 1))
    [ "$(calls)" = "${G}blockdev e2fsck resize2fs mount sync umount " ] &&
    grep -q "^live layout .*, ARIEL-GAMES /dev/sda3 [0-9]* sectors exFAT (kept: already formatted)" "$CASE/esp/ARIEL/grown" 2>/dev/null &&
    grep -q "^ARIEL-INIT: grow ok .*(kept: already formatted)" "$CASE/marks" && grep -qx "return 0" "$CASE/marks"
}
case_foreigntype() {   # partition 3 at the planned start, but of the Linux data type
    P3TYPE=0fc63daf-8483-4772-8e79-3d69d8477de4 run_case "$1" foreigntype "$D8" $((256 * MIB)) $((P2 + 512 * MIB)) $((100 * MIB))
    [ ! -s "$CASE/calls" ] && [ -e "$CASE/run/games-unready" ] && [ ! -e "$CASE/esp/ARIEL/grown" ] &&
    grep -q "^ARIEL-INIT: grow FAIL /dev/sda: partition sda3 is not the live layout's .*type '0fc63daf-8483-4772-8e79-3d69d8477de4'" "$CASE/marks"
}
case_refused() {   # $2 name, $3 the expected "(wipefs exit ...)" text: a laid-out table, ARIEL/grown
    # lost, partition 3 not empty and not an exFAT ARIEL-GAMES: never formatted, grow FAIL,
    # games-unready, no marker (the case's P3FS / P3SIGS / WIPEFS_RC set by the caller)
    run_case "$1" "$2" "$D8" $((512 * MIB)) $((P2 + 512 * MIB)) $((D8 - 34 - P2 - 512 * MIB + 1))
    [ "$(calls)" = "${G}blockdev e2fsck resize2fs " ] && [ -e "$CASE/run/games-unready" ] && [ ! -e "$CASE/esp/ARIEL/grown" ] &&
    grep -qF "ARIEL-INIT: grow FAIL sda3 is not empty ($3) and not an exFAT ARIEL-GAMES: not formatted" "$CASE/marks" &&
    grep -qx "return 1" "$CASE/marks"
}
# an ARIEL-GAMES renamed on a PC; NTFS made on a PC; only a partition table (blkid: no TYPE);
# two file systems (blkid: no TYPE, ambivalent); wipefs failing on an empty list
case_renamed() { P3FS='exfat GAMES' case_refused "$1" renamed "wipefs exit 0, signatures 'exfat'; blkid TYPE 'exfat' LABEL 'GAMES'"; }
case_ntfs() { P3FS='ntfs Data' case_refused "$1" ntfs "wipefs exit 0, signatures 'ntfs'; blkid TYPE 'ntfs' LABEL 'Data'"; }
case_nested() { P3SIGS='gpt gpt PMBR' case_refused "$1" nested "wipefs exit 0, signatures 'gpt gpt PMBR'; blkid TYPE '' LABEL ''"; }
case_twofs() { P3SIGS='ntfs exfat' case_refused "$1" twofs "wipefs exit 0, signatures 'ntfs exfat'; blkid TYPE '' LABEL ''"; }
case_wipefsfail() { WIPEFS_RC=1 case_refused "$1" wipefsfail "wipefs exit 1, signatures ''; blkid TYPE '' LABEL ''"; }
case_p13() {   # a first boot on a disk that also has a partition 13: partition 3 still appended
    P13=$((P2 + 2048 * MIB)) run_case "$1" p13 "$D8" $((256 * MIB))
    grep -q "^sfdisk --no-tell-kernel --wipe-partitions always --append /dev/sda <start=$((P2 + 512 * MIB))," "$CASE/calls" &&
    grep -q "^mkfs.exfat -L ARIEL-GAMES /dev/sda3" "$CASE/calls" && grep -qx "return 0" "$CASE/marks"
}
case_fsck1() {   # e2fsck corrected errors (exit 1, a journal replayed): the step goes on
    E2FSCK_RC=1 P3FS='exfat ARIEL-GAMES' run_case "$1" fsck1 "$D8" $((512 * MIB)) $((P2 + 512 * MIB)) $((D8 - 34 - P2 - 512 * MIB + 1))
    [ "$(calls)" = "${G}blockdev e2fsck resize2fs mount sync umount " ] &&
    grep -q "^ARIEL-INIT: grow ok " "$CASE/marks" && grep -qx "return 0" "$CASE/marks"
}
case_fsck4() {   # e2fsck left errors (exit 4): no resize, no format, no marker
    E2FSCK_RC=4 run_case "$1" fsck4 "$D8" $((512 * MIB)) $((P2 + 512 * MIB)) $((D8 - 34 - P2 - 512 * MIB + 1))
    [ "$(calls)" = "${G}blockdev e2fsck " ] && [ -e "$CASE/run/games-unready" ] && [ ! -e "$CASE/esp/ARIEL/grown" ] &&
    grep -q "^ARIEL-INIT: grow FAIL e2fsck (4) / resize2fs /dev/sda2" "$CASE/marks"
}
for c in fresh resumed cut older foreign foreigntype small noesp kept renamed ntfs nested twofs wipefsfail p13 fsck1 fsck4; do
    if "case_$c" "$ll"; then pass "case $c: $(grep -o 'grow .*' "$work/$c/marks" | head -1 | cut -c1-150)"
    else fail "case $c: calls '$(cut -c1-60 "$work/$c/calls" | tr '\n' '|')' marks '$(tr '\n' ' ' < "$work/$c/marks" 2>/dev/null)' out '$(tr '\n' ' ' < "$work/$c/out" | cut -c1-300)'"; fi
done

# Controls: a changed copy each, which its judge must fail.
control() {   # $1 name, $2 sed expression, $3 judge (a command taking the script)
    local s="$work/ctl-$1"
    sed "$2" "$ll" > "$s"
    if cmp -s "$s" "$ll"; then fail "control $1: the change did not apply"; return; fi
    if $3 "$s"; then fail "control $1: the changed copy passed"
    else pass "live-layout: control $1: the changed copy fails"; fi
}
plan_cap() { judge_plan "$1" 128-GiB $((131072 * MIB)) 4096 yes; }
plan_floor() { judge_plan "$1" 2-GB $((1900 * MIB)) 256 yes; }
control cap '/-gt "\$LL_DATA_MAX" \] && ll_want=/d' plan_cap
control floor '/-lt "\$LL_DATA_MIN" \] && ll_want=/d' plan_floor
control cut-removed 's/if \[ "\$wrote" = 1 \] && \[ -f "\$LL_RUN\/layout-test-cut" \]; then/if false; then/' case_cut
control never-shrink 's/if \[ "\$before" -gt "\$p2_size" \]; then/if false; then/' case_older
control kept-ignored 's/if \[ "\$p3_fs" = exfat \] && \[ "\$p3_label" = "\$LL_GAMES_LABEL" \]; then/if false; then/' case_kept
control format-any 's/elif \[ "\$p3" != \/dev\/ \] && { \[ "\$p3_wrc" != 0 \] || \[ -n "\$p3_sigs" \]; }; then/elif false; then/' case_renamed
control type-only 's/{ \[ "\$p3_wrc" != 0 \] || \[ -n "\$p3_sigs" \]; }/[ -n "$p3_fs" ]/' case_nested
control wipefs-rc-ignored 's/\[ "\$p3_wrc" != 0 \] || //' case_wipefsfail
control name-glob 's/ = 3 \] && { echo/ = 13 ] \&\& { echo/' case_p13
control no-wipe 's/ --wipe-partitions always --append/ --append/' case_fresh
control type-guard 's/\[ "\$(ll_probe "\/dev\/\$p3" PART_ENTRY_TYPE)" != "\$LL_GAMES_TYPE_LC" \]; }; then/false; }; then/' case_foreigntype
control fsck-strict 's/if \[ "\$fsck_rc" -gt 1 \]/if [ "$fsck_rc" -gt 0 ]/' case_fsck1
control foreign-guard 's/if \[ -n "\$p3" \] && { \[ "\$p3_first" = 0 \]/if false \&\& { [ "$p3_first" = 0 ]/' case_foreign
control no-new-guids 's/^    ll_new_guids || /    true || /' case_fresh
echo 0a1b2c3d-4e5f-4061-8273-8495a6b7c8d9 > "$work/one-uuid"   # one UUID, read again each time
control same-guid "s|^LL_UUID=.*|LL_UUID=$work/one-uuid|" case_fresh
control data-any-disk 's/find_label "$DATA_LABEL" --disk "$d"/find_label "$DATA_LABEL"/' case_fresh
control marker-first '/p3_fs=""; p3_label=""/i\        mount -t vfat "$esp_dev" "$ESP"; mkdir -p "$ESP/ARIEL"; echo "live layout early" > "$ESP/ARIEL/grown"; umount "$ESP"' case_fresh

echo "live-layout-test: $bad failure(s)"
[ "$bad" = 0 ]
