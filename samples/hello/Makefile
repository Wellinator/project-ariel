# SPDX-License-Identifier: MIT
# Project Ariel - Phase 0
# Requires: gcc, make, pkg-config, libdrm-devel (provides libdrm and libdrm_amdgpu)

CC      ?= gcc
PKGS    := libdrm libdrm_amdgpu
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter
CFLAGS  += $(shell pkg-config --cflags $(PKGS))
LDLIBS  += $(shell pkg-config --libs $(PKGS))

ariel_hello: ariel_hello.c pm4.h
	$(CC) $(CFLAGS) -o $@ ariel_hello.c $(LDLIBS)

clean:
	rm -f ariel_hello

.PHONY: clean
