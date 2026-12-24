# SPDX-License-Identifier: MIT
# Project Ariel - Phase 2 test programs (link against the SDK in ../../sdk)
#
# Shaders are assembled offline with LLVM for gfx1013 and embedded as C arrays:
#   fill.s --llvm-mc--> fill.o --llvm-objcopy .text--> fill.bin --od--> fill_bin.h
# fill.lst is the disassembly (llvm-objdump --mcpu=gfx1013), for cross-checking.
# fill.asb is the shader blob (code + fill.json metadata, tools/asb_pack.py), the
# form the SDK loads at run time (sdk/include/ariel/shader.h). fill_v1.asb is the
# same shader as a version 1 blob (the loader must keep accepting it).
#
# Step 4: the same fill compiled by LLVM from OpenCL C:
#   fill_cl.cl --clang/ld.lld--> fill_cl.co (code object) --asb_pack.py --elf--> fill_cl.asb
# fill_cl_cu.asb is identical except RSRC1.WGP_MODE cleared (WGP vs CU measurement).

CC      ?= gcc
PKGS    := libdrm libdrm_amdgpu
SDK     := ../../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -I$(SDK)/include -I.
CFLAGS  += $(shell pkg-config --cflags $(PKGS))
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS))

MCPU    := gfx1013
MCFLAGS := -triple=amdgcn-amd-amdhsa -mcpu=$(MCPU) -mattr=+wavefrontsize64

CLFLAGS := -x cl -cl-std=CL2.0 -target amdgcn-amd-amdhsa -mcpu=$(MCPU) -mwavefrontsize64 -nogpulib -O2 \
           -cl-kernel-arg-info
# -cl-kernel-arg-info: .type_name in the metadata, which asb_pack.py --args checks (.text unchanged)

PROGS   := compute_test set_base_test lds_aperture_test blob_test hwid_test hwid_selftest wgp_health_test wgp_health_selftest
BLOBS   := fill.asb fill_v1.asb fill_lock.asb fill_cl.asb fill_cl_cu.asb fill_aco.asb
# ACO (tools/shaderc, built in ariel-mesa): its output is versioned in aco/, so this image
# (no Mesa) can pack it; `make -C tools/shaderc test` checks it is reproducible.
# Step 5: hwid.s, one wave (CU mode) or four waves (CU / WGP mode) per workgroup
HWID    := hwid_w1_cu.asb hwid_w4_cu.asb hwid_w4_wgp.asb
# Power track S11: per-WGP health test (wgp_health.s, four waves per workgroup, CU mode)
HEALTH  := wgp_health_w4_cu.asb

# The blobs are run-time data files (shipped from the tree as built here), never a program's
# prerequisite: ArielOS's board build (tools/ariel.py os_build_script) remakes the programs with
# `make -B` in ariel-os-builder, which has no llvm-mc, llvm-objcopy or tools/asb_pack.py. The one
# generated header a program includes, fill_bin.h, is a prerequisite only where llvm-mc exists;
# there `make -B` takes the copy built here. So `all` makes the generated files first.
HAVE_LLVM := $(shell command -v llvm-mc 2>/dev/null)
FILL_H  := $(if $(HAVE_LLVM),fill_bin.h)
LDSAP_H := $(if $(HAVE_LLVM),lds_aperture_bin.h)

all: fill_bin.h lds_aperture_bin.h $(BLOBS) $(HWID) $(HEALTH) $(PROGS) fill.lst fill_cl.lst hwid.lst wgp_health.lst

# CPU-only selftests (no GPU, no SDK): the judges' controls; where llvm-mc exists, also the
# versioned health code against its source (check-llvm-bin)
check: hwid_selftest wgp_health_selftest $(if $(HAVE_LLVM),check-llvm-bin)
	./hwid_selftest
	./wgp_health_selftest

# The health test's code as llvm-mc made it from wgp_health.s, versioned in llvm/ (the pattern of
# aco/'s ACO outputs): ArielOS's image runs the test at the end of its bring-up
# (sdk/PROPOSAL-cu-map-boot.md, "Step 3 as built", point 4) and its builder has no AMDGPU
# assembler, so the blob is packed from this file there and here alike. check-llvm-bin assembles
# the source again and compares byte for byte; its control appends one s_nop to the source, which
# must make the comparison fail.
WGP_HEALTH_BIN := llvm/wgp_health.bin
wgp_health_w4_cu.asb: $(WGP_HEALTH_BIN) wgp_health_w4_cu.json ../../tools/asb_pack.py
	python3 ../../tools/asb_pack.py --code $(WGP_HEALTH_BIN) --meta wgp_health_w4_cu.json --out $@

check-llvm-bin: wgp_health.bin
	cmp wgp_health.bin $(WGP_HEALTH_BIN)
	@echo "[llvm-bin] $(WGP_HEALTH_BIN) equals wgp_health.s assembled by $$(llvm-mc --version | sed -n 's/.*LLVM version //p')"
	@{ cat wgp_health.s; printf '\ts_nop 0\n'; } > llvm_ctl.s; \
	llvm-mc $(MCFLAGS) -filetype=obj -o llvm_ctl.o llvm_ctl.s && \
	llvm-objcopy -O binary --only-section=.text llvm_ctl.o llvm_ctl.bin; \
	if cmp -s llvm_ctl.bin $(WGP_HEALTH_BIN); then echo "[bad] control: one s_nop more compares equal"; \
	rm -f llvm_ctl.s llvm_ctl.o llvm_ctl.bin; exit 1; fi; rm -f llvm_ctl.s llvm_ctl.o llvm_ctl.bin; \
	echo "[llvm-bin] control: the source with one s_nop more differs, as it must"

hwid_%.asb: hwid.bin hwid_%.json ../../tools/asb_pack.py
	python3 ../../tools/asb_pack.py --code hwid.bin --meta hwid_$*.json --out $@

%.o: %.s
	llvm-mc $(MCFLAGS) -filetype=obj -o $@ $<

%.bin: %.o
	llvm-objcopy -O binary --only-section=.text $< $@

%.asb: %.bin %.json ../../tools/asb_pack.py
	python3 ../../tools/asb_pack.py --code $< --meta $*.json --out $@

# Control for the safety lock in compute_test: same code, metadata says 8 VGPRs.
fill_lock.asb: fill.bin fill_lock.json ../../tools/asb_pack.py
	python3 ../../tools/asb_pack.py --code fill.bin --meta fill_lock.json --out $@

fill_aco.asb: aco/fill_aco.bin aco/fill_aco.json ../../tools/asb_pack.py
	python3 ../../tools/asb_pack.py --code aco/fill_aco.bin --meta aco/fill_aco.json --out $@

fill_v1.asb: fill.bin fill_v1.json ../../tools/asb_pack.py
	python3 ../../tools/asb_pack.py --code fill.bin --meta fill_v1.json --out $@

fill_cl.co: fill_cl.cl
	clang $(CLFLAGS) $< -o $@

fill_cl.asb: fill_cl.co ../../tools/asb_pack.py
	python3 ../../tools/asb_pack.py --elf $< --kernel ariel_fill --args ptr,u32 --out $@

fill_cl_cu.asb: fill_cl.co ../../tools/asb_pack.py
	python3 ../../tools/asb_pack.py --elf $< --kernel ariel_fill --args ptr,u32 --cu-mode --out $@

%.lst: %.o
	llvm-objdump -d --mcpu=$(MCPU) --mattr=+wavefrontsize64 $< > $@

fill_cl.lst: fill_cl.co
	llvm-objdump -d --mcpu=$(MCPU) --mattr=+wavefrontsize64 $< > $@

# C array of little-endian dwords (the image has no xxd).
%_bin.h: %.bin
	{ echo "/* Generated from $*.s by tests/compute/Makefile. Do not edit. */"; \
	  echo "static const uint32_t $*_code[] = {"; \
	  od -An -v -tx4 $< | sed 's/\([0-9a-f]\{8\}\)/0x\1,/g'; \
	  echo "};"; } > $@

$(SDK)/build/libariel.a: FORCE
	$(MAKE) -C $(SDK)

compute_test: compute_test.c $(FILL_H) $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

# title F 2026-12-18: SET_BASE's indirect base per shader type (tests/plans/compute-setbase.tests)
set_base_test: set_base_test.c $(FILL_H) $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

# title F 2026-12-23: the flat LDS / private apertures (tests/plans/compute-ldsaperture.tests)
lds_aperture_test: lds_aperture_test.c $(LDSAP_H) $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

blob_test: blob_test.c $(FILL_H) $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

hwid_test: hwid_test.c hwid_analyze.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

# CPU only: no SDK, no libdrm
hwid_selftest: hwid_selftest.c hwid_analyze.h
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -o $@ $<

# fmaf() from libm; no -ffast-math anywhere (the reference must be IEEE)
wgp_health_test: wgp_health_test.c wgp_health_analyze.h hwid_analyze.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS) -lm

wgp_health_selftest: wgp_health_selftest.c wgp_health_analyze.h hwid_analyze.h
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -o $@ $< -lm

clean:
	rm -f $(PROGS) *.o *.co *.bin *_bin.h *.lst *.asb
	$(MAKE) -C $(SDK) clean

FORCE:
.PHONY: all check check-llvm-bin clean FORCE
.PRECIOUS: %.o %.bin
