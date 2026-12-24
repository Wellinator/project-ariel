#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/pad.md and research/clean-room/lot4.md. Run from the
# repository root, once, WITHOUT opening this file or the lines it removes:
#     bash research/clean-room/cuts/lot4.sh
# Every file is checked against the hash it had when the specs were written before anything is
# changed; if one differs, nothing is changed: ask the main session. Private helpers are cut by line
# range, so the markers left behind carry no old name. The tool's own output is kept out of sight:
# only file names and counts are printed. On a failure stop and hand it to the spec writer; do not
# look into the files.
set -euo pipefail

sha() { python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$1"; }
guard() {
	if [ ! -f "$1" ]; then
		echo "lot4 cut: $1 not found (run from the repository root)" >&2
		exit 2
	fi
	if [ "$(sha "$1")" != "$2" ]; then
		echo "lot4 cut: $1 is not the file this cut was written for (it changed since the spec); nothing changed; ask the main session" >&2
		exit 1
	fi
}
guard system/libs/pad.c                   42cb00d666639723145fb279d858344268bb1f7aaa5e6c9eab67e6e496a1b968
guard system/libs/np_session_signaling.c  3bd8525db9270b679522c7bf635eafc6921f825ec161a045a1bfddd0d9d8ec00
guard system/libs/signin_dialog.c         b908a0a8b31defff795e5e85a2fe65d84e1af0ac2458a4b41b7b251502dadf99
guard system/test_signin_dialog.c         36b7f316694db6c8d725b0ca2eef17e8d42f770d14052397c084a576c06aa5fc
guard system/libs/convert_keycode.c       453277b26f51fd1dca279b2c5df1d31faf1f769e70d2e3a9ab35976efeb8060b
guard system/test_http2.c                 665274b6ea72d5ed6e6d75468810e90a5d429b6d55d14bb821592bd1d55cc262
guard system/test_http.c                  9698e51e03c5b0a82dbe5983cd494922f946f5cd1fa5efd031144b29ad47fe97
guard system/test_net.c                   8e808a7e388b61de3aa566eb99a814e6b55a01fdaa02fdc7fdd203924a6f8072

# whole files: emptied but for the licence line, to be written again from the spec
empty() {
	local n
	n=$(wc -l < "$1")
	printf '%s\n' '// SPDX-License-Identifier: MIT' > "$1"
	echo "lot4 cut: $1: emptied ($n lines before, 1 now: the SPDX line)"
}

cut() {
	local spec=$1 file=$2 before out
	shift 2
	before=$(wc -l < "$file")
	if ! out=$(python -I tools/clean_room_cut.py "$file" "$@" --spec "$spec" 2>&1); then
		echo "lot4 cut: FAILED on $file (nothing changed there); give this to the spec writer" >&2
		exit 1
	fi
	echo "lot4 cut: $file: $# ranges removed ($before lines before, $(wc -l < "$file") now)"
}

PAD=research/clean-room/pad.md
LOT=research/clean-room/lot4.md

# A. libScePad: the state, the handle rules and every exported function
cut "$PAD" system/libs/pad.c lines:40-52 lines:54-54 lines:56-60 lines:116-254 lines:494-559 lines:569-603 lines:605-805

# B, C. session signaling; the sign-in dialog and its test
empty system/libs/np_session_signaling.c
empty system/libs/signin_dialog.c
empty system/test_signin_dialog.c

# D. libSceConvertKeycode: the availability rule with its two uses, the letter exchange
cut "$LOT" system/libs/convert_keycode.c lines:83-93 lines:104-105 lines:128-135 lines:182-183

# E. the copied test blocks
cut "$LOT" system/test_http2.c lines:2075-2079 lines:2094-2141 lines:2167-2167 lines:2177-2257 lines:2277-2286
cut "$LOT" system/test_http.c lines:978-1021
cut "$LOT" system/test_net.c lines:2207-2242

echo "lot4 cut: done; write the new code from $PAD and $LOT"
