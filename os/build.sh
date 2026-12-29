#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# ArielOS build wrapper (sdk/PROPOSAL-system-image.md, 1A). Needs only Docker.
#
#   os/build.sh image      build the builder container (Buildroot checked by its SHA256)
#   os/build.sh selftest   the builder's checks, each with its control (see below)
#   os/build.sh kernel     configure Buildroot (arielos_defconfig), build the toolchain, the kernel
#                          (its fragment checked after configure) and the amdgpu firmware
#   os/build.sh build      the whole image: the kernel with the user space built in (Ariel's init,
#                          busybox, dropbear, e2fsprogs, util-linux) and the disk image by genimage,
#                          compressed with xz, with its .sha256, into os/out/; the image carries
#                          the tree's commit (/etc/arielos-commit), also in os/out/arielos-<v>.commit
#   os/build.sh test       boot copies of the image in QEMU + OVMF: the init's markers, the data
#                          partition grown, SSH by key, a second boot; and the controls. Skipped
#                          when the image was built from the inputs of the last PASS
#                          (os/image/test-stamp.sh); `test --force` always runs it
#   os/build.sh test-update OLD.img.xz   boot the image's two systems in QEMU: OLD (the published
#                          0.1.0, only read) updated to this build and moved to the new layout, a good
#                          update, bad ones and the way back, and an update made in the launcher's screen
#                          (os/image/update-boot-test.sh); two QEMUs at a time (os/image/update-lanes.sh);
#                          logs in os/out/update-boot-test/<group>/
#   os/build.sh hot        only ariel-run (its NID names, the titles' option files) by the image's recipe, into
#                          os/out/hot/, for `ariel hot` (a swap on the running board, no image)
#   os/build.sh hot-launcher   only the launcher's program by the image's recipe, into
#                          os/out/hot/launcher/, for `ariel hot --launcher`
#   os/build.sh shell      a shell in the builder, the volumes mounted, os/ and sdk/ read only at
#                          /work/os and /work/sdk, shell/ tests/graphics/ tests/perf/
#                          tests/compute/ system/ tools/ at /work/tree
#   os/build.sh volume-name [DIR]   the build volume of the worktree holding DIR (default this one)
#   (every command but image and volume-name takes the one-build lock, below)
#
# The build tree, the download cache and the compiler cache live in named Docker volumes, never on
# the host's file system (NTFS is slow and breaks Buildroot's symlinks): the build tree in one
# volume per worktree (ariel-os-build for main, ariel-os-build-<branch> for another; below), the
# downloads in ariel-os-dl and ccache's files in ariel-os-ccache, both shared by every worktree.
# No command here writes a disk or a device: the only output is a file in os/out/.
set -euo pipefail
export MSYS_NO_PATHCONV=1   # Git Bash on Windows: keep container paths as written

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# The host path as Docker wants it: on Git Bash the Windows form (D:/...), elsewhere as it is.
host_here="$(cd "$here" && { pwd -W 2>/dev/null || pwd; })"
br_version="$(sed -n 's/^ARG BR_VERSION=//p' "$here/docker/Dockerfile")"
image="ariel-os-builder:${br_version}"
# The tree's sdk/ beside os/, read only too: the package ariel-sdk builds libariel.a from it.
# shell/, tests/graphics/, tests/perf/, tests/compute/ (the WGP health test the bring-up runs,
# sdk/PROPOSAL-cu-map-boot.md "Step 3 as built" point 4), system/ (ariel-run's source; system/libs/
# holds the headers the launcher includes) and tools/ under /work/tree at the same paths, read only:
# the source of the packages ariel-launcher and ariel-run (only these six folders: the tree's
# private/ and captures/ never reach the builder).
host_dir() { (cd "$here/../$1" && { pwd -W 2>/dev/null || pwd; }); }
host_sdk="$(host_dir sdk)"

# One build volume per worktree (2026-12-17). The worktrees' kernel patch sets differ (main
# 0001-0006, power 0001-0005, title-d 0001-0003 that day), and one shared volume cleaned and rebuilt
# the kernel (~600 s) at every switch. main keeps ariel-os-build; another branch gets
# ariel-os-build-<branch> (lower case, other characters "-"); the batch branches board/<date> share
# ariel-os-build-board (one batch at a time, and a new volume per batch would build the toolchain
# again); a detached worktree is named by its folder. ARIEL_OS_BUILD_VOLUME overrides the name.
# The containers carry the same suffix. The first build in a new volume builds everything
# (the toolchain included), helped by the shared ccache. `os/build.sh volume-name [DIR]` prints the
# name for the worktree holding DIR; tools/ariel.py asks it, so the rule lives only here. git gets
# the path as git.exe takes it on Git Bash (D:/...): under MSYS_NO_PATHCONV a /d/... path fails
# ("cannot change to"), which gave every worktree main's volume on Windows until this was fixed
# (found by the review of the 2026-12-17 commit). Controls: os/build-test.sh (selftest 24).
os_suffix() {   # [DIR]: the worktree holding DIR (default os/)
    local dir b top
    dir="$(cd "${1:-$here}" 2>/dev/null && { pwd -W 2>/dev/null || pwd; })" || { echo ""; return; }
    top="$(git -C "$dir" rev-parse --show-toplevel 2>/dev/null)" || { echo ""; return; }
    b="$(git -C "$dir" symbolic-ref --short -q HEAD 2>/dev/null || true)"
    case "$b" in
        main) b= ;;
        board/*) b=board ;;
        "") b="wt-${top##*/}" ;;
    esac
    [ -n "$b" ] || return 0
    b="$(printf '%s' "$b" | tr 'A-Z' 'a-z' | sed 's/[^a-z0-9_.-]/-/g; s/--*/-/g; s/^[-.]*//; s/-*$//')"
    printf '%s' "${b:-unnamed}"
}
os_volume() {   # [DIR]: the build volume of the worktree holding DIR
    local s; s="$(os_suffix "${1:-$here}")"
    echo "${ARIEL_OS_BUILD_VOLUME:-ariel-os-build${s:+-$s}}"
}
suffix="$(os_suffix)"
build_vol="$(os_volume)"
kernel_ctr="ariel-os-kernel${suffix:+-$suffix}"
test_ctr="ariel-os-test${suffix:+-$suffix}"
# ccache (BR2_CCACHE, arielos_defconfig): one cache for every worktree. The toolchain wrapper
# rewrites paths under /build/arielos (BR2_CCACHE_USE_BASEDIR), the same in every build volume, so
# a worktree reuses what another compiled.
ccache_vol=ariel-os-ccache
volumes=(-v "$build_vol:/build" -v ariel-os-dl:/dl -v "$ccache_vol:/ccache" -v "$host_here:/work/os:ro" -v "$host_sdk:/work/sdk:ro")
for d in shell tests/graphics tests/perf tests/compute system tools; do volumes+=(-v "$(host_dir "$d"):/work/tree/$d:ro"); done
# Two files of the tree's root, read only, for board/arielos/about-licences.sh (post-build): Ariel's
# own licence text (LICENSE, the About page's first entry) and THIRD-PARTY.md (each row must have its
# decision in about-ariel.list; sdk/PROPOSAL-about-data.md 2A).
for f in LICENSE THIRD-PARTY.md; do volumes+=(-v "$(host_dir .)/$f:/work/tree/$f:ro"); done

# The Buildroot output tree in the build volume, and the pinned versions read from their files.
br_out=/build/arielos
br_make="make -C /opt/buildroot O=$br_out BR2_EXTERNAL=/work/os/br2-external"
linux_version="$(sed -n 's/^BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE="\(.*\)"$/\1/p' "$here/br2-external/configs/arielos_defconfig")"
fw_version="$(sed -n 's/^ARIEL_FIRMWARE_VERSION = //p' "$here/br2-external/package/ariel-firmware/ariel-firmware.mk")"
linux_dir="$br_out/build/linux-$linux_version"
fw_dir="$br_out/build/ariel-firmware-$fw_version"
os_version="$(cat "$here/br2-external/board/arielos/rootfs-overlay/etc/arielos-version")"
img_name="arielos-$os_version.img"
os_out="$here/out"   # where the host side writes beside the outputs (the controls point it elsewhere)

# The commit every output is built from (the board only moves forward, docs/DECISIONS.md
# 2026-12-17, step A): the tree's `git describe --always --dirty`, read here on the host (the
# builder has no .git) and passed to the container as ARIEL_COMMIT. The image gets it as
# /etc/arielos-commit (board/arielos/commit-stamp.sh, run by post-build.sh, fails the build
# without it); os/out/arielos-<version>.commit, os/out/hot/COMMIT and os/out/hot/launcher/COMMIT
# carry it beside their files. Nothing is built without one. The same name rule as tools/ariel.py's
# hot stamps. Controls: os/build-test.sh part 6, os/image/commit-stamp-test.sh (selftest 25).
commit_re='^[0-9A-Za-z._-]{1,64}$'
tree_commit() {   # [DIR]: the describe name of the worktree holding DIR (default this one); 1 if none
    local c
    c="$(git -C "${1:-$(host_dir .)}" describe --always --dirty 2>/dev/null)" || return 1
    [[ "$c" =~ $commit_re ]] || return 1
    echo "$c"
}
need_commit() {   # $1: the command; prints the tree's commit, or says why not and returns 1
    tree_commit && return 0
    echo "$1: the tree's commit (git describe --always --dirty) cannot be read: nothing is built without it" >&2
    return 1
}
# The build copies the tree while it runs: a commit made (or a clean tree edited) meanwhile leaves
# the output's commit uncertain, so its stamp beside the output is removed and that is said (the
# image itself keeps the name it was given at the start).
record_commit() {   # $1: the command, $2: the commit before the build, $3: the stamp beside the output
    local after; after="$(tree_commit || true)"
    if [ "$after" != "$2" ]; then
        rm -f "$3"
        echo "$1: the tree's commit changed during the build ($2 before, ${after:-none} after): $3 removed, the output's commit is not known"
    fi
}

cmd_image() {
    docker build -t "$image" "$host_here/docker"
}

# Every builder container runs under a memory limit (cgroup), page cache included. Without it the
# Linux VM of Docker Desktop (WSL2: up to half the PC's RAM by default) fills with the file cache
# of the build and keeps it: measured 2026-11-10 on a 32 GB PC, the build itself at 4.1 GiB, the
# VM at 15.1 GB, 1.8 GB left to Windows. Under the limit the cache is reclaimed inside it.
mem="${ARIEL_OS_MEM:-8g}"
limits=(--memory "$mem" --memory-swap "$mem")
# ARIEL_OS_JOBS: how many compile jobs a build runs at once; unset, Buildroot's own rule (BR2_JLEVEL 0:
# one more than the processors, package/Makefile.in). For a PC that does other work beside the build. A
# definition in MAKEFLAGS overrides the .config's (GNU make's manual, "Communicating Options to a Sub-make").
[ -z "${ARIEL_OS_JOBS:-}" ] || limits+=(-e "MAKEFLAGS=-- BR2_JLEVEL=$ARIEL_OS_JOBS")

run_in() {   # run a command in the builder, as br-user, with the volumes
    docker run --rm "${limits[@]}" "${volumes[@]}" "$image" bash -c "$1"
}

# One build or boot test at a time on the PC, whatever the worktree: Docker Desktop's VM has 12.5 GB
# here (docker info, 2026-12-17) and each container may take ARIEL_OS_MEM (8 GiB), so two at once
# could exhaust it. The per-worktree names only tell whose build is running.
#
# The lock: a folder made by mkdir (atomic: of two takers exactly one makes it) in git's common
# folder, which every worktree of the repository shares (git rev-parse --git-common-dir), holding
# its owner (pid, host, worktree, command, start). It is removed when its owner exits (the EXIT
# trap; Ctrl-C and TERM included) and taken over when its owner is gone: a pid on this host that no
# longer runs, or, for an owner that cannot be checked (another host, no owner record), after
# ARIEL_OS_LOCK_STALE seconds (12 h: far above the boot test, 1747 s, and the cold kernel compile,
# 943 s, measured here; a first build in a new volume was not timed). A takeover runs under a
# second mkdir guard, so two takers cannot both take one stale lock. A pid reused by another
# program keeps the lock (refused, naming the folder to remove). The docker ps check stays as the
# second guard: a container whose client was stopped runs on after the lock is gone. ARIEL_OS_LOCK names another folder (the controls, os/build-test.sh).
lock_root() {
    git -C "$host_here" rev-parse --path-format=absolute --git-common-dir 2>/dev/null || echo "$here/out"
}
lock_dir="${ARIEL_OS_LOCK:-$(lock_root)/ariel-os-build.lock}"
lock_stale="${ARIEL_OS_LOCK_STALE:-43200}"
lock_host() { echo "${HOSTNAME:-$(hostname)}:$(uname -o 2>/dev/null || uname -s)"; }   # the pid space
lock_held=0
lock_field() { sed -n "s/^$1=//p" "$lock_dir/owner" 2>/dev/null | head -1; }

lock_judge() {   # prints why; 0 when the lock is stale (its owner is gone), 1 when it is held
    local pid host wt cmd since now age
    pid="$(lock_field pid)"; host="$(lock_field host)"; wt="$(lock_field worktree)"
    cmd="$(lock_field command)"; since="$(lock_field since)"; now="$(date +%s)"
    [ -d "$lock_dir" ] || { echo "released"; return 0; }
    if [ -n "$pid" ] && [ "$host" = "$(lock_host)" ]; then
        if kill -0 "$pid" 2>/dev/null; then
            echo "held by '$cmd' (pid $pid) in $wt since $(date -d "@$since" '+%F %T' 2>/dev/null || echo "$since")"
            return 1
        fi
        echo "its owner '$cmd' (pid $pid, $wt) is gone"; return 0
    fi
    [ -n "$since" ] || since="$(stat -c %Y "$lock_dir" 2>/dev/null || echo "$now")"
    age=$((now - since))
    if [ "$age" -gt "$lock_stale" ]; then
        echo "its owner (${host:-no owner record}) cannot be checked and it is $age s old (stale after $lock_stale s)"; return 0
    fi
    echo "held by ${cmd:+'$cmd' }on ${host:-an owner not recorded yet}, $age s old"; return 1
}

lock_take() {    # $1: the command; 0 when this process holds the lock, 1 (and why) when refused
    local why i g="$lock_dir.takeover"
    mkdir -p "$(dirname "$lock_dir")"
    for i in 1 2; do
        if mkdir "$lock_dir" 2>/dev/null; then
            printf 'pid=%s\nhost=%s\nworktree=%s\ncommand=%s\nsince=%s\n' "$$" "$(lock_host)" \
                "$host_here" "$1" "$(date +%s)" > "$lock_dir/owner.tmp" && mv -f "$lock_dir/owner.tmp" "$lock_dir/owner"
            lock_held=1
            trap lock_release EXIT; trap 'exit 130' INT; trap 'exit 143' TERM
            return 0
        fi
        why="$(lock_judge)" && [ "$i" = 1 ] || break
        # A guard left by a takeover that died (it lasts milliseconds) is removed after 60 s.
        if [ -d "$g" ] && [ $(( $(date +%s) - $(stat -c %Y "$g" 2>/dev/null || date +%s) )) -gt 60 ]; then rmdir "$g" 2>/dev/null || true; fi
        mkdir "$g" 2>/dev/null || { why="another build is taking over a stale lock"; break; }
        if why="$(lock_judge)" && [ "$why" != released ]; then
            rm -rf "$lock_dir"
            echo "$1: took over the build lock: $why"
        fi
        rmdir "$g"
    done
    echo "$1: one build or boot test at a time on this PC; the build lock $lock_dir: $why (if no build runs, remove that folder)"
    return 1
}

lock_release() {
    if [ "$lock_held" = 1 ] && [ "$(lock_field pid)" = "$$" ] && [ "$(lock_field host)" = "$(lock_host)" ]; then
        rm -rf "$lock_dir"
    fi
    lock_held=0
}

one_build() {    # $1: the command: the lock, then the containers' check
    lock_take "$1" || exit 2
    busy_check "$1"
}

busy_check() {   # $1: the command, for the message
    local c
    c="$(docker ps --format '{{.Names}}' | grep -E '^ariel-os-(kernel|test)(-[a-z0-9_.-]+)?$' | head -1 || true)"
    if [ -n "$c" ]; then
        echo "$1: a build or boot test is already running: $c (docker logs -f $c); one at a time on this PC"
        exit 2
    fi
}

# A new named volume mounted where the image has no folder is owned by root; ccache runs as
# br-user. Given to br-user once (the image's uid, Dockerfile).
ccache_ready() {
    if ! docker run --rm -v "$ccache_vol:/ccache" "$image" test -w /ccache 2>/dev/null; then
        docker run --rm --user 0 -v "$ccache_vol:/ccache" "$image" chown br-user:br-user /ccache
    fi
}

# What the packages built from the tree copy (ariel-sdk, ariel-launcher, ariel-run: their
# <PKG>_OVERRIDE_SRCDIR_RSYNC_EXCLUSIONS): only the files git does not ignore, listed here on the
# host (the builder has no .git) as `git ls-files -co --exclude-standard` (tracked and untracked
# files, the ignored ones left out), NUL-separated, into os/out/src-lists/ (/work/os/out/src-lists
# in the builder). The tree is the folder the system check runs in: Buildroot's rsync of the whole
# folder failed with "file has vanished" (exit 24) when the check removed one of its outputs
# mid-copy (seen 2026-12-18: system/.dep/*/*.d from depcc.sh; also its stamps in system/.check/,
# a relinked program, an object of sdk/build/), and every output of the check is git-ignored. A
# fresh clone builds from the same set. A tracked file deleted in the folder is skipped
# (--ignore-missing-args); a missing list fails the copy. Written under the build lock (one_build).
source_lists() {
    local d="$here/out/src-lists"
    mkdir -p "$d"
    git -C "$(host_dir .)" ls-files -co --exclude-standard -z -- shell tests/graphics tests/perf tests/compute \
        system tools > "$d/tree.tmp"
    git -C "$host_sdk" ls-files -co --exclude-standard -z -- . > "$d/sdk.tmp"
    [ -s "$d/tree.tmp" ] && [ -s "$d/sdk.tmp" ] || { echo "the source lists (git ls-files) came out empty" >&2; exit 2; }
    mv "$d/tree.tmp" "$d/tree" && mv "$d/sdk.tmp" "$d/sdk"
}

cmd_selftest() {
    local bad=0
    docker image inspect "$image" >/dev/null 2>&1 || { echo "no $image: run 'os/build.sh image' first"; exit 2; }
    one_build selftest

    # 1. The Buildroot tree is the pinned release.
    if [ "$(run_in 'cat /opt/buildroot/.ariel-version')" = "$br_version" ] \
       && run_in 'test -f /opt/buildroot/Makefile'; then
        echo "PASS buildroot $br_version in the image"
    else echo "FAIL buildroot version"; bad=$((bad+1)); fi

    # 2. The build volume takes symlinks and Buildroot configures into it.
    if run_in 'set -e; cd /build && rm -rf _selftest && mkdir _selftest && ln -s a _selftest/l && test -L _selftest/l
               make -s -C /opt/buildroot O=/build/_selftest qemu_x86_64_defconfig >/dev/null
               grep -q "^BR2_x86_64=y" /build/_selftest/.config && rm -rf /build/_selftest'; then
        echo "PASS the build volume: symlinks, a defconfig written by Buildroot"
    else echo "FAIL the build volume"; bad=$((bad+1)); fi

    # 3. Control: a wrong SHA256 for the Buildroot tarball must stop the image build.
    local log; log="$(mktemp)"
    if docker build --build-arg BR_SHA256=0000000000000000000000000000000000000000000000000000000000000000 \
           -t ariel-os-builder:selftest-badhash "$host_here/docker" >"$log" 2>&1; then
        echo "FAIL control: the image built with a wrong hash"; bad=$((bad+1))
        docker image rm ariel-os-builder:selftest-badhash >/dev/null 2>&1 || true
    elif grep -q "FAILED" "$log"; then
        echo "PASS control: a wrong hash stops the build (sha256sum: FAILED)"
    else
        echo "FAIL control: the build failed, but not at the hash check"; tail -5 "$log"; bad=$((bad+1))
    fi
    rm -f "$log"

    # 4-9 (7c included). The kernel's checks and their controls: they need the tree of 'os/build.sh kernel'.
    local skipped=0
    if ! run_in "test -f $linux_dir/.config -a -d $fw_dir/amdgpu"; then
        echo "SKIP kernel checks (4-9): no kernel tree yet, run 'os/build.sh kernel' first"
        skipped=7
    else
        kernel_checks
    fi

    # 10-12d. The image's checks and their controls: they need the image of 'os/build.sh build'.
    if ! run_in "test -f $br_out/images/$img_name"; then
        echo "SKIP image checks (10-12d): no image yet, run 'os/build.sh build' first"
        skipped=$((skipped + 4))
    else
        image_checks
    fi

    # 13. The init's GPU clock stage on fake /sys trees, with its controls (refused pairs, a
    #     refused write). Under the image's own busybox when the build tree has it, else dash.
    local gsh='' t=$br_out/target
    if run_in "test -x $t/bin/busybox"; then
        gsh="ARIEL_SH='$t/lib/ld-linux-x86-64.so.2 --library-path $t/lib:$t/usr/lib $t/bin/busybox sh'"
    fi
    if out="$(run_in "$gsh bash /work/os/image/gpu-clock-test.sh")"; then
        echo "PASS the GPU clock stage: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS gpu-clock: control' <<<"$out") of them controls ($(sed -n "s/^gpu-clock-test: shell '\([^ ]*\).*/\1/p" <<<"$out" | sed 's|.*/||; s|^ld-linux.*|busybox|'))"
    else echo "FAIL the GPU clock stage"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 13b. The bring-up's WGP map check (usr/lib/arielos/wgp-check, step 3d) on fake trees: a
    #     pending map's two PASS, a failed, a hung and an unjudged run, the 2000 MHz clock refused,
    #     the other sources, the test switch wgp-test-fail; nine controls
    #     (os/image/wgp-check-test.sh). The same shell as 13.
    if out="$(run_in "$gsh bash /work/os/image/wgp-check-test.sh")"; then
        echo "PASS the WGP map check: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS wgp-check: control' <<<"$out") of them controls ($(sed -n "s/^wgp-check-test: shell '\([^ ]*\).*/\1/p" <<<"$out" | sed 's|.*/||; s|^ld-linux.*|busybox|'))"
    else echo "FAIL the WGP map check"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 13c. The live disk's layout (usr/lib/arielos/live-layout, sdk/PROPOSAL-ssd-install.md
    #     point 1, step 2) on fake trees: the size rule over eleven disk sizes, the first boot,
    #     a resumed one, the cut switch, an older layout, a foreign partition 3, a small disk, an
    #     ESP that does not mount, an exFAT ARIEL-GAMES kept, a partition 3 that is not empty refused (a renamed exFAT, NTFS, a nested table, two file systems, wipefs failing), a partition 13, a partition 3 of another type, e2fsck exit 1 and 4; fourteen controls (os/image/live-layout-test.sh). The same shell as 13.
    if out="$(run_in "$gsh bash /work/os/image/live-layout-test.sh")"; then
        echo "PASS the live layout: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS live-layout: control' <<<"$out") of them controls ($(sed -n "s/^live-layout-test: shell '\([^ ]*\).*/\1/p" <<<"$out" | sed 's|.*/||; s|^ld-linux.*|busybox|'))"
    else echo "FAIL the live layout"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 14. The SDK built by Buildroot's toolchain (package ariel-sdk): libariel.a links whole
    #     against the image's libdrm 2.4.124, with two controls (a name no library defines), and
    #     sdk/test_display_flip passes under the target's loader (os/image/sdk-test.sh).
    if ! run_in "test -f $br_out/staging/usr/lib/libariel.a"; then
        echo "SKIP the SDK (14): no libariel.a yet, run 'os/build.sh build' first"
        skipped=$((skipped + 1))
    elif out="$(run_in "bash /work/os/image/sdk-test.sh $br_out")"; then
        echo "PASS the SDK: $(grep -c '^PASS' <<<"$out") checks, 2 of them controls ($(sed -n 's/^PASS sdk: the \([0-9]*\) libdrm_amdgpu and \([0-9]*\) libdrm names.*/\1 + \2 libdrm names/p' <<<"$out"))"
    else echo "FAIL the SDK"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 15. The launcher and alu_test as installed under /system/ariel, CPU only under the target's
    #     loader: the first screen's reference, the atlas checked by fontc, the blob's interface
    #     check; controls: no titles, a blob cut short (os/image/launcher-test.sh).
    if ! run_in "test -x $br_out/target/system/ariel/shell/ariel_launcher"; then
        echo "SKIP the launcher (15): not built yet, run 'os/build.sh build' first"
        skipped=$((skipped + 1))
    elif out="$(run_in "bash /work/os/image/launcher-test.sh $br_out")"; then
        echo "PASS the launcher: $(grep -c '^PASS' <<<"$out") checks, 2 of them controls"
    else echo "FAIL the launcher"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 16. ariel-run as installed under /system/ariel/system, CPU only: loaded under the target's
    #     loader with every symbol bound, its one TLS symbol, the titles.conf "game =" line's files,
    #     a fake title folder listed by the launcher; controls: no /usr/lib, the launcher's TLS, the
    #     folder not listed without the "game =" line (os/image/run-test.sh).
    if ! run_in "test -x $br_out/target/system/ariel/system/ariel-run"; then
        echo "SKIP ariel-run (16): not built yet, run 'os/build.sh build' first"
        skipped=$((skipped + 1))
    elif out="$(run_in "bash /work/os/image/run-test.sh $br_out")"; then
        echo "PASS ariel-run: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS ariel-run: control' <<<"$out") of them controls"
    else echo "FAIL ariel-run"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 17. The system update (usr/bin/ariel-update, usr/lib/arielos/system-boot and system-slots) on a fake
    #     boot partition: two systems, a cut after every write, the move of 0.1.0's layout, with its
    #     controls (a wrong hash, a cut file, no hash, not an EFI program: the running system stays;
    #     another order of the writes is seen). Under the image's own busybox when the build tree has it
    #     (os/image/update-test.sh).
    if out="$(run_in "$gsh bash /work/os/image/update-test.sh")"; then
        echo "PASS the system update: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS update: control' <<<"$out") of them controls ($(sed -n "s/^update-test: shell '\([^ ]*\).*/\1/p" <<<"$out" | sed 's|.*/||; s|^ld-linux.*|busybox|'))"
    else echo "FAIL the system update"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 18. The init's sound output stage (os/init/sound-out.c) on fake control devices shaped like
    #     the board's card 0, built by the builder's gcc with the same warnings as the package;
    #     controls: a write the device did not take, no card (QEMU), no switch, not a boolean,
    #     an unreadable folder (os/image/sound-out-test.c).
    if out="$(run_in 'set -e; t=$(mktemp -d)
               gcc -std=gnu11 -Wall -Wextra -Werror -O2 -o $t/sound-out /work/os/init/sound-out.c
               gcc -std=gnu11 -Wall -Wextra -Werror -O2 -o $t/sound-out-test /work/os/image/sound-out-test.c
               $t/sound-out-test $t; rm -rf $t')"; then
        echo "PASS the sound output stage: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS sound-out: control' <<<"$out") of them controls"
    else echo "FAIL the sound output stage"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 19. The NVMe guards (sdk/PROPOSAL-nvme-games.md step 1): find-label never returns an nvme*
    #     device, usb-mount never mounts one, on a fake blkid and mount; controls: each guard
    #     removed takes or mounts the NVMe device (os/image/disk-guard-test.sh); ext1-mount (step 3)
    #     mounts only an NVMe btrfs home read only, its filter widened and ro removed as controls; usb-mount's
    #     reading state (sdk/PROPOSAL-usb-state.md step 1): its slot files, the token, the "failed N" record, the
    #     partition rule, ARIEL-GAMES at slot7, whole files only, each with its control. Under the image's own
    #     busybox when the build tree has it.
    if out="$(run_in "$gsh bash /work/os/image/disk-guard-test.sh")"; then
        echo "PASS the NVMe guards and the USB state: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS disk-guard: control' <<<"$out") of them controls ($(sed -n "s/^disk-guard-test: shell '\([^ ]*\).*/\1/p" <<<"$out" | sed 's|.*/||; s|^ld-linux.*|busybox|'))"
    else echo "FAIL the NVMe guards and the USB state"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 20. The kernel patch state (os/kernel/patch-state.sh) on fake trees: the same patches keep
    #     the tree; controls: an extra, changed, renamed or removed patch, no fingerprint and
    #     another version clean it; an applied list missing a name, with an extra one, in another
    #     order or empty fails, and record then writes no fingerprint; a patch changed during the build
    #     makes record refuse (os/kernel/patch-state-test.sh).
    if out="$(run_in "bash /work/os/kernel/patch-state-test.sh")"; then
        echo "PASS the kernel patch state: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS patch-state: control' <<<"$out") of them controls"
    else echo "FAIL the kernel patch state"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 21. The NVMe stand-in layouts (os/image/nvme-disk.py; sdk/PROPOSAL-ssd-install.md step 1):
    #     ariel, blank, windows, bazzite, bazzite-free read back by partx against a table of their
    #     own; controls: broken header CRCs read as no table, a full disk fails the free-space
    #     judge (os/image/nvme-disk-test.sh).
    if out="$(run_in "bash /work/os/image/nvme-disk-test.sh")"; then
        echo "PASS the NVMe stand-in layouts: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS nvme-disk: control' <<<"$out") of them controls"
    else echo "FAIL the NVMe stand-in layouts"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 22. The boot test's skip (os/image/test-stamp.sh) on a scratch git tree: the base skipped; an
    #     input changed (os/, sdk/, the launcher's folders, the system/libs headers and the sources
    #     shell/Makefile names), an untracked or deleted input, another builder image, no stamp, no
    #     inputs record must run; files the test does not exercise still skip; a mutated list
    #     (os/ cut) skips an os/ change (os/image/test-stamp-test.sh).
    if out="$(run_in "bash /work/os/image/test-stamp-test.sh 2>&1")"; then
        echo "PASS the boot test's skip: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS test-stamp: control' <<<"$out") of them controls"
    else echo "FAIL the boot test's skip"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 23. The kernel fingerprint's early record: this script's own build steps on a fake output
    #     tree, the build failing after the kernel, the next decide keeps the tree; control: the
    #     early record removed, the tree is cleaned (os/kernel/early-record-test.sh).
    if out="$(docker run --rm "${limits[@]}" -v "$host_here:/work/os:ro" -e ARIEL_STEPS="$build_steps" "$image" \
                  bash /work/os/kernel/early-record-test.sh "$linux_version")"; then
        echo "PASS the kernel fingerprint's early record: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS early-record: control' <<<"$out") of them controls"
    else echo "FAIL the kernel fingerprint's early record"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 24. This script's host side, on the host (its git, its pids): the build volume's name on
    #     scratch worktrees, the build lock with concurrent takers, the ccache wrapper's rebuild
    #     check, the boot test's stamp wiring and the end-of-build re-hash, each with a mutation as
    #     its control (os/build-test.sh). No container.
    if out="$(bash "$here/build-test.sh" 2>&1)"; then
        echo "PASS the host side: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS build-test: control' <<<"$out") of them controls"
    else echo "FAIL the host side"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 25. The image's commit stamp (board/arielos/commit-stamp.sh, run by post-build.sh) on a fake
    #     target: a describe name written 0644; controls: ARIEL_COMMIT unset, empty or not a
    #     describe name fails the build with no stamp; the name check cut (os/image/commit-stamp-test.sh).
    if out="$(run_in "bash /work/os/image/commit-stamp-test.sh 2>&1")"; then
        echo "PASS the image's commit stamp: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS commit-stamp: control' <<<"$out") of them controls"
    else echo "FAIL the image's commit stamp"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 26. The licence texts and the About page's list (board/arielos/about-licences.sh, run by
    #     post-build.sh; sdk/PROPOSAL-about-data.md step 1) on a fake legal-info: every target package
    #     and Ariel's entries listed with a readable text, the THIRD-PARTY.md decisions, identical
    #     texts linked; controls: a licence file missing, an Ariel entry removed, an undecided row, no
    #     legal-info, the links cut (os/image/about-licences-test.sh). With an image, the same judges
    #     on its target tree against its manifest, and the judge's control.
    local al='' al_img=''
    run_in "test -r $br_out/target/usr/share/arielos/about/projects" && al="$br_out"
    if out="$(run_in "bash /work/os/image/about-licences-test.sh $al 2>&1")"; then
        [ -n "$al" ] && al_img=" (the image: $(grep -o 'image: [0-9]* entries' <<<"$out" | head -1 | cut -d' ' -f2) entries)"
        echo "PASS the licence texts: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS about-licences: .*control' <<<"$out") of them controls$al_img"
    else echo "FAIL the licence texts"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 28. What a start proves about a new system, and PID 1's wait in a shutdown (os/init/trial_test.c), with
    #     the rules of before as controls.
    if out="$(run_in "gcc -std=gnu11 -Wall -Wextra -Werror -I/work/tree/system/libs -o /tmp/trial_test /work/os/init/trial_test.c && /tmp/trial_test")"; then
        echo "PASS a new system's trial: $(grep -c '^\[ok\]' <<<"$out") checks, $(grep -c '^\[ok\].*control' <<<"$out") of them controls"
    else echo "FAIL a new system's trial"; grep -v '^\[ok\]' <<<"$out"; bad=$((bad+1)); fi

    # 27. A drive that does not answer (shell/docs/slow-drives.md): usb-write on a fake mount that waits
    #     (os/image/usb-write-test.sh) and the shutdown's bounded waits (os/init/in_time_test.c), each
    #     with its control.
    if out="$(run_in "bash /work/os/image/usb-write-test.sh 2>&1 && gcc -std=gnu11 -Wall -Wextra -Werror -o /tmp/in_time_test /work/os/init/in_time_test.c && /tmp/in_time_test")"; then
        echo "PASS a drive that does not answer: $(grep -c '^PASS' <<<"$out") usb-write checks, $(grep -c '^\[ok\]' <<<"$out") of the shutdown's waits"
    else echo "FAIL a drive that does not answer"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 29. The driver of test-update (os/image/update-lanes.sh) with a stand-in for its groups, no QEMU: two at a
    #     time at most, every case of the test's files run; controls: a failed, cut, silent, empty or killed group
    #     fails the run (os/image/update-lanes-test.sh).
    if out="$(run_in "bash /work/os/image/update-lanes-test.sh 2>&1")"; then
        echo "PASS the update test's lanes: $(grep -c '^PASS' <<<"$out") checks, $(grep -c '^PASS update-lanes: control' <<<"$out") of them controls"
    else echo "FAIL the update test's lanes"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    echo "selftest: $bad failure(s), $skipped skipped"
    [ "$bad" -eq 0 ]
}

# The kernel's checks. The controls re-run the kernel's own `olddefconfig` on a copy of the final
# .config (KCONFIG_CONFIG, the same cross compiler as Buildroot's build), so they see exactly the
# silent drop the check exists for; the build tree's own .config is never touched.
kernel_checks() {
    local frag=/work/os/kernel/arielos.fragment ctl=/build/_kctl out
    local kmake="make -s -C $linux_dir ARCH=x86_64 CROSS_COMPILE=$br_out/host/bin/x86_64-buildroot-linux-gnu- KCONFIG_CONFIG=$ctl/.config"
    local cc="bash /work/os/kernel/check-config.sh"
    local copy="set -e; rm -rf $ctl; mkdir $ctl; cp $linux_dir/.config $ctl/.config"

    # 4. The real build: every fragment setting in the final .config.
    if out="$(run_in "$cc $frag $linux_dir/.config")"; then echo "PASS $out"
    else echo "FAIL the final .config"; echo "$out"; bad=$((bad+1)); fi

    # 5. The copy method: olddefconfig on an unchanged copy keeps every setting.
    if out="$(run_in "$copy; $kmake olddefconfig; $cc $frag $ctl/.config")"; then
        echo "PASS control base: olddefconfig on an unchanged copy keeps all settings"
    else echo "FAIL control base"; echo "$out"; bad=$((bad+1)); fi

    # 6. Control: a symbol that does not exist must fail.
    if out="$(run_in "$copy; { cat $frag; echo CONFIG_ARIEL_DOES_NOT_EXIST=y; } > $ctl/frag
                      echo CONFIG_ARIEL_DOES_NOT_EXIST=y >> $ctl/.config
                      $kmake olddefconfig; $cc $ctl/frag $ctl/.config")"; then
        echo "FAIL control: a symbol that does not exist passed"; bad=$((bad+1))
    elif grep -qF "FAIL 'CONFIG_ARIEL_DOES_NOT_EXIST=y' (final: absent)" <<<"$out"; then
        echo "PASS control: CONFIG_ARIEL_DOES_NOT_EXIST=y fails (dropped by olddefconfig)"
    else echo "FAIL control: failed, but not on the invented symbol"; echo "$out"; bad=$((bad+1)); fi

    # 7. Control: a real symbol with an unmet dependency must fail. XFS_POSIX_ACL "depends on
    #    XFS_FS" (fs/xfs/Kconfig:95-97, 6.18.62), which the final .config must have off for the
    #    control to hold. (Until 2026-11-25 this was BTRFS_FS_POSIX_ACL; BTRFS_FS is on since
    #    sdk/PROPOSAL-nvme-games.md step 1.)
    if ! run_in "grep -qx '# CONFIG_XFS_FS is not set' $linux_dir/.config"; then
        echo "FAIL control unmet: XFS_FS is not off in the final .config, the control proves nothing"
        bad=$((bad+1))
    elif out="$(run_in "$copy; { cat $frag; echo CONFIG_XFS_POSIX_ACL=y; } > $ctl/frag
                      echo CONFIG_XFS_POSIX_ACL=y >> $ctl/.config
                      $kmake olddefconfig; $cc $ctl/frag $ctl/.config")"; then
        echo "FAIL control: a symbol with an unmet dependency passed"; bad=$((bad+1))
    elif grep -qF "FAIL 'CONFIG_XFS_POSIX_ACL=y'" <<<"$out"; then
        echo "PASS control: CONFIG_XFS_POSIX_ACL=y without XFS_FS fails"
    else echo "FAIL control: failed, but not on the unmet symbol"; echo "$out"; bad=$((bad+1)); fi

    # 7b. Control (sdk/PROPOSAL-nvme-games.md step 1, "a driver missing"): a kernel without the
    #     NVMe and btrfs drivers (the 0.4 image's settings) must fail on those two lines and no other.
    if out="$(run_in "$copy; sed -i 's/^CONFIG_BLK_DEV_NVME=y$/# CONFIG_BLK_DEV_NVME is not set/; s/^CONFIG_BTRFS_FS=y$/# CONFIG_BTRFS_FS is not set/' $ctl/.config
                      $kmake olddefconfig; $cc $frag $ctl/.config")"; then
        echo "FAIL control: a kernel without the NVMe and btrfs drivers passed"; bad=$((bad+1))
    elif grep -qF "FAIL 'CONFIG_BLK_DEV_NVME=y'" <<<"$out" && grep -qF "FAIL 'CONFIG_BTRFS_FS=y'" <<<"$out" \
         && [ "$(grep -c '^check-config: FAIL' <<<"$out")" = 2 ]; then
        echo "PASS control: a kernel without BLK_DEV_NVME and BTRFS_FS fails on those two settings"
    else echo "FAIL control: failed, but not only on the two drivers"; echo "$out"; bad=$((bad+1)); fi

    # 7c. The tree carries the patch set: its .applied_patches_list names exactly the files of
    #     os/br2-external/patches/linux (os/kernel/patch-state.sh; its controls are check 20).
    if out="$(run_in "$patch_state check-applied $linux_dir $patch_dir")"; then echo "PASS $out"
    else echo "FAIL the kernel's patches"; echo "$out"; bad=$((bad+1)); fi

    # 8. The firmware the kernel names, from the pinned linux-firmware.
    local fw="bash /work/os/kernel/amdgpu-firmware.sh $linux_dir $fw_dir /build/_fwctl"
    if out="$(run_in "rm -rf /build/_fwctl; $fw")"; then
        echo "PASS $(tail -1 <<<"$out"); $(grep -c 'absent, allowed' <<<"$out") absent, allowed"
    else echo "FAIL the amdgpu firmware"; echo "$out"; bad=$((bad+1)); fi

    # 9. Control: a name linux-firmware lacks, not in the allow list, must fail.
    if out="$(run_in "rm -rf /build/_fwctl; ARIEL_FW_EXTRA=amdgpu/cyan_skillfish_ariel_control.bin $fw")"; then
        echo "FAIL control: an invented firmware name passed"; bad=$((bad+1))
    elif grep -qF "FAIL amdgpu/cyan_skillfish_ariel_control.bin" <<<"$out"; then
        echo "PASS control: an invented firmware name, not allowed, fails"
    else echo "FAIL control: failed, but not on the invented name"; echo "$out"; bad=$((bad+1)); fi

    # 9b. The NIC's firmware, its name from r8169's chip table, the chip from the package.
    local chip; chip="$(sed -n 's/^ARIEL_FIRMWARE_NIC_CHIP = //p' "$here/br2-external/package/ariel-firmware/ariel-firmware.mk")"
    local nic="bash /work/os/kernel/nic-firmware.sh $linux_dir $fw_dir /build/_fwctl"
    if out="$(run_in "rm -rf /build/_fwctl; $nic '$chip'")" && grep -q "^nic-firmware: copied rtl_nic/" <<<"$out"; then
        echo "PASS $(grep '^nic-firmware: chip' <<<"$out" | sed 's/^nic-firmware: //;s/ (drivers.*//')"
    else echo "FAIL the NIC firmware"; echo "$out"; bad=$((bad+1)); fi
    # Control: a chip name not in the table must fail, and so must a real chip with no firmware
    # (RTL8168ep/8111ep: no FIRMWARE_* in its entry, r8169_main.c).
    if out="$(run_in "rm -rf /build/_fwctl; $nic '$chip-ariel-control'")"; then
        echo "FAIL control: an invented NIC chip passed"; bad=$((bad+1))
    elif grep -qF "is not in rtl_chip_infos" <<<"$out"; then
        echo "PASS control: an invented NIC chip fails"
    else echo "FAIL control: failed, but not on the invented chip"; echo "$out"; bad=$((bad+1)); fi
    if out="$(run_in "rm -rf /build/_fwctl; $nic 'RTL8168ep/8111ep'")"; then
        echo "FAIL control: a chip without firmware passed"; bad=$((bad+1))
    elif grep -qF "names no firmware" <<<"$out"; then
        echo "PASS control: a chip whose entry names no firmware fails"
    else echo "FAIL control: failed, but not on the missing firmware"; echo "$out"; bad=$((bad+1)); fi
    run_in "rm -rf $ctl /build/_fwctl"
}

# The image's checks (os/image/check-image.py: the GPT, the ESP with the boot loader and the system, the data
# partition, the initramfs). The controls run the same checks on copies whose boot partition is not
# right (written with mtools into the copy's ESP, its .sha256 remade so only those checks can fail):
# the image OVMF or the loader would refuse must fail here. The built image is never touched.
image_checks() {
    local img=$br_out/images/$img_name ctl=/build/_imgctl out
    local check="python3 -I /work/os/image/check-image.py"

    # 10. The built image.
    if out="$(run_in "$check $img $br_out/images")"; then
        echo "PASS the image: $(grep -c '^PASS' <<<"$out") checks ($img_name)"
    else echo "FAIL the image"; grep -v '^PASS' <<<"$out"; bad=$((bad+1)); fi

    # 11. Control: the boot loader and the system file without their MZ headers. The ESP starts at 1 MiB
    #     (check 10 holds it); the copy's directory carries the originals to compare against.
    local esp_ctl="set -e; rm -rf $ctl; mkdir $ctl; cd $ctl
                      cp $img $img_name; cp $br_out/images/rootfs.cpio $br_out/images/bzImage $br_out/images/boot-loader.efi .
                      e=$img_name@@1M; s=\$(mdir -b -i \$e ::ARIEL/SYSTEM | tr -d '\r' | sed 's,.*/,,'); c=arielos-\${s%.efi}.conf"
    local esp_run="sha256sum $img_name > $img_name.sha256; $check $ctl/$img_name $ctl"
    if out="$(run_in "$esp_ctl
                      for f in boot-loader.efi:EFI/BOOT/BOOTX64.EFI bzImage:ARIEL/SYSTEM/\$s; do
                          cp \${f%%:*} noMZ.efi; dd if=/dev/zero of=noMZ.efi bs=2 count=1 conv=notrunc status=none
                          mcopy -o -i \$e noMZ.efi ::\${f#*:}
                      done
                      $esp_run")"; then
        echo "FAIL control: an image with its MZ headers zeroed passed"; bad=$((bad+1))
    elif grep -qF "FAIL BOOTX64.EFI has the MZ and PE headers" <<<"$out" \
         && grep -qF "FAIL BOOTX64.EFI is the built boot loader" <<<"$out" \
         && grep -qF "FAIL the system file has the MZ and PE headers" <<<"$out" \
         && grep -qF "FAIL the system file is the built one" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 4 ]; then
        echo "PASS control: the loader and the system file with their MZ zeroed fail (4 checks, the rest pass)"
    else echo "FAIL control: failed, but not only on the two EFI files"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 11b. Control: 0.1.0's layout (BOOTX64.EFI the kernel), an entry with a try counter and a loader.conf
    #      with a "default" line, together: each fails its own check, and so does the room, a third copy of the
    #      system file being there (76.8 MB since it carries the CJK fonts); nothing else.
    if out="$(run_in "$esp_ctl
                      mcopy -o -i \$e bzImage ::EFI/BOOT/BOOTX64.EFI
                      mren -i \$e ::loader/entries/\$c \${c%.conf}+3.conf
                      { mtype -i \$e ::loader/loader.conf; echo 'default @saved'; } > l && mcopy -o -i \$e l ::loader/loader.conf
                      $esp_run")"; then
        echo "FAIL control: an image of the old layout passed"; bad=$((bad+1))
    elif grep -qF "FAIL BOOTX64.EFI is the built boot loader" <<<"$out" \
         && grep -qF "FAIL BOOTX64.EFI has the MZ and PE headers of an EFI application, and is no kernel" <<<"$out" \
         && grep -qF "FAIL loader/entries: that system's entry alone, with no try counter" <<<"$out" \
         && grep -qF "FAIL loader.conf: " <<<"$out" \
         && grep -q "^FAIL ESP room: " <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 5 ]; then
        echo "PASS control: the kernel as BOOTX64.EFI, a counted entry and a default line fail (5 checks, the rest pass)"
    else echo "FAIL control: failed, but not only on the boot files"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12. Control: the initramfs search must miss a cpio the kernel does not carry. The same image
    #     and bzImage, a rootfs.cpio with one byte in its middle inverted.
    if out="$(run_in "set -e; cd $ctl; cp $img $img_name; cp $img.sha256 .
                      cp $br_out/images/rootfs.cpio $br_out/images/bzImage $br_out/images/boot-loader.efi .
                      python3 -I -c 'import sys; f=open(sys.argv[1],\"r+b\"); n=f.seek(0,2)//2; f.seek(n); b=f.read(1); f.seek(n); f.write(bytes([b[0]^255]))' rootfs.cpio
                      $check $ctl/$img_name $ctl")"; then
        echo "FAIL control: a cpio not in the kernel passed"; bad=$((bad+1))
    elif grep -qF "FAIL bzImage carries rootfs.cpio" <<<"$out"; then
        echo "PASS control: a rootfs.cpio with one byte changed is not found in the kernel"
    else echo "FAIL control: failed, but not on the initramfs search"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi
    run_in "rm -rf $ctl"

    # 12b. Control: a library no package installs must fail, and only it (the check only reads,
    #      so it runs on the built image itself).
    if out="$(run_in "ARIEL_LIBS_EXTRA=libariel_control.so.9 $check $img $br_out/images")"; then
        echo "FAIL control: a library the image lacks passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: libariel_control.so.9 in /lib or /usr/lib" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: a library the image lacks fails (libariel_control.so.9, the rest pass)"
    else echo "FAIL control: failed, but not only on the invented library"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12h. Control: the resident size with amdgpu.ko not subtracted (the initramfs as unpacked,
    #      before the bring-up deletes the module) must fail point 4's 64 MiB, and only that check.
    if out="$(run_in "ARIEL_RESIDENT_KEEP_KO=1 $check $img $br_out/images")"; then
        echo "FAIL control: the resident size with amdgpu.ko kept passed"; bad=$((bad+1))
    elif grep -q "^FAIL initramfs resident after the bring-up" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: the resident size with amdgpu.ko kept fails ($(sed -n 's/^FAIL initramfs resident after the bring-up \([0-9.]* MiB\).*/\1/p' <<<"$out"), the rest pass)"
    else echo "FAIL control: failed, but not only on the resident size"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12c. Control: a NEEDED library the image lacks, added to the launcher's, must fail the
    #      launcher's program check, and only it.
    if out="$(run_in "ARIEL_NEEDED_EXTRA=libariel_control.so.9 $check $img $br_out/images")"; then
        echo "FAIL control: a program needing a library the image lacks passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: /system/ariel/shell/ariel_launcher x86-64 executable" <<<"$out" \
         && grep -qF "missing: libariel_control.so.9" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: the launcher needing libariel_control.so.9 fails (the rest pass)"
    else echo "FAIL control: failed, but not only on the launcher's NEEDED"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12f. Controls on ariel-run's program check: a NEEDED library the image lacks, added to
    #      ariel-run's, must fail it, and only it; so must a library ariel-run must link (the list of
    #      FFmpeg 8.1.3, OpenSSL 3 and nghttp2 sonames) that its NEEDED does not carry.
    if out="$(run_in "ARIEL_NEEDED_PROGRAM=system/ariel-run ARIEL_NEEDED_EXTRA=libariel_control.so.9 $check $img $br_out/images")"; then
        echo "FAIL control: ariel-run needing a library the image lacks passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: /system/ariel/system/ariel-run x86-64 executable" <<<"$out" \
         && grep -qF "missing: libariel_control.so.9" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: ariel-run needing libariel_control.so.9 fails (the rest pass)"
    else echo "FAIL control: failed, but not only on ariel-run's NEEDED"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi
    if out="$(run_in "ARIEL_RUN_NEEDED_EXTRA=libariel_control.so.9 $check $img $br_out/images")"; then
        echo "FAIL control: ariel-run without a library it must link passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: /system/ariel/system/ariel-run x86-64 executable" <<<"$out" \
         && grep -qF "not linked: libariel_control.so.9" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: ariel-run not linking libariel_control.so.9 fails (the rest pass)"
    else echo "FAIL control: failed, but not only on ariel-run's linked libraries"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12g. Control: /init must be the C program (sdk/PROPOSAL-boot-to-launcher.md 1A): the check
    #      pointed at a script (the bring-up) must fail it, and only it.
    if out="$(run_in "ARIEL_INIT_PATH=usr/lib/arielos/bringup $check $img $br_out/images")"; then
        echo "FAIL control: a script in /init's place passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: /usr/lib/arielos/bringup an x86-64 ELF (PID 1 in C)" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: a script in /init's place fails the ELF check (the rest pass)"
    else echo "FAIL control: failed, but not only on /init's ELF check"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12d. Control: a NIC firmware file the image lacks must fail, and only it.
    if out="$(run_in "ARIEL_NIC_FW_EXTRA=lib/firmware/rtl_nic/ariel-control.fw $check $img $br_out/images")"; then
        echo "FAIL control: a NIC firmware the image lacks passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: /lib/firmware/rtl_nic/ariel-control.fw (absent)" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: a NIC firmware the image lacks fails (rtl_nic/ariel-control.fw, the rest pass)"
    else echo "FAIL control: failed, but not only on the NIC firmware"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12e. Control: a file that is no CA bundle (the image's version file) in the bundle's place
    #      must fail the bundle check, and only it.
    if out="$(run_in "ARIEL_CA_BUNDLE=etc/arielos-version $check $img $br_out/images")"; then
        echo "FAIL control: a file that is no CA bundle passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: /etc/arielos-version a PEM bundle" <<<"$out"          && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: /etc/arielos-version as the CA bundle fails (the rest pass)"
    else echo "FAIL control: failed, but not only on the CA bundle"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12h. Control: a voice data file the image lacks (a dictionary of a voice not shipped, fi_dict)
    #      must fail the speech engine's data check, and only it (package ariel-espeak-ng).
    if out="$(run_in "ARIEL_ESPEAK_EXTRA=fi_dict $check $img $br_out/images")"; then
        echo "FAIL control: a voice data file the image lacks passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: /usr/share/espeak-ng-data, the " <<<"$out" \
         && grep -qF "absent or empty: fi_dict" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: espeak-ng's data without fi_dict fails (the rest pass)"
    else echo "FAIL control: failed, but not only on espeak-ng's data"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12i. Control: the formatters' check (sdk/PROPOSAL-ssd-install.md, step 1) must fail a tool the
    #      image lacks (mkfs.ntfs) and a busybox applet in a program's place (/bin/tar), and only them.
    if out="$(run_in "ARIEL_FORMATTERS_EXTRA=sbin/mkfs.ntfs,bin/tar $check $img $br_out/images")"; then
        echo "FAIL control: a missing formatter and a busybox applet passed"; bad=$((bad+1))
    elif grep -qF "FAIL initramfs: /sbin/mkfs.ntfs a program of its own (absent)" <<<"$out" \
         && grep -qF "FAIL initramfs: /bin/tar a program of its own" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 2 ]; then
        echo "PASS control: a missing formatter and a busybox applet fail the formatters' check (the rest pass)"
    else echo "FAIL control: failed, but not only on the formatters"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12k. Controls on the fonts and the option files (sdk/PROPOSAL-font.md, Amendments 1 and 2; docs/TITLE-PATCHES.md):
    #      a list whose hashes of one small font and of one CJK font end in another digit must fail
    #      the initramfs's fonts, the boot partition's and the system file's, and only them; an option file the image
    #      lacks must fail the option files' check, and only it.
    if out="$(run_in "sed 's/\(\"NotoSans-Bold.ttf\".*\|\"NotoSansCJK-Bold.ttc\".*\)[0-9a-f]\")/\1x\")/' /work/tree/system/libs/font_files.h > /build/_fonts.h
                      ARIEL_FONT_LIST=/build/_fonts.h $check $img $br_out/images; r=\$?; rm -f /build/_fonts.h; exit \$r")"; then
        echo "FAIL control: fonts with another hash passed"; bad=$((bad+1))
    elif grep -q "FAIL initramfs: .*fonts.*wrong: NotoSans-Bold.ttf$" <<<"$out" \
         && grep -q "FAIL boot partition: .*fonts.*wrong: NotoSansCJK-Bold-faa5f365.ttc$" <<<"$out" \
         && grep -q "FAIL the system file: the CJK fonts .*wrong: .*NotoSansCJK-Bold-faa5f365.ttc" <<<"$out" \
         && [ "$(grep -c '^FAIL' <<<"$out")" = 3 ]; then
        echo "PASS control: a small and a CJK font with another hash fail (3 checks, the rest pass)"
    else echo "FAIL control: failed, but not only on the two fonts"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi
    if out="$(run_in "ARIEL_OPTIONS_EXTRA=PPSA00000.json $check $img $br_out/images")"; then
        echo "FAIL control: an option file the image lacks passed"; bad=$((bad+1))
    elif grep -q "FAIL initramfs: .*option files.*wrong: PPSA00000.json$" <<<"$out" && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: an option file the image lacks fails (the rest pass)"
    else echo "FAIL control: failed, but not only on the option files"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi

    # 12j. Control: the ESP's room (sdk/PROPOSAL-ssd-install.md, point 1: two copies of the system
    #      file, the fonts and the logs on the 256 MiB ESP) must fail a system file 100 MiB larger, and only it.
    if out="$(run_in "ARIEL_ESP_EXTRA=104857600 $check $img $br_out/images")"; then
        echo "FAIL control: a system file 100 MiB larger still fit twice on the ESP"; bad=$((bad+1))
    elif grep -qF "FAIL ESP room: " <<<"$out" && [ "$(grep -c '^FAIL' <<<"$out")" = 1 ]; then
        echo "PASS control: a system file 100 MiB larger fails the ESP's room ($(grep -o 'FAIL ESP room: [0-9]* bytes free' <<<"$out" | cut -c16-), the rest pass)"
    else echo "FAIL control: failed, but not only on the ESP's room"; grep '^FAIL' <<<"$out"; bad=$((bad+1)); fi
}

# Buildroot merges the fragment only when it configures the kernel: a tree configured before the
# fragment changed keeps the old settings, and the fragment check (a post-configure hook) does
# not run again. Seen 2026-11-10 when the survey's NIC candidates left the fragment. So, before
# every kernel build, the check runs on the tree's .config, and a mismatch reconfigures.
reconfigure_if_stale="if [ -f $linux_dir/.config ] && ! bash /work/os/kernel/check-config.sh /work/os/kernel/arielos.fragment $linux_dir/.config >/dev/null; then
                echo 'kernel: the tree does not match the fragment, reconfiguring'
                make -C $br_out linux-reconfigure
            fi"

# Buildroot applies the kernel patches (os/br2-external/patches/linux, BR2_GLOBAL_PATCH_DIR) only
# when it extracts the kernel (package/pkg-generic.mk lines 233-244, .stamp_patched): a tree
# extracted before the patch set changed keeps its old sources, without a word. Seen 2026-11-27:
# the shared tree, extracted 2026-11-10, had an empty .applied_patches_list beside patches
# 0001/0002. So, before every kernel build, the tree's fingerprint (the kernel version and every
# patch, os/kernel/patch-state.sh) is compared with the patch dir's, and a tree with another one,
# or none, is removed (linux-dirclean) to be extracted and patched again. After the build the
# tree's .applied_patches_list must name exactly the patch dir's files, then the fingerprint
# taken before the build is written into the tree (refused if the patch dir changed meanwhile).
patch_state="bash /work/os/kernel/patch-state.sh"
patch_dir=/work/os/br2-external/patches/linux
dirclean_if_patches_changed="patches_fp=\$($patch_state fingerprint $linux_version $patch_dir)
            d=\$($patch_state decide $linux_dir $linux_version $patch_dir)
            echo \"kernel: \$d\"
            case \"\$d\" in clean:*) make -C $br_out linux-dirclean ;; esac"
record_patches="$patch_state record $linux_dir $linux_version $patch_dir \$patches_fp"
# The fingerprint is written as soon as the tree is patched, before the rest of the build
# (2026-12-17): it says what the tree's sources are, which is settled at patch time. Written only
# at the end, a build failing after the kernel (rootfs, genimage, post-image) left none, and the
# next build cleaned and rebuilt the kernel (~600 s, five times on 2026-12-16). The record after
# the build stays (the same check on the finished tree). Its control: os/kernel/early-record-test.sh
# (selftest 23) runs these steps with a failing build.
patch_then_record="make -C $br_out linux-patch
            $record_patches"

# BR2_CCACHE reaches the target compiler only through the toolchain wrapper, which Buildroot builds
# with host-gcc-final (toolchain/toolchain-wrapper.mk: -DBR_CCACHE; package/gcc/gcc-final/
# gcc-final.mk:125-126, a post-build hook): a volume whose toolchain was built before the option
# keeps a wrapper without ccache. Only the wrapper built with it reads BR2_USE_CCACHE
# (toolchain/toolchain-wrapper.c:500), so the name in the binary tells them apart.
ccache_wrapper="if grep -qx 'BR2_CCACHE=y' $br_out/.config 2>/dev/null && [ -f $br_out/host/bin/toolchain-wrapper ] &&
               ! grep -q BR2_USE_CCACHE $br_out/host/bin/toolchain-wrapper; then
                echo 'build: the toolchain wrapper was built without ccache: host-gcc-final-rebuild'
                make -C $br_out host-gcc-final-rebuild
            fi"

# Configure and build the toolchain, the kernel and the firmware. The first run builds the whole
# toolchain (long); later runs rebuild only what changed. The fragment check runs inside the
# kernel's configure step (os/br2-external/external.mk) and stops the build on a failure.
cmd_kernel() {
    # One build at a time, under a known name: a container whose client was stopped keeps running.
    one_build kernel
    ccache_ready
    echo "kernel: build volume $build_vol, container $kernel_ctr"
    docker run --rm --name "$kernel_ctr" "${limits[@]}" "${volumes[@]}" "$image" bash -c \
           "set -e; $br_make arielos_defconfig
            $ccache_wrapper
            $dirclean_if_patches_changed
            $reconfigure_if_stale
            $patch_then_record
            make -C $br_out linux ariel-firmware
            $record_patches
            ls -l $br_out/images/bzImage
            echo 'kernel: built, linux $linux_version'"
}

# The whole image. Runs the kernel's build too (the fragment check included), rebuilds the kernel
# with the root file system as its initramfs, then post-image.sh makes the disk image. The image
# compressed (.img.xz) and its .sha256 are the only files written outside the volumes, into
# os/out/ (git-ignored). The steps are one string, so the selftest's control (23) runs the same text.
build_steps="set -e; $br_make arielos_defconfig
            # The record of the inputs the boot test exercises goes first: a failed build leaves none.
            rm -f $br_out/images/$img_name.inputs
            $ccache_wrapper
            $dirclean_if_patches_changed
            $reconfigure_if_stale
            # Buildroot sets the kernel's CONFIG_INITRAMFS_SOURCE only when it configures the
            # kernel (linux/linux.mk:412-418); a kernel tree configured before the initramfs was
            # chosen keeps it empty, and linux-rebuild-with-initramfs only recompiles. Seen
            # 2026-11-10: the tree of 'os/build.sh kernel' gave an image whose kernel had no /init.
            if [ -f $linux_dir/.config ] && ! grep -qF 'CONFIG_INITRAMFS_SOURCE=\"\${BR_BINARIES_DIR}/rootfs.cpio\"' $linux_dir/.config; then
                echo 'build: the kernel was configured without the initramfs, reconfiguring'
                make -C $br_out linux-reconfigure
            fi
            $patch_then_record
            # The packages built from the tree (local site) are copied into the build once;
            # Buildroot copies them again only on <pkg>-rebuild (package/pkg-generic.mk, the
            # rsync stamp removed by clean-for-rebuild). Every build takes the tree as it is: that
            # copy is 'rsync -au' (pkg-generic.mk:228), which keeps a file newer in the build
            # folder than in the tree, so each package's folder is removed first (dirclean). Seen
            # 2026-12-01: three files edited in the volume on 2026-11-30 (a diagnosis, never
            # committed) survived every build since and wrote 497 MB of [diag] lines a run.
            make -C $br_out ariel-sdk-dirclean ariel-launcher-dirclean ariel-run-dirclean ariel-init-dirclean
            # The boot loader too: Buildroot patches a package only when it extracts it, and a changed patch
            # would otherwise be left out without a word. Its build takes seconds.
            make -C $br_out ariel-systemd-boot-dirclean
            make -C $br_out ariel-sdk-rebuild ariel-launcher-rebuild ariel-run-rebuild ariel-init-rebuild
            # ariel-firmware's install runs the tree's scripts (os/kernel/*-firmware.sh), which
            # its stamp does not see: reinstall every build (a copy of 9 files).
            make -C $br_out ariel-firmware-reinstall
            # Buildroot's legal-info (manifest.csv, licenses/<pkg>-<version>/, the sources) before the
            # image: post-build.sh installs the target packages' licence texts from it
            # (board/arielos/about-licences.sh; sdk/PROPOSAL-about-data.md 1A). It removes and rewrites
            # $br_out/legal-info each time (Buildroot's legal-info-clean); the downloads come from /dl.
            make -C $br_out legal-info > $br_out/legal-info.log 2>&1 ||
                { tail -n 30 $br_out/legal-info.log; echo 'build: make legal-info failed ($br_out/legal-info.log)'; exit 1; }
            make -C $br_out
            $record_patches
            # (The inputs record is written by cmd_build after this, when the tree did not change.)
            # os/out/ gets the image compressed (the author, 2026-11-12: the raw files took too
            # much room). xz: Rufus decompresses .xz since 2.0 (its ChangeLog), balenaEtcher
            # takes .img.xz. The raw image stays in the build volume, where the tests read it.
            # Level 6 (2026-12-17), not 9: xz -9's 192 MiB blocks under -T0 give the 538 MB image
            # at most 3 threads, -6's 24 MiB blocks all 8 (xz(1), "-T"); a development image.
            # The commit stamp beside the outputs goes first: a build failing below leaves none.
            rm -f /work/out/${img_name%.img}.commit
            xz -T0 -6 -c $br_out/images/$img_name > /work/out/$img_name.xz.tmp
            mv /work/out/$img_name.xz.tmp /work/out/$img_name.xz
            (cd /work/out && sha256sum $img_name.xz > $img_name.xz.sha256)
            # The archive must give back the image the build checked, byte for byte.
            raw=\$(cut -d' ' -f1 $br_out/images/$img_name.sha256)
            back=\$(xz -dc /work/out/$img_name.xz | sha256sum | cut -d' ' -f1)
            [ \"\$raw\" = \"\$back\" ] || { echo \"build: $img_name.xz does not decompress to the image\"; exit 1; }
            # The system alone, for an update without writing the pendrive (ariel-update on the
            # image, TODO/part1-phase6-image.md item 7): the kernel with its initramfs and the CJK fonts after it, the image's
            # ARIEL/SYSTEM/<name>.efi (check-image.py holds the two equal), and its SHA256.
            cp $br_out/images/bzImage /work/out/${img_name%.img}.efi.tmp
            mv /work/out/${img_name%.img}.efi.tmp /work/out/${img_name%.img}.efi
            (cd /work/out && sha256sum ${img_name%.img}.efi > ${img_name%.img}.efi.sha256)
            # The image's own stamp (commit-stamp.sh), copied: os/out says what the image says.
            cp $br_out/target/etc/arielos-commit /work/out/${img_name%.img}.commit
            echo \"build: commit \$(cat /work/out/${img_name%.img}.commit) (/etc/arielos-commit; os/out/${img_name%.img}.commit)\"
            echo \"build: os/out/${img_name%.img}.efi, \$(stat -c %s /work/out/${img_name%.img}.efi) bytes, SHA256 \$(cut -d' ' -f1 /work/out/${img_name%.img}.efi.sha256)\"
            echo \"build: os/out/$img_name.xz, \$(stat -c %s /work/out/$img_name.xz) bytes (the image: \$(stat -c %s $br_out/images/$img_name)), decompresses to SHA256 \$raw\""

builder_id() { docker image inspect --format '{{.Id}}' "$image"; }
test_inputs() {   # the boot test's inputs in this worktree (os/image/test-stamp.sh); empty on error
    # The root as git.exe takes it on Git Bash (D:/...): MSYS_NO_PATHCONV keeps /d/... unconverted.
    bash "$here/image/test-stamp.sh" inputs "$(host_dir .)" "$(builder_id)" || true
}

cmd_build() {
    one_build build
    ccache_ready
    source_lists
    mkdir -p "$here/out"
    local commit; commit="$(need_commit build)" || exit 2
    local inputs; inputs="$(test_inputs)"
    [ -n "$inputs" ] || echo "build: the boot test's inputs could not be hashed; 'os/build.sh test' will not skip this image"
    echo "build: build volume $build_vol, container $kernel_ctr, test inputs ${inputs:0:12}, commit $commit"
    docker run --rm --name "$kernel_ctr" "${limits[@]}" "${volumes[@]}" -v "$host_here/out:/work/out" \
           -e ARIEL_COMMIT="$commit" "$image" bash -c "$build_steps"
    (cd "$here/out" && sha256sum -c "$img_name.xz.sha256" "${img_name%.img}.efi.sha256")
    record_inputs "$inputs"
    record_commit build "$commit" "$os_out/${img_name%.img}.commit"
}

# The inputs the boot test exercises are recorded beside the image only when the tree hashed the
# same before the build and after it: the build copies the tree while it runs, so a file edited
# meanwhile may or may not be in the image, and a record of either hash could bind an untested image
# to a PASS. Only after a successful build (set -e): a failed build leaves no record. An edit undone
# before the end (A, B, A) is not seen. Its control: os/build-test.sh (selftest 24).
record_inputs() {   # $1: the inputs hashed before the build (empty: not hashed, said already)
    local after
    [ -n "$1" ] || return 0
    after="$(test_inputs)"
    if [ "$after" != "$1" ]; then
        echo "build: the tree changed during the build (inputs ${1:0:12} before, ${after:0:12} after): the image records no inputs; the boot test will run"
        return 0
    fi
    run_in "printf '%s\n' '$1' > $br_out/images/$img_name.inputs.tmp && mv $br_out/images/$img_name.inputs.tmp $br_out/images/$img_name.inputs"
}

# The offline boot test (proposal, point 10): QEMU + OVMF in the builder, on copies of the built
# image in the build volume (os/image/qemu-test.sh holds the judgements and the controls). KVM
# when the Docker host has /dev/kvm (Docker Desktop's VM does not), TCG otherwise.
#
# The test takes ~29 min under TCG (1747 s, 2026-12-16), so it is skipped when nothing it exercises
# changed (os/image/test-stamp.sh: the inputs' list and why): the image records the inputs it was
# built from (images/<image>.inputs, cmd_build), a PASS records them in the stamp below, and a run
# is skipped only when the tree's inputs now, the image's and the stamp's are the same. --force
# always runs it. Its controls: os/image/test-stamp-test.sh (selftest 22).
test_stamp=$br_out/ariel-test-pass
cmd_test() {
    local force=0 rec built stamp cur d rc
    case "${1:-}" in --force) force=1 ;; "") ;; *) echo "usage: os/build.sh test [--force]"; exit 2 ;; esac
    one_build test
    rec="$(run_in "test -f $br_out/images/$img_name || exit 3
                   printf 'built=%s\nstamp=%s\n' \"\$(cat $br_out/images/$img_name.inputs 2>/dev/null)\" \"\$(cat $test_stamp 2>/dev/null)\"")" \
        || { echo "test: no image in $build_vol, run 'os/build.sh build' first"; exit 2; }
    built="$(sed -n 's/^built=//p' <<<"$rec")"; stamp="$(sed -n 's/^stamp=//p' <<<"$rec")"
    cur="$(test_inputs)"
    if [ -z "$cur" ]; then d="run: the inputs could not be hashed"
    elif d="$(bash "$here/image/test-stamp.sh" decide "$stamp" "$cur" "$built")" && [ "$force" = 0 ]; then
        echo "test: skipped, $d (stamp $test_stamp in $build_vol); 'os/build.sh test --force' runs it"
        return 0
    fi
    [ "$force" = 1 ] && d="run: --force"
    echo "test: $d; build volume $build_vol, container $test_ctr"
    local kvm=()
    if docker run --rm --device /dev/kvm "$image" test -w /dev/kvm >/dev/null 2>&1; then
        kvm=(--device /dev/kvm)
    fi
    # ARIEL_QEMU_TIMEOUT (seconds to "ready", qemu-test.sh) passes through for a slow host.
    rc=0
    docker run --rm --name "$test_ctr" "${limits[@]}" "${kvm[@]}" "${volumes[@]}" \
           -e ARIEL_QEMU_TIMEOUT="${ARIEL_QEMU_TIMEOUT:-120}" "$image" \
           bash /work/os/image/qemu-test.sh "$br_out/images/$img_name" "$linux_version" || rc=$?
    # a title's disk image mounted by the build's own kernel and busybox (usr/lib/arielos/image-mount)
    docker run --rm --name "$test_ctr" "${limits[@]}" "${kvm[@]}" "${volumes[@]}" "$image" \
           bash /work/os/image/image-mount-test.sh "$br_out" || rc=1
    # a package mounted by this tree's pkg-mount (system/pkg_mount.c) on the same kernel
    docker run --rm --name "$test_ctr" "${limits[@]}" "${kvm[@]}" "${volumes[@]}" "$image" \
           bash /work/os/image/pkg-mount-test.sh "$br_out" || rc=1
    # one installed by ariel_copy, started and ended as the launcher does (shell/launcher/title_image.h)
    docker run --rm --name "$test_ctr" "${limits[@]}" "${kvm[@]}" "${volumes[@]}" "$image" \
           bash /work/os/image/image-install-test.sh "$br_out" || rc=1
    # The stamp: the inputs of the image tested (not the tree's now), written only on a PASS; any
    # other result removes it.
    local s=""
    [ "$rc" != 0 ] || s="$(bash "$here/image/test-stamp.sh" stamp "$built")"
    if [ -n "$s" ]; then
        run_in "printf '%s\n' '$s' > $test_stamp.tmp && mv $test_stamp.tmp $test_stamp"
        echo "test: PASS recorded for inputs ${s:0:12} ($test_stamp)"
    else
        run_in "rm -f $test_stamp"
        [ "$rc" != 0 ] || echo "test: PASS, not recorded (the image records no inputs: built before the record existed)"
    fi
    return "$rc"
}

# The two systems of the boot partition in QEMU (os/image/update-boot-test.sh, its groups of cases run by
# update-lanes.sh). No stamp: it runs when asked. ARIEL_UPDATE_CASES chooses cases ("10 11"), for work on one; a
# result counts with all of them. ARIEL_UPDATE_LANES=1: one QEMU at a time.
# No network: case 15's server is the container itself, and nothing here can reach GitHub.
# Memory: two guests of 4 GiB and their emulators, so 10 GiB unless ARIEL_OS_MEM says another.
cmd_test_update() {
    [ -f "${1:-}" ] || { echo "usage: os/build.sh test-update OLD.img.xz (the published 0.1.0)"; exit 2; }
    local old; old="$(cd "$(dirname "$1")" && { pwd -W 2>/dev/null || pwd; })"
    one_build test-update
    local m="${ARIEL_OS_MEM:-10g}"
    mkdir -p "$here/out/update-boot-test"
    docker run --rm --name "$test_ctr" --memory "$m" --memory-swap "$m" --network none "${volumes[@]}" -v "$old:/work/old:ro" \
           -v "$host_here/out/update-boot-test:/work/log" -e ARIEL_QEMU_TIMEOUT="${ARIEL_QEMU_TIMEOUT:-300}" \
           -e ARIEL_UPDATE_CASES="${ARIEL_UPDATE_CASES:-}" -e ARIEL_UPDATE_LANES="${ARIEL_UPDATE_LANES:-2}" "$image" \
           bash /work/os/image/update-lanes.sh "$br_out/images/$img_name" "$br_out/images/bzImage" \
               "$br_out/host/sbin/sfdisk" "/work/old/${1##*/}" /work/log
}

# The title loader alone, for a hot swap on the running board (`ariel hot`, os/README/board.md
# "Hot swap of ariel-run"): the packages ariel-sdk and ariel-run rebuilt from the tree by the
# image's own recipe (the same make targets as cmd_build), and what the package installs beside it (the
# NID names, the titles' option files) copied with their SHA256 into os/out/hot/; the fonts are not sent. No image is made; the build volume's target tree gets
# the new ariel-run, which the next cmd_build rebuilds anyway. Shares cmd_build's container name, so
# the two never run at once.
cmd_hot() {
    one_build hot
    ccache_ready
    source_lists
    mkdir -p "$here/out/hot"
    local commit; commit="$(need_commit hot)" || exit 2
    docker run --rm --name "$kernel_ctr" "${limits[@]}" "${volumes[@]}" -v "$host_here/out:/work/out" \
           -e ARIEL_COMMIT="$commit" "$image" bash -c \
           "set -e
            [ -d $br_out/build ] || { echo 'hot: no image build in the volume yet: run os/build.sh build once'; exit 2; }
            # dirclean first: the package copy keeps files newer in the volume (cmd_build)
            { make -s -C $br_out ariel-sdk-dirclean ariel-run-dirclean &&
              make -s -C $br_out ariel-sdk-rebuild ariel-run-rebuild; } > /work/out/hot/make.log 2>&1 ||
                { tail -n 30 /work/out/hot/make.log; echo 'hot: the build failed (os/out/hot/make.log)'; exit 1; }
            d=$br_out/target/system/ariel/system
            rm -f /work/out/hot/COMMIT   # the files and their commit change together
            cp \$d/ariel-run /work/out/hot/ariel-run.tmp && mv /work/out/hot/ariel-run.tmp /work/out/hot/ariel-run
            cp \$d/libs/nid_names.tsv /work/out/hot/nid_names.tsv
            rm -rf /work/out/hot/title-options && cp -r \$d/title-options /work/out/hot/title-options
            (cd /work/out/hot && sha256sum ariel-run nid_names.tsv title-options/*.json > SHA256SUMS)
            echo \"\$ARIEL_COMMIT\" > /work/out/hot/COMMIT
            echo \"hot: os/out/hot/ariel-run, \$(stat -c %s /work/out/hot/ariel-run) bytes, SHA256 \$(sha256sum /work/out/hot/ariel-run | cut -d' ' -f1), commit \$ARIEL_COMMIT\""
    record_commit hot "$commit" "$os_out/hot/COMMIT"
}

# The launcher's program alone, for a hot swap on the running board (`ariel hot --launcher`,
# os/README/board.md "Hot swap of the launcher"): the packages ariel-sdk and ariel-launcher rebuilt
# from the tree by the image's own recipe (the same make targets as cmd_build, dirclean first for
# the same reason), and the one file swapped, shell/ariel_launcher, copied with its SHA256 into
# os/out/hot/launcher/ (its own folder: ariel-run's SHA256SUMS and COMMIT stay as they are). The
# package's other files (shader blobs, fonts, titles.conf, the demo programs) are not sent: a change
# to them needs an image. Shares cmd_build's container name, so the builds never run at once.
cmd_hot_launcher() {
    one_build hot-launcher
    ccache_ready
    source_lists
    mkdir -p "$here/out/hot/launcher"
    local commit; commit="$(need_commit hot-launcher)" || exit 2
    docker run --rm --name "$kernel_ctr" "${limits[@]}" "${volumes[@]}" -v "$host_here/out:/work/out" \
           -e ARIEL_COMMIT="$commit" "$image" bash -c \
           "set -e
            o=/work/out/hot/launcher
            [ -d $br_out/build ] || { echo 'hot-launcher: no image build in the volume yet: run os/build.sh build once'; exit 2; }
            { make -s -C $br_out ariel-sdk-dirclean ariel-launcher-dirclean &&
              make -s -C $br_out ariel-sdk-rebuild ariel-launcher-rebuild; } > \$o/make.log 2>&1 ||
                { tail -n 30 \$o/make.log; echo 'hot-launcher: the build failed (os/out/hot/launcher/make.log)'; exit 1; }
            rm -f \$o/SHA256SUMS \$o/COMMIT
            cp $br_out/target/system/ariel/shell/ariel_launcher \$o/ariel_launcher.tmp && mv \$o/ariel_launcher.tmp \$o/ariel_launcher
            (cd \$o && sha256sum ariel_launcher > SHA256SUMS)
            echo \"\$ARIEL_COMMIT\" > \$o/COMMIT
            echo \"hot-launcher: os/out/hot/launcher/ariel_launcher, \$(stat -c %s \$o/ariel_launcher) bytes, SHA256 \$(sha256sum \$o/ariel_launcher | cut -d' ' -f1), commit \$ARIEL_COMMIT\""
    record_commit hot-launcher "$commit" "$os_out/hot/launcher/COMMIT"
}

cmd_shell() {   # holds the build lock while open: a build may be run in it
    one_build shell
    ccache_ready
    source_lists
    # the tree's commit as it is now, for a build made in it (commit-stamp.sh refuses an empty one)
    docker run --rm -it "${limits[@]}" "${volumes[@]}" -e ARIEL_COMMIT="$(tree_commit || true)" "$image" bash
}

# Sourced by os/build-test.sh (its checks of the functions above): definitions only.
if [ "${ARIEL_BUILD_SH_LIB:-}" = 1 ] && [ "${BASH_SOURCE[0]}" != "$0" ]; then return 0; fi

case "${1:-}" in
    image) cmd_image ;;
    selftest) cmd_selftest ;;
    kernel) cmd_kernel ;;
    build) cmd_build ;;
    test) cmd_test "${2:-}" ;;
    test-update) cmd_test_update "${2:-}" ;;
    hot) cmd_hot ;;
    hot-launcher) cmd_hot_launcher ;;
    shell) cmd_shell ;;
    volume-name) os_volume "${2:-}" ;;
    *) sed -n '3,29p' "$0"; exit 2 ;;
esac
