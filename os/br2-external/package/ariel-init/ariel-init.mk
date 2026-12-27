# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-init
#
################################################################################

# ArielOS's PID 1 (sdk/PROPOSAL-boot-to-launcher.md, 1A): one C file, os/init/init.c, built by
# Buildroot's toolchain against the image's glibc and installed as /init (the kernel runs /init
# of a built-in initramfs). The bring-up it runs, /usr/lib/arielos/bringup, is in the overlay.
# os/init/sound-out.c, the bring-up's sound stage (the screen's digital audio output on), is
# built the same way and installed as /usr/lib/arielos/sound-out.
# The launcher log (sdk/PROPOSAL-launcher-log.md): os/logd/ariel-logd.c, the pipe's reader PID 1
# starts, installed as /usr/lib/arielos/ariel-logd; os/logd/ariel-logcat.c, the socket's reader
# `ariel log` runs over SSH, installed on the PATH as /usr/bin/ariel-logcat. Both are built from
# os/logd/ in place (the package's site is os/init/; os/build.sh mounts the whole os/ folder and
# runs ariel-init-dirclean before each build, so the sources are always the tree's).
# os/init/wgp-boot.c (sdk/PROPOSAL-cu-map-boot.md, amendment 1), the bring-up's step that loads
# amdgpu (a module since then) with the user's WGP map, installed as /usr/lib/arielos/wgp-boot. Its
# logic is os/init/wgp_boot.h (host-tested by system/test_wgp_boot.c), its decision
# system/libs/wgp_var.h, read from the tree's system/libs/ (mounted read only at /work/tree by
# os/build.sh); its one ioctl uses the kernel's uapi header drm/amdgpu_drm.h from the toolchain's
# sysroot (BR2_KERNEL_HEADERS_AS_KERNEL), no libdrm.
# os/init/boot-picture.c, the bring-up's first step (the launcher's boot screen at rest on the
# firmware's framebuffer until amdgpu takes the screen), installed as /usr/lib/arielos/boot-picture.
# The picture is the launcher's own bake, shell/launcher/boot.h (with brand.h, layout.h, ui.h and
# the tree's tests/graphics/blend_ref.h it includes), read from the tree's shell/ (mounted read only
# at /work/tree by os/build.sh); no SVG rasterizer, no library beyond libm.
ARIEL_INIT_SITE = $(BR2_EXTERNAL_ARIELOS_PATH)/../init
ARIEL_INIT_SITE_METHOD = local
ARIEL_INIT_LICENSE = MIT
ARIEL_INIT_LOGD = $(BR2_EXTERNAL_ARIELOS_PATH)/../logd
ARIEL_INIT_WGPV = $(BR2_EXTERNAL_ARIELOS_PATH)/../../tree/system/libs
ARIEL_INIT_LAUNCHER = $(BR2_EXTERNAL_ARIELOS_PATH)/../../tree/shell/launcher

define ARIEL_INIT_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu11 -Wall -Wextra -Werror \
		-o $(@D)/init $(@D)/init.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu11 -Wall -Wextra -Werror \
		-o $(@D)/sound-out $(@D)/sound-out.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu11 -Wall -Wextra -Werror \
		-o $(@D)/ariel-logd $(ARIEL_INIT_LOGD)/ariel-logd.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu11 -Wall -Wextra -Werror \
		-o $(@D)/ariel-logcat $(ARIEL_INIT_LOGD)/ariel-logcat.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu11 -Wall -Wextra -Werror \
		-I$(ARIEL_INIT_WGPV) -o $(@D)/wgp-boot $(@D)/wgp-boot.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu11 -Wall -Wextra -Werror \
		-I$(ARIEL_INIT_LAUNCHER) -o $(@D)/boot-picture $(@D)/boot-picture.c -lm
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu11 -Wall -Wextra -Werror \
		-o $(@D)/reboot-to-ariel $(@D)/bootnext.c
endef

define ARIEL_INIT_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/init $(TARGET_DIR)/init
	$(INSTALL) -D -m 0755 $(@D)/sound-out $(TARGET_DIR)/usr/lib/arielos/sound-out
	$(INSTALL) -D -m 0755 $(@D)/ariel-logd $(TARGET_DIR)/usr/lib/arielos/ariel-logd
	$(INSTALL) -D -m 0755 $(@D)/ariel-logcat $(TARGET_DIR)/usr/bin/ariel-logcat
	$(INSTALL) -D -m 0755 $(@D)/wgp-boot $(TARGET_DIR)/usr/lib/arielos/wgp-boot
	$(INSTALL) -D -m 0755 $(@D)/boot-picture $(TARGET_DIR)/usr/lib/arielos/boot-picture
	$(INSTALL) -D -m 0755 $(@D)/reboot-to-ariel $(TARGET_DIR)/usr/bin/reboot-to-ariel
endef

$(eval $(generic-package))
