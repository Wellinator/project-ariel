# SPDX-License-Identifier: MIT
include $(sort $(wildcard $(BR2_EXTERNAL_ARIELOS_PATH)/package/*/*.mk))

# After every kernel configure: every setting of the fragment(s) must be in the final .config
# (os/kernel/check-config.sh; sdk/PROPOSAL-system-image.md, point 7). A failure stops the build.
define ARIELOS_LINUX_CHECK_CONFIG
	bash $(BR2_EXTERNAL_ARIELOS_PATH)/../kernel/check-config.sh \
		$(call qstrip,$(BR2_LINUX_KERNEL_CONFIG_FRAGMENT_FILES)) $(LINUX_DIR)/.config
endef
LINUX_POST_CONFIGURE_HOOKS += ARIELOS_LINUX_CHECK_CONFIG

# The kernel's and its headers' hash file: only ours (patches/linux*/, BR2_GLOBAL_PATCH_DIR). Buildroot
# checks every hash file of a package (package/pkg-generic.mk, <PKG>_HASH_FILES: the package's own
# folder and the global patch folder; support/download/check-hash fails on any line that does not
# match), and 2025.02.19's linux/linux.hash holds the GPL-2.0 text's hash of kernels before 6.17,
# so `make legal-info` failed on 6.18.62 (seen 2026-12-19). Ours holds the tarball's hash and the
# licence files' hashes Buildroot itself has for kernels from 6.17 (patches/linux/linux.hash says
# where from). This file is included after linux/linux.mk and package/linux-headers (the
# top-level Makefile), and the variable is read only in recipes, so this assignment is the one used.
LINUX_HASH_FILES = $(BR2_EXTERNAL_ARIELOS_PATH)/patches/linux/linux.hash
LINUX_HEADERS_HASH_FILES = $(BR2_EXTERNAL_ARIELOS_PATH)/patches/linux-headers/linux-headers.hash
