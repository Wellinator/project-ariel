#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The system update (usr/bin/ariel-update) and what a start means for the boot partition's two systems
# (usr/lib/arielos/system-boot, system-slots, boot-loader) on a fake boot partition, offline. Run by
# `os/build.sh selftest` (check 17) in the builder. The fake partition is a directory given as
# ARIEL_UPDATE_ESP and the fake root ARIEL_SYSTEM_ROOT: nothing is mounted, so the read-back here comes
# from the same directory (the unmount / mount around it, and a real FAT partition, are QEMU's
# (os/image/update-boot-test.sh) and the board's).
#
#   update-test.sh [OVERLAY]   (default: the rootfs overlay)
#
# Which system starts is judged by a model of the boot loader's rule (pick() below; systemd v256.17,
# src/boot/efi/boot.c:1674-1726, as research/system-update-loader.md, section 3, read it), and a start that never gets to
# its bring-up by one of its counting (load(): :1318-1393; a next name already taken refuses the rename, and it starts
# uncounted). update-boot-test.sh, 13, has the real loader do both.
#
# Judged, on a disk with the running system A and another one O:
#   1  a new system with its hash as the argument: exit 0, "done", it starts next with 3 starts, O is
#      gone, A's file and entry and the other files of the partition unchanged; the hash from
#      FILE.sha256, and in upper case
#   2  the same system again, and the running one: "nothing to do"; the running one while a newer one
#      waits: the newer one removed; one that used its starts: installed again; an older version, a second
#      build of one version: installed, first
#   3  a power cut before, inside and after every write (each cp, mv, rm, mkdir and sync): a whole system
#      starts, A until the new one's entry is there, A's file and entry unchanged, and the command run
#      again after the cut ends as if nothing had happened
#   4  0.1.0's layout (BOOTX64.EFI the system): moved, then the update; a swap of 0.1.0's ariel-update cut
#      between its renames; the move alone (system-boot good) with the same cuts
#   5  system-boot: a counted start, the last one, one with nothing to go back to, a good one, the
#      previous system back after a failed one, and why it failed (or that nobody knows); the counter
#      removed; a try given back, and cut; nothing written when nothing is due
#   6  the writes are synced before the step that depends on them (the commands' order)
#   7  a copy that reads back wrong, in the update and in the move (each of its four files); another update
#      at work; one killed at work, which refuses nobody; a move with no room. Each rule taken out is seen
#   8  the fonts (sdk/PROPOSAL-font.md, Amendment 2; usr/lib/arielos/boot-fonts), from the running system's own file: the
#      missing one and the one of another size are written, another version's left alone; in 0.1.0's layout too; nothing
#      written when they are there; it waits for an update at work; a power cut at every write, and the next start puts it
#      right; no room: they go to RAM. Controls: one damaged in the system's file goes nowhere; a boot-fonts that
#      does not judge its copy, and one that writes under the final name, are seen
#   9  on copies whose mount and umount are a link made and removed: the output closed, or a signal in each copy or
#      between an unmount and the read-back: refused, no mount and no half copy left; from the entry on, and in the
#      move, it ends. A title that holds the partition read only: an update is refused, a new system still marked good,
#      the fonts in RAM. What one program killed at work left mounted: the others clear it. Another program's
#      mount to write: an update is refused, as its read-back would come from memory
# Controls, each must exit 1 with A the system that starts and nothing left beside it: a wrong hash; a
# file cut to half (its hash the whole file's); no hash at all; a hash that is not hexadecimal; a file that
# does not start with MZ (its own hash given); an EFI program that is no system; a missing file; a
# partition with no BOOTX64.EFI; no room; the running system still on trial. And the judges see a program
# that swaps in two renames, that removes the running system, that gives no counter, that syncs too late.
#
# ARIEL_SH: the shell that runs the scripts (default sh). The selftest passes the image's own
# busybox through the target's loader when the build tree has it.
set -uo pipefail
shell="${ARIEL_SH:-sh}"
echo "update-test: shell '$shell'"
overlay="${1:-/work/os/br2-external/board/arielos/rootfs-overlay}"
# In RAM where it can be: thousands of small copies and syncs (minutes on a container's own file system).
work="$(mktemp -d -p /dev/shm 2>/dev/null || mktemp -d)"
shim=
trap 'rm -rf "$work" ${shim:+"$shim"}' EXIT
bad=0
pass() { echo "PASS update: $*"; }
fail() { echo "FAIL update: $*"; bad=$((bad + 1)); }
sha() { sha256sum "$1" 2>/dev/null | cut -d' ' -f1; }

mk() {   # $1 file, $2 seed: a "system file" of 256 KiB, MZ first and HdrS at 0x202
    { printf 'MZ'; head -c 512 /dev/zero | tr '\0' "$2"; printf 'HdrS'; head -c 262144 /dev/zero | tr '\0' "$2"; } > "$1"
}
root="$work/root"
mkdir -p "$root/usr/lib" "$root/usr/bin" "$root/etc" "$root/proc" "$root/run/ariel"
cp -r "$overlay/usr/lib/arielos" "$root/usr/lib/arielos"
cp "$overlay/usr/bin/ariel-update" "$root/usr/bin/ariel-update"
{ printf 'MZ'; head -c 40000 /dev/zero | tr '\0' L; } > "$root/usr/lib/arielos/boot-loader.efi"
loader_sha="$(sha "$root/usr/lib/arielos/boot-loader.efi")"
echo 0.1.1 > "$root/etc/arielos-version"

for s in a:A o:O b:B c:C; do mk "$work/${s#*:}.efi" "${s%:*}"; done
# A, the running system, carries two fonts as board/arielos/post-image.sh puts them: its header says a kernel of 262656
# bytes ((1 + 1) * 512 + 16352 * 16), then each on a multiple of 4096.
f1=A-Light-11111111.ttc; f2=A-Bold-22222222.ttc; f3=A-Bold-33333333.ttc
mkdir -p "$work/fonts"
seq 1 50000 > "$work/fonts/$f1"; seq 50001 100000 > "$work/fonts/$f2"
(cd "$work/fonts" && sha256sum "$f1" "$f2") > "$work/fonts.good"
printf '\001' | dd of="$work/A.efi" bs=1 seek=497 conv=notrunc status=none
printf '\340\077\000\000' | dd of="$work/A.efi" bs=1 seek=500 conv=notrunc status=none
truncate -s 262656 "$work/A.efi"
while read -r h n; do
    xz -6 --check=crc32 -c "$work/fonts/$n" > "$work/packed"
    truncate -s %4096 "$work/A.efi"; cat "$work/packed" >> "$work/A.efi"
    echo "$h  $n  $(stat -c %s "$work/fonts/$n")  $(stat -c %s "$work/packed")"
done < "$work/fonts.good" > "$root/usr/lib/arielos/boot-fonts.list"
declare -A S N
for s in A O B C; do S[$s]="$(sha "$work/$s.efi")"; done
N[A]="0.1.1-${S[A]:0:12}"; N[O]="0.1.0-${S[O]:0:12}"
cp "$work/B.efi" "$work/arielos-0.1.2.efi"; N[B]="0.1.2-${S[B]:0:12}"
cp "$work/C.efi" "$work/arielos-0.1.2-dev.efi"; N[C]="0.1.2-dev-${S[C]:0:12}"

entry() {   # $1 system letter, $2 version, $3 number, $4 "" or "+LEFT-DONE"
    printf 'title ArielOS %s\nsort-key arielos\nversion %s\nefi /ARIEL/SYSTEM/%s.efi\noptions ariel.system=%s\n' \
        "$2" "$3" "${N[$1]}" "${N[$1]}" > "$e/loader/entries/arielos-${N[$1]}$4.conf"
}
e="$work/esp"
started() {   # $1 the name the loader started, or "": a new start's /proc/cmdline and an empty /run/ariel
    echo "console=tty0 ${1:+ariel.system=$1 }ariel.bootpart=0" > "$root/proc/cmdline"
    rm -rf "$root/run/ariel"; mkdir -p "$root/run/ariel"
    : > "$root/run/ariel/init.log"
}
slots() {   # a disk of the new layout: A runs (install 5, good), O is the previous one (install 4)
    rm -rf "$e"; mkdir -p "$e/EFI/BOOT" "$e/ARIEL/SYSTEM" "$e/loader/entries"
    cp "$root/usr/lib/arielos/boot-loader.efi" "$e/EFI/BOOT/BOOTX64.EFI"
    cp "$work/A.efi" "$e/ARIEL/SYSTEM/${N[A]}.efi"; cp "$work/O.efi" "$e/ARIEL/SYSTEM/${N[O]}.efi"
    entry A 0.1.1 5 ""; entry O 0.1.0 4 ""
    echo "ssh-ed25519 AAAA test" > "$e/ARIEL/authorized_keys"
    printf 'title Mine\nefi /mine.efi\n' > "$e/loader/entries/mine.conf"
    started "${N[A]}"
}
old_layout() {   # 0.1.0's: BOOTX64.EFI is A
    rm -rf "$e"; mkdir -p "$e/EFI/BOOT" "$e/ARIEL"
    cp "$work/A.efi" "$e/EFI/BOOT/BOOTX64.EFI"
    echo "ssh-ed25519 AAAA test" > "$e/ARIEL/authorized_keys"
    started ""
}

# choose: what the firmware and the loader start next, "<system's letter> <starts left, or good>", or why
# nothing whole would.
letter() { local s h; h="$(sha "$1")"; for s in A O B C; do [ "$h" = "${S[$s]}" ] && { echo "$s"; return; }; done; echo "?"; }
choose() {
    local f="$e/EFI/BOOT/BOOTX64.EFI" p
    [ -f "$f" ] || { echo "nothing: no BOOTX64.EFI"; return; }
    if [ "$(sha "$f")" != "$loader_sha" ]; then echo "$(letter "$f") good"; return; fi
    p="$(pick)"; [ -n "$p" ] || { echo "nothing: no entry"; return; }
    cut -d' ' -f1,2 <<<"$p"
}
pick() {   # the loader's own choice: "<letter> <starts left, or good> <starts done> <the entry's file name>"
    local c base left done_ num file best=""
    for c in "$e"/loader/entries/arielos-*.conf; do
        [ -f "$c" ] || continue
        file="$e$(sed -n 's/^efi //p' "$c")"
        [ -f "$file" ] && [ "$file" != "$e" ] || continue        # boot.c:1509-1513: dropped
        base="${c##*/}"; base="${base%.conf}"; left=good; done_=0
        case "$base" in *+*) left="${base##*+}"; case "$left" in *-*) done_="${left#*-}" ;; esac; left="${left%%-*}" ;; esac
        num="$(sed -n 's/^version //p' "$c")"
        # Of one system's two, by the file's name (strverscmp_improved): "+2-1.conf" is newer than ".conf", then the
        # higher LEFT, then the higher DONE.
        best+="$([ "$left" = 0 ] && echo 0 || echo 1) $num $([ "$left" = good ] && echo -1 || echo "$left") $done_ $(letter "$file") $left $done_ ${c##*/}"$'\n'
    done
    [ -n "$best" ] || return 0
    sort -k1,1nr -k2,2nr -k3,3nr -k4,4nr <<<"$best" | grep . | head -1 | cut -d' ' -f5-
}
load() {   # one start: prints its letter and what it did to the entry
    local p l t d n to; p="$(pick)"; read -r l t d n <<<"$p"
    if [ "$t" != good ]; then
        to="${n%+*}+$(( t > 0 ? t - 1 : 0 ))-$((d + 1)).conf"
        if [ -e "$e/loader/entries/$to" ]; then echo "$l uncounted"; return; fi
        mv "$e/loader/entries/$n" "$e/loader/entries/$to"
    fi
    echo "$l"
}
gives_way() {   # A never gets to its bring-up: how many starts until O's ("" after 12: never)
    local k
    for k in 0 1 2 3 4 5 6 7 8 9 10 11 12; do [ "$(load)" = O ] && { echo "$k"; return; }; done
}
up() {   # ariel-update's arguments; sets out, rc
    out="$(ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell "$root/usr/bin/ariel-update" "$@" 2>&1)"; rc=$?
}
sb() { out="$(ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell "$root/usr/lib/arielos/system-boot" "$@" 2>&1)"; rc=$?; }
tree() { (cd "$e" && find . -type f | sort | xargs -d '\n' sha256sum); }
keeps_a() {   # A's file and entry byte for byte, and what is not the update's
    local t; t="$(cat "$e/loader/entries/arielos-${N[A]}.conf" 2>/dev/null)"
    [ "$(sha "$e/ARIEL/SYSTEM/${N[A]}.efi" 2>/dev/null)" = "${S[A]}" ] && [ "$t" = "$a_entry" ] &&
        [ "$(cat "$e/ARIEL/authorized_keys")" = "ssh-ed25519 AAAA test" ]
}
a_entry="$(printf 'title ArielOS 0.1.1\nsort-key arielos\nversion 5\nefi /ARIEL/SYSTEM/%s.efi\noptions ariel.system=%s' "${N[A]}" "${N[A]}")"
only() {   # the systems and entries on the disk are exactly: letters
    local s want="" have
    for s in "$@"; do want+="${N[$s]}"$'\n'; done
    want="$(grep . <<<"$want" | sort)"
    have="$(ls "$e/ARIEL/SYSTEM" | sed 's/\.efi$//' | sort)"
    [ "$have" = "$want" ] && [ "$(ls "$e/loader/entries" | grep -v '^mine.conf$' | sed 's/^arielos-//; s/+.*//; s/\.conf$//' | sort)" = "$want" ]
}
clean() { [ ! -e "$e/EFI/BOOT/BOOTX64.NEW" ] && [ ! -e "$e/EFI/BOOT/BOOTX64.OLD" ] && flock -n "$root/run/ariel/update.lock" true; }
B="$work/arielos-0.1.2.efi"

# --- 1. The update ---------------------------------------------------------------------------------
judge_new() {   # $1 label
    if [ "$rc" = 0 ] && grep -q "^ARIEL-UPDATE: done: ${N[B]} " <<<"$out" && [ "$(choose)" = "B 3" ] && keeps_a && only A B && clean &&
       [ -f "$e/loader/entries/mine.conf" ] && [ "$(sha "$e/EFI/BOOT/BOOTX64.EFI")" = "$loader_sha" ]; then
        pass "$1: $(ls "$e/loader/entries" | grep -v mine | tr '\n' ' ')"
    else fail "$1: rc $rc, '$out', starts '$(choose)', $(find "$e" -type f | tr '\n' ' ')"; fi
}
slots; up "$B" "${S[B]}"; judge_new "the new system beside the running one, the other one gone"
grep -qx "version 6" "$e/loader/entries/arielos-${N[B]}+3.conf" && grep -qx "title ArielOS 0.1.2" "$e/loader/entries/arielos-${N[B]}+3.conf" &&
    pass "its entry: install number 6 after 5, the version from the file's name" || fail "its entry: $(cat "$e/loader/entries/"*+3.conf)"
slots; echo "${S[B]}  arielos-0.1.2.efi" > "$B.sha256"; up "$B"; rm -f "$B.sha256"; judge_new "the hash read from FILE.sha256"
slots; up "$B" "$(tr 'a-f' 'A-F' <<<"${S[B]}")"; judge_new "an upper case hash"
slots; up "$work/B.efi" "${S[B]}"
[ "$rc" = 0 ] && [ -f "$e/loader/entries/arielos-unknown-${S[B]:0:12}+3.conf" ] && [ "$(choose)" = "B 3" ] &&
    pass "a file whose name says no version: 'unknown'" || fail "no version: rc $rc, '$out'"

# --- 2. What is there already ----------------------------------------------------------------------
slots; up "$B" "${S[B]}"; t="$(tree)"; up "$B" "${S[B]}"
[ "$rc" = 0 ] && grep -q "nothing to do: " <<<"$out" && [ "$t" = "$(tree)" ] && [ "$(choose)" = "B 3" ] && clean &&
    pass "the same system again: nothing to do" || fail "the same system again: rc $rc, '$out'"
up "$work/A.efi" "${S[A]}"
[ "$rc" = 0 ] && grep -q "nothing to do: .*removed" <<<"$out" && [ "$(choose)" = "A good" ] && keeps_a && only A &&
    pass "the running system while a newer one waits: the newer one removed" || fail "the running one, a newer waits: rc $rc, '$out', '$(choose)'"
slots; t="$(tree)"; up "$work/A.efi" "${S[A]}"
[ "$rc" = 0 ] && grep -q "nothing to do: " <<<"$out" && [ "$t" = "$(tree)" ] && pass "the running system: nothing to do, nothing written" || fail "the running one: rc $rc, '$out'"
slots; up "$B" "${S[B]}"; mv "$e/loader/entries/arielos-${N[B]}+3.conf" "$e/loader/entries/arielos-${N[B]}+0-3.conf"
[ "$(choose)" = "A good" ] || fail "the model: a system with no start left was chosen"
up "$B" "${S[B]}"; judge_new "a system that used its starts, installed again"
slots; up "$work/arielos-0.1.2-dev.efi" "${S[C]}"; r1="$rc $(choose)"
started "${N[C]}"; mv "$e/loader/entries/arielos-${N[C]}+3.conf" "$e/loader/entries/arielos-${N[C]}.conf"
cp "$work/O.efi" "$work/arielos-0.1.0.efi"; up "$work/arielos-0.1.0.efi" "${S[O]}"
[ "$r1" = "0 C 3" ] && [ "$rc" = 0 ] && [ "$(choose)" = "O 3" ] && only C O && pass "an older version put back on purpose starts first (install 7 after 6)" ||
    fail "an older version: '$r1', rc $rc, '$out', '$(choose)'"
slots; cp "$work/B.efi" "$work/arielos-0.1.1.efi"; up "$work/arielos-0.1.1.efi" "${S[B]}"
[ "$rc" = 0 ] && [ "$(choose)" = "B 3" ] && [ "$(ls "$e/ARIEL/SYSTEM" | grep -c '^0.1.1-')" = 2 ] && keeps_a &&
    pass "a second build of the running version: its own name, first" || fail "a second build: rc $rc, '$out'"

# --- 3. and 4. A power cut at every write --------------------------------------------------------------
# The commands that write, each counted; at number CUT_AT the script is killed (-9) before it runs, in its
# middle (cp: half the bytes; mv to a new name: FAT's worst, neither name) or after it. FAULT_ON (a regular expression) and FAULT_FILE: after that command
# the file's first 4 bytes are others, as a drive that keeps something else than it was given.
shim="$(mktemp -d)"   # not in $work: /dev/shm is noexec in a container
for c in cp mv rm mkdir sync xz; do
    real="$(command -v "$c")"
    cat > "$shim/$c" <<T
#!/bin/bash
echo "$c \$*" >> "\$CUT_DIR/trace"
n=\$(wc -l < "\$CUT_DIR/trace")
if [ "\$n" = "\$CUT_AT" ] && [ "\$CUT_HOW" != after ]; then
    [ "\$CUT_HOW" = inside ] && [ $c = xz ] && $real "\$@" | head -c 100000
    [ "\$CUT_HOW" = inside ] && [ $c = cp ] && head -c \$(( \$(stat -c %s "\$1") / 2 )) "\$1" > "\$2"
    # a rename to a new name on FAT: the old name can be gone and the new one not there yet
    [ "\$CUT_HOW" = inside ] && [ $c = mv ] && a=("\$@") && [ ! -e "\${a[-1]}" ] && command -p rm -f "\${a[-2]}"
    kill -9 "\$(cat "\$CUT_DIR/pid")"; exit 1
fi
$real "\$@"; r=\$?
if [ -n "\${FAULT_ON:-}" ] && [[ "$c \$*" =~ \$FAULT_ON ]]; then printf XXXX | dd of="\$FAULT_FILE" conv=notrunc status=none; fi
[ "\$n" != "\$CUT_AT" ] || kill -9 "\$(cat "\$CUT_DIR/pid")"
exit \$r
T
    chmod 0755 "$shim/$c"
done
cut_run() {   # $1 at, $2 how, then the script and its arguments: 137 when it was cut
    local at="$1" how="$2"; shift 2
    rm -f "$work/trace"; : > "$work/trace"
    ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" CUT_DIR="$work" CUT_AT="$at" CUT_HOW="$how" PATH="$shim:$PATH" \
        bash -c 'echo $$ > "$0/pid"; exec "$@"' "$work" $shell "$@" > "$work/cut.out" 2>&1
}
# $1 the disk (a function), $2 the letters allowed to start before the end, $3 what starts at the end, $4 A
# must keep its entry (1), then (AT_CUT: one more judge of what a cut leaves; END_OK:
# another end that is right after one) the script and its arguments, from $root. Prints what was wrong; the last
# line counts.
cuts() {
    local disk="$1" may="$2" end="$3" keep="$4" at how r c x k=0 wrong=0 last=0; shift 4
    for how in before inside after; do
        at=1
        while :; do
            "$disk"; cut_run "$at" "$how" "$@"; r=$?
            [ "$r" = 137 ] || break
            k=$((k + 1)); c="$(choose)"
            if [ "$c" != "$end" ] && ! grep -qw "${c%% *}" <<<"$may"; then echo "cut $how write $at ($(tail -1 "$work/trace" | sed "s,$work,,g")): starts '$c'"; wrong=$((wrong + 1)); fi
            if [ "$keep" = 1 ] && ! keeps_a; then echo "cut $how write $at: A changed"; wrong=$((wrong + 1)); fi
            if [ -n "${AT_CUT:-}" ] && ! x="$("$AT_CUT")"; then echo "cut $how write $at ($(tail -1 "$work/trace" | sed "s,$work,,g")): $x"; wrong=$((wrong + 1)); fi
            # the next start: what the loader chose, then the same command
            case "$c" in
                "$end") ;;
                *)  [ "$keep" = 1 ] && started "${N[A]}" || { [ "$(sha "$e/EFI/BOOT/BOOTX64.EFI")" = "$loader_sha" ] && started "${N[A]}" || started ""; }
                    [ -s "$root/run/ariel/system-pending" ] || [ "$1" != "$root/usr/lib/arielos/system-boot" ] || sb boot >/dev/null
                    ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell "$@" > "$work/again.out" 2>&1
                    if { [ "$(choose)" != "$end" ] && ! { [ -n "${END_OK:-}" ] && "$END_OK"; }; } || ! clean; then echo "cut $how write $at, then again: '$(choose)', $(tr '\n' ' ' < "$work/again.out")"; wrong=$((wrong + 1)); fi ;;
            esac
            at=$((at + 1)); [ "$at" -lt 80 ] || { echo "no end"; wrong=$((wrong + 1)); break; }
        done
        last=$((at - 1))
        if [ "$r" != 0 ] || [ "$(choose)" != "$end" ]; then echo "not cut: rc $r, starts '$(choose)', $(tr '\n' ' ' < "$work/cut.out")"; wrong=$((wrong + 1)); fi
    done
    echo "$k cuts at $last writes, $wrong wrong"
    [ "$wrong" = 0 ] && [ "$last" -ge "${MIN:-6}" ]
}
upd=("$root/usr/bin/ariel-update" "$B" "${S[B]}")
good=("$root/usr/lib/arielos/system-boot" good)
if r="$(cuts slots "A" "B 3" 1 "${upd[@]}")"; then pass "a cut at every write of an update: A starts until B's entry is there, A untouched, the update then done again ($r)"
else fail "a cut in an update: $r"; fi

old_pending() { old_layout; echo move > "$root/run/ariel/system-pending"; }
# "A good" is what starts before and after the move alike: the end is judged on the layout below.
if r="$(cuts old_pending "A" "A good" 0 "${good[@]}")"; then pass "a cut at every write of the move from 0.1.0's layout: A always starts ($r)"
else fail "a cut in the move: $r"; fi
if r="$(cuts old_layout "A" "B 3" 0 "${upd[@]}")"; then pass "a cut at every write of an update that moves the disk first: A, then B ($r)"
else fail "a cut in the move and the update: $r"; fi

old_pending; sb good
moved() { [ "$(sha "$e/EFI/BOOT/BOOTX64.EFI")" = "$loader_sha" ] && only A && clean && [ "$(cat "$e/ARIEL/authorized_keys")" = "ssh-ed25519 AAAA test" ] &&
    [ "$(cat "$e/loader/loader.conf")" = "$(printf 'timeout menu-disabled\neditor no\nauto-entries no\nauto-firmware no\nsecure-boot-enroll off')" ]; }
[ "$rc" = 0 ] && moved && [ "$(choose)" = "A good" ] && [ ! -e "$root/run/ariel/system-pending" ] && [ "$(cat "$root/run/ariel/system-name")" = "${N[A]}" ] &&
    pass "0.1.0's layout moved: the loader, A in ARIEL/SYSTEM, its entry with no counter" || fail "the move: rc $rc, '$out', $(find "$e" -type f | tr '\n' ' ')"
up "$B" "${S[B]}"
[ "$rc" = 0 ] && [ "$(choose)" = "B 3" ] && only A B && pass "an update after the move, before any restart" || fail "an update after the move: rc $rc, '$out'"
# The two systems' layout, then 0.1.0's own ariel-update put a system in the loader's place.
slots; cp "$work/A.efi" "$e/EFI/BOOT/BOOTX64.EFI"; started ""; sb boot; sb good
[ "$rc" = 0 ] && moved && pass "a system put over the loader: the old entries removed, that system the only one" || fail "a system over the loader: rc $rc, '$out', $(find "$e" -type f | tr '\n' ' ')"
slots; cp "$work/B.efi" "$e/EFI/BOOT/BOOTX64.EFI"; up "$B" "${S[B]}"
[ "$rc" = 1 ] && grep -q "refused: .*restart first" <<<"$out" && keeps_a && pass "control: BOOTX64.EFI replaced since the start: refused" || fail "BOOTX64.EFI replaced: rc $rc, '$out'"
old_layout; mv "$e/EFI/BOOT/BOOTX64.EFI" "$e/EFI/BOOT/BOOTX64.OLD"; head -c 1000 "$B" > "$e/EFI/BOOT/BOOTX64.NEW"; up "$B" "${S[B]}"
[ "$rc" = 0 ] && grep -q "interrupted update found" <<<"$out" && [ "$(choose)" = "B 3" ] && only A B && clean &&
    pass "an interrupted swap of the old layout: the old system put back, the disk moved, then the update" || fail "an interrupted swap: rc $rc, '$out'"
old_layout; t="$(tree)"; up "$work/A.efi" "${S[A]}"
[ "$rc" = 0 ] && grep -q "nothing to do" <<<"$out" && [ "$t" = "$(tree)" ] && pass "the old layout, the same system: nothing to do" || fail "the old layout, the same: rc $rc, '$out'"

# --- 5. The start ----------------------------------------------------------------------------------
R="$root/run/ariel"
st() {   # $1 label, $2 pending ("" none), $3 the returned version ("" none): after "system-boot boot", which writes nothing
    local p v t2; p="$(cat "$R/system-pending" 2>/dev/null)"; v="$(sed -n 's/^version=//p' "$R/system-returned" 2>/dev/null)"; t2="$(tree)"
    [ "$rc" = 0 ] && [ "$p" = "$2" ] && [ "$v" = "$3" ] && [ "$t" = "$t2" ] && pass "$1: ${out#ARIEL-SYSTEM: }" ||
        fail "$1: rc $rc, pending '$p', returned '$v', '$out'"
}
counted() { slots; bl="$e/loader/entries"; mv "$bl/arielos-${N[A]}.conf" "$bl/arielos-${N[A]}+$1.conf"; t="$(tree)"; }
slots; t="$(tree)"; sb boot; st "a good system's start" "" ""
counted 2-1; sb boot; st "a counted start" trial ""
sb good
[ "$rc" = 0 ] && keeps_a && [ "$(ls "$bl" | grep -c +)" = 0 ] && [ ! -e "$R/system-pending" ] && [ "$(choose)" = "A good" ] &&
    pass "marked good: the counter gone, nothing pending" || fail "marked good: rc $rc, '$out', $(ls "$bl")"
t="$(tree)"; sb good; [ "$rc" = 0 ] && [ "$t" = "$(tree)" ] && pass "good again with nothing pending: nothing written" || fail "good again: rc $rc '$out'"
counted 0-3; sb boot; st "the last counted start" trial ""
counted 0-3; rm "$bl/arielos-${N[O]}.conf"; t="$(tree)"; sb boot; st "a counted start with no other good system" alone ""
slots; mv "$e/loader/entries/arielos-${N[O]}.conf" "$e/loader/entries/arielos-${N[O]}+0-3.conf"; t="$(tree)"; sb boot
st "an older system that failed once, long before: not said" "" ""
sed -i 's/^version 4/version 6/' "$e/loader/entries/arielos-${N[O]}+0-3.conf"; t="$(tree)"; sb boot
st "the newer system used its starts: the previous one is back" "" 0.1.0
[ "$(cat "$R/system-returned")" = "version=0.1.0"$'\n'"system=${N[O]}"$'\n'"why=no-start" ] && pass "system-returned names the version and the system; it left no word: no-start" || fail "system-returned: $(cat "$R/system-returned")"
old_layout; t="$(tree)"; sb boot; st "0.1.0's layout" move ""
slots; started ""; t="$(tree)"; sb boot; st "not started by the loader (QEMU's -kernel)" "" ""

# A try given back.
again() {   # $1 the counter, $2 what it becomes: one more start left, those done still counted
    counted "$1"; sb boot; sb began; sb again
    [ "$rc" = 0 ] && [ "$(ls "$bl" | grep -c "^arielos-${N[A]}[+.]")" = 1 ] && [ -f "$bl/arielos-${N[A]}+$2.conf" ] && [ "$(cat "$R/system-pending")" = "trial given" ] &&
        [ ! -e "$e/ARIEL/SYSTEM/${N[A]}.why" ] && [ "$(choose)" = "A ${2%%-*}" ] && pass "a try given back: +$1 is +$2" || fail "again from $1: rc $rc, '$out', $(ls "$bl")"
}
again 2-1 3-1; again 1-2 2-2; again 0-3 1-3; again 2-5 3-5
t="$(tree)"; sb again; [ "$rc" = 0 ] && [ "$t" = "$(tree)" ] && pass "control: given back twice in one start: nothing written" || fail "again twice: rc $rc, '$out'"
late() {   # $1 the counter, $2 what is left of it, $3 what the loader then has: a try given back, then a failure
    counted "$1"; sb boot; sb began; sb again; sb failed launcher-ended
    [ "$rc" = 0 ] && [ "$(ls "$bl" | grep "^arielos-${N[A]}[+.]")" = "arielos-${N[A]}+$2.conf" ] && [ "$(choose)" = "$3" ] &&
        [ "$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")" = "${1#*-} launcher-ended" ] || { echo "from $1: rc $rc, '$out', $(ls "$bl" | tr '\n' ' ')"; return 1; }
}
if r="$(late 2-1 2-1 "A 2" && late 1-2 1-2 "A 1" && late 0-3 0-3 "O good")"; then pass "a try given back, then a failure: the try used after all, the last one too"; else fail "a failure after a try given back: $r"; fi
counted 2-1; sb boot; sb began; sb again; sb good
[ "$rc" = 0 ] && [ "$(ls "$bl" | grep -c +)" = 0 ] && [ ! -e "$R/system-pending" ] && [ "$(choose)" = "A good" ] && pass "a try given back, then a frame: marked good" || fail "good after again: rc $rc, '$out', $(ls "$bl")"
counted 2-5; sb boot; sb began; sb again
echo trial > "$R/system-pending"; mv "$bl/arielos-${N[A]}+3-5.conf" "$bl/arielos-${N[A]}+3.conf"; t="$(tree)"; sb again
[ "$rc" = 1 ] && [ "$t" = "$(tree)" ] && pass "control: with no start used nothing can be given back" || fail "again at +3: rc $rc, '$out'"
counted 3-1; echo trial > "$R/system-pending"; sb again
[ "$rc" = 1 ] && [ "$t" != "" ] && [ "$t" = "$(tree)" ] && pass "control: a start the loader could not count (3 left): no fourth try" || fail "again at +3-1: rc $rc, '$out'"
slots; t="$(tree)"; sb boot; sb began; sb again; sb failed launcher-ended
[ "$rc" = 0 ] && [ "$t" = "$(tree)" ] && pass "a good system: began, again and failed write nothing" || fail "a good system's marks: rc $rc, '$out'"
on_trial() { counted 0-3; echo trial > "$R/system-pending"; }
if r="$(MIN=3 cuts on_trial "A O" "A 1" 0 "$root/usr/lib/arielos/system-boot" again)"; then pass "a cut at every write of a try given back: a system starts, and the try is back after ($r)"
else fail "a cut in a try given back: $r"; fi

# What a cut leaves of the entry: at every moment one whole entry of A at least; the scripts see one; the loader takes A
# (there are tries left) and counts it, so that a system that never gets to its bring-up again gives way.
on_trial2() { counted 2-1; echo "1 began" > "$e/ARIEL/SYSTEM/${N[A]}.why"; echo trial > "$R/system-pending"; }
lib_run() { ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell -c '. "$ARIEL_SYSTEM_ROOT/usr/lib/arielos/system-slots"; '"$1" x "${N[A]}" 2>/dev/null; }
one_entry() {   # AT_CUT. GOOD=1: a good system never gives way, so it is its starts that are judged
    local n l w s
    n="$(ls "$bl" | grep -c "^arielos-${N[A]}[+.]")"
    l="$(lib_run 'bl_list' | grep -c "^${N[A]} ")"
    [ "$l" = 1 ] || { echo "$n entry file(s) of A, bl_list sees $l"; return 1; }
    [ "$n" -lt 2 ] || echo "$(ls "$bl" | grep "^arielos-${N[A]}[+.]" | sed "s/^arielos-${N[A]}//" | tr '\n' ' ')" >> "$work/twos"
    cp -r "$bl" "$work/bl.kept"
    if [ "${GOOD:-0}" = 1 ]; then
        w=1; for s in 1 2 3 4 5 6; do [ "$(load)" = A ] || w=0; done
        [ "$w" = 1 ] || echo "a good system gave way, or was not counted"
    else
        w="$(gives_way)"; [ -n "$w" ] && [ "$w" -le 5 ] && w=1 || { echo "it never gives way, or after more than 5 starts ('$w')"; w=0; }
    fi
    rm -rf "$bl"; mv "$work/bl.kept" "$bl"
    [ "$w" = 1 ]
}
give() { rm -f "$work/twos"; AT_CUT=one_entry MIN=3 cuts on_trial2 "A" "A 3" 0 "$root/usr/lib/arielos/system-boot" again; }
# After a cut the system can be good already, with its counted entry still there until the next update: the loader takes
# that one first, and it is A all the same.
is_good() { [ "$(lib_run 'ss_entry "$1"' | cut -d' ' -f3)" = good ] && [ "$(choose | cut -d' ' -f1)" = A ]; }
mark_good() { rm -f "$work/twos"; AT_CUT=good_entry END_OK=is_good MIN=3 cuts on_trial2 "A" "A good" 0 "${good[@]}"; }
good_entry() {   # a cut before the good entry is whole: still on trial, as one_entry; after: good for good
    [ -f "$bl/arielos-${N[A]}.conf" ] && [ "$(lib_run 'ss_entry "$1"' | cut -d' ' -f3)" = good ] && { GOOD=1 one_entry; return; }
    one_entry
}
if r="$(give)"; then pass "a cut at every write of a try given back, with tries left: A never loses its entry, starts, is counted ($r); two entries left at some: $(sort -u "$work/twos" | paste -sd'|' -)"
else fail "a cut in a try given back, the entry: $r"; fi
if r="$(mark_good)"; then pass "a cut at every write of marking good: the same ($r); two entries left at some: $(sort -u "$work/twos" | paste -sd'|' -)"
else fail "a cut in marking good: $r"; fi

# Two entries of one system, whole, as such a cut leaves them.
two() {   # $1, $2 the two counters ("" none)
    slots; bl="$e/loader/entries"; rm "$bl/arielos-${N[A]}.conf"
    entry A 0.1.1 5 "${1:++$1}"; entry A 0.1.1 5 "${2:++$2}"; started "${N[A]}"
}
two 3-1 2-1; r1="$(load)"; r2="$(ls "$bl" | grep "^arielos-${N[A]}+" | sed 's/.*+//' | tr '\n' ' ')"; sb boot; r3="$(cat "$R/system-pending"),$rc"; sb began
[ "$r1" = A ] && [ "$r2" = "2-1.conf 2-2.conf " ] && [ "$r3" = trial,0 ] && [ "$rc" = 0 ] && [ "$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")" = "2 began" ] &&
    [ "$(ls "$bl" | grep "^arielos-${N[A]}[+.]")" = "arielos-${N[A]}+2-2.conf" ] && [ "$(choose)" = "A 2" ] &&
    pass "two entries, a try given back and cut: the start is counted (+2-2), its bring-up removes the other" || fail "two entries: '$r1', '$r2', '$r3', $(ls "$bl")"
two 3-1 2-1; r="$(gives_way)"
[ "$r" = 5 ] && [ "$(lib_run 'bl_list' | grep "^${N[A]} ")" = "${N[A]} 5 0 0.1.1" ] && pass "and one that never gets to its bring-up: 5 starts at most, then the previous system" || fail "two entries, no bring-up: '$r', $(ls "$bl")"
two 3 2-1; r="$(gives_way)"
[ -z "$r" ] && [ -f "$bl/arielos-${N[A]}+3.conf" ] && pass "control: with the start's number given back too (+3 beside +2-1) the loader's rename is refused and it never gives way" || fail "control: +3 beside +2-1: '$r'"
two "" 2-1; t="$(tree)"; sb boot; st "two entries, marked good and cut: a good system" "" ""
[ "$(load)$(load)$(load)$(load)" = AAAA ] && [ "$(lib_run 'ss_entry "$1"')" = "${N[A]} 5 good 0.1.1" ] && pass "and the loader starts it, by its counter first, then without" || fail "good and counted: $(ls "$bl")"
two "" 1-2; up "$B" "${S[B]}"; judge_new "the next update removes the second entry of the running system"
[ ! -e "$bl/arielos-${N[A]}+1-2.conf" ] && pass "it is gone" || fail "the second entry stays: $(ls "$bl")"
slots; mv "$bl/arielos-${N[O]}.conf" "$bl/arielos-${N[O]}+0-3.conf"; entry O 0.1.0 4 "+0-4"; up "$B" "${S[B]}"; judge_new "the next update removes both entries of the other system"
two "" 2-1; : > "$bl/arielos-${N[A]}.conf"; t="$(tree)"; sb boot; st "an empty entry beside the counted one, as a cut copy leaves it: on trial" trial ""
[ "$(choose)" = "A 2" ] && sb good && keeps_a && [ "$(ls "$bl" | grep -c "^arielos-${N[A]}")" = 1 ] && pass "and it is marked good over it" || fail "an empty entry: '$(choose)', $(ls "$bl")"

# Why the system that came back's predecessor failed: O was put after A and used its starts; $1 what its last start left.
why() {   # $1 the .why file's text ("none"), $2 the reason expected
    slots; sed -i 's/^version 4/version 6/' "$e/loader/entries/arielos-${N[O]}.conf"
    mv "$e/loader/entries/arielos-${N[O]}.conf" "$e/loader/entries/arielos-${N[O]}+0-3.conf"
    [ "$1" = none ] || printf '%s' "$1" > "$e/ARIEL/SYSTEM/${N[O]}.why"
    sb boot; r="$(sed -n 's/^why=//p' "$R/system-returned")"
    [ "$r" = "$2" ] || { echo "'$1' is said to be '$r', not '$2'"; return 1; }
}
# O was the one that failed twice over: two entries, the last start's number counts.
why "3 began" unknown > /dev/null; entry O 0.1.0 6 "+0-4"; sb boot; r="$(sed -n 's/^why=//p' "$R/system-returned")"
[ "$r" = no-start ] && pass "why it failed, two entries left: by the highest number (4), which left no word: $r" || fail "why, two entries: '$r'"
for x in "3 launcher-ended|launcher-ended" "3 launcher-hung|launcher-hung" "3 began|unknown" "2 launcher-ended|no-start" "none|no-start" "|unknown" "3 nonsense|unknown"; do
    if why "${x%|*}" "${x##*|}"; then pass "why it failed: its last start left '${x%|*}': $r"; else fail "why: '${x%|*}' gives '$r', not '${x##*|}'"; fi
done
words() {   # what the failing system itself writes, start 2 of 3
    counted 1-2; sb boot; sb began; local a; a="$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")"; sb failed launcher-hung
    [ "$rc" = 0 ] && [ "$a" = "2 began" ] && [ "$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")" = "2 launcher-hung" ] && [ "$(choose)" = "A 1" ]
}
words && pass "a counted start leaves its number and how far it got" || fail "the words: '$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")', '$out'"
spent() {   # a restart before the launcher was started, on the last start; then the previous system's word
    counted 0-3; sed -i 's/^version 4/version 3/' "$bl/arielos-${N[O]}.conf"; sb boot; [ "$1" = began ] && sb began; sb failed unknown
    [ "$rc" = 0 ] && [ "$(choose)" = "O good" ] || { echo "rc $rc, '$out', '$(choose)'"; return 1; }
    started "${N[O]}"; sb boot; r="$(sed -n 's/^why=//p' "$R/system-returned")"; [ "$r" = unknown ] || { echo "why=$r"; return 1; }
}
if r="$(spent began && spent none)"; then pass "a restart before the launcher: the try used, the reason unknown, with its bring-up's mark or without"; else fail "a restart before the launcher: $r"; fi
no_mark() {   # the mark of the last start has no room (a file of no size is all that can be written)
    counted 0-3; sb boot; echo "2 launcher-ended" > "$e/ARIEL/SYSTEM/${N[A]}.why"
    out="$( (trap '' XFSZ; ulimit -f 0; ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell "$root/usr/lib/arielos/system-boot" began) 2>&1 | cat)"
    grep -q "FAIL began: how far" <<<"$out" || { echo "it does not say so: '$out'"; return 1; }
    started "${N[O]}"; sb boot; r="$(sed -n 's/^why=//p' "$R/system-returned")"; [ "$r" = unknown ] || { echo "the reason is $r"; return 1; }
}
if r="$(no_mark)"; then pass "the mark of the last start could not be written: unknown, not no-start"; else fail "a mark not written: $r"; fi
counted 1-2; sb boot; sb began
t="$(tree)"; sb failed because; [ "$rc" = 1 ] && [ "$t" = "$(tree)" ] && pass "control: a reason nobody knows is refused" || fail "an unknown reason: rc $rc"
sb good; [ "$rc" = 0 ] && [ ! -e "$e/ARIEL/SYSTEM/${N[A]}.why" ] && pass "marked good: its word is gone" || fail "good after a word: rc $rc, '$out'"

# --- 6. The order of the writes -----------------------------------------------------------------------
# In a trace of the commands: each $3 line has a "sync -f" and a "sync <folder>" between it and the last
# line before it that matches $2.
synced() {   # $1 trace, $2 writes, $3 the step that depends on them
    awk -v w="$2" -v d="$3" '$0 ~ d { n++; if (!wrote || s != 2) bad = 1 } $0 ~ w { wrote = 1; s = 0 }
        /^sync -f / { s = 1 } /^sync [^-]/ && s == 1 { s = 2 } END { exit !(n && !bad) }' "$1"
}
order() {   # the update's and the move's traces
    slots; cut_run 0 none "${upd[@]}"; cp "$work/trace" "$work/t1"; old_pending; cut_run 0 none "${good[@]}"; cp "$work/trace" "$work/t2"
    synced "$work/t1" "^cp .*ARIEL/SYSTEM/" "^mv .*[+]3[.]conf$" && synced "$work/t2" "^(cp|mv) .*(ARIEL/SYSTEM|BOOTX64.NEW$|entries)" "^mv .*BOOTX64.EFI$"
}
order && pass "the copies are on the drive before the entry, and before the loader takes BOOTX64.EFI's place" || fail "the order of the writes: $(cat "$work/t1" "$work/t2")"

# --- Controls: refusals ----------------------------------------------------------------------------
control() {   # $1 name, $2 expected text, the rest: arguments
    local name="$1" text="$2" t; shift 2
    slots; t="$(tree)"; up "$@"
    if [ "$rc" = 1 ] && grep -q "refused: .*$text" <<<"$out" && [ "$(choose)" = "A good" ] && [ "$t" = "$(tree)" ] && clean; then
        pass "control: $name refused, nothing changed"
    else fail "control: $name: rc $rc, '$out'"; fi
}
head -c $((128 * 1024)) "$B" > "$work/half.efi"
{ printf 'XX'; head -c 4096 /dev/zero; } > "$work/notefi.bin"
control "a wrong hash" "not to the SHA-256 given" "$B" "${S[A]}"
control "a file cut to half" "not to the SHA-256 given" "$work/half.efi" "${S[B]}"
control "no hash" "no SHA-256 given" "$B"
control "a hash that is not hexadecimal" "not hexadecimal" "$B" "${S[B]%?}z"
control "a file with no MZ" "not an EFI program" "$work/notefi.bin" "$(sha "$work/notefi.bin")"
control "a boot loader in a system's place" "not a system file" "$root/usr/lib/arielos/boot-loader.efi" "$loader_sha"
control "a missing file" "no file" "$work/absent.efi" "${S[B]}"
slots; t="$(tree)"; printf '#!/bin/sh\necho "x 1 1 200 1 x"\n' > "$shim/df"; chmod 0755 "$shim/df"
CUT_KEEP="$PATH"; PATH="$shim:$PATH" CUT_DIR="$work" CUT_AT=0 CUT_HOW=none; export CUT_DIR CUT_AT CUT_HOW
truncate -s 1M "$work/big.efi"; dd if="$work/B.efi" of="$work/big.efi" conv=notrunc status=none; up "$work/big.efi" "$(sha "$work/big.efi")"
PATH="$CUT_KEEP"; rm -f "$shim/df"
[ "$rc" = 1 ] && grep -q "refused: the boot partition has 4[0-9]* KiB for it, the new system needs 2048" <<<"$out" && [ "$t" = "$(tree)" ] &&
    pass "control: no room (200 KiB free and the other system's 256): refused, nothing changed" || fail "no room: rc $rc, '$out'"
counted 2-1; up "$B" "${S[B]}"
[ "$rc" = 1 ] && grep -q "refused: .*not marked good yet" <<<"$out" && [ "$t" = "$(tree)" ] && pass "control: the running system still on trial: refused, nothing changed" || fail "on trial: rc $rc, '$out'"

# A partition with no system at all: refused, nothing made.
rm -rf "$e"; mkdir -p "$e/EFI/BOOT"; started ""; up "$B" "${S[B]}"
if [ "$rc" = 1 ] && grep -q "refused: no EFI/BOOT/BOOTX64.EFI" <<<"$out" && [ -z "$(ls "$e/EFI/BOOT")" ]; then
    pass "control: a partition with no BOOTX64.EFI refused, nothing written"
else fail "control: no BOOTX64.EFI: rc $rc, '$out', left: $(ls "$e/EFI/BOOT")"; fi

# --- Controls: the judges see a wrong program ---------------------------------------------------------
lib="$root/usr/lib/arielos"
mutant() {   # $1 label, $2 file, $3 sed expression, then the judge: it must fail
    local label="$1" f="$2" x="$3"; shift 3
    cp "$f" "$work/kept"; sed -i "$x" "$f"
    if cmp -s "$f" "$work/kept"; then fail "control: $label: nothing was changed"
    elif r="$("$@")"; then fail "control: $label passed ($(tail -1 <<<"$r"))"
    else pass "control: $label is seen: $(head -1 <<<"${r:-its judge fails}" | cut -c1-150)"; fi
    cp "$work/kept" "$f"
}
mutant "a swap in two renames" "$lib/system-slots" 's,^    mv -f "$boot/BOOTX64.NEW" "$boot/BOOTX64.EFI" ,    mv "$boot/BOOTX64.EFI" "$boot/BOOTX64.OLD"; &,' \
    cuts old_pending "A" "A good" 0 "${good[@]}"
mutant "an update that removes the running system" "$root/usr/bin/ariel-update" 's,^ss_clear "$keep",ss_clear "",' cuts slots "A" "B 3" 1 "${upd[@]}"
mutant "a new system with no counter" "$root/usr/bin/ariel-update" 's, "$BL_TRIES" ||, ||,' cuts slots "A" "B 3" 1 "${upd[@]}"
mutant "an entry written before its file is on the drive" "$root/usr/bin/ariel-update" 's,"$part" && ss_sync,"$part",; s,^ss_remount,true,' \
    eval 'sed -i "s/ && ss_sync &&$/ \&\&/" "$lib/boot-loader"; order; r=$?; cp "$overlay/usr/lib/arielos/boot-loader" "$lib/boot-loader"; [ $r = 0 ]'

mutant "a reason of an earlier start said of the last" "$lib/system-slots" 's,^    \[ "$ss_a" = "$(bl_done "$1")" \] ||.*,,' why "2 launcher-ended" no-start

L="$lib/boot-loader"
was='s,^    cp "$2" "$3" .*,    mv -f "$2" "$3",'
mutant "a try given back by a rename" "$L" "$was" give
mutant "marked good by a rename" "$L" "$was" mark_good
mutant "the old entry removed before the new one is written" "$L" 's,^    cp "$2" "$3" .*,    cp "$2" "$work_t"; rm "$2"; cp "$work_t" "$3" \&\& ss_sync,; 1i work_t=/tmp/entry.$$' give
mutant "an entry taken for whole by its name" "$L" 's,^    grep -qxF "efi .*,    return 0,' mark_good
order_give() {   # the new entry is on the drive before the old one goes, and that before the end
    on_trial2; cut_run 0 none "$root/usr/lib/arielos/system-boot" again; synced "$work/trace" "^cp .*entries/" "^rm .*entries/" || { sed "s,$work,,g" "$work/trace" | paste -sd'|' -; return 1; }
}
if r="$(order_give)"; then pass "a try given back: the new entry is on the drive before the old one is removed"; else fail "the order of a try given back: $r"; fi
mutant "the old entry removed before the new one is on the drive" "$L" 's,^    cp "$2" "$3" && ss_sync,    cp "$2" "$3",' order_give
mutant "a failure after a try given back that costs nothing" "$lib/system-boot" 's,^            bl_take .*,            :,' late 2-1 2-1 "A 2"
mutant "a mark that could not be written, the earlier one left" "$lib/system-slots" 's,^    { echo "$ss_w" > .*,    { echo "$ss_w" > "$esp/w.tmp" \&\& mv "$esp/w.tmp" "$esp/ARIEL/SYSTEM/$1.why"; } 2>/dev/null \&\& ss_sync \&\& return 0; return 1,' no_mark

# --- 7. The rules of the copies and of the lock, each with it taken out -------------------------------------
faulty() { FAULT_ON="$1" FAULT_FILE="$2" CUT_DIR="$work" CUT_AT=0 CUT_HOW=none PATH="$shim:$PATH" "${@:3}"; }
bad_copy() {   # the update's copy is another on the drive
    slots; faulty "^cp .*/ARIEL/SYSTEM/" "$e/ARIEL/SYSTEM/${N[B]}.efi" up "$B" "${S[B]}"
    [ "$rc" = 1 ] && grep -q "refused: the copy on the boot partition hashes to" <<<"$out" && [ "$(choose)" = "A good" ] && keeps_a && only A && clean ||
        { echo "rc $rc, starts '$(choose)'"; return 1; }
}
bad_move() {   # $1 the command after which, $2 the file: the move's is another on the drive
    old_pending; faulty "$1" "$e/$2" sb good
    [ "$rc" = 1 ] && grep -q "do not read back: BOOTX64.EFI left as it was" <<<"$out" && [ "$(sha "$e/EFI/BOOT/BOOTX64.EFI")" = "${S[A]}" ] ||
        { echo "rc $rc, starts '$(choose)'"; return 1; }
}
moves=("the system's copy|^cp .*/ARIEL/SYSTEM/|ARIEL/SYSTEM/${N[A]}.efi" "the loader|^cp .*BOOTX64.NEW|EFI/BOOT/BOOTX64.NEW"
       "loader.conf|^cp .*BOOTX64.NEW|loader/loader.conf" "the entry|^mv .*entries/|loader/entries/arielos-${N[A]}.conf")
held() {   # another process has the lock
    slots; local t; t="$(tree)"; exec 7> "$root/run/ariel/update.lock"; flock 7; up "$B" "${S[B]}"; exec 7>&-
    [ "$rc" = 1 ] && grep -q "refused: another ariel-update is running" <<<"$out" && [ "$t" = "$(tree)" ] || { echo "rc $rc, starts '$(choose)'"; return 1; }
}
killed() {   # one killed at its fifth write, /run as it left it, then another
    slots; cut_run 5 before "${upd[@]}"; local r=$?
    flock -w 5 "$root/run/ariel/update.lock" true; up "$B" "${S[B]}"
    [ "$r" = 137 ] && [ "$rc" = 0 ] && [ "$(choose)" = "B 3" ] && only A B && clean || { echo "cut $r, then rc $rc: $out"; return 1; }
}
no_room() {   # the move with 200 KiB free
    old_pending; printf '#!/bin/sh\necho "x 1 1 200 1 x"\n' > "$shim/df"; chmod 0755 "$shim/df"
    faulty '^$' "" sb good; rm -f "$shim/df"
    [ "$rc" = 1 ] && grep -q "200 KiB free, a copy of the system needs" <<<"$out" && [ "$(sha "$e/EFI/BOOT/BOOTX64.EFI")" = "${S[A]}" ] && [ ! -e "$e/ARIEL/SYSTEM" ] ||
        { echo "rc $rc, starts '$(choose)'"; return 1; }
}
judge() { local label="$1" r; shift; if r="$("$@")"; then pass "control: $label"; else fail "$label: $r"; fi; }
judge "a copy that reads back wrong: refused, the running system the only one" bad_copy
for x in "${moves[@]}"; do IFS='|' read -r x_l x_on x_f <<<"$x"; judge "the move, $x_l reads back wrong: BOOTX64.EFI stays the system" bad_move "$x_on" "$x_f"; done
judge "another update at work: refused, nothing changed" held
judge "an update killed at work: the next one is done" killed
judge "the move with no room: refused, nothing copied" no_room
mutant "an update that does not read its copy back" "$root/usr/bin/ariel-update" 's,^\[ "$back" = "$want" \].*,,' bad_copy
back='s,^    { \[ "$(ss_hash "$esp/ARIEL/SYSTEM/$ss_new.efi")" = "$ss_old" \],    true || &,'
for x in "${moves[@]}"; do IFS='|' read -r x_l x_on x_f <<<"$x"; mutant "a move that reads nothing back ($x_l)" "$lib/system-slots" "$back" bad_move "$x_on" "$x_f"; done
mutant "an update without the lock" "$root/usr/bin/ariel-update" 's,^ss_lock 0 .*,,' held
mutant "a lock its owner's death leaves" "$lib/system-slots" 's,until flock -n 8;,until mkdir "$SS_LOCK.d" 2>/dev/null;,' killed
mutant "a move that does not ask for room" "$lib/system-slots" '/a copy of the system needs/d' no_room

# --- 8. The fonts on the boot partition --------------------------------------------------------------------
ram="$root/run/ariel/fonts"
font_slots() {   # the two systems, no light, a bold of another size, another version's bold
    "${1:-slots}"; mkdir -p "$e/ARIEL/fonts"; echo damaged > "$e/ARIEL/fonts/$f2"; echo other > "$e/ARIEL/fonts/$f3"
    echo /dev/fake > "$root/run/ariel/esp-dev"
}
good_in() { (cd "$1" 2>/dev/null && sha256sum -c --quiet "$work/fonts.good") > /dev/null 2>&1; }
fonts_in() { good_in "$e/ARIEL/fonts" && [ "$(cat "$e/ARIEL/fonts/$f3")" = other ] && [ "$(ls "$e/ARIEL/fonts" | wc -l)" = 3 ]; }
bf() { out="$(ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell "$lib/boot-fonts" 2>&1)"; rc=$?; }
font_slots; bf
[ "$rc" = 0 ] && fonts_in && [ ! -e "$ram" ] && keeps_a && only A O && clean && grep -q "^ARIEL-FONTS: ok written and read back" <<<"$out" &&
    pass "the fonts from the system's own file: the missing one and the one of another size, another version's kept" || fail "the fonts: rc $rc, '$out', $(ls "$e/ARIEL/fonts")"
t="$(tree)"; bf
[ "$rc" = 0 ] && grep -q "ok all 2 are on the boot partition" <<<"$out" && [ "$t" = "$(tree)" ] && pass "the next start: nothing written" || fail "the next start: rc $rc, '$out'"
font_slots old_layout; bf
[ "$rc" = 0 ] && fonts_in && [ "$(sha "$e/EFI/BOOT/BOOTX64.EFI")" = "${S[A]}" ] && pass "in 0.1.0's layout: from BOOTX64.EFI" || fail "0.1.0's layout: rc $rc, '$out'"
font_slots; exec 7> "$root/run/ariel/update.lock"; flock 7; t="$(tree)"
ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell "$lib/boot-fonts" > /dev/null 2>&1 7>&- & p=$!
sleep 2; waits=0; [ "$t" = "$(tree)" ] && kill -0 $p 2>/dev/null && waits=1; exec 7>&-; wait $p
[ "$?$waits" = 01 ] && fonts_in && pass "an update at work: waited for, then written" || fail "an update at work: waited $waits, $(ls "$e/ARIEL/fonts")"

font_cuts() {   # a cut before, inside and after every write: what starts, and every font under its name whole; the next start
    local n k how c why=""
    font_slots; cut_run 0 "" "$lib/boot-fonts"; n="$(wc -l < "$work/trace")"; cuts=0
    for k in $(seq "$n"); do for how in before inside after; do
        font_slots; cut_run "$k" "$how" "$lib/boot-fonts"; cuts=$((cuts + 1))
        for c in "$f1" "$f2"; do
            [ ! -e "$e/ARIEL/fonts/$c" ] || [ "$(cat "$e/ARIEL/fonts/$c")" = damaged ] || cmp -s "$e/ARIEL/fonts/$c" "$work/fonts/$c" || why+="$how $k: $c not whole; "
        done
        [ "$(choose)" = "A good" ] && keeps_a && only A O || why+="$how $k: the systems changed; "
        bf; [ "$rc" = 0 ] && fonts_in || why+="$how $k: the next start: $out; "
    done; done
    [ -z "$why" ] || { echo "$why"; return 1; }
}
no_ram_dir() { [ -z "$(ls "$ram" 2>/dev/null)" ]; }
no_place() {   # the boot partition with 2000 KiB free
    mkdir "$shim/df"; printf '#!/bin/sh\necho "x 9 9 2000 9%% /"\n' > "$shim/df/df"; chmod 0755 "$shim/df/df"
    font_slots; t="$(tree)"; out="$(PATH="$shim/df:$PATH" ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell "$lib/boot-fonts" 2>&1)"; rc=$?
    rm -r "$shim/df"
}
font_bad() {   # the bold damaged inside the system's file: it goes nowhere under its name
    font_slots; printf 'XXXX' | dd of="$e/ARIEL/SYSTEM/${N[A]}.efi" bs=1 seek=$(( $(stat -c %s "$work/A.efi") - 300 )) conv=notrunc status=none
    bf; [ "$rc" = 1 ] && [ "$(cat "$e/ARIEL/fonts/$f2")" = damaged ] && [ ! -e "$ram/$f2" ] && [ -z "$(find "$e" "$ram" -name '*.NEW' 2>/dev/null)" ] &&
        grep -q "ARIEL-FONTS: FAIL .*$f2.*A title that opens one stops" <<<"$out"
}
font_reread() {   # the drive keeps something else than it was given: the read-back sees it
    font_slots; FAULT_ON="sync .*ARIEL/fonts|sync -f" FAULT_FILE="$e/ARIEL/fonts/$f1.NEW" cut_run 0 "" "$lib/boot-fonts"
    [ ! -e "$e/ARIEL/fonts/$f1" ] && good_in "$ram"
}
why="$(font_cuts)" && pass "a power cut at every write of the fonts: the systems untouched, no font half made under its name, the next start puts them right" || fail "cuts: $why"
no_place
[ "$rc" = 0 ] && good_in "$ram" && [ "$t" = "$(tree)" ] && grep -q "FAIL not on the boot partition: .*2000 KiB free.*In RAM until the restart" <<<"$out" &&
    pass "no room: said, the partition as it was, the fonts in RAM" || fail "no room: rc $rc, '$out'"
judge "a font damaged in the system's file goes nowhere, and is named" font_bad
judge "a copy that reads back wrong: the fonts in RAM" font_reread
mutant "a boot-fonts that does not judge its copy" "$lib/boot-fonts" 's,\[ "$(ss_hash "$1/$name.NEW")" = "$sha" \] ||,true ||,' font_reread
font_cuts_quiet() { font_cuts > /dev/null; }
mutant "a boot-fonts that writes under the final name" "$lib/boot-fonts" 's,> "$1/$name.NEW" 2>/dev/null,> "$1/$name" 2>/dev/null; cp "$1/$name" "$1/$name.NEW",' font_cuts_quiet

# --- 9. A dropped session, and a title that holds the partition: with a mount that is a link made and removed ------------
s9="$work/s9"; rb="$s9/run"; b="$shim/s9"   # the programs of $b not in /dev/shm (noexec)
mkdir -p "$rb" "$b"
variant() {   # $1 name, $2 sed expression over the three programs: a root whose mounts are in $rb, /run and /proc $root's
    mkdir -p "$s9/$1"; cp -r "$root/usr" "$root/etc" "$s9/$1/"; ln -s "$root/run" "$root/proc" "$s9/$1/"
    sed -i "s|^SS_MNT=/run/ariel|SS_MNT=$rb|; s,/proc/mounts,$s9/mounts,; s,\[ -b ,[ -n ,; $2" \
        "$s9/$1/usr/bin/ariel-update" "$s9/$1/usr/lib/arielos/boot-fonts" "$s9/$1/usr/lib/arielos/system-slots" "$s9/$1/usr/lib/arielos/system-boot"
}
variant good ""
variant notrap '/^ *trap /d'
variant noend '/^# 7[.] Its entry/,/^bl_add/{/^trap /d}'
variant nojoin 's,^ss_join() {,&\n    ss_mount rw; return,'
variant noclear 's,^    while grep -q .* do$,    while false; do,'
variant noalone 's,^ss_alone() {,&\n    return 0,'
wrap() { { echo '#!/bin/bash'; cat; } > "$b/$1"; chmod 0755 "$b/$1"; }
# $HIT: "<program> <pattern> <signal>", sent once to the shell that started the program, when its arguments hold the pattern
hit='read -r p m s < "$HIT"; if [ "$p" = "${0##*/}" ] && [[ "$*" == *$m* ]]; then : > "$HIT"; kill -"$s" $PPID; sleep 0.1; fi'
wrap mount <<'T'
echo "mount $*" >> "$HIT.log"
d="${@: -1}"
[ -e "$HIT.stays" ] && [[ "$*" == *remount,ro* ]] && exit 1
[[ "$*" == *remount,* ]] && { [ -L "$d" ]; exit; }
[ -e "$HIT.held" ] && [[ "$*" != *"-o ro "* ]] && exit 1    # a title has it read only: EBUSY
[ -e "$HIT.other" ] && [[ "$*" == *"-o ro "* ]] && exit 1   # another program has it to write: EBUSY for a mount to read
[ -L "$d" ] && exit 1
rmdir "$d" && ln -s "$ESP" "$d" && echo "/dev/fake $d vfat" >> "${HIT%/*}/mounts"
T
wrap umount <<<"echo \"umount \$*\" >> \"\$HIT.log\"; [ -L \"\$1\" ] || exit 1; : > \"\${HIT%/*}/mounts\"; rm \"\$1\"; mkdir \"\$1\"; $hit; exit 0"
wrap cp <<<"head -c 1000 \"\$1\" > \"\$2\"; $hit; exec $(command -v cp) \"\$@\""
wrap mv <<<"$(command -v mv) \"\$@\"; $hit; exit 0"
[ "$shell" = sh ] || wrap sh <<<"exec $shell \"\$@\""
export HIT="$s9/hit" ESP="$e"
: > "$s9/mounts"
go() {   # $1 the variant, $2 the hit, $3 the output: closed, broken or nothing; sets rc, out
    local a=(env PATH="$b:$PATH" ARIEL_SYSTEM_ROOT="$s9/$1" $shell "$s9/$1/usr/bin/ariel-update" "$B" "${S[B]}")
    echo "$2" > "$HIT"
    case "${3:-}" in
        closed) "${a[@]}" >&- 2>/dev/null; rc=$?; out= ;;
        broken) { sleep 0.2; "${a[@]}" 2>/dev/null; echo $? > "$s9/rc"; } | true; rc="$(cat "$s9/rc")"; out= ;;
        *) out="$("${a[@]}" 2>&1)"; rc=$? ;;
    esac
}
left() {   # what a run left behind, "" when nothing
    local x n
    flock -n "$root/run/ariel/update.lock" true || echo lock
    for x in "$rb"/*-esp; do [ -L "$x" ] && echo "mount ${x##*/}"; done
    (cd "$e" && find . -iname '*.NEW' -o -name '*.OLD')
    for x in "$e"/ARIEL/SYSTEM/*.efi; do n="${x##*/}"; compgen -G "$e/loader/entries/arielos-${n%.efi}[+.]*" > /dev/null || echo "a file with no entry"; done
    for x in "$e"/loader/entries/arielos-*.conf; do n="$(sed -n 's/^efi //p' "$x")"; [ -f "$e$n" ] || echo "an entry with no file"; done
}
forget() { rm -rf "$rb"/*-esp; : > "$s9/mounts"; }
dropped() {   # $1 name, $2 the hit, $3 the output, $4 "ends" or "refused", $5 the disk
    font_slots "${5:-slots}"; go good "$2" "${3:-}"
    local l first="$rc $out" now; now="$(choose)"; l="$(left | tr '\n' ' ')"
    [ -s "$HIT" ] && [ "$2" != none ] && l="$l(the signal was not sent)"
    if [ -n "$l" ] || { [ "$4" = ends ] && ! { [ "${first%% *}" = 0 ] && [ "$now" = "B 3" ]; }; } ||
       { [ "$4" = refused ] && ! { [ "${first%% *}" = 1 ] && [ "$now" = "A good" ] && keeps_a; }; }; then
        fail "$1: rc $first, starts '$now', left: $l"; forget; return
    fi
    go good none
    if [ "$rc" = 0 ] && [ "$(choose)" = "B 3" ] && only A B && [ -z "$(left)" ]; then pass "$1: $4, nothing left; the next run goes through"
    else fail "$1, the next run: rc $rc, '$out', left: $(left)"; forget; fi
}
dropped "the output closed" none closed ends
dropped "the output a broken pipe" none broken ends
dropped "TERM in the middle of the system's copy" "cp ARIEL/SYSTEM TERM" "" refused
dropped "TERM between the system's unmount and its read-back" "umount update-esp TERM" "" refused
dropped "TERM as the new system's entry is written" "mv +3.conf TERM" "" ends
dropped "a broken pipe's signal as the entry is written" "mv +3.conf PIPE" "" ends
dropped "TERM as the loader takes BOOTX64.EFI's place, in the move from 0.1.0's layout" "mv BOOTX64.NEW TERM" "" ends old_layout
font_slots; go notrap "cp ARIEL/SYSTEM TERM"; l="$(left | tr '\n' ' ')"
[[ "$l" == *"mount update-esp"*"no entry"* ]] && pass "control: TERM in the system's copy without the traps leaves: $l" || fail "control: without the traps: rc $rc, left '$l'"
forget
font_slots; go noend "mv +3.conf TERM"; l="$(left | tr '\n' ' ')"
[[ "$l" == *"an entry with no file"* ]] && pass "control: TERM as the entry is written, the line that ignores signals removed, leaves: $l" || fail "control: TERM at the entry: rc $rc, left '$l'"
forget

# A title with a system font open: an update is refused; a new system is still marked good, or its tries would run out.
: > "$HIT.held"
font_slots; cp "$work/fonts/$f1" "$work/fonts/$f2" "$e/ARIEL/fonts/"; t="$(tree)"; go good none
[ "$rc" = 1 ] && grep -q "refused: .*does not mount (a title that is running may hold it" <<<"$out" && [ "$t" = "$(tree)" ] && [ -z "$(left)" ] &&
    pass "an update while a title holds a font: refused, said why, nothing changed" || fail "an update, the partition held: rc $rc, '$out', left: $(left)"
settle() {   # $1 the variant, the rest: system-boot's arguments
    echo none > "$HIT"; : > "$HIT.log"
    out="$(env PATH="$b:$PATH" ARIEL_SYSTEM_ROOT="$s9/$1" $shell "$s9/$1/usr/lib/arielos/system-boot" "${@:2}" 2>&1)"; rc=$?
}
trial() { counted 2-1; echo trial > "$R/system-pending"; echo /dev/fake > "$R/esp-dev"; t="$(tree)"; }
joined() { [ "$(grep -o 'remount,r[ow]\|^umount' "$HIT.log" | tr '\n' ' ')" = "remount,rw remount,ro umount " ] && [ -z "$(left)" ]; }
trial; settle good good
[ "$rc" = 0 ] && keeps_a && [ "$(choose)" = "A good" ] && joined && pass "a new system marked good while a title holds a font: the partition made writable for it, and read only again" || fail "good, the partition held: rc $rc, '$out', $(cat "$HIT.log")"
trial; settle good failed launcher-ended
[ "$rc" = 0 ] && [ "$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")" = "1 launcher-ended" ] && joined && pass "a failed start written down the same way" || fail "failed, the partition held: rc $rc, '$out', $(cat "$HIT.log")"
trial; : > "$HIT.stays"; settle good good; rm -f "$HIT.stays"
[ "$rc" = 0 ] && grep -q "^ARIEL-SYSTEM: the boot partition /dev/fake could not be made read only again" "$R/init.log" && pass "the partition not made read only again: said" ||
    fail "a refused remount,ro: rc $rc, '$out', $(cat "$R/init.log")"
forget
font_run() { echo none > "$HIT"; out="$(env PATH="$b:$PATH" ARIEL_SYSTEM_ROOT="$s9/$1" $shell "$s9/$1/usr/lib/arielos/boot-fonts" 2>&1)"; rc=$?; }
font_slots; font_run good
[ "$rc" = 0 ] && good_in "$ram" && [ -z "$(left)" ] && grep -q "FAIL not on the boot partition: .*a title that is running may hold it.*In RAM" <<<"$out" &&
    pass "the fonts while a title holds the partition: in RAM for this start" || fail "the fonts, the partition held: rc $rc, '$out', left: $(left)"
trial; settle nojoin good
[ "$rc" = 1 ] && [ "$t" = "$(tree)" ] && pass "control: without joining the title's mount the system stays on trial: ${out#ARIEL-SYSTEM: }" || fail "control: no join: rc $rc, '$out'"
forget
font_slots old_layout; echo move > "$R/system-pending"; t="$(tree)"; settle good good
[ "$rc" = 1 ] && [ "$t" = "$(tree)" ] && pass "the move from 0.1.0's layout reads back from the drive: left for the next start" || fail "the move, the partition held: rc $rc, '$out'"
rm -f "$HIT.held"

# What a program killed at work left mounted is cleared by each of the others: they use one folder.
killed_mount() { forget; font_slots; ln -s "$e" "$rb/update-esp"; echo "/dev/fake $rb/update-esp vfat" > "$s9/mounts"; }
killed_mount; font_run good; r1="$rc"; f=0; fonts_in && [ -z "$(left)" ] && f=1
killed_mount; go good none
[ "$r1$f$rc" = 010 ] && [ "$(choose)" = "B 3" ] && [ -z "$(left)" ] && pass "a mount that a killed program left: boot-fonts and ariel-update clear it and do their work" || fail "a mount left: $r1 $f, rc $rc, '$out', left: $(left)"
forget; killed_mount; font_run noclear; r1="$rc"; fonts_in && r1=0; go noclear none
[ "$r1$rc" = 11 ] && pass "control: without the clearing both are refused: $(cut -c1-90 <<<"$out")" || fail "control: a mount left, not cleared: $r1 $rc, '$out'"
forget
# Another program's mount to write keeps the partition's files in memory: nothing could be read back from the drive.
: > "$HIT.other"
font_slots; t="$(tree)"; go good none
[ "$rc" = 1 ] && grep -q "refused: the boot partition /dev/fake does not mount to be read (another program" <<<"$out" && [ "$t" = "$(tree)" ] && [ -z "$(left)" ] &&
    pass "an update beside another program's mount to write: refused, nothing changed" || fail "another's mount: rc $rc, '$out', left: $(left)"
font_run good
[ "$rc" = 0 ] && good_in "$ram" && ! fonts_in && [ -z "$(left)" ] && pass "the fonts beside it: in RAM for this start" || fail "the fonts beside another's mount: rc $rc, '$out', left: $(left)"
font_slots; go noalone none
[ "$rc" = 0 ] && grep -q "^ARIEL-UPDATE: done" <<<"$out" && pass "control: without asking who else has it, the update says done on a read-back from memory" || fail "control: noalone: rc $rc, '$out'"
rm -f "$HIT.other"

# Usage.
slots; up
[ "$rc" = 2 ] && pass "no argument: usage, exit 2" || fail "no argument: rc $rc, '$out'"

echo "update-test: $bad failure(s)"
[ "$bad" = 0 ]
