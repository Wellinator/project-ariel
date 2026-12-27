#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The cases of os/image/update-boot-test.sh in groups, two at a time. Run by `os/build.sh test-update`.
#
#   update-lanes.sh IMAGE BZIMAGE HOST_SFDISK OLD.img.xz OUT_DIR      (given to update-boot-test.sh as they are)
#
# A group is the cases that share a disk, each from the state that the one before leaves; between groups
# nothing is shared: each has its own folder (disk, variable store, key), its own port and OUT_DIR/<group>/.
#
#   group   cases     why together                                                           seconds
#   1       1 to 8    one disk's whole life, from 0.1.0: 3 needs 2's move, 4 the good        1764
#                     system of 3, 5 of 4, 6 the one that failed in 5, 7 the one of 6, 8
#                     judges the variable store after all of them
#   10      10 to 13  11 needs the system marked good in 10, 12 of 11, 13 the one of 12      1674
#   15      15        its own disk (the update in the launcher's screen)                     not measured
#   14      14        its own disk                                                           398
#   9       9         its own disk (0.1.0 in the layout of 2026-12-16)                       not measured
# The seconds are those of the run of 2026-12-27, one case after the other, 3836 in all (9 was not in it).
# The next group starts when a lane is free, the longest first: a wrong estimate costs time, not a case.
#
# Two lanes, never more: Docker's machine has 8 processors and 11.7 GiB here, a guest has 4 GiB and its
# emulator one busy thread (qemu-test.sh says why). Each lane keeps to its own half of the processors, so that one
# guest does not slow the other and the times measured (60 s to a first frame, ...) stay the guest's own. Memory: the
# container's limit holds for both together; its peak is printed at the end.
#
# Exit 0 only when every group chosen ended well AND each of its cases said "RAN <case>" and judged something.
# ARIEL_UPDATE_CASES="9 12": only the groups that hold those cases (a case cannot run without its group). Then the
# last line says "NOT ALL": only a run of all the cases counts.
# ARIEL_UPDATE_LANES=1: one at a time. ARIEL_UPDATE_SCRIPT: another script (update-lanes-test.sh's).
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
script="${ARIEL_UPDATE_SCRIPT:-$here/update-boot-test.sh}"
lanes="${ARIEL_UPDATE_LANES:-2}"
order=(1 10 15 14 9)
declare -A cases=([1]="1 2 3 4 5 6 7 8" [10]="10 11 12 13" [15]="15" [14]="14" [9]="9")
[ $# = 5 ] || { echo "usage: update-lanes.sh IMAGE BZIMAGE HOST_SFDISK OLD.img.xz OUT_DIR"; exit 2; }
[[ "$lanes" =~ ^[12]$ ]] || { echo "update-lanes: ARIEL_UPDATE_LANES is 1 or 2, not '$lanes'"; exit 2; }
out="$5"

# The groups to run
declare -A wanted=()
for c in ${ARIEL_UPDATE_CASES:-${order[*]}}; do
    found=""
    for g in "${order[@]}"; do [[ " ${cases[$g]} " == *" $c "* ]] && found=$g; done
    [ -n "$found" ] || { echo "update-lanes: no case $c"; exit 2; }
    wanted[$found]=1
done
queue=()
for g in "${order[@]}"; do [ -z "${wanted[$g]:-}" ] || queue+=("$g"); done

[ ${#queue[@]} -gt 0 ] || { echo "update-lanes: no case was named"; exit 2; }
mkdir -p "$out" || exit 2
begin=$(date +%s)
half=$(( $(nproc) / 2 ))
echo "update-lanes: groups ${queue[*]}, $lanes at a time, $(nproc) processors"

start() {   # $1 group, $2 lane (0 or 1), in the background: its log also to stdout, each line with its group
    local g="$1" lane="$2" pin=()
    if [ "$lanes" = 2 ] && [ "$half" -ge 1 ] && command -v taskset > /dev/null; then
        pin=(taskset -c "$((lane * half))-$((lane * half + half - 1))")
    fi
    rm -rf "${out:?}/$g" && mkdir -p "$out/$g" || return 1
    (
        ARIEL_UPDATE_GROUP="$g" ARIEL_UPDATE_PORT=$((2222 + lane)) "${pin[@]}" bash "$script" "${args[@]}" "$out/$g" 2>&1 | sed -u "s/^/[$g] /"
        exit "${PIPESTATUS[0]}"
    ) &
}

args=("${@:1:4}")
declare -A code=() spent=() since=() group_of=()
lane_pid=("" "")
trap 'trap - TERM INT; kill 0' TERM INT
next=0
while :; do
    for ((l = 0; l < lanes; l++)); do
        if [ -z "${lane_pid[l]}" ] && [ $next -lt ${#queue[@]} ]; then
            g="${queue[next]}"; next=$((next + 1))
            since[$g]=$(date +%s)
            start "$g" "$l" || { echo "update-lanes: group $g could not be started"; continue; }
            lane_pid[l]=$!; group_of[$!]="$g"
            echo "update-lanes: [$(( $(date +%s) - begin )) s] group $g (cases ${cases[$g]}) started in lane $((l + 1))"
        fi
    done
    [ -n "${lane_pid[0]}${lane_pid[1]}" ] || { [ $next -lt ${#queue[@]} ] && continue; break; }
    ended=""
    wait -n -p ended "${lane_pid[@]}" 2>/dev/null
    rc=$?
    [ -n "$ended" ] || { echo "update-lanes: a lane was lost"; break; }
    g="${group_of[$ended]}"; code[$g]=$rc; spent[$g]=$(( $(date +%s) - ${since[$g]} ))
    echo "update-lanes: [$(( $(date +%s) - begin )) s] group $g ended, exit $rc, ${spent[$g]} s"
    for ((l = 0; l < lanes; l++)); do [ "${lane_pid[l]}" != "$ended" ] || lane_pid[l]=""; done
done

# The verdict: from the exit codes and from each group's own log, which must name every case.
bad=0 passed=0
for g in "${queue[@]}"; do
    log="$out/$g/test.log" missing=""
    for c in ${cases[$g]}; do
        grep -qx "RAN $c" "$log" 2>/dev/null && grep -qE "^(PASS|FAIL) \[[0-9]+ s\] $c: " "$log" || missing+=" $c"
    done
    p="$(grep -c '^PASS ' "$log" 2>/dev/null)"; f="$(grep -c '^FAIL ' "$log" 2>/dev/null)"
    passed=$((passed + ${p:-0}))
    if [ "${code[$g]:-none}" = 0 ] && [ -z "$missing" ] && [ "${f:-1}" = 0 ]; then
        echo "group $g: ok, ${p:-0} passed, ${spent[$g]} s"
    else
        echo "group $g: FAILED, exit ${code[$g]:-none}, ${p:-0} passed, ${f:-?} failed${missing:+, not run:$missing}, ${spent[$g]:-?} s"
        grep '^FAIL ' "$log" 2>/dev/null | sed 's/^/    /'
        bad=$((bad + 1))
    fi
done
[ ! -r /sys/fs/cgroup/memory.peak ] || echo "update-lanes: at most $(( $(cat /sys/fs/cgroup/memory.peak) >> 20 )) MiB used, the files' cache included (limit $(cat /sys/fs/cgroup/memory.max))"
all=""; [ ${#queue[@]} = ${#order[@]} ] || all="; NOT ALL the cases: this run does not count"
echo "update-lanes: $bad of ${#queue[@]} groups failed, $passed passed, $(( $(date +%s) - begin )) s$all"
[ "$bad" = 0 ]
