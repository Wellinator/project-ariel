# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-font (host only)
#
################################################################################

# The launcher's glyph atlas is made by tools/fontc from Noto Sans Regular and SemiBold, static,
# as Fedora 44 ships them (tools/fontc/README.md: package google-noto-sans-fonts 20251201-2.fc44,
# each file pinned by its SHA-256 in tools/fontc/Makefile). The image's build takes the same two
# files from that very package, Fedora 44's release tree (never changed after the release), the
# package checked by its SHA-256 (ariel-font.hash), the fonts again by fontc's own pins.
# The fonts stay on the build host: only the atlas made from them goes into the image.
ARIEL_FONT_VERSION = 20251201-2.fc44
ARIEL_FONT_SOURCE = google-noto-sans-fonts-$(ARIEL_FONT_VERSION).noarch.rpm
ARIEL_FONT_SITE = https://dl.fedoraproject.org/pub/fedora/linux/releases/44/Everything/x86_64/os/Packages/g
ARIEL_FONT_LICENSE = OFL-1.1
HOST_ARIEL_FONT_DEPENDENCIES = host-zstd

ARIEL_FONT_FILES = NotoSans-Regular.ttf NotoSans-SemiBold.ttf

# The payload is a zstd-compressed cpio (rpm-payload.py names it); the two fonts come out of it
# with Buildroot's host zstd and the build host's cpio (a tool Buildroot requires).
define HOST_ARIEL_FONT_EXTRACT_CMDS
	python3 $(HOST_ARIEL_FONT_PKGDIR)/rpm-payload.py $(HOST_ARIEL_FONT_DL_DIR)/$(ARIEL_FONT_SOURCE) \
		$(@D)/payload.cpio.zst
	$(HOST_DIR)/bin/zstd -q -d -f $(@D)/payload.cpio.zst -o $(@D)/payload.cpio
	cd $(@D) && cpio -idm --quiet \
		$(foreach f,$(ARIEL_FONT_FILES),./usr/share/fonts/google-noto/$(f)) < payload.cpio
	rm -f $(@D)/payload.cpio $(@D)/payload.cpio.zst
endef

define HOST_ARIEL_FONT_INSTALL_CMDS
	for f in $(ARIEL_FONT_FILES); do \
		$(INSTALL) -D -m 0644 $(@D)/usr/share/fonts/google-noto/$$f \
			$(HOST_DIR)/share/ariel-font/$$f || exit 1; \
	done
endef

$(eval $(host-generic-package))
