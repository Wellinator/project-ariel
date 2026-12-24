#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The launcher and alu_test as the image carries them (package ariel-launcher), run in the builder
# from the target tree's /system/ariel under the target's own loader and libraries, on the CPU
# only (no device is ever opened):
#
#   1. ariel_launcher --dump: the first screen's reference drawn from the installed font (the
#      .afn table and the .r8 atlas, whose sizes the launcher checks against each other, and the
#      HUD's own hud.afn / hud.r8, checked the same way), the installed titles.conf (2 titles,
#      --no-games: the default folder <root>/user/app left out, so the count is the file's); a PPM
#      of the size it prints.
#   2. fontc --check (the host fontc the package built) on the installed atlas and table: every
#      glyph present per style, no overlapping rectangles.
#   3. alu_test --blob tests/perf/alu_aco.asb --check-only: the interface check of the installed blob.
#   Controls: the launcher with a titles file of no titles must refuse; alu_test --check-only
#   must refuse a copy of the blob cut to half (the loader: code past the end of the blob).
#
# Usage (os/build.sh selftest): launcher-test.sh <Buildroot output dir>. Prints PASS / FAIL
# lines; exit 0 when none failed. Writes only under a temporary directory.
set -uo pipefail
out="${1:?usage: launcher-test.sh <buildroot output dir>}"
t="$out/target"
sys="$t/system/ariel"
fontc="$out/build/ariel-launcher/tools/fontc/fontc"
bad=0
pass() { echo "PASS launcher: $*"; }
fail() { echo "FAIL launcher: $*"; bad=$((bad+1)); }
on_target() { "$t/lib/ld-linux-x86-64.so.2" --library-path "$t/lib:$t/usr/lib" "$@"; }

for f in "$sys/shell/ariel_launcher" "$sys/tests/perf/alu_test" "$fontc"; do
    [ -e "$f" ] || { echo "FAIL launcher: $f missing (run 'os/build.sh build' first)"; exit 1; }
done
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
cd "$sys" || exit 1

# 1. The first screen's reference, from the installed files.
if msg="$(on_target shell/ariel_launcher --no-games --dump "$tmp/home.ppm" 2>&1)" \
   && size="$(sed -n 's/^\[dump\] [^:]*: \([0-9]*\)x\([0-9]*\), 2 titles$/\1 \2/p' <<<"$msg")" && [ -n "$size" ]; then
    read -r w h <<<"$size"
    want=$(( $(printf 'P6\n%s %s\n255\n' "$w" "$h" | wc -c) + w * h * 3 ))
    got=$(stat -c %s "$tmp/home.ppm")
    if [ "$got" = "$want" ] && [ "$(head -c 2 "$tmp/home.ppm")" = P6 ]; then
        pass "ariel_launcher --dump under the target's loader: ${w}x${h}, 2 titles, a PPM of $got bytes"
    else fail "ariel_launcher --dump wrote $got bytes, $want expected"; fi
else
    fail "ariel_launcher --dump under the target's loader"; echo "$msg" | tail -10
fi

# 2. The atlas the build made, checked by fontc itself.
if msg="$("$fontc" --check shell/font/ui.r8 shell/font/ui.afn 2>&1)" && grep -q ", 0 failures$" <<<"$msg"; then
    pass "fontc --check on the installed atlas: $(sed -n 's/^fontc --check: //p' <<<"$msg")"
else
    fail "fontc --check on the installed atlas"; echo "$msg" | tail -10
fi

# 3. The installed blob's interface check.
if msg="$(on_target tests/perf/alu_test --blob tests/perf/alu_aco.asb --check-only 2>&1)"; then
    pass "alu_test --check-only accepts the installed tests/perf/alu_aco.asb"
else
    fail "alu_test --check-only on tests/perf/alu_aco.asb"; echo "$msg" | tail -10
fi

# Controls.
printf '# no titles\naudio = 0,3\n' > "$tmp/none.conf"
if msg="$(on_target shell/ariel_launcher --no-games --titles "$tmp/none.conf" --dump "$tmp/none.ppm" 2>&1)"; then
    fail "control: the launcher drew a screen from a titles file of no titles"
elif grep -q '^\[error\] titles (0)' <<<"$msg"; then
    pass "control: a titles file of no titles is refused ($(grep -m1 '^\[error\]' <<<"$msg"))"
else
    fail "control: the launcher failed, but not on the titles"; echo "$msg" | tail -5
fi
head -c "$(( $(stat -c %s tests/perf/alu_aco.asb) / 2 ))" tests/perf/alu_aco.asb > "$tmp/short.asb"
if msg="$(on_target tests/perf/alu_test --blob "$tmp/short.asb" --check-only 2>&1)"; then
    fail "control: alu_test --check-only accepted a blob cut to half"
elif grep -q "refused: code .* runs past the end of the blob" <<<"$msg"; then
    pass "control: a blob cut to half is refused at load ($(grep -m1 'refused' <<<"$msg" | sed 's|.*/||'))"
else
    fail "control: alu_test failed on the short blob, but not as a refusal"; echo "$msg" | tail -5
fi

[ "$bad" -eq 0 ]
