# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-espeak-ng
#
################################################################################

# The speech engine of libSceTextToSpeech2 (sdk/PROPOSAL-text-to-speech.md, 1A and Amendment 1,
# "The engine's output"): the program espeak-ng, started by the runtime as its own process, the
# text on its stdin and a WAV stream on its stdout. GPL-3.0+: nothing in Ariel links to it (as
# FFmpeg's programs would be, ariel-ffmpeg ships none). Buildroot 2025.02 packages only the older
# espeak 1.48.04 (package/espeak). 1.52.0 is Fedora 44's version (espeak-ng 1.52.0-3.fc44), so the
# ariel-dev container and the image run the same engine.
#
# The build is upstream's autotools one (configure.ac, Makefile.am of 1.52.0; autogen.sh's steps
# below). Not its CMake one: cmake/deps.cmake fetches sonic from git at configure time when no
# libsonic is installed, whatever USE_LIBSONIC says.
ARIEL_ESPEAK_NG_VERSION = 1.52.0
ARIEL_ESPEAK_NG_SOURCE = espeak-ng-$(ARIEL_ESPEAK_NG_VERSION).tar.gz
ARIEL_ESPEAK_NG_SITE = https://github.com/espeak-ng/espeak-ng/archive/$(ARIEL_ESPEAK_NG_VERSION)
# README.md, "License Information": GPL version 3 or later; src/ucd-tools carries Unicode's data
# licence for its tables (COPYING.UCD, "Copyright 1991-2018 Unicode, Inc."). COPYING.BSD2 covers
# src/compat/getopt.c, Windows only (README.md), not built here; COPYING.APACHE covers android/.
ARIEL_ESPEAK_NG_LICENSE = GPL-3.0+, Unicode-DFS-2016 (src/ucd-tools tables)
ARIEL_ESPEAK_NG_LICENSE_FILES = COPYING COPYING.UCD
# The archive is the git tree: no configure script. autogen.sh (1.52.0) creates m4/, AUTHORS and the
# NEWS and README links automake's default (gnu) strictness asks for, then runs aclocal, libtoolize,
# autoheader, automake and autoconf: Buildroot's autoreconf does the latter.
ARIEL_ESPEAK_NG_AUTORECONF = YES

# configure.ac's options (1.52.0, lines 27-61): no pcaudiolib (no audio output: --stdout only),
# no MBROLA (no MBROLA voice is shipped; Amendment 1: the rate is 22050 Hz only without one), no
# sonic (used only at 450 words a minute, or above 350 with the fast settings,
# src/libespeak-ng/setlengths.c:158-182; the runtime keeps the default 175), no Klatt and no
# speechPlayer (none of the 16 voices' files below names a klatt voice; speechPlayer is C++, which
# the image's toolchain does not build). The extended Russian dictionary (--with-extdict-ru,
# default yes) is kept; the Mandarin and Cantonese ones would only grow dictionaries not shipped.
ARIEL_ESPEAK_NG_COMMON_OPTS = \
	--with-pcaudiolib=no --with-mbrola=no --with-sonic=no \
	--with-klatt=no --with-speechplayer=no \
	--with-extdict-cmn=no --with-extdict-yue=no

define ARIEL_ESPEAK_NG_AUTOGEN_FILES
	mkdir -p $(@D)/m4
	touch $(@D)/AUTHORS
	ln -sf ChangeLog.md $(@D)/NEWS
	ln -sf README.md $(@D)/README
endef
ARIEL_ESPEAK_NG_POST_PATCH_HOOKS += ARIEL_ESPEAK_NG_AUTOGEN_FILES
HOST_ARIEL_ESPEAK_NG_POST_PATCH_HOOKS += ARIEL_ESPEAK_NG_AUTOGEN_FILES

# The voice data. Makefile.am compiles it by running the program it just built
# (phsource/phonemes.stamp: src/espeak-ng --compile-intonations, --compile-phonemes;
# espeak-ng-data/%_dict: src/espeak-ng --compile=<lang>, from all-local), which a cross build cannot
# run. So the host package builds the same release for the build machine and its `make` compiles
# the data; `make install` puts it in $(HOST_DIR)/share/espeak-ng-data (DATADIR, Makefile.am:8,
# install-data-hook). The target build makes only the program and copies the host's data.
# The compiled files are written by the compiler's own code, not dumped from memory, and the
# build machine and the board are both x86-64, little-endian: the same files a native build makes.
# The library static here too: Buildroot's host default (--enable-shared --disable-static) breaks
# speak-ng, which Makefile.am links with -static (src_speak_ng_LDFLAGS, :265; "attempted static link
# of dynamic object", seen 2026-12-01).
HOST_ARIEL_ESPEAK_NG_CONF_OPTS = $(ARIEL_ESPEAK_NG_COMMON_OPTS) --disable-shared --enable-static

# The program only: the library linked in statically (--disable-shared), since espeak-ng is its only
# user on the image; the program's built-in data path is DATADIR, /usr/share/espeak-ng-data
# (Makefile.am:8 and PATH_ESPEAK_DATA, :147). The default target `all` would run all-local, which
# compiles the data with the target's program: only src/espeak-ng is made.
# The image's toolchain has no C++ (BR2_TOOLCHAIN_BUILDROOT_CXX off), so configure leaves CXX "no".
# automake links libespeak-ng.la and the program with CXXLD and libtool's CXX tag, because the
# library's sources may hold speechPlayer's .cpp files (Makefile.am:234-236, off here) and the program
# may hold force-cxx-linking.cxx (:277, libFuzzer only): every object is C, so both are linked by the
# C compiler, libtool's CC tag given after the rule's own --tag=CXX (the last one counts).
ARIEL_ESPEAK_NG_DEPENDENCIES = host-ariel-espeak-ng
ARIEL_ESPEAK_NG_CONF_OPTS = $(ARIEL_ESPEAK_NG_COMMON_OPTS) --disable-shared --enable-static

define ARIEL_ESPEAK_NG_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) CXXLD="$(TARGET_CC)" LIBTOOLFLAGS=--tag=CC src/espeak-ng
endef

# The 16 voices the runtime selects with -v (sdk/PROPOSAL-text-to-speech.md, Amendment 1, "The 17
# voices": ja en-us en fr es es-419 de it nl pt pt-br ru ko sv pl tr), as their files in
# espeak-ng-data/lang of 1.52.0, and the dictionaries they load: a voice loads the dictionary named
# by its first "language" line, cut at the first "-", unless a "dictionary" line names another
# (src/libespeak-ng/voices.c:548-553, 577-578); none of these files has a "dictionary" line, so
# en-US, es-419, pt-BR and fr (fr-fr) load en, es, pt and fr (their dictrules select the variant).
# Every other voice and dictionary is left out. The phoneme tables and intonations are kept whole,
# and so is the whole voices folder: the variants (voices/!v, selected as <voice>+<variant>) and
# voices/mb, 94 MBROLA voice definitions that cannot work in this build (--with-mbrola=no); dropping
# mb is an open item (TODO/part3-storage-coverage-title-e.md). phondata-manifest is read only by
# the phoneme compiler (compiledata.c:448-460, :2467) and is not shipped.
ARIEL_ESPEAK_NG_VOICES = jpx/ja gmw/en-US gmw/en roa/fr roa/es roa/es-419 gmw/de roa/it gmw/nl \
	roa/pt roa/pt-BR zle/ru ko gmq/sv zlw/pl trk/tr
ARIEL_ESPEAK_NG_DICTS = ja en fr es de it nl pt ru ko sv pl tr
ARIEL_ESPEAK_NG_HOST_DATA = $(HOST_DIR)/share/espeak-ng-data
ARIEL_ESPEAK_NG_TARGET_DATA = $(TARGET_DIR)/usr/share/espeak-ng-data

define ARIEL_ESPEAK_NG_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/src/espeak-ng $(TARGET_DIR)/usr/bin/espeak-ng
	rm -rf $(ARIEL_ESPEAK_NG_TARGET_DATA)
	mkdir -p $(ARIEL_ESPEAK_NG_TARGET_DATA)/lang
	for f in phondata phonindex phontab intonations; do \
		$(INSTALL) -m 0644 $(ARIEL_ESPEAK_NG_HOST_DATA)/$$f $(ARIEL_ESPEAK_NG_TARGET_DATA)/$$f || exit 1; \
	done
	for d in $(ARIEL_ESPEAK_NG_DICTS); do \
		$(INSTALL) -m 0644 $(ARIEL_ESPEAK_NG_HOST_DATA)/$${d}_dict $(ARIEL_ESPEAK_NG_TARGET_DATA)/ || exit 1; \
	done
	for v in $(ARIEL_ESPEAK_NG_VOICES); do \
		$(INSTALL) -D -m 0644 $(ARIEL_ESPEAK_NG_HOST_DATA)/lang/$$v $(ARIEL_ESPEAK_NG_TARGET_DATA)/lang/$$v || exit 1; \
	done
	cp -a $(ARIEL_ESPEAK_NG_HOST_DATA)/voices $(ARIEL_ESPEAK_NG_TARGET_DATA)/
endef

$(eval $(autotools-package))
$(eval $(host-autotools-package))
