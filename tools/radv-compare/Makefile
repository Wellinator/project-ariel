# SPDX-License-Identifier: MIT
# Project Ariel - Phase 5: the Phase 4 workloads through Vulkan on RADV (README.md,
# sdk/PROPOSAL-radv-compare.md)
#
#   make            vkwork (ariel-dev: Vulkan headers and loader) and tests/perf's programs, which the
#                   Phase 5 plans run beside it
#   make check      CPU only (ariel-dev): the program refuses bad flags, the overdraw model for every
#                   plan configuration (the same as tests/perf/overdraw's), the SPIR-V magic, compare_test.py
#                   (compare.py against known answers; the closing plan writes the CSVs it reads)
#   make spv        the SPIR-V from GLSL (ariel-mesa: glslang); versioned, the board has no compiler:
#                   alu.spv (tests/perf/alu.comp), od_vs.spv (od.vert), tri_fs.spv (tests/graphics/tri.frag),
#                   cube_inst_vs.spv (tests/perf/cube_inst.vert), tri_tex_fs.spv (tests/graphics/tri_tex.frag)
#   make spv-check  the SPIR-V reproducible (ariel-mesa)
#   make shim       ariel-mesa, the gfx1013 drm-shim (nothing executes there): each workload recorded
#                   and submitted with RADV_DEBUG=dumpibs,noibchaining; RADV's IBs into radv_ref/ (versioned)
#
# vkwork links libariel.a for the overdraw model's blend word only (ariel_blend_control, CPU: the
# SDK's object, tests/perf/overdraw_scene.h); nothing of the SDK touches the GPU here.

CC      ?= gcc
PKGS    := libdrm libdrm_amdgpu
SDK     := ../../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -ffp-contract=off -I../../tests/perf -I$(SDK)/include
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS)) -lvulkan -lpthread -lm
GLSLV   := glslangValidator -V --target-env vulkan1.3
GPU_ID  ?= gfx1013
REF     := radv_ref
SPV     := alu.spv od_vs.spv tri_fs.spv cube_inst_vs.spv tri_tex_fs.spv
HDRS    := ../../tests/perf/alu_ref.h ../../tests/perf/calib.h ../../tests/perf/frame_csv.h ../../tests/perf/telemetry.h \
           ../../tests/perf/overdraw_scene.h ../../tests/graphics/blend_ref.h ../../tests/perf/cubes_scene.h ../../tests/perf/inst_ref.h \
           ../../tests/graphics/cube_ref.h ../../tests/graphics/tri_ref.h

all: vkwork perf

vkwork: vkwork.c $(HDRS) $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -pthread $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

$(SDK)/build/libariel.a:
	$(MAKE) -C $(SDK)

perf:
	$(MAKE) -C ../../tests/perf

# the GLSL sources of each SPIR-V file
alu_SRC    := ../../tests/perf/alu.comp
od_vs_SRC  := od.vert
tri_fs_SRC := ../../tests/graphics/tri.frag
cube_inst_vs_SRC := ../../tests/perf/cube_inst.vert
tri_tex_fs_SRC := ../../tests/graphics/tri_tex.frag

spv:
	$(GLSLV) -o alu.spv $(alu_SRC)
	$(GLSLV) -o od_vs.spv $(od_vs_SRC)
	$(GLSLV) -o tri_fs.spv $(tri_fs_SRC)
	$(GLSLV) -o cube_inst_vs.spv $(cube_inst_vs_SRC)
	$(GLSLV) -o tri_tex_fs.spv $(tri_tex_fs_SRC)

spv-check:
	@for s in alu od_vs tri_fs cube_inst_vs tri_tex_fs; do \
	  case $$s in alu) src=$(alu_SRC);; od_vs) src=$(od_vs_SRC);; tri_fs) src=$(tri_fs_SRC);; \
	    cube_inst_vs) src=$(cube_inst_vs_SRC);; tri_tex_fs) src=$(tri_tex_fs_SRC);; esac; \
	  $(GLSLV) -o /tmp/$$s.spv $$src > /dev/null && cmp /tmp/$$s.spv $$s.spv \
	    && echo "[ok] $$s.spv reproducible from $$src" || exit 1; done

check: vkwork
	@for s in $(SPV); do python3 -c "import struct,sys; sys.exit(struct.unpack('<I',open('$$s','rb').read(4))[0]!=0x07230203)" \
	  && echo "[ok] $$s starts with the SPIR-V magic" || exit 1; done
	@./vkwork > /dev/null 2>&1; test $$? -eq 1 && echo "[ok] no workload: refused (exit 1)"
	@./vkwork alu > /dev/null 2>&1; test $$? -eq 1 && echo "[ok] alu without --arith: refused (exit 1)"
	@./vkwork alu --arith split --no-check --csv /tmp/x.csv > /dev/null 2>&1; test $$? -eq 1 \
		&& echo "[ok] alu --no-check with a CSV: refused (exit 1)"
	@./vkwork alu --arith split --expect-us 100 > /dev/null 2>&1; test $$? -eq 1 \
		&& echo "[ok] alu --expect-us without --tolerance: refused (exit 1)"
	@./vkwork overdraw --layers 4 > /dev/null 2>&1; test $$? -eq 1 && echo "[ok] overdraw without --mode: refused (exit 1)"
	@./vkwork overdraw --mode max --tiling tiled > /dev/null 2>&1; test $$? -eq 1 \
		&& echo "[ok] overdraw --tiling other than linear / optimal: refused (exit 1)"
	@# the model: the same line as tests/perf/overdraw --ref-only for every plan configuration
	@cd ../.. && for m in opaque max; do for k in 1 4 16 64; do \
	  a=$$(./tests/perf/overdraw --ref-only --mode $$m --layers $$k | grep '^\[ref\]'); \
	  b=$$(./tools/radv-compare/vkwork overdraw --ref-only --mode $$m --layers $$k | grep '^\[ref\]'); \
	  test -n "$$a" && test "$$a" = "$$b" || { echo "FAIL: the model differs, $$m $$k"; exit 1; }; done; \
	  ./tools/radv-compare/vkwork overdraw --ref-only --mode $$m --layers 16 --control skip-last | grep -q '^\[ok\] control skip-last' \
	    || { echo "FAIL: skip-last not predicted, $$m"; exit 1; }; done; \
	  echo "[ok] overdraw model: the same [ref] line as tests/perf/overdraw (opaque, max x 1, 4, 16, 64), skip-last predicted"
	@cd ../.. && for n in 256 1024 4096 16384 32768; do \
	  a=$$(./tests/perf/cubes --ref-only --instances $$n | grep -E "^\[(ok|ERROR)\]"); \
	  b=$$(./tools/radv-compare/vkwork cubes --ref-only --instances $$n | grep -E "^\[(ok|ERROR)\]"); \
	  test -n "$$a" && test "$$a" = "$$b" || { echo "FAIL: the cubes references differ, $$n"; exit 1; }; done; \
	  echo "[ok] cubes references: the same lines as tests/perf/cubes --ref-only (256 .. 32768 cubes, the small grid)"
	@./vkwork cubes --instances 1 --mode inst > /dev/null 2>&1; test $$? -eq 1 && echo "[ok] cubes refuses one instance"
	@# the comparison table against known answers, and the closing plan's CSV names
	@python3 compare_test.py
	@python3 ../plan_lint.py ../../tests/plans/radv-final.tests ../../tests/plans/radv-alu-diag.tests ../../tests/plans/radv-alu-place.tests \
	  ../../tests/plans/radv-layersep.tests ../../tests/plans/radv-layersep-1000.tests ../../tests/plans/radv-binner.tests \
	  ../../tests/plans/radv-binner-1000.tests ../../tests/plans/radv-roll.tests ../../tests/plans/radv-roll-1000.tests \
	  ../../tests/plans/radv-throttle.tests ../../tests/plans/radv-throttle-1000.tests ../../tests/plans/radv-pending.tests \
	  ../../tests/plans/radv-pending-1000.tests ../../tests/plans/radv-fill.tests ../../tests/plans/radv-fill-1000.tests \
	  ../../tests/plans/radv-flush.tests ../../tests/plans/radv-flush-1000.tests ../../tests/plans/radv-cbwb.tests \
	  ../../tests/plans/radv-cbwb-1000.tests
	@# the shifted ALU blobs of the control's diagnosis (README, "The ALU control in the locked run")
	@python3 asb_shift.py --check

# The drm-shim runs: the dump goes to stderr (radv_amdgpu_cs.c), [dev] names the host CPU (not kept).
# NAME  RADV_DEBUG (besides dumpibs,noibchaining)  vkwork arguments
SHIM_RUNS := \
  alu:-:alu~--arith~split~--reps~1~--no-check \
  od_opaque_matched:nohiz,nonggc:overdraw~--mode~opaque~--layers~2~--frames~1~--tiling~linear~--no-check \
  od_max_matched:nohiz,nonggc:overdraw~--mode~max~--layers~2~--frames~1~--tiling~linear~--no-check \
  od_max_shipped:-:overdraw~--mode~max~--layers~2~--frames~1~--tiling~optimal~--no-check \
  cu_inst_matched:nohiz,nonggc:cubes~--mode~inst~--instances~4~--frames~1~--tiling~linear~--no-check \
  cu_draws_matched:nohiz,nonggc:cubes~--mode~draws~--instances~4~--frames~1~--tiling~linear~--no-check \
  cu_inst_shipped:-:cubes~--mode~inst~--instances~4~--frames~1~--tiling~optimal~--no-check \
  cu_draws_shipped:-:cubes~--mode~draws~--instances~4~--frames~1~--tiling~optimal~--no-check

# run from the repository root, where vkwork's default SPIR-V paths (tools/radv-compare/...) resolve, as on the board
shim: vkwork
	mkdir -p $(REF)
	@set -e; cd ../..; for r in $(SHIM_RUNS); do \
	  name=$${r%%:*}; rest=$${r#*:}; dbg=$${rest%%:*}; args=$$(echo $${rest#*:} | tr '~' ' '); \
	  d=dumpibs,noibchaining; test "$$dbg" = "-" || d=$$d,$$dbg; \
	  echo "[shim] $$name: RADV_DEBUG=$$d ./tools/radv-compare/vkwork $$args"; \
	  RADV_DEBUG=$$d LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=$(GPU_ID) ./tools/radv-compare/vkwork $$args \
	    > tools/radv-compare/$$name.raw 2> tools/radv-compare/$${name}_ibs.raw; \
	  grep -v '^\[dev\]' tools/radv-compare/$$name.raw > tools/radv-compare/$(REF)/$${name}_run.txt; \
	  sed 's/\x1b\[[0-9;]*m//g' tools/radv-compare/$${name}_ibs.raw > tools/radv-compare/$(REF)/$${name}_ibs.txt; \
	  python3 tools/radv_draw_ref/ib_extract.py tools/radv-compare/$(REF)/$${name}_ibs.txt tools/radv-compare/$(REF)/$$name; \
	  rm -f tools/radv-compare/$$name.raw tools/radv-compare/$${name}_ibs.raw; done

clean:
	rm -f vkwork

.PHONY: all perf spv spv-check check shim clean
