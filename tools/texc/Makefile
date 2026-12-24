# SPDX-License-Identifier: MIT
# Project Ariel - texc (see texc.c, README.md). Builds only inside ariel-mesa, against Mesa's own
# static libraries, as tools/shaderc:
#   docker run --rm -v <repo>:/work -w /work/tools/texc ariel-mesa:26.2.6-f44 make test
#   ... make update   # rewrite the versioned outputs after a deliberate change
# MESA=/opt/src/mesa-26.2.4 in ariel-mesa:26.2.4-f44 (the board's Mesa) builds the same tool.

MESA    ?= /opt/src/mesa-26.2.6
B       := $(MESA)/build
CC      ?= gcc
CXX     ?= g++
SDK     := ../../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wno-unused-parameter -Wno-missing-field-initializers
CFLAGS  += $(shell python3 ../shaderc/mesa_flags.py $(B)/compile_commands.json)
INC     := -I$(MESA)/include -I$(MESA)/src -I$(MESA)/src/amd -I$(MESA)/src/amd/common \
           -I$(B)/src -I$(B)/src/amd/common -I$(SDK)/include $(shell pkg-config --cflags libdrm libdrm_amdgpu)
LIBS    := $(B)/src/amd/common/libamd_common.a $(B)/src/amd/addrlib/libaddrlib.a \
           $(B)/src/compiler/nir/libnir.a $(B)/src/compiler/libcompiler.a \
           $(B)/src/util/libmesa_util.a $(B)/src/util/libmesa_util_simd.a \
           $(B)/src/util/libmesa_util_clflush.a $(B)/src/util/libmesa_util_clflushopt.a \
           $(B)/src/c11/impl/libmesa_util_c11.a $(B)/src/util/blake3/libblake3.a
SYSLIBS := $(shell pkg-config --libs libdrm_amdgpu libdrm zlib libzstd expat 2>/dev/null) -lm -lpthread -ldl
# The SDK built here as its own archive (sdk/build is the ariel-dev image's): texc links only what
# texture.c needs (its CRC-32 lives in shader.c, which pulls the loaders).
SDKSRC  := $(wildcard $(SDK)/src/*.c)

REF     := ../../tests/graphics/desc_ref
ATX     := ../../tests/graphics/atx
DESCREF := ../radv_desc_ref
SHIM    := RADV_EXPERIMENTAL=hic LD_PRELOAD=$(ARIEL_DRM_SHIM) AMDGPU_GPU_ID=gfx1013

# The fixtures the CPU checks (tests/graphics/texture_test) and later the board tests read: name:args.
# Small chains in every mode texc writes (22 and 27 tiled, 0 for the 1x1 chain), and linear
# chains; 250x150 / 8 is odd (level 2 is 62x37, 63x38 reserved) for the board's level tests; all hold the known pattern, so their bytes are also checked against RADV's. R8G8 256x256 in
# SW_64KB_R_X is where texc and RADV's host image copy disagree (README.md): it is versioned twice,
# texc's bytes and RADV's (r8g8_256x256_1_radvhic.atx, the same header). The board read texc's right
# and RADV's wrong (run 20261105-173200-phase3-atxprobe).
FIXTURES := rgba8_64x64_7:R8G8B8A8_UNORM:64x64:7: r8_256x256_9:R8_UNORM:256x256:9: \
            r8g8_300x7_4:R8G8_UNORM:300x7:4: rgba8_1x1_1:R8G8B8A8_UNORM:1x1:1: \
            r8g8_64x64_7_linear:R8G8_UNORM:64x64:7:--linear r8g8_256x256_1:R8G8_UNORM:256x256:1: \
            r8g8_250x150_8:R8G8_UNORM:250x150:8: r8_250x150_8_linear:R8_UNORM:250x150:8:--linear

all: texc frame_blocks

# frame_blocks.c: the blocks that flicker in a burst of flipped buffers (zlib only, no Mesa)
frame_blocks: frame_blocks.c
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -o $@ frame_blocks.c -lz

texc: texc.c tex_pattern.h $(SDKSRC) $(wildcard $(SDK)/include/ariel/*.h)
	$(CC) $(CFLAGS) $(INC) -c -o texc.o texc.c
	@set -e; rm -f libariel_texc.a; for s in $(SDKSRC); do $(CC) -O2 -g -std=gnu11 -Wall -I$(SDK)/include \
	  $(shell pkg-config --cflags libdrm libdrm_amdgpu) -c -o sdk_$$(basename $$s .c).o $$s; done; \
	  ar rcs libariel_texc.a sdk_*.o
	$(CXX) -o $@ texc.o libariel_texc.a -Wl,--start-group $(LIBS) -Wl,--end-group $(SYSLIBS)

# RADV's host image copy of the pattern (tools/radv_desc_ref --hic), versioned
$(DESCREF)/radv_desc_ref: FORCE
	$(MAKE) -C $(DESCREF) radv_desc_ref

# The checks (README.md, "Checks"): RADV's layouts, RADV's bytes, the controls, the refusals, the
# fixtures. hic_now.txt must equal the versioned reference first (RADV's side is reproducible).
test: texc frame_blocks $(DESCREF)/radv_desc_ref
	$(SHIM) $(DESCREF)/radv_desc_ref --hic > hic_now.txt
	cmp hic_now.txt $(REF)/radv_hic_tex.txt
	@echo "reproducible: RADV's host image copy = $(REF)/radv_hic_tex.txt"
	python3 texc_check.py ./texc $(REF)/radv_desc_tex.txt $(REF)/radv_hic_tex.txt
	@set -e; for f in $(FIXTURES); do n=$${f%%:*}; r=$${f#*:}; fm=$${r%%:*}; r=$${r#*:}; sz=$${r%%:*}; r=$${r#*:}; \
	  lv=$${r%%:*}; fl=$${r#*:}; ./texc --format $$fm --size $$sz --levels $$lv $$fl --pattern --out $$n.atx; \
	  cmp $$n.atx $(ATX)/$$n.atx; echo "reproducible: $(ATX)/$$n.atx"; done
	rm -rf hic_dump && mkdir hic_dump && ARIEL_HIC_DUMP=hic_dump $(SHIM) $(DESCREF)/radv_desc_ref --hic > /dev/null
	python3 atx_with_data.py r8g8_256x256_1.atx hic_dump/R8G8_UNORM_256x256_1.bin r8g8_256x256_1_radvhic.atx
	cmp r8g8_256x256_1_radvhic.atx $(ATX)/r8g8_256x256_1_radvhic.atx
	@echo "reproducible: $(ATX)/r8g8_256x256_1_radvhic.atx (RADV's host image copy bytes)"
	! cmp -s r8g8_256x256_1.atx r8g8_256x256_1_radvhic.atx   # RADV's (wrong) bytes still differ
	./texc --depth-layout > depth_layout_now.txt
	cmp depth_layout_now.txt $(REF)/depth_layout.txt
	@echo "reproducible: $(REF)/depth_layout.txt (addrlib's depth and HTILE layouts)"
	python3 -I detile_check.py ./texc       # --detile: pixels back in place, controls
	python3 -I frame_blocks_check.py ./frame_blocks   # bursts: the squares found, controls
	rm -rf hic_now.txt hic_dump *.atx depth_layout_now.txt

update: texc $(DESCREF)/radv_desc_ref
	$(SHIM) $(DESCREF)/radv_desc_ref --hic > $(REF)/radv_hic_tex.txt
	mkdir -p $(ATX)
	@set -e; for f in $(FIXTURES); do n=$${f%%:*}; r=$${f#*:}; fm=$${r%%:*}; r=$${r#*:}; sz=$${r%%:*}; r=$${r#*:}; \
	  lv=$${r%%:*}; fl=$${r#*:}; ./texc --format $$fm --size $$sz --levels $$lv $$fl --pattern --out $(ATX)/$$n.atx; \
	  echo "wrote $(ATX)/$$n.atx"; done
	rm -rf hic_dump && mkdir hic_dump && ARIEL_HIC_DUMP=hic_dump $(SHIM) $(DESCREF)/radv_desc_ref --hic > /dev/null
	python3 atx_with_data.py $(ATX)/r8g8_256x256_1.atx hic_dump/R8G8_UNORM_256x256_1.bin \
	  $(ATX)/r8g8_256x256_1_radvhic.atx
	rm -rf hic_dump
	# sdk/PROPOSAL-htile.md: addrlib's depth surface and HTILE at ten sizes, D32 / D16, both modes
	./texc --depth-layout > $(REF)/depth_layout.txt

clean:
	rm -rf texc frame_blocks *.o *.a hic_now.txt hic_dump *.atx depth_layout_now.txt

FORCE:
.PHONY: all test update clean FORCE
