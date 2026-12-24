#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - CPU test of ariel-clock.sh (sdk/PROPOSAL-telemetry.md, step 1), no root, no
# service: a copy of the board's /etc/oberon-config.yaml (docs/BOARD-FACTS/machine-and-clock.md, "GPU clock") in
# a temporary directory, the expected files written here by hand.
# Control: a copy of the script mutated so its edit also rewrites the voltage lines; the
# line-by-line check must refuse it (exit 2) and leave the file as it was.
# Exit 0 = every check right and the control seen; 3 otherwise.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
CLOCK="$HERE/ariel-clock.sh"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export ARIEL_CLOCK_YAML="$T/oberon-config.yaml" ARIEL_CLOCK_SAVE="$T/save/oberon-config.yaml.saved"
export ARIEL_CLOCK_NO_SYSTEMCTL=1
unset ARIEL_CLOCK_CEILING
fails=0
check() { if eval "$2"; then :; else fails=$((fails + 1)); echo "FAIL: $1"; fi; }

printf 'opps:\n  - frequency:\n    - min: 1000\n    - max: 2000\n  - voltage:\n    - min: 1000\n    - max: 1000\n' > "$T/board.yaml"
printf 'opps:\n  - frequency:\n    - min: 1000\n    - max: 1000\n  - voltage:\n    - min: 1000\n    - max: 1000\n' > "$T/want-1000.yaml"
printf 'opps:\n  - frequency:\n    - min: 2000\n    - max: 2000\n  - voltage:\n    - min: 1000\n    - max: 1000\n' > "$T/want-2000.yaml"
check "the board's file is 98 bytes" '[[ $(wc -c < "$T/board.yaml") == 98 ]]'
reset() { cp "$T/board.yaml" "$ARIEL_CLOCK_YAML"; rm -rf "$T/save"; }

reset
bash "$CLOCK" lock 1000 > "$T/out" 2>&1; rc=$?
check "lock 1000: exit 0 (got $rc)" '[[ $rc == 0 ]]'
check "lock 1000: the file = the expected bytes" 'cmp -s "$ARIEL_CLOCK_YAML" "$T/want-1000.yaml"'
check "lock 1000: the saved file = the board's" 'cmp -s "$ARIEL_CLOCK_SAVE" "$T/board.yaml"'
bash "$CLOCK" status > "$T/out" 2>&1
check "status reports the lock" 'grep -q "^\[clock\] locked:" "$T/out"'
bash "$CLOCK" restore > "$T/out" 2>&1; rc=$?
check "restore: exit 0 and byte for byte" '[[ $rc == 0 ]] && cmp -s "$ARIEL_CLOCK_YAML" "$T/board.yaml"'
check "restore: the saved file removed" '[[ ! -e "$ARIEL_CLOCK_SAVE" ]]'
bash "$CLOCK" restore > "$T/out" 2>&1; rc=$?
check "restore without a lock: exit 0, nothing changed" '[[ $rc == 0 ]] && cmp -s "$ARIEL_CLOCK_YAML" "$T/board.yaml"'

reset
bash "$CLOCK" lock 2000 > "$T/out" 2>&1; rc=$?
check "lock 2000 without --assisted: refused (exit 1, got $rc)" '[[ $rc == 1 ]]'
check "lock 2000 refused: the file unchanged, nothing saved" 'cmp -s "$ARIEL_CLOCK_YAML" "$T/board.yaml" && [[ ! -e "$ARIEL_CLOCK_SAVE" ]]'
bash "$CLOCK" lock 2000 --assisted > "$T/out" 2>&1; rc=$?
check "lock 2000 --assisted: exit 0 and the expected bytes" '[[ $rc == 0 ]] && cmp -s "$ARIEL_CLOCK_YAML" "$T/want-2000.yaml"'
bash "$CLOCK" lock 1000 > "$T/out" 2>&1; rc=$?
check "a second lock: exit 0, the first saved file kept" '[[ $rc == 0 ]] && cmp -s "$ARIEL_CLOCK_SAVE" "$T/board.yaml" && cmp -s "$ARIEL_CLOCK_YAML" "$T/want-1000.yaml"'
bash "$CLOCK" restore > "$T/out" 2>&1
check "restore after two locks: the configuration from before the first" 'cmp -s "$ARIEL_CLOCK_YAML" "$T/board.yaml"'

reset
bash "$CLOCK" lock 500 > "$T/out" 2>&1; rc=$?
check "lock 500 (below the range): refused (exit 1, got $rc)" '[[ $rc == 1 ]] && cmp -s "$ARIEL_CLOCK_YAML" "$T/board.yaml"'
bash "$CLOCK" lock 1500 > "$T/out" 2>&1; rc=$?
check "lock 1500 above the default ceiling: refused" '[[ $rc == 1 ]]'
ARIEL_CLOCK_CEILING=1500 bash "$CLOCK" lock 1500 > "$T/out" 2>&1; rc=$?
check "lock 1500 with the ceiling at 1500: exit 0" '[[ $rc == 0 ]] && [[ "$(grep -c "    - m..: 1500" "$ARIEL_CLOCK_YAML")" == 2 ]]'
bash "$CLOCK" restore > /dev/null 2>&1
bash "$CLOCK" lock 1000abc > "$T/out" 2>&1; rc=$?
check "lock with a bad number: refused" '[[ $rc == 1 ]]'

reset
printf 'opps:\n  - frequency:\n    - min: 1000\n    - min: 900\n    - max: 2000\n' > "$ARIEL_CLOCK_YAML"
cp "$ARIEL_CLOCK_YAML" "$T/odd.yaml"
bash "$CLOCK" lock 1000 > "$T/out" 2>&1; rc=$?
check "a file not in the expected form: exit 2, unchanged (got $rc)" '[[ $rc == 2 ]] && cmp -s "$ARIEL_CLOCK_YAML" "$T/odd.yaml"'

# Control: the edit also rewrites the voltage lines.
reset
sed 's/^        sec == "f" \&\& \/\^    - min: \[0-9\]+\$\/ { print "    - min: " f; next }/        \/^    - min: [0-9]+$\/ { print "    - min: " f; next }/' "$CLOCK" > "$T/clock-bad.sh"
mutated=0
cmp -s "$CLOCK" "$T/clock-bad.sh" || mutated=1
# 1500, not 1000: the voltage lines already read 1000, so a rewrite to 1000 would change
# nothing and prove nothing (the first version of this control did exactly that).
ARIEL_CLOCK_CEILING=1500 bash "$T/clock-bad.sh" lock 1500 > "$T/out" 2>&1; rc=$?
seen=0
[[ $mutated == 1 && $rc == 2 ]] && cmp -s "$ARIEL_CLOCK_YAML" "$T/board.yaml" && seen=1
echo "control voltage-rewritten  $([[ $seen == 1 ]] && echo seen || echo "NOT SEEN (mutated $mutated, exit $rc)")"

echo "ariel-clock-test: $fails check failures, $seen/1 controls seen"
[[ $fails == 0 && $seen == 1 ]] && exit 0 || exit 3
