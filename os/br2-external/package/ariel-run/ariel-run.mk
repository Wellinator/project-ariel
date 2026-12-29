# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-run
#
################################################################################

# The title loader the launcher's "game =" line runs (sdk/PROPOSAL-game-library.md, decision 1A),
# built by Buildroot's toolchain from the tree's own system/ (mounted read only under /work/tree by
# os/build.sh, as the package ariel-launcher's source) with system/Makefile, against the staging
# libariel.a of the package ariel-sdk, the image's libdrm and libdrm_amdgpu, FFmpeg 8.1.3 (package
# ariel-ffmpeg), OpenSSL 3 (libSceSsl, sdk/PROPOSAL-net.md 5A) and nghttp2 (libSceHttp2's HTTP/2,
# sdk/PROPOSAL-http2.md, amendment 2): its pkg-config calls find their staging .pc files through
# Buildroot's pkg-config wrapper (first on TARGET_MAKE_ENV's PATH).
# pkg-mount (system/pkg_mount.c, sdk/PROPOSAL-pkg-install.md P4b) is built with it: a title kept as a package, mounted while
# it runs. usr/lib/arielos/image-mount runs it from beside itself. Its server has the user ariel-pkg, whose number is also in
# pkg_mount.c (SERVER_ID); it needs zlib and OpenSSL's libcrypto.
# pkg-check (system/pkg_check.c, P4c), with the same user and libraries: a package looked at before it is installed and checked
# while it is copied; ariel_copy (package ariel-launcher) runs it.
# Installed under /system/ariel in the repository's layout, beside the launcher, so the image's
# titles.conf names it as shell/titles.conf does on Bazzite.
ARIEL_RUN_SITE = $(BR2_EXTERNAL_ARIELOS_PATH)/../../tree
ARIEL_RUN_SITE_METHOD = local
# Only the tree's files git does not ignore (os/build.sh source_lists; the package ariel-launcher).
ARIEL_RUN_OVERRIDE_SRCDIR_RSYNC_EXCLUSIONS = \
	--files-from=$(BR2_EXTERNAL_ARIELOS_PATH)/../out/src-lists/tree --from0 --ignore-missing-args
ARIEL_RUN_LICENSE = MIT
ARIEL_RUN_DEPENDENCIES = ariel-sdk libdrm ariel-ffmpeg openssl nghttp2 zlib host-pkgconf

ARIEL_RUN_INSTALL_IMAGES = YES

ARIEL_RUN_DEST = $(TARGET_DIR)/system/ariel/system

define ARIEL_RUN_USERS
	ariel-pkg 990 ariel-pkg 990 * - - - ArielOS package server
endef


# libSceFont's engine and the system's fonts (system/fonts.mk, sdk/PROPOSAL-font.md 1A, 2A, 4A), kept in
# Buildroot's download cache: this package is removed and built again on every build (os/build.sh).
# tools/fetch_pinned.py hashes each file every time, and downloads only one that is missing or wrong.
ARIEL_RUN_CACHE = $(DL_DIR)/ariel-run
ARIEL_RUN_FETCH = PATH="/usr/bin:$$PATH" python3 -I $(@D)/tools/fetch_pinned.py --fonts $(@D)/system/libs/font_files.h $(ARIEL_RUN_CACHE)/fonts

# The SDK where system/Makefile expects it (../sdk), from staging; "-o ../sdk/build/libariel.a"
# keeps its FORCE rule that remakes the SDK from running. system/libs/sys_blobs.c is made by
# system/blob2c.py from tests/graphics/tri_vs.asb and tri_fs.asb, which tests/graphics/Makefile packs
# from the versioned ACO outputs (tools/asb_pack.py): both host Python, no compiler. Outputs a host
# build may have left in the copied tree are removed first, so the program is made by this build.
define ARIEL_RUN_BUILD_CMDS
	rm -rf $(@D)/sdk
	rm -f $(@D)/system/ariel-run $(@D)/system/pkg-mount $(@D)/system/pkg-check $(@D)/system/ariel-savedata-migrate $(@D)/system/libs/sys_blobs.c \
		$(@D)/tests/graphics/tri_vs.asb $(@D)/tests/graphics/tri_fs.asb
	$(INSTALL) -D -m 0644 $(STAGING_DIR)/usr/lib/libariel.a $(@D)/sdk/build/libariel.a
	mkdir -p $(@D)/sdk/include
	cp -a $(STAGING_DIR)/usr/include/ariel $(@D)/sdk/include/
	$(HOST_MAKE_ENV) $(MAKE) -C $(@D)/tests/graphics tri_vs.asb tri_fs.asb
	$(TARGET_MAKE_ENV) $(MAKE) CC="$(TARGET_CC)" FT_CACHE=$(ARIEL_RUN_CACHE) -o ../sdk/build/libariel.a -C $(@D)/system ariel-run ariel-savedata-migrate pkg-mount pkg-check
endef

# The CJK fonts compressed for the system file, and usr/lib/arielos/boot-fonts.list ("<sha256>  <name>  <bytes>
# <bytes compressed>"), by which the running system finds and checks them (usr/lib/arielos/boot-fonts). Kept beside the
# downloads: made again only when one is missing or does not give back its font. xz -6: 8 MiB of memory to unpack; -9e saves
# 1 % and asks for 64. CRC32, which every xz decoder has, busybox's too.
define ARIEL_RUN_PACK_FONTS
	mkdir -p $(ARIEL_RUN_CACHE)/fonts-packed $(TARGET_DIR)/usr/lib/arielos
	sed -n 's/.*F("\([A-Za-z-]*\)\.ttc", \([0-9]*\), "\(\([0-9a-f]\{8\}\)[0-9a-f]*\)").*/\1 \2 \3 \4/p' $(@D)/system/libs/font_files.h | \
	while read -r name size sha short; do \
		x=$(ARIEL_RUN_CACHE)/fonts-packed/$$name-$$short.ttc.xz; \
		[ "$$(xz -dc $$x 2>/dev/null | sha256sum | cut -d' ' -f1)" = "$$sha" ] || \
			{ xz -T1 -6 --check=crc32 -c $(ARIEL_RUN_CACHE)/fonts/$$name.ttc > $$x.tmp && mv $$x.tmp $$x; } || exit 1; \
		echo "$$sha  $$name-$$short.ttc  $$size  $$(stat -c %s $$x)"; \
	done > $(TARGET_DIR)/usr/lib/arielos/boot-fonts.list
	[ "$$(grep -c . $(TARGET_DIR)/usr/lib/arielos/boot-fonts.list)" = 3 ]
endef

# The titles' option files (docs/TITLE-PATCHES.md) go beside the program, which looks for them there; only the
# .json files. The 12 small fonts go to /system/ariel/fonts, where system/libs/font_files.c opens them.
# The program 0755, its NID name table 0644 (the --names file of the "game =" line), the one-time
# save-data migration 0755 (system/savedata_migrate.c, run once by the author after the clean-room
# libSceSaveData lands). Only its own folders are replaced: /system/ariel/shell and tests are the package ariel-launcher's.
define ARIEL_RUN_INSTALL_TARGET_CMDS
	rm -rf $(ARIEL_RUN_DEST)
	$(INSTALL) -D -m 0755 $(@D)/system/ariel-run $(ARIEL_RUN_DEST)/ariel-run
	$(INSTALL) -D -m 0644 $(@D)/system/libs/nid_names.tsv $(ARIEL_RUN_DEST)/libs/nid_names.tsv
	$(INSTALL) -D -m 0755 $(@D)/system/ariel-savedata-migrate $(ARIEL_RUN_DEST)/ariel-savedata-migrate
	$(INSTALL) -D -m 0755 $(@D)/system/pkg-mount $(TARGET_DIR)/usr/lib/arielos/pkg-mount
	$(INSTALL) -D -m 0755 $(@D)/system/pkg-check $(TARGET_DIR)/usr/lib/arielos/pkg-check
	mkdir -p $(ARIEL_RUN_DEST)/title-options
	$(INSTALL) -m 0644 $(@D)/system/title-options/*.json $(ARIEL_RUN_DEST)/title-options/
	$(ARIEL_RUN_FETCH)
	rm -rf $(TARGET_DIR)/system/ariel/fonts
	mkdir -p $(TARGET_DIR)/system/ariel/fonts
	$(INSTALL) -m 0644 $(ARIEL_RUN_CACHE)/fonts/*.ttf $(TARGET_DIR)/system/ariel/fonts/
	$(ARIEL_RUN_PACK_FONTS)
endef

# The CJK fonts (the .ttc files, 57.7 MB) are for the boot partition, not the initramfs: under the name
# font_files.c opens there (the first 8 digits of the file's SHA-256 before the extension), and the same compressed for
# post-image.sh, which puts them after the kernel in the system file.
define ARIEL_RUN_INSTALL_IMAGES_CMDS
	rm -rf $(BINARIES_DIR)/boot-fonts $(BINARIES_DIR)/boot-fonts-packed
	mkdir -p $(BINARIES_DIR)/boot-fonts $(BINARIES_DIR)/boot-fonts-packed
	cp $(TARGET_DIR)/usr/lib/arielos/boot-fonts.list $(BINARIES_DIR)/boot-fonts.list
	while read -r sha name size packed; do \
		$(INSTALL) -m 0644 $(ARIEL_RUN_CACHE)/fonts/$${name%-*}.ttc $(BINARIES_DIR)/boot-fonts/$$name && \
		$(INSTALL) -m 0644 $(ARIEL_RUN_CACHE)/fonts-packed/$$name.xz $(BINARIES_DIR)/boot-fonts-packed/$$name.xz && \
		echo "$$sha  $(BINARIES_DIR)/boot-fonts/$$name" | sha256sum -c && \
		[ "$$(stat -c %s $(BINARIES_DIR)/boot-fonts/$$name)" = "$$size" ] || exit 1; \
	done < $(BINARIES_DIR)/boot-fonts.list
endef

$(eval $(generic-package))

# Buildroot orders the two installs only after the build; the second reads the first's list.
$(ARIEL_RUN_TARGET_INSTALL_IMAGES): $(ARIEL_RUN_TARGET_INSTALL_TARGET)
