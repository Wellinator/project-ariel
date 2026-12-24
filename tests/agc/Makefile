# SPDX-License-Identifier: MIT
# Project Ariel - Part II test programs (link against the SDK in ../../sdk)
#
# Nothing of a title is built in: the programs read extracted shaders from private/ at run time
# (tools/ps5scan/ps5scan.py shaders --extract).

CC      ?= gcc
PKGS    := libdrm libdrm_amdgpu
SDK     := ../../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -I$(SDK)/include -I.
CFLAGS  += $(shell pkg-config --cflags $(PKGS))
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS)) -lm

PROGS   := agc_cs agc_draw scanout

all: $(PROGS)

$(SDK)/build/libariel.a:
	$(MAKE) -C $(SDK)

agc_cs: agc_cs.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

agc_draw: agc_draw.c ../graphics/texel.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

scanout: scanout.c ../../system/libs/fps_overlay.c ../../system/libs/fps_overlay.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -I../../system/libs -o $@ scanout.c ../../system/libs/fps_overlay.c $(LDLIBS)

check: all

clean:
	rm -f $(PROGS)

.PHONY: all check clean
