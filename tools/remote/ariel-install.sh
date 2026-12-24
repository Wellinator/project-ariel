#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - post-extraction step on the board: restore executable bits
# (a tar created on Windows does not preserve +x).
#   ariel-install.sh <extracted directory>
set -eu
D="${1:?usage: ariel-install.sh <dir>}"
find "$D" -type f -name '*.sh' -exec chmod +x {} +
# the command line's launcher (./ariel) and its program
chmod +x "$D/ariel" "$D/tools/ariel.py" 2>/dev/null || true
# ELF binaries built on the PC (e.g. samples/hello/ariel_hello)
find "$D" -type f -not -path '*/.git/*' -size -64M -print0 |
while IFS= read -r -d '' f; do
    if [ "$(head -c 4 "$f" | od -An -c | tr -d ' ')" = '177ELF' ]; then
        chmod +x "$f"
    fi
done
