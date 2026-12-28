#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# ariel-run as the image carries it (package ariel-run) and the image's titles.conf that runs it,
# in the builder on the CPU only (no device is ever opened, no title code runs):
#
#   1. ariel-run under the target's own loader and libraries with every symbol bound at start
#      (LD_BIND_NOW): no argument gives its usage line and exit 1, so each NEEDED library (FFmpeg
#      8.1.3, OpenSSL 3, libdrm) loads and defines every name ariel-run takes from it.
#   2. The loader's only TLS symbol is the title's block g_title_tls (system/Makefile's check, on
#      the unstripped program of the build directory: a __thread elsewhere moves the block off
#      the thread pointer and every run is refused).
#   3. The installed titles.conf's "game =" line names files the image has: its program and its
#      --names table, relative to /system/ariel (the launcher's directory).
#   4. A fake title folder (an empty eboot.bin, a param.json with a name; no game file) in
#      <root>/user/app, the launcher's default library (ARIEL_ROOT, system/libs/root_rule.h), is
#      listed by ariel_launcher --dump with the installed titles.conf: 1 title from the folder,
#      3 in all.
#   5. ariel-run --check-fonts from the target's tree: its 12 small fonts open, and each CJK font, which no
#      boot partition gives here, is named as not opened, exit 1. Control: one byte of a small font changed is seen.
#   Controls: ariel-run without /usr/lib on the library path must not load; the same folder with
#   the titles.conf minus its "game =" line is not listed (the launcher's "not listed" line, 2
#   titles); a TLS symbol count of the check run on the launcher (no TLS) must fail.
#
# Usage (os/build.sh selftest): run-test.sh <Buildroot output dir>. Prints PASS / FAIL lines; exit
# 0 when none failed. Writes only under a temporary directory.
set -uo pipefail
out="${1:?usage: run-test.sh <buildroot output dir>}"
t="$out/target"
sys="$t/system/ariel"
built="$out/build/ariel-run/system/ariel-run"
bad=0
pass() { echo "PASS ariel-run: $*"; }
fail() { echo "FAIL ariel-run: $*"; bad=$((bad+1)); }
on_target() { "$t/lib/ld-linux-x86-64.so.2" --library-path "$t/lib:$t/usr/lib" "$@"; }

for f in "$sys/system/ariel-run" "$sys/system/libs/nid_names.tsv" "$sys/shell/ariel_launcher" "$built"; do
    [ -e "$f" ] || { echo "FAIL ariel-run: $f missing (run 'os/build.sh build' first)"; exit 1; }
done
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
cd "$sys" || exit 1

# 1. Loaded with every symbol bound: the usage line, exit 1.
msg="$(LD_BIND_NOW=1 on_target system/ariel-run 2>&1)"; rc=$?
if [ "$rc" = 1 ] && grep -q '^usage: .* --load-only' <<<"$msg"; then
    pass "loads under the target's loader with every symbol bound (LD_BIND_NOW), usage line, exit 1"
else
    fail "ariel-run under the target's loader (exit $rc)"; echo "$msg" | tail -5
fi
# Control: without /usr/lib (FFmpeg, OpenSSL, libdrm) it must not load.
msg="$(LD_BIND_NOW=1 "$t/lib/ld-linux-x86-64.so.2" --library-path "$t/lib" system/ariel-run 2>&1)"; rc=$?
if [ "$rc" != 0 ] && grep -q 'error while loading shared libraries' <<<"$msg"; then
    pass "control: without /usr/lib it does not load ($(grep -o 'lib[a-z_]*\.so\.[0-9]*' <<<"$msg" | head -1))"
else
    fail "control: ariel-run loaded without /usr/lib (exit $rc)"; echo "$msg" | tail -3
fi

# 2. One TLS symbol, g_title_tls (system/Makefile, target "check").
tls_count() { readelf -sW "$1" | awk '$4 == "TLS"' | wc -l; }
n="$(tls_count "$built")"
if [ "$n" = 1 ] && readelf -sW "$built" | awk '$4 == "TLS"' | grep -q ' g_title_tls$'; then
    pass "one TLS symbol, g_title_tls (the build's unstripped program)"
else
    fail "ariel-run has $n TLS symbols; only g_title_tls may be one"
fi
# Control: the launcher (no __thread of its own) must not pass the same check.
nl="$(tls_count "$out/build/ariel-launcher/shell/ariel_launcher")"
if [ "$nl" = 1 ] && readelf -sW "$out/build/ariel-launcher/shell/ariel_launcher" | awk '$4 == "TLS"' | grep -q ' g_title_tls$'; then
    fail "control: the launcher passed the TLS check"
else
    pass "control: the launcher fails the TLS check ($nl TLS symbols)"
fi

# 3. The "game =" line's program and --names table on the image.
game="$(sed -n 's/^game *= *//p' shell/titles.conf)"
read -r -a words <<<"$game"
names=""
for ((i = 0; i < ${#words[@]}; i++)); do [ "${words[$i]}" = --names ] && names="${words[$((i+1))]:-}"; done
if [ -n "$game" ] && [ -x "${words[0]}" ] && [ -n "$names" ] && [ -f "$names" ] \
   && [ "$(realpath "${words[0]}")" = "$(realpath system/ariel-run)" ]; then
    pass "titles.conf: \"game = $game\" (program and --names table on the image)"
else
    fail "titles.conf's \"game =\" line (${game:-absent}): its program or --names table not on the image"
fi

# 4. The fake title, listed; control: not listed without the "game =" line.
mkdir -p "$tmp/root/user/app/ARIEL0001/sce_sys"
: > "$tmp/root/user/app/ARIEL0001/eboot.bin"
printf '{"titleId":"ARIEL0001","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"Image Test"}}}\n' \
    > "$tmp/root/user/app/ARIEL0001/sce_sys/param.json"
games="$tmp/root/user/app"
msg="$(ARIEL_ROOT="$tmp/root" on_target shell/ariel_launcher --dump "$tmp/game.ppm" 2>&1)"; rc=$?
if [ "$rc" = 0 ] && grep -qF "[library] 1 titles from $games, 2 from shell/titles.conf" <<<"$msg" \
   && grep -q '^\[dump\] .*, 3 titles$' <<<"$msg"; then
    pass "a fake title folder in <root>/user/app is listed (1 + 2 titles, the launcher's default library)"
else
    fail "the fake title folder (exit $rc)"; grep -F '[library]' <<<"$msg"; grep '^\[dump\]\|^\[error\]' <<<"$msg"
fi
grep -v '^game *=' shell/titles.conf > "$tmp/nogame.conf"
msg="$(ARIEL_ROOT="$tmp/root" on_target shell/ariel_launcher --titles "$tmp/nogame.conf" --dump "$tmp/nogame.ppm" 2>&1)"; rc=$?
if [ "$rc" = 0 ] && grep -qF "[library] 1 titles in $games not listed: no \"game = <command>\" line" <<<"$msg" \
   && grep -q '^\[dump\] .*, 2 titles$' <<<"$msg"; then
    pass "control: without the \"game =\" line the same folder is not listed (2 titles)"
else
    fail "control: the folder without a \"game =\" line (exit $rc)"; grep -F '[library]' <<<"$msg"; grep '^\[dump\]\|^\[error\]' <<<"$msg"
fi

# 5. The fonts, under their paths in the image: the target's fonts folder at /system/ariel/fonts would need root here,
# so ARIEL_FONTS names it, and the CJK fonts, not in it, are the ones that must be named.
msg="$(ARIEL_FONTS="$sys/fonts" on_target system/ariel-run --check-fonts 2>&1)"; rc=$?
if [ "$rc" = 1 ] && grep -q "12 of the system's 15 font files opened" <<<"$msg" && [ "$(grep -c 'NotoSansCJK.*cannot be opened' <<<"$msg")" = 3 ]; then
    pass "--check-fonts: the image's 12 small fonts open, the three CJK fonts named as missing here"
else fail "--check-fonts (exit $rc)"; tail -5 <<<"$msg"; fi
cp -r "$sys/fonts" "$tmp/fonts"; printf 'X' | dd of="$tmp/fonts/NotoSansThai-Bold.ttf" bs=1 seek=9000 conv=notrunc status=none
msg="$(ARIEL_FONTS="$tmp/fonts" on_target system/ariel-run --check-fonts 2>&1)"
if grep -q "11 of the system's 15 font files opened" <<<"$msg" && grep -q 'NotoSansThai-Bold.ttf is damaged' <<<"$msg"; then
    pass "control: a small font with one byte changed is named as damaged"
else fail "control: a changed font"; tail -5 <<<"$msg"; fi

[ "$bad" -eq 0 ]
