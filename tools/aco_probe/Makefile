# SPDX-License-Identifier: MIT
# Project Ariel - ACO probe (see aco_probe.c). Builds in ariel-dev or ariel-mesa.
#   make -C tools/aco_probe
#   make -C tools/aco_probe run [GPU_ID=gfx1013|navi10]   # offline, inside ariel-mesa (drm-shim)

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra
LDLIBS  += -lvulkan
GPU_ID  ?= gfx1013

all: aco_probe fill.spv

aco_probe: aco_probe.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

fill.spv: fill.comp
	glslangValidator -V --target-env vulkan1.3 -o $@ $<

run: all
	LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) ./aco_probe fill.spv --device RADV

clean:
	rm -f aco_probe fill.spv

.PHONY: all run clean
