// SPDX-License-Identifier: MIT
/*
 * Project Ariel - texc: textures laid out offline in the hardware's layout, written as .atx blobs
 * (sdk/include/ariel/texture.h; sdk/PROPOSAL-mips-tiling.md, approved 2026-11-05, step 2).
 *
 *   texc --format FMT --size WxH [--levels N|full] [--linear]
 *        (--in FILE [--mips box] | --pattern) [--out FILE.atx] [--print]
 *        [--control-swap | --control-sw MODE]
 *
 * The PS5 model (level 2): art is tiled by offline tools and the runtime only points at it. The
 * layout is Mesa's addrlib, linked as tools/shaderc links ACO:
 *   - the surface: ac_compute_surface() with the board's device values (board_info()) and the
 *     surface flags RADV gives a sampled image with host transfer (radv_image.c
 *     radv_get_surface_flags(): MODE 2D, TYPE 2D, CONTIGUOUS_DCC_LAYERS, DISABLE_DCC, NO_FMASK,
 *     HOST_TRANSFER, NO_HTILE), so the mode is addrlib's preferred one and RADV's tile swizzle would
 *     be 0 (ac_surface.c use_tile_swizzle()). --linear: RADV's LINEAR tiling (LINEAR_ALIGNED, no
 *     host transfer), the SDK's linear chain (desc.h [M-LIN]);
 *   - every element: ac_surface_addr_from_coord() (addrlib Addr2ComputeSurfaceAddrFromCoord), the
 *     slow exact path. CopyMemToSurface (what RADV's host image copy uses) is NOT used: RADV keeps
 *     host image copy off on GFX10 because of addrlib regressions (radv_physical_device.c
 *     radv_host_image_copy_enabled()). It is the second path the output is compared with
 *     (tools/radv_desc_ref --hic, `make test`).
 *
 * Input: --in FILE holds the levels' texels tightly packed, level 0 first, each level at its
 * logical size (tex_pattern.h ariel_tex_level_dim(): rounded down, at least 1); with --mips box
 * FILE holds level 0 only and the other levels are made by a 2x2 box filter (below: content, not
 * hardware). --pattern: the known pattern of tex_pattern.h instead (the checks).
 * Formats (desc.h enum ariel_tex_format): R8G8B8A8_UNORM, B8G8R8A8_UNORM, R8G8B8A8_SRGB, R8_UNORM,
 * R8G8_UNORM. Bytes are copied as given (the format names the channel order of the bytes).
 *
 * --print: one line, as `make test` compares it with RADV's:
 *   atx  <fmt> <w>x<h> levels=<n> sw=<SW_MODE> size=<bytes> align=<a> crc=<data crc32>
 *        L<i>=<offset>+<size>/<pitch> ...
 * Controls (each must change what is compared): --control-swap swaps level 0's texels (0, 0) and
 * (1, 0) in the input; --control-sw MODE asks addrlib for that swizzle mode instead of its choice.
 *
 * Exit: 0 ok, 1 refused (the reason on stderr), 2 addrlib failed.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>                       /* --detile's PNG */

#include "ac_gpu_info.h"
#include "ac_surface.h"
#include "drm-uapi/drm_fourcc.h"        /* DRM_FORMAT_MOD_INVALID */

#include "ariel/desc.h"
#include "ariel/shader.h"               /* ariel_crc32() */
#include "ariel/texture.h"
#include "tex_pattern.h"

/* RADV's packing of the surface type and mode into the low bits of radeon_surf.flags
 * (src/amd/vulkan/radv_radeon_winsys.h: RADEON_SURF_TYPE_SHIFT 0, TYPE_2D 1, MODE_SHIFT 8). */
#define RADV_SURF_TYPE_2D       1ull
#define RADV_SURF_MODE_SHIFT    8

static void die(int code, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	fprintf(stderr, "[texc] ");
	vfprintf(stderr, fmt, ap);
	fprintf(stderr, "\n");
	va_end(ap);
	exit(code);
}

static const struct {
	const char *name;
	uint32_t ariel;         /* enum ariel_tex_format */
	unsigned bpe, channels; /* bytes per element; vk_format_get_nr_components() as RADV gives it */
} formats[] = {
	{ "R8G8B8A8_UNORM", ARIEL_TEX_R8G8B8A8_UNORM, 4, 4 },
	{ "B8G8R8A8_UNORM", ARIEL_TEX_B8G8R8A8_UNORM, 4, 4 },
	{ "R8G8B8A8_SRGB", ARIEL_TEX_R8G8B8A8_SRGB, 4, 4 },
	{ "R8_UNORM", ARIEL_TEX_R8_UNORM, 1, 1 },
	{ "R8G8_UNORM", ARIEL_TEX_R8G8_UNORM, 2, 2 },
};

/* The BC-250's values for every radeon_info field ac_surface.c reads (grep "info->" there, Mesa
 * 26.2.6). Source: RADV_DEBUG=info of RADV on the gfx1013 drm-shim, which is built from the board's
 * amdgpu_dump_states (docker/mesa/gfx1013_device.inc; GB_ADDR_CONFIG is its mmr_regs entry
 * 0x263e = 0x00100044); drm_minor 64 = the board's DRM 3.64. The video fields (vcn_ip_version) and
 * the display-DCC fields are only read for video / scanout surfaces: 0. */
static void board_info(struct radeon_info *info)
{
	memset(info, 0, sizeof *info);
	info->family = CHIP_GFX1013;
	info->gfx_level = GFX10;
	info->family_id = 143;          /* AMDGPU_FAMILY_NV */
	info->chip_external_rev = 132;
	info->chip_rev = 2;
	info->pci_id = 0x13fe;
	info->drm_minor = 64;
	info->gb_addr_config = 0x00100044;
	info->has_graphics = true;
	info->has_image_opcodes = true;
	info->has_dcc_constant_encode = true;
	info->has_dedicated_vram = false;
	info->num_tile_pipes = 16;
	info->max_render_backends = 16;
	info->enabled_rb_mask = 0xffff;
	ac_fill_compiler_info(info, NULL, false);       /* compiler_info.has_fmask (GFX10: 1) */
	if (!info->compiler_info.has_fmask)
		die(2, "compiler info: has_fmask 0 on GFX10");
}

static unsigned max_levels(unsigned w, unsigned h)
{
	unsigned n = 1;
	for (unsigned m = w > h ? w : h; m > 1; m >>= 1)
		n++;
	return n;
}

/* --depth-layout (sdk/PROPOSAL-htile.md step 1): addrlib's depth surface and HTILE for D32 / D16 at a
 * list of sizes, with the surface flags RADV gives a depth attachment (radv_image.c
 * radv_get_surface_flags(): MODE 2D, TYPE 2D, CONTIGUOUS_DCC_LAYERS, ZBUFFER, DISABLE_DCC, NO_FMASK;
 * TC_COMPATIBLE_HTILE when SAMPLED, NO_TEXTURE when not). One line per (format, size, mode):
 *   depth <fmt> <w>x<h> <tc|do> sw=<SW_MODE> size=<bytes> align=<a> htile=<bytes> htile_align=<a>
 *         htile_levels=<n>
 * A size below 8x8 px gets no HTILE from RADV (radv_use_htile_for_image()); addrlib is asked anyway. */
static int depth_layout(void)
{
	static const unsigned sizes[][2] = {
		{ 2560, 1080 }, { 1000, 600 }, { 129, 129 }, { 64, 64 }, { 8, 8 }, { 1024, 512 }, { 1025, 513 },
		{ 1920, 1080 }, { 3840, 2160 }, { 16384, 16384 },
	};
	struct radeon_info info;
	board_info(&info);
	uint64_t max_align = 0;
	struct ac_addrlib *addrlib = ac_addrlib_create(&info, &max_align);
	if (!addrlib)
		die(2, "ac_addrlib_create failed");
	for (unsigned f = 0; f < 2; f++)
		for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++)
			for (unsigned tc = 0; tc < 2; tc++) {
				const unsigned bpe = f ? 2 : 4;
				struct ac_surf_config config;
				memset(&config, 0, sizeof config);
				config.info.width = sizes[s][0];
				config.info.height = sizes[s][1];
				config.info.depth = 1;
				config.info.samples = 1;
				config.info.storage_samples = 1;
				config.info.levels = 1;
				config.info.num_channels = 1;
				config.info.array_size = 1;
				config.blk_w = 1;
				config.blk_h = 1;
				config.bpe = (uint8_t)bpe;
				config.modifier = DRM_FORMAT_MOD_INVALID;
				config.surf_flags = RADV_SURF_TYPE_2D |
						    (uint64_t)RADEON_SURF_MODE_2D << RADV_SURF_MODE_SHIFT |
						    RADEON_SURF_CONTIGUOUS_DCC_LAYERS | RADEON_SURF_ZBUFFER |
						    RADEON_SURF_DISABLE_DCC | RADEON_SURF_NO_FMASK |
						    (tc ? RADEON_SURF_TC_COMPATIBLE_HTILE : RADEON_SURF_NO_TEXTURE);
				struct radeon_surf surf;
				memset(&surf, 0, sizeof surf);
				surf.blk_w = 1;
				surf.blk_h = 1;
				surf.bpe = bpe;
				surf.flags = config.surf_flags;
				surf.modifier = config.modifier;
				if (ac_compute_surface(addrlib, &info, &config, RADEON_SURF_MODE_2D, &surf))
					die(2, "ac_compute_surface failed for depth %ux%u", sizes[s][0], sizes[s][1]);
				printf("depth %s %ux%u %s sw=%u size=%llu align=%u htile=%u htile_align=%u htile_levels=%u\n",
				       f ? "D16_UNORM" : "D32_SFLOAT", sizes[s][0], sizes[s][1], tc ? "tc" : "do",
				       surf.u.gfx9.swizzle_mode, (unsigned long long)surf.surf_size,
				       1u << surf.surf_alignment_log2, surf.meta_size,
				       surf.meta_size ? 1u << surf.meta_alignment_log2 : 0u, surf.num_meta_levels);
			}
	ac_addrlib_destroy(addrlib);
	return 0;
}

/* ---- --detile: a flipped display buffer (system/libs/videoout.c ARIEL_FRAME_DUMP) to a PNG ---- */

/* the PNG: 8-bit RGB, filter 0 on every row, one zlib stream (PNG 1.2 spec, sections 4.1, 6, 10) */
static void png_chunk(FILE *f, const char type[4], const uint8_t *data, uint32_t len)
{
	uint8_t be[4] = { (uint8_t)(len >> 24), (uint8_t)(len >> 16), (uint8_t)(len >> 8), (uint8_t)len };
	fwrite(be, 1, 4, f);
	fwrite(type, 1, 4, f);
	if (len)
		fwrite(data, 1, len, f);
	uLong c = crc32(0, (const Bytef *)type, 4);
	if (len)
		c = crc32(c, data, len);
	uint8_t cb[4] = { (uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c };
	fwrite(cb, 1, 4, f);
}

static void write_png(const char *path, const uint8_t *rgb, unsigned w, unsigned h)
{
	const size_t row = (size_t)w * 3u + 1u, raw_n = row * h;
	uint8_t *raw = malloc(raw_n);
	uLongf z_n = compressBound((uLong)raw_n);
	uint8_t *z = malloc(z_n);
	if (!raw || !z)
		die(2, "out of memory");
	for (unsigned y = 0; y < h; y++) {
		raw[y * row] = 0;
		memcpy(raw + y * row + 1, rgb + (size_t)y * w * 3u, (size_t)w * 3u);
	}
	if (compress2(z, &z_n, raw, (uLong)raw_n, 6) != Z_OK)
		die(2, "zlib compress failed");
	FILE *f = fopen(path, "wb");
	if (!f)
		die(1, "cannot write %s", path);
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	fwrite(sig, 1, 8, f);
	uint8_t ihdr[13] = { (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
			     (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h,
			     8, 2, 0, 0, 0 };   /* depth 8, colour type 2 (RGB), deflate, filter 0, no interlace */
	png_chunk(f, "IHDR", ihdr, 13);
	png_chunk(f, "IDAT", z, (uint32_t)z_n);
	png_chunk(f, "IEND", NULL, 0);
	if (fclose(f))
		die(1, "cannot write %s", path);
	free(raw);
	free(z);
}

/* The two pixel formats the titles register (AnyPS5 DisplayBuffer.cpp:29-30, as videoout.c reads
 * them): 0x8000000022000000 R8G8B8A8 (red in byte 0), 0x8000000000000000 B8G8R8A8 (blue in byte 0),
 * and their 10-bit variants with bit 56 set (AnyPS5 1891347 DisplayFormat.cpp:18-20, :41;
 * videoout.c ariel_videoout_drm_format()): 2:10:10:10 in a little-endian dword, red in bits 0-9 or
 * bits 20-29, each 10-bit field written to the PNG's 8 bits rounded, (v * 255 + 511) / 1023.
 * Alpha is dropped: the plane scans out X formats (XB24, XR24, XB30, XR30; videoout.c), alpha ignored. */
/* --scale OW x OH (ariel-run --pad-control's frame, sdk/PROPOSAL-scripted-input.md step 2: a picture
 * for navigation, not for judging the image): a box filter. Output pixel (ox, oy) is the rounded mean
 * of the source pixels x in [ox * w / ow, (ox + 1) * w / ow), y in [oy * h / oh, (oy + 1) * h / oh)
 * (integer division: every source pixel in exactly one box; 1920x1080 to 480x270 is 4 x 4 each).
 * drop_rows (the check's control): only each box's first row, the others dropped. */
static uint8_t *box_scale(const uint8_t *rgb, unsigned w, unsigned h, unsigned ow, unsigned oh, int drop_rows)
{
	uint8_t *o = malloc((size_t)ow * oh * 3u);
	if (!o)
		die(2, "out of memory");
	for (unsigned oy = 0; oy < oh; oy++) {
		unsigned y0 = (unsigned)((uint64_t)oy * h / oh), y1 = (unsigned)((uint64_t)(oy + 1) * h / oh);
		if (drop_rows)
			y1 = y0 + 1;
		for (unsigned ox = 0; ox < ow; ox++) {
			unsigned x0 = (unsigned)((uint64_t)ox * w / ow), x1 = (unsigned)((uint64_t)(ox + 1) * w / ow);
			uint64_t sum[3] = { 0, 0, 0 }, n = (uint64_t)(x1 - x0) * (y1 - y0);
			for (unsigned y = y0; y < y1; y++)
				for (unsigned x = x0; x < x1; x++)
					for (int c = 0; c < 3; c++)
						sum[c] += rgb[((size_t)y * w + x) * 3u + (unsigned)c];
			for (int c = 0; c < 3; c++)
				o[((size_t)oy * ow + ox) * 3u + (unsigned)c] = (uint8_t)((sum[c] + n / 2u) / n);
		}
	}
	return o;
}

static int detile(const char *in, unsigned w, unsigned h, const char *layout, unsigned pitch, uint64_t pf,
		  const char *out, unsigned sw_mode, unsigned ow, unsigned oh, int drop_rows)
{
	if ((ow || oh) && (!ow || !oh || ow > w || oh > h))
		die(1, "--scale %ux%u: 1x1 up to the frame's %ux%u", ow, oh, w, h);
	int red0, ten = (pf & 0x0100000000000000ull) != 0;
	uint64_t pf8 = pf & ~0x0100000000000000ull;
	if (pf8 == 0x8000000022000000ull)
		red0 = 1;
	else if (pf8 == 0x8000000000000000ull)
		red0 = 0;
	else
		die(1, "--pixel-format %#llx: 0x8000000022000000 (R8G8B8A8) or 0x8000000000000000 (B8G8R8A8), "
		    "or either with bit 56 (10-bit)", (unsigned long long)pf);
	int tiled = !strcmp(layout, "tiled");
	if (!tiled && strcmp(layout, "linear"))
		die(1, "layout %s: tiled or linear", layout);
	if (!w || !h || w > 16384 || h > 16384 || (!tiled && pitch < w))
		die(1, "size %ux%u pitch %u", w, h, pitch);
	FILE *f = fopen(in, "rb");
	if (!f)
		die(1, "cannot read %s", in);
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *src = malloc((size_t)n);
	if (!src || fread(src, 1, (size_t)n, f) != (size_t)n)
		die(1, "cannot read %s", in);
	fclose(f);
	uint8_t *rgb = malloc((size_t)w * h * 3u);
	if (!rgb)
		die(2, "out of memory");
	uint64_t size;
	struct radeon_info info;
	struct ac_addrlib *addrlib = NULL;
	struct ac_surf_config config;
	struct radeon_surf surf;
	if (tiled) {
		/* the surface as texc's tiled one (main(): RADV's flags for a sampled host-transfer image) with
		 * the swizzle mode forced to the plane's SW_64KB_R_X (videoout.c, the IN_FORMATS modifier);
		 * the mode's address equation does not depend on those flags, which only choose a mode */
		board_info(&info);
		uint64_t max_align = 0;
		addrlib = ac_addrlib_create(&info, &max_align);
		if (!addrlib)
			die(2, "ac_addrlib_create failed");
		memset(&config, 0, sizeof config);
		config.info.width = w;
		config.info.height = h;
		config.info.depth = 1;
		config.info.samples = 1;
		config.info.storage_samples = 1;
		config.info.levels = 1;
		config.info.num_channels = 4;
		config.info.array_size = 1;
		config.blk_w = 1;
		config.blk_h = 1;
		config.bpe = 4;
		config.modifier = DRM_FORMAT_MOD_INVALID;
		config.surf_flags = RADV_SURF_TYPE_2D | (uint64_t)RADEON_SURF_MODE_2D << RADV_SURF_MODE_SHIFT |
				    RADEON_SURF_CONTIGUOUS_DCC_LAYERS | RADEON_SURF_DISABLE_DCC | RADEON_SURF_NO_FMASK |
				    RADEON_SURF_HOST_TRANSFER | RADEON_SURF_NO_HTILE | RADEON_SURF_FORCE_SWIZZLE_MODE;
		config.gfx9.swizzle_mode = (uint8_t)sw_mode;
		memset(&surf, 0, sizeof surf);
		surf.blk_w = 1;
		surf.blk_h = 1;
		surf.bpe = 4;
		surf.flags = config.surf_flags;
		surf.modifier = config.modifier;
		if (ac_compute_surface(addrlib, &info, &config, RADEON_SURF_MODE_2D, &surf))
			die(2, "ac_compute_surface failed for %ux%u", w, h);
		if (surf.u.gfx9.swizzle_mode != sw_mode)
			die(2, "addrlib gave swizzle mode %u, %u asked", surf.u.gfx9.swizzle_mode, sw_mode);
		if (surf.tile_swizzle || surf.u.gfx9.surf_offset)
			die(2, "tile swizzle %u / surface offset: the plane's buffer has 0", surf.tile_swizzle);
		size = surf.surf_size;
	} else {
		size = (uint64_t)pitch * h * 4u;
	}
	if ((uint64_t)n != size)
		die(1, "%s holds %ld bytes; a %ux%u %s surface is %llu", in, n, w, h, layout, (unsigned long long)size);
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++) {
			uint64_t a = tiled ? ac_surface_addr_from_coord(addrlib, &info, &surf, &config.info, 0, x, y, 0, false)
					   : ((uint64_t)y * pitch + x) * 4u;
			if (a + 4 > size)
				die(2, "pixel (%u, %u) at %llu, outside the surface", x, y, (unsigned long long)a);
			uint8_t *o = rgb + ((size_t)y * w + x) * 3u;
			if (ten) {
				uint32_t d = (uint32_t)src[a] | (uint32_t)src[a + 1] << 8 | (uint32_t)src[a + 2] << 16 |
					     (uint32_t)src[a + 3] << 24;
				uint32_t lo = d & 0x3ffu, mid = (d >> 10) & 0x3ffu, hi = (d >> 20) & 0x3ffu;
				o[0] = (uint8_t)(((red0 ? lo : hi) * 255u + 511u) / 1023u);
				o[1] = (uint8_t)((mid * 255u + 511u) / 1023u);
				o[2] = (uint8_t)(((red0 ? hi : lo) * 255u + 511u) / 1023u);
				continue;
			}
			o[0] = src[a + (red0 ? 0 : 2)];
			o[1] = src[a + 1];
			o[2] = src[a + (red0 ? 2 : 0)];
		}
	if (ow) {
		uint8_t *small = box_scale(rgb, w, h, ow, oh, drop_rows);
		write_png(out, small, ow, oh);
		free(small);
		printf("detile   %s %ux%u %s -> %s (box filter to %ux%u%s)\n", in, w, h, tiled ? "tiled" : "linear",
		       out, ow, oh, drop_rows ? ", control: rows dropped" : "");
	} else {
		write_png(out, rgb, w, h);
		printf("detile   %s %ux%u %s -> %s\n", in, w, h, tiled ? "tiled" : "linear", out);
	}
	if (addrlib)
		ac_addrlib_destroy(addrlib);
	free(src);
	free(rgb);
	return 0;
}

/* texc --detile-raw IN W H BPE OUT: a W x H surface of BPE-byte elements in SW_64KB_R_X (a title's
 * texture as a dump holds it, ARIEL_SUBMIT_DUMP_VA), as the board's GPU addresses it (the same
 * surface as detile() with the element size given), written back as linear rows of W * BPE bytes.
 * IN may be longer than the surface (a whole allocation): the rest is not read. */
static int detile_raw(const char *in, unsigned w, unsigned h, unsigned bpe, const char *out)
{
	if (!w || !h || w > 16384 || h > 16384 || (bpe != 1 && bpe != 2 && bpe != 4 && bpe != 8))
		die(1, "size %ux%u, %u bytes per element (1, 2, 4 or 8)", w, h, bpe);
	FILE *f = fopen(in, "rb");
	if (!f)
		die(1, "cannot read %s", in);
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *src = malloc((size_t)n);
	uint8_t *lin = malloc((size_t)w * h * bpe);
	if (!src || !lin || fread(src, 1, (size_t)n, f) != (size_t)n)
		die(1, "cannot read %s", in);
	fclose(f);
	struct radeon_info info;
	board_info(&info);
	uint64_t max_align = 0;
	struct ac_addrlib *addrlib = ac_addrlib_create(&info, &max_align);
	if (!addrlib)
		die(2, "ac_addrlib_create failed");
	struct ac_surf_config config;
	memset(&config, 0, sizeof config);
	config.info.width = w;
	config.info.height = h;
	config.info.depth = 1;
	config.info.samples = 1;
	config.info.storage_samples = 1;
	config.info.levels = 1;
	config.info.num_channels = bpe >= 4 ? 4 : bpe;
	config.info.array_size = 1;
	config.blk_w = 1;
	config.blk_h = 1;
	config.bpe = (uint8_t)bpe;
	config.modifier = DRM_FORMAT_MOD_INVALID;
	config.surf_flags = RADV_SURF_TYPE_2D | (uint64_t)RADEON_SURF_MODE_2D << RADV_SURF_MODE_SHIFT |
			    RADEON_SURF_CONTIGUOUS_DCC_LAYERS | RADEON_SURF_DISABLE_DCC | RADEON_SURF_NO_FMASK |
			    RADEON_SURF_HOST_TRANSFER | RADEON_SURF_NO_HTILE | RADEON_SURF_FORCE_SWIZZLE_MODE;
	config.gfx9.swizzle_mode = ARIEL_SW_64KB_R_X;
	struct radeon_surf surf;
	memset(&surf, 0, sizeof surf);
	surf.blk_w = 1;
	surf.blk_h = 1;
	surf.bpe = bpe;
	surf.flags = config.surf_flags;
	surf.modifier = config.modifier;
	if (ac_compute_surface(addrlib, &info, &config, RADEON_SURF_MODE_2D, &surf))
		die(2, "ac_compute_surface failed for %ux%u", w, h);
	if (surf.u.gfx9.swizzle_mode != ARIEL_SW_64KB_R_X)
		die(2, "addrlib gave swizzle mode %u", surf.u.gfx9.swizzle_mode);
	if ((uint64_t)n < surf.surf_size)
		die(1, "%s holds %ld bytes; the surface is %llu", in, n, (unsigned long long)surf.surf_size);
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++) {
			uint64_t a = ac_surface_addr_from_coord(addrlib, &info, &surf, &config.info, 0, x, y, 0, false);
			memcpy(lin + ((size_t)y * w + x) * bpe, src + a, bpe);
		}
	f = fopen(out, "wb");
	if (!f || fwrite(lin, 1, (size_t)w * h * bpe, f) != (size_t)w * h * bpe || fclose(f))
		die(1, "cannot write %s", out);
	printf("detile-raw %s %ux%u x%u (surface %llu bytes) -> %s\n", in, w, h, bpe,
	       (unsigned long long)surf.surf_size, out);
	ac_addrlib_destroy(addrlib);
	free(src);
	free(lin);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "--depth-layout"))
		return depth_layout();
	if (argc == 7 && !strcmp(argv[1], "--detile-raw"))
		return detile_raw(argv[2], (unsigned)strtoul(argv[3], NULL, 10), (unsigned)strtoul(argv[4], NULL, 10),
				  (unsigned)strtoul(argv[5], NULL, 10), argv[6]);
	/* texc --detile FRAME.bin W H tiled|linear PITCH PIXEL_FORMAT OUT.png [--scale OWxOH]
	 * [--control-sw MODE] [--control-scale rows]: the fields of a frames.txt line (videoout.c), then
	 * the PNG, downscaled by a box filter with --scale */
	if (argc >= 9 && !strcmp(argv[1], "--detile")) {
		static const char use[] = "texc --detile FRAME.bin W H tiled|linear PITCH PIXEL_FORMAT OUT.png "
					  "[--scale OWxOH] [--control-sw MODE] [--control-scale rows]";
		unsigned sw = ARIEL_SW_64KB_R_X, ow = 0, oh = 0;
		int drop_rows = 0;
		for (int i = 9; i < argc; i += 2) {
			if (i + 1 >= argc)
				die(1, "%s", use);
			if (!strcmp(argv[i], "--control-sw"))
				sw = (unsigned)strtoul(argv[i + 1], NULL, 10);
			else if (!strcmp(argv[i], "--scale") && sscanf(argv[i + 1], "%ux%u", &ow, &oh) == 2 && ow && oh)
				;
			else if (!strcmp(argv[i], "--control-scale") && !strcmp(argv[i + 1], "rows"))
				drop_rows = 1;
			else
				die(1, "%s", use);
		}
		if (drop_rows && !ow)
			die(1, "--control-scale rows needs --scale");
		return detile(argv[2], (unsigned)strtoul(argv[3], NULL, 10), (unsigned)strtoul(argv[4], NULL, 10),
			      argv[5], (unsigned)strtoul(argv[6], NULL, 10), strtoull(argv[7], NULL, 0), argv[8], sw, ow, oh,
			      drop_rows);
	}
	const char *fmt_name = NULL, *in_path = NULL, *out_path = NULL, *levels_arg = NULL, *mips = NULL;
	unsigned w = 0, h = 0, control_sw = 0;
	int linear = 0, pattern = 0, print = 0, control_swap = 0;
	for (int i = 1; i < argc; i++) {
		const char *a = argv[i];
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;
#define TAKE()                                                       \
	do {                                                         \
		if (!v)                                              \
			die(1, "%s needs a value", a);               \
		i++;                                                 \
	} while (0)
		if (!strcmp(a, "--format")) { TAKE(); fmt_name = v; }
		else if (!strcmp(a, "--size")) {
			TAKE();
			char tail;
			if (sscanf(v, "%ux%u%c", &w, &h, &tail) != 2)
				die(1, "--size %s: WIDTHxHEIGHT", v);
		} else if (!strcmp(a, "--levels")) { TAKE(); levels_arg = v; }
		else if (!strcmp(a, "--in")) { TAKE(); in_path = v; }
		else if (!strcmp(a, "--out")) { TAKE(); out_path = v; }
		else if (!strcmp(a, "--mips")) { TAKE(); mips = v; }
		else if (!strcmp(a, "--linear")) linear = 1;
		else if (!strcmp(a, "--pattern")) pattern = 1;
		else if (!strcmp(a, "--print")) print = 1;
		else if (!strcmp(a, "--control-swap")) control_swap = 1;
		else if (!strcmp(a, "--control-sw")) {
			TAKE();
			char *end;
			unsigned long m = strtoul(v, &end, 10);
			if (*end || (m != ARIEL_SW_4KB_D_X && m != ARIEL_SW_64KB_D_X && m != ARIEL_SW_64KB_R_X))
				die(1, "--control-sw %s: 22, 26 or 27", v);
			control_sw = (unsigned)m;
		} else
			die(1, "unknown argument %s (texc --format FMT --size WxH [--levels N|full] [--linear] "
			       "(--in FILE [--mips box] | --pattern) [--out FILE.atx] [--print])", a);
#undef TAKE
	}

	/* ---- what is asked: refusals first, each with its reason ---- */
	if (!fmt_name)
		die(1, "--format is required (R8G8B8A8_UNORM, B8G8R8A8_UNORM, R8G8B8A8_SRGB, R8_UNORM, R8G8_UNORM)");
	int fi = -1;
	for (unsigned f = 0; f < sizeof formats / sizeof formats[0]; f++)
		if (!strcmp(fmt_name, formats[f].name))
			fi = (int)f;
	if (fi < 0)
		die(1, "--format %s not supported (R8G8B8A8_UNORM, B8G8R8A8_UNORM, R8G8B8A8_SRGB, R8_UNORM, "
		       "R8G8_UNORM)", fmt_name);
	if (!w || !h || w > 16384 || h > 16384)
		die(1, "--size %ux%u outside 1..16384", w, h);
	const unsigned full = max_levels(w, h);
	unsigned levels = 1;
	if (levels_arg) {
		char *end;
		levels = !strcmp(levels_arg, "full") ? full : (unsigned)strtoul(levels_arg, &end, 10);
		if (strcmp(levels_arg, "full") && *end)
			die(1, "--levels %s: a number or full", levels_arg);
		if (!levels || levels > full)
			die(1, "--levels %u for %ux%u (1..%u)", levels, w, h, full);
	}
	if (pattern == !!in_path)
		die(1, "give exactly one of --in FILE and --pattern");
	if (mips && strcmp(mips, "box"))
		die(1, "--mips %s: only box (a 2x2 box filter)", mips);
	if (mips && !in_path)
		die(1, "--mips box needs --in (the pattern has every level)");
	if (linear && control_sw)
		die(1, "--control-sw is for a tiled chain");
	if (control_swap && w < 2)
		die(1, "--control-swap needs level 0 at least 2 texels wide");
	if (!out_path && !print)
		die(1, "nothing to do: give --out and / or --print");
	const unsigned bpe = formats[fi].bpe;

	/* ---- the source texels, level by level, tightly packed ---- */
	uint8_t *src[ARIEL_TEX_MAX_LEVELS] = { 0 };
	for (unsigned l = 0; l < levels; l++) {
		const size_t n = (size_t)ariel_tex_level_dim(w, l) * ariel_tex_level_dim(h, l) * bpe;
		if (!(src[l] = malloc(n)))
			die(2, "out of memory");
	}
	if (pattern) {
		for (unsigned l = 0; l < levels; l++) {
			const unsigned mw = ariel_tex_level_dim(w, l), mh = ariel_tex_level_dim(h, l);
			for (unsigned y = 0; y < mh; y++)
				for (unsigned x = 0; x < mw; x++)
					for (unsigned c = 0; c < bpe; c++)
						src[l][((size_t)y * mw + x) * bpe + c] = ariel_tex_pattern_byte(l, x, y, c);
		}
	} else {
		FILE *fh = fopen(in_path, "rb");
		if (!fh)
			die(1, "cannot open %s: %s", in_path, strerror(errno));
		const unsigned given = mips ? 1 : levels;
		size_t want = 0;
		for (unsigned l = 0; l < given; l++)
			want += (size_t)ariel_tex_level_dim(w, l) * ariel_tex_level_dim(h, l) * bpe;
		fseek(fh, 0, SEEK_END);
		const long have = ftell(fh);
		fseek(fh, 0, SEEK_SET);
		if (have < 0 || (size_t)have != want)
			die(1, "%s has %ld bytes; %u level(s) of %s %ux%u, tightly packed, are %zu", in_path, have, given,
			    fmt_name, w, h, want);
		for (unsigned l = 0; l < given; l++) {
			const size_t n = (size_t)ariel_tex_level_dim(w, l) * ariel_tex_level_dim(h, l) * bpe;
			if (fread(src[l], 1, n, fh) != n)
				die(1, "cannot read %s", in_path);
		}
		fclose(fh);
		/* --mips box: level l+1 texel (x, y) = the rounded mean of level l's texels (2x, 2y),
		 * (2x+1, 2y), (2x, 2y+1), (2x+1, 2y+1), each coordinate clamped to level l's last texel;
		 * per byte, (sum + 2) / 4. sRGB is filtered in its encoded values. Content, not hardware. */
		for (unsigned l = 1; mips && l < levels; l++) {
			const unsigned pw = ariel_tex_level_dim(w, l - 1), ph = ariel_tex_level_dim(h, l - 1);
			const unsigned mw = ariel_tex_level_dim(w, l), mh = ariel_tex_level_dim(h, l);
			for (unsigned y = 0; y < mh; y++)
				for (unsigned x = 0; x < mw; x++) {
					const unsigned x0 = 2 * x < pw ? 2 * x : pw - 1, x1 = 2 * x + 1 < pw ? 2 * x + 1 : pw - 1;
					const unsigned y0 = 2 * y < ph ? 2 * y : ph - 1, y1 = 2 * y + 1 < ph ? 2 * y + 1 : ph - 1;
					for (unsigned c = 0; c < bpe; c++) {
						const uint8_t *p = src[l - 1];
						unsigned s = p[((size_t)y0 * pw + x0) * bpe + c] + p[((size_t)y0 * pw + x1) * bpe + c] +
							     p[((size_t)y1 * pw + x0) * bpe + c] + p[((size_t)y1 * pw + x1) * bpe + c];
						src[l][((size_t)y * mw + x) * bpe + c] = (uint8_t)((s + 2) / 4);
					}
				}
		}
	}
	if (control_swap)
		for (unsigned c = 0; c < bpe; c++) {
			uint8_t t = src[0][c];
			src[0][c] = src[0][bpe + c];
			src[0][bpe + c] = t;
		}

	/* ---- the surface, as RADV computes it ---- */
	struct radeon_info info;
	board_info(&info);
	uint64_t max_align = 0;
	struct ac_addrlib *addrlib = ac_addrlib_create(&info, &max_align);
	if (!addrlib)
		die(2, "ac_addrlib_create failed");
	if (max_align != 65536)
		die(2, "addrlib max alignment %llu, RADV on the board's device info says 65536",
		    (unsigned long long)max_align);
	const enum radeon_surf_mode mode = linear ? RADEON_SURF_MODE_LINEAR_ALIGNED : RADEON_SURF_MODE_2D;
	struct ac_surf_config config;
	memset(&config, 0, sizeof config);
	config.info.width = w;
	config.info.height = h;
	config.info.depth = 1;
	config.info.samples = 1;
	config.info.storage_samples = 1;
	config.info.levels = (uint8_t)levels;
	config.info.num_channels = (uint8_t)formats[fi].channels;
	config.info.array_size = 1;
	config.blk_w = 1;
	config.blk_h = 1;
	config.bpe = (uint8_t)bpe;
	config.modifier = DRM_FORMAT_MOD_INVALID;
	/* radv_get_surface_flags() for this image: linear = usage SAMPLED, tiled = SAMPLED |
	 * TRANSFER_DST | HOST_TRANSFER (the --tex / --hic references of tools/radv_desc_ref) */
	config.surf_flags = RADV_SURF_TYPE_2D | (uint64_t)mode << RADV_SURF_MODE_SHIFT |
			    RADEON_SURF_CONTIGUOUS_DCC_LAYERS | RADEON_SURF_DISABLE_DCC | RADEON_SURF_NO_FMASK;
	if (!linear)
		config.surf_flags |= RADEON_SURF_HOST_TRANSFER | RADEON_SURF_NO_HTILE;
	if (control_sw) {
		config.surf_flags |= RADEON_SURF_FORCE_SWIZZLE_MODE;
		config.gfx9.swizzle_mode = (uint8_t)control_sw;
	}
	struct radeon_surf surf;
	memset(&surf, 0, sizeof surf);
	surf.blk_w = 1;
	surf.blk_h = 1;
	surf.bpe = bpe;
	surf.flags = config.surf_flags;
	surf.modifier = config.modifier;
	if (ac_compute_surface(addrlib, &info, &config, mode, &surf))
		die(2, "ac_compute_surface failed for %s %ux%u, %u levels", fmt_name, w, h, levels);
	const unsigned sw = surf.u.gfx9.swizzle_mode;
	const uint64_t size = surf.surf_size;
	const uint32_t align = 1u << surf.surf_alignment_log2;
	if (surf.tile_swizzle || surf.u.gfx9.surf_offset)
		die(2, "tile swizzle %u / surface offset %llu: a .atx v1 has 0", surf.tile_swizzle,
		    (unsigned long long)surf.u.gfx9.surf_offset);
	if (!ariel_tex_sw_align(sw))
		die(1, "addrlib chose swizzle mode %u, which the SDK does not accept (0, 22, 26, 27)", sw);
	if (ariel_tex_sw_align(sw) != align && !control_sw)
		die(2, "addrlib alignment %u for mode %u, the SDK's is %u", align, sw, ariel_tex_sw_align(sw));
	if (size % align)
		die(2, "surface size %llu not a multiple of its alignment %u", (unsigned long long)size, align);

	/* ---- every element at its address (the exact path) ---- */
	uint8_t *dst = calloc(1, (size_t)size);
	uint8_t *seen = calloc(1, (size_t)size);
	if (!dst || !seen)
		die(2, "out of memory");
	struct ariel_atx_header hd;
	memset(&hd, 0, sizeof hd);
	for (unsigned l = 0; l < levels; l++) {
		const unsigned mw = ariel_tex_level_dim(w, l), mh = ariel_tex_level_dim(h, l);
		uint64_t lo = UINT64_MAX, hi = 0;
		for (unsigned y = 0; y < mh; y++)
			for (unsigned x = 0; x < mw; x++) {
				const uint64_t a = ac_surface_addr_from_coord(addrlib, &info, &surf, &config.info, l, x, y, 0, false);
				if (a % bpe || a + bpe > size)
					die(2, "addrlib put level %u texel (%u, %u) at %llu, outside the %llu-byte surface", l, x,
					    y, (unsigned long long)a, (unsigned long long)size);
				if (seen[a])
					die(2, "addrlib put level %u texel (%u, %u) at %llu, an address already used", l, x, y,
					    (unsigned long long)a);
				memset(seen + a, 1, bpe);
				memcpy(dst + a, src[l] + ((size_t)y * mw + x) * bpe, bpe);
				lo = a < lo ? a : lo;
				hi = a + bpe > hi ? a + bpe : hi;
			}
		hd.level[l].offset = lo;
		hd.level[l].size = hi - lo;
		if (sw == ARIEL_SW_LINEAR) {
			/* a linear chain (--linear, or addrlib choosing linear: a 1x1 image): addrlib's own layout,
			 * level l at offset[l], rows pitch[l] elements apart; texel
			 * (0, 0) and (0, 1) must sit there */
			hd.level[l].pitch_bytes = surf.u.gfx9.pitch[l] * bpe;
			const uint64_t a0 = ac_surface_addr_from_coord(addrlib, &info, &surf, &config.info, l, 0, 0, 0, false);
			if (a0 != surf.u.gfx9.offset[l] || lo != a0)
				die(2, "linear level %u: texel (0, 0) at %llu, addrlib's level offset %llu", l,
				    (unsigned long long)a0, (unsigned long long)surf.u.gfx9.offset[l]);
			if (mh > 1 && ac_surface_addr_from_coord(addrlib, &info, &surf, &config.info, l, 0, 1, 0, false) !=
					      a0 + hd.level[l].pitch_bytes)
				die(2, "linear level %u: row 1 not one pitch (%u bytes) after row 0", l,
				    hd.level[l].pitch_bytes);
		}
	}
	free(seen);

	/* ---- the .atx ---- */
	hd.magic = ARIEL_ATX_MAGIC;
	hd.version = ARIEL_ATX_VERSION;
	hd.header_bytes = sizeof hd;
	hd.format = formats[fi].ariel;
	hd.width = w;
	hd.height = h;
	hd.levels = levels;
	hd.sw_mode = sw;
	hd.align = align;
	hd.data_offset = ARIEL_ATX_DATA_OFFSET;
	hd.size_bytes = size;
	hd.data_crc32 = ariel_crc32(dst, (size_t)size);
	hd.header_crc32 = ariel_crc32(&hd, sizeof hd - 4);
	const size_t blob_bytes = ARIEL_ATX_DATA_OFFSET + (size_t)size;
	uint8_t *blob = calloc(1, blob_bytes);
	if (!blob)
		die(2, "out of memory");
	memcpy(blob, &hd, sizeof hd);
	memcpy(blob + ARIEL_ATX_DATA_OFFSET, dst, (size_t)size);
	/* the SDK's loader must take what texc writes (a control-sw chain may be in a mode the loader
	 * refuses for its alignment: then it is only printed) */
	struct ariel_image_info ii;
	const void *data;
	char err[256];
	if (!control_sw && ariel_texture_blob_parse(blob, blob_bytes, &ii, &data, err, sizeof err))
		die(2, "the SDK refuses texc's own output: %s", err);
	if (print) {
		printf("atx      %s %ux%u levels=%u sw=%u size=%llu align=%u crc=%08x", fmt_name, w, h, levels, sw,
		       (unsigned long long)size, align, hd.data_crc32);
		for (unsigned l = 0; l < levels; l++)
			printf(" L%u=%llu+%llu/%u", l, (unsigned long long)hd.level[l].offset,
			       (unsigned long long)hd.level[l].size, hd.level[l].pitch_bytes);
		printf("\n");
	}
	if (out_path) {
		if (control_sw || control_swap)
			die(1, "a control is never written to a file");
		FILE *fh = fopen(out_path, "wb");
		if (!fh || fwrite(blob, 1, blob_bytes, fh) != blob_bytes || fclose(fh))
			die(1, "cannot write %s", out_path);
	}
	ac_addrlib_destroy(addrlib);
	return 0;
}
