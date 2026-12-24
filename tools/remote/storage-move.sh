#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The one-time move of the board's title folders into the system root (sdk/PROPOSAL-storage-layout.md,
# point 6). No sudo: it moves the author's own files, so the author runs it.
#
#   bash tools/remote/storage-move.sh            # dry run: prints every move, touches nothing
#   bash tools/remote/storage-move.sh --apply    # does it
#
# Options (defaults are the board's): --root DIR ($ARIEL_ROOT or ~/ariel-lab/root), --games DIR
# (~/ariel-lab/games), --old DIR ($XDG_DATA_HOME/ariel or ~/.local/share/ariel), --links DIR
# (~/ariel-lab/private: each <x>/title link that points at a moved title is repointed).
#
# What moves:
#   <games>/<folder>/ (a real folder with sce_sys/param.json) -> <root>/user/app/<titleId>/, the old
#     name left as a link to the new place, and every <links>/<x>/title that resolved to it repointed
#   <old>/<id>/savedata/u<decimal>/*        -> <root>/user/home/<%08x>/savedata_prospero/<id>/
#   <old>/<id>/savedata-memory/u<decimal>/* -> <root>/user/home/<%08x>/savedata_prospero_memory/<id>/
#   <old>/<id>/download0/                   -> <root>/user/download/<id>/
#   <old>/<id>/data/*                       -> <root>/data/ (one shared mount; any name clash stops)
#   <old>/<id>/data.s20-before/             -> <root>/data.s20-before/<id>/ (kept as it is)
# Left in place (printed): temp0/ (temporary data) and anything else. Nothing is deleted.
# Every destination is checked before the first move: one clash and nothing moves (exit 3).
# A second run finds nothing to do (moved folders are links, the old ones are empty).
set -euo pipefail

apply=0
root="${ARIEL_ROOT:-$HOME/ariel-lab/root}"
games="$HOME/ariel-lab/games"
old="${XDG_DATA_HOME:-$HOME/.local/share}/ariel"
links="$HOME/ariel-lab/private"
while [ $# -gt 0 ]; do
	case "$1" in
	--apply) apply=1 ;;
	--root) root="$2"; shift ;;
	--games) games="$2"; shift ;;
	--old) old="$2"; shift ;;
	--links) links="$2"; shift ;;
	*) echo "usage: storage-move.sh [--apply] [--root DIR] [--games DIR] [--old DIR] [--links DIR]" >&2; exit 2 ;;
	esac
	shift
done
case "$root" in /*) ;; *) echo "[error] --root must be absolute: $root" >&2; exit 2 ;; esac

# the plan: lines "mv<TAB>src<TAB>dst" and "relink<TAB>link<TAB>target"
plan=()
declare -A dests=()
clash=0
add_mv() {
	local src="$1" dst="$2"
	if [ -e "$dst" ] || [ -L "$dst" ]; then
		echo "[clash] $dst exists (for $src)"
		clash=1
	elif [ -n "${dests[$dst]:-}" ]; then
		echo "[clash] $dst is the destination of both ${dests[$dst]} and $src"
		clash=1
	fi
	dests[$dst]="$src"
	plan+=("mv"$'\t'"$src"$'\t'"$dst")
}

title_id() {   # titleId of a param.json, or "" (the same plain scan as kernel_file.c's param_member)
	sed -n 's/.*"titleId"[[:space:]]*:[[:space:]]*"\([A-Za-z0-9_-]*\)".*/\1/p' "$1" | head -n 1
}

# 1. the titles
if [ -d "$games" ]; then
	for d in "$games"/*/; do
		d="${d%/}"
		[ -L "$d" ] && continue                         # already moved: a link
		[ -f "$d/sce_sys/param.json" ] || { echo "[left] $d (no sce_sys/param.json)"; continue; }
		id="$(title_id "$d/sce_sys/param.json")"
		[ -n "$id" ] || { echo "[left] $d (no titleId)"; continue; }
		dst="$root/user/app/$id"
		real="$(realpath "$d")"
		add_mv "$d" "$dst"
		plan+=("link"$'\t'"$d"$'\t'"$dst")
		if [ -d "$links" ]; then
			for l in "$links"/*/title; do
				[ -L "$l" ] || continue
				[ "$(realpath "$l" 2>/dev/null || true)" = "$real" ] && plan+=("relink"$'\t'"$l"$'\t'"$dst")
			done
		fi
	done
fi

# 2. each title's data folder
if [ -d "$old" ]; then
	for t in "$old"/*/; do
		t="${t%/}"
		id="$(basename "$t")"
		for e in "$t"/* "$t"/.[!.]*; do
			[ -e "$e" ] || continue
			name="$(basename "$e")"
			case "$name" in
			savedata|savedata-memory)
				area=savedata_prospero
				[ "$name" = savedata-memory ] && area=savedata_prospero_memory
				for u in "$e"/u*; do
					[ -d "$u" ] || continue
					dec="${u##*/u}"
					case "$dec" in ''|*[!0-9]*) echo "[left] $u (not u<decimal>)"; continue ;; esac
					hex="$(printf '%08x' "$dec")"
					for s in "$u"/* "$u"/.[!.]*; do
						[ -e "$s" ] || continue
						add_mv "$s" "$root/user/home/$hex/$area/$id/$(basename "$s")"
					done
				done ;;
			download0) add_mv "$e" "$root/user/download/$id" ;;
			data)
				for s in "$e"/* "$e"/.[!.]*; do
					[ -e "$s" ] || continue
					add_mv "$s" "$root/data/$(basename "$s")"
				done ;;
			data.s20-before) add_mv "$e" "$root/data.s20-before/$id" ;;
			*) echo "[left] $e" ;;
			esac
		done
	done
fi

n=0
for p in "${plan[@]+"${plan[@]}"}"; do
	IFS=$'\t' read -r op a b <<<"$p"
	case "$op" in
	mv) echo "[move] $a -> $b"; n=$((n + 1)) ;;
	link) echo "[link] $a -> $b" ;;
	relink) echo "[relink] $a -> $b" ;;
	esac
done
if [ "$clash" = 1 ]; then
	echo "[stop] a destination clashes: nothing moved"
	exit 3
fi
if [ "$n" = 0 ]; then
	echo "[done] nothing to move"
	exit 0
fi
if [ "$apply" = 0 ]; then
	echo "[dry run] $n moves; run again with --apply to do them"
	exit 0
fi

bytes() { du -sb --apparent-size "$@" 2>/dev/null | awk '{s += $1} END {print s + 0}'; }
srcs=()
for p in "${plan[@]}"; do
	IFS=$'\t' read -r op a b <<<"$p"
	[ "$op" = mv ] && srcs+=("$a")
done
before="$(bytes "${srcs[@]}")"
dsts=()
for p in "${plan[@]}"; do
	IFS=$'\t' read -r op a b <<<"$p"
	case "$op" in
	mv) mkdir -p "$(dirname "$b")"; mv -n -- "$a" "$b"; dsts+=("$b") ;;
	link) ln -s -- "$b" "$a" ;;
	relink) ln -sfn -- "$b" "$a" ;;
	esac
done
after="$(bytes "${dsts[@]}")"
echo "[bytes] before $before, after $after"
[ "$before" = "$after" ] || { echo "[error] the byte counts differ"; exit 4; }
echo "[done] $n moves; the old folders stay (empty) until removed by hand"
find "$root" -maxdepth 4 -mindepth 1 | sort
