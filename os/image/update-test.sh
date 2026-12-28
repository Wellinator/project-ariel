#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The system update (usr/bin/ariel-update) on a fake boot partition, offline. Run by
# `os/build.sh selftest` (check 17) in the builder. The fake partition is a directory given as
# ARIEL_UPDATE_ESP: nothing is mounted, so the read-back here comes from the same directory
# (the unmount / mount around it, and a real FAT partition, are QEMU's and the board's).
#
#   update-test.sh [SCRIPT]   (default: the rootfs overlay's usr/bin/ariel-update)
#
# Judged:
#   1  a new system with its hash as the argument: exit 0, BOOTX64.EFI is the new file byte for
#      byte, no BOOTX64.NEW or BOOTX64.OLD left, the other files of the partition unchanged
#   2  the hash taken from FILE.sha256 (sha256sum's format): the same
#   3  the same system again: "nothing to do", exit 0
#   4  an interrupted swap (BOOTX64.OLD and BOOTX64.NEW, no BOOTX64.EFI): the old one is put
#      back, then the update goes through
#   5  the fonts (sdk/PROPOSAL-font.md, Amendment 1; usr/lib/arielos/boot-fonts beside the script): with a list beside
#      the new system the missing and the damaged one are written, one of another version is left alone, no
#      .NEW stays; the same again writes nothing, its files not needed; no list is said. Controls, each with the
#      old system and every font as they were: a font missing and not given, one given damaged, no room, a name that leaves the
#      folder.
#   6  the lock and the mount, on a copy of both programs whose /run/ariel is a folder and whose mount and umount are a link made
#      and removed: with the output closed the update ends; with it a broken pipe, or a TERM in the middle of each copy or
#      between the unmount and the read-back, it is refused; a TERM or a broken pipe in the swap does not stop it. After each no lock, mount,
#      .NEW or .OLD is left, and the next run goes through. Another run's lock is not removed. Controls: the same without the traps
#      leaves the lock and the mount; without the line that ignores signals at the swap BOOTX64.EFI is lost.
# Controls, each must exit 1 with BOOTX64.EFI the old file byte for byte and no BOOTX64.NEW:
# a wrong hash; a file cut to half (its hash the whole file's); no hash at all; a hash that is
# not hexadecimal; a file that does not start with MZ (its own hash given); a missing file; a
# partition with no BOOTX64.EFI.
#
# ARIEL_SH: the shell that runs the script (default sh). The selftest passes the image's own
# busybox through the target's loader when the build tree has it.
set -uo pipefail
shell="${ARIEL_SH:-sh}"
echo "update-test: shell '$shell'"
script="${1:-/work/os/br2-external/board/arielos/rootfs-overlay/usr/bin/ariel-update}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
bad=0
pass() { echo "PASS update: $*"; }
fail() { echo "FAIL update: $*"; bad=$((bad + 1)); }

mk() {   # $1 file, $2 seed: an "EFI program" of 2 MiB, MZ first
    { printf 'MZ'; head -c $((2 * 1024 * 1024)) /dev/zero | tr '\0' "$2"; } > "$1"
}
esp() {   # $1 dir: a fake boot partition holding the old system
    rm -rf "$1"; mkdir -p "$1/EFI/BOOT" "$1/ARIEL"
    cp "$work/old.efi" "$1/EFI/BOOT/BOOTX64.EFI"
    echo "ssh-ed25519 AAAA test" > "$1/ARIEL/authorized_keys"
}
run() {   # $1 esp, the rest: ariel-update's arguments; sets out, rc
    local e="$1"; shift
    out="$(ARIEL_UPDATE_ESP="$e" $shell "$script" "$@" 2>&1)"; rc=$?
}
sha() { sha256sum "$1" | cut -d' ' -f1; }
clean() { [ ! -e "$1/EFI/BOOT/BOOTX64.NEW" ] && [ ! -e "$1/EFI/BOOT/BOOTX64.OLD" ]; }
is() { cmp -s "$1/EFI/BOOT/BOOTX64.EFI" "$2"; }

mk "$work/old.efi" a
mk "$work/new.efi" b
new_sha="$(sha "$work/new.efi")"
e="$work/esp"

# 1. The hash as the argument.
esp "$e"
run "$e" "$work/new.efi" "$new_sha"
if [ "$rc" = 0 ] && is "$e" "$work/new.efi" && clean "$e" &&
   [ "$(cat "$e/ARIEL/authorized_keys")" = "ssh-ed25519 AAAA test" ] && grep -q "^ARIEL-UPDATE: done" <<<"$out"; then
    pass "the new system swapped in, nothing left beside it: '$(tail -n 1 <<<"$out" | cut -c1-70)...'"
else fail "the update: rc $rc, '$out'"; fi

# 3. The same system again.
run "$e" "$work/new.efi" "$new_sha"
if [ "$rc" = 0 ] && grep -q "nothing to do" <<<"$out" && is "$e" "$work/new.efi" && clean "$e"; then
    pass "the same system again: nothing to do"
else fail "the same system again: rc $rc, '$out'"; fi

# 2. The hash from FILE.sha256, upper case accepted.
esp "$e"
(cd "$work" && sha256sum new.efi > new.efi.sha256)
run "$e" "$work/new.efi"
if [ "$rc" = 0 ] && is "$e" "$work/new.efi" && clean "$e"; then pass "the hash read from FILE.sha256"
else fail "FILE.sha256: rc $rc, '$out'"; fi
rm -f "$work/new.efi.sha256"
esp "$e"
run "$e" "$work/new.efi" "$(tr 'a-f' 'A-F' <<<"$new_sha")"
if [ "$rc" = 0 ] && is "$e" "$work/new.efi"; then pass "an upper case hash"
else fail "an upper case hash: rc $rc, '$out'"; fi

# 4. An interrupted swap.
esp "$e"
mv "$e/EFI/BOOT/BOOTX64.EFI" "$e/EFI/BOOT/BOOTX64.OLD"
head -c 1000 "$work/new.efi" > "$e/EFI/BOOT/BOOTX64.NEW"
run "$e" "$work/new.efi" "$new_sha"
if [ "$rc" = 0 ] && grep -q "interrupted update found" <<<"$out" && is "$e" "$work/new.efi" && clean "$e"; then
    pass "an interrupted swap: the old system put back, then the update"
else fail "an interrupted swap: rc $rc, '$out'"; fi

control() {   # $1 name, $2 expected text, the rest: arguments
    local name="$1" text="$2"; shift 2
    esp "$e"
    run "$e" "$@"
    if [ "$rc" = 1 ] && grep -q "refused: .*$text" <<<"$out" && is "$e" "$work/old.efi" && clean "$e"; then
        pass "control: $name refused, the old system in place"
    else fail "control: $name: rc $rc, '$out'"; fi
}
head -c $((1024 * 1024)) "$work/new.efi" > "$work/half.efi"
{ printf 'XX'; head -c 4096 /dev/zero; } > "$work/notefi.bin"
control "a wrong hash" "not to the SHA-256 given" "$work/new.efi" "$(sha "$work/old.efi")"
control "a file cut to half" "not to the SHA-256 given" "$work/half.efi" "$new_sha"
control "no hash" "no SHA-256 given" "$work/new.efi"
control "a hash that is not hexadecimal" "not hexadecimal" "$work/new.efi" "${new_sha%?}z"
control "a file with no MZ" "not an EFI program" "$work/notefi.bin" "$(sha "$work/notefi.bin")"
control "a missing file" "no file" "$work/absent.efi" "$new_sha"

# 5. The fonts.
mkdir -p "$work/fonts"
f1=A-Light-11111111.ttc; f2=A-Bold-22222222.ttc; f3=A-Bold-33333333.ttc
head -c 300000 /dev/zero | tr '\0' l > "$work/fonts/$f1"; head -c 300000 /dev/zero | tr '\0' b > "$work/fonts/$f2"
(cd "$work/fonts" && sha256sum "$f1" "$f2") > "$work/new.fonts"
font_esp() {   # the old system, a damaged bold, another version's bold
    esp "$e"; mkdir -p "$e/ARIEL/fonts"; echo damaged > "$e/ARIEL/fonts/$f2"; echo other > "$e/ARIEL/fonts/$f3"
}
fonts_are() { (cd "$e/ARIEL/fonts" && cat ./* | sha256sum && ls); }
font_esp
run "$e" "$work/new.efi" "$new_sha"
if [ "$rc" = 0 ] && is "$e" "$work/new.efi" && (cd "$e/ARIEL/fonts" && sha256sum -c --quiet "$work/new.fonts") &&
   [ "$(cat "$e/ARIEL/fonts/$f3")" = other ] && [ "$(ls "$e/ARIEL/fonts" | wc -l)" = 3 ]; then
    pass "the fonts of the new system: the missing and the damaged one written, another version's kept"
else fail "the fonts: rc $rc, '$out', $(ls "$e/ARIEL/fonts")"; fi
mv "$work/fonts" "$work/fonts-away"
run "$e" "$work/new.efi" "$new_sha"
if [ "$rc" = 0 ] && grep -q "fonts: all 2 are on the boot partition" <<<"$out" && ! grep -q " written$" <<<"$out"; then
    pass "the same fonts again: nothing written, none needed beside the list"
else fail "the same fonts again: rc $rc, '$out'"; fi
font_control() {   # $1 name, $2 expected text; the fonts and the list as the caller made them
    font_esp; local before; before="$(fonts_are)"
    run "$e" "$work/new.efi" "$new_sha"
    if [ "$rc" = 1 ] && grep -q "refused: .*$2" <<<"$out" && is "$e" "$work/old.efi" && clean "$e" && [ "$(fonts_are)" = "$before" ]; then
        pass "control: $1 refused, the old system and the fonts as they were"
    else fail "control: $1: rc $rc, '$out'"; fi
}
font_control "a font missing and not given" "was not sent"
cp -r "$work/fonts-away" "$work/fonts"; echo x >> "$work/fonts/$f1"
font_control "a font given damaged" "does not hash to the list"
rm -rf "$work/fonts"; mv "$work/fonts-away" "$work/fonts"
mkdir -p "$work/bin"; printf '#!/bin/sh\necho "Filesystem 1K-blocks Used Available Use%% Mounted on"; echo "x 9 9 2000 9%% /"\n' > "$work/bin/df"; chmod 0755 "$work/bin/df"
real_path="$PATH"; PATH="$work/bin:$PATH"
font_control "a boot partition with no room" "the fonts and the new system need"
PATH="$real_path"
cp "$work/new.fonts" "$work/new.fonts.good"; sed -i "s|  $f1|  ../../EFI/BOOT/BOOTX64.EFI|" "$work/new.fonts"
font_control "a list whose name leaves the folder" "not a font's name"
rm -f "$work/new.fonts" "$work/new.fonts.good"
esp "$e"; run "$e" "$work/new.efi" "$new_sha"
if [ "$rc" = 0 ] && grep -q "no .*new.fonts: the fonts on the boot partition are not checked" <<<"$out"; then
    pass "no list beside the new system: said, the update goes on"
else fail "no list: rc $rc, '$out'"; fi

# A partition with no system at all: refused, nothing made.
rm -rf "$e"; mkdir -p "$e/EFI/BOOT"
run "$e" "$work/new.efi" "$new_sha"
if [ "$rc" = 1 ] && grep -q "refused: no EFI/BOOT/BOOTX64.EFI" <<<"$out" && [ -z "$(ls "$e/EFI/BOOT")" ]; then
    pass "control: a partition with no BOOTX64.EFI refused, nothing written"
else fail "control: no BOOTX64.EFI: rc $rc, '$out', left: $(ls "$e/EFI/BOOT")"; fi

# 6. A dropped session, the lock and the mount.
s6="$work/s6"; rb="$s6/run"; b="$s6/bin"
mkdir -p "$s6/good/bin" "$s6/good/lib/arielos" "$rb" "$b"
moved() { sed "s|/run/ariel|$rb|g; s|\[ -b |[ -n |" "$1" > "$2"; }     # a file is no block device here
moved "$script" "$s6/good/bin/ariel-update"
moved "$(dirname "$script")/../lib/arielos/boot-fonts" "$s6/good/lib/arielos/boot-fonts"
cp -r "$s6/good" "$s6/notrap"; sed -i '/^ *trap /d' "$s6/notrap/bin/ariel-update" "$s6/notrap/lib/arielos/boot-fonts"
cp -r "$s6/good" "$s6/noswap"; sed -i '/^# 4\. The swap/,/^if mv/{/^trap /d}' "$s6/noswap/bin/ariel-update"
echo /dev/fake > "$rb/esp-dev"
wrap() { { echo '#!/bin/bash'; cat; } > "$b/$1"; chmod 0755 "$b/$1"; }
# $HIT: "<program> <pattern> <signal>", sent once to the shell that started the program, when its arguments hold the pattern
hit='read -r p m s < "$HIT"; if [ "$p" = "${0##*/}" ] && [[ "$*" == *$m* ]]; then : > "$HIT"; kill -"$s" $PPID; sleep 0.1; fi'
wrap mount <<<'[ -L "${@: -1}" ] && exit 1; rmdir "${@: -1}" && ln -s "$ESP" "${@: -1}"'
wrap umount <<<"[ -L \"\$1\" ] || exit 1; rm \"\$1\"; mkdir \"\$1\"; $hit; exit 0"
wrap cp <<<"head -c 1000 \"\$1\" > \"\$2\"; $hit; exec $(command -v cp) \"\$@\""
wrap mv <<<"$(command -v mv) \"\$@\"; $hit; exit 0"
[ "$shell" = sh ] || wrap sh <<<"exec $shell \"\$@\""
export HIT="$s6/hit" ESP="$e"
go() {   # $1 good, notrap or noswap, $2 the hit, $3 the output: closed, broken or nothing; sets rc, out
    echo "$2" > "$HIT"
    case "${3:-}" in
        closed) PATH="$b:$PATH" $shell "$s6/$1/bin/ariel-update" "$work/new.efi" "$new_sha" >&- 2>/dev/null; rc=$?; out= ;;
        broken) { sleep 0.2; PATH="$b:$PATH" $shell "$s6/$1/bin/ariel-update" "$work/new.efi" "$new_sha" 2>/dev/null; echo $? > "$s6/rc"; } | true
                rc="$(cat "$s6/rc")"; out= ;;
        *) out="$(PATH="$b:$PATH" $shell "$s6/$1/bin/ariel-update" "$work/new.efi" "$new_sha" 2>&1)"; rc=$? ;;
    esac
}
left() {   # what a run left behind, "" when nothing
    [ -e "$rb/update.lock" ] && echo lock
    for x in "$rb"/*-esp; do [ -L "$x" ] && echo "mount ${x##*/}"; done
    (cd "$e" && find . -name '*.NEW' -o -name '*.OLD')
}
forget() { rm -rf "$rb/update.lock" "$rb"/*-esp; }
new_fonts() { (cd "$work/fonts" && sha256sum "$f1" "$f2") > "$work/new.fonts"; }
is_new() { is "$e" "$work/new.efi" && (cd "$e/ARIEL/fonts" && sha256sum -c --quiet "$work/new.fonts" 2>/dev/null); }
new_fonts
dropped() {   # $1 name, $2 the hit, $3 the output, $4 "ends" or "refused"
    font_esp; go good "$2" "${3:-}"
    local l first="$rc $out" sys=old; l="$(left | tr '\n' ' ')"
    is "$e" "$work/new.efi" && sys=new
    [ -s "$HIT" ] && [ "$2" != none ] && l="$l(the signal was not sent)"
    if [ -n "$l" ] || { [ "$4" = ends ] && ! { [ "${first%% *}" = 0 ] && is_new; }; } ||
       { [ "$4" = refused ] && ! { [ "${first%% *}" = 1 ] && is "$e" "$work/old.efi"; }; }; then
        fail "$1: rc $first, the $sys system, left: $l"; forget; return
    fi
    go good none
    if [ "$rc" = 0 ] && is_new && [ -z "$(left)" ]; then pass "$1: $4, nothing left; the next run goes through"
    else fail "$1, the next run: rc $rc, '$out', left: $(left)"; forget; fi
}
dropped "the output closed" none closed ends
dropped "the output a broken pipe" none broken refused
dropped "TERM in the middle of a font's copy" "cp $f1.NEW TERM" "" refused
dropped "HUP in the middle of a font's copy" "cp $f2.NEW HUP" "" refused
dropped "TERM between the fonts' unmount and their read-back" "umount fonts-esp TERM" "" refused
dropped "TERM in the middle of the system's copy" "cp BOOTX64.NEW TERM" "" refused
dropped "TERM between the system's unmount and its read-back" "umount update-esp TERM" "" refused
dropped "TERM between the swap's two renames" "mv BOOTX64.OLD TERM" "" ends
dropped "a broken pipe's signal between the swap's two renames" "mv BOOTX64.OLD PIPE" "" ends
for c in "a broken pipe|none|broken" "TERM in the middle of a font's copy|cp $f1.NEW TERM|" "TERM in the middle of the system's copy|cp BOOTX64.NEW TERM|"; do
    IFS='|' read -r name h o <<<"$c"
    font_esp; go notrap "$h" "$o"; l="$(left | tr '\n' ' ')"
    if [[ "$l" == *lock*mount* ]]; then pass "control: $name without the traps leaves: $l"; else fail "control: $name without the traps: rc $rc, left '$l'"; fi
    forget
done
font_esp; go noswap "mv BOOTX64.OLD TERM"
if [ ! -e "$e/EFI/BOOT/BOOTX64.EFI" ]; then pass "control: TERM in the swap, its line that ignores signals removed: no BOOTX64.EFI is left"
else fail "control: TERM in the swap: rc $rc, '$out'"; fi
forget
font_esp; mkdir "$rb/update.lock"; go good none
if [ "$rc" = 1 ] && grep -q "another update is running" <<<"$out" && [ "$(left)" = lock ] && is "$e" "$work/old.efi"; then
    pass "control: another run's lock refuses, and is not removed"
else fail "another run's lock: rc $rc, '$out', left: $(left)"; fi
forget; rm -f "$work/new.fonts"

# Usage.
run "$e"
[ "$rc" = 2 ] && pass "no argument: usage, exit 2" || fail "no argument: rc $rc, '$out'"

echo "update-test: $bad failure(s)"
[ "$bad" = 0 ]
