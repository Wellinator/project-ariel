#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# What a release needs beside `os/build.sh build`; run by .github/workflows/release.yml and, the
# same, by hand (docs/RELEASE.md). Publishes nothing.
#
#   os/release.sh check TAG   the tag against the tree: its form, etc/arielos-version, the commit on
#                             main or release/<x.y>. Prints kind=, version=, title= (for $GITHUB_OUTPUT)
#   os/release.sh sources     os/out/arielos-<version>-gpl-sources.tar from the build just made; the
#                             tree must be clean, with no untracked file
#   os/release.sh manifest TAG   os/out/arielos-update.txt, the manifest the console's updater reads,
#                             from the system file just built (its format: above cmd_manifest)
#   os/release.sh notes TAG   the release's text (Markdown): for v<version>, the tag's own message
#                             first; then the commit, the files and the image's SHA-256
#
# TAG v<version> must equal etc/arielos-version and be annotated (docs/DECISIONS.md 2026-12-20);
# daily-YYYY-MM-DD needs "<next>-dev" there. Controls: os/release-test.sh.
set -euo pipefail
export MSYS_NO_PATHCONV=1   # Git Bash on Windows: keep container paths as written
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && { pwd -W 2>/dev/null || pwd; })"
root="${here%/os}"
g() { git -C "$root" "$@"; }
die() { echo "release: $*" >&2; exit 1; }
version="$(cat "$here/br2-external/board/arielos/rootfs-overlay/etc/arielos-version")"

num='(0|[1-9][0-9]*)'
v_re="^v${num}[.]${num}[.]${num}\$"
dev_re="^${num}[.]${num}[.]${num}-dev\$"
daily_re='^daily-([0-9]{4}-[0-9]{2}-[0-9]{2})$'

cmd_check() {
    local tag="$1" kind title day commit ref ok=0
    if [[ "$tag" =~ $v_re ]]; then
        kind=release title="ArielOS $version"
        [ "$tag" = "v$version" ] || die "the tag $tag and etc/arielos-version ($version) disagree"
    elif [[ "$tag" =~ $daily_re ]]; then
        day="${BASH_REMATCH[1]}"
        [ "$(date -d "$day" +%F 2>/dev/null)" = "$day" ] || die "$tag: no such date"
        kind=daily title="Daily Build $day"
        [[ "$version" =~ $dev_re ]] || die "$tag: a daily build needs <next>-dev in etc/arielos-version, not $version"
    else
        die "not a release tag (v<x.y.z> or daily-YYYY-MM-DD)"
    fi
    commit="$(g rev-parse -q --verify "refs/tags/$tag^{commit}")" || die "no tag $tag in this repository"
    [ "$commit" = "$(g rev-parse HEAD)" ] || die "the tree is not at $tag"
    [ "$kind" = daily ] || [ "$(g cat-file -t "refs/tags/$tag")" = tag ] || die "$tag must be an annotated tag (git tag -a)"
    while read -r ref; do
        [[ "$ref" =~ ^refs/remotes/origin/(main|release/[0-9]+[.][0-9]+)$ ]] || continue
        if g merge-base --is-ancestor "$commit" "$ref"; then ok=1; break; fi
    done < <(g for-each-ref --format='%(refname)' refs/remotes/origin/)
    [ "$ok" = 1 ] || die "$tag is not on origin's main or a release/<x.y> branch"
    echo "kind=$kind"
    echo "version=$version"
    echo "title=$title"
}

cmd_sources() {
    local out="$here/out" built now image vol dirt
    # `git describe --dirty` does not see untracked files, and os/build.sh copies them into the image.
    dirt="$(g status --porcelain --untracked-files=normal)" || die "git status failed"
    [ -z "$dirt" ] || die "the tree is not clean, so the sources would not be the image's: build a release in a fresh clone
$(head -5 <<<"$dirt")"
    built="$(cat "$out/arielos-$version.commit" 2>/dev/null)" || die "no os/out/arielos-$version.commit: run os/build.sh build first"
    now="$(g describe --always --dirty)"
    [ "$built" = "$now" ] || die "the image in os/out is $built, the tree is $now"
    image="ariel-os-builder:$(sed -n 's/^ARG BR_VERSION=//p' "$here/docker/Dockerfile")"
    vol="$(bash "$here/build.sh" volume-name)"
    g archive --format=tar.gz --prefix=ariel/ -o "$out/ariel-tree.tar.gz" HEAD
    docker run --rm -v "$vol:/build:ro" -v "$here:/work/os:ro" -v "$out:/work/out" "$image" \
        bash /work/os/image/gpl-sources.sh /build/arielos/legal-info /opt/buildroot \
        /work/out/ariel-tree.tar.gz "/work/out/arielos-$version-gpl-sources.tar"
    rm -f "$out/ariel-tree.tar.gz"
}

# The update manifest (sdk/PROPOSAL-system-update.md, points 1, 2 and 6). ASCII text, a line each,
# "<key> <value>": one space between them, a line feed after each, the last one too.
#   arielos-update 1    always the first line: the format and its number
#   version             x.y.z, or x.y.z-dev in a daily build: etc/arielos-version
#   tag                 the release that holds the file: v<version> or daily-YYYY-MM-DD
#   commit              the whole hash, 40 hexadecimal digits (small letters)
#   file                the system file's name in that release, always arielos-<version>.efi
#   size                its bytes, decimal, no leading zero
#   sha256              its SHA-256, 64 hexadecimal digits (small letters)
#   data-version        the layout of the user's data it works with, decimal, no leading zero
#   min-version         x.y.z: the lowest version that can update to it
# The keys after the first line come in any order. size is at most 2147483647 (a release's file is
# under 2 GiB, docs/RELEASE.md), data-version and each part of a version at most 65535. Versions are
# compared by x, then y, then z, as numbers; x.y.z-dev comes before x.y.z (Semantic Versioning 2.0.0,
# item 11) and after every lower x.y.z.
# A reader refuses the whole manifest when it is over 4096 bytes; when its first line is another
# format or number; when a key above is missing or there twice; when a value has another form than the
# one above; when a line has no key, no value or no line feed; and when a byte is not a line feed or
# printable ASCII (0x20 to 0x7e), so a carriage return, a tab and a zero byte are refused. A key it does
# not know is ignored, spaces in its value included: a later release may add one. A change an old reader must not accept takes a new
# number in the first line.
data_version=1
min_version=0.1.0

cmd_manifest() {
    local tag="$1" out="$here/out" efi="arielos-$version.efi" txt built now size sha want
    txt="$out/arielos-update.txt"
    rm -f "$txt"   # its name is every version's: a refusal must not leave an older build's
    cmd_check "$tag" > /dev/null
    [ -s "$out/$efi" ] || die "no os/out/$efi: run os/build.sh build first"
    built="$(cat "$out/arielos-$version.commit" 2>/dev/null)" || die "no os/out/arielos-$version.commit: run os/build.sh build first"
    now="$(g describe --always)"   # no --dirty: a system built from a changed tree is no commit's
    [ "$built" = "$now" ] || die "the system file in os/out is $built, the tree's commit is $now"
    # An EFI program is a PE file, which starts with MZ (Microsoft's "PE Format", "MS-DOS Stub").
    [ "$(head -c 2 "$out/$efi" | od -An -tx1 | tr -d ' \n')" = 4d5a ] || die "os/out/$efi is not an EFI program (no MZ at its start)"
    size="$(stat -c %s "$out/$efi")"
    sha="$(sha256sum < "$out/$efi" | cut -d' ' -f1)"
    want="$(cut -d' ' -f1 "$out/$efi.sha256" 2>/dev/null)" || die "no os/out/$efi.sha256: run os/build.sh build first"
    [ "$sha" = "$want" ] || die "os/out/$efi has the SHA-256 $sha, its .sha256 file says $want"
    cat > "$txt.tmp" <<T
arielos-update 1
version $version
tag $tag
commit $(g rev-parse HEAD)
file $efi
size $size
sha256 $sha
data-version $data_version
min-version $min_version
T
    mv "$txt.tmp" "$txt"
    cat "$txt"
}

cmd_notes() {
    local tag="$1" img="arielos-$version.img.xz" sha
    sha="$(cut -d' ' -f1 "$here/out/$img.sha256")"
    if [[ "$tag" =~ $v_re ]]; then
        g for-each-ref --format='%(contents:subject)%0a%0a%(contents:body)' "refs/tags/$tag"
    else
        echo "A build of the current development tree, for testing."
    fi
    cat <<T

**Commit** \`$(g rev-parse HEAD)\`

| File | What |
|---|---|
| \`$img\` | the system: write it to a USB drive with Rufus or balenaEtcher (everything on the drive is erased) |
| \`$img.sha256\` | its SHA-256 |
| \`arielos-$version.efi\` | the system alone, which a console that already runs ArielOS downloads to update itself; not needed for a new USB drive |
| \`arielos-update.txt\` | what a console reads to know that this version exists and to check its download; it also holds the SHA-256 an update by hand asks for |
| \`arielos-$version-gpl-sources.tar\` | the source and licence texts of the GPL and other packages in the image; not needed to use it |

SHA-256 of the image: \`$sha\`

No games, keys or firmware of any console are included.
T
}

case "${1:-}" in
    check) [ $# = 2 ] || die "usage: check TAG"; cmd_check "$2" ;;
    sources) cmd_sources ;;
    manifest) [ $# = 2 ] || die "usage: manifest TAG"; cmd_manifest "$2" ;;
    notes) [ $# = 2 ] || die "usage: notes TAG"; cmd_notes "$2" ;;
    *) sed -n '3,16p' "$0"; exit 2 ;;
esac
