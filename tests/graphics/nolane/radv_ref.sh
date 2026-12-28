#!/bin/sh
# SPDX-License-Identifier: MIT
# Project Ariel - writes nolane/radv_mrt5_{preamble,main}.hex: RADV's command buffer for nolane_test's draw with five
# color targets, a D32 depth target and a killing pixel shader, 512 x 512, on the gfx1013 drm-shim.
#   sh tests/graphics/nolane/radv_ref.sh OUT_DIR        (from the repository's root, in ariel-mesa:26.2.6-f44)
# It builds a copy of tools/radv_draw_ref/radv_draw_ref.c in a temporary folder with four more color attachments
# (radv_mrt.py); the tool itself is not changed. NGG passthrough and no HTILE, as nolane_test: nonggc, nohiz.
set -e
r=$PWD; out=$(cd "$1" && pwd); t=$(mktemp -d)
python3 "$r/tests/graphics/nolane/radv_mrt.py" "$r/tools/radv_draw_ref/radv_draw_ref.c" "$t/ref.c"
gcc -O1 -std=gnu11 -Wall -Wextra -o "$t/ref" "$t/ref.c" -lvulkan
glslangValidator -V --target-env vulkan1.3 -S vert -o "$t/vs.spv" "$r/tests/graphics/tri_uv.vert" > /dev/null
glslangValidator -V --target-env vulkan1.3 -S frag -o "$t/fs.spv" "$r/tests/graphics/nolane/radv_mrt5.frag" > /dev/null
RADV_DEBUG=nonggc,nohiz,dumpibs,noibchaining LD_PRELOAD=$ARIEL_DRM_SHIM AMDGPU_GPU_ID=gfx1013 \
	"$t/ref" "$t/vs.spv" "$t/fs.spv" --depth d32 --size 512x512 2> "$t/ibs.txt" | grep -v '^\[dev\]'
python3 "$r/tools/radv_draw_ref/ib_extract.py" "$t/ibs.txt" "$out/radv_mrt5"
rm -rf "$t"
