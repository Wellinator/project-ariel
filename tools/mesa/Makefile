# SPDX-License-Identifier: MIT
# Project Ariel - copies tools built by the pinned Mesa (docker/mesa/Dockerfile) into the repo,
# so the LAN bench deploys them to the board. Run inside ariel-mesa:
#   docker run --rm -v <repo>:/work -w /work ariel-mesa:26.2.6-f44 make -C tools/mesa
# amdgpu_dump_states: read-only AMDGPU_INFO queries on the render node (no submission);
# its output is the drm-shim device entry for a real GPU (here: the BC-250, gfx1013).
all: amdgpu_dump_states

amdgpu_dump_states: /opt/mesa/bin/amdgpu_dump_states
	install -m 0755 $< $@

clean:
	rm -f amdgpu_dump_states

.PHONY: all clean
