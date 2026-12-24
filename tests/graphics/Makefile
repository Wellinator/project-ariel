# SPDX-License-Identifier: MIT
# Project Ariel - Phase 3: graphics pipeline (README.md)
#
# Step 1, the triangle: tri_vs.asb / tri_fs.asb from the versioned ACO outputs in aco/
# (built in ariel-mesa by tools/shaderc, `make update` there; `make test` checks they are
# reproducible).
#
#   make            blobs + programs (tri_test: the triangle offscreen, tests/plans/graphics.tests;
#                   tri_kms: on screen, tests/plans/graphics-kms.tests)
#   make check      CPU only: graphics blob checks (gfx_blob_test), the command buffers against
#                   RADV's (draw_ib_test, reference in radv_ref/ from tools/radv_draw_ref), the
#                   descriptors (desc_test), cube_kms's reference path (--dry-run), cube_test's
#                   reference at the plan's poses (--ref-only)

CC      ?= gcc
SDK     := ../../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -I$(SDK)/include -I.
PKGS    := libdrm libdrm_amdgpu
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS)) -lm
PACK    := python3 ../../tools/asb_pack.py

PROGS   := gfx_blob_test draw_ib_test tri_test tri_kms desc_test va32_test res_blob_test desc_read_test tri_depth_test tri_uv_test tex_test cube_test cube_kms blend_probe tri_blend_test texture_test sdk_bounds_test bvh_test texel_check
# Vertex shaders (sdk/PROPOSAL-ngg.md): NAME.asb is compiled for the NGG path (subgroup 64, CU mode: the
# PS5's), NAME_radv.asb for NGG in RADV's configuration (128, WGP mode), NAME_legacy.asb for the
# legacy hardware VS of Phase 3. NAME_ps5v.asb = NAME.asb with the other values PS5 binaries carry
# (GS / ES VGPR_COMP_CNT 3 / 3, VGT_GS_INSTANCE_CNT 0), a board check only.
VS      := tri_vs tri_z_vs tri_uv_vs tri_tex_vs cube_vs
# instanced cubes (sdk/PROPOSAL-instancing.md; ACO outputs in ../perf/aco/), draw_ib_test section 12
INSTB   := cube_inst_vs_radv.asb cube_inst_vs.asb cube_iid_vs_radv.asb cube_iid_vs.asb
BLOBS   := tri_fs.asb desc_read.asb tri_uv_fs.asb tri_tex_fs.asb depth_read.asb tri_tex_mip_fs.asb tri_tex_alpha_fs.asb \
           $(foreach v,$(VS),$(v).asb $(v)_radv.asb $(v)_legacy.asb $(v)_ps5v.asb)

# Hand-written pixel shaders for tri_blend_test --kill (title H's missing interface): kill/NAME.s
# --llvm-mc--> NAME.bin (.text) --asb_pack.py with kill/NAME.json--> NAME.asb
KILL    := tri_kill_skip_fs.asb tri_kill_null_fs.asb tri_uv_p10_fs.asb tri_uv_slots_fs.asb
BLOBS   += $(KILL)

# The ray tracing probe (tests/plans/graphics-bvh.tests): bvh/bvh_ray.s --llvm-mc--> .bin --asb_pack.py
# with bvh/bvh_ray.json--> bvh_ray.asb; bvh/bvh_ray.lst is its disassembly (llvm-objdump)
BLOBS   += bvh_ray.asb

all: $(PROGS) $(BLOBS)

kill/%.bin: kill/%.s
	llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1013 -mattr=+wavefrontsize64 -filetype=obj -o kill/$*.o $<
	llvm-objcopy -O binary --only-section=.text kill/$*.o $@
	rm -f kill/$*.o

bvh/%.bin: bvh/%.s
	llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1013 -mattr=+wavefrontsize64 -filetype=obj -o bvh/$*.o $<
	llvm-objdump -d --mcpu=gfx1013 --mattr=+wavefrontsize64 bvh/$*.o > bvh/$*.lst
	llvm-objcopy -O binary --only-section=.text bvh/$*.o $@
	rm -f bvh/$*.o

bvh_ray.asb: bvh/bvh_ray.bin bvh/bvh_ray.json ../../tools/asb_pack.py
	$(PACK) --code bvh/bvh_ray.bin --meta bvh/bvh_ray.json --out $@

tri_kill_%.asb: kill/tri_kill_%.bin kill/tri_kill_%.json ../../tools/asb_pack.py
	$(PACK) --code kill/tri_kill_$*.bin --meta kill/tri_kill_$*.json --out $@

# tri_uv_fs variants for tri_uv_test --ps: the flat inputs read through P10 (title H's way), and
# the three parameter slots of a flat input written as colors (kill/tri_uv_*_fs.s)
tri_uv_%_fs.asb: kill/tri_uv_%_fs.bin kill/tri_uv_%_fs.json ../../tools/asb_pack.py
	$(PACK) --code kill/tri_uv_$*_fs.bin --meta kill/tri_uv_$*_fs.json --out $@

%.asb: aco/%.bin aco/%.json ../../tools/asb_pack.py
	$(PACK) --code aco/$*.bin --meta aco/$*.json --out $@

cube_i%.asb: ../perf/aco/cube_i%.bin ../perf/aco/cube_i%.json ../../tools/asb_pack.py
	$(PACK) --code ../perf/aco/cube_i$*.bin --meta ../perf/aco/cube_i$*.json --out $@

%_ps5v.asb: aco/%.bin aco/%.json ../../tools/asb_pack.py
	$(PACK) --code aco/$*.bin --meta aco/$*.json --out $@ --name $*_ps5v --set gs_vgpr_comp_cnt=3 \
		--set es_vgpr_comp_cnt=3 --set ngg.vgt_gs_instance_cnt=0

$(SDK)/build/libariel.a: FORCE
	$(MAKE) -C $(SDK)

gfx_blob_test: gfx_blob_test.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

draw_ib_test: draw_ib_test.c radv_ref/tri_regs.inc kernel/clearstate_gfx10.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

tri_test: tri_test.c tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

desc_test: desc_test.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

va32_test: va32_test.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

res_blob_test: res_blob_test.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

sdk_bounds_test: sdk_bounds_test.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# .asb v4 format fixtures: code borrowed from tri_fs / fill_aco, never run (res_blob_test.c)
res_ps.asb: res/res_ps.json aco/tri_fs.bin ../../tools/asb_pack.py
	$(PACK) --code aco/tri_fs.bin --meta res/res_ps.json --out $@
res_cs.asb: res/res_cs.json ../compute/aco/fill_aco.bin ../../tools/asb_pack.py
	$(PACK) --code ../compute/aco/fill_aco.bin --meta res/res_cs.json --out $@

texel_check: texel_check.c texel.h
	$(CC) $(CFLAGS) -o $@ $<

bvh_test: bvh_test.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

desc_read_test: desc_read_test.c texel.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

tri_depth_test: tri_depth_test.c tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

tri_uv_test: tri_uv_test.c tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

tex_test: tex_test.c texel.h ../../tools/texc/tex_pattern.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

texture_test: texture_test.c ../../tools/texc/tex_pattern.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

cube_test: cube_test.c cube_ref.h tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

tri_blend_test: tri_blend_test.c blend_ref.h tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

blend_probe: blend_probe.c tri_ref.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

cube_kms: cube_kms.c cube_ref.h tri_ref.h frame_dump.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

tri_kms: tri_kms.c tri_ref.h frame_dump.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

../compute/fill.asb: FORCE
	$(MAKE) -C ../compute fill.asb

check: $(PROGS) $(BLOBS) $(INSTB) ../compute/fill.asb res_ps.asb res_cs.asb
	./gfx_blob_test tri_vs_legacy.asb tri_fs.asb cube_vs_legacy.asb ../compute/fill.asb tri_vs.asb cube_vs.asb \
		cube_vs_radv.asb cube_vs_ps5v.asb
	./draw_ib_test tri_vs_legacy.asb tri_fs.asb tri_z_vs_legacy.asb tri_uv_vs_legacy.asb tri_uv_fs.asb \
		tri_tex_vs_legacy.asb tri_tex_fs.asb cube_vs_legacy.asb radv_ref \
		$(foreach v,$(VS),$(v)_radv.asb) $(foreach v,$(VS),$(v).asb) $(INSTB) ../perf/radv_ref
	./desc_test desc_ref/radv_desc.txt desc_ref/radv_desc_depth.txt desc_ref/radv_desc_tex.txt \
		desc_ref/radv_desc_depth_htile.txt desc_ref/depth_layout.txt
	./texture_test atx desc_ref/radv_desc_tex.txt desc_ref/radv_hic_tex.txt   # .atx: parse, RADV's descriptor and bytes
	./res_blob_test res_ps.asb res_cs.asb
	./sdk_bounds_test     # the SDK's bounds (review C6): each wrapped or out-of-range request refused
	./texel_check         # the texture pattern of tex_test, desc_read_test and agc_draw; its control is inside
	./cube_kms --dry-run
	./cube_test --ref-only --size 1000x600 --poses 0,60,92,175,180,720,900 > /dev/null   # the plan's poses
	./cube_test --ref-only --cull none --poses 0,60,92,175,180,720,900 > /dev/null
	! ./cube_test --ref-only --poses 1440 > /dev/null 2>&1        # control: a pose outside the rotation is refused
	./cube_test --ref-only --grid 4 --size 1000x600 > /dev/null   # the 192-triangle mesh = the plain cube where both judge
	./cube_test --ref-only --grid 4 --size 1000x600 --cull none > /dev/null
	./cube_test --ref-only --grid 4 --size 1000x600 --poses 0,60,92,175,180,720,900 > /dev/null
	./cube_test --ref-only --grid 4 --size 1000x600 --control grid-uv > /dev/null   # control: a moved uv is seen
	! ./cube_test --ref-only --grid 2 --control index-last-subgroup > /dev/null 2>&1   # control: needs triangle 128
	./desc_read_test --check-only --blob desc_read.asb
	./bvh_test --ref-only > /dev/null    # the ray probe's reference = the hand-derived answers; the moved BVH is seen
	! ./desc_read_test --check-only --blob tri_fs.asb > /dev/null 2>&1   # control: another shader is refused
	python3 ../../tools/asb_pack_test.py      # the packer's refusals, each for its reason (controls inside)
	./tri_blend_test --self-test > /dev/null       # the blend model = the board's probe values and hand arithmetic
	python3 ../../tools/plan_blend_ref.py ../plans/graphics.tests   # every tri_blend_test line of the plan: no tie, controls visible
	./tex_test --blend --ref-only > /dev/null      # the font atlas model: hand arithmetic, FP16 alpha, controls visible
	./tex_test --blend --ref-only --color 1,1,1 > /dev/null
	! ./tex_test --blend --ref-only --color 0.3,0,0 > /dev/null 2>&1   # control: a color not exact in FP16 is refused
	python3 ../../tools/plan_lint.py --self-test   # control: a "||" in a command is refused
	python3 ../../tools/plan_lint.py ../plans/*.tests   # every plan line splits into the runner's 5 fields

clean:
	rm -f $(PROGS) *.asb kill/*.bin bvh/*.bin bvh/*.lst

FORCE:
.PHONY: all check clean FORCE
