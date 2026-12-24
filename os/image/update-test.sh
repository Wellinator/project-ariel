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

# A partition with no system at all: refused, nothing made.
rm -rf "$e"; mkdir -p "$e/EFI/BOOT"
run "$e" "$work/new.efi" "$new_sha"
if [ "$rc" = 1 ] && grep -q "refused: no EFI/BOOT/BOOTX64.EFI" <<<"$out" && [ -z "$(ls "$e/EFI/BOOT")" ]; then
    pass "control: a partition with no BOOTX64.EFI refused, nothing written"
else fail "control: no BOOTX64.EFI: rc $rc, '$out', left: $(ls "$e/EFI/BOOT")"; fi

# Usage.
run "$e"
[ "$rc" = 2 ] && pass "no argument: usage, exit 2" || fail "no argument: rc $rc, '$out'"

echo "update-test: $bad failure(s)"
[ "$bad" = 0 ]
