#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The one-time merge of the trees that runs under sudo made in root's home into the author's system
# root. Until 2026-11-10 the root came from $HOME, which sudo sets to root's, so the launcher (run
# with sudo) and the screen plans kept their save data and /data apart from the headless runs:
#   old       /root/.local/share/ariel        the per-title layout, before the storage move
#   launcher  /root/ariel-lab/root            the console layout, launcher runs of 2026-11-10
# Since then kernel_file.c takes the owner's home under sudo (SUDO_UID), so this is needed once.
#
#   sudo bash tools/remote/sudo-tree-move.sh            # dry run: prints the plan, touches nothing
#   sudo bash tools/remote/sudo-tree-move.sh --apply    # does it
#
# Options: --root DIR (the owner's system root; default <SUDO_USER's home>/ariel-lab/root), --old DIR,
# --launcher DIR (the two sources above), --prefer LIST (default old,home,launcher: who wins when
# the same save or file differs; home = what is already in --root), --owner UID:GID (default
# SUDO_UID:SUDO_GID; "-" skips the chown, for the test).
#
# How: the old layout is first mapped to the console layout with storage-move.sh (into a stage
# folder beside it: <old>-console, a copy in a dry run). Then each source tree merges into --root
# by units. A unit is a save (its folder or file and the files sharing its stem: SAVEDATA00 and
# SAVEDATA00.blocks, slot0.bin and slot0.param) inside user/home/<user>/savedata_prospero/<id>/ or
# .../savedata_prospero_memory/<id>/, or one top entry of data/ or user/download/<id>/. Per unit:
# missing in --root -> moved; the same bytes -> left; different -> the --prefer winner stays in
# place, the loser is kept beside it as <name>.kept-<origin> (from --root) or left where it is
# (from a source). user/temp/ is temporary data and is left. Nothing is deleted. At the end the
# whole --root is given to the owner (files made under sudo were root's).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"

apply=0
owner_home=""
if [ -n "${SUDO_USER:-}" ]; then owner_home="$(getent passwd "$SUDO_USER" | cut -d: -f6)"; fi
root="${owner_home:-$HOME}/ariel-lab/root"
old="/root/.local/share/ariel"
launcher="/root/ariel-lab/root"
prefer="old,home,launcher"
owner="${SUDO_UID:-}:${SUDO_GID:-}"
while [ $# -gt 0 ]; do
	case "$1" in
	--apply) apply=1 ;;
	--root) root="$2"; shift ;;
	--old) old="$2"; shift ;;
	--launcher) launcher="$2"; shift ;;
	--prefer) prefer="$2"; shift ;;
	--owner) owner="$2"; shift ;;
	*) echo "usage: sudo-tree-move.sh [--apply] [--root DIR] [--old DIR] [--launcher DIR] [--prefer LIST] [--owner UID:GID|-]" >&2; exit 2 ;;
	esac
	shift
done
case "$root" in /*) ;; *) echo "[error] --root must be absolute: $root" >&2; exit 2 ;; esac
[ "$(realpath -m "$root")" != "$(realpath -m "$launcher")" ] || { echo "[error] --root is the launcher tree itself" >&2; exit 2; }
if [ "$owner" != "-" ] && [ "$owner" = ":" ]; then
	echo "[error] no SUDO_UID: run with sudo, or pass --owner UID:GID (or - to skip the chown)" >&2
	exit 2
fi
rank() { local i=0 t; for t in ${prefer//,/ }; do [ "$t" = "$1" ] && { echo "$i"; return; }; i=$((i + 1)); done; echo 99; }
stamp="$(date +%Y%m%d-%H%M%S)"
echo "[plan] root $root; sources old $old, launcher $launcher; prefer $prefer"

# 1. the old layout -> the console layout, in a stage folder
stage=""
work=""
if [ -d "$old" ] && [ -n "$(ls -A "$old" 2>/dev/null)" ]; then
	if [ "$apply" = 1 ]; then
		stage="${old%/}-console"
		src_old="$old"
	else
		work="$(mktemp -d)"
		cp -a "$old" "$work/old"
		stage="$work/stage"
		src_old="$work/old"
	fi
	echo "[stage] the old layout mapped by storage-move.sh into $stage"
	bash "$here/storage-move.sh" --apply --root "$stage" --old "$src_old" --games /nonexistent \
		--links /nonexistent | sed 's/^/    /'
fi

# 2. the merge
declare -A origin=()      # unit key in --root -> the origin of what is there now
moves=0 same=0 kept=0 left=0
unit_names() {   # unit_names DIR STEM: the entries of DIR named STEM or STEM.<anything>
	local d="$1" s="$2" e
	for e in "$d/$s" "$d/$s".*; do
		[ -e "$e" ] || [ -L "$e" ] || continue
		case "$e" in *.kept-*) continue ;; esac
		basename "$e"
	done
}
same_unit() {   # same_unit SRCDIR DSTDIR NAMES...: the same names with the same bytes on both sides
	local s="$1" d="$2" n; shift 2
	for n in "$@"; do diff -rq -- "$s/$n" "$d/$n" >/dev/null 2>&1 || return 1; done
	[ "$(unit_names "$d" "$STEM" | wc -l)" = "$#" ]
}
do_mv() { echo "[move] $1 -> $2"; moves=$((moves + 1)); [ "$apply" = 1 ] && { mkdir -p "$(dirname "$2")"; mv -n -- "$1" "$2"; }; return 0; }
merge_unit() {   # merge_unit TAG SRCDIR DSTDIR STEM
	local tag="$1" s="$2" d="$3"
	STEM="$4"
	local key="$d/$STEM" n
	mapfile -t names < <(unit_names "$s" "$STEM")
	[ "${#names[@]}" -gt 0 ] || return 0
	mapfile -t there < <(unit_names "$d" "$STEM")
	if [ "${#there[@]}" = 0 ]; then
		for n in "${names[@]}"; do do_mv "$s/$n" "$d/$n"; done
		origin[$key]="$tag"
		return
	fi
	if same_unit "$s" "$d" "${names[@]}"; then
		echo "[same] $d/$STEM (the $tag copy has the same bytes; left in $s)"
		same=$((same + 1))
		return
	fi
	local cur="${origin[$key]:-home}"
	if [ "$(rank "$tag")" -lt "$(rank "$cur")" ]; then
		for n in "${there[@]}"; do
			echo "[kept] $d/$n -> $d/$n.kept-$cur-$stamp (the $tag copy wins)"
			kept=$((kept + 1))
			[ "$apply" = 1 ] && mv -n -- "$d/$n" "$d/$n.kept-$cur-$stamp"
		done
		for n in "${names[@]}"; do do_mv "$s/$n" "$d/$n"; done
		origin[$key]="$tag"
	else
		echo "[kept] $s/$STEM* stays where it is (the $cur copy in $d wins)"
		kept=$((kept + 1))
	fi
	return 0
}
stems() {   # stems DIR: the distinct stems of DIR's entries (name up to the first dot)
	local e b
	for e in "$1"/* "$1"/.[!.]*; do
		[ -e "$e" ] || [ -L "$e" ] || continue
		b="$(basename "$e")"
		case "$b" in *.kept-*) continue ;; esac
		echo "${b%%.*}"
	done | sort -u
}
merge_tree() {   # merge_tree TAG TREE
	local tag="$1" t="$2" a u id st e
	[ -d "$t" ] || { echo "[none] $tag: $t is not there"; return 0; }
	for e in "$t"/* "$t"/.[!.]*; do
		[ -e "$e" ] || continue
		case "$(basename "$e")" in user|data) ;; *) echo "[left] $e"; left=$((left + 1)) ;; esac
	done
	if [ -d "$t/data" ]; then
		while read -r st; do [ -n "$st" ] && merge_unit "$tag" "$t/data" "$root/data" "$st"; done < <(stems "$t/data")
	fi
	for u in "$t"/user/home/*/; do
		[ -d "$u" ] || continue
		u="${u%/}"
		for a in "$u"/*/; do
			a="${a%/}"
			case "$(basename "$a")" in
			savedata_prospero|savedata_prospero_memory)
				for id in "$a"/*/; do
					id="${id%/}"
					[ -d "$id" ] || continue
					local dst="$root/user/home/$(basename "$u")/$(basename "$a")/$(basename "$id")"
					while read -r st; do [ -n "$st" ] && merge_unit "$tag" "$id" "$dst" "$st"; done < <(stems "$id")
				done ;;
			*) [ -e "$a" ] && { echo "[left] $a"; left=$((left + 1)); } ;;
			esac
		done
	done
	for id in "$t"/user/download/*/; do
		[ -d "$id" ] || continue
		id="${id%/}"
		while read -r st; do [ -n "$st" ] && merge_unit "$tag" "$id" "$root/user/download/$(basename "$id")" "$st"; done < <(stems "$id")
	done
	for e in "$t"/user/*; do
		[ -e "$e" ] || continue
		case "$(basename "$e")" in home|download) ;; *) echo "[left] $e (temporary or not a merged area)"; left=$((left + 1)) ;; esac
	done
	return 0
}
# the order of the sources follows --prefer, so a later source meets the winner of an earlier one
for tag in ${prefer//,/ }; do
	case "$tag" in
	old) [ -n "$stage" ] && merge_tree old "$stage" || echo "[none] old: nothing in $old" ;;
	launcher) merge_tree launcher "$launcher" ;;
	home) ;;
	*) echo "[error] --prefer: unknown origin $tag" >&2; exit 2 ;;
	esac
done

if [ "$owner" != "-" ] && [ -d "$root" ]; then
	echo "[owner] $root to $owner"
	[ "$apply" = 1 ] && chown -R -- "$owner" "$root"
fi
[ -n "$work" ] && rm -rf -- "$work"
if [ "$apply" = 1 ]; then
	echo "[done] $moves moves, $same same, $kept kept, $left left; nothing deleted"
else
	echo "[dry run] $moves moves, $same same, $kept kept, $left left; run again with --apply to do them"
fi
