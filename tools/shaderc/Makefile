# SPDX-License-Identifier: MIT
# Project Ariel - ariel-shaderc (see ariel_shaderc.c). Builds only inside ariel-mesa
# (docker/mesa/), against Mesa's own static libraries:
#   docker run --rm -v <repo>:/work -w /work/tools/shaderc ariel-mesa:26.2.6-f44 make
#   ... make test     # the fill (tests/compute/aco/) + the regression suite (tests/, run.py)
#   ... make update   # rewrite both sets of versioned outputs after a deliberate change

MESA    ?= /opt/src/mesa-26.2.6
B       := $(MESA)/build
CC      ?= gcc
CXX     ?= g++
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wno-unused-parameter -Wno-missing-field-initializers
CFLAGS  += $(shell python3 mesa_flags.py $(B)/compile_commands.json)
INC     := -I$(MESA)/include -I$(MESA)/src -I$(MESA)/src/compiler -I$(MESA)/src/compiler/nir \
           -I$(MESA)/src/compiler/spirv -I$(MESA)/src/amd -I$(MESA)/src/amd/common \
           -I$(MESA)/src/amd/compiler \
           -I$(B)/src -I$(B)/src/compiler -I$(B)/src/compiler/nir -I$(B)/src/compiler/spirv \
           -I$(B)/src/amd/common -I$(B)/src/amd/compiler
LIBS    := $(B)/src/compiler/spirv/libvtn.a $(B)/src/amd/compiler/libaco.a \
           $(B)/src/amd/common/libamd_common.a $(B)/src/amd/addrlib/libaddrlib.a \
           $(B)/src/compiler/nir/libnir.a $(B)/src/compiler/libcompiler.a \
           $(B)/src/util/libmesa_util.a $(B)/src/util/libmesa_util_simd.a \
           $(B)/src/util/libmesa_util_clflush.a $(B)/src/util/libmesa_util_clflushopt.a \
           $(B)/src/c11/impl/libmesa_util_c11.a $(B)/src/util/blake3/libblake3.a
SYSLIBS := $(shell pkg-config --libs libdrm_amdgpu libdrm zlib libzstd expat 2>/dev/null) -lm -lpthread -ldl

PROBE   := ../aco_probe
PACK    := python3 ../asb_pack.py

all: ariel_shaderc

ariel_shaderc: ariel_shaderc.c
	$(CC) $(CFLAGS) $(INC) -c -o ariel_shaderc.o $<
	$(CXX) -o $@ ariel_shaderc.o -Wl,--start-group $(LIBS) -Wl,--end-group $(SYSLIBS)

$(PROBE)/fill.spv: $(PROBE)/fill.comp
	glslangValidator -V --target-env vulkan1.3 -o $@ $<

# The fill for the BC-250, checked three ways:
#  1. the output is reproducible: equal to the versioned tests/compute/aco/fill_aco.{bin,json}
#     (regenerate those with `make update` after a deliberate compiler or Mesa change);
#  2. LLVM disassembles the bytes as gfx1013 without an invalid instruction;
#  3. asb_pack.py accepts it (its own RSRC rule).
GOLD    := ../../tests/compute/aco

# Phase 4 kernels (tests/perf/README.md), versioned in tests/perf/aco/ for the ariel-dev image and
# checked the same way as the fill. Each build is name:spirv:flags.
#   ALU: GLSL fma (split), OpFmaKHR (fused), GLSL fma + DenormPreserve (FLOAT_MODE 0xf0, fused),
#        the split build with the clock sensor's reads around its loop (power S3b, -DARIEL_CLOCK)
#   LDS: 1 KiB (CU mode, RADV's rule), 32 KiB (CU), 32 KiB compiled for WGP mode (--wgp)
#   power S7 (research/bc250-power-characterization.md 5.1), S3b's interface: the LDS load
#        (lds.comp -DARIEL_CLOCK) and the memory load (mem.comp)
P4      := ../../tests/perf
P4_SPV  := alu.spv alu_fused.spv alu_denorm.spv alu_clock.spv lds.spv lds_big.spv lds_clock.spv mem_clock.spv
P4_OUT  := alu_aco:alu.spv: alu_aco_fused:alu_fused.spv: alu_aco_denorm:alu_denorm.spv: \
           alu_aco_clock:alu_clock.spv: lds_aco:lds.spv: lds_aco_big:lds_big.spv: lds_aco_big_wgp:lds_big.spv:--wgp \
           lds_aco_clock:lds_clock.spv: mem_aco_clock:mem_clock.spv:
GLSLV   := glslangValidator -V --target-env vulkan1.3
alu.spv: $(P4)/alu.comp
	$(GLSLV) -o $@ $<
alu_fused.spv: $(P4)/alu.comp
	$(GLSLV) -DARIEL_FUSED -o $@ $<
alu_denorm.spv: $(P4)/alu.comp
	$(GLSLV) -DARIEL_DENORM -o $@ $<
alu_clock.spv: $(P4)/alu.comp
	$(GLSLV) -DARIEL_CLOCK -o $@ $<
lds.spv: $(P4)/lds.comp
	$(GLSLV) -DLDS_WORDS=256 -o $@ $<
lds_big.spv: $(P4)/lds.comp
	$(GLSLV) -DLDS_WORDS=8192 -o $@ $<
lds_clock.spv: $(P4)/lds.comp
	$(GLSLV) -DARIEL_CLOCK -o $@ $<
mem_clock.spv: $(P4)/mem.comp
	$(GLSLV) -o $@ $<

# Phase 3 step 1 (tests/graphics/README/steps-1-3.md): the triangle's vertex and pixel shaders, versioned in
# tests/graphics/aco/ the same way.
P3      := ../../tests/graphics
# Step 2 (descriptors): desc_read, a compute shader reading a buffer, a texture and a sampler
# through the resource table (.asb v4).
# Step 3 (depth): tri_z_vs, tri.vert plus one z per triangle.
# Step 4: tri_uv (smooth + flat varyings), tri_tex (texture in the PS at a smooth uv).
P3_SPV  := tri_vs.spv tri_fs.spv desc_read.spv tri_z_vs.spv tri_uv_vs.spv tri_uv_fs.spv tri_tex_vs.spv \
           tri_tex_fs.spv depth_read.spv cube_vs.spv tri_tex_mip_fs.spv tri_tex_alpha_fs.spv
# After Phase 3 (sdk/PROPOSAL-ngg.md): every vertex shader is compiled for the NGG path by default
# (subgroup 64, CU mode: the PS5's), and twice more for the A/B checks on the board:
#   NAME_legacy  --legacy-vs: the legacy hardware VS of Phase 3 (byte for byte the old NAME)
#   NAME_radv    --ngg-radv: RADV's NGG configuration (subgroup 128, WGP mode), the one compared
#                with RADV's command buffers with no difference
P3_VS   := tri_vs tri_z_vs tri_uv_vs tri_tex_vs
P3_VARIANTS := $(foreach v,$(P3_VS),$(v)_legacy:$(v).spv:--legacy-vs $(v)_radv:$(v).spv:--ngg-radv)
P3_OUT  := tri_vs:tri_vs.spv: tri_fs:tri_fs.spv: desc_read:desc_read.spv: tri_z_vs:tri_z_vs.spv: \
           tri_uv_vs:tri_uv_vs.spv: tri_uv_fs:tri_uv_fs.spv: tri_tex_vs:tri_tex_vs.spv: tri_tex_fs:tri_tex_fs.spv: \
           depth_read:depth_read.spv: tri_tex_mip_fs:tri_tex_mip_fs.spv: tri_tex_alpha_fs:tri_tex_alpha_fs.spv: \
           $(P3_VARIANTS)
desc_read.spv: $(P3)/desc_read.comp
	$(GLSLV) -o $@ $<
tri_vs.spv: $(P3)/tri.vert
	$(GLSLV) -o $@ $<
tri_fs.spv: $(P3)/tri.frag
	$(GLSLV) -o $@ $<
tri_z_vs.spv: $(P3)/tri_z.vert
	$(GLSLV) -o $@ $<
# Step 4 (interpolants, texture in the PS): also the SPIR-V of the RADV references (tools/radv_draw_ref).
P3_SPV4 := tri_uv_vs.spv tri_uv_fs.spv tri_tex_vs.spv tri_tex_fs.spv
tri_uv_vs.spv: $(P3)/tri_uv.vert
	$(GLSLV) -o $@ $<
tri_uv_fs.spv: $(P3)/tri_uv.frag
	$(GLSLV) -o $@ $<
tri_tex_vs.spv: $(P3)/tri_tex.vert
	$(GLSLV) -o $@ $<
depth_read.spv: $(P3)/depth_read.comp
	$(GLSLV) -o $@ $<
tri_tex_fs.spv: $(P3)/tri_tex.frag
	$(GLSLV) -o $@ $<
# Mip levels (sdk/PROPOSAL-mips-tiling.md step 3): tri_tex.frag with texture(), the implicit LOD
tri_tex_mip_fs.spv: $(P3)/tri_tex_mip.frag
	$(GLSLV) -o $@ $<
# Board test 3 (the font atlas shape): the argument block's color, alpha = the texture's red channel
tri_tex_alpha_fs.spv: $(P3)/tri_tex_alpha.frag
	$(GLSLV) -o $@ $<
spv4: $(P3_SPV4)
# Step 5 (the cube): vertex input + a uniform buffer in the VS; the SPIR-V of the RADV references.
P3_SPV5 := cube_vs.spv
cube_vs.spv: $(P3)/cube.vert
	$(GLSLV) -o $@ $<
spv5: $(P3_SPV5)
# Phase 4, instanced cubes (sdk/PROPOSAL-instancing.md): the SPIR-V of the RADV references.
P4_SPVI := cube_inst_vs.spv cube_iid_vs.spv
cube_inst_vs.spv: $(P4)/cube_inst.vert
	$(GLSLV) -o $@ $<
cube_iid_vs.spv: $(P4)/cube_iid.vert
	$(GLSLV) -o $@ $<
spv_inst: $(P4_SPVI)
# Their blobs (tests/perf/aco/, versioned; tests/graphics/draw_ib_test section 12 packs the NGG ones): the default
# and RADV's configuration; for cube_inst also the legacy VS (tests/perf/cubes' NGG / legacy timing).
# cube_inst's location 2 per instance from binding 1 (stride 16).
INST_VI := --vertex-binding 1:16 --vertex-attrib 2:1:R32G32B32A32_SFLOAT:0:instance
P4_INST := cube_inst_vs:cube_inst_vs.spv:inst: cube_inst_vs_radv:cube_inst_vs.spv:inst:--ngg-radv \
           cube_inst_vs_legacy:cube_inst_vs.spv:inst:--legacy-vs \
           cube_iid_vs:cube_iid_vs.spv:: cube_iid_vs_radv:cube_iid_vs.spv::--ngg-radv
# The cube's VS is built with its vertex input (the options have spaces, so it is not in P3_OUT):
# binding 0 stride 20, position R32G32B32_SFLOAT at 0, uv R32G32_SFLOAT at 12 (sdk/PROPOSAL-cube.md).
CUBE_VI := --vertex-binding 0:20 --vertex-attrib 0:0:R32G32B32_SFLOAT:0 --vertex-attrib 1:0:R32G32_SFLOAT:12

# Phase 7 (sdk/PROPOSAL-launcher.md): the launcher's quads, versioned in shell/aco/. The VS's
# vertex input: binding 0 stride 32, position R32G32_SFLOAT at 0, uv R32G32_SFLOAT at 8, color
# R32G32B32A32_SFLOAT at 16. Only the default configuration (NGG, subgroup 64, CU mode).
P7      := ../../shell
UI_VI   := --vertex-binding 0:32 --vertex-attrib 0:0:R32G32_SFLOAT:0 --vertex-attrib 1:0:R32G32_SFLOAT:8 \
           --vertex-attrib 2:0:R32G32B32A32_SFLOAT:16
# the marine dust's VS: binding 0 stride 8 (the quad's corner R32G32_SFLOAT at 0), binding 1 stride 48 at instance
# rate (the mote: three R32G32B32A32_SFLOAT at 0, 16, 32; launcher/dust.h)
DUST_VI := --vertex-binding 0:8 --vertex-attrib 0:0:R32G32_SFLOAT:0 --vertex-binding 1:48 \
           --vertex-attrib 1:1:R32G32B32A32_SFLOAT:0:instance --vertex-attrib 2:1:R32G32B32A32_SFLOAT:16:instance \
           --vertex-attrib 3:1:R32G32B32A32_SFLOAT:32:instance
# the eased move's VS (launcher/ui.h struct ui_mvtx): binding 0 stride 84, to, from, offset and uv R32G32_SFLOAT at
# 0, 8, 16, 24, the color, the colour where the move began and the mask R32G32B32A32_SFLOAT at 32, 48 and 64, the
# view R32_SFLOAT at 80
MOVE_VI := --vertex-binding 0:84 --vertex-attrib 0:0:R32G32_SFLOAT:0 --vertex-attrib 1:0:R32G32_SFLOAT:8 \
           --vertex-attrib 2:0:R32G32_SFLOAT:16 --vertex-attrib 3:0:R32G32_SFLOAT:24 \
           --vertex-attrib 4:0:R32G32B32A32_SFLOAT:32 --vertex-attrib 5:0:R32G32B32A32_SFLOAT:48 \
           --vertex-attrib 6:0:R32G32B32A32_SFLOAT:64 --vertex-attrib 7:0:R32_SFLOAT:80
P7_SPV  := ui_vs.spv ui_fs.spv ui_img_fs.spv ui_shafts_fs.spv ui_dust_vs.spv ui_dust_fs.spv ui_move_vs.spv \
           ui_move_fs.spv ui_move_img_fs.spv ui_blur_across.spv ui_blur_comp.spv
ui_vs.spv: $(P7)/ui.vert
	$(GLSLV) -o $@ $<
ui_fs.spv: $(P7)/ui.frag
	$(GLSLV) -o $@ $<
# sdk/PROPOSAL-game-library.md: the covers' pixel shader (the RGBA image atlas)
ui_img_fs.spv: $(P7)/ui_img.frag
	$(GLSLV) -o $@ $<
# the light shafts over the backdrop (shell/README.md, the shafts step)
ui_shafts_fs.spv: $(P7)/ui_shafts.frag
	$(GLSLV) -o $@ $<
# the marine dust over the backdrop (shell/README.md, the dust step)
ui_dust_vs.spv: $(P7)/ui_dust.vert
	$(GLSLV) -o $@ $<
ui_dust_fs.spv: $(P7)/ui_dust.frag
	$(GLSLV) -o $@ $<
# the eased move of the launcher's quads (shell/README.md, the move step)
ui_move_vs.spv: $(P7)/ui_move.vert
	$(GLSLV) -o $@ $<
# the same quads' pixel shaders with the mask of a window (shell/README.md, the grid's mask step)
ui_move_fs.spv: $(P7)/ui_move.frag
	$(GLSLV) -o $@ $<
ui_move_img_fs.spv: $(P7)/ui_move_img.frag
	$(GLSLV) -o $@ $<
# the blurred backdrop's compute passes (shell/README.md, the blur on the GPU; launcher/backdrop.h)
ui_blur_across.spv: $(P7)/ui_blur_across.comp
	$(GLSLV) -o $@ $<
ui_blur_comp.spv: $(P7)/ui_blur_comp.comp
	$(GLSLV) -o $@ $<

test: ariel_shaderc $(PROBE)/fill.spv $(P4_SPV) $(P3_SPV) $(P7_SPV) $(P4_SPVI)
	./ariel_shaderc $(PROBE)/fill.spv --target gfx1013 --name fill_aco --out-bin fill_aco.bin --out-json fill_aco.json
	cmp fill_aco.bin $(GOLD)/fill_aco.bin && cmp fill_aco.json $(GOLD)/fill_aco.json
	@echo "reproducible: identical to $(GOLD)/fill_aco.bin and .json"
	python3 disasm.py fill_aco.bin --mcpu gfx1013
	$(PACK) --code fill_aco.bin --meta fill_aco.json --out fill_aco.asb
	@set -e; for b in $(P4_OUT); do n=$${b%%:*}; r=$${b#*:}; spv=$${r%%:*}; fl=$${r#*:}; \
	  ./ariel_shaderc $$spv $$fl --name $$n --out-bin $$n.bin --out-json $$n.json > /dev/null; \
	  cmp $$n.bin $(P4)/aco/$$n.bin; cmp $$n.json $(P4)/aco/$$n.json; python3 disasm.py $$n.bin > /dev/null; \
	  echo "reproducible, LLVM decodes it: $(P4)/aco/$$n"; done
	@set -e; for b in $(P3_OUT); do n=$${b%%:*}; r=$${b#*:}; spv=$${r%%:*}; fl=$${r#*:}; \
	  ./ariel_shaderc $$spv $$fl --name $$n --out-bin $$n.bin --out-json $$n.json > /dev/null; \
	  cmp $$n.bin $(P3)/aco/$$n.bin; cmp $$n.json $(P3)/aco/$$n.json; python3 disasm.py $$n.bin > /dev/null; \
	  $(PACK) --code $$n.bin --meta $$n.json --out $$n.asb > /dev/null; \
	  echo "reproducible, LLVM decodes it, asb_pack packs it: $(P3)/aco/$$n"; done
	@set -e; for b in cube_vs: cube_vs_legacy:--legacy-vs cube_vs_radv:--ngg-radv; do n=$${b%%:*}; fl=$${b#*:}; \
	  ./ariel_shaderc cube_vs.spv $(CUBE_VI) $$fl --name $$n --out-bin $$n.bin --out-json $$n.json > /dev/null; \
	  cmp $$n.bin $(P3)/aco/$$n.bin; cmp $$n.json $(P3)/aco/$$n.json; python3 disasm.py $$n.bin > /dev/null; \
	  $(PACK) --code $$n.bin --meta $$n.json --out $$n.asb > /dev/null; \
	  echo "reproducible, LLVM decodes it, asb_pack packs it: $(P3)/aco/$$n"; done
	@set -e; for n in ui_vs ui_fs ui_img_fs ui_shafts_fs ui_dust_vs ui_dust_fs ui_move_vs ui_move_fs ui_move_img_fs ui_blur_across ui_blur_comp; do vi=; [ $$n = ui_vs ] && vi='$(UI_VI)'; \
	  [ $$n = ui_dust_vs ] && vi='$(DUST_VI)'; [ $$n = ui_move_vs ] && vi='$(MOVE_VI)'; \
	  ./ariel_shaderc $$n.spv $$vi --name $$n --out-bin $$n.bin --out-json $$n.json > /dev/null; \
	  cmp $$n.bin $(P7)/aco/$$n.bin; cmp $$n.json $(P7)/aco/$$n.json; python3 disasm.py $$n.bin > /dev/null; \
	  $(PACK) --code $$n.bin --meta $$n.json --out $$n.asb > /dev/null; \
	  echo "reproducible, LLVM decodes it, asb_pack packs it: $(P7)/aco/$$n"; done
	@set -e; for b in $(P4_INST); do n=$${b%%:*}; r=$${b#*:}; spv=$${r%%:*}; r=$${r#*:}; vi=$${r%%:*}; fl=$${r#*:}; \
	  iv=; [ "$$vi" = inst ] && iv='$(INST_VI)'; \
	  ./ariel_shaderc $$spv $(CUBE_VI) $$iv $$fl --name $$n --out-bin $$n.bin --out-json $$n.json > /dev/null; \
	  cmp $$n.bin $(P4)/aco/$$n.bin; cmp $$n.json $(P4)/aco/$$n.json; python3 disasm.py $$n.bin > /dev/null; \
	  $(PACK) --code $$n.bin --meta $$n.json --out $$n.asb > /dev/null; \
	  echo "reproducible, LLVM decodes it, asb_pack packs it: $(P4)/aco/$$n"; done
	$(MAKE) -C ../../tests/compute blob_test
	python3 tests/run.py

# Fidelity with RADV for the resource-table cases (radv_cmp.py): the same SPIR-V and descriptor
# set through RADV on the gfx1013 drm-shim (aco_probe --set0); instructions, modifiers and
# memory offsets must be equal (registers renumbered by our ABI).
radv-cmp: ariel_shaderc
	$(MAKE) -C $(PROBE) aco_probe
	python3 radv_cmp.py

# Regression suite (tests/cases.txt, tests/run.py): kernels compiled, compared with
# tests/gold/, disassembled, ABI-checked, packed, blob-checked; refusals checked by reason.

update: ariel_shaderc $(PROBE)/fill.spv $(P4_SPV) $(P3_SPV) $(P7_SPV) $(P4_SPVI)
	mkdir -p $(GOLD) $(P4)/aco $(P3)/aco $(P7)/aco
	@set -e; for n in ui_vs ui_fs ui_img_fs ui_shafts_fs ui_dust_vs ui_dust_fs ui_move_vs ui_move_fs ui_move_img_fs ui_blur_across ui_blur_comp; do vi=; [ $$n = ui_vs ] && vi='$(UI_VI)'; \
	  [ $$n = ui_dust_vs ] && vi='$(DUST_VI)'; [ $$n = ui_move_vs ] && vi='$(MOVE_VI)'; \
	  ./ariel_shaderc $$n.spv $$vi --name $$n --out-bin $(P7)/aco/$$n.bin --out-json $(P7)/aco/$$n.json | head -1; done
	@set -e; for b in $(P3_OUT); do n=$${b%%:*}; r=$${b#*:}; spv=$${r%%:*}; fl=$${r#*:}; \
	  ./ariel_shaderc $$spv $$fl --name $$n --out-bin $(P3)/aco/$$n.bin --out-json $(P3)/aco/$$n.json | head -1; done
	@set -e; for b in cube_vs: cube_vs_legacy:--legacy-vs cube_vs_radv:--ngg-radv; do n=$${b%%:*}; fl=$${b#*:}; \
	  ./ariel_shaderc cube_vs.spv $(CUBE_VI) $$fl --name $$n --out-bin $(P3)/aco/$$n.bin \
	    --out-json $(P3)/aco/$$n.json | head -1; done
	@set -e; for b in $(P4_INST); do n=$${b%%:*}; r=$${b#*:}; spv=$${r%%:*}; r=$${r#*:}; vi=$${r%%:*}; fl=$${r#*:}; \
	  iv=; [ "$$vi" = inst ] && iv='$(INST_VI)'; \
	  ./ariel_shaderc $$spv $(CUBE_VI) $$iv $$fl --name $$n --out-bin $(P4)/aco/$$n.bin \
	    --out-json $(P4)/aco/$$n.json | head -1; done
	./ariel_shaderc $(PROBE)/fill.spv --target gfx1013 --name fill_aco --out-bin $(GOLD)/fill_aco.bin \
	  --out-json $(GOLD)/fill_aco.json
	@set -e; for b in $(P4_OUT); do n=$${b%%:*}; r=$${b#*:}; spv=$${r%%:*}; fl=$${r#*:}; \
	  ./ariel_shaderc $$spv $$fl --name $$n --out-bin $(P4)/aco/$$n.bin --out-json $(P4)/aco/$$n.json | head -1; done
	$(MAKE) -C ../../tests/compute blob_test
	python3 tests/run.py --update

clean:
	rm -f ariel_shaderc ariel_shaderc.o *.bin *.json *.asb *.spv
	rm -rf tests/out

.PHONY: all test update clean radv-cmp spv4 spv5 spv_inst
