#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# test-stamp.sh: may `os/build.sh test` be skipped? The QEMU boot test (qemu-test.sh) takes about
# 29 min under TCG (1747 s measured 2026-12-16); it is skipped only when the image in the build
# volume was built from exactly the inputs it exercises now and an image built from those same
# inputs passed it before.
#
#   test-stamp.sh inputs ROOT BUILDER_ID   the inputs' hash: every file the test exercises in the
#                                          worktree ROOT (list below; tracked and untracked files
#                                          git does not ignore, their bytes as on disk) and the
#                                          builder image's id (QEMU, OVMF, Buildroot); one line
#   test-stamp.sh decide STAMP CUR BUILT   "skip: ..." (exit 0) or "run: ..." (exit 1).
#                                          STAMP: the last PASS's inputs (empty when none); CUR:
#                                          the inputs' hash now; BUILT: the one os/build.sh build
#                                          recorded beside the image (empty for an image built
#                                          before the record existed, or by a failed build)
#   test-stamp.sh stamp BUILT              the stamp a PASS writes (nothing when BUILT is empty)
#
# The stamp holds the inputs, not the image's SHA256: the image is not byte-reproducible (the
# kernel's build time, the file systems' ids), so every rebuild changes it; an image rebuilt from
# the same inputs differs only there.
#
# What the test exercises (qemu-test.sh, read 2026-12-17): the image's boot path (kernel, its
# patches and fragment, the init and the bring-up, the overlay, the packages of the defconfig),
# the real launcher, ariel_copy and ariel_report (judgements 10, 13, 17, 18, 26; package ariel-launcher: shell/,
# tests/graphics, tests/perf, tests/compute, tools/fontc, tools/asb_pack.py, tools/texc's pattern,
# the system/libs headers and the system/libs sources shell/Makefile names), the SDK they link
# (sdk/), and the test's own files under os/ (qemu-test.sh, first-boot-check.py, disk-grown.py,
# nvme-disk.py...). So the list is: os/ (its README files excepted), sdk/, the launcher package's
# folders, and the builder image. Markdown files anywhere are excluded (no package reads one).
# pkg-mount-test.sh and image-install-test.sh build pkg-mount, pkg-check and packages from system/: those sources are in it too.
# ariel-run is run for its fonts alone (judgement 28, boot-fonts-test.sh: --check-fonts), beside the titles' option files:
# system/libs/font_files.c, system/title-options and what reads them, system/loader/option_file.c.
# Not in it, on purpose: the rest of system/ (no title runs in QEMU; ariel-run's bytes are judged by the selftest,
# checks 10-12j and 16), and tools/ariel.py: boot-fonts-test.sh uses it only when an older image is given by hand.
# Its controls are in os/image/test-stamp-test.sh (os/build.sh selftest, 22).
set -euo pipefail
shopt -s inherit_errexit
export LC_ALL=C

die() { echo "test-stamp: $*" >&2; exit 2; }

pathspecs() {      # ROOT: git pathspecs of the inputs
    local root="$1" c
    printf '%s\n' os ':(exclude)os/README' ':(exclude)os/README.md' sdk shell tests/graphics \
        tests/perf tests/compute tools/fontc tools/asb_pack.py tools/texc/tex_pattern.h \
        system/pkg_mount.c system/pkg_check.c ':(glob)system/libs/pkg_*.c' system/libs/kraken.c 'system/test_pkg_*' system/test_kraken.c \
        ':(glob)system/libs/*.h' system/libs/font_files.c system/loader/option_file.c system/title-options ':(exclude,glob)**/*.md'
    # The system/libs sources the launcher compiles in (shell/Makefile, e.g. PAD_CTL_SRC).
    if [ -f "$root/shell/Makefile" ]; then
        for c in $(grep -o '\.\./system/libs/[A-Za-z0-9_]*\.c' "$root/shell/Makefile" | sort -u || true); do
            printf '%s\n' "${c#../}"
        done
    fi
}

inputs() {         # ROOT BUILDER_ID
    local root="$1" builder="$2" specs list
    [ -n "$builder" ] || die "no builder id"
    git -C "$root" rev-parse --show-toplevel >/dev/null 2>&1 || die "$root is not a git worktree"
    mapfile -t specs < <(pathspecs "$root")
    list="$(git -C "$root" ls-files -z -co --exclude-standard -- "${specs[@]}" | tr '\0' '\n' | sort -u)"
    [ -n "$list" ] || die "no input files under $root"
    {
        printf 'builder %s\n' "$builder"
        # A tracked file deleted from the worktree drops out of the list (the hash changes).
        (cd "$root" && while IFS= read -r f; do if [ -f "$f" ]; then printf '%s\0' "$f"; fi; done <<<"$list" \
            | xargs -0 -r sha256sum)
    } | sha256sum | cut -d' ' -f1
}

decide() {         # STAMP CUR BUILT
    local stamp="$1" cur="$2" built="$3"
    [ -n "$cur" ] || die "decide: empty inputs hash"
    if [ -z "$built" ]; then
        echo "run: the image records no inputs (built before the record existed, or by a failed build)"; return 1
    elif [ "$built" != "$cur" ]; then
        echo "run: the tree changed since the image was built (inputs ${cur:0:12}, image built from ${built:0:12}; 'os/build.sh build' first to test this tree)"; return 1
    elif [ -z "$stamp" ]; then
        echo "run: no PASS recorded in this build volume"; return 1
    elif [ "$stamp" != "$cur" ]; then
        echo "run: the last PASS was of other inputs (${stamp:0:12}, now ${cur:0:12})"; return 1
    fi
    echo "skip: the last PASS was of these inputs (${cur:0:12}) and the image was built from them"
}

case "${1:-}" in
    inputs) [ "$#" -eq 3 ] || die "usage: inputs ROOT BUILDER_ID"; inputs "$2" "$3" ;;
    decide) [ "$#" -eq 4 ] || die "usage: decide STAMP CUR BUILT"; decide "$2" "$3" "$4" ;;
    stamp)  [ "$#" -eq 2 ] || die "usage: stamp BUILT"; [ -z "$2" ] || printf '%s\n' "$2" ;;
    *) sed -n '3,20p' "$0"; exit 2 ;;
esac
