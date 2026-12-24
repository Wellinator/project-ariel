#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/av-videoout.md. Run from the repository root WITHOUT opening
# this file or the lines it removes: bash research/clean-room/cuts/av-videoout.sh
# It removes, from system/libs/videoout.c, the three title-visible functions the spec rewrites, the
# helpers and comment blocks that served them, and the header's sources paragraph. It prints only
# counts.
set -euo pipefail
f=system/libs/videoout.c
spec=research/clean-room/av-videoout.md
want=32cd5871e45d6f4a41068a512fd6c762a7ae4bb6f6c01b17ca5145e2df45d3f2
if [ ! -f "$f" ]; then
	echo "cuts/av-videoout.sh: $f not found (run from the repository root)" >&2
	exit 2
fi
have=$(python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$f")
if [ "$have" != "$want" ]; then
	echo "cuts/av-videoout.sh: $f is not the file this cut was written for (it changed since the spec); ask the main session" >&2
	exit 1
fi
before=$(wc -l < "$f")
if ! python -I tools/clean_room_cut.py "$f" \
	lines:6-10 lines:172-177 sceVideoOutOpen lines:276-283 sceVideoOutIsOutputSupported \
	lines:2875-2885 lines:2899-2904 sceVideoOutRegisterBuffers2 \
	--spec "$spec" > /dev/null; then
	echo "cuts/av-videoout.sh: the cut tool refused; $f is unchanged; ask the main session" >&2
	exit 1
fi
after=$(wc -l < "$f")
marks=$(grep -c 'clean-room: .* removed (research/clean-room/av-videoout.md)' "$f" || true)
echo "cuts/av-videoout.sh: $f: 8 spans cut, $marks markers, $before lines before, $after after"
