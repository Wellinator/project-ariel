#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The bring-up's step 3d (usr/lib/arielos/wgp-check, sdk/PROPOSAL-cu-map-boot.md "Step 3 as built"
# point 4) on fake trees, offline. Run by `os/build.sh selftest` (check 13b) in the builder, as
# os/image/gpu-clock-test.sh is: QEMU has no AMD GPU and no pending map, so the pending path's
# shell logic is judged here; the board judges the real test and clock.
#
#   wgp-check-test.sh [SCRIPT_DIR]   (default: the rootfs overlay's usr/lib/arielos)
#
# Each case sources wgp-check in a fresh shell with fakes that append one line per call to a
# calls file, in order: wgp-boot ("wgp-boot <args>"), gpu-clock-set ("clock <ceiling> <pair>"),
# wgp_health_test ("test <n>": pass prints one "[wgp] ... ok" line and exits 0, fail one
# "... WRONG" line and exits 6, hang execs sleep 600), and the bring-up's mark, save_log and
# reboot (shell functions, as in the bring-up; reboot only records). Judged:
#   pass      two PASS: test 1, clock 2000, test 2, the clock back (builtin pair), promote, then
#             health-record promoted with both runs; marker ok; no reject, no reboot; the step ends
#   fail1000  test 1 fails: no clock write after it; health-record rejected with the 1000 run,
#             reject, save_log, one reboot, in that order; the step does not go on
#   fail2000  test 2 fails: the same, both runs, no clock write after test 2 (point A of the
#             review of 2026-12-15: nothing touches the GPU after a failed run)
#   hang2000  test 2 hangs past WH_TIMEOUT (3 s here): killed (its process gone, "[bringup] killed"
#             in its log), then as fail2000
#   clock2000 the 2000 MHz clock not set after test 1 passed: health-record rejected with no run
#             (no WGP marked: nothing judged the map at 2000 MHz), reject, one reboot, one test, no
#             clock write after the failed one
#   others    validated: clear-counter; fused: factory-record; not-applied: nothing; no wgp-boot:
#             a FAIL marker; none runs the test or restarts
#   testfail  the switch wgp-test-fail on a pending boot: masks 0x1f,0x0f,0x1f,0x0f give
#             --judge-wgp 0.1.4 and masks 0x1f,0x1f,0x17,0x1f give 1.0.3 on test 1 only; then as
#             fail1000 (rejected, reject, one reboot), the marker names the switch; every WGP on:
#             no option, as pass, the marker says ignored; no switch (pass): no option
# The fake test behaves as wgp_health_test (tests/compute/wgp_health_test.c) for each option
# wgp-check may pass: --judge-wgp S.A.W prints that WGP's [wgp] line LOW and exits 7 (the normal
# verdict); --extra-wgp S.A.W is the test's control: it prints the FAIL verdict, then "[control]
# extra WGP: coverage fails on the WGP no wave reached" and exits 0 (the control seen), as on the
# board on 2026-12-15.
# Controls, each a copy of wgp-check with one change that its case's judge must FAIL on, after the
# changed copy has run (its wgpcheck marker; until 2026-12-15 the copy and the case folder shared a
# path, the case's rm removed the copy and every control passed without running it): the
# clock set back right after test 2 (before its result: the code the review found); no kill on
# the timeout; the 1000 run kept when the 2000 clock fails; no reboot; no reject; no promote; the
# switch ignored; the first WGP that is on picked instead of the first off; --extra-wgp passed
# instead of --judge-wgp (the first version: the map promoted).
#
# ARIEL_SH: the shell that sources the step (default sh, Debian's dash). The selftest passes the
# image's own busybox through the target's loader when the build tree has it.
set -uo pipefail
shell="${ARIEL_SH:-sh}"
echo "wgp-check-test: shell '$shell'"
dir="${1:-/work/os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
bad=0
pass() { echo "PASS wgp-check: $*"; }
fail() { echo "FAIL wgp-check: $*"; bad=$((bad + 1)); }

# The fakes (CALLS and CASE come from the case's environment).
bin="$work/bin"
mkdir -p "$bin"
cat > "$bin/wgp-boot" <<'EOF'
#!/bin/sh
echo "wgp-boot $*" >> "$CALLS"
echo "fake wgp-boot $1"
EOF
cat > "$bin/gpu-clock-set" <<'EOF'
#!/bin/sh
echo "clock ${ARIEL_GPU_CEIL:-1000} ${1:-builtin}" >> "$CALLS"
if [ -n "${1:-}" ] && [ -f "$CASE/clock2000-fail" ]; then echo "refused"; exit 1; fi
echo "fake clock ok"
EOF
cat > "$bin/wgp_health_test" <<'EOF'
#!/bin/sh
n=$(( $(grep -c '^test ' "$CALLS") + 1 ))
echo "test $n" >> "$CALLS"
echo "$*" > "$CASE/args$n"
wx() { set -- $(echo "$1" | tr . ' '); echo "SE$1 SA$2 WGP$3"; }
while [ $# -gt 0 ]; do
    case "$1" in
    --judge-wgp)
        echo "[cfg] $(wx "$2") judged as well (--judge-wgp)"
        echo "[wgp] $(wx "$2")  (WGP_ID  8) waves       0 ... LOW"
        echo "[verdict] FAIL (exit 7): coverage below 64 waves / 8 per SIMD in some repetition on $2;"
        echo "[end] exit code 7"; exit 7 ;;
    --extra-wgp)
        echo "[cfg] CONTROL: $(wx "$2") added to the judged bitmap (no wave can reach it)"
        echo "[wgp] $(wx "$2")  (WGP_ID  8) waves       0 ... LOW"
        echo "[verdict] FAIL (exit 7): coverage below 64 waves / 8 per SIMD in some repetition on $2;"
        echo "[control] extra WGP: coverage fails on the WGP no wave reached"
        echo "[end] exit code 0"; exit 0 ;;
    esac
    shift
done
case "$(cat "$CASE/test$n" 2>/dev/null || echo pass)" in
pass) echo "[wgp] SE0 SA0 WGP0  (WGP_ID  0) waves 5120 ... ok"; exit 0 ;;
fail) echo "[wgp] SE0 SA0 WGP0  (WGP_ID  0) waves 5120 ... WRONG"; exit 6 ;;
hang) exec sleep 600 ;;
esac
EOF
chmod 755 "$bin/wgp-boot" "$bin/gpu-clock-set" "$bin/wgp_health_test"
: > "$work/blob.asb"

# run CASE SOURCE CHECK [test1 [test2 [clock2000-fail [masks [test-fail switch]]]]]: sources CHECK
# (a wgp-check) for one case; sets calls (the file) and c (its text).
run() {
    local name="$1" src="$2" chk="$3" t1="${4:-pass}" t2="${5:-pass}" cf="${6:-}" wm="${7:-}" sw="${8:-}"
    local cd="$work/$name"
    rm -rf "$cd"; mkdir -p "$cd/run"
    calls="$cd/calls"; : > "$calls"
    [ "$src" = none ] || echo "$src" > "$cd/run/wgp-source"
    [ -n "$wm" ] && printf 'decided %s\nmasks %s\n' "$src" "$wm" >> "$cd/run/wgp-source"
    [ -n "$sw" ] && : > "$cd/run/wgp-test-fail"
    echo "$t1" > "$cd/test1"; echo "$t2" > "$cd/test2"
    [ -n "$cf" ] && : > "$cd/clock2000-fail"
    local wgpb="$bin/wgp-boot"
    [ "$src" = no-wgp-boot ] && wgpb="$cd/absent"
    CALLS="$calls" CASE="$cd" WGPB="$wgpb" WH_TEST="$bin/wgp_health_test" WH_BLOB="$work/blob.asb" \
        WH_TIMEOUT=3 WGPC_RUN="$cd/run" WGPC_CLOCK="$bin/gpu-clock-set" CHK="$chk" \
        $shell -c '
            mark() { echo "mark $*" >> "$CALLS"; }
            save_log() { echo "save_log $1" >> "$CALLS"; }
            reboot() { echo "reboot" >> "$CALLS"; }
            gc="fake 3b"; gc_rc=0
            . "$CHK"
            echo "end" >> "$CALLS"' > "$cd/out" 2>&1
    c="$(cat "$calls")"
}
has() { grep -qx -- "$1" <<<"$c"; }
count() { grep -c -- "$1" <<<"$c"; }
line_no() { grep -n -m1 -- "$1" <<<"$c" | cut -d: -f1; }
last_no() { grep -n -- "$1" <<<"$c" | tail -1 | cut -d: -f1; }

# The judges: each returns 0 when its case is right, and prints why not.
judge_pass() {
    local cd="$work/$1" r="$work/$1/run"
    has "test 1" && has "clock 2000 $r/wgp-clock-2000" && has "test 2" && has "clock 1000 builtin" &&
    has "wgp-boot promote" && has "wgp-boot health-record promoted 1000:$r/wgp-health-1000.log 2000:$r/wgp-health-2000.log" &&
    [ "$(line_no 'test 2')" -lt "$(line_no 'clock 1000 builtin')" ] &&
    [ "$(line_no 'wgp-boot promote')" -lt "$(line_no 'wgp-boot health-record')" ] &&
    [ "$(count '^mark wgpcheck ok pending:')" = 1 ] && [ "$(count '^reboot$')" = 0 ] &&
    ! has "wgp-boot reject" && has "end" || { echo "  calls: $(tr '\n' '|' <<<"$c")"; return 1; }
}
# $1 case, $2 the failing call (its last line), $3 the runs health-record must name ("" = none)
judge_reject() {
    local f h
    f="$(last_no "^$2\$")"
    h="wgp-boot health-record rejected${3:+ $3}"
    [ -n "$f" ] && [ -z "$(tail -n +"$((f + 1))" <<<"$c" | grep '^clock ')" ] &&
    has "$h" && has "wgp-boot reject" && has "save_log wgpcheck" && [ "$(count '^reboot$')" = 1 ] &&
    [ "$(line_no '^wgp-boot health-record')" -lt "$(line_no '^wgp-boot reject')" ] &&
    [ "$(line_no '^wgp-boot reject')" -lt "$(line_no '^save_log')" ] &&
    [ "$(line_no '^save_log')" -lt "$(line_no '^reboot')" ] &&
    [ "$(count '^mark wgpcheck FAIL pending:')" = 1 ] && ! has "wgp-boot promote" && ! has "end" ||
        { echo "  calls: $(tr '\n' '|' <<<"$c")"; return 1; }
}
judge_killed() {   # the hung run's process is gone and its log says it was killed
    local r="$work/$1/run" pid
    pid="$(cat "$r/wgp-health.pid" 2>/dev/null)"
    [ -n "$pid" ] && ! kill -0 "$pid" 2>/dev/null && grep -q "^\[bringup\] killed after 3 s" "$r/wgp-health-2000.log" ||
        { echo "  pid ${pid:-none} $(kill -0 "$pid" 2>/dev/null && echo alive || echo gone)"; kill -9 "$pid" 2>/dev/null; return 1; }
}

chk="$dir/wgp-check"
R() { echo "$work/$1/run"; }

# Pending: the five cases.
run pass pending "$chk"
if out="$(judge_pass pass)"; then pass "pass: two PASS, promote then health-record promoted, the clock back after test 2, no reboot"
else fail "pass $out"; fi
run fail1000 pending "$chk" fail
if out="$(judge_reject fail1000 'test 1' "1000:$(R fail1000)/wgp-health-1000.log")" && [ "$(count '^test ')" = 1 ]; then
    pass "fail1000: rejected with the 1000 run, reject, the log saved, one reboot, no clock write after the failed run"
else fail "fail1000 $out"; fi
run fail2000 pending "$chk" pass fail
if out="$(judge_reject fail2000 'test 2' "1000:$(R fail2000)/wgp-health-1000.log 2000:$(R fail2000)/wgp-health-2000.log")"; then
    pass "fail2000: rejected with both runs, one reboot, no clock write after the failed run"
else fail "fail2000 $out"; fi
run hang2000 pending "$chk" pass hang
if out="$(judge_reject hang2000 'test 2' "1000:$(R hang2000)/wgp-health-1000.log 2000:$(R hang2000)/wgp-health-2000.log")" &&
   out="$(judge_killed hang2000)"; then
    pass "hang2000: killed after WH_TIMEOUT (process gone), rejected with both runs, one reboot, no clock write"
else fail "hang2000 $out"; fi
run clock2000 pending "$chk" pass pass yes
if out="$(judge_reject clock2000 "clock 2000 $(R clock2000)/wgp-clock-2000" "")" && [ "$(count '^test ')" = 1 ] &&
   grep -q "not judged at 2000 MHz" <<<"$c"; then
    pass "clock2000: the 2000 MHz clock not set: rejected with no run (no WGP marked), one reboot, no clock write after it"
else fail "clock2000 $out"; fi

# The test switch wgp-test-fail.
args1() { cat "$work/$1/args1" 2>/dev/null; }
# $1 case, $2 the WGP --judge-wgp must name on test 1
judge_testfail() {
    judge_reject "$1" 'test 1' "1000:$(R "$1")/wgp-health-1000.log" && [ "$(count '^test ')" = 1 ] &&
    grep -q -- "--judge-wgp $2\$" <<<"$(args1 "$1")" &&
    grep -q "^mark wgpcheck FAIL pending: .*\[test switch wgp-test-fail: --judge-wgp $2 at 1000 MHz\]" <<<"$c" ||
        { echo "  args1 '$(args1 "$1")' calls: $(tr '\n' '|' <<<"$c")"; return 1; }
}
run testfail-a pending "$chk" pass pass "" 0x1f,0x0f,0x1f,0x0f yes
if out="$(judge_testfail testfail-a 0.1.4)"; then
    pass "testfail: masks 0x1f,0x0f,0x1f,0x0f: --judge-wgp 0.1.4 at 1000 MHz (exit 7), rejected, reject, one reboot, the marker names the switch"
else fail "testfail-a $out"; fi
run testfail-b pending "$chk" pass pass "" 0x1f,0x1f,0x17,0x1f yes
if out="$(judge_testfail testfail-b 1.0.3)"; then
    pass "testfail: masks 0x1f,0x1f,0x17,0x1f: --judge-wgp 1.0.3, rejected, one reboot"
else fail "testfail-b $out"; fi
run testfail-allon pending "$chk" pass pass "" 0x1f,0x1f,0x1f,0x1f yes
if out="$(judge_pass testfail-allon)" && ! grep -q -- "-wgp" "$work/testfail-allon/args1" "$work/testfail-allon/args2" &&
   grep -q "^mark wgpcheck ok pending: .*\[test switch wgp-test-fail ignored: every WGP is on\]" <<<"$c"; then
    pass "testfail: every WGP on: the switch ignored (no option, promoted), the marker says so"
else fail "testfail-allon ${out:-} $(tr '\n' '|' <<<"$c")"; fi
if ! grep -q -- "-wgp" "$work/pass/args1" && ! grep -q "wgp-test-fail" "$work/pass/calls"; then
    pass "testfail: no switch (pass): no option, no note"
else fail "testfail: no switch, yet '$(cat "$work/pass/args1")'"; fi

# The other sources.
run validated validated "$chk"
if has "wgp-boot clear-counter" && [ "$(count '^wgp-boot ')" = 1 ] && ! grep -q '^test \|^clock \|^reboot' <<<"$c" && has end; then
    pass "validated: clear-counter only"; else fail "validated: $(tr '\n' '|' <<<"$c")"; fi
run fused fused "$chk"
if has "wgp-boot factory-record" && [ "$(count '^wgp-boot ')" = 1 ] && ! grep -q '^test \|^clock \|^reboot' <<<"$c" && has end; then
    pass "fused: factory-record only"; else fail "fused: $(tr '\n' '|' <<<"$c")"; fi
run notapplied not-applied "$chk"
if [ "$(count '^wgp-boot ')" = 0 ] && grep -q "^mark wgpcheck ok not-applied: nothing to check" <<<"$c" && has end; then
    pass "not-applied: nothing"; else fail "not-applied: $(tr '\n' '|' <<<"$c")"; fi
run nowgpb no-wgp-boot "$chk"
if grep -q "^mark wgpcheck FAIL .*missing, nothing checked" <<<"$c" && ! grep -q '^test \|^reboot' <<<"$c" && has end; then
    pass "no wgp-boot: a FAIL marker, the step goes on"; else fail "no wgp-boot: $(tr '\n' '|' <<<"$c")"; fi

# Controls: a changed copy of the step; its case's judge must fail.
control() {   # $1 name, $2 sed program, then the case's run arguments after the check
    local name="$1" prog="$2"; shift 2
    sed "$prog" "$chk" > "$work/src-$name"
    if cmp -s "$chk" "$work/src-$name"; then fail "control $name: the change did not apply"; return 1; fi
    chk_ctl="$work/src-$name"
}
# A control's case must have run the changed step (its wgpcheck marker): a copy that never ran
# cannot pass a control.
ran() { grep -q '^mark wgpcheck ' <<<"$c" || { echo "  the changed step did not run: $(tr '\n' '|' <<<"$c")"; return 1; }; }
if control clockback '/wh_run 2000; rc=\$?/a\                gc3="$("$WGPC_CLOCK")"'; then
    run ctl-clockback pending "$chk_ctl" pass fail
    if ran && ! judge_reject ctl-clockback 'test 2' "1000:$(R ctl-clockback)/wgp-health-1000.log 2000:$(R ctl-clockback)/wgp-health-2000.log" > /dev/null; then
        pass "control: the clock set back before test 2's result fails fail2000's judge"
    else fail "control: the clock set back before test 2's result passes fail2000's judge"; fi
fi
if control nokill '/kill -9/d'; then
    run ctl-nokill pending "$chk_ctl" pass hang
    if ran && ! judge_killed ctl-nokill > /dev/null; then pass "control: no kill on the timeout fails hang2000's judge"
    else fail "control: no kill on the timeout passes hang2000's judge"; fi
fi
if control keeprun 's/; runs=""$//'; then
    run ctl-keeprun pending "$chk_ctl" pass pass yes
    if ran && ! judge_reject ctl-keeprun "clock 2000 $(R ctl-keeprun)/wgp-clock-2000" "" > /dev/null; then
        pass "control: the 1000 run kept when the 2000 clock fails fails clock2000's judge"
    else fail "control: the 1000 run kept when the 2000 clock fails passes clock2000's judge"; fi
fi
if control noreboot '/^        reboot$/d'; then
    run ctl-noreboot pending "$chk_ctl" fail
    if ran && ! judge_reject ctl-noreboot 'test 1' "1000:$(R ctl-noreboot)/wgp-health-1000.log" > /dev/null; then
        pass "control: no reboot fails fail1000's judge"; else fail "control: no reboot passes fail1000's judge"; fi
fi
if control noreject '/"\$WGPB" reject/d'; then
    run ctl-noreject pending "$chk_ctl" fail
    if ran && ! judge_reject ctl-noreject 'test 1' "1000:$(R ctl-noreject)/wgp-health-1000.log" > /dev/null; then
        pass "control: no reject fails fail1000's judge"; else fail "control: no reject passes fail1000's judge"; fi
fi
if control nopromote '/"\$WGPB" promote/d'; then
    run ctl-nopromote pending "$chk_ctl"
    if ran && ! judge_pass ctl-nopromote > /dev/null; then pass "control: no promote fails pass's judge"
    else fail "control: no promote passes pass's judge"; fi
fi

if control nofailsw 's|wgp-test-fail" \]|wgp-test-fail-never" ]|'; then
    run ctl-nofailsw pending "$chk_ctl" pass pass "" 0x1f,0x0f,0x1f,0x0f yes
    if ran && ! judge_testfail ctl-nofailsw 0.1.4 > /dev/null; then pass "control: the switch ignored fails testfail's judge"
    else fail "control: the switch ignored passes testfail's judge"; fi
fi
if control firston 's|)) = 0 \]; then echo|)) = 1 ]; then echo|'; then
    run ctl-firston pending "$chk_ctl" pass pass "" 0x1f,0x0f,0x1f,0x0f yes
    if ran && ! judge_testfail ctl-firston 0.1.4 > /dev/null; then pass "control: the first WGP on picked fails testfail's judge"
    else fail "control: the first WGP on picked passes testfail's judge"; fi
fi

if control extrawgp 's|--judge-wgp "\$wf_x"|--extra-wgp "$wf_x"|'; then
    run ctl-extrawgp pending "$chk_ctl" pass pass "" 0x1f,0x0f,0x1f,0x0f yes
    if ran && ! judge_testfail ctl-extrawgp 0.1.4 > /dev/null && has "wgp-boot promote"; then
        pass "control: --extra-wgp passed (the first version) promotes the map and fails testfail's judge"
    else fail "control: --extra-wgp passed is not caught by testfail's judge (or the map not promoted)"; fi
fi

echo "wgp-check-test: $bad failure(s)"
[ "$bad" = 0 ]
