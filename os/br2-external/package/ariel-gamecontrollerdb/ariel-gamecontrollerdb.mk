# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-gamecontrollerdb
#
################################################################################

# SDL's community controller database (sdk/PROPOSAL-sdl-pads.md, 2A): the mappings of generic pads
# in SDL's own text form, read by the input runtime only when a pad it does not know is plugged.
# Pinned at the commit the proposal counted (2026-12-17). The repository has no releases, so the
# archive is GitHub's of the commit (Buildroot's `github` helper, package/pkg-download.mk:54), its
# SHA-256 in ariel-gamecontrollerdb.hash.
ARIEL_GAMECONTROLLERDB_VERSION = 3fcd764d7663159540146fc2840e044938581c1e
ARIEL_GAMECONTROLLERDB_SITE = $(call github,mdqinc,SDL_GameControllerDB,$(ARIEL_GAMECONTROLLERDB_VERSION))
# LICENSE is the zlib licence's text, "Copyright (C) 1997-2025 Sam Lantinga" (the file does not
# name it; its words are the zlib licence's).
ARIEL_GAMECONTROLLERDB_LICENSE = Zlib
ARIEL_GAMECONTROLLERDB_LICENSE_FILES = LICENSE

# Only the Linux USB entries: the lines whose GUID's first 16-bit word is the bus 0x0003 (BUS_USB of
# linux/input.h, little-endian: the GUID starts "0300") and that carry "platform:Linux,". The second
# word is the name's CRC, 0 in most lines; one line (PS5 Access Controller, 054c:0e5f) carries it
# there, so the filter must not ask for "03000000". At this commit gamecontrollerdb.txt is 619,151
# bytes, 2,310 entries, 758 of them Linux; 582 are Linux USB, 159,169 bytes
# (sdk/PROPOSAL-sdl-pads.md, the facts' table). The lines are copied unchanged. A count other than
# 582 means the pin or the filter changed without the proposal's numbers: the build stops.
ARIEL_GAMECONTROLLERDB_LINES = 582
ARIEL_GAMECONTROLLERDB_DEST = /usr/share/arielos/pads/gamecontrollerdb.txt

define ARIEL_GAMECONTROLLERDB_BUILD_CMDS
	grep '^0300' $(@D)/gamecontrollerdb.txt | grep -F 'platform:Linux,' \
		> $(@D)/gamecontrollerdb-linux-usb.txt || true
	n=$$(wc -l < $(@D)/gamecontrollerdb-linux-usb.txt); \
	if [ "$$n" != "$(ARIEL_GAMECONTROLLERDB_LINES)" ]; then \
		echo "ariel-gamecontrollerdb: $$n Linux USB lines, not $(ARIEL_GAMECONTROLLERDB_LINES)" >&2; \
		exit 1; \
	fi
endef

define ARIEL_GAMECONTROLLERDB_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0644 $(@D)/gamecontrollerdb-linux-usb.txt \
		$(TARGET_DIR)$(ARIEL_GAMECONTROLLERDB_DEST)
endef

$(eval $(generic-package))
