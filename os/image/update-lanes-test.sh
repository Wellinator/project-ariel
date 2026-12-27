#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Checks os/image/update-lanes.sh with a stand-in for the groups: no QEMU, some seconds. Run by
# `os/build.sh selftest`. What the driver must never do is pass a run in which something failed or did not run.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
bad=0
pass() { echo "PASS update-lanes: $*"; }
fail() { echo "FAIL update-lanes: $*"; tail -n 14 "$t/log" | sed 's/^/     /'; bad=$((bad + 1)); }

# The stand-in: the cases that the real file has in the group (read from it, below), then what $PLAY says for it.
cat > "$t/group.sh" <<'SH'
set -u
g="$ARIEL_UPDATE_GROUP"; out="$5"
exec > >(tee "$out/test.log") 2>&1
mkdir "$T/on-$ARIEL_UPDATE_PORT" || echo "FAIL [0 s] 0: port $ARIEL_UPDATE_PORT is taken"
echo "$(ls -d "$T"/on-* | wc -l)" >> "$T/at-once"
echo "$g $ARIEL_UPDATE_PORT $(taskset -cp $$ | sed 's/.*: //') $1 $2 $3 $4" >> "$T/starts"
play="$(sed -n "s/^$g //p" <<<"$PLAY")"
sleep "0.$((RANDOM % 4 + 2))"
for c in $(sed -n "s/^$g: //p" "$T/groups"); do
    [ "$play" != "stops $c" ] || break
    [ "$play" != empty ] || { echo "RAN $c"; continue; }
    [ "$play" != "fails $c" ] && echo "PASS [1 s] $c: good" || echo "FAIL [1 s] $c: bad"
    [ "$play" = "silent $c" ] || echo "RAN $c"
done
rmdir "$T/on-$ARIEL_UPDATE_PORT"
[ "$play" != killed ] || kill -9 $$
case "$play" in fails*|exits) exit 1 ;; esac
exit 0
SH
# Each "ran" of the real files, under the "want" before it: the cases that exist, not the driver's own list of them.
cat "$here/update-boot-test.sh" "$here/update-screen-test.sh" | awk '
    /^if want [0-9]+; then/ { g = $3; sub(";", "", g); if (!(g in n)) { n[g] = 1; o[++k] = g } }
    /^\. "\$here\/update-screen-test\.sh"/ { screen = g }
    /^ *ran [0-9 ]+$/ { sub(/^ *ran /, ""); at = (/^15/ ? screen : g); c[at] = c[at] " " $0 }
    END { for (i = 1; i <= k; i++) print o[i] ":" c[o[i]] }' > "$t/groups"

run() {   # $1 PLAY, then NAME=VALUE for the driver: $rc, the output in $t/log
    local play="$1"; shift
    rm -rf "$t/out" "$t/starts" "$t/at-once" "$t"/on-*
    env T="$t" PLAY="$play" ARIEL_UPDATE_SCRIPT="$t/group.sh" "$@" bash "${driver:-$here/update-lanes.sh}" IMG BZ SF OLD "$t/out" > "$t/log" 2>&1
    rc=$?
}
last() { tail -n 1 "$t/log"; }

all="$(cut -d: -f2 "$t/groups" | xargs -n1 | sort -n | paste -sd' ' -)"
[ "$all" = "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15" ] && pass "the test's files have cases 1 to 15, each once" || fail "the cases of the files: $all"

run ""
[ $rc = 0 ] && [[ "$(last)" == "update-lanes: 0 of 5 groups failed, 15 passed, "*" s" ]] && [ "$(grep -c '^group .*: ok, ' "$t/log")" = 5 ] &&
    pass "every group good: $(last | cut -d' ' -f2-)" || fail "every group good: exit $rc"
[ "$(sort -n "$t/at-once" | tail -n 1)" = 2 ] && [ "$(wc -l < "$t/starts")" = 5 ] && ! grep -q 'is taken' "$t/log" &&
    pass "never more than two at once, never one port twice" || fail "at once: $(paste -sd' ' "$t/at-once"); $(paste -sd'|' "$t/starts")"
[ "$(head -n 2 "$t/starts" | cut -d' ' -f1 | sort -n | paste -sd' ' -)" = "1 10" ] && [ "$(cut -d' ' -f4- "$t/starts" | sort -u)" = "IMG BZ SF OLD" ] &&
    pass "the two long groups first; each group is given the four files" || fail "the starts: $(paste -sd'|' "$t/starts")"
[ "$(nproc)" -lt 2 ] || { [ "$(cut -d' ' -f2,3 "$t/starts" | sort -u | wc -l)" = 2 ] && [ "$(cut -d' ' -f3 "$t/starts" | sort -u | wc -l)" = 2 ] &&
    pass "each lane on its own processors: $(cut -d' ' -f3 "$t/starts" | sort -u | paste -sd' ' -)" || fail "the processors: $(paste -sd'|' "$t/starts")"; }
[ "$(cat "$t/out"/*/test.log | grep -c '^RAN ')" = 15 ] && grep -q '^\[14\] PASS \[1 s\] 14: ' "$t/log" &&
    pass "a log for each group, and each line with its group on the way" || fail "the logs"

refused() {   # $1 PLAY, $2 what the group's line must say, $3 the words for it
    run "$1"
    [ $rc = 1 ] && [[ "$(last)" == *" 1 of 5 groups failed"* ]] && grep -qE "$2" "$t/log" && [ "$(wc -l < "$t/starts")" = 5 ] &&
        pass "control: $3" || fail "$3: exit $rc"
}
refused "10 fails 12"  '^group 10: FAILED, exit 1, 3 passed, 1 failed, '           "a case that fails: the run fails, the other groups run all the same"
refused "1 stops 5"    '^group 1: FAILED, exit 0, .*, not run: 5 6 7 8, '          "a group that stops at case 5 and exits 0: its cases 5 to 8 did not run"
refused "9 silent 9"   '^group 9: FAILED, exit 0, .*, not run: 9, '                "a case that passed something and did not come to its end"
refused "9 empty"      '^group 9: FAILED, exit 0, .*, not run: 9, '                "a case that says it ran and judged nothing"
refused "14 killed"    '^group 14: FAILED, exit 137, '                             "a group killed (the kernel's out of memory)"
refused "15 exits"     '^group 15: FAILED, exit 1, '                               "a group that says no failure and exits 1"

run "" ARIEL_UPDATE_CASES="12 9"
[ $rc = 0 ] && [ "$(cut -d' ' -f1 "$t/starts" | sort -n | paste -sd' ' -)" = "9 10" ] && [[ "$(last)" == *"NOT ALL"* ]] &&
    pass "ARIEL_UPDATE_CASES=\"12 9\": the groups of both, and the last line says that it does not count" || fail "a choice of cases: exit $rc"
run "" ARIEL_UPDATE_CASES="9 16"
[ $rc = 2 ] && [ ! -e "$t/starts" ] && pass "control: a case that does not exist is refused, nothing runs" || fail "an unknown case: exit $rc"
run "" ARIEL_UPDATE_LANES=1
[ $rc = 0 ] && [ "$(sort -u "$t/at-once")" = 1 ] && pass "ARIEL_UPDATE_LANES=1: one at a time" || fail "one lane: exit $rc"

# The control of these checks: a driver that looks at the exit codes alone passes the group that stopped.
sed 's/ && \[ -z "$missing" \]//' "$here/update-lanes.sh" > "$t/lax.sh"
driver="$t/lax.sh" run "1 stops 5"
! cmp -s "$t/lax.sh" "$here/update-lanes.sh" && [ $rc = 0 ] && pass "control: without the look at the cases, the group that stopped passes" || fail "the driver without its look at the cases: exit $rc"

echo "update-lanes-test: $bad failure(s)"
[ "$bad" = 0 ]
