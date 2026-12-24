#!/usr/bin/env bash
# Clean-room cut for research/clean-room/agc-defaults.md. Run from the repository root, once, WITHOUT
# opening this file or the lines it removes:
#     bash research/clean-room/cuts/agc-defaults.sh
# Each block is found by the hash of its own lines, not by its place, so work landed elsewhere in the
# same file does not disturb the cut. "cut" removes a block of a file; "drop" deletes the file, which
# must be the block and nothing else. Every block is looked for before anything is changed: if one is
# missing (changed, or cut already) nothing is changed; ask the main session. Only file names and
# counts are printed. On a failure stop and hand it to the spec writer; do not look into the files.
set -euo pipefail

if [ $# -ne 0 ]; then
	echo "usage: bash research/clean-room/cuts/agc-defaults.sh" >&2
	exit 2
fi
if [ ! -f tools/clean_room_cut.py ]; then
	echo "agc-defaults cut: run from the repository root" >&2
	exit 2
fi

SPEC=research/clean-room/agc-defaults.md

# action, file, lines in the block, SHA-256 of the block (LF line ends)
table() {
	cat <<EOF
cut sdk/src/draw.c 35 e0b9904161523a837df0d01c4afe86cb0cf64eeef76bacdcec4c5b7d3629b986
cut system/libs/agc.c 60 93e9bb92238dcc12107799f33ec09a6770d3c4a880c1276aaada6d5a4a6c7e0a
cut system/test_agc_submit.c 27 8fed5647b853a7f5dfe98f982357a0064cbdbcd26340378071c2cf3575c883e9
drop system/libs/agc_defaults_v8.c 331 a96e257482b1285276f67bb9cfc030edd412a263f691420f46ad958f8e550c5b
drop system/libs/agc_defaults_v10.c 345 a8c32c095925477a6e973842b06c013d6678e5348ee65480e1c2ed72a83eaea7
drop system/libs/agc_defaults_v11.c 355 ed3301febf7396fc54c6df81496c820f62e28b7e564be3f9d104964509559f23
drop tools/agc_defaults.py 105 8098099c5f6eb19a21a8cd77e3ab7097c042fa7afce6dae5a8bf906f6ba4388c
EOF
}

# finds every block: one output line per block, "action file lines:A-B"
locate='
import hashlib, sys
found = []
for row in sys.argv[1].splitlines():
    action, name, count, want = row.split()
    try:
        data = open(name, "rb").read()
    except OSError:
        sys.exit("agc-defaults cut: " + name + " not found")
    lf = bytes([10])
    rows = [r + lf for r in data.replace(bytes([13, 10]), lf).split(lf)]
    if rows[-1] == lf:
        rows.pop()
    n = int(count)
    at = [i for i in range(len(rows) - n + 1) if hashlib.sha256(b"".join(rows[i:i + n])).hexdigest() == want]
    if len(at) != 1:
        sys.exit("agc-defaults cut: a block of %s was found %d times: the file changed since the spec, or was cut "
                 "already" % (name, len(at)))
    if action == "drop" and len(rows) != n:
        sys.exit("agc-defaults cut: %s holds more than the block: it changed since the spec" % name)
    found.append("%s %s lines:%d-%d" % (action, name, at[0] + 1, at[0] + n))
print(*found, sep=chr(10))
'
if ! found=$(python -I -c "$locate" "$(table)"); then
	echo "agc-defaults cut: nothing changed; ask the main session" >&2
	exit 1
fi

printf '%s\n' "$found" | tr -d '\r' | while read -r action file span; do
	before=$(wc -l < "$file")
	if [ "$action" = drop ]; then
		if ! git rm -q -- "$file" > /dev/null 2>&1; then
			echo "agc-defaults cut: FAILED to delete $file; give this to the spec writer" >&2
			exit 1
		fi
		echo "agc-defaults cut: $file: deleted ($before lines)"
		continue
	fi
	if ! python -I tools/clean_room_cut.py "$file" "$span" --spec "$SPEC" > /dev/null 2>&1; then
		echo "agc-defaults cut: FAILED on $file (nothing changed there); give this to the spec writer" >&2
		exit 1
	fi
	echo "agc-defaults cut: $file: 1 range removed ($before lines before, $(wc -l < "$file") now)"
done

echo "agc-defaults cut: done"
