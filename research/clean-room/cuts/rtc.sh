#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/rtc.md. Run from the repository root WITHOUT opening this
# file or the lines it removes: bash research/clean-room/cuts/rtc.sh
# It removes the whole lot-3 body of system/libs/rtc.c (everything after
# sceRtcGetCurrentNetworkTick) and prints only line counts.
set -euo pipefail
f=system/libs/rtc.c
spec=research/clean-room/rtc.md
want=e836e5b91b801ca005c7b51b0d67ba7e817c1b9f240a8351c421b2ab65633cf3
have=$(python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$f")
if [ "$have" != "$want" ]; then
	echo "cuts/rtc.sh: $f is not the file this cut was written for (it changed since the spec); ask the main session" >&2
	exit 1
fi
python -I tools/clean_room_cut.py "$f" lines:62-406 --spec "$spec"
