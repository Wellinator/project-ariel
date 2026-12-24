#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# check-config.sh FRAGMENT... DOTCONFIG
#
# Every setting of every fragment must be in the final kernel .config exactly
# (sdk/PROPOSAL-system-image.md, point 7). `make olddefconfig` drops an unknown symbol, or one
# whose dependencies are not met, without a word; this check is what makes that a failure.
# A setting is a line `CONFIG_X=value` or `# CONFIG_X is not set`; other lines are comments.
# Run by Buildroot after every kernel configure (os/br2-external/external.mk); its controls are
# in `os/build.sh selftest`.
set -euo pipefail

[ "$#" -ge 2 ] || { echo "usage: $0 FRAGMENT... DOTCONFIG" >&2; exit 2; }
dotconfig="${*: -1}"
[ -f "$dotconfig" ] || { echo "check-config: no $dotconfig" >&2; exit 2; }

bad=0; n=0
for fragment in "${@:1:$#-1}"; do
    [ -f "$fragment" ] || { echo "check-config: no $fragment" >&2; exit 2; }
    while IFS= read -r line || [ -n "$line" ]; do
        line="${line%$'\r'}"
        case "$line" in
            CONFIG_*=*|"# CONFIG_"*" is not set") ;;
            *) continue ;;
        esac
        n=$((n+1))
        if ! grep -qxF -- "$line" "$dotconfig"; then
            sym="${line#\# }"; sym="${sym%%[= ]*}"
            got="$(grep -E "^(# )?${sym}[= ]" "$dotconfig" || true)"
            echo "check-config: FAIL '$line' (final: ${got:-absent}) [$(basename "$fragment")]"
            bad=$((bad+1))
        fi
    done < "$fragment"
done

[ "$n" -gt 0 ] || { echo "check-config: no setting found in the fragment(s)" >&2; exit 2; }
if [ "$bad" -ne 0 ]; then
    echo "check-config: $bad of $n setting(s) not in $dotconfig"
    exit 1
fi
echo "check-config: all $n setting(s) in the final .config"
