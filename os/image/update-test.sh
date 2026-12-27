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
# Which system starts is judged by a model of the boot loader's rule (choose() below; systemd v256.17,
# src/boot/efi/boot.c:1674-1726, as research/system-update-loader.md, section 3, read it).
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
    local f="$e/EFI/BOOT/BOOTX64.EFI" c base left num file best=""
    [ -f "$f" ] || { echo "nothing: no BOOTX64.EFI"; return; }
    if [ "$(sha "$f")" != "$loader_sha" ]; then echo "$(letter "$f") good"; return; fi
    for c in "$e"/loader/entries/arielos-*.conf; do
        [ -f "$c" ] || continue
        file="$e$(sed -n 's/^efi //p' "$c")"
        [ -f "$file" ] && [ "$file" != "$e" ] || continue        # boot.c:1509-1513: dropped
        base="${c##*/}"; base="${base%.conf}"; left=good
        case "$base" in *+*) left="${base##*+}"; left="${left%%-*}" ;; esac
        num="$(sed -n 's/^version //p' "$c")"
        best+="$([ "$left" = 0 ] && echo 0 || echo 1) $num $(letter "$file") $left"$'\n'
    done
    [ -n "$best" ] || { echo "nothing: no entry"; return; }
    sort -k1,1nr -k2,2nr <<<"$best" | grep . | head -1 | cut -d' ' -f3-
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
# middle (cp: half the bytes) or after it. FAULT_ON (a regular expression) and FAULT_FILE: after that command
# the file's first 4 bytes are others, as a drive that keeps something else than it was given.
shim="$(mktemp -d)"   # not in $work: /dev/shm is noexec in a container
for c in cp mv rm mkdir sync; do
    real="$(command -v "$c")"
    cat > "$shim/$c" <<T
#!/bin/bash
echo "$c \$*" >> "\$CUT_DIR/trace"
n=\$(wc -l < "\$CUT_DIR/trace")
if [ "\$n" = "\$CUT_AT" ] && [ "\$CUT_HOW" != after ]; then
    [ "\$CUT_HOW" = inside ] && [ $c = cp ] && head -c \$(( \$(stat -c %s "\$1") / 2 )) "\$1" > "\$2"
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
# must keep its entry (1), then the script and its arguments, from $root. Prints what was wrong; the last
# line counts.
cuts() {
    local disk="$1" may="$2" end="$3" keep="$4" at how r c k=0 wrong=0 last=0; shift 4
    for how in before inside after; do
        at=1
        while :; do
            "$disk"; cut_run "$at" "$how" "$@"; r=$?
            [ "$r" = 137 ] || break
            k=$((k + 1)); c="$(choose)"
            if [ "$c" != "$end" ] && ! grep -qw "${c%% *}" <<<"$may"; then echo "cut $how write $at ($(tail -1 "$work/trace" | sed "s,$work,,g")): starts '$c'"; wrong=$((wrong + 1)); fi
            if [ "$keep" = 1 ] && ! keeps_a; then echo "cut $how write $at: A changed"; wrong=$((wrong + 1)); fi
            # the next start: what the loader chose, then the same command
            case "$c" in
                "$end") ;;
                *)  [ "$keep" = 1 ] && started "${N[A]}" || { [ "$(sha "$e/EFI/BOOT/BOOTX64.EFI")" = "$loader_sha" ] && started "${N[A]}" || started ""; }
                    [ -s "$root/run/ariel/system-pending" ] || [ "$1" != "$root/usr/lib/arielos/system-boot" ] || sb boot >/dev/null
                    ARIEL_SYSTEM_ROOT="$root" ARIEL_UPDATE_ESP="$e" $shell "$@" > "$work/again.out" 2>&1
                    if [ "$(choose)" != "$end" ] || ! clean; then echo "cut $how write $at, then again: '$(choose)', $(tr '\n' ' ' < "$work/again.out")"; wrong=$((wrong + 1)); fi ;;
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
again() {   # $1 the counter, $2 what it becomes
    counted "$1"; sb boot; sb began; sb again
    [ "$rc" = 0 ] && [ "$(ls "$bl" | grep -c "^arielos-${N[A]}[+.]")" = 1 ] && [ -f "$bl/arielos-${N[A]}+$2.conf" ] && [ ! -e "$R/system-pending" ] &&
        [ ! -e "$e/ARIEL/SYSTEM/${N[A]}.why" ] && [ "$(choose)" = "A ${2%%-*}" ] && pass "a try given back: +$1 is +$2" || fail "again from $1: rc $rc, '$out', $(ls "$bl")"
}
again 2-1 3; again 1-2 2-1; again 0-3 1-2
t="$(tree)"; sb again; [ "$rc" = 0 ] && [ "$t" = "$(tree)" ] && pass "control: given back twice in one start: nothing written" || fail "again twice: rc $rc, '$out'"
echo trial > "$R/system-pending"; mv "$bl/arielos-${N[A]}+1-2.conf" "$bl/arielos-${N[A]}+3.conf"; t="$(tree)"; sb again
[ "$rc" = 1 ] && [ "$t" = "$(tree)" ] && pass "control: with no start used nothing can be given back" || fail "again at +3: rc $rc, '$out'"
slots; t="$(tree)"; sb boot; sb began; sb again; sb failed launcher-ended
[ "$rc" = 0 ] && [ "$t" = "$(tree)" ] && pass "a good system: began, again and failed write nothing" || fail "a good system's marks: rc $rc, '$out'"
on_trial() { counted 0-3; echo trial > "$R/system-pending"; }
if r="$(MIN=3 cuts on_trial "A O" "A 1" 0 "$root/usr/lib/arielos/system-boot" again)"; then pass "a cut at every write of a try given back: a system starts, and the try is back after ($r)"
else fail "a cut in a try given back: $r"; fi

# Why the system that came back's predecessor failed: O was put after A and used its starts; $1 what its last start left.
why() {   # $1 the .why file's text ("none"), $2 the reason expected
    slots; sed -i 's/^version 4/version 6/' "$e/loader/entries/arielos-${N[O]}.conf"
    mv "$e/loader/entries/arielos-${N[O]}.conf" "$e/loader/entries/arielos-${N[O]}+0-3.conf"
    [ "$1" = none ] || printf '%s' "$1" > "$e/ARIEL/SYSTEM/${N[O]}.why"
    sb boot; r="$(sed -n 's/^why=//p' "$R/system-returned")"
    [ "$r" = "$2" ] || { echo "'$1' is said to be '$r', not '$2'"; return 1; }
}
for x in "3 launcher-ended|launcher-ended" "3 launcher-hung|launcher-hung" "3 began|unknown" "2 launcher-ended|no-start" "none|no-start" "|unknown" "3 nonsense|unknown"; do
    if why "${x%|*}" "${x##*|}"; then pass "why it failed: its last start left '${x%|*}': $r"; else fail "why: '${x%|*}' gives '$r', not '${x##*|}'"; fi
done
words() {   # what the failing system itself writes, start 2 of 3
    counted 1-2; sb boot; sb began; local a; a="$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")"; sb failed launcher-hung
    [ "$rc" = 0 ] && [ "$a" = "2 began" ] && [ "$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")" = "2 launcher-hung" ] && [ "$(choose)" = "A 1" ]
}
words && pass "a counted start leaves its number and how far it got" || fail "the words: '$(cat "$e/ARIEL/SYSTEM/${N[A]}.why")', '$out'"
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

# Usage.
slots; up
[ "$rc" = 2 ] && pass "no argument: usage, exit 2" || fail "no argument: rc $rc, '$out'"

echo "update-test: $bad failure(s)"
[ "$bad" = 0 ]
