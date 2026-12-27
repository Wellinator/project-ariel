# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-systemd-boot
#
################################################################################

# The boot loader (sdk/PROPOSAL-system-update.md, point 3; the facts: research/system-update-loader.md).
# Buildroot offers systemd-boot only inside systemd (package/systemd/Config.in, "depends on
# BR2_INIT_SYSTEMD"), so this package builds the EFI program alone, from the version Buildroot
# 2025.02.19 pins and with its hashes. Two patches, in this folder: no non-volatile EFI variable is ever
# written, and `meson setup` does not ask for libraries the program does not link.
#
# Installed twice, the same file: images/boot-loader.efi, the EFI/BOOT/BOOTX64.EFI of the disk image
# (board/arielos/post-image.sh), and /usr/lib/arielos/boot-loader.efi, which a disk of 0.1.0's layout
# gets when the running system moves it (usr/lib/arielos/system-slots). How it is configured and how its
# entries are written is usr/lib/arielos/boot-loader, and nowhere else.
#
# A target package (not a host one), so that its source, its patches and its licence reach legal-info
# (os/image/gpl-sources.sh) and the About page's list (board/arielos/about-licences.sh).
ARIEL_SYSTEMD_BOOT_VERSION = 256.17
ARIEL_SYSTEMD_BOOT_SITE = $(call github,systemd,systemd,v$(ARIEL_SYSTEMD_BOOT_VERSION))
ARIEL_SYSTEMD_BOOT_SOURCE = systemd-$(ARIEL_SYSTEMD_BOOT_VERSION).tar.gz
ARIEL_SYSTEMD_BOOT_DL_SUBDIR = systemd
# Every file of src/boot/efi and src/fundamental says LGPL-2.1-or-later (their SPDX lines).
ARIEL_SYSTEMD_BOOT_LICENSE = LGPL-2.1+
ARIEL_SYSTEMD_BOOT_LICENSE_FILES = LICENSE.LGPL2.1
ARIEL_SYSTEMD_BOOT_DEPENDENCIES = host-gperf host-python-jinja2 host-python-pyelftools
ARIEL_SYSTEMD_BOOT_INSTALL_IMAGES = YES

ARIEL_SYSTEMD_BOOT_CONF_OPTS = \
	--auto-features=disabled \
	-Dmode=release \
	-Dbootloader=enabled \
	-Defi=true \
	-Dtpm=false \
	-Dsbat-distro= \
	-Dman=disabled \
	-Dtests=false

# One target, not the project's default one.
ARIEL_SYSTEMD_BOOT_EFI = src/boot/efi/systemd-bootx64.efi
ARIEL_SYSTEMD_BOOT_NINJA_OPTS = $(ARIEL_SYSTEMD_BOOT_EFI)

# The rule "no write to the firmware's flash" holds because one place calls SetVariable() (patch 0001):
# a version with another caller stops the build here.
define ARIEL_SYSTEMD_BOOT_ONE_SETVARIABLE
	n=$$(cat $(@D)/src/boot/efi/*.c | grep -c -F 'RT->SetVariable('); \
	if [ "$$n" != 1 ] || ! grep -q -F 'return EFI_WRITE_PROTECTED;' $(@D)/src/boot/efi/util.c; then \
		echo "ariel-systemd-boot: $$n calls of SetVariable, not the one that patch 0001 guards" >&2; \
		exit 1; \
	fi
endef
ARIEL_SYSTEMD_BOOT_POST_PATCH_HOOKS += ARIEL_SYSTEMD_BOOT_ONE_SETVARIABLE

define ARIEL_SYSTEMD_BOOT_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0644 $(@D)/buildroot-build/$(ARIEL_SYSTEMD_BOOT_EFI) \
		$(TARGET_DIR)/usr/lib/arielos/boot-loader.efi
endef

define ARIEL_SYSTEMD_BOOT_INSTALL_IMAGES_CMDS
	$(INSTALL) -D -m 0644 $(@D)/buildroot-build/$(ARIEL_SYSTEMD_BOOT_EFI) \
		$(BINARIES_DIR)/boot-loader.efi
endef

$(eval $(meson-package))
