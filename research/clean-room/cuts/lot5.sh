#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/lot5-ampr.md, lot5.md and register.md. Run from the repository
# root, once per part, WITHOUT opening this file or the lines it removes:
#     bash research/clean-room/cuts/lot5.sh main        (lot5-ampr.md and lot5.md)
#     bash research/clean-room/cuts/lot5.sh register    (register.md, the UI track's file)
# Each block is found by the hash of its own lines, not by its place, so work landed elsewhere in the
# same file does not disturb the cut. Every block of the part is looked for before anything is
# changed: if one is missing (changed, or cut already) nothing is changed; ask the main session. Only
# file names and counts are printed. On a failure stop and hand it to the spec writer; do not look
# into the files.
set -euo pipefail

part=${1:-}
case "$part" in
main | register) ;;
*)
	echo "usage: bash research/clean-room/cuts/lot5.sh main|register" >&2
	exit 2
	;;
esac
if [ ! -f tools/clean_room_cut.py ]; then
	echo "lot5 cut: run from the repository root" >&2
	exit 2
fi

AMPR=research/clean-room/lot5-ampr.md
LOT=research/clean-room/lot5.md
REG=research/clean-room/register.md

# part, spec, file, lines in the block, SHA-256 of the block (LF line ends)
table() {
	cat <<EOF
main $AMPR system/libs/ampr.c 45 bfd318102aa475adf6eb6ff5b9d6f311799f2b713203e6dc9692683ebe7053f1
main $AMPR system/libs/ampr.c 71 0ac4e7bedd94fa4f09cb77692efaa3c10771021cef95a0da75bb78d91594ce93
main $AMPR system/libs/ampr.c 173 c8bd042308b5df3e3b1a5833897b5125c86d2844b044dcb3103ecb0b154c2e24
main $AMPR system/libs/ampr.c 369 cc6fbce1d26dbcf7032a9591e491c2285d671ab68870ddfff45ad486812637a1
main $AMPR system/libs/apr_cmd.h 20 c7e9569d5c897457f2319dcfb82f12ac4fa722e2eadc9ce7b3a27cd59164bd1d
main $AMPR system/libs/kernel_apr.c 11 f32cd1e523188a6bd351b53cdcb33fa5cfb92e1199d19b25abf926a7970ebff7
main $AMPR system/libs/kernel_apr.c 125 8ae72d73ff9bb658124e729e5e05c076d76e0bd38be56ea7a73237a761b081e2
main $LOT system/libs/net.c 78 d4011e0e59768d88d3fea0da8ed66698f876f6ca936e7556c1416069bc8b35c2
main $LOT system/libs/libc_internal.c 8 9068550059a185d4062b53eaff0cfdf3374a680670f4599e01bfbc958a22efb9
main $LOT system/libs/libc_internal.c 1 d758369d9f7b199d71c8fab46c1115209c71a14572aef1db4cce6484c0923169
main $LOT system/libs/libc_internal.c 22 6ca2b87f35fd94238e3a14042b0537157bf1e3c57461cd4d12577af191643d95
main $LOT system/libs/libc_internal.c 2 3f3e27fdf5bea025f2b606bbb3abfd5032dc47d77eb666bb283220f7255ea311
main $LOT system/libs/libc_internal.c 10 5b1f1705fd611dd01e089f81b1ecf3e4e8766f0245634d13772d3175bc3ea90f
main $LOT system/libs/kernel_context.c 11 c4e6ab2d080f64e65f02e89f6a0c7c3ef23e8066a1db7e89185a2ce3c044abc6
main $LOT system/libs/kernel_context.c 38 c7e94682a6392737ed8e4630e7faa4dd8bdf976076d8837bb92372f23696088d
main $LOT system/libs/agc.c 92 fbeb49ffdde6c19f76ce4e73d86bd0dd183e3d5ad9fba2ecc7b8ed3f2046e2b3
main $LOT system/libs/http2.c 130 27c6cff1149faafbedec5a02f392ceb4d18281bcd3f0175ec84b960b98b60aa6
main $LOT system/test_net.c 45 1fb204a34dae82dca3765c17f15c3b217b222b33348bec5a2d19d2c8cb15bc03
main $LOT system/test_libc_internal.c 34 4e5e93f37220884f5783728ea7b37901846825bce051810c4aee06aacb715984
main $LOT system/test_agc.c 84 a19ddee7a5a014f1057615a4e0806dd1b64f6f237a9b68d8982cd664fcfb3b91
main $LOT tests/agc/agc_draw.c 8 6b206b7e23b0fd44c6d09ebc29088cc7ab7c15ec60724109503819bf34753732
main $LOT tests/graphics/desc_read_test.c 8 878484b3f3676d2aadd4ad47f5a8b704302f759a994be862d9c8026f14f121d3
main $LOT tests/graphics/tex_test.c 8 f42e2e0038b3a6fc06254f8d54d97d78e81268735180c90ac9ec4ae08ffa9ade
register $REG shell/launcher/register.h 43 4357342e7fd33d050414ea6253e9bc916b745efb1f875b09775a0ec776e62101
register $REG shell/launcher/register.h 97 428966c1885b7253c7a8c1982f2a35f41d4dfabe2b7628e0a11db404033bcbd0
register $REG shell/reg_sched_test.c 267 81d19674dd5b2e559b53b1548c390a9dd1c77cc4e319ee0f464e554792f037e9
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
            sys.exit("lot5 cut: " + name + " not found")
        lf = bytes([10])
        rows = [r + lf for r in data.replace(bytes([13, 10]), lf).split(lf)]
        files[name] = (spec, rows, [])
        order.append(name)
    spec, rows, spans = files[name]
    n = int(count)
    at = [i for i in range(len(rows) - n + 1) if hashlib.sha256(b"".join(rows[i:i + n])).hexdigest() == want]
    if len(at) != 1:
        sys.exit("lot5 cut: a block of %s was found %d times: the file changed since the spec, or was cut already"
                 % (name, len(at)))
    spans.append("lines:%d-%d" % (at[0] + 1, at[0] + n))
for name in order:
    spec, rows, spans = files[name]
    print(spec, name, *spans)
'
if ! found=$(python -I -c "$locate" "$(table)" "$part"); then
	echo "lot5 cut: nothing changed; ask the main session" >&2
	exit 1
fi

printf '%s\n' "$found" | tr -d '\r' | while read -r spec file spans; do
	before=$(wc -l < "$file")
	# shellcheck disable=SC2086
	if ! python -I tools/clean_room_cut.py "$file" $spans --spec "$spec" > /dev/null 2>&1; then
		echo "lot5 cut: FAILED on $file (nothing changed there); give this to the spec writer" >&2
		exit 1
	fi
	set -- $spans
	echo "lot5 cut: $file: $# ranges removed ($before lines before, $(wc -l < "$file") now)"
done

echo "lot5 cut: $part done"
