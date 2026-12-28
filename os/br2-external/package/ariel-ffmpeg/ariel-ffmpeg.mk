# SPDX-License-Identifier: MIT
################################################################################
#
# ariel-ffmpeg
#
################################################################################

# FFmpeg at the board's version (8.1.3, sdk/PROPOSAL-avplayer.md), so what libSceAvPlayer was tested
# on is what the image runs (sdk/PROPOSAL-image-libraries.md, option 1B). Buildroot 2025.02's own
# ffmpeg is 6.1.5. The configure call follows Buildroot's package/ffmpeg/ffmpeg.mk (its
# FFMPEG_CONFIGURE_CMDS: FFmpeg's configure takes no --target); the component list is the player's
# (system/libs/avplayer.c:506-508); configure adds each component's own dependencies
# (<x>_decoder_select, e.g. vp9's vp9_superframe_split bsf).
ARIEL_FFMPEG_VERSION = 8.1.3
ARIEL_FFMPEG_SOURCE = ffmpeg-$(ARIEL_FFMPEG_VERSION).tar.xz
ARIEL_FFMPEG_SITE = https://ffmpeg.org/releases
ARIEL_FFMPEG_INSTALL_STAGING = YES
ARIEL_FFMPEG_LICENSE = LGPL-2.1+
ARIEL_FFMPEG_LICENSE_FILES = LICENSE.md COPYING.LGPLv2.1
ARIEL_FFMPEG_CPE_ID_VENDOR = ffmpeg
ARIEL_FFMPEG_CPE_ID_PRODUCT = ffmpeg
# x86 SIMD (the decoders' speed on the board's Zen 2); Buildroot's ffmpeg does the same when the
# CPU has MMX.
ARIEL_FFMPEG_DEPENDENCIES = host-nasm host-pkgconf

ARIEL_FFMPEG_CONF_OPTS = \
	--prefix=/usr \
	--enable-shared --disable-static --enable-pic \
	--disable-gpl --disable-nonfree --disable-version3 \
	--disable-programs --disable-doc \
	--disable-avdevice --disable-avfilter --disable-network \
	--disable-autodetect --disable-hwaccels \
	--disable-everything \
	--enable-decoder=h264,hevc,vp9,aac,opus,mp3,mp3float \
	--enable-demuxer=mov,matroska \
	--enable-parser=h264,hevc,vp9,aac,opus \
	--enable-protocol=file \
	--enable-swscale --enable-swresample \
	--enable-x86asm --enable-runtime-cpudetect

define ARIEL_FFMPEG_CONFIGURE_CMDS
	(cd $(@D) && rm -rf config.cache && \
	$(TARGET_CONFIGURE_OPTS) \
	$(TARGET_CONFIGURE_ARGS) \
	CFLAGS="$(TARGET_CFLAGS)" \
	./configure \
		--enable-cross-compile \
		--cross-prefix=$(TARGET_CROSS) \
		--sysroot=$(STAGING_DIR) \
		--host-cc="$(HOSTCC)" \
		--arch=$(BR2_ARCH) \
		--target-os="linux" \
		--disable-stripping \
		--pkg-config="$(PKG_CONFIG_HOST_BINARY)" \
		$(ARIEL_FFMPEG_CONF_OPTS) \
	)
endef

$(eval $(autotools-package))
