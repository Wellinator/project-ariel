#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/final-sweep.md. Run from the repository root, once per part,
# WITHOUT opening this file or the lines it removes:
#     bash research/clean-room/cuts/final-sweep.sh main      (sections 3.1 and 3.2)
#     bash research/clean-room/cuts/final-sweep.sh atrac9    (section 3.3)
#     bash research/clean-room/cuts/final-sweep.sh wait      (section 3.4, only if the author decides it)
# Each block is found by the hash of its own lines, not by its place, so work landed elsewhere in the
# same file does not disturb the cut. Every block of the part is looked for before anything is
# changed: if one is missing (changed, or cut already) nothing is changed; ask the main session. Only
# file names and counts are printed. On a failure stop and hand it to the spec writer; do not look
# into the files.
set -euo pipefail

part=${1:-}
case "$part" in
main | atrac9 | wait) ;;
*)
	echo "usage: bash research/clean-room/cuts/final-sweep.sh main|atrac9|wait" >&2
	exit 2
	;;
esac
if [ ! -f tools/clean_room_cut.py ]; then
	echo "final-sweep cut: run from the repository root" >&2
	exit 2
fi

SPEC=research/clean-room/final-sweep.md

# part, spec, file, lines in the block, SHA-256 of the block (LF line ends)
table() {
	cat <<EOF
main $SPEC system/libs/convert_keycode.c 11 5088c2f6fdc151d4c171cb0aa0afb46167464f6274aa9073491f461d807e8231
main $SPEC system/libs/convert_keycode.c 8 c24793aa5914c4e4e2ebd6757a6647617afb9d49b2c1b4f7a359f36480ab70cf
main $SPEC system/libs/convert_keycode.c 9 71e870248e6f07d25210d82df38e5631549446da81901f4f55475c74e5ce99cb
main $SPEC system/test_convert_keycode.c 10 92757d269e1c736bf2504f77d4a659f50554939d989572f6cb327eb66101cd51
main $SPEC system/test_convert_keycode.c 7 8e14d63a10ab39a2e52d89c32a4507298670569356267237cb188b8ed3a82a71
main $SPEC system/test_convert_keycode.c 7 4cb9b6eeb2a2152e2926a3e3fe3d31dca9c6ff2233734b759595abcc4015526f
main $SPEC system/libs/fps_overlay.c 16 d449ce4bfbec459168fcbe3392b65b430bdb9c99289ab1214556b6893c9f2afb
main $SPEC system/test_fps.c 3 abe6f34905d64815f0e5d26417ce328e3743a6ccfeaff4b55485b2f080d981d4
atrac9 $SPEC system/libs/libatrac9/decinit.c 10 10869e3d4ffa3b924c325493e1e59dbc580b200cd7f6aee19b98b6b2d4248f64
atrac9 $SPEC system/libs/libatrac9/unpack.c 9 a969f19c8d4da1655afa6fe2fbac04c5e904c775cf1103e541a32363d44a81cc
atrac9 $SPEC system/libs/libatrac9/utility.c 6 a153d91429b8754e34175736611fe4e782b72e22a8c94e52b07e0f892a279add
wait $SPEC system/libs/sync_on_address.c 103 4af6302940fe914116857ab0030479583ac072eaadb968773ed45f8a188029fd
wait $SPEC system/libs/sync_on_address.c 30 7e7e480b1c84ceec4551a0dec2250562a540eb3c5f346673159876337c16a671
EOF
}

# finds every block: one output line per file, "spec file lines:A-B ..."
locate='
import hashlib, sys
files, order = {}, []
for row in sys.argv[1].splitlines():
    part, spec, name, count, want = row.split()
    if part != sys.argv[2]:
        continue
    if name not in files:
        try:
            data = open(name, "rb").read()
        except OSError:
            sys.exit("final-sweep cut: " + name + " not found")
        lf = bytes([10])
        rows = [r + lf for r in data.replace(bytes([13, 10]), lf).split(lf)]
        files[name] = (spec, rows, [])
        order.append(name)
    spec, rows, spans = files[name]
    n = int(count)
    at = [i for i in range(len(rows) - n + 1) if hashlib.sha256(b"".join(rows[i:i + n])).hexdigest() == want]
    if len(at) != 1:
        sys.exit("final-sweep cut: a block of %s was found %d times: the file changed since the spec, or was cut already"
                 % (name, len(at)))
    spans.append("lines:%d-%d" % (at[0] + 1, at[0] + n))
for name in order:
    spec, rows, spans = files[name]
    print(spec, name, *spans)
'
if ! found=$(python -I -c "$locate" "$(table)" "$part"); then
	echo "final-sweep cut: nothing changed; ask the main session" >&2
	exit 1
fi

printf '%s\n' "$found" | tr -d '\r' | while read -r spec file spans; do
	before=$(wc -l < "$file")
	# shellcheck disable=SC2086
	if ! python -I tools/clean_room_cut.py "$file" $spans --spec "$spec" > /dev/null 2>&1; then
		echo "final-sweep cut: FAILED on $file (nothing changed there); give this to the spec writer" >&2
		exit 1
	fi
	set -- $spans
	echo "final-sweep cut: $file: $# ranges removed ($before lines before, $(wc -l < "$file") now)"
done

echo "final-sweep cut: $part done"
