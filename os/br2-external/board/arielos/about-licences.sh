#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The licence texts of the image and their list for Settings > System's About page
# (sdk/PROPOSAL-about-data.md, step 1: 1A, 2A, 3A, 4A). Run by post-build.sh with the target
# directory as $1, after os/build.sh has run Buildroot's `make legal-info` (BASE_DIR/legal-info).
#
#   /usr/share/licenses/<id>/<file>         each entry's text (mode 0644)
#   /usr/share/arielos/about/projects       the list, one line per entry, in order:
#                                           NAME <TAB> LICENCE <TAB> PATH   (PATH absolute in the image)
#
# The entries, in this order:
#   1. Ariel's own (about-ariel.list "entry" lines; Ariel itself first): the text is a file of the
#      repository, the packages' site (/work/tree in the builder), or the notice inside one.
#   2. Every TARGET package of legal-info/manifest.csv, in the manifest's order (host packages are
#      in host-manifest.csv and are not read: they are not in the image). NAME is the manifest's
#      package and version ("busybox 1.37.0", 3A), LICENCE its LICENSE column, <id> the package.
#      The texts are the package's LICENSE FILES as legal-info copied them
#      (licenses/<package>-<version>/<file>): one file is installed under its own name; several are
#      joined into LICENSES.txt, each after a line "==> <file> <==", in the manifest's order.
#      Packages without a source (Buildroot's own skeletons, Ariel's local packages ariel-init,
#      ariel-sdk, ariel-launcher, ariel-run) are not in the manifest (package/pkg-generic.mk,
#      "Packages without a source are assumed to be part of Buildroot"); Ariel's are entry 1.
# Identical texts are stored once (4A): a file equal to an earlier one, the launcher's
# /system/ariel/shell/font/OFL.txt included, becomes a hard link to it (the initramfs's newc cpio
# keeps hard links), so each entry keeps its own path.
#
# The build fails (exit 1) when: the manifest is missing or a row is not 7 quoted fields; a target
# package names no licence file or one legal-info did not copy; an Ariel source or its notice is
# missing; a THIRD-PARTY.md table row has no "row" line in about-ariel.list, a shipping row names
# no entry, or a "row" line matches no THIRD-PARTY.md row; an Ariel entry's id is a manifest
# package's name. The old texts and list are removed first (the target tree outlives a build).
# Its controls: os/image/about-licences-test.sh (selftest 26).
#
# Usage: about-licences.sh TARGET [LEGAL_INFO_DIR [TREE [LIST]]]
#   defaults: $BASE_DIR/legal-info, the tree beside os/ (/work/tree), about-ariel.list beside this file
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
target="${1:?usage: about-licences.sh TARGET [LEGAL_INFO_DIR [TREE [LIST]]]}"
legal="${2:-${BASE_DIR:-}/legal-info}"
tree="${3:-$here/../../../../tree}"
list="${4:-$here/about-ariel.list}"
lic=/usr/share/licenses
about=/usr/share/arielos/about
die() { echo "about-licences: $*" >&2; exit 1; }

rm -rf "$target$lic" "$target$about"
mkdir -p "$target$lic" "$target$about"
out="$target$about/projects.tmp"
: > "$out"

trim() { local s="$1"; s="${s#"${s%%[![:space:]]*}"}"; printf '%s' "${s%"${s##*[![:space:]]}"}"; }
add() {   # NAME LICENCE PATH: one line of the list; the path must be a readable file in the target
    [ -r "$target$3" ] && [ -s "$target$3" ] || die "$1: its text $3 is missing or empty"
    case "$1$2$3" in *$'\t'*|*$'\n'*) die "$1: a tab or newline in a field" ;; esac
    printf '%s\t%s\t%s\n' "$1" "$2" "$3" >> "$out"
}

# 1. Ariel's own entries, and the THIRD-PARTY.md decisions.
[ -r "$list" ] || die "no list $list"
declare -A entry_ids=()
declare -A row_decided=()
while IFS= read -r line || [ -n "$line" ]; do
    case "$(trim "$line")" in ''|'#'*) continue ;; esac
    IFS='|' read -r -a f <<< "$line"
    for i in "${!f[@]}"; do f[$i]="$(trim "${f[$i]}")"; done
    case "${f[0]}" in
    entry)
        id="${f[1]:-}"; name="${f[2]:-}"; licence="${f[3]:-}"; src="${f[4]:-}"; first="${f[5]:-}"
        [[ "$id" =~ ^[a-z0-9][a-z0-9.+-]*$ ]] && [ -n "$name" ] && [ -n "$licence" ] && [ -n "$src" ] \
            || die "a malformed entry line: $line"
        [ -z "${entry_ids[$id]:-}" ] || die "entry $id twice"
        [ -r "$tree/$src" ] || die "$name: $src is not in the tree ($tree)"
        dest="$lic/$id/${src##*/}"
        mkdir -p "$target$lic/$id"
        if [ -z "$first" ]; then
            cp "$tree/$src" "$target$dest"
        else
            # the notice: from the line holding FIRST to the end of its comment, prefix removed
            dest="$lic/$id/NOTICE.txt"
            awk -v first="$first" '
                !on && index($0, first) { on = 1 }
                on { end = index($0, "*/"); l = $0; if (end) l = substr(l, 1, end - 1)
                     sub(/^[ \t]*\/?\*+ ?/, "", l); sub(/[ \t]+$/, "", l); if (!end || l != "") print l; if (end) exit }
            ' "$tree/$src" > "$target$dest"
            grep -qF "$first" "$target$dest" || die "$name: '$first' not found in $src"
        fi
        chmod 0644 "$target$dest"
        add "$name" "$licence" "$dest"
        entry_ids[$id]=1
        ;;
    row)
        key="${f[1]:-}"; id="${f[2]:-}"
        [ -n "$key" ] && [ -n "$id" ] || die "a malformed row line: $line"
        if [ "$id" = - ]; then [ -n "${f[3]:-}" ] || die "row $key: not shipped, but no reason given"
        else [ -n "${entry_ids[$id]:-}" ] || die "row $key ships in the image, but no entry $id precedes it"; fi
        row_decided[$key]="$id"
        ;;
    *) die "an unknown line: $line" ;;
    esac
done < "$list"
[ "$(head -n1 "$out" | cut -f1)" = Ariel ] || die "the first entry is not Ariel"

# The THIRD-PARTY.md check: every table row (a line starting "| `") has its decision. The row's key
# is the first `...` of its first cell.
tp="$tree/THIRD-PARTY.md"
[ -r "$tp" ] || die "no $tp"
nrows=0
declare -A row_seen=()
while IFS= read -r line; do
    key="${line#*\`}"; key="${key%%\`*}"
    nrows=$((nrows+1))
    [ -n "${row_decided[$key]+x}" ] || die "THIRD-PARTY.md row \`$key\` has no \"row\" line in ${list##*/} (does it ship in the image?)"
    row_seen[$key]=1
done < <(grep '^| `' "$tp")
[ "$nrows" -gt 0 ] || die "no table rows read from $tp"
# A "row" line whose THIRD-PARTY.md row is gone (renamed, removed) is stale: its decision no longer
# speaks for any row.
for key in "${!row_decided[@]}"; do
    [ -n "${row_seen[$key]:-}" ] || die "${list##*/}: row \`$key\` matches no THIRD-PARTY.md row (stale decision)"
done

# 2. The Buildroot target packages.
man="$legal/manifest.csv"
[ -r "$man" ] || die "no $man: run 'make legal-info' first (os/build.sh build does)"
n=0
while IFS= read -r line || [ -n "$line" ]; do
    n=$((n+1)); [ "$n" = 1 ] && continue          # the header
    line="${line%$'\r'}"
    case "$line" in \"*\") ;; *) die "manifest line $n is not quoted fields: $line" ;; esac
    body="${line#\"}"; body="${body%\"}"
    f=(); while :; do
        case "$body" in *'","'*) f+=("${body%%'","'*}"); body="${body#*'","'}" ;; *) f+=("$body"); break ;; esac
    done
    [ "${#f[@]}" = 7 ] || die "manifest line $n has ${#f[@]} fields, not 7: $line"
    pkg="${f[0]}"; ver="${f[1]}"; licence="${f[2]}"; files="${f[3]}"
    [[ "$pkg" =~ ^[a-z0-9][a-z0-9._+-]*$ ]] || die "manifest line $n: package name '$pkg'"
    # Ariel's entries and the packages share /usr/share/licenses/<id>/: one name, one owner.
    [ -z "${entry_ids[$pkg]:-}" ] || die "package $pkg has the name of Ariel's entry $pkg (both in $lic/$pkg/): rename the entry in ${list##*/}"
    src="$legal/licenses/$pkg-$ver"
    read -r -a fl <<< "$files"
    [ "${#fl[@]}" -gt 0 ] || die "$pkg $ver: the manifest names no licence file"
    for x in "${fl[@]}"; do [ -r "$src/$x" ] || die "$pkg $ver: $x is not in $src"; done
    mkdir -p "$target$lic/$pkg"
    if [ "${#fl[@]}" = 1 ]; then
        dest="$lic/$pkg/${fl[0]##*/}"
        cp "$src/${fl[0]}" "$target$dest"
    else
        dest="$lic/$pkg/LICENSES.txt"
        for x in "${fl[@]}"; do printf '==> %s <==\n' "$x"; cat "$src/$x"; printf '\n'; done > "$target$dest"
    fi
    chmod 0644 "$target$dest"
    add "$pkg${ver:+ $ver}" "$licence" "$dest"
done < "$man"

# 3. Identical texts stored once: each file equal to an earlier one (path order) becomes a link.
declare -A first_of=()
while IFS= read -r p; do
    h="$(sha256sum "$p" | cut -d' ' -f1)"
    if [ -n "${first_of[$h]:-}" ]; then ln -f "${first_of[$h]}" "$p"; else first_of[$h]="$p"; fi
done < <({ f="$target/system/ariel/shell/font/OFL.txt"; [ -f "$f" ] && echo "$f"; find "$target$lic" -type f | LC_ALL=C sort; })

chmod 0644 "$out"
mv "$out" "$target$about/projects"
# The text bytes these two folders add: each file's size once per inode (a hard link adds no data;
# a link to the launcher's OFL.txt, in the image before, adds none either), and every file counted
# as if there were no links. Directories and the cpio headers are not counted.
ofl="$target/system/ariel/shell/font/OFL.txt"
ofl_ino="$( [ -f "$ofl" ] && stat -c %i "$ofl" || echo none)"
added="$(find "$target$lic" "$target$about" -type f -printf '%i %s\n' | sort -u \
    | awk -v o="$ofl_ino" '$1 != o {s+=$2} END {print s+0}')"
all="$(find "$target$lic" "$target$about" -type f -printf '%s\n' | awk '{s+=$1} END {print s+0}')"
echo "about-licences: $(wc -l < "$target$about/projects") entries (${#entry_ids[@]} Ariel's, $((n-1)) packages), $added bytes of text added ($all without the links), THIRD-PARTY.md: $nrows rows decided"
