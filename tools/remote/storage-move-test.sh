#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The move script on a synthetic tree of the board's shape (sdk/PROPOSAL-storage-layout.md, step 1):
#   bash tools/remote/storage-move-test.sh      (in ariel-dev or on the board; no sudo, no device)
# Checks: the dry run changes nothing (the tree's listing and hashes equal before and after);
# --apply gives the new tree with the same bytes; the old title names and the plans' links resolve
# to the new place; a second run is a no-op. Controls, each must be seen: a /data name clash stops
# the run before any move; a wrong expectation (a file that must not exist) is reported.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
mv_sh="$here/storage-move.sh"
bad=0
check() {   # check NAME CONDITION...
	local what="$1"; shift
	if "$@"; then echo "[ok] $what"; else echo "[bad] $what"; bad=$((bad + 1)); fi
}
snapshot() { (cd "$1" && find . -printf '%y %p %s %l\n' | sort && find . -type f -exec sha256sum {} + | sort -k2); }

make_tree() {   # make_tree BASE
	local b="$1"
	mkdir -p "$b/games/gameA/sce_sys" "$b/games/gameB/sce_sys" "$b/games/notitle"
	printf '{\n  "titleId": "TEST00001",\n  "contentId": "x"\n}\n' >"$b/games/gameA/sce_sys/param.json"
	printf '{"titleId":"TEST00002"}\n' >"$b/games/gameB/sce_sys/param.json"
	echo eboot >"$b/games/gameA/eboot.bin"
	echo eboot2 >"$b/games/gameB/eboot.bin"
	mkdir -p "$b/private/gameA" "$b/private/gameB"
	ln -s "$b/games/gameA" "$b/private/gameA/title"
	ln -s ../../games/gameB "$b/private/gameB/title"
	local o="$b/old/TEST00001"
	mkdir -p "$o/savedata/u268435456/SAVEDATA00" "$o/savedata-memory/u268435456" "$o/data/saves" "$o/temp0"
	echo save >"$o/savedata/u268435456/SAVEDATA00/data.bin"
	echo param >"$o/savedata/u268435456/SAVEDATA00.param"
	echo mem >"$o/savedata-memory/u268435456/slot0.bin"
	echo slot >"$o/data/saves/slot0.bin"
	echo tmp >"$o/temp0/cache.bin"
	mkdir -p "$b/old/TEST00002/download0" "$b/old/TEST00002/data.s20-before/h" "$b/old/TEST00002/data/own"
	echo dl >"$b/old/TEST00002/download0/pack.bin"
	echo old >"$b/old/TEST00002/data.s20-before/h/cfg"
	echo own >"$b/old/TEST00002/data/own/cfg"
}
run() { bash "$mv_sh" --root "$1/root" --games "$1/games" --old "$1/old" --links "$1/private" "${@:2}"; }

t="$(mktemp -d /tmp/ariel-storage-move-XXXXXX)"
make_tree "$t"

# dry run: nothing changes
s0="$(snapshot "$t")"
out="$(run "$t")"; rc=$?
check "dry run exits 0" [ "$rc" = 0 ]
check "dry run lists the moves" grep -q '^\[dry run\] 9 moves' <<<"$out"
check "dry run changed nothing" [ "$s0" = "$(snapshot "$t")" ]
check "temp0 left in place, printed" grep -q '^\[left\] .*/TEST00001/temp0$' <<<"$out"
check "a folder without param.json left, printed" grep -q '^\[left\] .*/notitle (no sce_sys/param.json)' <<<"$out"

# apply
out="$(run "$t" --apply)"; rc=$?
echo "$out" | grep -E '^\[(bytes|done|error)\]'
check "apply exits 0" [ "$rc" = 0 ]
r="$t/root"
check "title A at user/app/TEST00001" [ "$(cat "$r/user/app/TEST00001/eboot.bin")" = eboot ]
check "title B at user/app/TEST00002" [ "$(cat "$r/user/app/TEST00002/eboot.bin")" = eboot2 ]
check "games/gameA is a link to it" [ "$(realpath "$t/games/gameA")" = "$(realpath "$r/user/app/TEST00001")" ]
check "the plan's link gameA resolves there" [ "$(realpath "$t/private/gameA/title")" = "$(realpath "$r/user/app/TEST00001")" ]
check "the plan's relative link gameB resolves there" [ "$(realpath "$t/private/gameB/title")" = "$(realpath "$r/user/app/TEST00002")" ]
sp="$r/user/home/10000000/savedata_prospero/TEST00001"
check "the save at user/home/10000000/savedata_prospero" [ "$(cat "$sp/SAVEDATA00/data.bin")" = save ]
check "its parameters beside it" [ "$(cat "$sp/SAVEDATA00.param")" = param ]
check "the save-data memory" [ "$(cat "$r/user/home/10000000/savedata_prospero_memory/TEST00001/slot0.bin")" = mem ]
check "/data merged (title 1)" [ "$(cat "$r/data/saves/slot0.bin")" = slot ]
check "/data merged (title 2)" [ "$(cat "$r/data/own/cfg")" = own ]
check "download data" [ "$(cat "$r/user/download/TEST00002/pack.bin")" = dl ]
check "data.s20-before kept" [ "$(cat "$r/data.s20-before/TEST00002/h/cfg")" = old ]
check "temp0 still in the old place" [ -f "$t/old/TEST00001/temp0/cache.bin" ]
check "the byte counts agreed" grep -q '^\[bytes\] before \([0-9]*\), after \1$' <<<"$out"
# control: an expectation that must fail is seen failing
if [ -e "$r/user/home/268435456" ]; then ctl=0; else ctl=1; fi
check "no decimal-user home was made" [ "$ctl" = 1 ]
before_ctl=$bad
check "control (must fail): the old save folder still there" [ -d "$t/old/TEST00001/savedata/u268435456/SAVEDATA00" ]
[ "$bad" = $((before_ctl + 1)) ] && { echo "[ok] control failed as it must"; bad=$before_ctl; } || { echo "[bad] control not seen"; bad=$((bad + 1)); }

# second run: a no-op
s1="$(snapshot "$t")"
out="$(run "$t" --apply)"; rc=$?
check "second run: nothing to move" grep -q '^\[done\] nothing to move' <<<"$out"
check "second run changed nothing" [ "$s1" = "$(snapshot "$t")" ]

# control: a /data clash stops before any move
t2="$(mktemp -d /tmp/ariel-storage-move-XXXXXX)"
make_tree "$t2"
mkdir -p "$t2/root/data/saves"
s2="$(snapshot "$t2")"
out="$(run "$t2" --apply)"; rc=$?
check "control: a /data clash exits 3" [ "$rc" = 3 ]
check "control: the clash is named" grep -q '^\[clash\] .*/root/data/saves exists' <<<"$out"
check "control: nothing moved" [ "$s2" = "$(snapshot "$t2")" ]

rm -rf "$t" "$t2"
echo "[storage-move] $bad bad"
[ "$bad" = 0 ]
