# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-firmware
#
################################################################################

# linux-firmware at the version of Buildroot's own linux-firmware package (2025.02.19): the
# Cyan Skillfish blobs last changed in linux-firmware on 2022-02-18 ("amdgpu: Update cyan
# skillfish2 firmware from 21.50", git.kernel.org log of amdgpu/cyan_skillfish2_pfp.bin), so a
# newer tag carries the same files. Its hash is the one Buildroot ships.
ARIEL_FIRMWARE_VERSION = 20250211
ARIEL_FIRMWARE_SOURCE = linux-firmware-$(ARIEL_FIRMWARE_VERSION).tar.xz
ARIEL_FIRMWARE_SITE = $(BR2_KERNEL_MIRROR)/linux/kernel/firmware
ARIEL_FIRMWARE_LICENSE = AMD firmware license, Realtek r8169 firmware license (WHENCE)
# The r8169 blobs' licence is the text under "Driver: r8169" in WHENCE (no separate file).
ARIEL_FIRMWARE_LICENSE_FILES = LICENSE.amdgpu WHENCE
ARIEL_FIRMWARE_REDISTRIBUTE = YES
ARIEL_FIRMWARE_INSTALL_STAGING = NO
# The list of names comes from the kernel tree, so the kernel is extracted (and built) first.
ARIEL_FIRMWARE_DEPENDENCIES = linux
# The board's NIC as r8169 names it in the boot log ("eth0: RTL8168h/8111h, ..., XID 541",
# captures/2026-11-13-os-boot3; docs/BOARD-FACTS/sound-titles-image.md, the NIC); nic-firmware.sh finds its
# firmware name in the kernel's rtl_chip_infos[].
ARIEL_FIRMWARE_NIC_CHIP = RTL8168h/8111h

define ARIEL_FIRMWARE_INSTALL_TARGET_CMDS
	bash $(BR2_EXTERNAL_ARIELOS_PATH)/../kernel/amdgpu-firmware.sh \
		$(LINUX_DIR) $(@D) $(TARGET_DIR)/lib/firmware
	bash $(BR2_EXTERNAL_ARIELOS_PATH)/../kernel/nic-firmware.sh \
		$(LINUX_DIR) $(@D) $(TARGET_DIR)/lib/firmware "$(ARIEL_FIRMWARE_NIC_CHIP)"
endef

$(eval $(generic-package))
