#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/json2.md. Run from the repository root WITHOUT opening this
# file: bash research/clean-room/cuts/json2.sh
# The whole of system/libs/json2.c goes: the file is emptied, without displaying it.
set -euo pipefail
f=system/libs/json2.c
want=38bc5c72fc846444f55c50f00bc84202935c5cec88c9a31b621a3fb4aa3131a0
have=$(python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$f")
if [ "$have" != "$want" ]; then
	echo "cuts/json2.sh: $f is not the file this cut was written for (it changed since the spec); ask the main session" >&2
	exit 1
fi
lines=$(wc -l < "$f")
: > "$f"
echo "cuts/json2.sh: $f emptied ($lines lines removed)"
