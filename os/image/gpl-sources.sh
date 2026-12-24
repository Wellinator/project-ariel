#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The GPL corresponding source of an image release, as one tar (THIRD-PARTY.md, "The system image"):
# Buildroot's legal-info (the archives, the patches, the licence texts, the manifests), Buildroot
# itself (its README says it is not saved there) and Ariel's tree, which holds the configuration,
# the kernel fragment, the patches and the scripts that build the image.
#
#   gpl-sources.sh LEGAL_INFO BUILDROOT TREE_TAR_GZ OUT_TAR
#
# Run in the builder by `os/release.sh sources`. Fails, leaving no OUT_TAR, when a file of legal-info
# does not match its legal-info.sha256, when a GPL / LGPL / AGPL target package of manifest.csv has no
# source archive, or when the tar reaches 2 GiB (GitHub: "Each file included in a release must be
# under 2 GiB", docs.github.com, "About releases"). Controls: os/release-test.sh.
set -euo pipefail
legal="$1" buildroot="$2" tree="$3" out="$4"
limit="${ARIEL_ASSET_LIMIT:-2147483648}"   # the control lowers it
die() { echo "gpl-sources: $*" >&2; exit 1; }

[ -s "$legal/manifest.csv" ] && [ -s "$legal/legal-info.sha256" ] || die "no legal-info in $legal (os/build.sh build makes it)"
[ -f "$buildroot/Makefile" ] || die "no Buildroot tree in $buildroot"
[ -s "$tree" ] || die "no archive of Ariel's tree ($tree)"
(cd "$legal" && sha256sum --quiet -c legal-info.sha256) || die "legal-info does not match its own legal-info.sha256"

# manifest.csv: every field quoted; 1 package, 2 version, 3 licence, 5 source archive, which is in
# sources/<package>-<version>/.
n=0
while IFS='|' read -r pkg ver archive; do
    [ -s "$legal/sources/$pkg-$ver/$archive" ] || die "$pkg $ver is GPL and its source is not in legal-info ($archive)"
    n=$((n + 1))
done < <(awk -F'","' -v OFS='|' 'NR > 1 && $3 ~ /GPL/ { sub(/^"/, "", $1); print $1, $2, $5 }' "$legal/manifest.csv")
[ "$n" -gt 0 ] || die "manifest.csv names no GPL package"

work="$(mktemp -d)"
trap 'rm -rf "$work"; rm -f "$out.tmp"' EXIT
cat > "$work/README-SOURCES.txt" <<'T'
The corresponding source and licence texts of the ArielOS image published beside this file.

legal-info/       made by Buildroot's "make legal-info" from the same build as the image: each
                  package's source archive with the patches applied (sources/, host-sources/), the
                  licence texts (licenses/, host-licenses/), the manifests and Buildroot's .config
buildroot.tar.gz  the Buildroot tree that built it
ariel.tar.gz      Ariel's repository at the image's commit: os/ holds the image's configuration, the
                  kernel's settings and patches, and the scripts (os/README/build.md)

To build the image again (it needs Docker and git). The scripts take the list of files and the
commit's name from git, which the archive does not carry, so the tree is made a repository first. The
build runs as user id 1000 and writes to os/out, which is opened to it:

    tar -xzf ariel.tar.gz && cd ariel
    git init && git add -Af && git -c user.name=source -c user.email=source@localhost commit -q -m source
    mkdir -p os/out && chmod 0777 os/out
    os/build.sh image && os/build.sh build
T
tar -czf "$work/buildroot.tar.gz" -C "$(dirname "$buildroot")" "$(basename "$buildroot")"
cp "$tree" "$work/ariel.tar.gz"
# Not compressed again: nearly all of it is archives already.
tar -cf "$out.tmp" -C "$work" README-SOURCES.txt buildroot.tar.gz ariel.tar.gz \
    -C "$(dirname "$legal")" "$(basename "$legal")"
size="$(stat -c %s "$out.tmp")"
[ "$size" -lt "$limit" ] || die "$size bytes: a release's file must be under $limit"
mv "$out.tmp" "$out"
echo "gpl-sources: $(basename "$out"), $size bytes, $n GPL packages with their source"
