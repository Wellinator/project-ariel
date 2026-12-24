#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The clean-room cut of system/libs/savedata.c (research/clean-room/savedata.md, section 1).
# Run from the repository root, without opening this script or the file it cuts:
#     bash research/clean-room/cuts/savedata.sh
# The whole file is derived, so nothing of it is kept but its licence line. Only counts are printed.
set -euo pipefail

f=system/libs/savedata.c
if [ ! -f "$f" ]; then
	echo "savedata cut: $f not found (run from the repository root)" >&2
	exit 2
fi
if ! head -n 1 "$f" | grep -qx '// SPDX-License-Identifier: MIT'; then
	echo "savedata cut: $f does not start with the MIT SPDX line; nothing changed" >&2
	exit 1
fi
n=$(wc -l < "$f")
printf '%s\n' '// SPDX-License-Identifier: MIT' > "$f"
echo "savedata cut: $f emptied ($n lines before, 1 now: the SPDX line); write it from research/clean-room/savedata.md"
