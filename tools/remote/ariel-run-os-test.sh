#!/bin/sh
# SPDX-License-Identifier: MIT
# The ArielOS runner (tools/remote/ariel-run-os.sh) under the image's own userland: its busybox sh,
# sleep, kill, setsid, awk and tail, from the built Buildroot target, in a chroot. No board, no GPU.
#   docker run --rm --user 0 --cap-add SYS_ADMIN -v <volume>:/build:ro -v <repo>:/work:ro \
#       ariel-os-builder:2025.02.19 sh /work/tools/remote/ariel-run-os-test.sh [--control]
# (`ariel check` runs both; <volume>: the worktree's build volume, `os/build.sh volume-name`.)
# The outer part copies /build/arielos/target to /tmp/rootfs, mounts /proc and /dev there and runs
# the inner part (--inner) with /bin/sh of the image.
# Checks, on a synthetic plan with a fake `dmesg` first on PATH:
#   exit 0 -> PASS; exit 3 -> FAIL 3; a case past its timeout -> TIMEOUT 124; a case that ignores
#   SIGTERM -> TIMEOUT 137 after the 5 s grace; a timed-out case's background child is killed too;
#   a visual question with --no-visual -> UNVERIFIED; a malformed line -> plan-line-N FAIL; without
#   --keep-going a case after a failure -> SKIP; ARIEL_TESTS_DIR is the run's tests/; a case's
#   .dmesg holds only the kernel lines new since it started, or the whole buffer under a note when
#   the line before it is gone; meta.env (commit, system=arielos), LATEST, exitcodes.txt; the
#   runner's own exit (1 with failures, 0 when all pass); kms and sudo cases refused (exit 3, no
#   run folder), a kms case not selected by --only does not refuse the run; a mount case (S6's
#   dbg-mount) is not refused.
# --control: three planted defects in copies of the runner (the 124 mapping, the kernel-log
#   slicing, the skip after a failure); each must make the checks fail, else the control fails.

if [ "$1" != --inner ]; then
    set -e
    here="$(cd "$(dirname "$0")" && pwd)"
    tgt=/build/arielos/target
    [ -x "$tgt/bin/busybox" ] || { echo "no ArielOS target at $tgt (os/build.sh)"; exit 2; }
    rm -rf /tmp/rootfs; cp -a "$tgt" /tmp/rootfs
    mkdir -p /tmp/rootfs/proc /tmp/rootfs/dev /tmp/rootfs/t /tmp/rootfs/tmp
    mount -t proc proc /tmp/rootfs/proc
    mount --bind /dev /tmp/rootfs/dev       # the target has no device nodes (devtmpfs at boot)
    cp "$here/ariel-run-os-test.sh" "$here/ariel-run-os.sh" /tmp/rootfs/t/
    set +e
    if [ "$1" != --control ]; then
        chroot /tmp/rootfs /bin/sh /t/ariel-run-os-test.sh --inner /t/ariel-run-os.sh
        rc=$?
    else
        rc=0
        for m in 's/echo 124 > "\$3"/echo 1 > "$3"/' \
                 's/BEGIN { f = (m == "") }/BEGIN { f = 1 }/' \
                 's/\[ \$KEEP = 0 \]/[ $KEEP = 9 ]/'; do
            sed "$m" /tmp/rootfs/t/ariel-run-os.sh > /tmp/rootfs/t/mutant.sh
            if cmp -s /tmp/rootfs/t/ariel-run-os.sh /tmp/rootfs/t/mutant.sh; then
                echo "[bad] control: the defect '$m' was not planted (the runner changed?)"; rc=1; continue
            fi
            if chroot /tmp/rootfs /bin/sh /t/ariel-run-os-test.sh --inner /t/mutant.sh > /tmp/mutant.log 2>&1; then
                echo "[bad] control: the defect '$m' was NOT seen"; rc=1
            else
                echo "[ok] control: the defect '$m' was seen ($(grep -c '^\[bad\]' /tmp/mutant.log) failed check(s))"
            fi
        done
    fi
    umount /tmp/rootfs/proc /tmp/rootfs/dev
    exit $rc
fi

# ---------------------------------------------------------------- inner part (the image's sh)
RUNNER="$2"
bad=0
check() {   # check WHAT COMMAND...
    w="$1"; shift
    if "$@"; then echo "[ok] $w"; else echo "[bad] $w"; bad=$((bad + 1)); fi
}
row() { awk -F '\t' -v n="$1" '$1 == n { print $3 " " $4 }' "$RUN/results.tsv"; }
eq() { [ "$1" = "$2" ] || { echo "    got [$1], expected [$2]"; return 1; }; }
runs() { ls "$HOME/ariel-lab/runs" | grep -vc LATEST; }

export HOME=/tmp/home
rm -rf "$HOME" /t/fake /t/late; mkdir -p "$HOME/ariel-lab/src/tests/plans" "$HOME/ariel-lab/src/tools/remote" /t/fake
cp "$RUNNER" "$HOME/ariel-lab/src/tools/remote/ariel-run-os.sh"
echo "test-commit @ now" > "$HOME/ariel-lab/src/.ariel-commit"
printf '#!/bin/sh\ncat /t/kern.log\n' > /t/fake/dmesg; chmod +x /t/fake/dmesg
export PATH="/t/fake:$PATH"
printf '%s\n' "[    1.000000] boot line one" "[    2.000000] amdgpu: old line before the run" > /t/kern.log
P="$HOME/ariel-lab/src/tests/plans"
cat > "$P/t.tests" <<'EOF'
# a synthetic plan
#!exit 3 = three
pass  | gfx-ok | 5 | echo hello; echo "$ARIEL_TESTS_DIR" > "$ARIEL_TESTS_DIR/pass.dir" |
fail3 | gfx-ok | 5 | exit 3 |
to    | gfx-ok | 2 | sleep 30 |
grp   | gfx-ok | 1 | (sleep 8; echo late > /t/late) & wait |
stub  | gfx-ok | 1 | trap "" TERM; sleep 20 |
kern  | gfx-ok | 5 | echo "[    9.000000] amdgpu 0000:01:00.0: ring gfx timeout" >> /t/kern.log |
wrap  | gfx-ok | 5 | echo "[   10.000000] after the wrap" > /t/kern.log |
vis   | gfx-ok | 5 | true | is it blue? |
bad   | gfx-ok | x | true |
EOF
printf '%s\n' "one | gfx-ok | 5 | true |" "scr | kms | 5 | true |" > "$P/k.tests"
printf '%s\n' "one | gfx-ok | 5 | true |" "root | gfx-ok | 5 | sudo true |" > "$P/s.tests"
SH="sh $HOME/ariel-lab/src/tools/remote/ariel-run-os.sh"

# run 1: every case, --keep-going
$SH t --keep-going --no-visual > /tmp/run1.out 2>&1; rc=$?
RUN="$HOME/ariel-lab/runs/$(cat "$HOME/ariel-lab/runs/LATEST")"
T="$RUN/tests"
check "runner exit 1 with failures" eq "$rc" 1
check "exit 0 -> PASS 0" eq "$(row pass)" "PASS 0"
check "exit 3 -> FAIL 3" eq "$(row fail3)" "FAIL 3"
check "past its timeout -> TIMEOUT 124" eq "$(row to)" "TIMEOUT 124"
check "SIGTERM ignored -> TIMEOUT 137" eq "$(row stub)" "TIMEOUT 137"
check "group: timed out -> TIMEOUT 124" eq "$(row grp)" "TIMEOUT 124"
check "visual question, --no-visual -> UNVERIFIED 0" eq "$(row vis)" "UNVERIFIED 0"
check "malformed line -> plan-line-9 FAIL" eq "$(row plan-line-9)" "FAIL -"
check "the case's output in its .log" grep -qx hello "$T/pass.log"
check "ARIEL_TESTS_DIR is the run's tests/" eq "$(cat "$T/pass.dir" 2>/dev/null)" "$T"
check "kernel log: only the new line" eq "$(cat "$T/kern.dmesg")" "[    9.000000] amdgpu 0000:01:00.0: ring gfx timeout"
check "kernel log: nothing new -> empty" eq "$(cat "$T/pass.dmesg")" ""
check "kernel log: mark gone -> note + buffer" eq "$(sed -n '1s/:.*//p;2p' "$T/wrap.dmesg")" "# ariel-run-os
[   10.000000] after the wrap"
check "meta.env: commit and system" grep -q '^system=arielos$' "$RUN/meta.env"
check "meta.env: commit" grep -q '^commit=test-commit @ now$' "$RUN/meta.env"
check "meta.env: duration_s" grep -q '^duration_s=[0-9]' "$RUN/meta.env"
check "exitcodes.txt" eq "$(cat "$RUN/exitcodes.txt")" "3 = three"
check "env.md written" grep -q '^### System' "$RUN/env.md"
check "ARIEL_RUN_ID printed" grep -q "^ARIEL_RUN_ID=$(basename "$RUN")\$" /tmp/run1.out
sleep 1
check "the timed-out case's child was killed" test ! -e /t/late

# run 2: no --keep-going: after fail3, kern is SKIP
$SH t --only pass,fail3,kern --no-visual > /tmp/run2.out 2>&1; rc=$?
RUN="$HOME/ariel-lab/runs/$(cat "$HOME/ariel-lab/runs/LATEST")"
check "--only: pass PASS" eq "$(row pass)" "PASS 0"
check "after a failure, no --keep-going -> SKIP" eq "$(row kern)" "SKIP -"
check "--only: an unselected case has no row" eq "$(row to)" ""

# refusals: exit 3 and no run folder
n0=$(runs)
$SH k > /tmp/run3.out 2>&1; rc=$?
check "kms case refused, exit 3" eq "$rc" 3
check "kms refusal names the case" grep -q 'case scr of plan k uses the screen' /tmp/run3.out
$SH s > /tmp/run4.out 2>&1; rc=$?
check "sudo command refused, exit 3" eq "$rc" 3
check "refusals make no run folder" eq "$(runs)" "$n0"
$SH k --only one > /tmp/run5.out 2>&1; rc=$?
check "a kms case not selected does not refuse; all pass -> exit 0" eq "$rc" 0

# a case that mounts debugfs (S6's dbg-mount, research/bc250-power-telemetry-reading.md section 2):
# not refused; a fake mount records its arguments (the chroot may not allow a real mount)
printf '#!/bin/sh\necho "$*" > /t/mount.args\n' > /t/fake/mount; chmod +x /t/fake/mount
rm -f /t/mount.args
printf '%s\n' "mnt | gfx-ok | 5 | mount -t debugfs debugfs /sys/kernel/debug |" > "$P/m.tests"
$SH m --no-visual > /tmp/run6.out 2>&1; rc=$?
check "a mount case is not refused; it passes -> exit 0" eq "$rc" 0
check "the mount case ran with its arguments" eq "$(cat /t/mount.args 2>/dev/null)" "-t debugfs debugfs /sys/kernel/debug"

sleep 1
check "no process of the runner left (tail, sleep, watchdog)" eq "$(ps -o args | grep -E '^(tail -f|sleep|sed s/|sh -c sleep)' )" ""

echo "ariel-run-os-test: $bad failed check(s)"
[ $bad = 0 ]
