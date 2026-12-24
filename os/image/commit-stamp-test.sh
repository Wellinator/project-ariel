#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The image's commit stamp (os/br2-external/board/arielos/commit-stamp.sh, run by post-build.sh) on
# a fake target tree, offline. Run by `os/build.sh selftest` (check 25) in the builder; it needs only
# bash, so it also runs on the host:  bash os/image/commit-stamp-test.sh [SCRIPT]
# Judged:
#   1  a describe name (a hash, a tag with -dirty): exit 0, etc/arielos-commit holds it and a
#      newline, mode 0644, no .tmp left; a stale stamp from an earlier build is replaced
#   2  post-build.sh runs it on its target (the line that calls it)
# Controls, each must exit non-zero and leave no etc/arielos-commit (a stale one removed): ARIEL_COMMIT
# unset, empty, with a space, with a slash, 65 characters. And the script with its name check cut
# (a mutant) must write the empty value, which these checks must see.
set -uo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
script="${1:-$here/br2-external/board/arielos/commit-stamp.sh}"
post="$here/br2-external/board/arielos/post-build.sh"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
bad=0; n=0
pass() { n=$((n+1)); echo "PASS commit-stamp: $*"; }
fail() { n=$((n+1)); bad=$((bad+1)); echo "FAIL commit-stamp: $*"; }

run() {   # SCRIPT VALUE|-unset: the exit code; the target in $t/tg, with a stale stamp in it first
    rm -rf "$t/tg"; mkdir -p "$t/tg/etc"; echo stale > "$t/tg/etc/arielos-commit"
    if [ "$2" = -unset ]; then (unset ARIEL_COMMIT; bash "$1" "$t/tg") >/dev/null 2>&1
    else ARIEL_COMMIT="$2" bash "$1" "$t/tg" >/dev/null 2>&1; fi
}
mode() { stat -c %a "$1" 2>/dev/null; }
checks() {   # LABEL SCRIPT: the number of wrong results in $t/wrong (LABEL empty: print each)
    local wrong=0 c rc f="$t/tg/etc/arielos-commit"
    say() { if [ "$1" = ok ]; then [ -z "$label" ] && pass "$2"; else wrong=$((wrong+1)); [ -z "$label" ] && fail "$2"; fi; }
    local label="$1"
    for c in 0a1b2c3d phase6-done-12-g0a1b2c3d-dirty; do
        run "$2" "$c"; rc=$?
        if [ "$rc" = 0 ] && [ "$(cat "$f" 2>/dev/null)" = "$c" ] && [ "$(tail -c1 "$f" | od -An -c | tr -d ' ')" = '\n' ] \
           && { [ "$(mode "$f")" = 644 ] || [ "$(uname -o 2>/dev/null)" = Msys ]; } && [ ! -e "$f.tmp" ]; then
            say ok "$c: written, one line, 0644, the stale stamp replaced"
        else say no "$c: exit $rc, file '$(cat "$f" 2>/dev/null)' mode $(mode "$f")"; fi
    done
    for c in -unset "" "a b" "a/b" "$(printf 'a%.0s' $(seq 65))"; do
        run "$2" "$c"; rc=$?
        if [ "$rc" != 0 ] && [ ! -e "$f" ] && [ ! -e "$f.tmp" ]; then say ok "control: ARIEL_COMMIT ${c:-(empty)} fails the build, no stamp left"
        else say no "control: ARIEL_COMMIT ${c:-(empty)}: exit $rc, file '$(cat "$f" 2>/dev/null)'"; fi
    done
    echo "$wrong" > "$t/wrong"
}
checks "" "$script"
grep -q 'bash "$(dirname "$0")/commit-stamp.sh" "$target"' "$post" \
    && pass "post-build.sh runs commit-stamp.sh on its target" || fail "post-build.sh does not run commit-stamp.sh"
# Control: the name check cut; the same checks must see the empty stamp it writes.
sed 's/^if ! \[\[ "\$c" =~ .*\]\]; then$/if false; then/' "$script" > "$t/mutant.sh"
if cmp -s "$script" "$t/mutant.sh"; then fail "control: the mutation did not apply"
elif checks control "$t/mutant.sh" && [ "$(cat "$t/wrong")" -gt 0 ]; then
    pass "control: the script without its name check, the checks see $(cat "$t/wrong") wrong result(s)"
else fail "control: the script without its name check passed"; fi
echo "commit-stamp-test: $n checks, $bad failure(s)"
[ "$bad" -eq 0 ]
