#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The image's licence texts and the About page's list (os/br2-external/board/arielos/about-licences.sh,
# run by post-build.sh; sdk/PROPOSAL-about-data.md step 1). Run by `os/build.sh selftest` (check 26)
# in the builder, where the tree is at /work/tree:
#   bash os/image/about-licences-test.sh [BR_OUT]
# Part 1, offline: the script on a fake legal-info (three target packages, two with the same text,
# one with two licence files; a host package) with the real tree's Ariel files, about-ariel.list and
# THIRD-PARTY.md, into a fake target holding the launcher's OFL.txt. Judged:
#   1  the list: Ariel first, Ariel's entries in the list's order, then every target package of the
#      manifest as "<package> <version>", its LICENSE column and a readable, non-empty text; the host
#      package absent; a single text byte for byte, two texts joined with their names
#   2  the THIRD-PARTY.md check passes on the real files; a notice is cut from its source file
#   3  identical texts are one file: the two packages' texts and the launcher's OFL.txt are hard links
# Controls, each must be seen: a package's licence file missing from legal-info fails the build (and
# a text removed from the output fails the judge of 1); an Ariel entry removed from the list fails
# the build (its THIRD-PARTY.md row has no entry); a THIRD-PARTY.md row with no decision fails the
# build; a stale "row" line (its THIRD-PARTY.md row gone) fails the build; an Ariel id equal to a
# manifest package fails the build; no manifest fails the build; the list with Ariel moved off the
# top, and with two of Ariel's entries swapped, fails the order judge of 1; the script with its links
# cut stores the texts twice (3 sees it).
# Part 2, with BR_OUT (after `os/build.sh build`): the same judges on the image's target tree against
# its legal-info/manifest.csv, the judge's control on a copy with one text removed, and the sizes.
set -uo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
script="$here/br2-external/board/arielos/about-licences.sh"
list="$here/br2-external/board/arielos/about-ariel.list"
tree="${ARIEL_TREE:-/work/tree}"
br_out="${1:-}"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
bad=0; n=0
pass() { n=$((n+1)); echo "PASS about-licences: $*"; }
fail() { n=$((n+1)); bad=$((bad+1)); echo "FAIL about-licences: $*"; }
P=/usr/share/arielos/about/projects

# judge TARGET MANIFEST: the list against the manifest and about-ariel.list; prints each problem,
# returns their number (0: all good).
judge() {
    local tg="$1" man="$2" wrong=0 line name lic path k=0 want
    local pr="$tg$P"
    [ -r "$pr" ] || { echo "  no $P"; return 1; }
    while IFS=$'\t' read -r name lic path; do
        k=$((k+1))
        [ -n "$name" ] && [ -n "$lic" ] && [ "${path:0:1}" = / ] || { echo "  line $k malformed"; wrong=$((wrong+1)); continue; }
        [ -r "$tg$path" ] && [ -s "$tg$path" ] || { echo "  $name: $path missing or empty"; wrong=$((wrong+1)); }
    done < "$pr"
    [ "$(head -n1 "$pr" | cut -f1)" = Ariel ] || { echo "  the first entry is not Ariel"; wrong=$((wrong+1)); }
    want="$(sed -n 's/^ *entry *| *[^|]*| *\([^|]*[^| ]\) *|.*/\1/p' "$list")"
    [ "$(head -n "$(grep -c '' <<<"$want")" "$pr" | cut -f1)" = "$want" ] \
        || { echo "  Ariel's entries are not first, in the list's order"; wrong=$((wrong+1)); }
    while IFS= read -r line; do
        line="${line#\"}"; local pkg="${line%%\",\"*}"; local rest="${line#*\",\"}"; local ver="${rest%%\",\"*}"
        rest="${rest#*\",\"}"; lic="${rest%%\",\"*}"
        awk -F'\t' -v n="$pkg $ver" -v l="$lic" '$1 == n && $2 == l { f = 1 } END { exit !f }' "$pr" \
            || { echo "  $pkg $ver ($lic): no entry"; wrong=$((wrong+1)); }
    done < <(tail -n +2 "$man")
    return "$wrong"
}
# links TARGET: 0 when at least one text is a hard link and du counts less than every file
links() {
    local d="$1/usr/share/licenses"
    [ -n "$(find "$d" -type f -links +1 | head -1)" ] && [ "$(du -sb "$d" | cut -f1)" -lt "$(du -sbl "$d" | cut -f1)" ]
}

# ---- Part 1: the fake legal-info ----
L="$t/legal"; mkdir -p "$L/licenses/aaa-1.0" "$L/licenses/bbb-2.0" "$L/licenses/ccc-3/doc" "$L/host-licenses/host-zzz-9"
printf 'the same GPL text\n' > "$L/licenses/aaa-1.0/COPYING"
cp "$L/licenses/aaa-1.0/COPYING" "$L/licenses/bbb-2.0/COPYING"
printf 'an MIT text\n' > "$L/licenses/ccc-3/LICENSE"
printf 'a BSD text\n' > "$L/licenses/ccc-3/doc/BSD"
printf 'a host text\n' > "$L/host-licenses/host-zzz-9/COPYING"
{ echo '"PACKAGE","VERSION","LICENSE","LICENSE FILES","SOURCE ARCHIVE","SOURCE SITE","DEPENDENCIES WITH LICENSES"'
  echo '"aaa","1.0","GPL-2.0","COPYING","aaa-1.0.tar.gz","https://example.invalid","glibc [LGPL-2.1+]"'
  echo '"bbb","2.0","GPL-2.0+ (programs), LGPL-2.1+","COPYING","bbb-2.0.tar.gz","https://example.invalid",""'
  echo '"ccc","3","MIT, BSD-3-Clause","LICENSE doc/BSD","ccc-3.tar.xz","https://example.invalid",""'
} > "$L/manifest.csv"
echo '"host-zzz","9","GPL-3.0","COPYING","zzz-9.tar.gz","https://example.invalid",""' > "$L/host-manifest.csv"

run() {   # SCRIPT LEGAL TREE LIST: a fresh fake target (the launcher's OFL.txt in it, stale texts), the exit code
    rm -rf "$t/tg"; mkdir -p "$t/tg/system/ariel/shell/font" "$t/tg/usr/share/licenses/stale"
    cp "$tree/shell/font/OFL.txt" "$t/tg/system/ariel/shell/font/OFL.txt"
    bash "$1" "$t/tg" "$2" "$3" "$4" > "$t/out.log" 2>&1
}

if run "$script" "$L" "$tree" "$list"; then pass "the script runs: $(tail -n1 "$t/out.log")"
else fail "the script failed: $(tail -n3 "$t/out.log")"; fi
if out="$(judge "$t/tg" "$L/manifest.csv")"; then pass "1 every manifest package and Ariel entry listed with a readable text, Ariel first"
else fail "1 the judge: $out"; fi
grep -q 'host-zzz\|zzz' "$t/tg$P" && fail "1 the host package is listed" || pass "1 the host package is not listed"
[ ! -e "$t/tg/usr/share/licenses/stale" ] && pass "1 a stale text of an earlier build is removed" || fail "1 a stale text is left"
cmp -s "$t/tg/usr/share/licenses/aaa/COPYING" "$L/licenses/aaa-1.0/COPYING" \
    && grep -qx $'ccc 3\tMIT, BSD-3-Clause\t/usr/share/licenses/ccc/LICENSES.txt' "$t/tg$P" \
    && [ "$(grep -c '^==> ' "$t/tg/usr/share/licenses/ccc/LICENSES.txt")" = 2 ] \
    && grep -qx 'a BSD text' "$t/tg/usr/share/licenses/ccc/LICENSES.txt" \
    && cmp -s "$t/tg/usr/share/licenses/ariel/LICENSE" "$tree/LICENSE" \
    && pass "1 one text byte for byte, two joined with their names; Ariel's LICENSE as in the tree" \
    || fail "1 the texts' contents"
nf="$t/tg/usr/share/licenses/chromium-keycodes/NOTICE.txt"
if [ "$(head -n1 "$nf")" = "Copyright 2015 The Chromium Authors" ] && tail -n1 "$nf" | grep -q 'SUCH DAMAGE\.$' \
   && ! grep -q '\*/\|^ \*' "$nf" && grep -q '^Copyright 2001-2023 Xiph.Org' "$t/tg/usr/share/licenses/libopus-mappings/NOTICE.txt"; then
    pass "2 the notices cut from their source files ($(wc -l < "$nf") lines for Chromium's)"
else fail "2 the notice: $(head -n1 "$nf") ... $(tail -n1 "$nf")"; fi
# FreeType's hash functions and the CJK fonts: their own copyright lines, the OFL unchanged after Adobe's
owned() {   # TARGET: 0 when both texts are complete
    local h="$1/usr/share/licenses/freetype-hash/LICENSE.freetype-hash" o="$1/usr/share/licenses/noto-system-fonts/LICENSE.noto-fonts"
    grep -q '^Copyright 2000 Computing Research Labs, New Mexico State University$' "$h" && grep -q 'Francesco Zappa Nardelli$' "$h" \
        && grep -q '^The above copyright notice and this permission notice shall be included in$' "$h" && grep -q 'DEALINGS IN THE SOFTWARE\.$' "$h" \
        && grep -q '^Copyright 2014-2021 Adobe ' "$o" && tail -c "$(stat -L -c %s "$tree/shell/font/OFL.txt")" "$o" | cmp -s - "$tree/shell/font/OFL.txt"
}
owned "$t/tg" && pass "2 FreeType's hash notice whole; Adobe's line before the unchanged OFL text" || fail "2 the hash notice or the fonts' text"
sed '/^entry | noto-system-fonts /s#system/libs/LICENSE.noto-fonts#shell/font/OFL.txt#' "$list" > "$t/list-ofl"
if ! run "$script" "$L" "$tree" "$t/list-ofl"; then fail "control: the fonts' text swapped: $(tail -n1 "$t/out.log")"
elif owned "$t/tg" 2>/dev/null; then fail "control: the fonts' text without Adobe's line passed"
else pass "control: the fonts' text without Adobe's line, the judge sees it"; fi
run "$script" "$L" "$tree" "$list"
grep -q 'THIRD-PARTY.md: [0-9]* rows decided' "$t/out.log" && pass "2 every THIRD-PARTY.md row decided ($(sed -n 's/.*THIRD-PARTY.md: \([0-9]*\) rows.*/\1/p' "$t/out.log"))" \
    || fail "2 the THIRD-PARTY.md check"
if [ "$t/tg/usr/share/licenses/aaa/COPYING" -ef "$t/tg/usr/share/licenses/bbb/COPYING" ] \
   && [ "$t/tg/usr/share/licenses/noto-sans/OFL.txt" -ef "$t/tg/system/ariel/shell/font/OFL.txt" ] && links "$t/tg"; then
    pass "3 identical texts are one file (two packages' texts, the launcher's OFL.txt)"
else fail "3 identical texts are not linked"; fi

# Controls.
rm -f "$L/licenses/ccc-3/doc/BSD"
if ! run "$script" "$L" "$tree" "$list" && grep -q 'ccc 3: doc/BSD is not in' "$t/out.log"; then
    pass "control: a licence file legal-info did not copy fails the build"
else fail "control: a missing licence file: $(tail -n1 "$t/out.log")"; fi
printf 'a BSD text\n' > "$L/licenses/ccc-3/doc/BSD"
run "$script" "$L" "$tree" "$list"; rm -f "$t/tg/usr/share/licenses/aaa/COPYING"
if out="$(judge "$t/tg" "$L/manifest.csv")"; then fail "control: the judge passed a target with a text removed"
else pass "control: a text removed from the output, the judge sees it ($(head -n1 <<<"$out" | sed 's/^ *//'))"; fi
grep -v '^entry | libatrac9 ' "$list" > "$t/list-cut"
if ! run "$script" "$L" "$tree" "$t/list-cut" && grep -q 'system/libs/libatrac9/ ships in the image, but no entry libatrac9' "$t/out.log"; then
    pass "control: Ariel's LibAtrac9 entry removed fails the build"
else fail "control: an Ariel entry removed: $(tail -n1 "$t/out.log")"; fi
mkdir -p "$t/tree2"; for x in LICENSE system shell; do ln -s "$tree/$x" "$t/tree2/$x"; done
{ cat "$tree/THIRD-PARTY.md"; echo '| `system/libs/new_table.h` | a new table | somewhere | BSD-2-Clause |'; } > "$t/tree2/THIRD-PARTY.md"
if ! run "$script" "$L" "$t/tree2" "$list" && grep -q 'row `system/libs/new_table.h` has no "row" line' "$t/out.log"; then
    pass "control: a THIRD-PARTY.md row with no decision fails the build"
else fail "control: an undecided row: $(tail -n1 "$t/out.log")"; fi
mkdir -p "$t/empty"
if ! run "$script" "$t/empty" "$tree" "$list" && grep -q 'no .*manifest.csv' "$t/out.log"; then pass "control: no legal-info fails the build"
else fail "control: no legal-info: $(tail -n1 "$t/out.log")"; fi
{ cat "$list"; echo 'row | system/libs/gone_table.h | - | a row THIRD-PARTY.md no longer has'; } > "$t/list-stale"
if ! run "$script" "$L" "$tree" "$t/list-stale" && grep -q 'row `system/libs/gone_table.h` matches no THIRD-PARTY.md row' "$t/out.log"; then
    pass "control: a stale row line (its THIRD-PARTY.md row gone) fails the build"
else fail "control: a stale row line: $(tail -n1 "$t/out.log")"; fi
sed 's/^entry | kyty |/entry | aaa |/; s/^\(row | system\/libs\/agc_regdefs.c |\) kyty/\1 aaa/' "$list" > "$t/list-clash"
if cmp -s "$list" "$t/list-clash"; then fail "control: the id clash mutation did not apply"
elif ! run "$script" "$L" "$tree" "$t/list-clash" && grep -q 'package aaa has the name of Ariel.s entry aaa' "$t/out.log"; then
    pass "control: an Ariel id equal to a manifest package's name fails the build"
else fail "control: an id clash: $(tail -n1 "$t/out.log")"; fi
# The order judge: Ariel not first, and two of Ariel's entries swapped, each must be seen.
run "$script" "$L" "$tree" "$list"
pr="$t/tg$P"; cp "$pr" "$t/projects.good"
{ sed -n 2p "$t/projects.good"; sed -n 1p "$t/projects.good"; tail -n +3 "$t/projects.good"; } > "$pr"
o1="$(judge "$t/tg" "$L/manifest.csv")" && o1=""
{ sed -n 1p "$t/projects.good"; sed -n 3p "$t/projects.good"; sed -n 2p "$t/projects.good"; tail -n +4 "$t/projects.good"; } > "$pr"
o2="$(judge "$t/tg" "$L/manifest.csv")" && o2=""
if grep -q 'the first entry is not Ariel' <<<"$o1" && grep -q "Ariel's entries are not first, in the list's order" <<<"$o2" \
   && ! grep -q 'not Ariel' <<<"$o2"; then
    pass "control: Ariel moved to line 2, and LibAtrac9 and vgmstream swapped, the order judge sees each"
else fail "control: the order judge: '$o1' / '$o2'"; fi
sed 's/then ln -f "\${first_of\[\$h\]}" "\$p"; else/then :; else/' "$script" > "$t/mutant.sh"
if cmp -s "$script" "$t/mutant.sh"; then fail "control: the link mutation did not apply"
elif run "$t/mutant.sh" "$L" "$tree" "$list" && ! links "$t/tg" \
     && [ "$(du -sb "$t/tg/usr/share/licenses" | cut -f1)" = "$(du -sbl "$t/tg/usr/share/licenses" | cut -f1)" ]; then
    pass "control: the script without its links stores every text ($(du -sb "$t/tg/usr/share/licenses" | cut -f1) bytes, no link), 3 sees it"
else fail "control: the script without its links still linked or failed"; fi

# ---- Part 2: the image's target tree ----
if [ -n "$br_out" ]; then
    tg="$br_out/target"; man="$br_out/legal-info/manifest.csv"
    if [ ! -r "$tg$P" ] || [ ! -r "$man" ]; then fail "image: no $P or no legal-info in $br_out"
    else
        if out="$(judge "$tg" "$man")"; then
            pass "image: $(grep -c '' "$tg$P") entries, $(($(grep -c '' "$man") - 1)) target packages of the manifest each with a readable text, Ariel first"
        else fail "image: $out"; fi
        if links "$tg"; then
            pass "image: identical texts linked: $(du -sb "$tg/usr/share/licenses" | cut -f1) bytes in /usr/share/licenses, $(du -sbl "$tg/usr/share/licenses" | cut -f1) without the links"
        else fail "image: no linked texts"; fi
        [ "$tg/usr/share/licenses/noto-sans/OFL.txt" -ef "$tg/system/ariel/shell/font/OFL.txt" ] \
            && pass "image: the Noto Sans entry is the launcher's OFL.txt" || fail "image: the Noto Sans entry is not the launcher's OFL.txt"
        rm -rf "$t/img"; mkdir -p "$t/img/usr/share/arielos"
        cp -a "$tg/usr/share/licenses" "$t/img/usr/share/"; cp -a "$tg/usr/share/arielos/about" "$t/img/usr/share/arielos/"
        rm -f "$t/img/usr/share/licenses/busybox/"*
        if judge "$t/img" "$man" > /dev/null; then fail "image control: the judge passed with busybox's text removed"
        else pass "image control: busybox's text removed from a copy, the judge sees it"; fi
    fi
fi
echo "about-licences-test: $n checks, $bad failure(s)"
[ "$bad" -eq 0 ]
