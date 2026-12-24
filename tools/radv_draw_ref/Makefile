# SPDX-License-Identifier: MIT
# Project Ariel - RADV draw reference (see radv_draw_ref.c). Builds and runs in ariel-mesa:
#   make -C tools/radv_draw_ref          build
#   make -C tools/radv_draw_ref timestamp  vkCmdWriteTimestamp2 references into tests/perf/radv_ref/
#   make -C tools/radv_draw_ref update   run RADV (drm-shim gfx1013, legacy VS) on the triangle and
#                                        write the reference into tests/graphics/radv_ref/ (versioned)
#
# RADV_DEBUG: nongg = legacy VS (as Phase 3 step 1); dumpibs = print every submitted IB;
# noibchaining = no gfx_init IB, so the graphics preamble (CLEAR_STATE ...) is emitted inline and
# appears in the dump (radv_device.c: radv_create_gfx_preamble() is skipped with it).

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra
LDLIBS  += -lvulkan
GPU_ID  ?= gfx1013
SPV     := ../shaderc/tri_vs.spv ../shaderc/tri_fs.spv
# depth references: tri_z_vs (tri.vert + one z per triangle, Phase 3 step 3), as the board test draws
SPVZ    := ../shaderc/tri_z_vs.spv ../shaderc/tri_fs.spv
# Phase 3 step 4: one smooth + one flat varying (4a); a texture sampled at a smooth uv (4b).
# Built by `make -C ../shaderc spv4`.
SPVUV   := ../shaderc/tri_uv_vs.spv ../shaderc/tri_uv_fs.spv
SPVTEX  := ../shaderc/tri_tex_vs.spv ../shaderc/tri_tex_fs.spv
REF     := ../../tests/graphics/radv_ref
MESA    ?= /opt/src/mesa-26.2.6

all: radv_draw_ref

radv_draw_ref: radv_draw_ref.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

update: radv_draw_ref
	RADV_DEBUG=nongg,dumpibs,noibchaining LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) \
		./radv_draw_ref $(SPV) > run.raw 2> ibs.raw
	# second size, only for the linear row pitch rule (1000 px is not a multiple of 64)
	RADV_DEBUG=nongg LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) \
		./radv_draw_ref $(SPV) --size 1000x8 > run1000.raw
	# [dev] lines name the host CPU (the drm-shim device name): not versioned
	grep -v '^\[dev\]' run.raw > $(REF)/tri_run.txt
	grep -v '^\[dev\]' run1000.raw > $(REF)/tri_run_1000.txt
	rm -f run.raw run1000.raw
	sed 's/\x1b\[[0-9;]*m//g' ibs.raw > $(REF)/tri_ibs.txt
	python3 ib_extract.py $(REF)/tri_ibs.txt $(REF)/tri --gfx10-json $(MESA)/src/amd/registers/gfx10.json
	rm -f ibs.raw
	# the same draw into a B8G8R8A8_UNORM target (the scanout's byte order, Phase 3 step 1 part 4)
	RADV_DEBUG=nongg,dumpibs,noibchaining LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) \
		./radv_draw_ref $(SPV) --bgra > runbgra.raw 2> ibsbgra.raw
	grep -v '^\[dev\]' runbgra.raw > $(REF)/tri_bgra_run.txt
	sed 's/\x1b\[[0-9;]*m//g' ibsbgra.raw > $(REF)/tri_bgra_ibs.txt
	python3 ib_extract.py $(REF)/tri_bgra_ibs.txt $(REF)/tri_bgra
	rm -f runbgra.raw ibsbgra.raw
	# Phase 3 step 3: the same draw with an optimal-tiled depth target, test LESS, writes on, loadOp
	# LOAD. nohiz = no HTILE (the SDK's first depth step); d32_htile = RADV's default, kept for later.
	$(MAKE) depth_ref NAME=tri_depth DBG=nongg,dumpibs,noibchaining,nohiz ARGS="--depth d32"
	$(MAKE) depth_ref NAME=tri_depth16 DBG=nongg,dumpibs,noibchaining,nohiz ARGS="--depth d16"
	$(MAKE) depth_ref NAME=tri_depth_htile DBG=nongg,dumpibs,noibchaining ARGS="--depth d32"
	# depth surface sizes (64 KiB Z blocks) at sizes that tell the block shape apart
	for s in 2560x1080 1000x600 129x129 64x64 1x1; do for f in d32 d16; do \
		RADV_DEBUG=nongg,nohiz LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) \
			./radv_draw_ref $(SPVZ) --depth $$f --size $$s | grep '^\[depth\]'; done; done \
		> $(REF)/tri_depth_sizes.txt
	# Phase 3 step 4a: interpolants; 4b: a linear RGBA8 texture + nearest sampler in set 0 (PS)
	$(MAKE) depth_ref NAME=tri_uv DBG=nongg,dumpibs,noibchaining SHADERS="$(SPVUV)" ARGS=""
	$(MAKE) depth_ref NAME=tri_tex DBG=nongg,dumpibs,noibchaining SHADERS="$(SPVTEX)" ARGS="--tex 2560x1080"
	# what each adds to the triangle's state (reg_diff.py), versioned next to the IBs
	python3 reg_diff.py $(REF)/tri $(REF)/tri_uv --gfx10-json $(MESA)/src/amd/registers/gfx10.json \
		> $(REF)/tri_uv_diff.txt
	python3 reg_diff.py $(REF)/tri $(REF)/tri_tex --gfx10-json $(MESA)/src/amd/registers/gfx10.json \
		> $(REF)/tri_tex_diff.txt
	$(MAKE) cube

# Phase 3 step 5 (the cube): static vertex input, a uniform buffer in the VS, vkCmdDrawIndexed,
# culling, D32 depth without HTILE, the step 4b texture in the PS. Each variant changes one thing
# against "cube"; reg_diff.py records what it changes. Needs `make -C ../shaderc spv4 spv5`.
SPVCUBE := ../shaderc/cube_vs.spv ../shaderc/tri_tex_fs.spv
CUBEARGS := --tex 2560x1080 --cube --depth d32
CUBEDBG := nongg,dumpibs,noibchaining,nohiz
G10J    := $(MESA)/src/amd/registers/gfx10.json
cube: radv_draw_ref
	$(MAKE) depth_ref NAME=cube DBG=$(CUBEDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back"
	$(MAKE) depth_ref NAME=cube_nocull DBG=$(CUBEDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull none"
	$(MAKE) depth_ref NAME=cube_front DBG=$(CUBEDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull front"
	$(MAKE) depth_ref NAME=cube_cw DBG=$(CUBEDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back --front cw"
	$(MAKE) depth_ref NAME=cube_vo4 DBG=$(CUBEDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back --vertex-offset 4"
	$(MAKE) depth_ref NAME=cube_u32 DBG=$(CUBEDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back --index u32"
	python3 reg_diff.py $(REF)/tri_tex $(REF)/cube --gfx10-json $(G10J) > $(REF)/cube_diff.txt
	python3 reg_diff.py $(REF)/tri_depth $(REF)/cube_nocull --gfx10-json $(G10J) > $(REF)/cube_nocull_diff.txt
	for v in nocull front cw vo4 u32; do \
		python3 reg_diff.py $(REF)/cube $(REF)/cube_$$v --gfx10-json $(G10J) > $(REF)/cube_$${v}_vs_cube.txt; done

# NGG survey (after Phase 3; sdk/PROPOSAL-ngg.md): the triangle and the cube on RADV's default vertex
# path for gfx1013, NGG (radv_physical_device.c: use_ngg on GFX10 except NAVI14). NGG culling is on
# by default on GFX10 with more than one RB (use_ngg_culling); nonggc turns it off, and RADV's VS
# is then an NGG passthrough shader (radv_shader_info.c, radv_lower_ngg). Each ngg_* is compared
# with its legacy reference and the culling one with the passthrough one.
NGGDBG  := dumpibs,noibchaining
ngg: radv_draw_ref
	$(MAKE) depth_ref NAME=ngg_tri DBG=$(NGGDBG) SHADERS="$(SPV)" ARGS=""
	$(MAKE) depth_ref NAME=ngg_tri_nonggc DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS=""
	$(MAKE) depth_ref NAME=ngg_cube DBG=nohiz,$(NGGDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back"
	$(MAKE) depth_ref NAME=ngg_cube_nonggc DBG=nonggc,nohiz,$(NGGDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back"
	python3 reg_diff.py $(REF)/tri $(REF)/ngg_tri_nonggc --gfx10-json $(G10J) > $(REF)/ngg_tri_nonggc_vs_tri.txt
	python3 reg_diff.py $(REF)/ngg_tri_nonggc $(REF)/ngg_tri --gfx10-json $(G10J) > $(REF)/ngg_tri_vs_nonggc.txt
	python3 reg_diff.py $(REF)/cube $(REF)/ngg_cube_nonggc --gfx10-json $(G10J) > $(REF)/ngg_cube_nonggc_vs_cube.txt
	python3 reg_diff.py $(REF)/ngg_cube_nonggc $(REF)/ngg_cube --gfx10-json $(G10J) > $(REF)/ngg_cube_vs_nonggc.txt
	# NGG step 2 (sdk/PROPOSAL-ngg.md): the passthrough references of the other step 1-5 draws, for
	# draw_ib_test (varyings, the texture in the PS, depth without HTILE)
	$(MAKE) depth_ref NAME=ngg_tri_uv_nonggc DBG=nonggc,$(NGGDBG) SHADERS="$(SPVUV)" ARGS=""
	$(MAKE) depth_ref NAME=ngg_tri_tex_nonggc DBG=nonggc,$(NGGDBG) SHADERS="$(SPVTEX)" ARGS="--tex 2560x1080"
	$(MAKE) depth_ref NAME=ngg_tri_depth_nonggc DBG=nonggc,nohiz,$(NGGDBG) ARGS="--depth d32"
	for v in tri_uv tri_tex tri_depth; do \
		python3 reg_diff.py $(REF)/$$v $(REF)/ngg_$${v}_nonggc --gfx10-json $(G10J) > $(REF)/ngg_$${v}_nonggc_vs_$$v.txt; done
	$(MAKE) ngg_aco NAME=ngg_tri_nonggc DBG=nonggc SHADERS="$(SPV)" ARGS=""
	$(MAKE) ngg_aco NAME=ngg_cube_nonggc DBG=nonggc,nohiz SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back"
	$(MAKE) ngg_aco NAME=ngg_cube DBG=nohiz SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back"

# Blending survey (sdk/PROPOSAL-blend.md): the NGG passthrough triangle (the SDK's RADV configuration)
# with each blend preset of radv_draw_ref.c, a write mask, and the scanout's B8G8R8A8 format; each
# compared with the same draw without blending (ngg_tri_nonggc / ngg_tri_bgra_nonggc).
BLENDS  := alpha premul add minmax revsub const srcsat
blend: radv_draw_ref
	for b in $(BLENDS); do $(MAKE) depth_ref NAME=blend_$$b DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS="--blend $$b"; \
		python3 reg_diff.py $(REF)/ngg_tri_nonggc $(REF)/blend_$$b --gfx10-json $(G10J) > $(REF)/blend_$${b}_diff.txt; done
	$(MAKE) depth_ref NAME=blend_mask3 DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS="--write-mask 3"
	$(MAKE) depth_ref NAME=blend_mask0 DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS="--write-mask 0"
	$(MAKE) depth_ref NAME=blend_alpha_mask7 DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS="--blend alpha --write-mask 7"
	for v in mask3 mask0 alpha_mask7; do \
		python3 reg_diff.py $(REF)/ngg_tri_nonggc $(REF)/blend_$$v --gfx10-json $(G10J) > $(REF)/blend_$${v}_diff.txt; done
	$(MAKE) depth_ref NAME=ngg_tri_bgra_nonggc DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS="--bgra"
	$(MAKE) depth_ref NAME=blend_alpha_bgra DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS="--bgra --blend alpha"
	python3 reg_diff.py $(REF)/ngg_tri_bgra_nonggc $(REF)/blend_alpha_bgra --gfx10-json $(G10J) \
		> $(REF)/blend_alpha_bgra_diff.txt

# HTILE survey (sdk/PROPOSAL-htile.md): the NGG passthrough depth triangle (the SDK's RADV
# configuration, as ngg_tri_depth_nonggc) with RADV's default HTILE. TC-compatible (the image is
# SAMPLED) with loadOp LOAD, CLEAR 1.0 and CLEAR 0.0 (the fast clear and the gfx1013 Z-range
# word); the depth-only mode (--depth-attach-only: not TC-compatible) with LOAD and CLEAR 0.5;
# D16 TC with LOAD. Each compared with the no-HTILE reference.
htile: radv_draw_ref
	$(MAKE) depth_ref NAME=htile_tc DBG=nonggc,$(NGGDBG) ARGS="--depth d32"
	$(MAKE) depth_ref NAME=htile_tc_clear1 DBG=nonggc,$(NGGDBG) ARGS="--depth d32 --zclear 1"
	$(MAKE) depth_ref NAME=htile_tc_clear0 DBG=nonggc,$(NGGDBG) ARGS="--depth d32 --zclear 0"
	$(MAKE) depth_ref NAME=htile_do DBG=nonggc,$(NGGDBG) ARGS="--depth d32 --depth-attach-only"
	$(MAKE) depth_ref NAME=htile_do_clear05 DBG=nonggc,$(NGGDBG) ARGS="--depth d32 --depth-attach-only --zclear 0.5"
	$(MAKE) depth_ref NAME=htile_tc16 DBG=nonggc,$(NGGDBG) ARGS="--depth d16"
	for v in htile_tc htile_tc_clear1 htile_tc_clear0 htile_do htile_do_clear05; do \
		python3 reg_diff.py $(REF)/ngg_tri_depth_nonggc $(REF)/$$v --gfx10-json $(G10J) > $(REF)/$${v}_diff.txt; done
	python3 reg_diff.py $(REF)/htile_tc $(REF)/htile_tc16 --gfx10-json $(G10J) > $(REF)/htile_tc16_vs_tc.txt

# GPU timestamps (sdk/PROPOSAL-telemetry.md, Phase 4): the NGG passthrough triangle with
# vkCmdWriteTimestamp2 at TOP_OF_PIPE (first thing in the command buffer) and BOTTOM_OF_PIPE (after
# the rendering), host-reset query pool; tests/perf/ts_ib_test.c compares ariel_cmd_write_timestamp()
# with the two packets. Written into tests/perf/radv_ref/ (versioned).
REF4    := ../../tests/perf/radv_ref
timestamp: radv_draw_ref
	mkdir -p $(REF4)
	$(MAKE) depth_ref REF=$(REF4) NAME=ts DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS="--timestamps"

# The compute queue's preamble (sdk/PROPOSAL-compute-queue/proposal.md, 4A): --compute-queue submits one empty
# command buffer on a compute-only queue. On gfx1013 Mesa exposes none (ac_gpu_info.c
# ac_fill_hw_ip_info(), "GFX1013 is known to have broken compute queue", Mesa 7271b8ee, MR 33116):
# cq_gfx1013_run.txt keeps that refusal. The queue's preamble is taken on navi10 (GFX10, the same
# gfx10_init_compute_preamble_state() branch, 2 SEs as the BC-250); draw_ib_test section 13 checks
# that it writes the registers and values of the compute block in gfx1013's graphics preamble.
compute: radv_draw_ref
	mkdir -p $(REF4)
	! RADV_DEBUG=dumpibs,noibchaining LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) \
		./radv_draw_ref --compute-queue > cq.raw 2>&1
	grep -v '^\[dev\]' cq.raw > $(REF4)/cq_gfx1013_run.txt
	RADV_DEBUG=dumpibs,noibchaining LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=navi10 \
		./radv_draw_ref --compute-queue > cq.raw 2> cq_ibs.raw
	grep -v '^\[dev\]' cq.raw > $(REF4)/cq_navi10_run.txt
	sed 's/\x1b\[[0-9;]*m//g' cq_ibs.raw > $(REF4)/cq_navi10_ibs.txt
	python3 ib_extract.py $(REF4)/cq_navi10_ibs.txt $(REF4)/cq_navi10
	rm -f cq.raw cq_ibs.raw

# A title's compute jobs on the graphics ring (sdk/PROPOSAL-compute-queue/amendment-1.md amendment 1,
# Concretely 2): --compute-on-gfx records, on gfx1013's only queue family (the general one), the
# jobs an Acb writes; system/test_agc_cb compares the engine fields of Ariel's Acb* packets with
# these. Written into tests/perf/radv_ref/cqgfx_* (versioned).
cq_gfx.spv: ../../tests/perf/cq_gfx.comp
	glslangValidator -V --target-env vulkan1.3 -o $@ $<
cqgfx: radv_draw_ref cq_gfx.spv
	mkdir -p $(REF4)
	RADV_DEBUG=dumpibs,noibchaining LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) \
		./radv_draw_ref --compute-on-gfx cq_gfx.spv > cq.raw 2> cq_ibs.raw
	grep -v '^\[dev\]' cq.raw > $(REF4)/cqgfx_run.txt
	sed 's/\x1b\[[0-9;]*m//g' cq_ibs.raw > $(REF4)/cqgfx_ibs.txt
	python3 ib_extract.py $(REF4)/cqgfx_ibs.txt $(REF4)/cqgfx
	rm -f cq.raw cq_ibs.raw cq_gfx.spv

# Instanced draws (sdk/PROPOSAL-instancing.md, Phase 4): the NGG passthrough cube (as
# ngg_cube_nonggc, the SDK's RADV configuration) drawn with N instances and a first instance, with
# a per-instance binding (tests/perf/cube_inst.vert, --inst-attr) or gl_InstanceIndex alone
# (tests/perf/cube_iid.vert). Each compared with the single-instance cube; ACO's VS kept for the two
# new shaders. Needs `make -C ../shaderc spv_inst`. Written into tests/perf/radv_ref/ (versioned).
SPVINST := ../shaderc/cube_inst_vs.spv ../shaderc/tri_tex_fs.spv
SPVIID  := ../shaderc/cube_iid_vs.spv ../shaderc/tri_tex_fs.spv
INSTDBG := nonggc,nohiz,$(NGGDBG)
instancing: radv_draw_ref
	mkdir -p $(REF4)
	$(MAKE) depth_ref REF=$(REF4) NAME=inst_cube_n1 DBG=$(INSTDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back"
	$(MAKE) depth_ref REF=$(REF4) NAME=inst_cube_n4 DBG=$(INSTDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back --instances 4"
	$(MAKE) depth_ref REF=$(REF4) NAME=inst_attr_n4 DBG=$(INSTDBG) SHADERS="$(SPVINST)" ARGS="$(CUBEARGS) --cull back --inst-attr --instances 4"
	$(MAKE) depth_ref REF=$(REF4) NAME=inst_attr_n4_f7 DBG=$(INSTDBG) SHADERS="$(SPVINST)" ARGS="$(CUBEARGS) --cull back --inst-attr --instances 4 --first-instance 7"
	$(MAKE) depth_ref REF=$(REF4) NAME=inst_attr_n1000 DBG=$(INSTDBG) SHADERS="$(SPVINST)" ARGS="$(CUBEARGS) --cull back --inst-attr --instances 1000"
	$(MAKE) depth_ref REF=$(REF4) NAME=inst_iid_n4 DBG=$(INSTDBG) SHADERS="$(SPVIID)" ARGS="$(CUBEARGS) --cull back --instances 4"
	$(MAKE) depth_ref REF=$(REF4) NAME=inst_iid_n4_f7 DBG=$(INSTDBG) SHADERS="$(SPVIID)" ARGS="$(CUBEARGS) --cull back --instances 4 --first-instance 7"
	for v in cube_n4 attr_n4 attr_n4_f7 attr_n1000 iid_n4 iid_n4_f7; do \
	  python3 reg_diff.py $(REF4)/inst_cube_n1 $(REF4)/inst_$$v --gfx10-json $(G10J) > $(REF4)/inst_$${v}_diff.txt; done
	python3 reg_diff.py $(REF4)/inst_attr_n4 $(REF4)/inst_attr_n4_f7 --gfx10-json $(G10J) > $(REF4)/inst_attr_f7_vs_n4.txt
	$(MAKE) ngg_aco REF=$(REF4) NAME=inst_attr DBG=nonggc,nohiz SHADERS="$(SPVINST)" ARGS="$(CUBEARGS) --cull back --inst-attr --instances 4"
	$(MAKE) ngg_aco REF=$(REF4) NAME=inst_iid DBG=nonggc,nohiz SHADERS="$(SPVIID)" ARGS="$(CUBEARGS) --cull back --instances 4"

# Another CU count (sdk/PROPOSAL-ngg-late-alloc.md check 5): the NGG passthrough references of
# draw_ib_test's five draws on the drm-shim's gfx1013 with another CU map (cu_override.so: the shim's
# DEV_INFO answer with cu_bitmap / cu_active_number replaced; every other field the board's).
#   make ngg_cu NGGCU=36 CUMAP=0x3ff,0xff,0x3ff,0xff   the board's v4 map 0x1f,0x0f,0x1f,0x0f (36 CUs)
#   make ngg_cu NGGCU=40 CUMAP=0x3ff,0x3ff,0x3ff,0x3ff  every WGP (40 CUs)
cu_override.so: cu_override.c
	$(CC) $(CFLAGS) -shared -fPIC -I/usr/include/libdrm -o $@ $< -ldl
ngg_cu: radv_draw_ref cu_override.so
	mkdir -p $(REF)/cu$(NGGCU)
	$(MAKE) ngg_cu_refs REF=$(REF)/cu$(NGGCU) PRELOAD="./cu_override.so $(ARIEL_DRM_SHIM)" ARIEL_CU_BITMAP=$(CUMAP)
	echo "ARIEL_CU_BITMAP=$(CUMAP) (SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1)" > $(REF)/cu$(NGGCU)/cu_map.txt
	grep -h "num_cu\|min_good_cu_per_sa\|max_good_cu_per_sa" $(REF)/cu$(NGGCU)/info.txt >> $(REF)/cu$(NGGCU)/cu_map.txt
	grep -q "num_cu = $(NGGCU)$$" $(REF)/cu$(NGGCU)/cu_map.txt || { echo "RADV did not see $(NGGCU) CUs (cu_map.txt)"; exit 1; }
	rm -f $(REF)/cu$(NGGCU)/info.txt
ngg_cu_refs:
	ARIEL_CU_BITMAP=$(ARIEL_CU_BITMAP) RADV_DEBUG=info LD_PRELOAD="$(PRELOAD)" AMDGPU_GPU_ID=$(GPU_ID) 		./radv_draw_ref $(SPV) > $(REF)/info.txt 2>&1 || true
	ARIEL_CU_BITMAP=$(ARIEL_CU_BITMAP) $(MAKE) depth_ref NAME=ngg_tri_nonggc DBG=nonggc,$(NGGDBG) SHADERS="$(SPV)" ARGS=""
	ARIEL_CU_BITMAP=$(ARIEL_CU_BITMAP) $(MAKE) depth_ref NAME=ngg_tri_depth_nonggc DBG=nonggc,nohiz,$(NGGDBG) ARGS="--depth d32"
	ARIEL_CU_BITMAP=$(ARIEL_CU_BITMAP) $(MAKE) depth_ref NAME=ngg_tri_uv_nonggc DBG=nonggc,$(NGGDBG) SHADERS="$(SPVUV)" ARGS=""
	ARIEL_CU_BITMAP=$(ARIEL_CU_BITMAP) $(MAKE) depth_ref NAME=ngg_tri_tex_nonggc DBG=nonggc,$(NGGDBG) SHADERS="$(SPVTEX)" ARGS="--tex 2560x1080"
	ARIEL_CU_BITMAP=$(ARIEL_CU_BITMAP) $(MAKE) depth_ref NAME=ngg_cube_nonggc DBG=nonggc,nohiz,$(NGGDBG) SHADERS="$(SPVCUBE)" ARGS="$(CUBEARGS) --cull back"

# ACO's final code (after lowering to hardware instructions) for the NGG vertex shader of one
# reference, from RADV_DEBUG=shaders (no LLVM in the image, so print_program, not a disassembly)
ngg_aco: radv_draw_ref
	echo "# RADV_DEBUG=$(DBG),shaders radv_draw_ref $(SHADERS) $(ARGS) (gfx1013 drm-shim): ACO's NGG VS" > $(REF)/$(NAME)_vs_aco.txt
	RADV_DEBUG=$(DBG),shaders LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) \
		./radv_draw_ref $(SHADERS) $(ARGS) 2>&1 | awk 'prev ~ /^After lowering to hw instructions:/ && \
		/NEXT_GEN_GEOMETRY_SHADER/ { p = 1; print prev } p { print } p && /s_endpgm/ { exit } { prev = $$0 }' \
		>> $(REF)/$(NAME)_vs_aco.txt

# one reference: RADV_DEBUG=$(DBG), shaders $(SHADERS) (default: the depth pair), options $(ARGS)
SHADERS ?= $(SPVZ)
PRELOAD ?= $(ARIEL_DRM_SHIM)
depth_ref: radv_draw_ref
	RADV_DEBUG=$(DBG) LD_PRELOAD="$(PRELOAD)" AMDGPU_GPU_ID=$(GPU_ID) \
		./radv_draw_ref $(SHADERS) $(ARGS) > $(NAME).raw 2> $(NAME)_ibs.raw
	grep -v '^\[dev\]' $(NAME).raw > $(REF)/$(NAME)_run.txt
	sed 's/\x1b\[[0-9;]*m//g' $(NAME)_ibs.raw > $(REF)/$(NAME)_ibs.txt
	python3 ib_extract.py $(REF)/$(NAME)_ibs.txt $(REF)/$(NAME)
	rm -f $(NAME).raw $(NAME)_ibs.raw

clean:
	rm -f radv_draw_ref cu_override.so ibs.raw

.PHONY: all update depth_ref cube ngg ngg_cu ngg_cu_refs ngg_aco blend htile timestamp instancing clean
