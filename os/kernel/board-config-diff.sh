#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# board-config-diff.sh FRAGMENT BOARD_CONFIG
#
# Compares every symbol of the ArielOS fragment with a running kernel's config (the board survey,
# sdk/PROPOSAL-system-image.md, "The board survey"), by script, not by eye. One line per symbol:
#   same     the board has the same value
#   module   the fragment says y, the board builds it as a module (=m): the driver exists there
#   differs  another value (the board's value is printed)
#   absent   the board's config does not name the symbol at all
#   unset    the board has "# CONFIG_X is not set"
# The last line counts each kind. Exit 0 when both files were read; the verdict is the reader's.
set -euo pipefail
[ "$#" -eq 2 ] || { echo "usage: $0 FRAGMENT BOARD_CONFIG" >&2; exit 2; }
frag="$1"; board="$2"
[ -r "$frag" ] && [ -r "$board" ] || { echo "board-config-diff: cannot read the inputs" >&2; exit 2; }

declare -A n=()
while IFS= read -r line; do
    line="${line%$'\r'}"
    if [[ "$line" =~ ^(CONFIG_[A-Za-z0-9_]+)=(.*)$ ]]; then
        sym="${BASH_REMATCH[1]}"; want="${BASH_REMATCH[2]}"
    elif [[ "$line" =~ ^\#\ (CONFIG_[A-Za-z0-9_]+)\ is\ not\ set$ ]]; then
        sym="${BASH_REMATCH[1]}"; want="n"
    else
        continue
    fi
    if have="$(grep -m1 -E "^${sym}=" "$board" | tr -d '\r')"; [ -n "$have" ]; then
        have="${have#*=}"
    elif grep -qxF "# ${sym} is not set" "$board"; then
        have="n"
    else
        have=""
    fi
    if [ -z "$have" ]; then kind=absent
    elif [ "$have" = "$want" ]; then kind=same
    elif [ "$have" = "n" ]; then kind=unset
    elif [ "$want" = "y" ] && [ "$have" = "m" ]; then kind=module
    else kind=differs
    fi
    n[$kind]=$(( ${n[$kind]:-0} + 1 ))
    printf '%-8s %s fragment=%s board=%s\n' "$kind" "$sym" "$want" "${have:-(none)}"
done < "$frag"
echo "board-config-diff: same ${n[same]:-0}, module ${n[module]:-0}, differs ${n[differs]:-0}, unset ${n[unset]:-0}, absent ${n[absent]:-0}"
