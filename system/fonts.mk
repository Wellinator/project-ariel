# SPDX-License-Identifier: MIT
# libSceFont's engine and files (sdk/PROPOSAL-font.md 1A and 4A, THIRD-PARTY.md). Included by system/Makefile.
#
# FreeType: the official tarball, pinned by its SHA-256 (the same bytes at download.savannah.gnu.org and
# SourceForge, 2026-12-24), under the FreeType License; built static, trimmed by libs/font_ft_options.h and
# libs/font_ft_modules.h, linked with its symbols hidden: FFmpeg's libraries may bring the system's own
# FreeType, which must not find these. Nothing of it is versioned: it is fetched into build/ when missing,
# also by the image's recipe, which copies this tree without build/. FT_CACHE names another folder
# for the tarball (the image's recipe: Buildroot's download cache), FREETYPE_TARBALL another file.
# The system's python3 before any other on the PATH: Buildroot's own may be built without TLS.
FETCH := PATH="/usr/bin:$$PATH" python3 -I ../tools/fetch_pinned.py
FT_VER := 2.15.0
FT_SHA := 93cd47eb719c325107f2d3cf087d06299e944c3b48a40b55537302304dea1dd5
FT_URL := https://download.savannah.gnu.org/releases/freetype/freetype-$(FT_VER).tar.xz \
	https://downloads.sourceforge.net/project/freetype/freetype2/$(FT_VER)/freetype-$(FT_VER).tar.xz
FT_CACHE ?= build
FREETYPE_TARBALL ?= $(FT_CACHE)/freetype-$(FT_VER).tar.xz
FT_DIR := build/freetype-$(FT_VER)
FT_LIB := build/libfreetype.a
FT_SRC := base/ftsystem.c base/ftinit.c base/ftdebug.c base/ftbase.c sfnt/sfnt.c truetype/truetype.c cff/cff.c \
	psaux/psaux.c psnames/psnames.c pshinter/pshinter.c smooth/smooth.c
FT_CPPFLAGS := -isystem $(FT_DIR)/include -Ilibs '-DFT_CONFIG_OPTIONS_H="font_ft_options.h"' '-DFT_CONFIG_MODULES_H="font_ft_modules.h"'
FT_LDLIBS := $(FT_LIB) -Wl,--exclude-libs,libfreetype.a

$(FREETYPE_TARBALL):
	$(FETCH) '$(FT_URL)' $(FT_SHA) $@

$(FT_DIR)/.unpacked: $(FREETYPE_TARBALL)
	echo '$(FT_SHA)  $<' | sha256sum -c --quiet -
	rm -rf $(FT_DIR) && mkdir -p build
	tar -xJf $< -C build freetype-$(FT_VER)/src freetype-$(FT_VER)/include freetype-$(FT_VER)/docs/FTL.TXT
	touch $@

$(FT_LIB): $(FT_DIR)/.unpacked libs/font_ft_options.h libs/font_ft_modules.h fonts.mk
	rm -rf build/ft-obj $@ && mkdir -p build/ft-obj
	for f in $(FT_SRC); do $(CC) -O2 -g -fPIE -fno-omit-frame-pointer -DFT2_BUILD_LIBRARY $(FT_CPPFLAGS) \
		-c -o build/ft-obj/$$(basename $$f .c).o $(FT_DIR)/src/$$f || exit 1; done
	$$($(CC) -print-prog-name=ar) rcs $@ build/ft-obj/*.o
	rm -rf build/ft-obj

# the font files, for the tests and for a board run's RAM folder
FONT_DIR := build/fonts
$(FONT_DIR)/.fetched: libs/font_files.h ../tools/fetch_pinned.py
	$(FETCH) --fonts libs/font_files.h $(FONT_DIR)
	touch $@
fonts: $(FONT_DIR)/.fetched
.PHONY: fonts
