#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# patch-state.sh: does the kernel build tree carry the patch set of os/br2-external/patches/linux?
#
#   patch-state.sh list        PATCHDIR                    the patches Buildroot applies, in order
#   patch-state.sh fingerprint VERSION PATCHDIR            sha256 of the version and every patch
#   patch-state.sh decide      LINUXDIR VERSION PATCHDIR   "clean ..." or "keep ...", one line
#   patch-state.sh check-applied LINUXDIR PATCHDIR         the tree's .applied_patches_list names
#                                                          exactly the patches, in order
#   patch-state.sh record      LINUXDIR VERSION PATCHDIR [FP]  check-applied, then write the
#                                                          fingerprint (refused unless it is FP,
#                                                          the one taken before the build)
#
# Buildroot patches a package only when it extracts it (package/pkg-generic.mk, .stamp_patched):
# a tree extracted before the patch set changed keeps the old sources and Buildroot never notices.
# os/build.sh runs `decide` before every kernel build and `linux-dirclean` on "clean"; after the
# build, `record` stores the fingerprint in LINUXDIR/.ariel-patches.sha256. Its controls are in
# os/kernel/patch-state-test.sh (os/build.sh selftest, 20).
#
# The selection is Buildroot 2025.02's for BR2_GLOBAL_PATCH_DIR: package/pkg-generic.mk line 240
# runs `apply-patches.sh $(@D) $(dir) \*.patch` on each of pkg-patches-dirs (package/pkg-utils.mk
# lines 163-170: <dir>/linux, or <dir>/linux/<version> when that exists), and
# support/scripts/apply-patches.sh lists `ls -d $patches` (line 144) under LC_COLLATE=C (line 52),
# a `series` file replacing the list (line 133), a directory scanned again (line 145). The last
# two, and a version folder, are refused here: the image uses none of them, and the fingerprint
# would not see them.
set -euo pipefail
shopt -s inherit_errexit
export LC_ALL=C

fp_file=.ariel-patches.sha256

die() { echo "patch-state: $*" >&2; exit 2; }

list_patches() {   # PATCHDIR [VERSION]
    local dir="$1" ver="${2:-}" f
    [ -d "$dir" ] || die "no patch directory $dir"
    [ ! -e "$dir/series" ] || die "$dir/series: a series file is not supported"
    [ -z "$ver" ] || [ ! -e "$dir/$ver" ] || die "$dir/$ver: a version folder is not supported"
    for f in "$dir"/*.patch; do
        [ -e "$f" ] || continue
        [ -f "$f" ] || die "$f: not a regular file"
        printf '%s\n' "${f##*/}"
    done
}

fingerprint() {    # VERSION PATCHDIR
    local ver="$1" dir="$2" f names h
    names="$(list_patches "$dir" "$ver")" || exit 2
    {
        printf 'linux %s\n' "$ver"
        while IFS= read -r f; do
            [ -n "$f" ] || continue
            # A separate assignment: an unreadable patch stops here (as an argument of printf
            # the substitution's failure would be lost).
            h="$(sha256sum < "$dir/$f" | cut -d' ' -f1)" || exit 2
            printf '%s %s\n' "$h" "$f"
        done <<<"$names"
    } | sha256sum | cut -d' ' -f1
}

decide() {         # LINUXDIR VERSION PATCHDIR
    local ldir="$1" ver="$2" dir="$3" want have
    want="$(fingerprint "$ver" "$dir")" || exit 2
    if [ ! -d "$ldir" ]; then
        echo "keep: no tree yet at $ldir, the build extracts and patches it"
    elif [ ! -f "$ldir/$fp_file" ]; then
        echo "clean: the tree $ldir has no $fp_file (patched before the check existed), linux-dirclean"
    elif have="$(cat "$ldir/$fp_file")"; [ "$have" != "$want" ]; then
        echo "clean: the kernel's patch set changed (tree ${have:0:12}, patches ${want:0:12}), linux-dirclean"
    else
        echo "keep: the tree carries the patch set ${want:0:12}"
    fi
}

check_applied() {  # LINUXDIR PATCHDIR
    local ldir="$1" dir="$2" want have
    [ -f "$ldir/.applied_patches_list" ] || { echo "patch-state: FAIL no $ldir/.applied_patches_list"; return 1; }
    want="$(list_patches "$dir")" || exit 2
    # apply-patches.sh line 118 appends "${path}/${patch}" for each patch, in the order applied.
    have="$(sed 's|.*/||' "$ldir/.applied_patches_list")"
    if [ "$have" != "$want" ]; then
        echo "patch-state: FAIL $ldir/.applied_patches_list does not name exactly the patches of $dir"
        diff <(grep . <<<"$want") <(grep . <<<"$have") | sed -n 's/^</  not applied:/p; s/^>/  not in the patch dir:/p' || true
        return 1
    fi
    echo "patch-state: $(grep -c . <<<"$want" || true) patch(es) applied, as in $dir"
}

record() {         # LINUXDIR VERSION PATCHDIR [FINGERPRINT]
    # FINGERPRINT: the patch dir's, taken before the build (os/build.sh). The patch dir is a live
    # bind mount: a patch edited during the build would otherwise be recorded over a tree patched
    # with its old content (the names, all check_applied sees, unchanged).
    local ldir="$1" ver="$2" dir="$3" before="${4:-}" now
    check_applied "$ldir" "$dir" || return 1
    now="$(fingerprint "$ver" "$dir")" || exit 2
    if [ -n "$before" ] && [ "$before" != "$now" ]; then
        echo "patch-state: FAIL the patch set changed during the build (${before:0:12} -> ${now:0:12}); no fingerprint written, the next build cleans the tree"
        return 1
    fi
    printf '%s\n' "$now" > "$ldir/$fp_file.tmp"
    mv "$ldir/$fp_file.tmp" "$ldir/$fp_file"
}

case "${1:-}" in
    list)          [ "$#" -eq 2 ] || die "usage: list PATCHDIR"; list_patches "$2" ;;
    fingerprint)   [ "$#" -eq 3 ] || die "usage: fingerprint VERSION PATCHDIR"; fingerprint "$2" "$3" ;;
    decide)        [ "$#" -eq 4 ] || die "usage: decide LINUXDIR VERSION PATCHDIR"; decide "$2" "$3" "$4" ;;
    check-applied) [ "$#" -eq 3 ] || die "usage: check-applied LINUXDIR PATCHDIR"; check_applied "$2" "$3" ;;
    record)        [ "$#" -eq 4 ] || [ "$#" -eq 5 ] || die "usage: record LINUXDIR VERSION PATCHDIR [FINGERPRINT]"; record "${@:2}" ;;
    *) sed -n '3,13p' "$0"; exit 2 ;;
esac
