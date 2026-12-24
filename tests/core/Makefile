# SPDX-License-Identifier: MIT
# Project Ariel - Phase 1 test programs (link against the SDK in ../../sdk)

CC      ?= gcc
PKGS    := libdrm libdrm_amdgpu
SDK     := ../../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -I$(SDK)/include
CFLAGS  += $(shell pkg-config --cflags $(PKGS))
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS)) -lm

PROGS   := heap_test cmdbuf_test ring_test flip_test ctxstate_probe

all: $(PROGS)

$(SDK)/build/libariel.a: FORCE
	$(MAKE) -C $(SDK)

%: %.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

# Off the board: every case of ctxstate_probe records its IB (no device), and the case "full"
# holds the console's sizes for operations 3 and 2 (sdk/PROPOSAL-context-state.md).
check: all
	@for c in readback clear cond-exec push-pop pushclear-pop cc op1-op2 op3-op2 atomic block block-int full op3-op2-nocc full-nocc push-2sub; do \
		./ctxstate_probe --words $$c > /dev/null || { echo "ctxstate_probe --words $$c failed"; exit 1; }; done
	@./ctxstate_probe --words full | tail -n 1
	@./ctxstate_probe --words full-nocc | tail -n 1
	@./ctxstate_probe --words push-2sub | tail -n 1

clean:
	rm -f $(PROGS)
	$(MAKE) -C $(SDK) clean

FORCE:
.PHONY: all check clean FORCE
