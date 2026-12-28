# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-launcher
#
################################################################################

# The launcher and the first programs it and the board's checks run, built by Buildroot's
# toolchain from the tree's own shell/, tests/graphics/, tests/perf/, tests/compute/ (the WGP
# health test, run by the bring-up's step 3d on a pending map), the headers of system/libs/
# and tools/ (mounted read only under /work/tree by os/build.sh), against the staging libariel.a
# of the package ariel-sdk and the image's libdrm, libdrm_amdgpu, zlib and SQLite (the record of
# installed titles, research/appdb-spec.md), libcurl and OpenSSL's libcrypto (ariel-system-update,
# sdk/PROPOSAL-system-update.md). Installed under
# /system/ariel (the console's system mount /system, research/storage-layout-spec.md; the name
# "ariel" under it is Ariel's), in the repository's own layout: the programs open their files
# relative to their working directory (shell/font/ui.afn, tests/graphics/tri_vs.asb...), so the
# launcher runs from /system/ariel unchanged.
ARIEL_LAUNCHER_SITE = $(BR2_EXTERNAL_ARIELOS_PATH)/../../tree
ARIEL_LAUNCHER_SITE_METHOD = local
# Only the tree's files git does not ignore are copied: the list os/build.sh writes before each
# build (source_lists, which says why), given to Buildroot's rsync of a local site
# (package/pkg-generic.mk, which passes this variable to it as is). The same list for ariel-run.
ARIEL_LAUNCHER_OVERRIDE_SRCDIR_RSYNC_EXCLUSIONS = \
	--files-from=$(BR2_EXTERNAL_ARIELOS_PATH)/../out/src-lists/tree --from0 --ignore-missing-args
ARIEL_LAUNCHER_LICENSE = MIT, OFL-1.1 (shell/font)
# openssl: ariel-system-update, and libcrypto's SHA-256 in the launcher (shell/launcher/title_tune_look.h)
ARIEL_LAUNCHER_DEPENDENCIES = ariel-sdk libdrm zlib sqlite libcurl openssl host-ariel-font host-pkgconf

ARIEL_LAUNCHER_DEST = $(TARGET_DIR)/system/ariel

# The SDK where the Makefiles expect it, the tree's sdk/ (shell/ names it ../sdk, tests/graphics/
# and tests/perf/ ../../sdk), from staging. "-o <that name>/build/libariel.a" keeps their rule
# that remakes the SDK from running (make matches the prerequisite as each Makefile spells it).
# Outputs a host build may have left in the copied tree are removed first, so every program and
# blob here is made by this build.
ARIEL_LAUNCHER_MAKE = $(TARGET_MAKE_ENV) $(MAKE) CC="$(TARGET_CC)"
ARIEL_LAUNCHER_FONTS = $(HOST_DIR)/share/ariel-font
# The shader blobs the launcher reads when it starts (shell/Makefile BLOBS, launcher.c): made from
# the versioned ACO outputs of shell/aco by tools/asb_pack.py (host Python, no compiler). One list
# for the build and the install; os/image/check-image.py SYSTEM_FILES holds the same names.
ARIEL_LAUNCHER_BLOBS = ui_vs.asb ui_fs.asb ui_img_fs.asb ui_shafts_fs.asb ui_dust_vs.asb \
	ui_dust_fs.asb ui_move_vs.asb ui_move_fs.asb ui_move_img_fs.asb ui_blur_across.asb \
	ui_blur_comp.asb

define ARIEL_LAUNCHER_BUILD_CMDS
	rm -rf $(@D)/sdk $(@D)/tools/fontc/out
	rm -f $(@D)/shell/ariel_launcher $(@D)/shell/ariel_copy $(@D)/shell/ariel_report $(@D)/shell/ariel-system-update $(@D)/shell/*.asb $(@D)/shell/font/ui.r8 $(@D)/shell/font/hud.r8 \
		$(@D)/tools/fontc/fontc $(@D)/tests/graphics/tri_kms $(@D)/tests/graphics/cube_kms \
		$(@D)/tests/graphics/*.asb $(@D)/tests/perf/alu_test $(@D)/tests/perf/*.asb \
		$(@D)/tests/compute/wgp_health_test $(@D)/tests/compute/*.asb $(@D)/tests/compute/*.bin \
		$(@D)/tests/compute/*.o
	$(INSTALL) -D -m 0644 $(STAGING_DIR)/usr/lib/libariel.a $(@D)/sdk/build/libariel.a
	mkdir -p $(@D)/sdk/include
	cp -a $(STAGING_DIR)/usr/include/ariel $(@D)/sdk/include/
	# The linear atlases: fontc built and run on the build host, from the fonts of host-ariel-font
	# (fontc checks their SHA-256); shell's rules compare the tables it makes with the versioned
	# shell/font/ui.afn and hud.afn, so the atlas is the one the versioned ui.atx was made from.
	$(HOST_MAKE_ENV) $(MAKE) -C $(@D)/shell CC="$(HOSTCC)" \
		REGULAR=$(ARIEL_LAUNCHER_FONTS)/NotoSans-Regular.ttf \
		SEMI=$(ARIEL_LAUNCHER_FONTS)/NotoSans-SemiBold.ttf font/ui.r8 font/hud.r8
	$(ARIEL_LAUNCHER_MAKE) -o ../sdk/build/libariel.a -C $(@D)/shell \
		ariel_launcher ariel_copy ariel_report ariel-system-update $(ARIEL_LAUNCHER_BLOBS)
	$(ARIEL_LAUNCHER_MAKE) -o ../../sdk/build/libariel.a -C $(@D)/tests/graphics \
		tri_kms cube_kms tri_vs.asb tri_fs.asb cube_vs.asb tri_tex_fs.asb
	$(ARIEL_LAUNCHER_MAKE) -o ../../sdk/build/libariel.a -C $(@D)/tests/perf alu_test alu_aco.asb
	# The WGP health test and its blob, packed from the llvm-mc output versioned in
	# tests/compute/llvm/ (no AMDGPU assembler here; `make -C tests/compute check-llvm-bin` compares
	# it with wgp_health.s where llvm-mc exists).
	$(ARIEL_LAUNCHER_MAKE) -o ../../sdk/build/libariel.a -C $(@D)/tests/compute \
		wgp_health_test wgp_health_w4_cu.asb
endef

# Programs 0755, data 0644. The image's own titles.conf (this directory): its "game =" line runs
# ariel-run (package ariel-run), then the Triangle and the Cube. Only this package's folders are
# replaced: /system/ariel/system is the package ariel-run's.
define ARIEL_LAUNCHER_INSTALL_TARGET_CMDS
	rm -rf $(ARIEL_LAUNCHER_DEST)/shell $(ARIEL_LAUNCHER_DEST)/tests
	$(INSTALL) -D -m 0755 $(@D)/shell/ariel_launcher $(ARIEL_LAUNCHER_DEST)/shell/ariel_launcher
	$(INSTALL) -D -m 0755 $(@D)/shell/ariel_copy $(ARIEL_LAUNCHER_DEST)/shell/ariel_copy
	$(INSTALL) -D -m 0755 $(@D)/shell/ariel_report $(ARIEL_LAUNCHER_DEST)/shell/ariel_report
	$(INSTALL) -D -m 0755 $(@D)/shell/ariel-system-update $(ARIEL_LAUNCHER_DEST)/shell/ariel-system-update
	for f in $(ARIEL_LAUNCHER_BLOBS) font/ui.afn font/ui.r8 font/ui.atx \
		font/hud.afn font/hud.r8 font/OFL.txt; do \
		$(INSTALL) -D -m 0644 $(@D)/shell/$$f $(ARIEL_LAUNCHER_DEST)/shell/$$f || exit 1; \
	done
	$(INSTALL) -D -m 0644 $(ARIEL_LAUNCHER_PKGDIR)/titles.conf $(ARIEL_LAUNCHER_DEST)/shell/titles.conf
	for f in tri_kms cube_kms; do \
		$(INSTALL) -D -m 0755 $(@D)/tests/graphics/$$f $(ARIEL_LAUNCHER_DEST)/tests/graphics/$$f || exit 1; \
	done
	for f in tri_vs.asb tri_fs.asb cube_vs.asb tri_tex_fs.asb; do \
		$(INSTALL) -D -m 0644 $(@D)/tests/graphics/$$f $(ARIEL_LAUNCHER_DEST)/tests/graphics/$$f || exit 1; \
	done
	$(INSTALL) -D -m 0755 $(@D)/tests/perf/alu_test $(ARIEL_LAUNCHER_DEST)/tests/perf/alu_test
	$(INSTALL) -D -m 0644 $(@D)/tests/perf/alu_aco.asb $(ARIEL_LAUNCHER_DEST)/tests/perf/alu_aco.asb
	$(INSTALL) -D -m 0755 $(@D)/tests/compute/wgp_health_test $(ARIEL_LAUNCHER_DEST)/tests/compute/wgp_health_test
	$(INSTALL) -D -m 0644 $(@D)/tests/compute/wgp_health_w4_cu.asb \
		$(ARIEL_LAUNCHER_DEST)/tests/compute/wgp_health_w4_cu.asb
endef

$(eval $(generic-package))
