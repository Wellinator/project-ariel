#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - the launcher registers the homebrew scan roots into the default library
# (shell/launcher/register.h, sdk/PROPOSAL-homebrew-install.md option 2A: ShadowMountPlus's role).
# Run from the repository root after `make -C shell` (shell/Makefile check). Each case builds a
# synthetic root, runs `ariel_launcher --dump` (no device) with ARIEL_ROOT on it and reads the links
# it made under user/app and its own "[register]" / "[library]" lines.
# The checks that see a missing rule (the controls of the rules themselves): a folder whose sce_sys
# changed now is NOT registered (stability), a folder without eboot.bin is NOT, a dump folder is NOT
# replaced, a scanpath replaces the default roots, depth 1 does not reach a grandchild, a
# registration whose folder is gone is dropped (the lost-source rule), /mnt/ext0 and /mnt/ext1x
# are not roots while /mnt/ext1 is (sdk/PROPOSAL-nvme-games.md step 4).
# The USB and /mnt/ext1 roots' and the lost-source rule's own controls: reg_usb_test.c.
set -u
cd "$(dirname "$0")/.."
L=./shell/ariel_launcher
t="$(mktemp -d)"
trap 'rm -rf "$t"' EXIT
bad=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; bad=$((bad + 1)); }
check() { if eval "$2"; then pass "$1"; else fail "$1"; fi; }

app() { # host folder, title id, [old|new], [noeboot]
	mkdir -p "$1/sce_sys"
	printf '{"titleId":"%s","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"App %s"}}}\n' \
		"$2" "$2" > "$1/sce_sys/param.json"
	[ "${4:-}" = noeboot ] || : > "$1/eboot.bin"
}
run() { # root, then extra arguments; the output in $out
	out="$(ARIEL_ROOT="$1" $L --dump "$t/out.ppm" "${@:2}" 2>&1)"
}
linked() { [ -L "$1/user/app/$2" ] && [ "$(readlink "$1/user/app/$2")" = "$3" ]; }

# the folders made first, then 11 s of quiet (ShadowMountPlus's rule reads max(ctime, mtime) of
# sce_sys, and ctime cannot be set back: a real wait), then the fresh ones
r1="$t/r1"; r2="$t/r2"; r3="$t/r3"; r4="$t/r4"; r5="$t/r5"
mkdir -p "$r1/user/app" "$r2/user/app" "$r2/data/shadowmount" "$r3/user/app" "$r3/data/shadowmount" "$r4/user/app"
app "$r1/data/homebrew/HBRW00001" HBRW00001
app "$r1/data/homebrew/HBRW00003" HBRW00003 old noeboot
app "$r1/data/homebrew/HBRW00004" HBRW00004
mkdir -p "$r1/user/app/HBRW00004/sce_sys"                      # a dump of the same id
app "$r1/data/etaHEN/games/HBRW00005" HBRW00005
app "$r1/data/homebrew/group/HBRW00006" HBRW00006              # depth 2 only
app "$r2/data/mine/HBRW00011" HBRW00011
app "$r2/data/homebrew/HBRW00012" HBRW00012
app "$r2/data/mine/group/HBRW00013" HBRW00013
app "$r3/data/elsewhere/HBRW00021" HBRW00021
app "$r4/data/homebrew/HBRW00031" HBRW00031
app "$r5/mnt/usb0/HBRW00051" HBRW00051                          # a drive's top level
app "$r5/mnt/usb3/homebrew/HBRW00052" HBRW00052
app "$r5/mnt/usb7/etaHEN/games/HBRW00053" HBRW00053
app "$r5/mnt/ext1/homebrew/HBRW00054" HBRW00054                 # the M.2 drive
app "$r5/mnt/ext1/HBRW00055" HBRW00055                          # its top level
app "$r5/mnt/ext0/HBRW00056" HBRW00056                          # not a root: USB extended storage
app "$r5/mnt/ext0/homebrew/HBRW00057" HBRW00057
app "$r5/mnt/ext1x/HBRW00058" HBRW00058                         # not a root
sleep 11
app "$r1/data/homebrew/HBRW00002" HBRW00002 new
app "$r2/data/mine/HBRW00014" HBRW00014 new
sleep 1                                                         # stability_wait_seconds=0 needs an age > 0

# 1. the default roots, the rules
r="$r1"
run "$r"
check "a quiet app in /data/homebrew is registered" 'linked "$r" HBRW00001 "$r/data/homebrew/HBRW00001"'
check "its line" 'grep -qF "[register] /data/homebrew/HBRW00001 registered as /user/app/HBRW00001" <<<"$out"'
check "an app in /data/etaHEN/games is registered" 'linked "$r" HBRW00005 "$r/data/etaHEN/games/HBRW00005"'
check "rule: sce_sys changed now -> not registered" '! [ -e "$r/user/app/HBRW00002" ] && grep -qF "HBRW00002): sce_sys changed" <<<"$out"'
check "rule: no eboot.bin -> not registered" '! [ -e "$r/user/app/HBRW00003" ]'
check "rule: a dump is never replaced" '[ -d "$r/user/app/HBRW00004" ] && ! [ -L "$r/user/app/HBRW00004" ] && grep -qF "is a folder (a dump)" <<<"$out"'
check "rule: depth 1 does not reach a grandchild" '! [ -e "$r/user/app/HBRW00006" ]'
check "the library lists the registered apps" 'grep -qF "App HBRW00001" <<<"$out" && grep -qF "App HBRW00005" <<<"$out"'
run "$r"
check "a second pass registers nothing again" '! grep -qF "registered as" <<<"$out"'
# the app's folder removed (a store's uninstall without the system call): the library skips it
rm -rf "$r/data/homebrew/HBRW00001"
run "$r"
check "lost-source rule: a registration whose folder is gone is dropped, said, not listed" \
	'! [ -L "$r/user/app/HBRW00001" ] && grep -qF "[register] /user/app/HBRW00001: its folder /data/homebrew/HBRW00001 is gone" <<<"$out" && ! grep -qF "\"App HBRW00001\"" <<<"$out"'
check "rule: the dump folder of the same id is kept" '[ -d "$r/user/app/HBRW00004" ] && ! [ -L "$r/user/app/HBRW00004" ]'

# 2. config.ini: scanpath replaces the defaults; scan_depth; stability_wait_seconds; outside /data
r="$r2"
printf '[scan]\n# a comment\nscanpath = /data/mine   ; the store\nscanpath=/mnt/ext0/homebrew\nscan_depth=2\nstability_wait_seconds=0\n' \
	> "$r/data/shadowmount/config.ini"
run "$r"
check "scanpath: its folder registered" 'linked "$r" HBRW00011 "$r/data/mine/HBRW00011"'
check "scanpath replaces the defaults" '! [ -e "$r/user/app/HBRW00012" ]'
check "scan_depth=2 reaches a grandchild" 'linked "$r" HBRW00013 "$r/data/mine/group/HBRW00013"'
check "stability_wait_seconds=0: a fresh folder registered" 'linked "$r" HBRW00014 "$r/data/mine/HBRW00014"'
check "a scanpath outside /data, /mnt/usb0..7 and /mnt/ext1 is skipped, said" 'grep -qF "scanpath=/mnt/ext0/homebrew: not under /data, /mnt/usb0..7 or /mnt/ext1" <<<"$out"'

# 3. manual.lst: single folders, comments, a trailing slash
r="$r3"
printf '# my apps\n  /data/elsewhere/HBRW00021/  \n/mnt/ext0/x\n' > "$r/data/shadowmount/manual.lst"
run "$r"
check "manual.lst: its folder registered" 'linked "$r" HBRW00021 "$r/data/elsewhere/HBRW00021"'
check "manual.lst: outside /data, /mnt/usb0..7 and /mnt/ext1 skipped, said" 'grep -qF "manual.lst /mnt/ext0/x: not under /data, /mnt/usb0..7 or /mnt/ext1" <<<"$out"'

# 4. never for a --games folder or with --no-games
r="$r4"
run "$r" --games "$r/user/app"
check "--games: nothing registered" '! [ -e "$r/user/app/HBRW00031" ]'
run "$r" --no-games
check "--no-games: nothing registered" '! [ -e "$r/user/app/HBRW00031" ]'

# 5. the USB drives' roots (sdk/PROPOSAL-usb-sftp.md 3A) and the M.2 drive's
# (sdk/PROPOSAL-nvme-games.md step 4): ShadowMountPlus's, /mnt/ext0 left out
r="$r5"
mkdir -p "$r/user/app"
run "$r"
check "a drive's top level (/mnt/usb0) is a root" 'linked "$r" HBRW00051 "$r/mnt/usb0/HBRW00051"'
check "/mnt/usb3/homebrew is a root" 'linked "$r" HBRW00052 "$r/mnt/usb3/homebrew/HBRW00052"'
check "/mnt/usb7/etaHEN/games is a root" 'linked "$r" HBRW00053 "$r/mnt/usb7/etaHEN/games/HBRW00053"'
check "/mnt/ext1/homebrew is a root" 'linked "$r" HBRW00054 "$r/mnt/ext1/homebrew/HBRW00054"'
check "/mnt/ext1's top level is a root" 'linked "$r" HBRW00055 "$r/mnt/ext1/HBRW00055"'
check "/mnt/ext0 and /mnt/ext0/homebrew are not" '! [ -e "$r/user/app/HBRW00056" ] && ! [ -e "$r/user/app/HBRW00057" ]'
check "/mnt/ext1x is not" '! [ -e "$r/user/app/HBRW00058" ]'
check "the library lists the drive's apps" 'grep -qF "App HBRW00051" <<<"$out" && grep -qF "App HBRW00053" <<<"$out" && grep -qF "App HBRW00055" <<<"$out"'

echo "register_test: $bad bad"
[ $bad -eq 0 ]
