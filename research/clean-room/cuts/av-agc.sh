#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/av-agc.md. Run from the repository root WITHOUT opening this
# file or the lines it removes: bash research/clean-room/cuts/av-agc.sh
# It removes the audited parts of system/libs/agc_shader.c and system/libs/agc_cb.c (section 1 of the
# spec) and prints only line counts. Each file is checked against the version the spec was written for.
set -euo pipefail
spec=research/clean-room/av-agc.md
sha() { python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$1"; }
check() {
	if [ ! -f "$1" ]; then
		echo "cuts/av-agc.sh: $1 not found (run from the repository root)" >&2
		exit 2
	fi
	if [ "$(sha "$1")" != "$2" ]; then
		echo "cuts/av-agc.sh: $1 is not the file this cut was written for (it changed since the spec); ask the main session" >&2
		exit 1
	fi
}
a=system/libs/agc_shader.c
b=system/libs/agc_cb.c
check "$a" 92b94f268c7356fab83664dd9effedbe82096489bf15f2610e03cf3d56cd1eee
check "$b" afb3d9bd8cfb71f8e2341ab4d0fec6a8fd33681576315f0ad3042b08c3153bc1
cut() {
	local f=$1
	shift
	local before after
	before=$(wc -l < "$f")
	python -I tools/clean_room_cut.py "$f" "$@" --spec "$spec" > /dev/null
	after=$(wc -l < "$f")
	echo "av-agc cut: $f: $# spans, $before lines before, $after after"
}
cut "$a" lines:74-111 lines:660-665 lines:667-668 lines:674-680 lines:745-755 lines:782-1190
cut "$b" lines:763-787 lines:791-840 lines:1105-1158 lines:1193-1212 lines:1625-1690
