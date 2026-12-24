# SPDX-License-Identifier: MIT
# Project Ariel - RADV descriptor reference (see radv_desc_ref.c). Builds and runs in ariel-mesa:
#   make -C tools/radv_desc_ref          build
#   make -C tools/radv_desc_ref update   run RADV (drm-shim gfx1013) and write
#                                        tests/graphics/desc_ref/radv_desc*.txt (versioned)

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra
LDLIBS  += -lvulkan -lz
GPU_ID  ?= gfx1013
REF     := ../../tests/graphics/desc_ref

all: radv_desc_ref

radv_desc_ref: radv_desc_ref.c ../texc/tex_pattern.h
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

update: radv_desc_ref
	mkdir -p $(REF)
	LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) ./radv_desc_ref > $(REF)/radv_desc.txt
	# Phase 3 step 4c: a depth target's sampled-image descriptor, without HTILE (as the SDK's)
	RADV_DEBUG=nohiz LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) ./radv_desc_ref --depth \
		> $(REF)/radv_desc_depth.txt
	# sdk/PROPOSAL-htile.md: the same descriptors with RADV's default (TC-compatible) HTILE
	LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) ./radv_desc_ref --depth > $(REF)/radv_desc_depth_htile.txt
	# sdk/PROPOSAL-mips-tiling.md step 1: mip chains, linear and tiled (host image copy is
	# experimental on GFX10; the tiled images use it so that RADV's tile swizzle is 0)
	RADV_EXPERIMENTAL=hic LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) ./radv_desc_ref --tex 		> $(REF)/radv_desc_tex.txt

clean:
	rm -f radv_desc_ref

.PHONY: all update clean
