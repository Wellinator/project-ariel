#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - smoke test of os/board-plan.sh against a fake board (os/image/board-plan-fake.sh).
#   bash os/image/board-plan-smoke.sh
# The author's acts (booting the pendrive, the board's resets) are the fake's state changes.
# Judged: the passing session has 0 failures in every stage; each control makes the plan fail
# on its own judgement: the calibration out of 1 % (A5 calib), the init log without the clock
# (no GPU work at all), the hook boot read back with bootstatus 0, the normal boot's launcher
# given up by PID 1 (item 6).
set -u
here="$(cd "$(dirname "$0")" && pwd)"
plan="$here/../board-plan.sh"
fails=0
check() { if [ "$2" = ok ]; then echo "PASS $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
run() {     # run SCENARIO STATE STAGE -> exit code; the stage's output in $dir/<stage>.out
    # ARIEL_PLAN_WAIT=20: the hook stage polls "im true" within this budget and each fake call
    # takes 2-3 s under Git Bash on Windows (2026-11-19: 4 s ended the poll after 2 calls, before
    # the fake's reset at the 3rd; 20 s passed). No control here waits for the budget to run out.
    echo "$2" > "$dir/fake.state"
    ARIEL_PLAN_FAKE="$1" ARIEL_PLAN_DIR="$dir" ARIEL_PLAN_WAIT=20 ARIEL_PLAN_STEP=0 ARIEL_BC_HOST=fake \
        bash "$plan" "$3" > "$dir/$3.out" 2>&1
}
new() { dir="$(mktemp -d)"; echo 0 > "$dir/fake.bootstatus"; }

new
run pass bazzite bazzite-pre;   check "pass: bazzite-pre exit 0" "$([ $? = 0 ] && echo ok)"
run pass launch image;          check "pass: image exit 0 on the normal boot (first-boot-check, item 6)" "$([ $? = 0 ] && echo ok)"
check "pass: item 6 judged the supervised launcher, no calibration beside it" \
    "$(grep -q '^PASS item 6 started once by PID 1, never ended' "$dir/summary.txt" && grep -q '^PASS item 6 the launcher is alive' "$dir/summary.txt" && [ ! -e "$dir/a5.txt" ] && echo ok)"
run pass launch safe-on;        check "pass: safe-on exit 0 (ARIEL/no-launcher put on the ESP)" "$([ $? = 0 ] && grep -q '^PASS ARIEL/no-launcher on' "$dir/summary.txt" && echo ok)"
run pass image image;           check "pass: image exit 0 in the safe mode (first-boot-check, A5, control reboot)" "$([ $? = 0 ] && echo ok)"
check "pass: the safe mode ran A5 and no item 6 of its own" "$(grep -q '^PASS A5 calib' "$dir/summary.txt" && [ "$(grep -c 'item 6 started once' "$dir/summary.txt")" = 1 ] && echo ok)"
check "pass: the control reboot read bootstatus 0" "$(grep -q '^PASS control: bootstatus after a plain reboot = 0' "$dir/summary.txt" && echo ok)"
check "pass: first-boot-check judged the log" "$(grep -q 'first-boot-check (board): 0 failure' "$dir/first-boot-check.txt" && echo ok)"
run pass hook image-hook;       check "pass: image-hook exit 0 (bootstatus 32)" "$([ $? = 0 ] && echo ok)"
check "pass: bootstatus 32 judged" "$(grep -q '^PASS bootstatus after the hook = 32' "$dir/summary.txt" && echo ok)"
run pass bazzite bazzite-after; check "pass: bazzite-after exit 0 (probe)" "$([ $? = 0 ] && echo ok)"
check "pass: no FAIL in the summary" "$(grep -q '^FAIL' "$dir/summary.txt" || echo ok)"
[ "$fails" = 0 ] || { echo "-- summary"; cat "$dir/summary.txt"; for f in "$dir"/*.out; do echo "-- $f"; cat "$f"; done; }
rm -rf "$dir"

new
run calib-off image image;      check "control calib-off: image fails" "$([ $? != 0 ] && echo ok)"
check "control calib-off: the calib judgement fails" "$(grep -q '^FAIL A5 calib' "$dir/summary.txt" && echo ok)"
rm -rf "$dir"

new
run gave-up launch image;       check "control gave-up: image fails on the normal boot" "$([ $? != 0 ] && echo ok)"
check "control gave-up: item 6's three judgements fail" \
    "$([ "$(grep -c '^FAIL item 6 \(started once\|the launcher is alive\|no \[error\]\)' "$dir/summary.txt")" = 3 ] && echo ok)"
rm -rf "$dir"

new
run no-clock image image;       check "control no-clock: image fails" "$([ $? != 0 ] && echo ok)"
check "control no-clock: no GPU work (no a5.txt)" "$([ ! -e "$dir/a5.txt" ] && echo ok)"
check "control no-clock: first-boot-check fails too" "$(grep -q '^FAIL first-boot-check' "$dir/summary.txt" && echo ok)"
rm -rf "$dir"

new
run no-reset hook image-hook;   check "control no-reset: image-hook fails" "$([ $? != 0 ] && echo ok)"
check "control no-reset: the bootstatus judgement fails" "$(grep -q '^FAIL bootstatus after the hook = 32' "$dir/summary.txt" && echo ok)"
rm -rf "$dir"

echo "board-plan smoke: $fails failure(s)"
[ "$fails" = 0 ]
