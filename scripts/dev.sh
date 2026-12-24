#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - enter the development container (Linux / BC-250)
# Uses podman if present (Bazzite ships it), otherwise docker.
#
#   ./scripts/dev.sh                     # interactive shell in /work
#   ./scripts/dev.sh make -C samples/hello      # run one command and exit
#   REBUILD=1 ./scripts/dev.sh           # rebuild the image
#   GPU=1 ./scripts/dev.sh ...           # pass /dev/dri through (e.g. the --no-kms test inside the container)
#
# Default FEDORA = the host's version, so binaries also run outside the container.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# Optional local settings (never versioned). Variables already exported win.
if [[ -f "$ROOT/.env" ]]; then
    while IFS='=' read -r k v; do
        [[ "$k" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] || continue
        v="${v%\"}"; v="${v#\"}"; v="${v%\'}"; v="${v#\'}"
        if [[ -z "${!k:-}" ]]; then export "$k=$v"; fi
    done < <(grep -vE '^\s*(#|$)' "$ROOT/.env" | sed 's/^\s*//;s/\s*=\s*/=/')
fi
ENGINE="$(command -v podman || command -v docker)"
FEDORA="${FEDORA:-${ARIEL_FEDORA:-$( (rpm -E %fedora 2>/dev/null) || echo 44)}}"
IMAGE="ariel-dev:f${FEDORA}"

if [[ "${REBUILD:-0}" == 1 ]] || ! "$ENGINE" image inspect "$IMAGE" >/dev/null 2>&1; then
    "$ENGINE" build -t "$IMAGE" --build-arg "FEDORA_VERSION=${FEDORA}" "$ROOT/docker"
fi

ARGS=(run --rm -v "$ROOT:/work:Z" -w /work)
if [[ "${GPU:-0}" == 1 ]]; then
    ARGS+=(--device /dev/dri)
    # rootless podman: keep the user's 'render' group inside the container
    if [[ "$ENGINE" == *podman ]]; then ARGS+=(--group-add keep-groups); fi
fi

if [[ $# -gt 0 ]]; then
    exec "$ENGINE" "${ARGS[@]}" "$IMAGE" "$@"
else
    exec "$ENGINE" "${ARGS[@]}" -it "$IMAGE" bash
fi
