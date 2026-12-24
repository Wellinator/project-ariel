#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# sudo-tree-move.sh on a synthetic tree of the board's shape (no sudo, no device):
#   bash tools/remote/sudo-tree-move-test.sh      (in ariel-dev or on the board)
# Checks: the dry run changes nothing (listing and hashes equal before and after); --apply puts the
# old save in place with its pair, keeps the home copy beside it, leaves the launcher's losing copy
# where it was, moves what --root lacks, leaves user/temp; the same bytes are left alone; a second
# run moves nothing. Controls, each must be seen: --prefer launcher,old,home puts the launcher copy
# in place instead; a wrong expectation (a file that must not exist) is reported.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
sh="$here/sudo-tree-move.sh"
bad=0
check() {   # check NAME CONDITION...
	local what="$1"; shift
	if "$@"; then echo "[ok] $what"; else echo "[bad] $what"; bad=$((bad + 1)); fi
}
snapshot() { (cd "$1" && find . -printf '%y %p %s %l\n' | sort && find . -type f -exec sha256sum {} + | sort -k2); }
has() { [ -e "$1" ]; }
content() { [ "$(cat "$1" 2>/dev/null)" = "$2" ]; }

make_tree() {   # make_tree BASE
	local b="$1"
	# old layout: title T1's save-data memory with progress (a pair), and a /data file
	mkdir -p "$b/old/T1/savedata-memory/u268435456" "$b/old/T1/data"
	echo old-progress >"$b/old/T1/savedata-memory/u268435456/slot0.bin"
	echo old-param >"$b/old/T1/savedata-memory/u268435456/slot0.param"
	echo cfg >"$b/old/T1/data/same.cfg"
	# the owner's root: an empty slot of a headless run (a pair), the same /data file
	local m="$b/root/user/home/10000000/savedata_prospero_memory/T1"
	mkdir -p "$m" "$b/root/data"
	echo empty >"$m/slot0.bin"
	echo empty-param >"$m/slot0.param"
	echo cfg >"$b/root/data/same.cfg"
	# the launcher's tree: a fresh slot (loses to old), a save folder --root lacks, a temp folder
	local l="$b/launcher/user/home/10000000"
	mkdir -p "$l/savedata_prospero_memory/T1" "$l/savedata_prospero/T2/SAVEDATA00" "$b/launcher/user/temp/T1"
	echo launcher-fresh >"$l/savedata_prospero_memory/T1/slot0.bin"
	echo launcher-param >"$l/savedata_prospero_memory/T1/slot0.param"
	echo t2 >"$l/savedata_prospero/T2/SAVEDATA00/data.bin"
	echo blocks >"$l/savedata_prospero/T2/SAVEDATA00.blocks"
	echo tmp >"$b/launcher/user/temp/T1/cache.bin"
}
run() { bash "$sh" --root "$1/root" --old "$1/old" --launcher "$1/launcher" --owner - "${@:2}"; }

base="$(mktemp -d)"
make_tree "$base/a"
before="$(snapshot "$base/a")"
run "$base/a" >"$base/dry.log" 2>&1
check "dry run exits 0" [ $? = 0 ]
check "dry run changes nothing" [ "$before" = "$(snapshot "$base/a")" ]
check "dry run plans the old slot in place" grep -q "the old copy wins" "$base/dry.log"

run "$base/a" --apply >"$base/apply.log" 2>&1
check "apply exits 0" [ $? = 0 ]
m="$base/a/root/user/home/10000000/savedata_prospero_memory/T1"
check "the old save is in place" content "$m/slot0.bin" old-progress
check "with its pair" content "$m/slot0.param" old-param
check "the home copy kept beside it" sh -c "cat '$m'/slot0.bin.kept-home-* | grep -qx empty"
check "the home pair kept too" sh -c "cat '$m'/slot0.param.kept-home-* | grep -qx empty-param"
check "the launcher copy left where it was" content \
	"$base/a/launcher/user/home/10000000/savedata_prospero_memory/T1/slot0.bin" launcher-fresh
s="$base/a/root/user/home/10000000/savedata_prospero/T2"
check "a save --root lacked moved (folder)" content "$s/SAVEDATA00/data.bin" t2
check "and its blocks file" content "$s/SAVEDATA00.blocks" blocks
check "the same /data file left in the source" has "$base/a/old-console/data/same.cfg"
check "user/temp left" has "$base/a/launcher/user/temp/T1/cache.bin"
check "user/temp not merged" sh -c "! test -e '$base/a/root/user/temp'"
mid="$(snapshot "$base/a")"
run "$base/a" --apply >"$base/again.log" 2>&1
check "a second run exits 0" [ $? = 0 ]
check "a second run moves nothing" grep -q "^\[done\] 0 moves" "$base/again.log"
check "a second run changes nothing" [ "$mid" = "$(snapshot "$base/a")" ]

# control 1: the preference is what decides (the launcher first puts its copy in place)
make_tree "$base/b"
run "$base/b" --apply --prefer launcher,old,home >"$base/c1.log" 2>&1
m="$base/b/root/user/home/10000000/savedata_prospero_memory/T1"
if content "$m/slot0.bin" launcher-fresh && content "$m/slot0.param" launcher-param; then
	echo "[ok] control 1: --prefer launcher,old,home puts the launcher copy in place"
else
	echo "[bad] control 1: the preference did not decide"; bad=$((bad + 1))
fi
# control 2: the check reports a wrong expectation
if has "$base/a/root/user/temp/T1/cache.bin"; then
	echo "[bad] control 2: an unexpected file is there"; bad=$((bad + 1))
else
	saved=$bad
	check "control 2 (must fail): user/temp merged" has "$base/a/root/user/temp/T1/cache.bin"
	if [ "$bad" = $((saved + 1)) ]; then bad=$saved; echo "[ok] control 2 seen"; else echo "[bad] control 2 not seen"; fi
fi
rm -rf -- "$base"
echo "[sudo-tree-move-test] $bad bad"
[ "$bad" = 0 ]
