#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - the system owns the GPU clock range for a run (sdk/PROPOSAL-telemetry.md, 2A).
# Run as root (the runner calls it through sudo for a plan with "#!clock MHZ").
#
#   ariel-clock.sh lock MHZ [--assisted]   min = max = MHZ in the governor's range, governor restarted
#   ariel-clock.sh restore                 the saved configuration back, byte for byte
#   ariel-clock.sh status                  the range in effect, whether a lock is held
#
# The clock is oberon-governor's (userspace), read from /etc/oberon-config.yaml:
#   opps:
#     - frequency:
#       - min: 1000
#       - max: 2000
#     - voltage:
#       - min: 1000
#       - max: 1000
# (docs/BOARD-FACTS/machine-and-clock.md, "GPU clock"; the kernel refuses perf_level manual.) Rules:
#   - only the two frequency lines change; the voltage lines are never written, and the result
#     is checked line by line against the saved file before it is installed;
#   - MHZ must lie inside the saved file's own frequency range (no extension of the range);
#   - MHZ above the ceiling (ARIEL_CLOCK_CEILING, 1000 by default) is refused unless
#     --assisted: the author's limit of 2026-11-06 (2000 MHz is the BC-250 Control Center's
#     "Extreme" level, only with the author at the board);
#   - the saved file lives outside the deployed tree (a deploy replaces ~/ariel-lab/src), and a
#     second lock keeps the first saved file: restore always returns the configuration from
#     before the first lock.
# Environment for tests on the CPU: ARIEL_CLOCK_YAML, ARIEL_CLOCK_SAVE (paths),
# ARIEL_CLOCK_NO_SYSTEMCTL=1 (no service restart).
# Exit: 0 ok; 1 usage / refused; 2 the configuration file is not in the expected form;
# 3 the governor did not come back active.
set -uo pipefail

YAML="${ARIEL_CLOCK_YAML:-/etc/oberon-config.yaml}"
SAVE="${ARIEL_CLOCK_SAVE:-/var/lib/ariel-clock/oberon-config.yaml.saved}"
CEILING="${ARIEL_CLOCK_CEILING:-1000}"
SERVICE=oberon-governor

say() { printf '[clock] %s\n' "$*"; }
die() { printf '[clock] error: %s\n' "$2" >&2; exit "$1"; }

# The frequency min / max of a configuration file, as "MIN MAX"; empty if not the expected form.
freq_range() {
    awk '
        /^  - frequency:$/ { sec = "f"; next }
        /^  - voltage:$/   { sec = "v"; next }
        /^  - /            { sec = "" }
        sec == "f" && /^    - min: [0-9]+$/ { mn = $3; nmin++ }
        sec == "f" && /^    - max: [0-9]+$/ { mx = $3; nmax++ }
        END { if (nmin == 1 && nmax == 1) print mn, mx }
    ' "$1"
}

# The file with the frequency lines set to $2, the rest copied as it is.
with_freq() {
    awk -v f="$2" '
        /^  - frequency:$/ { sec = "f"; print; next }
        /^  - voltage:$/   { sec = "v"; print; next }
        /^  - /            { sec = "" }
        sec == "f" && /^    - min: [0-9]+$/ { print "    - min: " f; next }
        sec == "f" && /^    - max: [0-9]+$/ { print "    - max: " f; next }
        { print }
    ' "$1"
}

# Every line of $1 and $2 equal except the frequency min / max lines; same line count.
only_freq_differs() {
    local a b
    a=$(wc -l < "$1"); b=$(wc -l < "$2")
    [[ "$a" == "$b" ]] || return 1
    awk '
        NR == FNR { line[FNR] = $0; next }
        /^  - frequency:$/ { sec = "f" }
        /^  - voltage:$/   { sec = "v" }
        {
            if ($0 != line[FNR]) {
                if (!(sec == "f" && $0 ~ /^    - (min|max): [0-9]+$/ && line[FNR] ~ /^    - (min|max): [0-9]+$/ &&
                      substr($0, 1, 11) == substr(line[FNR], 1, 11))) bad = 1
            }
        }
        END { exit bad }
    ' "$1" "$2"
}

restart_governor() {
    [[ "${ARIEL_CLOCK_NO_SYSTEMCTL:-0}" == 1 ]] && return 0
    systemctl restart "$SERVICE" || return 1
    sleep 1
    [[ "$(systemctl is-active "$SERVICE")" == active ]]
}

cmd_status() {
    local r
    r=$(freq_range "$YAML")
    say "in effect: $YAML frequency ${r:-?} MHz (min max)"
    if [[ -f "$SAVE" ]]; then
        say "locked: the configuration from before the lock is saved in $SAVE ($(freq_range "$SAVE"))"
    else
        say "not locked by ariel-clock"
    fi
    [[ "${ARIEL_CLOCK_NO_SYSTEMCTL:-0}" == 1 ]] || say "$SERVICE: $(systemctl is-active "$SERVICE")"
}

cmd_lock() {
    local mhz="${1:-}" assisted="${2:-}"
    [[ "$mhz" =~ ^[0-9]+$ ]] || die 1 "lock needs a frequency in MHz"
    [[ -z "$assisted" || "$assisted" == --assisted ]] || die 1 "unknown option $assisted"
    if (( mhz > CEILING )) && [[ "$assisted" != --assisted ]]; then
        die 1 "$mhz MHz is above the ceiling of $CEILING MHz: only with --assisted (the author at the board)"
    fi
    [[ -r "$YAML" ]] || die 2 "$YAML not readable"
    local ref="$YAML"
    [[ -f "$SAVE" ]] && ref="$SAVE"         # a lock already held: the range is the original's
    local r mn mx
    r=$(freq_range "$ref")
    [[ -n "$r" ]] || die 2 "$ref is not in the expected form (one frequency min and max)"
    read -r mn mx <<< "$r"
    (( mhz >= mn && mhz <= mx )) || die 1 "$mhz MHz is outside the configured range $mn-$mx MHz"
    local tmp
    tmp=$(mktemp) || die 2 "mktemp"
    with_freq "$ref" "$mhz" > "$tmp"
    if ! only_freq_differs "$ref" "$tmp" || [[ "$(freq_range "$tmp")" != "$mhz $mhz" ]]; then
        rm -f "$tmp"
        die 2 "the edited file differs from $ref in more than the frequency lines: not installed"
    fi
    if [[ ! -f "$SAVE" ]]; then
        mkdir -p "$(dirname "$SAVE")" || die 2 "cannot create $(dirname "$SAVE")"
        cp -p "$YAML" "$SAVE" || die 2 "cannot save $YAML"
    fi
    cat "$tmp" > "$YAML" || { rm -f "$tmp"; die 2 "cannot write $YAML"; }
    rm -f "$tmp"
    say "locked: frequency $mhz-$mhz MHz (was $mn-$mx; voltage lines unchanged)"
    restart_governor || die 3 "$SERVICE did not come back active: run 'ariel-clock.sh restore'"
}

cmd_restore() {
    if [[ ! -f "$SAVE" ]]; then
        say "nothing to restore (no lock held)"
        return 0
    fi
    cat "$SAVE" > "$YAML" || die 2 "cannot write $YAML"
    cmp -s "$SAVE" "$YAML" || die 2 "$YAML differs from the saved file after the copy"
    rm -f "$SAVE"
    say "restored: $YAML frequency $(freq_range "$YAML") MHz, byte for byte the saved file"
    restart_governor || die 3 "$SERVICE did not come back active after the restore"
}

case "${1:-}" in
    lock)    shift; cmd_lock "$@" ;;
    restore) cmd_restore ;;
    status)  cmd_status ;;
    *) die 1 "usage: ariel-clock.sh lock MHZ [--assisted] | restore | status" ;;
esac
