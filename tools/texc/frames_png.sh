#!/bin/sh
# SPDX-License-Identifier: MIT
# Project Ariel - every frame of an ARIEL_FRAME_DUMP dir (system/libs/videoout.c) to a PNG beside
# it, by texc --detile (README.md). Inside ariel-mesa, after `make texc`:
#   docker run --rm -v <repo>:/work -w /work/tools/texc ariel-mesa:26.2.6-f44 \
#     sh frames_png.sh /work/private/frames/run-b
# The frames are a title's content: the dir is under private/, never committed.
set -eu
dir=${1:?usage: frames_png.sh DIR (holding frames.txt)}
here=$(dirname "$0")
[ -x "$here/texc" ] || make -C "$here" texc >/dev/null
while read -r file w h layout pitch pf bytes ms; do
	"$here/texc" --detile "$dir/$file" "$w" "$h" "$layout" "$pitch" "$pf" "$dir/${file%.bin}.png"
	echo "  ($bytes bytes, $ms ms after the start)"
done < "$dir/frames.txt"
# a burst (ARIEL_FRAME_DUMP_BURST): the blocks that flicker in it, numbers only (frame_blocks.c)
if ls "$dir"/frame-*s-*.png >/dev/null 2>&1; then
	[ -x "$here/frame_blocks" ] || make -C "$here" frame_blocks >/dev/null
	"$here/frame_blocks" "$dir" | tee "$dir/blocks.txt"
fi
