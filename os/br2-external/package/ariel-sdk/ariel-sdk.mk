# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-sdk
#
################################################################################

# The tree's own sdk/, mounted read only at /work/sdk beside os/ (os/build.sh), so the image is
# built from the commit it sits in. Buildroot copies a local site into its build directory
# (rsync), so nothing is ever written into the tree.
ARIEL_SDK_SITE = $(BR2_EXTERNAL_ARIELOS_PATH)/../../sdk
ARIEL_SDK_SITE_METHOD = local
# Only sdk/'s files git does not ignore (os/build.sh source_lists, which says why: the system check
# rebuilds sdk/build/ while an image may be copying it).
ARIEL_SDK_OVERRIDE_SRCDIR_RSYNC_EXCLUSIONS = \
	--files-from=$(BR2_EXTERNAL_ARIELOS_PATH)/../out/src-lists/sdk --from0 --ignore-missing-args
ARIEL_SDK_LICENSE = MIT
ARIEL_SDK_DEPENDENCIES = libdrm host-pkgconf
ARIEL_SDK_INSTALL_STAGING = YES
ARIEL_SDK_INSTALL_TARGET = NO

# sdk/Makefile as on Bazzite, with Buildroot's cross compiler and archiver; its pkg-config calls
# find the staging libdrm through Buildroot's pkg-config wrapper (first on TARGET_MAKE_ENV's PATH).
# The board-free test test_display_flip is built too: the selftest runs it under the target's
# own loader and libraries (os/image/sdk-test.sh). A build/ left in the copy is removed first.
define ARIEL_SDK_BUILD_CMDS
	rm -rf $(@D)/build
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) CC="$(TARGET_CC)" AR="$(TARGET_AR)" \
		build/libariel.a build/test_display_flip
endef

define ARIEL_SDK_INSTALL_STAGING_CMDS
	$(INSTALL) -D -m 0644 $(@D)/build/libariel.a $(STAGING_DIR)/usr/lib/libariel.a
	$(INSTALL) -d $(STAGING_DIR)/usr/include/ariel
	$(INSTALL) -m 0644 $(@D)/include/ariel/*.h $(STAGING_DIR)/usr/include/ariel/
endef

$(eval $(generic-package))
