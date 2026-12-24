# SPDX-License-Identifier: MIT
# Project Ariel SDK - static library libariel.a
# Requires: gcc, make, pkg-config, libdrm-devel

CC      ?= gcc
AR      ?= ar
PKGS    := libdrm libdrm_amdgpu
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Iinclude
# position independent, so PIE programs link it too (part3: a native title wants the low addresses)
CFLAGS  += -fPIE
CFLAGS  += $(shell pkg-config --cflags $(PKGS))

SRCS    := src/device.c src/heap.c src/cmdbuf.c src/ring.c src/display.c src/compute.c src/shader.c src/gfx.c src/draw.c src/desc.c src/texture.c src/pad.c src/audio.c
OBJS    := $(SRCS:src/%.c=build/%.o)

build/libariel.a: $(OBJS)
	$(AR) rcs $@ $^

build/%.o: src/%.c $(wildcard include/ariel/*.h) | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/draw.o: src/initial_ctx.h

build:
	mkdir -p build

# board-free tests (sdk/PROPOSAL-display-flip-bound.md: the flip's deadline, a fake page flip)
build/test_display_flip: test_display_flip.c build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< -Wl,--wrap=drmModePageFlip build/libariel.a $(shell pkg-config --libs $(PKGS))

check: build/test_display_flip
	./build/test_display_flip

clean:
	rm -rf build

.PHONY: clean check
