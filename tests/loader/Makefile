# SPDX-License-Identifier: MIT
# Project Ariel - Part III test programs (link against the SDK in ../../sdk)
#
# Nothing of a title is built in.

CC      ?= gcc
PKGS    := libdrm libdrm_amdgpu
SDK     := ../../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -I$(SDK)/include -I.
CFLAGS  += $(shell pkg-config --cflags $(PKGS))
# position independent: a native title wants the low addresses (a non-PIE program sits at 0x400000)
CFLAGS  += -fPIE
LDFLAGS += -pie
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS)) -lm

PROGS   := same_va tls_layout tls_layout_control

all: $(PROGS)

$(SDK)/build/libariel.a:
	$(MAKE) -C $(SDK)

same_va: same_va.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LDLIBS)

tls_layout: tls_layout.c
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ $<

tls_layout_control: tls_layout.c
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -DARIEL_TLS_SECOND -o $@ $<

check: all
	./tls_layout
	./tls_layout_control


clean:
	rm -f $(PROGS)

.PHONY: all check clean
