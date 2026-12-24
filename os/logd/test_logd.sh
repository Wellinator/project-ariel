#!/bin/sh
# SPDX-License-Identifier: MIT
# The offline test of ariel-logd (sdk/PROPOSAL-launcher-log.md): builds ariel-logd, its defective
# twins (-DLOGD_BLOCKING_CLIENT, -DLOGD_KEEP_FIRST_CLIENT, -DLOGD_NO_LINE_SKIP), ariel-logcat and test_logd.c for the host, then runs each check
# and its control. A check must pass; its control must fail, which proves the check sees the
# defect. What each case does: the header of test_logd.c.
#
# On the Windows PC (about 30 s; a tmpfs /tmp like the board's /run):
#   MSYS_NO_PATHCONV=1 docker run --rm --tmpfs /tmp:exec,size=512m \
#     -v "D:/BC-250/Project Ariel-title-d:/work" -w /work ariel-dev:f44 sh os/logd/test_logd.sh
set -u
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d "${TMPDIR:-/tmp}/logd-build-XXXXXX")"
trap 'rm -rf "$out"' EXIT
cc="${CC:-gcc}"
flags="-std=gnu11 -O2 -Wall -Wextra -Werror"
$cc $flags -o "$out/ariel-logd" "$here/ariel-logd.c" &&
$cc $flags -DLOGD_BLOCKING_CLIENT -o "$out/ariel-logd-blocking" "$here/ariel-logd.c" &&
$cc $flags -DLOGD_KEEP_FIRST_CLIENT -o "$out/ariel-logd-keepfirst" "$here/ariel-logd.c" &&
$cc $flags -DLOGD_NO_LINE_SKIP -o "$out/ariel-logd-noskip" "$here/ariel-logd.c" &&
$cc $flags -o "$out/ariel-logcat" "$here/ariel-logcat.c" &&
$cc $flags -o "$out/test_logd" "$here/test_logd.c" || { echo "test_logd: FAIL build"; exit 1; }

bad=0
# run <name> <expect pass|fail> <ariel-logd> <case>
run() {
    t0=$(date +%s)
    "$out/test_logd" "$3" "$4"
    rc=$?
    t=$(( $(date +%s) - t0 ))
    if [ "$rc" = 2 ]; then verdict="ERROR (the test itself)"; bad=1
    elif [ "$2" = pass ] && [ "$rc" = 0 ]; then verdict="ok (passed)"
    elif [ "$2" = fail ] && [ "$rc" = 1 ]; then verdict="ok (failed, as a control must)"
    else verdict="WRONG (expected to $2)"; bad=1; fi
    echo "test_logd: $1: $verdict [${t} s]"
}

run "a  the board's files bounded, the newest line kept" pass "$out/ariel-logd" a
run "a  control: no rotation" fail "$out/ariel-logd" a-control
run "b  a client from the start gets every line in order" pass "$out/ariel-logd" b
run "b  control: the client 1 s late, a 256 KiB ring" fail "$out/ariel-logd" b-control
run "c  a stalled client never holds the writer; losses counted" pass "$out/ariel-logd" c
run "c  control: blocking client writes (-DLOGD_BLOCKING_CLIENT)" fail "$out/ariel-logd-blocking" c
run "d  ariel-logd killed: PID 1's drain keeps the writer going, the file whole" pass "$out/ariel-logd" d
run "d  control: the read end held but not read (the writer held)" fail "$out/ariel-logd" d-nodrain
run "d  control: nobody else holds the read end" fail "$out/ariel-logd" d-control
run "e  a second client replaces the first and starts at a whole line" pass "$out/ariel-logd" e
run "e  control: the second client refused (-DLOGD_KEEP_FIRST_CLIENT)" fail "$out/ariel-logd-keepfirst" e
run "e  control: no skip to a whole line (-DLOGD_NO_LINE_SKIP)" fail "$out/ariel-logd-noskip" e

# ariel-logcat against a live ariel-logd: one line in, the same line out
sock="$out/log.sock"
mkfifo "$out/fifo"
"$out/ariel-logd" --file "$out/l.log" --sock "$sock" --drain-ms 2000 < "$out/fifo" 2>/dev/null &
exec 3> "$out/fifo"
i=0; while [ ! -S "$sock" ] && [ $i -lt 200 ]; do sleep 0.01; i=$((i + 1)); done
"$out/ariel-logcat" "$sock" > "$out/cat.out" 3>&- &
cat_pid=$!
sleep 0.2
echo "logcat line 1" >&3
sleep 0.2
exec 3>&-
wait "$cat_pid"; cat_rc=$?
wait
if [ "$cat_rc" = 0 ] && [ "$(cat "$out/cat.out")" = "logcat line 1" ]; then
    echo "test_logd: logcat  copies the stream to stdout until the end: ok (passed)"
else
    echo "test_logd: logcat  copies the stream to stdout until the end: WRONG (exit $cat_rc, got: $(head -c 200 "$out/cat.out"))"; bad=1
fi
"$out/ariel-logcat" "$out/none.sock" 2>/dev/null
if [ $? = 1 ]; then echo "test_logd: logcat  control: no server is exit 1: ok"
else echo "test_logd: logcat  control: no server is exit 1: WRONG"; bad=1; fi

if [ "$bad" = 0 ]; then echo "test_logd: PASS"; else echo "test_logd: FAIL"; fi
exit "$bad"
