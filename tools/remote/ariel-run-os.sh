#!/bin/sh
# SPDX-License-Identifier: MIT
# Project Ariel - test runner ON THE BOARD when it is booted in ArielOS (the project's Buildroot
# image: busybox sh, no bash, no python3, no sudo, no journal; the SSH user "ariel" is root).
# Normally invoked by `ariel test` (tools/ariel.py) on the PC via "ssh -t".
#
#   sh ariel-run-os.sh <plan> [--only name[,name]] [--keep-going] [--no-visual] [--lead N]
#
# The same plan semantics, timeouts, exit codes and run folder as tools/remote/ariel-run.sh (the
# Bazzite runner) for "gfx-ok" cases:
#   - a case runs as `sh -c "<command>"` from ~/ariel-lab/src with ARIEL_TESTS_DIR set;
#   - its timeout is GNU timeout's "--kill-after=5 <s>": SIGTERM to the case's process group at
#     <s>, SIGKILL 5 s later; exit 124 when SIGTERM ended it, 137 when SIGKILL was needed (busybox
#     has no timeout applet, so the runner does it with setsid, kill and sleep);
#   - status: 124/137 TIMEOUT, other non-zero FAIL, a visual question not asked UNVERIFIED,
#     else PASS; after a FAIL or TIMEOUT the later cases are SKIP unless --keep-going.
# Differences, each named:
#   - "kms" cases, commands run under sudo and a plan's "#!clock" are refused before any case runs
#     (exit 3, no run folder): the screen and the clock lock are not ported to ArielOS yet;
#   - the kernel log of a case is the lines `dmesg` prints after the last line it printed before
#     the case (no journal on the image); when that line is gone (the ring buffer wrapped) the
#     whole buffer is kept, under a first line that says so;
#   - no report on the board (no python3): tools/ariel.py makes report.md and summary.json on the
#     PC after the fetch (tools/remote/ariel-report.py);
#   - --lead is accepted and unused (it only counts down before kms cases); --postmortem is refused.
# Exit: 0 every case passed, 1 a case failed, 3 refused (nothing ran), 130 interrupted.
#
# Output: ~/ariel-lab/runs/<run_id>/ with meta.env, results.tsv, exitcodes.txt, env.md,
# tests/<case>.{log,dmesg,sensors.pre,sensors.post}.

LAB="${ARIEL_LAB:-$HOME/ariel-lab}"
SRC="$LAB/src"
RUNS="$LAB/runs"
HERE="$(cd "$(dirname "$0")" && pwd)"

# ---------- visual output ----------
if [ -t 1 ]; then
    ESC=$(printf '\033')
    C_R="$ESC[31m"; C_G="$ESC[32m"; C_Y="$ESC[33m"; C_B="$ESC[36m"; C_D="$ESC[2m"; C_0="$ESC[0m"; C_BOLD="$ESC[1m"
else
    C_R= C_G= C_Y= C_B= C_D= C_0= C_BOLD=
fi
say()  { printf '%s\n' "${C_B}[ariel]${C_0} $*"; }
warn() { printf '%s\n' "${C_Y}[warn]${C_0} $*"; }
die()  { printf '%s\n' "${C_R}[error]${C_0} $*"; exit 1; }
refuse() { printf '%s\n' "${C_R}[refused]${C_0} $*"; exit 3; }
rule() { printf '%s\n' "${C_D}------------------------------------------------------------${C_0}"; }
trim() { printf '%s' "$1" | sed 's/^[[:space:]]*//;s/[[:space:]]*$//'; }
now_iso() { date +%Y-%m-%dT%H:%M:%S%z; }
uptime_s() { read -r u _ < /proc/uptime; printf '%s' "$u"; }

# ---------- arguments ----------
PHASE=""; ONLY=""; KEEP=0; VISUAL=1
while [ $# -gt 0 ]; do
    case "$1" in
        --only) ONLY="$2"; shift 2 ;;
        --lead) shift 2 ;;
        --keep-going) KEEP=1; shift ;;
        --no-visual) VISUAL=0; shift ;;
        --postmortem) refuse "--postmortem: ArielOS keeps no journal of the previous boot" ;;
        -*) die "unknown option: $1" ;;
        *) PHASE="$1"; shift ;;
    esac
done
[ -n "$PHASE" ] || die "usage: ariel-run-os.sh <plan> [--only a,b] [--keep-going] [--no-visual]"

PLAN="$SRC/tests/plans/$PHASE.tests"
[ -r "$PLAN" ] || die "plan not found: $PLAN"
cd "$SRC" || die "missing $SRC"

selected() { [ -z "$ONLY" ] && return 0; case ",$ONLY," in *",$1,"*) return 0 ;; esac; return 1; }

# A plan line into name, mode, tmo, cmd, question, as bash's
# `IFS='|' read -r name mode tmo cmd question` splits it (the fifth takes the rest of the line),
# each field trimmed.
split_line() {
    rest="$1"
    name="${rest%%|*}"; if [ "$rest" = "${rest#*|}" ]; then rest=""; else rest="${rest#*|}"; fi
    mode="${rest%%|*}"; if [ "$rest" = "${rest#*|}" ]; then rest=""; else rest="${rest#*|}"; fi
    tmo="${rest%%|*}";  if [ "$rest" = "${rest#*|}" ]; then rest=""; else rest="${rest#*|}"; fi
    cmd="${rest%%|*}";  if [ "$rest" = "${rest#*|}" ]; then rest=""; else rest="${rest#*|}"; fi
    question="${rest%|}"
    name=$(trim "$name"); mode=$(trim "$mode"); tmo=$(trim "$tmo"); cmd=$(trim "$cmd"); question=$(trim "$question")
}

# ---------- refused before anything runs (the ports that are a later step) ----------
if grep -qE '^#!clock' "$PLAN"; then
    refuse "plan $PHASE locks the GPU clock (#!clock, sudo): not supported on ArielOS yet"
fi
while IFS= read -r line <&3; do
    split_line "$line"
    selected "$name" || continue
    if [ "$mode" = kms ]; then
        refuse "case $name of plan $PHASE uses the screen (mode kms): not supported on ArielOS yet"
    fi
    if printf '%s\n' "$cmd" | grep -qE '(^|[[:space:];&(|])sudo([[:space:]]|$)'; then
        refuse "case $name of plan $PHASE runs a command under sudo: not supported on ArielOS (no sudo; the user is root)"
    fi
done 3<<EOF
$(grep -vE '^[[:space:]]*(#|$)' "$PLAN")
EOF

RUN_ID="$(date +%Y%m%d-%H%M%S)-$PHASE"
RUN="$RUNS/$RUN_ID"
mkdir -p "$RUN/tests" || die "could not create $RUN"
START_EPOCH=$(date +%s)
printf 'run_id=%s\nphase=%s\nstart=%s\n' "$RUN_ID" "$PHASE" "$(now_iso)" > "$RUN/meta.env"
printf 'commit=%s\n' "$(cat "$SRC/.ariel-commit" 2>/dev/null || echo unknown)" >> "$RUN/meta.env"
printf 'system=arielos\n' >> "$RUN/meta.env"
: > "$RUN/results.tsv"
grep -vE '^[[:space:]]*(#|$)' "$PLAN" > "$RUN/plan.lines"

# ---------- environment collection ----------
sensors_snapshot() {
    for d in /sys/class/drm/card*/device; do
        [ -r "$d/vendor" ] || continue
        grep -qi 0x1002 "$d/vendor" 2>/dev/null || continue
        echo "## $(basename "$(dirname "$d")")"
        echo "perf_level: $(cat "$d/power_dpm_force_performance_level" 2>/dev/null)"
        echo "pp_dpm_sclk:"; sed 's/^/  /' "$d/pp_dpm_sclk" 2>/dev/null
        echo "pp_dpm_mclk:"; sed 's/^/  /' "$d/pp_dpm_mclk" 2>/dev/null
        for h in "$d"/hwmon/hwmon*; do
            [ -d "$h" ] || continue
            for t in "$h"/temp*_input; do
                [ -r "$t" ] || continue
                lbl="$(cat "${t%_input}_label" 2>/dev/null || basename "$t")"
                echo "temp $lbl: $(( $(cat "$t") / 1000 )) C"
            done
            [ -r "$h/power1_average" ] && echo "power_avg: $(( $(cat "$h/power1_average") / 1000000 )) W"
            [ -r "$h/power1_input" ] && echo "power: $(( $(cat "$h/power1_input") / 1000000 )) W"
        done
    done
}

collect_env() {
    echo "### System"
    echo '```'
    echo "host:      $(uname -n)"
    echo "date:      $(now_iso)"
    echo "os:        $(. /etc/os-release 2>/dev/null; echo "${PRETTY_NAME:-?}") (ArielOS)"
    echo "arielos:   $(cat /etc/arielos-version 2>/dev/null)"
    echo "kernel:    $(uname -r)"
    echo "cmdline:   $(cat /proc/cmdline)"
    echo "uptime:    $(uptime_s) s"
    echo '```'
    echo "### CPU / memory"
    echo '```'
    grep -m1 '^model name' /proc/cpuinfo
    echo "online: $(cat /sys/devices/system/cpu/online)  isolated: $(cat /sys/devices/system/cpu/isolated 2>/dev/null)"
    grep -E '^(MemTotal|MemAvailable)' /proc/meminfo
    echo '```'
    echo "### DRM"
    echo '```'
    ls -l /dev/dri/ 2>&1
    for c in /sys/class/drm/card*-*; do
        [ -r "$c/status" ] && echo "$(basename "$c"): $(cat "$c/status")"
    done
    echo '```'
    echo "### GPU (sensors at start)"
    echo '```'
    sensors_snapshot
    echo '```'
}

# the kernel log lines printed after the line $1 (the last one before the case)
dmesg_since() {
    dmesg 2>&1 | awk -v m="$1" '
        BEGIN { f = (m == "") }
        f { print; next }
        $0 == m { f = 1; next }
        { buf[++n] = $0 }
        END { if (!f) { print "# ariel-run-os: the line before the case is gone from the kernel log (the ring buffer wrapped): the whole buffer follows"; for (i = 1; i <= n; i++) print buf[i] } }'
}

CUR_NAME=""; CUR_PGID=""; CUR_WD=""; CUR_TAIL=""
stop_case() {
    [ -n "$CUR_PGID" ] && kill -KILL "-$CUR_PGID" 2>/dev/null
    [ -n "$CUR_WD" ] && kill -TERM "-$CUR_WD" 2>/dev/null
    [ -n "$CUR_TAIL" ] && kill -TERM "-$CUR_TAIL" 2>/dev/null
    CUR_PGID=""; CUR_WD=""; CUR_TAIL=""
}

finish() {
    rc=$?
    stop_case
    printf 'end=%s\nduration_s=%s\n' "$(now_iso)" "$(( $(date +%s) - START_EPOCH ))" >> "$RUN/meta.env"
    echo "$RUN_ID" > "$RUNS/LATEST"
    rule
    say "run folder: $RUN (report.md is made on the PC after the fetch: no python3 on ArielOS)"
    echo "ARIEL_RUN_ID=$RUN_ID"
    exit $rc
}
trap finish EXIT
# an interrupt during a case: that case gets its row (FAIL, exit 130, "interrupted") with its
# kernel log and sensors, so the report names it instead of an empty table
interrupted() {
    warn "interrupted"
    if [ -n "$CUR_NAME" ]; then
        stop_case
        dur=$(awk -v a="$CUR_T0" -v b="$(uptime_s)" 'BEGIN{printf "%.2f", b-a}')
        sensors_snapshot > "$RUN/tests/$CUR_NAME.sensors.post" 2>/dev/null
        dmesg_since "$CUR_MARK" > "$RUN/tests/$CUR_NAME.dmesg"
        printf '%s\t%s\tFAIL\t130\t%s\t%s\tinterrupted\t%s\n' "$CUR_NAME" "$CUR_MODE" "$dur" "$CUR_Q" "$CUR_CMD" \
            >> "$RUN/results.tsv"
        CUR_NAME=""
    fi
    exit 130
}
trap interrupted INT TERM HUP

collect_env > "$RUN/env.md"
grep -E '^#!exit' "$PLAN" | sed 's/^#!exit *//' > "$RUN/exitcodes.txt"
[ -r "$SRC/.ariel-commit" ] || warn "src has no .ariel-commit (manual deploy?)"

TOTAL=$(wc -l < "$RUN/plan.lines" | tr -d ' ')
say "plan needs no root: runs as the image's user (root, no sudo)"
rule
say "${C_BOLD}phase $PHASE${C_0} · $TOTAL test(s) · run $RUN_ID · ArielOS"
rule

FAILED=0; IDX=0
while IFS= read -r line <&3; do
    IDX=$((IDX + 1))
    split_line "$line"
    tag="[$IDX/$TOTAL] $name"

    # Never run a half-parsed line: report it raw instead.
    case "$tmo" in ''|*[!0-9]*) tmo_ok=0 ;; *) tmo_ok=1 ;; esac
    if [ -z "$name" ] || [ -z "$cmd" ] || [ $tmo_ok = 0 ] || { [ "$mode" != gfx-ok ] && [ "$mode" != kms ]; }; then
        warn "$tag: malformed plan line, not run: $line"
        printf '%s\n' "raw line: $line" "parsed: name=[$name] mode=[$mode] tmo=[$tmo] cmd=[$cmd]" \
            > "$RUN/tests/plan-line-$IDX.log"
        printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "plan-line-$IDX" "?" FAIL - 0 "" "" "malformed: $line" >> "$RUN/results.tsv"
        FAILED=1
        continue
    fi

    selected "$name" || continue
    if [ $FAILED = 1 ] && [ $KEEP = 0 ]; then
        printf '%s\n' "$tag ${C_Y}SKIP${C_0} (earlier failure; use --keep-going)"
        printf '%s\t%s\tSKIP\t-\t0\t%s\t\t%s\n' "$name" "$mode" "$question" "$cmd" >> "$RUN/results.tsv"
        continue
    fi

    printf '%s\n' "${C_BOLD}$tag${C_0} ${C_D}($mode, timeout ${tmo}s)${C_0}"
    printf '%s\n' "${C_D}\$ $cmd${C_0}"
    sensors_snapshot > "$RUN/tests/$name.sensors.pre"
    mark=$(dmesg 2>/dev/null | tail -n 1)
    t0=$(uptime_s)
    log="$RUN/tests/$name.log"; : > "$log"; tof="$RUN/tests/.$name.timeout"; rm -f "$tof"
    CUR_NAME="$name" CUR_MODE="$mode" CUR_Q="$question" CUR_CMD="$cmd" CUR_T0="$t0" CUR_MARK="$mark"
    # the case in its own session and process group (setsid execs in place: $! is its id), so the
    # timeout and an interrupt reach every process it starts, as GNU timeout's signal does
    ARIEL_TESTS_DIR="$RUN/tests" setsid sh -c "$cmd" > "$log" 2>&1 < /dev/null &
    CUR_PGID=$!
    # the watchdog: the exit code it decides is written before the signal it sends
    setsid sh -c 'sleep "$1"; kill -0 "-$2" 2>/dev/null || exit 0
        echo 124 > "$3"; kill -TERM "-$2" 2>/dev/null; sleep 5
        kill -0 "-$2" 2>/dev/null && { echo 137 > "$3"; kill -KILL "-$2" 2>/dev/null; }' \
        watchdog "$tmo" "$CUR_PGID" "$tof" > /dev/null 2>&1 < /dev/null &
    CUR_WD=$!
    # the case's output on this terminal as it comes (the log is the record): its own group too,
    # so the tail and the sed both end with it
    setsid sh -c 'tail -f "$1" 2>/dev/null | sed "s/^/  $2|$3 /"' tailer "$log" "$C_D" "$C_0" < /dev/null &
    CUR_TAIL=$!
    wait "$CUR_PGID"; rc=$?
    [ -s "$tof" ] && rc=$(cat "$tof")
    kill -TERM "-$CUR_WD" 2>/dev/null
    sleep 1      # the last output reaches the screen, the kernel's last lines the log
    kill -TERM "-$CUR_TAIL" 2>/dev/null
    CUR_PGID=""; CUR_WD=""; CUR_TAIL=""
    rm -f "$tof"
    dur=$(awk -v a="$t0" -v b="$(uptime_s)" 'BEGIN{printf "%.2f", b-a}')
    sensors_snapshot > "$RUN/tests/$name.sensors.post"
    dmesg_since "$mark" > "$RUN/tests/$name.dmesg"

    answer=""
    if [ -n "$question" ] && [ $VISUAL = 1 ] && [ -t 0 ]; then
        printf '\a'
        while true; do
            printf '%s' "  ${C_Y}?${C_0} $question [y/n/u=unsure] "
            read -r answer
            case "$answer" in y|Y|n|N|u|U) break ;; esac
        done
        answer="$(echo "$answer" | tr 'YNU' 'ynu')"
        if [ "$answer" = n ]; then
            printf '%s' "    what did you see? "
            read -r seen
            echo "$seen" > "$RUN/tests/$name.visual"
        fi
    fi

    if [ "$rc" = 124 ] || [ "$rc" = 137 ]; then status=TIMEOUT
    elif [ "$rc" != 0 ]; then status=FAIL
    elif [ "$answer" = n ]; then status=FAIL
    elif [ "$answer" = u ]; then status=UNVERIFIED   # program OK, nobody confirmed the screen
    # a visual question nobody was asked (--no-visual, or no terminal): not judged
    elif [ -n "$question" ] && [ -z "$answer" ]; then status=UNVERIFIED
    else status=PASS; fi

    case $status in
        PASS) col=$C_G ;;
        UNVERIFIED) col=$C_Y ;;     # does not stop the remaining tests
        *) col=$C_R; FAILED=1 ;;
    esac
    kern_err=$(grep -ciE 'amdgpu.*(timeout|fault|reset|error)|\[drm\].*error' "$RUN/tests/$name.dmesg" 2>/dev/null)
    extra=""
    [ "${kern_err:-0}" -gt 0 ] && extra=" ${C_R}dmesg: $kern_err suspicious line(s)${C_0}"
    vis=""; [ -n "$answer" ] && vis=" visual=$answer"
    printf '%s\n' "  -> ${col}${C_BOLD}$status${C_0} exit=$rc ${dur}s$vis$extra"
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$mode" "$status" "$rc" "$dur" "$question" "$answer" "$cmd" >> "$RUN/results.tsv"
    CUR_NAME=""
done 3< "$RUN/plan.lines"
rule
[ $FAILED = 0 ]
