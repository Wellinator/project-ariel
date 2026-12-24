#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/http.md (libSceHttp2 and libSceHttp: http2_cookie.c,
# http_xfer.c with http_xfer.h, http2.c, http.c). Run from the repository root, once, WITHOUT
# opening this file or the lines it removes:
#     bash research/clean-room/cuts/http.sh
# Every file is checked against the hash it had when the spec was written before anything is
# changed; if one differs, nothing is changed: ask the main session. Private helpers and tables are
# cut by line range, so the markers left behind carry no old helper name; title-visible functions
# are cut by name. The tool's own output is kept out of sight: only counts are printed. On a
# failure stop and hand it to the spec writer; do not look into the files.
set -euo pipefail
SPEC=research/clean-room/http.md

sha() { python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$1"; }
guard() {
	if [ ! -f "$1" ]; then
		echo "http cut: $1 not found (run from the repository root)" >&2
		exit 2
	fi
	if [ "$(sha "$1")" != "$2" ]; then
		echo "http cut: $1 is not the file this cut was written for (it changed since the spec); nothing changed; ask the main session" >&2
		exit 1
	fi
}
guard system/libs/http2_cookie.c c0fb506885ca45171d76cbc7c4a1fb4608492cbf6c88089e90c7af654b5b915f
guard system/libs/http_xfer.c 0fe40d78ddecc793ae42e5de72055a130db4042a439098c31b7a39f0ace7f621
guard system/libs/http_xfer.h e8bfdddf5a08b0fe14417c43773b9ffd47cab6aaa6f57d7562cdfef09c81c502
guard system/libs/http2.c 09f76c285f648e687b8fe9fc007f896b6453ca71457539a0bcb75e6a5b6b7676
guard system/libs/http.c 6fa2d03fd1e07d04477bd605f6dddff91a2ca6842f6836aff01c6486e9836a54

cut() {
	local file=$1
	shift
	local out
	if ! out=$(python -I tools/clean_room_cut.py "$file" "$@" --spec "$SPEC" 2>&1); then
		echo "http cut: FAILED on $file (nothing changed there); give this to the spec writer" >&2
		exit 1
	fi
	echo "http cut: $file: $(printf '%s\n' "$out" | grep -c 'lines removed') items removed"
}

# one exact text replacement in a comment (a stale reference to removed code), shown only as a count
reword() {
	python -I - "$1" "$2" "$3" <<'EOF'
import sys
path, old, new = sys.argv[1], sys.argv[2], sys.argv[3]
with open(path, encoding="utf-8", newline="") as f:
    text = f.read()
if text.count(old) != 1:
    sys.exit("http cut: a comment to reword was not found once in " + path)
with open(path, "w", encoding="utf-8", newline="") as f:
    f.write(text.replace(old, new))
print("http cut: " + path + ": 1 comment reworded")
EOF
}

# 1. the cookie store: the whole file goes, its licence line stays
f=system/libs/http2_cookie.c
n=$(wc -l < "$f")
printf '%s\n' '// SPDX-License-Identifier: MIT' > "$f"
echo "http cut: $f emptied ($n lines before, 1 now: the SPDX line)"

# 2. the HTTP/2 engine and its hooks in the HTTP/1.x engine; its per-request state in the header
cut system/libs/http_xfer.c lines:108-110 lines:130-130 lines:619-995 lines:1039-1043 lines:1149-1150
cut system/libs/http_xfer.h lines:77-87
reword system/libs/http_xfer.h ', http_xfer.c h2_on_frame) */' ') */'

# 3. libSceHttp2: the defaults table, the header list of a hop, the header checks,
#    sceHttp2AddRequestHeader, the redirect field rules, the send's exchange-and-redirect loop
cut system/libs/http2.c lines:159-165 lines:634-689 lines:718-739 sceHttp2AddRequestHeader lines:898-917 lines:1018-1112
reword system/libs/http2.c '(http_xfer.c, h2_on_frame: the' '(the'

# 4. libSceHttp: sceHttpUriEscape and its character test
cut system/libs/http.c lines:768-772 sceHttpUriEscape

echo "http cut: done; write the new code from research/clean-room/http.md"
