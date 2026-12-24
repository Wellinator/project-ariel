# SPDX-License-Identifier: MIT
# Project Ariel - Phase 4 (preparation): ALU-heavy compute, ACO vs LLVM (README.md)
#
# Three blobs of the same kernel, the same 20-byte argument block:
#   alu_aco.asb        ACO, GLSL fma (split: v_mad_f32)   from aco/alu_aco.{bin,json}
#   alu_aco_fused.asb  ACO, OpFmaKHR (fused: v_fma_f32)   from aco/alu_aco_fused.{bin,json}
#   alu_aco_denorm.asb ACO, GLSL fma + DenormPreserve (fused; FLOAT_MODE 0xf0), aco/alu_aco_denorm.*
#   alu_cl.asb         LLVM, OpenCL fma (fused)           alu_cl.cl -> alu_cl.co -> asb_pack --elf
# and the power track's clocked build (S3b, research/bc250-power-clock-under-load.md), a 32-byte block:
#   alu_aco_clock.asb  ACO, alu_aco + s_memtime / s_memrealtime around the loop, aco/alu_aco_clock.*
# LDS (shared memory + barriers; one 12-byte argument block, 256-thread workgroups):
#   lds_aco.asb          ACO, 1 KiB of LDS, CU mode (RADV's rule with LDS)
#   lds_aco_big.asb      ACO, 32 KiB, CU mode
#   lds_aco_big_wgp.asb  ACO, 32 KiB, compiled for WGP mode (shaderc --wgp)
#   lds_cl_big.asb       LLVM, 32 KiB (LLVM keeps WGP mode with LDS)
#   lds_cl_big_cu.asb    the same LLVM code in CU mode (asb_pack --cu-mode: WGP -> CU, inferred safe)
#   ctl/ctl_lds_under.asb  control: the 32 KiB code with 512 bytes allocated (make_controls.py)
# The ACO outputs are versioned in aco/ (this image has no Mesa); tools/shaderc `make test`
# (ariel-mesa) checks they are reproducible, `make update` rewrites them.
#
#   make            programs + blobs
#   make check      CPU only: reference self-test, blob checks, interface locks, static comparison,
#                   the timestamp packets against RADV's (ts_ib_test), telemetry / CSV / cutoff (tele_test)

CC      ?= gcc
PKGS    := libdrm libdrm_amdgpu
SDK     := ../../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -ffp-contract=off -I$(SDK)/include -I.
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS)) -lm

MCPU    := gfx1013
CLFLAGS := -x cl -cl-std=CL2.0 -target amdgcn-amd-amdhsa -mcpu=$(MCPU) -mwavefrontsize64 -nogpulib -O2 \
           -cl-kernel-arg-info
PACK    := python3 ../../tools/asb_pack.py

PROGS   := alu_test alu_selftest lds_test ts_ib_test tele_test tele_run inst_test cubes cubes_kms overdraw clk_test clksw_test smuclk_test smc1_selftest pm_sample pc_sample
BLOBS   := alu_aco.asb alu_aco_fused.asb alu_aco_denorm.asb alu_cl.asb
LDSB    := lds_aco.asb lds_aco_big.asb lds_aco_big_wgp.asb lds_cl_big.asb lds_cl_big_cu.asb
# instanced cubes (sdk/PROPOSAL-instancing.md step 4): the VS from aco/ (tools/shaderc make update),
# phase 3's textured pixel shader from its versioned ACO output
INSTB   := cube_inst_vs.asb tri_tex_fs.asb
# the same VS in RADV's NGG configuration (128 per subgroup, WGP mode) and as the legacy VS: the
# A/B timing of tests/plans/perf-final.tests (cubes --vs)
INSTB   += cube_inst_vs_radv.asb cube_inst_vs_legacy.asb
# full-screen overdraw: phase 3's flat-color triangle, from its versioned ACO outputs
ODB     := tri_vs.asb tri_fs.asb
# the power track's clock sensor (research/bc250-ps5-power-model.md section 10): hand-written clk.s,
# one wave per workgroup, CU mode
CLKB    := clk_w1.asb
# the ALU kernel with the sensor's reads around its loop (S3b): alu_test --clock only
CLKLB   := alu_aco_clock.asb
# S7's LDS and memory loads in the same interface (research/bc250-power-characterization.md 5.1;
# lds.comp -DARIEL_CLOCK, mem.comp): pm_sample --load's other blobs
CLKLB   += lds_aco_clock.asb mem_aco_clock.asb
# S4's sampler (research/bc250-power-clock-switch/design.md): hand-written clksw.s, clk.s's loop, one wave
# per workgroup, CU mode
CLKSWB  := clksw_w1.asb
MCFLAGS := -triple=amdgcn-amd-amdhsa -mcpu=$(MCPU) -mattr=+wavefrontsize64

all: $(PROGS) $(BLOBS) $(LDSB) $(INSTB) $(ODB) $(CLKB) $(CLKLB) $(CLKSWB) clk.lst clksw.lst ctl/ctl_lds_under.asb ../compute/blob_test

# clk.s --llvm-mc--> clk.o --llvm-objcopy .text--> clk.bin --asb_pack.py + clk_w1.json--> clk_w1.asb
# (the rules of tests/compute/Makefile for hwid.s)
clk.o: clk.s
	llvm-mc $(MCFLAGS) -filetype=obj -o $@ $<

clk.bin: clk.o
	llvm-objcopy -O binary --only-section=.text $< $@

clk.lst: clk.o
	llvm-objdump -d --mcpu=$(MCPU) --mattr=+wavefrontsize64 $< > $@

clk_w1.asb: clk.bin clk_w1.json ../../tools/asb_pack.py
	$(PACK) --code clk.bin --meta clk_w1.json --out $@

clk_test: clk_test.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# clksw.s -> clksw.o -> clksw.bin -> clksw_w1.asb (clk.s's rules)
clksw.o: clksw.s
	llvm-mc $(MCFLAGS) -filetype=obj -o $@ $<

clksw.bin: clksw.o
	llvm-objcopy -O binary --only-section=.text $< $@

clksw.lst: clksw.o
	llvm-objdump -d --mcpu=$(MCPU) --mattr=+wavefrontsize64 $< > $@

clksw_w1.asb: clksw.bin clksw_w1.json ../../tools/asb_pack.py
	$(PACK) --code clksw.bin --meta clksw_w1.json --out $@

clksw_test: clksw_test.c clksw_common.h clksw_sampler.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# S6 (research/bc250-power-telemetry-reading.md section 9): the debugfs reader (the device for the
# TSC only; --sampler, amendment 3: S4's sampler with the reads inside it) and the pm_metrics sampler
# (linked with the SDK since --load, amendment 2 B1: its ALU dispatch; the other modes open no device)
smuclk_test: smuclk_test.c clksw_common.h clksw_sampler.h smuclk_common.h smc1_compose.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# CPU only: the SMC1 mode-3 composer's round trip (smc1_roundtrip.py); the SDK's headers for
# clksw_sampler.h's constants and structs, nothing linked
smc1_selftest: smc1_selftest.c smc1_compose.h smuclk_common.h clksw_sampler.h clksw_common.h
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $<

pm_sample: pm_sample.c alu_ref.h clk_kernels.h pc_regs.h clksw_common.h smuclk_common.h telemetry.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# S7's perf-counter sampler (research/bc250-power-characterization.md 4.2, 5.1); its register
# sequence in pc_regs.h (shared with pm_sample --counters)
pc_sample: pc_sample.c pc_regs.h clksw_common.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# the control blob of clk_test --expect-refusal: hwid.s's, the same 16-byte argument block
../compute/hwid_w1_cu.asb: FORCE
	$(MAKE) -C ../compute hwid_w1_cu.asb

cube_inst_vs.asb: aco/cube_inst_vs.bin aco/cube_inst_vs.json ../../tools/asb_pack.py
	$(PACK) --code aco/cube_inst_vs.bin --meta aco/cube_inst_vs.json --out $@

cube_inst_vs_%.asb: aco/cube_inst_vs_%.bin aco/cube_inst_vs_%.json ../../tools/asb_pack.py
	$(PACK) --code aco/cube_inst_vs_$*.bin --meta aco/cube_inst_vs_$*.json --out $@

tri_vs.asb: ../graphics/aco/tri_vs.bin ../graphics/aco/tri_vs.json ../../tools/asb_pack.py
	$(PACK) --code ../graphics/aco/tri_vs.bin --meta ../graphics/aco/tri_vs.json --out $@

tri_fs.asb: ../graphics/aco/tri_fs.bin ../graphics/aco/tri_fs.json ../../tools/asb_pack.py
	$(PACK) --code ../graphics/aco/tri_fs.bin --meta ../graphics/aco/tri_fs.json --out $@

tri_tex_fs.asb: ../graphics/aco/tri_tex_fs.bin ../graphics/aco/tri_tex_fs.json ../../tools/asb_pack.py
	$(PACK) --code ../graphics/aco/tri_tex_fs.bin --meta ../graphics/aco/tri_tex_fs.json --out $@

inst_test: inst_test.c inst_ref.h ../graphics/cube_ref.h ../graphics/tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# the second workload: full-screen overdraw (fill rate), opaque and MAX-blended
overdraw: overdraw.c overdraw_scene.h ../graphics/blend_ref.h frame_csv.h telemetry.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -pthread $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS) -pthread

# the first workload: thousands of instanced cubes, one draw against one draw per cube
cubes: cubes.c cubes_scene.h inst_ref.h frame_csv.h telemetry.h ../graphics/cube_ref.h ../graphics/tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -pthread $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS) -pthread

# the cubes on screen: a load demonstration (tests/plans/perf-kms.tests)
cubes_kms: cubes_kms.c cubes_scene.h inst_ref.h frame_csv.h telemetry.h ../graphics/frame_dump.h ../graphics/cube_ref.h ../graphics/tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -pthread $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS) -pthread

lds_cl_big.co: lds_cl.cl
	clang $(CLFLAGS) -DLDS_WORDS=8192 $< -o $@ 2> /dev/null

lds_cl_big.asb: lds_cl_big.co ../../tools/asb_pack.py
	$(PACK) --elf $< --kernel ariel_lds --args ptr,u32 --out $@

lds_cl_big_cu.asb: lds_cl_big.co ../../tools/asb_pack.py
	$(PACK) --elf $< --kernel ariel_lds --args ptr,u32 --cu-mode --out $@

lds_%.asb: aco/lds_%.bin aco/lds_%.json ../../tools/asb_pack.py
	$(PACK) --code aco/lds_$*.bin --meta aco/lds_$*.json --out $@

mem_%.asb: aco/mem_%.bin aco/mem_%.json ../../tools/asb_pack.py
	$(PACK) --code aco/mem_$*.bin --meta aco/mem_$*.json --out $@

ctl/ctl_lds_under.asb: make_controls.py aco/lds_aco_big.bin aco/lds_aco_big.json aco/alu_aco.bin aco/alu_aco.json
	mkdir -p ctl && python3 make_controls.py ctl

# CPU only: ariel_cmd_write_timestamp() = RADV's vkCmdWriteTimestamp2 (radv_ref/ from tools/radv_draw_ref
# `make timestamp`); links the SDK for the recorder only, never opens the GPU
ts_ib_test: ts_ib_test.c radv_ref/ts_main.hex $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# CPU: telemetry.h + frame_csv.h against a fake sysfs (no SDK); tele_run: the board's sampler
tele_test: tele_test.c telemetry.h frame_csv.h
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -pthread -o $@ $< -pthread

tele_run: tele_run.c telemetry.h
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -pthread -o $@ $< -pthread

lds_test: lds_test.c lds_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

alu_cl.co: alu_cl.cl
	clang $(CLFLAGS) -Rpass-analysis=kernel-resource-usage $< -o $@ 2> alu_cl.remarks
	@grep -E "VGPRs:|TotalSGPRs:|Occupancy" alu_cl.remarks | sed 's/.*remark: /llvm: /'

alu_cl.asb: alu_cl.co ../../tools/asb_pack.py
	$(PACK) --elf $< --kernel ariel_alu --args ptr,u32,u32,f32 --out $@

alu_%.asb: aco/alu_%.bin aco/alu_%.json ../../tools/asb_pack.py
	$(PACK) --code aco/alu_$*.bin --meta aco/alu_$*.json --out $@

$(SDK)/build/libariel.a: FORCE
	$(MAKE) -C $(SDK)

alu_test: alu_test.c alu_ref.h clk_kernels.h calib.h ts_pair.h frame_csv.h telemetry.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# CPU only: no SDK, no libdrm
alu_selftest: alu_selftest.c alu_ref.h calib.h ts_pair.h
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -ffp-contract=off -o $@ $< -lm

../compute/blob_test: FORCE
	$(MAKE) -C ../compute blob_test

check: alu_selftest alu_test lds_test ts_ib_test tele_test tele_run inst_test cubes cubes_kms overdraw clk_test $(BLOBS) $(LDSB) $(INSTB) $(ODB) \
	  $(CLKB) $(CLKLB) $(CLKSWB) clksw_test smuclk_test smc1_selftest pm_sample pc_sample ctl/ctl_lds_under.asb ../compute/blob_test ../compute/hwid_w1_cu.asb
	./alu_selftest
	@# instanced cubes: the references of the board plan and the controls' predictions
	./inst_test --ref-only --instances 16 --iters 4 | tail -2
	./inst_test --ref-only --instances 16 --first-instance 5 --iters 4 | tail -2
	./inst_test --ref-only --instances 1 --iters 2 | tail -2
	@# the workload: every cube of the large grids inside the view volume, the small grid's references
	for n in 256 1024 4096 16384; do ./cubes --ref-only --instances $$n | grep -E "large grid|reference only" || exit 1; done
	@# the cubes on screen: every pose of the turn inside the view volume, the sample check and its controls
	for n in 4096 16384 32768; do ./cubes_kms --dry-run --instances $$n | grep -E "swing|control|sample|dry run" || exit 1; done
	@out=$$(./cubes_kms --control skip 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: cubes_kms refuses an unknown control" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./cubes --mode inst --instances 1 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: cubes refuses one instance" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./cubes --mode inst --draw-regs none 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: cubes refuses --draw-regs outside --mode draws" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./cubes --mode draws --draw-regs some 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: cubes refuses an unknown --draw-regs" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./overdraw --mode max --layer-sep some 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: overdraw refuses an unknown --layer-sep" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./overdraw --mode max --sep-every 0 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: overdraw refuses --sep-every 0" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./overdraw --mode max --throttle 0 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: overdraw refuses --throttle 0" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./overdraw --mode max --pending-ib --in-flight 1 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: overdraw refuses --pending-ib without --in-flight 2" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./overdraw --mode max --fill cs 2>&1); echo "$$out" | grep -q "^usage" && \
	  echo "control: overdraw refuses an unknown --fill" || { echo "FAIL: $$out"; exit 1; }
	@# overdraw: the model for every plan configuration, the skip-last control predicted
	for m in opaque max; do for k in 1 4 16 64; do ./overdraw --ref-only --mode $$m --layers $$k | grep -q "exit code 0" || \
	  { echo "FAIL: overdraw --ref-only --mode $$m --layers $$k"; exit 1; }; done; \
	  ./overdraw --ref-only --mode $$m --layers 16 --control skip-last | grep "control skip-last" || exit 1; done
	@./overdraw --ref-only --mode max --layers 16 | grep "\[ref\]"
	@./overdraw --ref-only --mode opaque --layers 16 | grep "\[ref\]"
	@out=$$(./cubes --ref-only --instances 4096 --camera-scale 0.5); test $$? -eq 3 && \
	  echo "$$out" | grep -q "clipped or off screen" && echo "control: camera at half distance, the fit check fails" || \
	  { echo "FAIL: $$out"; exit 1; }
	./ts_ib_test radv_ref/ts_main.hex
	@# S7's pc_sample: its PM4 words against the cited counter sequence, register by register, with
	@# controls (pc_words_test.py); the safety check pc_ib_check() refuses each injected defect
	@# (exit 4); the refused option sets (exit 1). CPU only: --check-only never submits
	python3 -I pc_words_test.py ./pc_sample
	@# S7's pm_sample --load --counters (branch B, the characterization's 4.2.1): the in-IB counter
	@# words against the same cited sequence, the load IB's order (fills, c0, begin, dispatch, c1,
	@# sample, end), the destination size per kernel and grid (--groups 4096 | 8192), the unknown
	@# blobs and bad --groups refused, load_ib_check() refusing each injected defect (exit 12), controls
	python3 -I pm_words_test.py ./pm_sample
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  pc() { want=$$1; what=$$2; grepw=$$3; shift 3; rc=0; out=$$(./pc_sample "$$@" 2>&1) || rc=$$?; \
	    if [ $$rc -ne $$want ] || ! echo "$$out" | grep -q -- "$$grepw"; then \
	      echo "FAIL pc_sample $$what: exit $$rc (expected $$want, '$$grepw'): $$out"; exit 1; fi; }; \
	  C="--check-only --period-ms 10 --samples 1 --se 2 --gl2c 16"; \
	  pc 0 "check-only" "every IB passed pc_ib_check" $$C; \
	  for i in cc reg event nobcast endcntl; do pc 4 "inject $$i" "refused by pc_ib_check" $$C --inject $$i; done; \
	  echo "control: pc_sample --check-only --inject cc / reg / event / nobcast / endcntl: each refused by pc_ib_check(), exit 4"; \
	  O="$$t/o.pcs"; \
	  pc 1 "once + period" "once is GRBM only" --once --period-ms 10 --check-only --se 2 --gl2c 16; \
	  pc 1 "period 50" "10 or 100" --period-ms 50 --samples 1 --out "$$O"; \
	  pc 1 "samples and seconds" "one of --samples" --period-ms 10 --samples 1 --seconds 1 --out "$$O"; \
	  pc 1 "no out" "out FILE is required" --period-ms 10 --samples 1; \
	  pc 1 "se without gl2c" "both or neither" --check-only --period-ms 10 --samples 1 --se 2; \
	  pc 1 "se 9" "1..8" --check-only --period-ms 10 --samples 1 --se 9 --gl2c 1; \
	  pc 1 "dump without check-only" "check-only's" --period-ms 10 --samples 1 --dump --out "$$O"; \
	  pc 1 "samples 200001" "1..200000" --period-ms 10 --samples 200001 --out "$$O"; \
	  [ ! -e "$$O" ] || { echo "FAIL pc_sample: a refused run wrote its out file"; exit 1; }; \
	  echo "control: pc_sample's refused option sets (--once with --period-ms, a period not 10 / 100, both --samples and --seconds, no --out, --se alone, 9 SEs, --dump without --check-only, 200001 samples): exit 1, no out file"
	./tele_test
	for b in $(BLOBS); do ../compute/blob_test --generic $$b | tail -1 | grep -q "exit code 0" && \
	  echo "blob_test --generic $$b: ok" || { echo "blob_test --generic $$b: FAILED"; exit 1; }; done
	@out=$$($(PACK) --elf alu_cl.co --kernel ariel_alu --args ptr,u32,f32,u32 --out /dev/null 2>&1); \
	  echo "$$out" | grep -q "argument 2: type 'uint', expected f32" && \
	  echo "control: asb_pack refuses --args ptr,u32,f32,u32 ($$out)" || { echo "FAIL: $$out"; exit 1; }
	for b in $(BLOBS); do ./alu_test --blob $$b --check-only || exit 1; done
	@# the clock sensor (clk.s): its blob accepted, a valid blob of another kernel refused
	../compute/blob_test --generic clk_w1.asb | tail -1 | grep -q "exit code 0" && echo "blob_test --generic clk_w1.asb: ok" || { echo "blob_test --generic clk_w1.asb: FAILED"; exit 1; }
	./clk_test --blob clk_w1.asb --check-only
	./clk_test --blob alu_aco.asb --expect-refusal
	./clk_test --blob ../compute/hwid_w1_cu.asb --expect-refusal
	@# the clock sensor's verdict (clk_judge.py, run on the PC over a run's CSVs): its selftest on
	@# synthetic runs, each defect case (b, a, d, inconclusive, a missing file) seen
	python3 -I clk_judge.py --selftest
	@# S3b's verdict (clkload_judge.py, research/bc250-power-clock-under-load.md): H1, H2, MIXED,
	@# INCONCLUSIVE, a passing control, a missing record and a missing file, each seen
	python3 -I clkload_judge.py --selftest
	@# S4's verdict (clksw_judge.py, research/bc250-power-clock-switch/design.md): synthetic runs, the controls C1-C5, each data check and the noise-bound check, each seen
	python3 -I clksw_judge.py --selftest
	@# S6's metrics reader (tools/pm_metrics_read.py, sdk/PROPOSAL-power-telemetry.md step 2): the layout's
	@# offsets, a synthetic table, and its controls (short file, wrong size, byte-swapped header,
	@# another chip, extra bytes), each refused for its own reason
	python3 -I ../../tools/pm_metrics_read.py --selftest
	@# S4's sampler (clksw.s, research/bc250-power-clock-switch/design.md "Tests offline"): its blob, its loop
	@# clk.s's byte for byte, the reads before each sample's store, the store's address from the index;
	@# control: a copy with the reads after the store must be refused
	../compute/blob_test --generic clksw_w1.asb | tail -1 | grep -q "exit code 0" && echo "blob_test --generic clksw_w1.asb: ok" || { echo "blob_test --generic clksw_w1.asb: FAILED"; exit 1; }
	python3 -I clksw_static.py clk_w1.asb clksw_w1.asb
	mkdir -p ctl && python3 -I clksw_static.py --reads-after-store ctl/ctl_clksw_late.asb clksw_w1.asb
	@out=$$(python3 -I clksw_static.py --expect-refusal clk_w1.asb ctl/ctl_clksw_late.asb); \
	  echo "$$out" | grep -q "refused.*clock reads after the store" && echo "$$out" | tail -1 || { echo "FAIL: $$out"; exit 1; }
	@# its interface; refused: clk.s's blob (another interface)
	./clksw_test --blob clksw_w1.asb --check-only
	@out=$$(./clksw_test --blob clk_w1.asb --expect-refusal); echo "$$out" | grep -q "refused.*not 24 bytes" && \
	  echo "$$out" || { echo "FAIL: $$out"; exit 1; }
	@# the clock writer on a fake pp_od_clk_voltage (the kernel's text, as os/image/gpu-clock-test.sh):
	@# each refusal exits 1 with the file byte-identical; the positive control writes exactly
	@# "vc 0 1500 1000" then "c" (both at offset 0 of the regular file) and reads OD_VDDC back
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  printf 'OD_SCLK:\n0: 37Mhz *\nOD_VDDC:\n0: 993mV *\nOD_RANGE:\nSCLK:    1000Mhz       2000Mhz\nVDDC:     700mV        1129mV\n' > "$$t/od"; \
	  cp "$$t/od" "$$t/orig"; \
	  for a in "--from 1999.5 --to 1000" "--from 900 --to 1000" "--from 2001 --to 1000" \
	    "--from 1000 --to 1999.5" "--from 1000 --to 900" "--from 1000 --to 2001" "--from 1000 --no-write --to 2001" \
	    "--from 1000 --to 1000 --voltage 1000" "--from 1000 --to 1000 --voltage=1050" "--from 1000 --to 1000 --mv 1000" \
	    "--from 1000 --to 1000 --vddc=1000" "--from 1000 --to 1000 1000" "--from '1000 1000' --to 1000" \
	    "--from 1000,1000 --to 1000"; do \
	    rc=0; out=$$(eval ./clksw_test --blob clksw_w1.asb --od-file "$$t/od" --out "$$t/x" $$a 2>&1) || rc=$$?; \
	    if [ $$rc -eq 1 ] && echo "$$out" | grep -q "refused" && cmp -s "$$t/od" "$$t/orig" && [ ! -e "$$t/x-r0.bin" ]; then \
	      echo "control: clksw_test $$a: $$(echo "$$out" | grep -m1 refused | sed 's/^.error. //'), the file unchanged"; else echo "FAIL $$a: rc $$rc: $$out"; exit 1; fi; done; \
	  out=$$(./clksw_test --od-file "$$t/od" --set-only --from 1500 --settle-ms 0); echo "$$out" | grep -q "read back OD_VDDC 993 mV" || \
	    { echo "FAIL: the accepted write: $$out"; exit 1; }; \
	  python3 -I -c 'import sys; o = open(sys.argv[1], "rb").read(); e = bytearray(o); e[:15] = b"vc 0 1500 1000\n"; e[:2] = b"c\n"; \
	    sys.exit(0 if open(sys.argv[2], "rb").read() == bytes(e) else 1)' "$$t/orig" "$$t/od" && \
	    echo "control: clksw_test --set-only --from 1500 wrote exactly 'vc 0 1500 1000', then 'c', and read OD_VDDC 993 mV back" || \
	    { echo "FAIL: the accepted write left $$(od -c "$$t/od" | head -3)"; exit 1; }
	@# S6's debugfs reader (smuclk_test --once, research/bc250-power-telemetry-reading.md sections 2, 9) on a
	@# fake debugfs tree, no device: a good line per file, then each defect with its own exit code
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  mk() { mkdir -p "$$t/$$1/dri/$$2"; printf '%b' "$$4" > "$$t/$$1/dri/$$2/amdgpu_smu_gfxclk_$$3"; }; \
	  sm() { want=$$1; what=$$2; root=$$3; shift 3; rc=0; out=$$(./smuclk_test --no-device --debugfs-root "$$t/$$root" "$$@" 2>&1) || rc=$$?; \
	    if [ $$rc -ne $$want ]; then echo "FAIL smuclk_test $$what: exit $$rc, expected $$want: $$out"; exit 1; fi; }; \
	  mk g1 0000:01:00.0 freq 'GetGfxFrequency 0x000007d0 ret 0\n'; sm 0 "good freq" g1 --file freq --once; \
	  echo "$$out" | grep -q "value 0x000007d0 (2000) ret 0" || { echo "FAIL: good freq not parsed: $$out"; exit 1; }; \
	  echo "ok: smuclk_test --file freq --once: a good line parsed (value 0x000007d0, ret 0), exit 0"; \
	  mk g2 0000:01:00.0 query 'QueryGfxclk 0x0000abcd ret 0\n'; sm 0 "good query" g2 --file query --once; \
	  echo "$$out" | grep -q "value 0x0000abcd (43981) ret 0" || { echo "FAIL: good query not parsed: $$out"; exit 1; }; \
	  echo "ok: smuclk_test --file query --once: a good line parsed (value 0x0000abcd, ret 0), exit 0"; \
	  mk m1 0000:01:00.0 freq 'GetGfxFrequency 0x7d0 ret 0\n'; sm 6 "malformed" m1 --file freq --once; \
	  echo "control: smuclk_test: a malformed line (0x7d0, not 8 hex digits) refused, exit 6"; \
	  mk m2 0000:01:00.0 freq 'GetGfxFrequency 0x00000000 ret -5\n'; sm 7 "ret -5" m2 --file freq --once; \
	  echo "$$out" | grep -q "ret -5" || { echo "FAIL: ret -5 not printed: $$out"; exit 1; }; \
	  echo "control: smuclk_test: ret -5 parsed and refused, exit 7"; \
	  mk m3 0000:01:00.0 freq 'QueryGfxclk 0x000007d0 ret 0\n'; sm 6 "other format" m3 --file freq --once; \
	  echo "control: smuclk_test --file freq: the query file's format refused as malformed, exit 6"; \
	  mk s1 0000:01:00.0 freq 'GetGfxFrequency 0x000007d0 ret 0\n'; ln -s 0000:01:00.0 "$$t/s1/dri/0"; \
	  ln -s 0000:01:00.0 "$$t/s1/dri/128"; mkdir -p "$$t/s1/dri/client-1"; sm 0 "symlinked dirs" s1 --file freq --once; \
	  [ "$$(echo "$$out" | grep -c '^\[file\]')" -eq 3 ] || { echo "FAIL: the symlinks were not all seen: $$out"; exit 1; }; \
	  echo "ok: smuclk_test: the file through dri/0 and dri/128 (symlinks), 3 matches, one real path: accepted, exit 0"; \
	  mk d1 0000:01:00.0 freq 'GetGfxFrequency 0x000007d0 ret 0\n'; mk d1 0000:02:00.0 freq 'GetGfxFrequency 0x000007d0 ret 0\n'; \
	  sm 4 "two real paths" d1 --file freq --once; \
	  echo "control: smuclk_test: two real paths (two devices) refused, exit 4"; \
	  mkdir -p "$$t/n1/dri/0000:01:00.0"; sm 4 "none" n1 --file freq --once; \
	  echo "control: smuclk_test: no file refused, exit 4"; \
	  sm 1 "load without P" g1 --file freq --load; echo "$$out" | grep -q "incomplete argument '--load'" || { echo "FAIL: --load: $$out"; exit 1; }; \
	  echo "control: smuclk_test --load without its clock refused, exit 1"; \
	  sc() { python3 -I -c "import struct,sys; a=sys.argv; b=open(a[1],'rb').read(); n=int(a[2]); h=struct.unpack_from('<8I',b); r=[struct.unpack_from('<QQIIiI',b,32+32*i) for i in range(n)]; sys.exit(0 if len(b)==32+32*n and b[:4]==b'SMC1' and h==(0x31434D53,1,2,0,n,0,int(a[3]),int(a[4])) and all(x[2:]==(0,int(a[5]),int(a[6]),0) for x in r) else 1)" "$$@"; }; \
	  sm 0 "idle good" g1 --file freq --idle --burst 4 --spaced 2 --gap-ms 1 --out "$$t/i1.smc"; \
	  sc "$$t/i1.smc" 6 4 1 2000 0 || { echo "FAIL: --idle good: the SMC1 file is wrong: $$(od -A d -t x4 "$$t/i1.smc" | head -4)"; exit 1; }; \
	  echo "ok: smuclk_test --idle --burst 4 --spaced 2 --gap-ms 1: exit 0, SMC1 file of 32 + 6 x 32 bytes, header and every record (v 2000, ret 0) right"; \
	  sm 7 "idle ret -5" m2 --file freq --idle --burst 4 --spaced 2 --gap-ms 1 --out "$$t/i2.smc"; \
	  sc "$$t/i2.smc" 1 4 1 0 -5 || { echo "FAIL: --idle ret -5: not exactly 1 record (v 0, ret -5): $$(od -A d -t x4 "$$t/i2.smc" | head -4)"; exit 1; }; \
	  echo "control: smuclk_test --idle on ret -5: exit 7, the file holds exactly 1 record (stopped at the first error)"; \
	  sm 6 "idle malformed" m1 --file freq --idle --burst 4 --spaced 2 --gap-ms 1 --out "$$t/i3.smc"; \
	  sc "$$t/i3.smc" 1 4 1 0 -2147483648 || { echo "FAIL: --idle malformed: not exactly 1 record (v 0, ret INT32_MIN): $$(od -A d -t x4 "$$t/i3.smc" | head -4)"; exit 1; }; \
	  echo "control: smuclk_test --idle on a malformed line: exit 6, exactly 1 record, ret INT32_MIN"; \
	  sm 1 "idle no out" g1 --file freq --idle; echo "$$out" | grep -q "needs --out" || { echo "FAIL: --idle without --out: $$out"; exit 1; }; \
	  echo "control: smuclk_test --idle without --out refused, exit 1"; \
	  sm 1 "burst 0" g1 --file freq --idle --burst 0 --out "$$t/x.smc"; sm 1 "burst 5000" g1 --file freq --idle --burst 5000 --out "$$t/x.smc"; \
	  [ ! -e "$$t/x.smc" ] || { echo "FAIL: a refused --burst still created the file"; exit 1; }; \
	  echo "control: smuclk_test --idle --burst 0 and --burst 5000 refused, exit 1"; \
	  sm 1 "gap-ms 0" g1 --file freq --idle --gap-ms 0 --out "$$t/x.smc"; \
	  echo "control: smuclk_test --idle --gap-ms 0 refused, exit 1"; \
	  rc=0; out=$$(./smuclk_test --no-device --file freq --once 2>&1) || rc=$$?; [ $$rc -eq 1 ] || { echo "FAIL: --no-device alone: $$rc $$out"; exit 1; }; \
	  echo "control: smuclk_test --no-device without --debugfs-root refused, exit 1"
	@# S6's pm_metrics sampler (pm_sample --once) on a fake sysfs tree: tools/pm_metrics_read.py's synth()
	@# blob read and written byte for byte (and accepted by its parser), a short one, none
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  d="$$t/s1/class/drm/card0/device"; mkdir -p "$$d" "$$t/s1/class/drm/card0-DP-1"; \
	  python3 -I -c "import sys; sys.path.insert(0, '../../tools'); import pm_metrics_read as p; sys.stdout.buffer.write(p.synth())" > "$$d/pm_metrics"; \
	  [ $$(wc -c < "$$d/pm_metrics") -eq 260 ] || { echo "FAIL: synth() is not 260 bytes"; exit 1; }; \
	  rc=0; out=$$(./pm_sample --once --sysfs-root "$$t/s1" --out "$$t/o1" 2>&1) || rc=$$?; \
	  if [ $$rc -eq 0 ] && cmp -s "$$d/pm_metrics" "$$t/o1" && python3 -I ../../tools/pm_metrics_read.py "$$t/o1" > /dev/null; then \
	    echo "ok: pm_sample --once: 260 bytes, the out file byte-identical and accepted by pm_metrics_read.py, exit 0"; \
	  else echo "FAIL pm_sample synth: rc $$rc: $$out"; exit 1; fi; \
	  d="$$t/s2/class/drm/card0/device"; mkdir -p "$$d"; head -c 200 "$$t/s1/class/drm/card0/device/pm_metrics" > "$$d/pm_metrics"; \
	  rc=0; out=$$(./pm_sample --once --sysfs-root "$$t/s2" --out "$$t/o2" 2>&1) || rc=$$?; \
	  [ $$rc -eq 6 ] && echo "control: pm_sample --once: a 200-byte table refused, exit 6" || { echo "FAIL pm_sample short: rc $$rc: $$out"; exit 1; }; \
	  mkdir -p "$$t/s3/class/drm/card0"; rc=0; out=$$(./pm_sample --once --sysfs-root "$$t/s3" --out "$$t/o3" 2>&1) || rc=$$?; \
	  [ $$rc -eq 4 ] && [ ! -e "$$t/o3" ] && echo "control: pm_sample --once: no pm_metrics refused, exit 4" || { echo "FAIL pm_sample none: rc $$rc: $$out"; exit 1; }
	@# S6's pm_sample --pairs and --window (the design's sections 8 and 10, run 10) on fake sysfs and debugfs
	@# trees: the PMS1 file parsed with struct (magic, version, mode, the record order, seq, arg, each
	@# record's content against its fake file, zero padding, the stamps in order, every pm_metrics gap at
	@# least its arg), then each defect with its own exit and the records it leaves
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  d="$$t/p1/class/drm/card0/device"; h="$$d/hwmon/hwmon3"; mkdir -p "$$h" "$$t/p1/class/drm/card0-DP-1"; \
	  python3 -I -c "import sys; sys.path.insert(0, '../../tools'); import pm_metrics_read as p; sys.stdout.buffer.write(p.synth())" > "$$d/pm_metrics"; \
	  python3 -I -c "import sys; sys.stdout.buffer.write(bytes(range(7, 127)))" > "$$d/gpu_metrics"; \
	  printf '12345000\n' > "$$h/power1_input"; printf '1100\n' > "$$h/in0_input"; printf '987\n' > "$$h/in1_input"; \
	  g="$$t/g1/dri/0000:01:00.0"; mkdir -p "$$g"; printf 'GetGfxFrequency 0x000007d0 ret 0\n' > "$$g/amdgpu_smu_gfxclk_freq"; \
	  g5="$$t/g5/dri/0000:01:00.0"; mkdir -p "$$g5"; printf 'GetGfxFrequency 0x00000000 ret -5\n' > "$$g5/amdgpu_smu_gfxclk_freq"; \
	  ps() { python3 -I -c "import struct,sys; a=sys.argv; b=open(a[1],'rb').read(); m,v,mo,n=struct.unpack_from('<4I',b); o=16; \
	    R=[((h:=struct.unpack_from('<4I2Q',b,o)), b[o+32:o+32+h[1]], b[o+32+h[1]:(o:=o+32+(h[1]+7)//8*8)]) for _ in range(n)]; \
	    F={i:p for i,p in enumerate(a[2:]) if p!='-'}; P=[h for h,_,_ in R if h[0]==0]; \
	    ok=m==0x31534D50 and v==1 and b[:4]==b'PMS1' and o==len(b) and all(not any(p) for _,_,p in R) and all(h[4]<=h[5] for h,_,_ in R) \
	      and all(R[i][0][5]<=R[i+1][0][4] for i in range(n-1)) and all(c==open(F[h[0]],'rb').read() for h,c,_ in R if h[0] in F) \
	      and all(P[i+1][4]-P[i][5]>=P[i+1][3]*1000000 for i in range(len(P)-1)); \
	    print(mo, n, ok, ','.join(str(h[0]) for h,_,_ in R), ','.join(str(h[2]) for h,_,_ in R), ','.join(str(h[3]) for h,_,_ in R))" "$$@"; }; \
	  pmrun() { want=$$1; what=$$2; shift 2; rc=0; out=$$(./pm_sample "$$@" 2>&1) || rc=$$?; \
	    if [ $$rc -ne $$want ]; then echo "FAIL pm_sample $$what: exit $$rc, expected $$want: $$out"; exit 1; fi; }; \
	  fs="$$d/pm_metrics $$d/gpu_metrics $$h/power1_input $$h/in0_input $$h/in1_input"; \
	  pmrun 0 "pairs" --pairs 3 --gap-ms 1 --sysfs-root "$$t/p1" --out "$$t/a.pms"; \
	  want="2 18 True $$(python3 -I -c "print(','.join(['0,2,3,4,1,2'] * 3), ','.join(str(i) for i in range(3) for _ in range(6)), ','.join(['0'] * 18))")"; \
	  got=$$(ps "$$t/a.pms" $$fs); [ "$$got" = "$$want" ] || { echo "FAIL pm_sample --pairs: '$$got', expected '$$want'"; exit 1; }; \
	  echo "ok: pm_sample --pairs 3 --gap-ms 1: exit 0, PMS1 mode 2, 18 records in the order 0,2,3,4,1,2 x 3, seq 0..2, arg 0, each content its file's"; \
	  pmrun 0 "window" --window --sysfs-root "$$t/p1" --out "$$t/w.pms"; \
	  want="3 113 True $$(python3 -I -c "g = [0, 2, 5, 10, 20, 50, 100]; print(','.join(['0'] * 113), ','.join(str(k) for k in range(113)), ','.join(['0'] + [str(g[(k - 1) % 7]) for k in range(1, 113)]))")"; \
	  got=$$(ps "$$t/w.pms" $$fs); [ "$$got" = "$$want" ] || { echo "FAIL pm_sample --window: '$$got', expected '$$want'"; exit 1; }; \
	  echo "ok: pm_sample --window: exit 0, PMS1 mode 3, 113 pm_metrics records, seq 0..112, arg 0 then 0,2,5,10,20,50,100 cycled, every gap at least its arg"; \
	  pmrun 0 "window mid" --window --mid-read freq --debugfs-root "$$t/g1" --sysfs-root "$$t/p1" --out "$$t/m.pms"; \
	  want="4 33 True 0$$(printf ',5,0%.0s' $$(seq 16)) 0$$(for k in $$(seq 16); do printf ',%s,%s' $$k $$k; done) 0$$(printf ',25,50%.0s' $$(seq 16))"; \
	  got=$$(ps "$$t/m.pms" $$fs "$$g/amdgpu_smu_gfxclk_freq"); [ "$$got" = "$$want" ] || { echo "FAIL pm_sample --window --mid-read: '$$got', expected '$$want'"; exit 1; }; \
	  echo "ok: pm_sample --window --mid-read freq: exit 0, PMS1 mode 4, 17 pm_metrics and 16 freq records interleaved, mid arg 25 with the next read's seq, pm gaps at least 50 ms"; \
	  cp -r "$$t/p1" "$$t/p2"; mkdir -p "$$t/p2/class/drm/card0/device/hwmon/hwmon4"; printf '1\n' > "$$t/p2/class/drm/card0/device/hwmon/hwmon4/power1_input"; \
	  pmrun 4 "two hwmon" --pairs 3 --gap-ms 1 --sysfs-root "$$t/p2" --out "$$t/b.pms"; [ ! -e "$$t/b.pms" ] || { echo "FAIL: two hwmon dirs: an out file was written"; exit 1; }; \
	  echo "control: pm_sample --pairs: two hwmon directories refused before any read, exit 4, no out file"; \
	  cp -r "$$t/p1" "$$t/p3"; printf 'abc\n' > "$$t/p3/class/drm/card0/device/hwmon/hwmon3/in0_input"; \
	  pmrun 6 "hwmon abc" --pairs 3 --gap-ms 1 --sysfs-root "$$t/p3" --out "$$t/c.pms"; got=$$(ps "$$t/c.pms" | cut -d' ' -f1-4); \
	  [ "$$got" = "2 3 True 0,2,3" ] || { echo "FAIL: hwmon abc: '$$got', expected 3 records ending at in0_input"; exit 1; }; \
	  echo "control: pm_sample --pairs: an in0_input of 'abc' refused, exit 6, it stops there (3 records, the bad one last)"; \
	  cp -r "$$t/p1" "$$t/p4"; head -c 200 "$$d/pm_metrics" > "$$t/p4/class/drm/card0/device/pm_metrics"; \
	  pmrun 6 "short pm" --pairs 3 --gap-ms 1 --sysfs-root "$$t/p4" --out "$$t/e.pms"; got=$$(ps "$$t/e.pms" "$$t/p4/class/drm/card0/device/pm_metrics" | cut -d' ' -f1-4); \
	  [ "$$got" = "2 1 True 0" ] || { echo "FAIL: short pm_metrics: '$$got', expected exactly 1 record"; exit 1; }; \
	  echo "control: pm_sample --pairs: a 200-byte pm_metrics refused, exit 6, exactly 1 record (its 200 bytes)"; \
	  pmrun 7 "mid ret -5" --window --mid-read freq --debugfs-root "$$t/g5" --sysfs-root "$$t/p1" --out "$$t/r.pms"; \
	  got=$$(ps "$$t/r.pms" | cut -d' ' -f1-4); [ "$$got" = "4 2 True 0,5" ] || { echo "FAIL: mid ret -5: '$$got', expected 2 records 0,5"; exit 1; }; \
	  echo "control: pm_sample --window --mid-read freq on ret -5: exit 7, it stops (2 records, no pm_metrics read after the mid read)"; \
	  pmrun 1 "no out" --pairs 3 --gap-ms 1 --sysfs-root "$$t/p1"; echo "$$out" | grep -q "out FILE is required" || { echo "FAIL: no --out: $$out"; exit 1; }; \
	  echo "control: pm_sample --pairs without --out refused, exit 1"; \
	  got=$$(python3 -I -c "import sys; sys.path.insert(0, '.'); import pm_judge as j; print(*[(lambda m, r: '%d:%d' % (m, len(r)))(*j.read_pms(p)) for p in sys.argv[1:]])" "$$t/a.pms" "$$t/w.pms" "$$t/m.pms"); \
	  [ "$$got" = "2:18 3:113 4:33" ] || { echo "FAIL: pm_judge.read_pms on pm_sample's files: $$got"; exit 1; }; \
	  echo "ok: pm_judge.read_pms reads pm_sample's real files (pairs 18, window 113, mid-read 33 records)"
	@# S6's pm_sample --load (amendment 2 B1): the blob's interface on the CPU (--check-only, the device
	@# never opened) and its controls, every argument refusal with its exit and no out file, and the
	@# file checks before the device is opened (no GPU here: no dispatch is run)
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  d="$$t/p1/class/drm/card0/device"; h="$$d/hwmon/hwmon3"; mkdir -p "$$h" "$$d/hwmon/hwmon4"; \
	  python3 -I -c "import sys; sys.path.insert(0, '../../tools'); import pm_metrics_read as p; sys.stdout.buffer.write(p.synth())" > "$$d/pm_metrics"; \
	  printf 'x' > "$$d/gpu_metrics"; printf '1\n' > "$$h/power1_input"; printf '1\n' > "$$h/in0_input"; \
	  printf '1\n' > "$$d/hwmon/hwmon4/in1_input"; \
	  ld() { want=$$1; what=$$2; grepw=$$3; shift 3; rc=0; out=$$(./pm_sample "$$@" 2>&1) || rc=$$?; \
	    if [ $$rc -ne $$want ] || ! echo "$$out" | grep -q -- "$$grepw" || [ -e "$$t/o.pms" ]; then \
	      echo "FAIL pm_sample --load $$what: exit $$rc (expected $$want, '$$grepw', no out file): $$out"; exit 1; fi; }; \
	  L="--reps 20 --gap-ms 10"; \
	  ld 0 "check-only" "a clocked kernel's interface" --load 1000 $$L --blob alu_aco_clock.asb --check-only; \
	  echo "ok: pm_sample --load 1000 --reps 20 --gap-ms 10 --blob alu_aco_clock.asb --check-only: the interface accepted, exit 0, the device not opened"; \
	  ld 0 "expect-refusal" "refused.*not 32 bytes" --load 2000 $$L --blob alu_aco.asb --expect-refusal; \
	  echo "control: pm_sample --load --expect-refusal: alu_aco.asb (the 20-byte block) refused, exit 0"; \
	  ld 1 "wrong blob" "refused.*not 32 bytes" --load 1000 $$L --blob alu_aco.asb --check-only; \
	  echo "control: pm_sample --load --check-only on alu_aco.asb refused, exit 1"; \
	  ld 3 "accepted control" "control: the interface check accepted" --load 1000 $$L --blob alu_aco_clock.asb --expect-refusal; \
	  echo "control: pm_sample --load --expect-refusal on alu_aco_clock.asb fails, exit 3 (the control sees an accepted blob)"; \
	  ld 1 "wrong blob, real mode" "not a clocked kernel's interface" --load 1000 $$L --blob alu_aco.asb --sysfs-root "$$t/p1" --out "$$t/o.pms"; \
	  echo "control: pm_sample --load with alu_aco.asb refused before any file check or read, exit 1, no out file"; \
	  for p in 999 1100 1001 2250 2500 abc; do ld 1 "P $$p" "the clock point" --load $$p $$L --blob alu_aco_clock.asb --check-only; done; \
	  echo "control: pm_sample --load 999 / 1100 / 1001 / 2250 / 2500 / abc refused (not a clock point: the five 250 MHz points or 1003, 1504, 1995), exit 1"; \
	  for n in 0 101 -1; do ld 1 "reps $$n" "reps '" --load 1000 --reps $$n --gap-ms 10 --blob alu_aco_clock.asb --check-only; done; \
	  echo "control: pm_sample --load --reps 0 / 101 / -1 refused (1..100), exit 1"; \
	  ld 1 "gap 1001" "gap-ms '1001'" --load 1000 --reps 20 --gap-ms 1001 --blob alu_aco_clock.asb --check-only; \
	  echo "control: pm_sample --load --gap-ms 1001 refused (0..1000), exit 1"; \
	  ld 1 "with pairs" "exactly one mode" --load 1000 $$L --pairs 3 --blob alu_aco_clock.asb --sysfs-root "$$t/p1" --out "$$t/o.pms"; \
	  ld 1 "with window" "exactly one mode" --load 1000 $$L --window --blob alu_aco_clock.asb --sysfs-root "$$t/p1" --out "$$t/o.pms"; \
	  echo "control: pm_sample --load with --pairs or --window refused, exit 1, no out file"; \
	  ld 1 "no gap" "gap-ms G goes with" --load 1000 --reps 20 --blob alu_aco_clock.asb --check-only; \
	  ld 1 "no reps" "reps N goes with" --load 1000 --gap-ms 10 --blob alu_aco_clock.asb --check-only; \
	  ld 1 "no blob" "blob FILE goes with" --load 1000 $$L --check-only; \
	  ld 1 "reps without load" "reps N goes with" --pairs 3 --reps 2 --gap-ms 1 --sysfs-root "$$t/p1" --out "$$t/o.pms"; \
	  ld 1 "check-only without load" "are --load's" --pairs 3 --gap-ms 1 --check-only; \
	  ld 1 "no out" "out FILE is required" --load 1000 $$L --blob alu_aco_clock.asb --sysfs-root "$$t/p1"; \
	  ld 1 "both checks" "not both" --load 1000 $$L --blob alu_aco_clock.asb --check-only --expect-refusal; \
	  echo "control: pm_sample --load without --gap-ms / --reps / --blob / --out, --reps or --check-only without --load, both checks: each refused, exit 1"; \
	  ld 4 "two hwmon" "two hwmon directories" --load 1000 $$L --blob alu_aco_clock.asb --sysfs-root "$$t/p1" --out "$$t/o.pms"; \
	  echo "control: pm_sample --load: two hwmon directories refused before the device is opened, exit 4, no out file"
	@# S7's pm_sample (research/bc250-power-characterization.md 5.1): the 85 C cutoff on Current.GfxTemperature
	@# (exit 9; control: Average's at 86 C and 84.99 C do not trip), --record and --wait-temp on fake
	@# trees (PMS1 modes 8 and 7, one read a second; the cap: exit 8), --soak's arguments and blob check
	@# (no GPU here: no soak is run), the offset clock points, every refusal with exit 1 and no out file
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  mk() { d="$$t/$$1/class/drm/card0/device"; h="$$d/hwmon/hwmon3"; mkdir -p "$$h"; \
	    python3 -I -c "import struct, sys; sys.path.insert(0, '../../tools'); import pm_metrics_read as p; b = bytearray(p.synth()); \
	      struct.pack_into('<H', b, p.HEADER_SIZE + int(sys.argv[2]) + p.offset_of('GfxTemperature'), int(sys.argv[1])); sys.stdout.buffer.write(b)" $$2 $${3:-0} > "$$d/pm_metrics"; \
	    printf 'x' > "$$d/gpu_metrics"; printf '1\n' > "$$h/power1_input"; printf '1\n' > "$$h/in0_input"; printf '1\n' > "$$h/in1_input"; }; \
	  mk c50 5000; mk h86 8600; mk e85 8500; mk e8499 8499; mk a86 8600 116; \
	  [ "$$(python3 -I -c "import sys; sys.path.insert(0, '../../tools'); import pm_metrics_read as p; print(p.HEADER_SIZE + p.offset_of('GfxTemperature'), p.OFF_AVERAGE)")" = "86 116" ] \
	    || { echo "FAIL: Current.GfxTemperature is not at byte 86 of the file (pm_sample.c PM_GFX_TEMP)"; exit 1; }; \
	  ps() { python3 -I -c "import struct, sys; b = open(sys.argv[1], 'rb').read(); m, v, mo, n = struct.unpack_from('<4I', b); o = 16; \
	    R = [(h := struct.unpack_from('<4I2Q', b, o), o := o + 32 + (h[1] + 7) // 8 * 8)[0] for _ in range(n)]; \
	    T = [h[4] - R[0][4] for h in R]; \
	    ok = m == 0x31534D50 and v == 1 and o == len(b) and all(h[0] == 0 and h[1] == 260 for h in R) \
	      and all(k * 10**9 - 10**6 <= x < k * 10**9 + 5 * 10**8 for k, x in enumerate(T)); \
	    print(mo, n, ok, ','.join(str(h[2]) for h in R), ','.join(str(h[3]) for h in R))" "$$1"; }; \
	  run() { want=$$1; what=$$2; grepw=$$3; shift 3; rm -f "$$t/o.pms"; rc=0; out=$$(./pm_sample "$$@" 2>&1) || rc=$$?; \
	    if [ $$rc -ne $$want ] || ! echo "$$out" | grep -q -- "$$grepw"; then \
	      echo "FAIL pm_sample $$what: exit $$rc (expected $$want, '$$grepw'): $$out"; exit 1; fi; }; \
	  refused() { what=$$1; grepw=$$2; shift 2; run 1 "$$what" "$$grepw" "$$@"; \
	    [ ! -e "$$t/o.pms" ] || { echo "FAIL pm_sample $$what: a refused run wrote its out file"; exit 1; }; }; \
	  run 0 "record" "\[ok\] 3 reads, the last at 50.00 C" --record 2 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  got=$$(ps "$$t/o.pms"); [ "$$got" = "8 3 True 0,1,2 0,0,0" ] || { echo "FAIL pm_sample --record 2: '$$got'"; exit 1; }; \
	  [ "$$(python3 -I -c "import sys; sys.path.insert(0, '.'); import pm_judge as j; m, r = j.read_pms(sys.argv[1]); print(m, len(r))" "$$t/o.pms")" = "8 3" ] \
	    || { echo "FAIL: pm_judge.read_pms on a --record file"; exit 1; }; \
	  echo "ok: pm_sample --record 2: exit 0, PMS1 mode 8, 3 pm_metrics records (seq 0..2, arg 0) 1 s apart, read by pm_judge.read_pms"; \
	  run 9 "record at 86 C" "at or above the 85 C cutoff" --record 2 --sysfs-root "$$t/h86" --out "$$t/o.pms"; \
	  got=$$(ps "$$t/o.pms"); [ "$$got" = "8 1 True 0 0" ] || { echo "FAIL pm_sample --record at 86 C: '$$got', expected 1 record"; exit 1; }; \
	  echo "control: pm_sample --record at Current.GfxTemperature 86 C: exit 9, it stops after the first read (1 record, kept)"; \
	  run 0 "record, Average at 86 C" "\[ok\] 3 reads" --record 2 --sysfs-root "$$t/a86" --out "$$t/o.pms"; \
	  echo "control: pm_sample --record with Average.GfxTemperature at 86 C (Current 10.29 C): exit 0, the cutoff reads Current"; \
	  run 9 "pairs at 86 C" "at or above the 85 C cutoff" --pairs 3 --gap-ms 1 --sysfs-root "$$t/h86" --out "$$t/o.pms"; \
	  got=$$(python3 -I -c "import sys; sys.path.insert(0, '.'); import pm_judge as j; m, r = j.read_pms(sys.argv[1]); print(m, len(r), r[0]['kind'])" "$$t/o.pms"); \
	  [ "$$got" = "2 1 0" ] || { echo "FAIL pm_sample --pairs at 86 C: '$$got', expected 1 pm_metrics record"; exit 1; }; \
	  echo "control: pm_sample --pairs at 86 C: exit 9 at the first pm_metrics read (1 record), no hwmon read after it"; \
	  run 9 "once at 85.00 C" "at or above the 85 C cutoff" --once --sysfs-root "$$t/e85" --out "$$t/o.pms"; \
	  cmp -s "$$t/o.pms" "$$t/e85/class/drm/card0/device/pm_metrics" || { echo "FAIL pm_sample --once at 85 C: the file not written as read"; exit 1; }; \
	  run 0 "once at 84.99 C" "\[ok\] 260 bytes" --once --sysfs-root "$$t/e8499" --out "$$t/o.pms"; \
	  echo "control: pm_sample --once at 85.00 C: exit 9, the file still written byte for byte; at 84.99 C exit 0 (the boundary)"; \
	  run 0 "wait-temp at the state" "at or below 50.00 C" --wait-temp below 50 --cap 2 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  got=$$(ps "$$t/o.pms"); [ "$$got" = "7 1 True 0 0" ] || { echo "FAIL pm_sample --wait-temp below 50: '$$got', expected 1 record"; exit 1; }; \
	  echo "ok: pm_sample --wait-temp below 50 --cap 2 at 50.00 C: exit 0 after the first read (at or below), PMS1 mode 7, 1 record"; \
	  run 8 "wait-temp cap" "still above 49.99 C" --wait-temp below 49.99 --cap 2 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  got=$$(ps "$$t/o.pms"); [ "$$got" = "7 3 True 0,1,2 0,0,0" ] || { echo "FAIL pm_sample --wait-temp cap: '$$got', expected 3 records"; exit 1; }; \
	  echo "control: pm_sample --wait-temp below 49.99 --cap 2 at 50.00 C: exit 8 at the cap, 3 records 1 s apart"; \
	  run 9 "wait-temp at 86 C" "at or above the 85 C cutoff" --wait-temp below 50 --cap 2 --sysfs-root "$$t/h86" --out "$$t/o.pms"; \
	  echo "control: pm_sample --wait-temp at 86 C: exit 9 (the cutoff before the state)"; \
	  B="--blob alu_aco_clock.asb"; \
	  run 0 "soak check-only" "a clocked kernel's interface" --soak 2000 --seconds 600 --until-above 70.5 $$B --check-only; \
	  echo "ok: pm_sample --soak 2000 --seconds 600 --until-above 70.5 --blob alu_aco_clock.asb --check-only: accepted, exit 0, the device not opened"; \
	  run 0 "soak expect-refusal" "refused.*not 32 bytes" --soak 2000 --seconds 600 --blob alu_aco.asb --expect-refusal; \
	  refused "soak wrong blob" "not a clocked kernel's interface" --soak 2000 --seconds 10 --blob alu_aco.asb --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  echo "control: pm_sample --soak with alu_aco.asb: refused before any read (exit 1, no out file); --expect-refusal on it exit 0"; \
	  for p in 1003 1504 1995; do run 0 "load $$p" "a clocked kernel's interface" --load $$p --reps 20 --gap-ms 10 $$B --check-only; \
	    run 0 "soak $$p" "a clocked kernel's interface" --soak $$p --seconds 1 $$B --check-only; done; \
	  echo "ok: pm_sample --load / --soak 1003, 1504, 1995 (S7's offset points) accepted"; \
	  for p in 1002 1004 1505 1994 1996 2003; do refused "load $$p" "the clock point" --load $$p --reps 20 --gap-ms 10 $$B --check-only; \
	    refused "soak $$p" "the clock point" --soak $$p --seconds 1 $$B --check-only; done; \
	  echo "control: pm_sample --load / --soak 1002 / 1004 / 1505 / 1994 / 1996 / 2003 refused, exit 1"; \
	  refused "seconds 0" "seconds '0'" --soak 2000 --seconds 0 $$B --check-only; \
	  refused "seconds 601" "seconds '601'" --soak 2000 --seconds 601 $$B --check-only; \
	  for T in 85 85.00 90 0.99 abc 70.555 70. .5; do refused "until-above $$T" "until-above '" --soak 2000 --seconds 10 --until-above $$T $$B --check-only; done; \
	  refused "soak no seconds" "seconds S goes with" --soak 2000 $$B --check-only; \
	  refused "soak no blob" "blob FILE goes with" --soak 2000 --seconds 10 --check-only; \
	  refused "seconds without soak" "seconds S goes with" --record 2 --seconds 10 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  refused "until-above without soak" "until-above T is --soak's" --record 2 --until-above 60 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  refused "soak and load" "exactly one mode" --soak 2000 --seconds 10 --load 2000 --reps 2 --gap-ms 1 $$B --check-only; \
	  refused "soak no out" "out FILE is required" --soak 2000 --seconds 10 $$B --sysfs-root "$$t/c50"; \
	  echo "control: pm_sample --soak: --seconds 0 / 601, --until-above 85 / 85.00 / 90 / 0.99 / abc / 70.555 / '70.' / .5, no --seconds, no --blob, --seconds or --until-above without --soak, two modes, no --out: each refused, exit 1"; \
	  refused "wait above" "only 'below T'" --wait-temp above 50 --cap 2 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  refused "wait below 85" "wait-temp below '85'" --wait-temp below 85 --cap 2 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  refused "wait below abc" "wait-temp below 'abc'" --wait-temp below abc --cap 2 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  refused "wait no T" "wait-temp below ''" --wait-temp below; \
	  refused "wait no cap" "cap S goes with" --wait-temp below 50 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  refused "cap without wait" "cap S goes with" --record 2 --cap 2 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  for n in 0 3601 -1; do refused "cap $$n" "cap '" --wait-temp below 50 --cap $$n --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	    refused "record $$n" "record '" --record $$n --sysfs-root "$$t/c50" --out "$$t/o.pms"; done; \
	  refused "record and wait" "exactly one mode" --record 2 --wait-temp below 50 --cap 2 --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  refused "record check-only" "are --load's and --soak's" --record 2 --check-only; \
	  refused "record blob" "blob FILE goes with" --record 2 $$B --sysfs-root "$$t/c50" --out "$$t/o.pms"; \
	  echo "control: pm_sample --wait-temp above / below 85 / abc / no T, no --cap, --cap without --wait-temp, --cap and --record 0 / 3601 / -1, two modes, --check-only or --blob with --record: each refused, exit 1, no out file"
	@# S7's offset clock points (the characterization's 5.1): each pair file through gpu-clock-set on a
	@# fake /sys tree (os/image/gpu-clock-test.sh's) at ARIEL_GPU_CEIL=2000: "vc 0 MHZ 1000 ok, c ok";
	@# control: the same pair at the boot's ceiling (1000) refused, the file unchanged
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  pci="$$t/sys/bus/pci/devices/0000:01:00.0"; mkdir -p "$$pci" "$$t/sys/bus/pci/drivers/amdgpu" "$$t/sys/class/drm/card0"; \
	  echo 0x1002 > "$$pci/vendor"; echo 0x030000 > "$$pci/class"; \
	  ln -s ../../../../bus/pci/drivers/amdgpu "$$pci/driver"; ln -s ../../../bus/pci/devices/0000:01:00.0 "$$t/sys/class/drm/card0/device"; \
	  od() { printf 'OD_SCLK:\n0: 37Mhz *\nOD_VDDC:\n0: 899mV *\nOD_RANGE:\nSCLK:    1000Mhz       2000Mhz\nVDDC:     700mV        1129mV\n' > "$$pci/pp_od_clk_voltage"; }; \
	  G=../../os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/gpu-clock-set; \
	  for p in 1003 1504 1995; do \
	    [ "$$(cat clk_pairs/$$p.pair)" = "$$p 1000" ] || { echo "FAIL: clk_pairs/$$p.pair is not '$$p 1000'"; exit 1; }; \
	    od; rc=0; out=$$(ARIEL_GPU_WAIT=0 ARIEL_GPU_CEIL=2000 sh $$G clk_pairs/$$p.pair "$$t" 2>&1) || rc=$$?; \
	    { [ $$rc -eq 0 ] && echo "$$out" | grep -q "^card0: vc 0 $$p 1000 ok, c ok" && [ "$$(cat "$$pci/pp_od_clk_voltage")" = c ]; } \
	      || { echo "FAIL: gpu-clock-set clk_pairs/$$p.pair: rc $$rc: $$out"; exit 1; }; \
	    od; rc=0; out=$$(ARIEL_GPU_WAIT=0 sh $$G clk_pairs/$$p.pair "$$t" 2>&1) || rc=$$?; \
	    { [ $$rc -eq 1 ] && echo "$$out" | grep -q "above the unattended ceiling 1000" && grep -q "^OD_RANGE:" "$$pci/pp_od_clk_voltage"; } \
	      || { echo "FAIL: gpu-clock-set clk_pairs/$$p.pair at the boot's ceiling: rc $$rc: $$out"; exit 1; }; \
	  done; \
	  echo "ok: clk_pairs/1003, 1504, 1995.pair through gpu-clock-set at ARIEL_GPU_CEIL=2000: 'vc 0 MHZ 1000 ok, c ok', exit 0"; \
	  echo "control: the same pairs at the boot's ceiling 1000: refused, exit 1, the file unchanged"
	@# S6's pm_metrics judgement (pm_judge.py, the design's section 8 and amendment 1): every class, control and data check, each seen
	python3 -I pm_judge.py --selftest
	@# S6 amendment 6: the third clock's judgement (clock_third.py), both hypotheses, the undecided band, each data check
	python3 -I clock_third.py --selftest
	@# S8's fit and validation (char_fit.py, research/bc250-power-characterization.md 8.2 and 9): synthetic
	@# worlds with known coefficients, every class, each control c1-c5 failing alone, the input checks
	python3 -I char_fit.py --selftest
	@# S7's judge (char_judge.py, the characterization's sections 7-8): synthetic worlds, every class, each
	@# control and data check alone, the readers on written files; the plan is its --plan output; V(i)
	@# recounted from the blobs (llvm-mc) equals char_vcount.json, and a table one VALU off is refused
	python3 -I char_judge.py --selftest
	python3 -I char_judge.py --plan-check ../plans/perf-char.tests
	python3 -I char_judge.py --vcount-check char_vcount.json
	@# S9 step 1's judge (policy_judge.py, research/bc250-power-policy/step1-design.md sections 5-6):
	@# synthetic captures in 0004's formats, every probe and read-back class, GFXOFF, J1-J4 failing
	@# alone, each control C1-C3 blind alone, each data check alone, the readers' refusals, the plan;
	@# run P6 (step1-amendment-5.md section 4): S7 CONTROL, LOAD BETWEEN, the cost limits, the IB word check
	@# against pc_sample_se2_gl2c16.dump, which must be the built pc_sample's sample IB (am5 1.1; control:
	@# the dump with row 3's RESET_FILTER_CAM cleared must differ)
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  ./pc_sample --check-only --se 2 --gl2c 16 --period-ms 10 --samples 1 --dump | grep '^ib sample ' > "$$t/d"; \
	  cmp -s "$$t/d" pc_sample_se2_gl2c16.dump || { echo "FAIL: pc_sample_se2_gl2c16.dump is not pc_sample's sample IB"; exit 1; }; \
	  sed 's/ c0017904 / c0017900 /' "$$t/d" > "$$t/c"; \
	  if cmp -s "$$t/c" pc_sample_se2_gl2c16.dump; then echo "FAIL: the dump's control (RESET_FILTER_CAM cleared) not seen"; exit 1; fi; \
	  echo "pc_sample_se2_gl2c16.dump: pc_sample's sample IB (--se 2 --gl2c 16), word for word; control: RESET_FILTER_CAM cleared differs"
	python3 -I policy_judge.py --selftest
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  python3 -I -c "import json, sys; d = json.load(open(sys.argv[1])); d['blobs']['alu_aco_clock']['valu_per_iter'] += 1; json.dump(d, open(sys.argv[2], 'w'))" char_vcount.json "$$t/v.json"; \
	  if python3 -I char_judge.py --vcount-check "$$t/v.json" > /dev/null; then echo "FAIL: a V table one VALU off was accepted"; exit 1; fi; \
	  echo "control: char_judge.py --vcount-check refuses a V table one VALU off"
	@# the plans' stated runs come out in their stated order (the ArielOS runner runs the selected cases
	@# in the plan file's order); control: perf-smuread with dbg-umount moved first must be refused
	python3 -I plan_order.py ../plans/perf-smuread.tests ../plans/perf-clksw.tests ../plans/perf-char.tests
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  python3 -I -c "import sys; L = open(sys.argv[1]).read().split(chr(10)); u = [l for l in L if l.startswith('dbg-umount ')]; r = [l for l in L if not l.startswith('dbg-umount ')]; i = next(k for k, l in enumerate(r) if l and not l.startswith('#') and '|' in l); open(sys.argv[2], 'w').write(chr(10).join(r[:i] + u + r[i:]))" ../plans/perf-smuread.tests "$$t/perf-smuread.tests"; \
	  python3 -I plan_order.py --expect-refusal "$$t/perf-smuread.tests"
	@# every stated run of perf-char deploys on ArielOS: tools/ariel.py's own os_refusal, os_build_targets
	@# and os_data_files accept it, and everything a case runs (char_case.sh's helpers included) or a
	@# program reads by default is built or shipped; controls: the case lines of 2026-11-30 before the fix, each defect alone
	python3 -I char_deploy.py ../plans/perf-char.tests
	python3 -I char_deploy.py --controls ../plans/perf-char.tests
	@# S6's run-0 checks (smuclk_judge.py --run0, the design's section 3): synthetic runs, each defect seen
	python3 -I smuclk_judge.py --selftest
	python3 -I smuclk_verdict.py --selftest
	@# amendment 8 H3: H-target's rules T1-T3, each world of its table
	python3 -I smuclk_target.py --selftest
	@# the judge reads smuclk_test's real output: a good fake line gives one answer, a malformed one none
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  for c in 'GetGfxFrequency 0x000007d0 ret 0:1:0' 'GetGfxFrequency 0x7d0 ret 0:0:1'; do \
	    line=$${c%%:*}; rest=$${c#*:}; g=$${rest%%:*}; b=$${rest#*:}; rm -rf "$$t/r"; mkdir -p "$$t/r/dri/0000:01:00.0"; \
	    printf '%s\n' "$$line" > "$$t/r/dri/0000:01:00.0/amdgpu_smu_gfxclk_freq"; \
	    ./smuclk_test --no-device --debugfs-root "$$t/r" --file freq --once > "$$t/log" 2>&1 || true; \
	    got=$$(python3 -I -c "import sys; sys.path.insert(0, '.'); import smuclk_judge as j; g, b = j.answer_lines(open(sys.argv[1]).read()); print(len(g), b)" "$$t/log"); \
	    [ "$$got" = "$$g $$b" ] || { echo "FAIL: smuclk_judge on smuclk_test's log of '$$line': $$got, expected $$g $$b"; cat "$$t/log"; exit 1; }; \
	    echo "ok: smuclk_judge reads smuclk_test's log of '$$line': $$g answer(s), $$b malformed"; done
	@# the judge reads smuclk_test --idle's real SMC1 file (the run-1 defaults: 256 + 64 at 20 ms), and a
	@# file of another file id is refused
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; mkdir -p "$$t/r/dri/0000:01:00.0"; \
	  printf 'QueryGfxclk 0x00000123 ret 0\n' > "$$t/r/dri/0000:01:00.0/amdgpu_smu_gfxclk_query"; \
	  ./smuclk_test --no-device --debugfs-root "$$t/r" --file query --idle --gap-ms 1 --out "$$t/q.bin" > /dev/null; \
	  got=$$(python3 -I -c "import sys; sys.path.insert(0, '.'); import smuclk_judge as j; d = j.read_smc1(sys.argv[1], 'query'); print(d['n'], d['burst'], {r[3] for r in d['recs']}, {r[4] for r in d['recs']})" "$$t/q.bin"); \
	  [ "$$got" = "320 256 {291} {0}" ] || { echo "FAIL: read_smc1 on smuclk_test's file: $$got"; exit 1; }; \
	  echo "ok: smuclk_judge.read_smc1 reads smuclk_test --idle's file: 320 reads, burst 256, v 0x123, ret 0"; \
	  python3 -I -c "import sys; sys.path.insert(0, '.'); import smuclk_judge as j; j.read_smc1(sys.argv[1], 'freq')" "$$t/q.bin" 2> /dev/null && \
	    { echo "FAIL: read_smc1 accepted a query file as freq"; exit 1; } || echo "control: smuclk_judge.read_smc1 refuses a query file read as freq"
	@# S6's smuclk_test --sampler (amendment 3 B1-B4), no GPU here: S4's interface check of the blob (no
	@# device) and its control; the base line passes every argument check (the file check runs, then the
	@# device is opened: none here, exit 1), and the file check refuses before the device (exit 4); then
	@# each refusal, exit 1 before anything is opened or written (the fake pp_od_clk_voltage
	@# byte-identical, no repetition file)
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; mkdir -p "$$t/g/dri/0000:01:00.0" "$$t/n/dri/0000:01:00.0"; \
	  printf 'GetGfxFrequency 0x000007d0 ret 0\n' > "$$t/g/dri/0000:01:00.0/amdgpu_smu_gfxclk_freq"; \
	  printf 'OD_SCLK:\n0: 37Mhz *\nOD_VDDC:\n0: 993mV *\n' > "$$t/od"; cp "$$t/od" "$$t/orig"; \
	  sp() { want=$$1; what=$$2; grepw=$$3; shift 3; rc=0; out=$$(./smuclk_test "$$@" 2>&1) || rc=$$?; \
	    if [ $$rc -ne $$want ] || ! echo "$$out" | grep -q -- "$$grepw" || ! cmp -s "$$t/od" "$$t/orig" || [ -e "$$t/x-r0.bin" ]; then \
	      echo "FAIL smuclk_test --sampler $$what: exit $$rc (expected $$want, '$$grepw', the od file unchanged, no file): $$out"; exit 1; fi; }; \
	  G="--od-file $$t/od --out $$t/x"; R="--debugfs-root $$t/g"; B="--sampler --blob clksw_w1.asb"; \
	  sp 0 "check-only" "clksw.s's interface" --sampler --check-only --blob clksw_w1.asb; \
	  echo "ok: smuclk_test --sampler --check-only --blob clksw_w1.asb: S4's interface accepted, exit 0, no device"; \
	  sp 0 "expect-refusal" "refused.*not 24 bytes" --sampler --expect-refusal --blob clk_w1.asb; \
	  echo "ok: smuclk_test --sampler --expect-refusal --blob clk_w1.asb: refused (argument block not 24 bytes), exit 0"; \
	  sp 3 "expect-refusal on clksw" "control: the interface check accepted" --sampler --expect-refusal --blob clksw_w1.asb; \
	  echo "control: smuclk_test --sampler --expect-refusal on clksw_w1.asb fails, exit 3 (the control sees an accepted blob)"; \
	  sp 1 "check-only on clk" "not clksw.s's interface" --sampler --check-only --blob clk_w1.asb; \
	  echo "control: smuclk_test --sampler --check-only on clk_w1.asb refused, exit 1"; \
	  sp 1 "base" "^\[file\]" $$B --file freq --from 1000 --to 2000 $$R $$G; \
	  if echo "$$out" | grep -q refused; then echo "FAIL: the base line was refused: $$out"; exit 1; fi; \
	  echo "control: smuclk_test $$B --file freq --from 1000 --to 2000: every argument check passed, the file check ran, then the device (none here): exit 1, nothing written"; \
	  sp 1 "base no-reads" "exit code 1" $$B --no-reads --from 1000 --no-write $$R $$G; \
	  if echo "$$out" | grep -q "refused\|^\[file\]"; then echo "FAIL: the --no-reads base line was refused or ran the file check: $$out"; exit 1; fi; \
	  echo "control: smuclk_test $$B --no-reads --from 1000 --no-write: every argument check passed, no file check: exit 1 at the device, nothing written"; \
	  sp 4 "no debugfs file" "refused: no " $$B --file freq --from 1000 --to 2000 --debugfs-root $$t/n $$G; \
	  if echo "$$out" | grep -q "amdgpu node\|^\[dev"; then echo "FAIL: the device was opened before the file check: $$out"; exit 1; fi; \
	  echo "control: smuclk_test --sampler with no debugfs file: refused by the file check before the device is opened, exit 4"; \
	  sp 1 "no blob" "blob, --from and --out are required" --sampler --file freq --from 1000 --to 2000 $$R $$G; \
	  sp 1 "to with no-write" "exactly one of --to and --no-write" $$B --file freq --from 1000 --to 2000 --no-write $$R $$G; \
	  sp 1 "neither to nor no-write" "exactly one of --to and --no-write" $$B --file freq --from 1000 $$R $$G; \
	  sp 1 "no file, no no-reads" "exactly one of --file" $$B --from 1000 --to 2000 $$R $$G; \
	  sp 1 "file and no-reads" "exactly one of --file" $$B --file freq --no-reads --from 1000 --to 2000 $$R $$G; \
	  echo "control: smuclk_test --sampler without --blob, with --to and --no-write, with neither, with neither / both of --file and --no-reads: each refused, exit 1"; \
	  for a in "--from 999 --to 2000" "--from 2001 --to 2000" "--from 1000 --to 2001" "--from 1000 --to 900" \
	    "--from 1999.5 --to 1000" "--from 1000,1000 --to 1000" "--from 1000 --no-write --to 2001"; do \
	    sp 1 "$$a" "not an integer clock in 1000-2000" $$B --file freq $$a $$R $$G; done; \
	  echo "control: smuclk_test --sampler with a clock out of 1000-2000 or not a plain integer (999, 2001, 900, 1999.5, 1000,1000): each refused, exit 1"; \
	  for v in "--voltage 1000" "--voltage=1050" "--volt 1000" "--vddc=1000" "--mv 1000"; do \
	    sp 1 "$$v" "a voltage argument" $$B --file freq --from 1000 --to 2000 $$v $$R $$G; done; \
	  sp 1 "positional" "positional argument" $$B --file freq --from 1000 --to 2000 1000 $$R $$G; \
	  echo "control: smuclk_test --sampler with --voltage / --volt / --vddc / --mv or a positional value: each refused, exit 1"; \
	  sp 1 "gap 10001" "gap-us '10001'" $$B --file freq --from 1000 --to 2000 --gap-us 10001 $$R $$G; \
	  sp 0 "gap 10000 check-only" "clksw.s's interface" $$B --check-only --gap-us 10000; \
	  echo "control: smuclk_test --sampler --gap-us 10001 refused, exit 1 (10000 accepted)"; \
	  sp 1 "gap without sampler" "are --sampler's" --file freq --once --gap-us 5 $$R; \
	  sp 1 "blob without sampler" "are --sampler's" --file freq --once --blob clksw_w1.asb $$R; \
	  echo "control: smuclk_test --gap-us or --blob without --sampler refused, exit 1"; \
	  sp 1 "no-device" "no-device is for" $$B --file freq --from 1000 --to 2000 --no-device $$R $$G; \
	  echo "control: smuclk_test --sampler --no-device refused, exit 1"; \
	  sp 1 "sampler and load" "exactly one mode" --sampler --load 1000 --blob clksw_w1.asb --check-only; \
	  echo "control: smuclk_test --sampler with --load refused (one mode), exit 1"; \
	  sp 1 "samples 0" "groups 1..8" $$B --file freq --from 1000 --to 2000 --samples 0 $$R $$G; \
	  sp 1 "too long" "the dispatch would take" $$B --file freq --from 1000 --to 2000 --samples 1048576 $$R $$G; \
	  sp 1 "no-dispatch with file" "no-dispatch writes no clock" $$B --no-dispatch --file freq; \
	  echo "control: smuclk_test --sampler --samples 0, a dispatch over 3 s, --no-dispatch with --file: each refused, exit 1"
	@# S6's smuclk_test --load (amendment 7 G8), no GPU here: the clocked ALU kernel's interface on the
	@# CPU (no device) and its controls; the plan's lines pass every argument check (the file check
	@# runs, then the device: none here, exit 1); the file check refuses before the device (exit 4);
	@# then each refusal, exit 1 before anything is opened or written (the fake pp_od_clk_voltage
	@# byte-identical, no repetition file)
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; mkdir -p "$$t/g/dri/0000:01:00.0" "$$t/n/dri/0000:01:00.0"; \
	  printf 'GetGfxFrequency 0x000007d0 ret 0\n' > "$$t/g/dri/0000:01:00.0/amdgpu_smu_gfxclk_freq"; \
	  printf 'QueryGfxclk 0x000007d0 ret 0\n' > "$$t/g/dri/0000:01:00.0/amdgpu_smu_gfxclk_query"; \
	  printf 'OD_SCLK:\n0: 37Mhz *\nOD_VDDC:\n0: 993mV *\n' > "$$t/od"; cp "$$t/od" "$$t/orig"; \
	  lp() { want=$$1; what=$$2; grepw=$$3; shift 3; rc=0; out=$$(./smuclk_test "$$@" 2>&1) || rc=$$?; \
	    if [ $$rc -ne $$want ] || ! echo "$$out" | grep -q -- "$$grepw" || ! cmp -s "$$t/od" "$$t/orig" || [ -e "$$t/x-r0.bin" ]; then \
	      echo "FAIL smuclk_test --load $$what: exit $$rc (expected $$want, '$$grepw', the od file unchanged, no file): $$out"; exit 1; fi; }; \
	  G="--od-file $$t/od --out $$t/x"; R="--debugfs-root $$t/g"; B="--blob alu_aco_clock.asb"; \
	  lp 0 "check-only" "the clocked ALU kernel's interface" --load 1000 $$B --check-only; \
	  echo "ok: smuclk_test --load 1000 --blob alu_aco_clock.asb --check-only: the interface accepted, exit 0, no device"; \
	  lp 0 "expect-refusal" "refused.*not 32 bytes" --load 2000 --blob alu_aco.asb --expect-refusal; \
	  echo "ok: smuclk_test --load --expect-refusal --blob alu_aco.asb: refused (the 20-byte block), exit 0"; \
	  lp 3 "expect-refusal on the clocked kernel" "control: the interface check accepted" --load 1000 $$B --expect-refusal; \
	  echo "control: smuclk_test --load --expect-refusal on alu_aco_clock.asb fails, exit 3 (the control sees an accepted blob)"; \
	  lp 1 "check-only on alu_aco" "not the clocked ALU kernel" --load 1000 --blob alu_aco.asb --check-only; \
	  lp 1 "check-only on clksw" "not the clocked ALU kernel" --load 1000 --blob clksw_w1.asb --check-only; \
	  echo "control: smuclk_test --load --check-only on alu_aco.asb and on clksw_w1.asb refused, exit 1"; \
	  for f in freq query; do lp 1 "base $$f" "^\[file\]" --load 1000 --file $$f $$B --reps 5 $$R $$G; \
	    if echo "$$out" | grep -q refused; then echo "FAIL: the base line ($$f) was refused: $$out"; exit 1; fi; done; \
	  echo "control: smuclk_test --load 1000 --file freq|query $$B --reps 5: every argument check passed, the file check ran, then the device (none here): exit 1, nothing written"; \
	  lp 1 "base no-reads" "exit code 1" --load 2000 --no-reads $$B --reps 5 $$R $$G; \
	  if echo "$$out" | grep -q "refused\|^\[file\]"; then echo "FAIL: the --no-reads base line was refused or ran the file check: $$out"; exit 1; fi; \
	  echo "control: smuclk_test --load 2000 --no-reads: every argument check passed, no file check: exit 1 at the device, nothing written"; \
	  lp 4 "no debugfs file" "refused: no " --load 1000 --file freq $$B --debugfs-root $$t/n $$G; \
	  if echo "$$out" | grep -q "amdgpu node\|^\[dev"; then echo "FAIL: the device was opened before the file check: $$out"; exit 1; fi; \
	  echo "control: smuclk_test --load with no debugfs file: refused by the file check before the device is opened, exit 4"; \
	  lp 1 "wrong blob, real mode" "not the clocked ALU kernel" --load 1000 --file freq --blob alu_aco.asb $$R $$G; \
	  if echo "$$out" | grep -q "^\[file\]"; then echo "FAIL: the file check ran before the blob check: $$out"; exit 1; fi; \
	  echo "control: smuclk_test --load with alu_aco.asb refused before the file check, exit 1"; \
	  for p in 999 2001 1500.5 abc 1000,1000 -1000 ""; do lp 1 "P '$$p'" "not an integer clock in 1000-2000" --load "$$p" --file freq $$B $$R $$G; done; \
	  echo "control: smuclk_test --load 999 / 2001 / 1500.5 / abc / 1000,1000 / -1000 / '': each refused, exit 1"; \
	  for v in "--voltage 1000" "--voltage=1050" "--volt 1000" "--vddc=1000" "--mv 1000"; do \
	    lp 1 "$$v" "a voltage argument" --load 1000 --file freq $$B $$v $$R $$G; done; \
	  lp 1 "positional" "positional argument" --load 1000 --file freq $$B 1000 $$R $$G; \
	  echo "control: smuclk_test --load with --voltage / --volt / --vddc / --mv or a positional value: each refused, exit 1"; \
	  lp 1 "no blob" "needs --blob and --out" --load 1000 --file freq $$R $$G; \
	  lp 1 "no out" "needs --blob and --out" --load 1000 --file freq $$B $$R --od-file $$t/od; \
	  lp 1 "no file, no no-reads" "exactly one of --file" --load 1000 $$B $$R $$G; \
	  lp 1 "file and no-reads" "exactly one of --file" --load 1000 --file freq --no-reads $$B $$R $$G; \
	  lp 1 "both checks" "not together" --load 1000 $$B --check-only --expect-refusal; \
	  echo "control: smuclk_test --load without --blob, without --out, with neither / both of --file and --no-reads, both checks: each refused, exit 1"; \
	  for r in 0 101 -1 x; do lp 1 "reps $$r" "reps 1..100\|not a plain integer" --load 1000 --file freq $$B --reps $$r $$R $$G; done; \
	  echo "control: smuclk_test --load --reps 0 / 101 / -1 / x refused, exit 1"; \
	  for a in "--from 1000" "--to 2000" "--no-write" "--no-dispatch" "--gap-us 5" "--settle-ms 500" "--groups 2" "--samples 8" \
	    "--loops 4" "--after-ms 100" "--stall-at 1" "--stall-loops 1"; do \
	    lp 1 "$$a" "are --sampler's, not --load's" --load 1000 --file freq $$B $$a $$R $$G; done; \
	  echo "control: smuclk_test --load with any S4 sampler option (--from, --to, --no-write, --no-dispatch, --gap-us, --settle-ms, ...): each refused, exit 1"; \
	  lp 1 "idle counts" "are --idle's" --load 1000 --file freq $$B --burst 4 $$R $$G; \
	  lp 1 "no-device" "no-device is for" --load 1000 --file freq $$B --no-device $$R $$G; \
	  lp 1 "with once" "exactly one mode" --load 1000 --file freq --once $$B $$R $$G; \
	  echo "control: smuclk_test --load with --burst, --no-device or --once: each refused, exit 1"
	@# the SMC1 composers' round trip (amendment 3 B3, amendment 7 G8): smc1_selftest writes synthetic files
	@# with smc1_compose_sampler() and smc1_compose_load() (smuclk_test's), smuclk_judge.read_smc1 reads
	@# every field back; controls: mode 3 a truncated file, a wrong csw_bytes, a reserved bit, the no-reads
	@# bit on a freq file, an end code of 5, a record's file id, each refused; mode 4 each layout defect
	@# refused, each data defect (records, c0 / c1, a bracket) seen in load_error
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; ./smc1_selftest "$$t" > /dev/null; python3 -I smc1_roundtrip.py "$$t"
	@# S6's debugfs case (smuread_dbg.sh check, the design's section 2) on fake trees (DBG_ROOT): one real
	@# path through the dri/0 and dri/128 symlinks with mode 0444 accepted; another mode, two real paths, none: exit 4
	@set -e; t=$$(mktemp -d); trap 'rm -rf "$$t"' EXIT; \
	  mkt() { d="$$t/$$1/dri/0000:01:00.0"; mkdir -p "$$d"; for n in freq query; do : > "$$d/amdgpu_smu_gfxclk_$$n"; chmod $$2 "$$d/amdgpu_smu_gfxclk_$$n"; done; \
	    ln -s 0000:01:00.0 "$$t/$$1/dri/0"; ln -s 0000:01:00.0 "$$t/$$1/dri/128"; }; \
	  dc() { want=$$1; what=$$2; rc=0; out=$$(DBG_ROOT="$$t/$$3" sh smuread_dbg.sh check 2>&1) || rc=$$?; \
	    [ $$rc -eq $$want ] || { echo "FAIL smuread_dbg.sh $$what: exit $$rc, expected $$want: $$out"; exit 1; }; }; \
	  mkt a 0444; dc 0 good a; [ "$$(echo "$$out" | grep -c '^\[ok\]')" -eq 2 ] || { echo "FAIL: $$out"; exit 1; }; \
	  echo "ok: smuread_dbg.sh check: both files, one real path each through dri/0 and dri/128, mode 0444, exit 0"; \
	  mkt b 0644; dc 4 "mode 0644" b; echo "control: smuread_dbg.sh check: mode 0644 refused, exit 4"; \
	  mkt c 0444; mkdir -p "$$t/c/dri/0000:02:00.0"; : > "$$t/c/dri/0000:02:00.0/amdgpu_smu_gfxclk_freq"; chmod 0444 "$$t/c/dri/0000:02:00.0/amdgpu_smu_gfxclk_freq"; \
	  dc 4 "two real paths" c; echo "control: smuread_dbg.sh check: two real paths refused, exit 4"; \
	  mkdir -p "$$t/d/dri/0000:01:00.0"; dc 4 none d; echo "control: smuread_dbg.sh check: no file refused, exit 4"; \
	  rc=0; DBG_ROOT="$$t/a" sh smuread_dbg.sh bogus > /dev/null 2>&1 || rc=$$?; [ $$rc -eq 1 ] || { echo "FAIL: bogus verb $$rc"; exit 1; }; \
	  echo "control: smuread_dbg.sh: an unknown verb refused, exit 1"
	@# the clocked ALU kernel (S3b): its loop is alu_aco's byte for byte, the clock reads outside it;
	@# control: one byte of its body changed must be refused
	../compute/blob_test --generic alu_aco_clock.asb | tail -1 | grep -q "exit code 0" && echo "blob_test --generic alu_aco_clock.asb: ok" || { echo "blob_test --generic alu_aco_clock.asb: FAILED"; exit 1; }
	python3 -I alu_clock_static.py alu_aco.asb alu_aco_clock.asb
	mkdir -p ctl && python3 -I alu_clock_static.py --flip-body ctl/ctl_alu_clock_flip.asb alu_aco_clock.asb
	@out=$$(python3 -I alu_clock_static.py --expect-refusal alu_aco.asb ctl/ctl_alu_clock_flip.asb); \
	  echo "$$out" | grep -q "refused.*loop body differs" && echo "$$out" | tail -1 || { echo "FAIL: $$out"; exit 1; }
	@# S7 (research/bc250-power-characterization.md 5.1, K-b): its rule 5, the loop not unrolled; controls
	@# (clock_kernel_static.py --patch): the counter stepped by 2, compared with s1, a branch in the body
	@set -e; mkdir -p ctl; for c in "step-2:stepped by 2" "cmp-other:is not against iters" "branch-in-body:a branch inside the loop body"; do \
	  k=$${c%%:*}; why=$${c#*:}; python3 -I clock_kernel_static.py --patch $$k ctl/ctl_alu_clock_$$k.asb alu_aco_clock.asb > /dev/null; \
	  out=$$(python3 -I alu_clock_static.py --expect-refusal alu_aco.asb ctl/ctl_alu_clock_$$k.asb); \
	  echo "$$out" | grep -q "refused.*$$why" && echo "$$out" | tail -1 || { echo "FAIL: $$out"; exit 1; }; done
	@# S7's LDS and memory loads (lds.comp -DARIEL_CLOCK, mem.comp; clock_kernel_static.py): the reads outside
	@# the loop, the loop not unrolled, LDS without VALU FMA / one dword load and store; each rule's control
	@set -e; for b in lds_aco_clock.asb mem_aco_clock.asb; do ../compute/blob_test --generic $$b | tail -1 | grep -q "exit code 0" && \
	  echo "blob_test --generic $$b: ok" || { echo "blob_test --generic $$b: FAILED"; exit 1; }; done
	python3 -I clock_kernel_static.py lds lds_aco_clock.asb
	python3 -I clock_kernel_static.py mem mem_aco_clock.asb
	@set -e; mkdir -p ctl; for k in lds mem; do for c in "reads-in-loop:clock read inside the loop" "step-2:stepped by 2" \
	    "cmp-other:is not against iters" "second-back:2 backward branches" "branch-in-body:a branch inside the loop body"; do \
	  p=$${c%%:*}; why=$${c#*:}; python3 -I clock_kernel_static.py --patch $$p ctl/ctl_$${k}_clock_$$p.asb $${k}_aco_clock.asb > /dev/null; \
	  python3 -I clock_kernel_static.py --expect-refusal "$$why" $$k ctl/ctl_$${k}_clock_$$p.asb; done; done
	python3 -I clock_kernel_static.py --expect-refusal "VALU FMA" lds alu_aco_clock.asb
	python3 -I clock_kernel_static.py --expect-refusal "not one dword load and one dword store" mem lds_aco_clock.asb
	python3 -I clock_kernel_static.py --expect-refusal "lacks an LDS write or read" lds mem_aco_clock.asb
	@# its interface in clock mode; refused: alu_aco.asb in clock mode, the clocked blob outside it
	./alu_test --blob alu_aco_clock.asb --clock --check-only
	@out=$$(./alu_test --blob alu_aco.asb --clock --expect-refusal); echo "$$out" | grep -q "refused.*not 32 bytes" && \
	  echo "$$out" || { echo "FAIL: $$out"; exit 1; }
	@out=$$(./alu_test --blob alu_aco_clock.asb --expect-refusal); echo "$$out" | grep -q "refused.*not 20 bytes" && \
	  echo "$$out" || { echo "FAIL: $$out"; exit 1; }
	@# S7: in clock mode only the ALU clock kernel itself (clk_kernels.h's alu_aco_clock row: its name and
	@# its code's CRC-32, the table pm_sample sizes its destination by). lds_aco_clock and mem_aco_clock
	@# share the interface; mem_aco_clock would write 128 MiB past alu_test's 1 MiB destination.
	@# Controls: the ALU clock kernel accepted (--expect-refusal exit 3); mem_aco_clock renamed
	@# alu_aco_clock (its CRC not the row's) and alu_aco_clock renamed alu_aco_clocx refused; an
	@# unchanged copy with its CRCs recomputed accepted (the control of the control)
	@set -e; mkdir -p ctl; \
	  ref() { b=$$1; rc=0; out=$$(./alu_test --blob $$b --clock --expect-refusal 2>&1) || rc=$$?; \
	    if [ $$rc -ne 0 ] || ! echo "$$out" | grep -q "refused.*not the ALU clock kernel"; then \
	      echo "FAIL alu_test --clock --expect-refusal $$b: exit $$rc: $$out"; exit 1; fi; \
	    rc=0; out=$$(./alu_test --blob $$b --clock --check-only 2>&1) || rc=$$?; \
	    if [ $$rc -ne 1 ] || ! echo "$$out" | grep -q "not the ALU clock kernel"; then \
	      echo "FAIL alu_test --clock --check-only $$b: exit $$rc: $$out"; exit 1; fi; }; \
	  ref lds_aco_clock.asb; ref mem_aco_clock.asb; \
	  echo "ok: alu_test --clock: lds_aco_clock.asb and mem_aco_clock.asb refused (--expect-refusal exit 0, --check-only exit 1)"; \
	  rc=0; out=$$(./alu_test --blob alu_aco_clock.asb --clock --expect-refusal 2>&1) || rc=$$?; \
	  [ $$rc -eq 3 ] || { echo "FAIL alu_test --clock --expect-refusal alu_aco_clock.asb: exit $$rc, expected 3: $$out"; exit 1; }; \
	  echo "control: alu_test --clock --expect-refusal on alu_aco_clock.asb fails, exit 3 (the ALU clock kernel accepted)"; \
	  python3 -I -c "import sys; sys.path.insert(0, '.'); import pm_words_test as w; \
	    m = bytearray(open('mem_aco_clock.asb', 'rb').read()); m[176:189] = b'alu_aco_clock'; open(sys.argv[1], 'wb').write(w.recrc(m)); \
	    a = bytearray(open('alu_aco_clock.asb', 'rb').read()); assert a[176:189] == b'alu_aco_clock'; \
	    open(sys.argv[3], 'wb').write(w.recrc(bytearray(a))); a[176:189] = b'alu_aco_clocx'; open(sys.argv[2], 'wb').write(w.recrc(a))" \
	    ctl/ctl_clk_memname.asb ctl/ctl_clk_aluname.asb ctl/ctl_clk_same.asb; \
	  ref ctl/ctl_clk_memname.asb; ref ctl/ctl_clk_aluname.asb; \
	  echo "control: alu_test --clock: mem_aco_clock renamed alu_aco_clock and alu_aco_clock renamed alu_aco_clocx (CRCs recomputed) refused"; \
	  ./alu_test --blob ctl/ctl_clk_same.asb --clock --check-only > /dev/null || { echo "FAIL: alu_aco_clock.asb with its CRCs recomputed refused"; exit 1; }; \
	  echo "control of the control: alu_aco_clock.asb with its CRCs recomputed, unchanged, accepted"
	mkdir -p ctl && python3 make_controls.py ctl
	@set -e; for pair in "../compute/fill_aco.asb:argument block is not 20" "../compute/fill_cl.asb:argument block is not 20" \
	  "ctl/ctl_block.asb:workgroup is not 64x1x1" "ctl/ctl_tgid.asb:workgroup ids" \
	  "ctl/ctl_swap.asb:arguments neither kernarg" "ctl/ctl_short.asb:argument block is not 20"; do \
	  b=$${pair%%:*}; why=$${pair#*:}; out=$$(./alu_test --blob $$b --expect-refusal); \
	  echo "$$out" | grep -q "refused.*$$why" && echo "$$out" || { echo "FAIL $$b: $$out (expected: $$why)"; exit 1; }; done
	python3 alu_static.py aco=alu_aco.asb aco-fused=alu_aco_fused.asb aco-denorm=alu_aco_denorm.asb \
	  llvm=alu_cl.asb > static.txt
	cat static.txt
	@# --- LDS ---
	for b in $(LDSB) ctl/ctl_lds_under.asb; do ../compute/blob_test --generic $$b | tail -1 | grep -q "exit code 0" && \
	  echo "blob_test --generic $$b: ok" || { echo "blob_test --generic $$b: FAILED"; exit 1; }; done
	./lds_test --blob lds_aco.asb --words 256 --check-only
	for b in lds_aco_big.asb lds_aco_big_wgp.asb lds_cl_big.asb lds_cl_big_cu.asb; do ./lds_test --blob $$b --words 8192 --check-only || exit 1; done
	./lds_test --blob ctl/ctl_lds_under.asb --words 8192 --check-only --expect-wrong
	@set -e; for t in "lds_aco.asb:8192:LDS bytes are not 4 x" "ctl/ctl_lds_under.asb:8192:LDS bytes are not 4 x" \
	  "lds_aco_big.asb:256:LDS bytes are not 4 x" "alu_aco.asb:256:argument block is not 12" \
	  "../compute/fill_aco.asb:256:workgroup is not 256x1x1"; do \
	  b=$${t%%:*}; r=$${t#*:}; w=$${r%%:*}; why=$${r#*:}; out=$$(./lds_test --blob $$b --words $$w --expect-refusal); \
	  echo "$$out" | grep -qE "refused.*($$why)" && echo "$$out" || { echo "FAIL $$b: $$out (expected: $$why)"; exit 1; }; done
	@out=$$(./lds_test --blob lds_aco_big.asb --words 8192 --check-only --expect-wrong 2>&1); \
	  echo "$$out" | grep -q "not an under-allocated control" && echo "control: --expect-wrong refuses a correctly sized blob" || \
	  { echo "FAIL: $$out"; exit 1; }
	@clang $(CLFLAGS) -mcumode -DLDS_WORDS=8192 lds_cl.cl -o ctl/lds_cl_cumode.co 2> /dev/null; \
	  out=$$($(PACK) --elf ctl/lds_cl_cumode.co --kernel ariel_lds --args ptr,u32 --cu-mode --out /dev/null 2>&1); \
	  echo "$$out" | grep -q "already compiled for CU mode" && \
	  echo "control: asb_pack --cu-mode refuses CU-compiled code ($$out)" || { echo "FAIL: $$out"; exit 1; }
	python3 lds_static.py aco-1k=lds_aco.asb aco-32k=lds_aco_big.asb aco-32k-wgp=lds_aco_big_wgp.asb \
	  llvm-32k=lds_cl_big.asb llvm-32k-cu=lds_cl_big_cu.asb ctl-under=ctl/ctl_lds_under.asb | tee -a static.txt

# The mutation run of clksw_judge.py (S4's verdict): each rule and tolerance changed in turn must
# fail the judge's selftest; the survivors must be exactly clksw_mutate.py's EXPECTED_SURVIVORS.
# Not in `check`: it takes about 70 minutes on 8 CPUs (measured 2026-11-27, amendment 4, 167 mutants).
mutate-clksw:
	python3 -I clksw_mutate.py

clean:
	rm -f $(PROGS) *.co *.asb *.remarks static.txt clk.o clk.bin clk.lst clksw.o clksw.bin clksw.lst
	rm -rf ctl
	$(MAKE) -C $(SDK) clean

FORCE:
# The mutation run of pm_judge.py (S6's section 8): each rule, term and control changed in turn must
# fail its selftest; the survivors must be exactly pm_mutate.py's EXPECTED_SURVIVORS.
mutate-pm:
	python3 -I pm_mutate.py

# The mutation run of smuclk_verdict.py (S6's sections 4-7) and smuclk_target.py (amendment 8 H3):
# each rule, threshold and data check changed in turn must fail its selftest; the survivors must be
# exactly smuclk_mutate.py's EXPECTED_SURVIVORS. Not in `check`: about 20 minutes on 8 CPUs (156 mutants).
mutate-smuclk:
	python3 -I smuclk_mutate.py

# The mutation run of S7's judges (char_judge.py against char_judge_selftest.py, char_fit.py against
# its --selftest) and the check logic of pc_words_test.py / pm_words_test.py (against the built
# programs' dumps and their controls): the survivors must be exactly char_mutate.py's
# EXPECTED_SURVIVORS. Not in `check`: about 70 minutes on 8 CPUs (333 mutants); in the build container.
mutate-char: pc_sample pm_sample
	python3 -I char_mutate.py

.PHONY: all check clean mutate-clksw mutate-pm mutate-smuclk mutate-char FORCE
