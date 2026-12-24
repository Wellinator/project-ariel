#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - test runner ON THE BOARD (BC-250).
# Normally invoked by `ariel test` / `ariel run` (tools/ariel.py) on the PC via "ssh -t".
#
#   ariel-run.sh <phase> [--only name[,name]] [--keep-going] [--no-visual] [--lead N]
#     --no-visual: the visual questions are not asked; those tests are UNVERIFIED, not PASS
#     --lead N: before each "kms" test that has a visual question (and --no-visual is not given),
#               ring the bell and count down N seconds
#               so a single shared monitor can be switched to the board
#   ariel-run.sh --postmortem        # collect the previous boot's kernel log (after a freeze)
#
# Output: ~/ariel-lab/runs/<run_id>/ with report.md, summary.json, tests/*.{log,dmesg,sensors}
set -uo pipefail

LAB="${ARIEL_LAB:-$HOME/ariel-lab}"
SRC="$LAB/src"
RUNS="$LAB/runs"
HERE="$(cd "$(dirname "$0")" && pwd)"

# ---------- visual output ----------
if [[ -t 1 ]]; then
    C_R=$'\e[31m'; C_G=$'\e[32m'; C_Y=$'\e[33m'; C_B=$'\e[36m'; C_D=$'\e[2m'; C_0=$'\e[0m'; C_BOLD=$'\e[1m'
else
    C_R= C_G= C_Y= C_B= C_D= C_0= C_BOLD=
fi
say()  { printf '%s\n' "${C_B}[ariel]${C_0} $*"; }
warn() { printf '%s\n' "${C_Y}[warn]${C_0} $*"; }
die()  { printf '%s\n' "${C_R}[error]${C_0} $*"; exit 1; }
rule() { printf '%s\n' "${C_D}────────────────────────────────────────────────────────────${C_0}"; }

# ---------- arguments ----------
PHASE=""; ONLY=""; KEEP=0; VISUAL=1; POSTMORTEM=0; LEAD=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --only) ONLY="$2"; shift 2 ;;
        --lead) LEAD="$2"; shift 2 ;;
        --keep-going) KEEP=1; shift ;;
        --no-visual) VISUAL=0; shift ;;
        --postmortem) POSTMORTEM=1; shift ;;
        -*) die "unknown option: $1" ;;
        *) PHASE="$1"; shift ;;
    esac
done
[[ $POSTMORTEM == 1 ]] && PHASE="postmortem"
[[ -n "$PHASE" ]] || die "usage: ariel-run.sh <phase> [--only a,b] [--keep-going] [--no-visual] | --postmortem"

RUN_ID="$(date +%Y%m%d-%H%M%S)-$PHASE"
RUN="$RUNS/$RUN_ID"
mkdir -p "$RUN/tests" || die "could not create $RUN"
START_EPOCH=$(date +%s)
printf 'run_id=%s\nphase=%s\nstart=%s\n' "$RUN_ID" "$PHASE" "$(date -Is)" > "$RUN/meta.env"
printf 'commit=%s\n' "$(cat "$SRC/.ariel-commit" 2>/dev/null || echo unknown)" >> "$RUN/meta.env"
: > "$RUN/results.tsv"

# ---------- sudo only when the plan needs it, then kept alive ----------
HAVE_SUDO=0
SUDO_KEEPALIVE=""
acquire_sudo() {
    [[ $HAVE_SUDO == 1 ]] && return 0
    say "sudo is used for the kernel journal, KMS and graphical session control"
    sudo -v || die "sudo failed"
    ( while sleep 50; do sudo -n true 2>/dev/null || exit; done ) &
    SUDO_KEEPALIVE=$!
    HAVE_SUDO=1
}
# Kernel log: root if we have it; otherwise the user's own journal access
# (Fedora admins in 'wheel' can read it).
kjournal() {
    if [[ $HAVE_SUDO == 1 ]]; then sudo journalctl "$@"; else journalctl "$@"; fi
}

# ---------- environment collection ----------
sensors_snapshot() {
    for d in /sys/class/drm/card*/device; do
        [[ -r "$d/vendor" ]] || continue
        grep -qi 0x1002 "$d/vendor" 2>/dev/null || continue
        echo "## $(dirname "$d" | xargs basename)"
        echo "perf_level: $(cat "$d/power_dpm_force_performance_level" 2>/dev/null)"
        echo "pp_dpm_sclk:"; sed 's/^/  /' "$d/pp_dpm_sclk" 2>/dev/null
        echo "pp_dpm_mclk:"; sed 's/^/  /' "$d/pp_dpm_mclk" 2>/dev/null
        for h in "$d"/hwmon/hwmon*; do
            [[ -d "$h" ]] || continue
            for t in "$h"/temp*_input; do
                [[ -r "$t" ]] || continue
                lbl="$(cat "${t%_input}_label" 2>/dev/null || basename "$t")"
                echo "temp $lbl: $(( $(cat "$t") / 1000 )) C"
            done
            [[ -r "$h/power1_average" ]] && echo "power_avg: $(( $(cat "$h/power1_average") / 1000000 )) W"
            [[ -r "$h/power1_input" ]] && echo "power: $(( $(cat "$h/power1_input") / 1000000 )) W"
        done
    done
}

collect_env() {
    echo "### System"
    echo '```'
    echo "host:      $(uname -n)"
    echo "date:      $(date -Is)"
    echo "os:        $(. /etc/os-release 2>/dev/null; echo "${PRETTY_NAME:-?}")"
    echo "fedora:    $(rpm -E %fedora 2>/dev/null)"
    echo "kernel:    $(uname -r)"
    echo "cmdline:   $(cat /proc/cmdline)"
    echo "deploy:    $(rpm-ostree status --booted 2>/dev/null | grep -m1 -E 'Version|●' | sed 's/^ *//')"
    echo "session:   graphical.target=$(systemctl is-active graphical.target 2>/dev/null) default=$(systemctl get-default 2>/dev/null)"
    echo "uptime:    $(uptime -p 2>/dev/null)"
    echo '```'
    echo "### CPU / memory"
    echo '```'
    lscpu 2>/dev/null | grep -E '^(Model name|CPU\(s\)|Thread|Core|Socket|CPU max MHz|NUMA node0)'
    echo "online: $(cat /sys/devices/system/cpu/online)  isolated: $(cat /sys/devices/system/cpu/isolated 2>/dev/null)"
    grep -E '^(MemTotal|MemAvailable)' /proc/meminfo
    echo '```'
    echo "### Graphics packages"
    echo '```'
    rpm -q kernel libdrm mesa-dri-drivers mesa-vulkan-drivers linux-firmware 2>/dev/null | sort -u
    echo '```'
    echo "### DRM"
    echo '```'
    ls -l /dev/dri/ 2>&1
    for c in /sys/class/drm/card*-*; do
        [[ -r "$c/status" ]] && echo "$(basename "$c"): $(cat "$c/status")"
    done
    echo '```'
    echo "### GPU (sensors at start)"
    echo '```'
    sensors_snapshot
    echo '```'
}

# ---------- graphical session ----------
SESSION_STOPPED=0
stop_session() {
    [[ $SESSION_STOPPED == 1 ]] && return 0
    if [[ "$(systemctl is-active graphical.target 2>/dev/null)" == active ]]; then
        say "stopping the graphical session (multi-user.target)..."
        sudo systemctl isolate multi-user.target || return 1
        SESSION_STOPPED=1
        sleep 3
        local p
        for p in /proc/[0-9]*/comm; do
            case "$(cat "$p" 2>/dev/null)" in
                gamescope*|kwin_wayland|gnome-shell|sway|Xorg)
                    warn "compositor still running after isolate: $(cat "$p")"; break ;;
            esac
        done
    fi
    return 0
}
restore_session() {
    if [[ $SESSION_STOPPED == 1 ]]; then
        say "restoring the graphical session (graphical.target)..."
        sudo systemctl isolate graphical.target || warn "restore failed; run: sudo systemctl isolate graphical.target"
        SESSION_STOPPED=0
    fi
}

# ---------- the GPU clock (a plan's "#!clock MHZ", sdk/PROPOSAL-telemetry.md 2A) ----------
# Locked once before the first test by ariel-clock.sh (the governor's range, never the
# voltage; above its ceiling it refuses), restored on every exit below. A plan cannot ask for
# --assisted: higher clocks are not something a plan line may grant itself.
CLOCK_LOCKED=0
lock_clock() {
    say "locking the GPU clock at $1 MHz (ariel-clock.sh)..."
    sudo bash "$HERE/ariel-clock.sh" lock "$1" || return 1
    CLOCK_LOCKED=1
    printf 'clock_lock_mhz=%s\n' "$1" >> "$RUN/meta.env"
}
restore_clock() {
    if [[ $CLOCK_LOCKED == 1 ]]; then
        say "restoring the GPU clock range (ariel-clock.sh)..."
        sudo bash "$HERE/ariel-clock.sh" restore || warn "clock restore failed; run: sudo bash $HERE/ariel-clock.sh restore"
        CLOCK_LOCKED=0
    fi
}

finish() {
    local rc=$?
    restore_clock
    restore_session
    [[ -n "$SUDO_KEEPALIVE" ]] && kill "$SUDO_KEEPALIVE" 2>/dev/null
    printf 'end=%s\nduration_s=%s\n' "$(date -Is)" "$(( $(date +%s) - START_EPOCH ))" >> "$RUN/meta.env"
    if command -v python3 >/dev/null; then
        python3 -B "$HERE/ariel-report.py" "$RUN" || warn "report.md generation failed (raw logs are in $RUN)"
    else
        warn "python3 missing: no report.md (raw logs in $RUN)"
    fi
    echo "$RUN_ID" > "$RUNS/LATEST"
    rule
    say "report: $RUN/report.md"
    echo "ARIEL_RUN_ID=$RUN_ID"
    exit $rc
}
trap finish EXIT
# an interrupt (Ctrl+C, the session's end) during a test: that test gets its row (FAIL, exit 130,
# "interrupted") with its dmesg and sensors, so the report names it instead of an empty table
CUR_NAME=""
interrupted() {
    warn "interrupted"
    if [[ -n "$CUR_NAME" ]]; then
        local dur
        dur=$(awk -v a="$CUR_T0" -v b="$(date +%s.%N)" 'BEGIN{printf "%.2f", b-a}')
        sensors_snapshot > "$RUN/tests/$CUR_NAME.sensors.post" 2>/dev/null
        kjournal -k --since "@$CUR_MARK" -o short-monotonic --no-pager > "$RUN/tests/$CUR_NAME.dmesg" 2>&1
        printf '%s\t%s\tFAIL\t130\t%s\t%s\tinterrupted\t%s\n' "$CUR_NAME" "$CUR_MODE" "$dur" "$CUR_Q" "$CUR_CMD" \
            >> "$RUN/results.tsv"
        CUR_NAME=""
    fi
    exit 130
}
trap interrupted INT TERM

collect_env > "$RUN/env.md"

# ---------- postmortem mode ----------
if [[ $POSTMORTEM == 1 ]]; then
    acquire_sudo
    say "collecting the previous boot's kernel log..."
    kjournal -k -b -1 -o short-monotonic --no-pager > "$RUN/tests/prev-boot.dmesg" 2>&1 \
        || warn "no journal for the previous boot (persistent journal disabled?)"
    if ls /sys/class/devcoredump/devcd* >/dev/null 2>&1; then
        for d in /sys/class/devcoredump/devcd*; do
            sudo cat "$d/data" > "$RUN/tests/$(basename "$d").devcoredump" 2>/dev/null
        done
        say "devcoredump saved"
    fi
    printf 'prev-boot\tpostmortem\tINFO\t0\t0\t\t\tjournalctl -k -b -1\n' >> "$RUN/results.tsv"
    exit 0
fi

# ---------- plan ----------
PLAN="$SRC/tests/plans/$PHASE.tests"
[[ -r "$PLAN" ]] || die "plan not found: $PLAN"
grep -E '^#!exit' "$PLAN" | sed 's/^#!exit *//' > "$RUN/exitcodes.txt"
[[ -r "$SRC/.ariel-commit" ]] || warn "src has no .ariel-commit (manual deploy?)"
cd "$SRC" || die "missing $SRC"

# Not "LINES": bash owns that name (terminal height). Under "ssh -t" with
# checkwinsize (default since bash 5.0) it rewrites LINES after an external
# command, and assigning a scalar to an array overwrites element 0: the first
# test became "14" (run 20261104-133323-phase1-kms; reproduced on the board).
mapfile -t PLAN_LINES < <(grep -vE '^\s*(#|$)' "$PLAN")
TOTAL=${#PLAN_LINES[@]}
CLOCK_MHZ="$(grep -E '^#!clock' "$PLAN" | head -1 | sed 's/^#!clock *//;s/ *$//')"
if [[ -n "$CLOCK_MHZ" && ! "$CLOCK_MHZ" =~ ^[0-9]+$ ]]; then
    die "#!clock needs a frequency in MHz, got: $CLOCK_MHZ"
fi
# sudo only if some test needs the screen (kms), runs a command under sudo, or the plan locks the clock
if [[ -n "$CLOCK_MHZ" ]] || printf '%s\n' "${PLAN_LINES[@]}" | grep -qE '\|\s*kms\s*\||(^|[|;&]\s*)sudo\s'; then
    acquire_sudo
else
    say "plan needs no root: running without sudo"
fi
if [[ -n "$CLOCK_MHZ" ]]; then
    lock_clock "$CLOCK_MHZ" || die "the clock lock was refused or failed: no test run"
fi
rule
say "${C_BOLD}phase $PHASE${C_0} · $TOTAL test(s) · run $RUN_ID"
rule

FAILED=0; IDX=0
for line in "${PLAN_LINES[@]}"; do
    IDX=$((IDX + 1))
    IFS='|' read -r name mode tmo cmd question <<< "$line"
    name="$(echo "$name" | xargs)"; mode="$(echo "$mode" | xargs)"; tmo="$(echo "$tmo" | xargs)"
    cmd="$(echo "$cmd" | sed 's/^ *//;s/ *$//')"; question="$(echo "$question" | sed 's/^ *//;s/ *$//')"
    tag="[$IDX/$TOTAL] $name"

    # Never run a half-parsed line: report it raw instead (see PLAN_LINES above).
    if [[ -z "$name" || -z "$cmd" || ! "$tmo" =~ ^[0-9]+$ || ! "$mode" =~ ^(gfx-ok|kms)$ ]]; then
        warn "$tag: malformed plan line, not run: $(printf '%q' "$line")"
        printf '%s\n' "raw line: $(printf '%q' "$line")" "parsed: name=[$name] mode=[$mode] tmo=[$tmo] cmd=[$cmd]" \
            > "$RUN/tests/plan-line-$IDX.log"
        printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "plan-line-$IDX" "?" FAIL - 0 "" "" "malformed: $line" >> "$RUN/results.tsv"
        FAILED=1
        continue
    fi

    if [[ -n "$ONLY" && ",$ONLY," != *",$name,"* ]]; then
        continue
    fi
    if [[ $FAILED == 1 && $KEEP == 0 ]]; then
        printf '%s\n' "$tag ${C_Y}SKIP${C_0} (earlier failure; use --keep-going)"
        printf '%s\t%s\tSKIP\t-\t0\t%s\t\t%s\n' "$name" "$mode" "$question" "$cmd" >> "$RUN/results.tsv"
        continue
    fi

    if [[ "$mode" == kms ]]; then
        stop_session || { warn "could not stop the session"; }
        # the countdown is for switching a shared monitor: only when someone must look (a visual
        # question, and the questions are on); a kms test judged by readback or timestamps starts at once
        if [[ "$LEAD" =~ ^[0-9]+$ && $LEAD -gt 0 && -n "$question" && $VISUAL == 1 ]]; then
            printf '\a%s\n' "${C_Y}${C_BOLD}>>> SWITCH THE MONITOR TO THE BC-250 NOW <<<${C_0}  ($name: ${question:-no visual question})"
            for ((s = LEAD; s > 0; s--)); do printf '\r  starting in %2d s ' "$s"; sleep 1; done
            printf '\r%s\n' "  starting now        "
        fi
    fi

    printf '%s\n' "${C_BOLD}$tag${C_0} ${C_D}($mode, timeout ${tmo}s)${C_0}"
    printf '%s\n' "${C_D}\$ $cmd${C_0}"
    sensors_snapshot > "$RUN/tests/$name.sensors.pre"
    mark=$(date +%s)
    t0=$(date +%s.%N)
    CUR_NAME="$name" CUR_MODE="$mode" CUR_Q="$question" CUR_CMD="$cmd" CUR_T0="$t0" CUR_MARK="$mark"
    # ARIEL_TESTS_DIR: where a case writes its own files (a CSV: $ARIEL_TESTS_DIR/<case>.csv); fetched with the run
    ARIEL_TESTS_DIR="$RUN/tests" timeout --kill-after=5 "$tmo" bash -c "$cmd" 2>&1 | tee "$RUN/tests/$name.log" | sed "s/^/  ${C_D}│${C_0} /"
    rc=${PIPESTATUS[0]}
    t1=$(date +%s.%N)
    dur=$(awk -v a="$t0" -v b="$t1" 'BEGIN{printf "%.2f", b-a}')
    sensors_snapshot > "$RUN/tests/$name.sensors.post"
    sleep 1
    kjournal -k --since "@$mark" -o short-monotonic --no-pager > "$RUN/tests/$name.dmesg" 2>&1

    answer=""
    if [[ -n "$question" && $VISUAL == 1 && -t 0 ]]; then
        printf '\a'
        while true; do
            read -r -p "  ${C_Y}?${C_0} $question [y/n/u=unsure] " answer
            case "$answer" in y|Y|n|N|u|U) break ;; esac
        done
        answer="$(echo "$answer" | tr 'YNU' 'ynu')"
        if [[ "$answer" == n ]]; then
            read -r -p "    what did you see? " seen
            echo "$seen" > "$RUN/tests/$name.visual"
        fi
    fi

    if [[ $rc == 124 || $rc == 137 ]]; then status=TIMEOUT
    elif [[ $rc != 0 ]]; then status=FAIL
    elif [[ "$answer" == n ]]; then status=FAIL
    elif [[ "$answer" == u ]]; then status=UNVERIFIED   # program OK, nobody confirmed the screen
    # a visual question nobody was asked (--no-visual, or no terminal: ariel --ci): not judged
    elif [[ -n "$question" && -z "$answer" ]]; then status=UNVERIFIED
    else status=PASS; fi

    case $status in
        PASS) col=$C_G ;;
        UNVERIFIED) col=$C_Y ;;     # does not stop the remaining tests
        *) col=$C_R; FAILED=1 ;;
    esac
    kern_err=$(grep -ciE 'amdgpu.*(timeout|fault|reset|error)|\[drm\].*error' "$RUN/tests/$name.dmesg" 2>/dev/null)
    extra=""
    [[ ${kern_err:-0} -gt 0 ]] && extra=" ${C_R}dmesg: $kern_err suspicious line(s)${C_0}"
    printf '%s\n' "  → ${col}${C_BOLD}$status${C_0} exit=$rc ${dur}s${answer:+ visual=$answer}$extra"
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$mode" "$status" "$rc" "$dur" "$question" "$answer" "$cmd" >> "$RUN/results.tsv"
    CUR_NAME=""
done
rule
[[ $FAILED == 0 ]]
