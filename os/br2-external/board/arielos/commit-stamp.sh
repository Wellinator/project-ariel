#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The image's commit stamp (the board only moves forward, docs/DECISIONS.md 2026-12-17, step A):
# writes $ARIEL_COMMIT, the tree's `git describe --always --dirty` computed on the host by
# os/build.sh (the builder has no .git), into TARGET/etc/arielos-commit, mode 0644, so anyone on the
# board reads which commit the running image was built from (ariel-run's log and stop.txt,
# `ariel status`). Run by post-build.sh with the target directory as $1. A missing, empty or
# malformed value fails the build: an image never carries an empty or invented stamp. The old file
# is removed first (the target tree outlives a build). Its controls: os/image/commit-stamp-test.sh.
set -euo pipefail
target="${1:?usage: commit-stamp.sh TARGET_DIR}"
f="$target/etc/arielos-commit"
rm -f "$f" "$f.tmp"
c="${ARIEL_COMMIT:-}"
if ! [[ "$c" =~ ^[0-9A-Za-z._-]{1,64}$ ]]; then
    echo "commit-stamp: ARIEL_COMMIT '${c}' is not a git describe name (os/build.sh passes it): no image without its commit" >&2
    exit 1
fi
mkdir -p "$target/etc"
printf '%s\n' "$c" > "$f.tmp"
chmod 0644 "$f.tmp"
mv "$f.tmp" "$f"
