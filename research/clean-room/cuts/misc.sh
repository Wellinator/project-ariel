#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/misc.md and misc-ime.md. Run from the repository root
# WITHOUT opening this file or the lines it removes: bash research/clean-room/cuts/misc.sh
# It checks every file first (nothing is changed when one differs from the file the spec was
# written for), then empties eight files and removes one definition from each of two others.
# Only file names and line counts are printed.
set -euo pipefail
spec=research/clean-room/misc.md

sha() { python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$1"; }

guard() {
	local f=$1 want=$2
	if [ "$(sha "$f")" != "$want" ]; then
		echo "cuts/misc.sh: $f is not the file this cut was written for (it changed since the spec); ask the main session" >&2
		exit 1
	fi
}

guard system/libs/ime.c                 cc6676af43a266267c895044c9a4d6f05cae3926a6256013839e3dadc48e90e1
guard system/libs/system_gesture.c      0a8da1cf4ae3d808ca6869fedce8f2515620055223e09a2c9f2be20f28e516b5
guard system/libs/web_browser_dialog.c  aea48dab0fd0643252dddb141de37b7ca1aada10ffaa5cbe0ed00c48b6bc8873
guard system/test_web_browser_dialog.c  b7f4a00be30008a7d40f77b96f9a8e4d2fd02be86b374959466cf5475531fde7
guard system/libs/audio_in.c            dfd36dad74d985d709580decc3007a253461b973b8124be739add1fe14dc0f08
guard system/libs/game_update.c         961db52733d0bfde0e511c8f71f451f81d8e787ebc6480fa0f3d23c6518380ff
guard system/libs/keyboard.c            97d1d77b8d79988aa1f8cc285d21309530dba8b7ee36eb3af8e5a568551ccfd3
guard system/libs/mouse.c               c2f7a1a29eaf7d1e6f63b4dca68a5aea8a0d434c072f2a376e42548a3c4e6e6f
guard system/libs/app_content.c         02370240afe630ca96a77dfba5f1a9129a62ee1bc1d0bf39ef22b03928983154
guard system/libs/system_service.c      7a2bb43acc332d4b2adbdeed2c683aa79ffcae59ec12f50f98b22070c8e35c5b

# whole files: emptied, to be written again from the spec
for f in system/libs/ime.c system/libs/system_gesture.c system/libs/web_browser_dialog.c \
	 system/test_web_browser_dialog.c system/libs/audio_in.c system/libs/game_update.c \
	 system/libs/keyboard.c system/libs/mouse.c; do
	n=$(wc -l < "$f")
	: > "$f"
	echo "$f: emptied ($n lines removed)"
done

# one definition each
python -I tools/clean_room_cut.py system/libs/app_content.c sceAppContentInitialize --spec "$spec"
python -I tools/clean_room_cut.py system/libs/system_service.c g_measured --spec "$spec"
