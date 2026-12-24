// SPDX-License-Identifier: MIT
/*
 * Project Ariel - descriptors (sdk/include/ariel/desc.h) against RADV's, CPU only.
 *
 *   desc_test desc_ref/radv_desc.txt [desc_ref/radv_desc_depth.txt [desc_ref/radv_desc_tex.txt]]
 *             [desc_ref/radv_desc_depth_htile.txt desc_ref/depth_layout.txt]
 *
 * tools/radv_desc_ref wrote the exact descriptors RADV builds on the gfx1013 drm-shim
 * (vkGetDescriptorEXT): raw storage / uniform buffers at several sizes, linear 2D sampled images
 * in four formats and four sizes, five samplers. For every line the SDK builds the same
 * descriptor and the dwords must be equal; for images the SDK's row pitch must equal RADV's
 * (VkSubresourceLayout.rowPitch), and the second half of RADV's 64-byte sampled-image slot (the
 * FMASK descriptor, unused with one sample) must be zero.
 * Addresses (sdk/PROPOSAL-canonical-va.md, option A): RADV's VAs on the drm-shim are canonical
 * high ones (sign-extended from bit 47: 0xffff8001_xxxxxxxx); descriptors hold 48 bits. The SDK
 * gets each address as RADV has it (the form a va32 heap hands out) and must give RADV's dwords;
 * the address fields must be the low 48 bits (VA48()). The 48-bit form of such an address (bit 47
 * set, high half 0: what callers passed before the rule) is not a GPU address (the kernel's hole)
 * and must be refused; the same address below the hole (bit 47 clear, where both forms are one)
 * must give RADV's dwords with only the top bit of BASE_ADDRESS_HI clear. Refused, each for the
 * address form: 0x0000_8000_0000_0000, 0xFFFF_0000_0000_0000, 0x0001_0000_0000_0000; control:
 * the same values + 64 KiB sign-extended from bit 47 are accepted, and an unaligned canonical
 * image address is refused for another reason.
 *
 * Controls (each must make the comparison fail): buffer range + 4, image width + 1, B8G8R8A8
 * encoded as R8G8B8A8, sampler with U and V swapped, sampler max_lod + 1/256.
 * Argument checks: refused unaligned image, size 0, unknown format / filter / address mode.
 *
 * With the depth reference (Phase 3 step 4c, tools/radv_desc_ref --depth, RADV_DEBUG=nohiz):
 * ariel_desc_image_from_depth() of an ariel_depth_target at RADV's address and size must equal
 * RADV's sampled-image descriptor of the depth image, and the target's size RADV's image size.
 * Controls: the linear R32_FLOAT descriptor (SW_MODE 0) and the other depth format must differ.
 *
 * Exit codes: 0 ok, 1 setup (file), 3 a check failed.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/desc.h"
#include "ariel/draw.h"

static unsigned g_fail;

static void check(bool ok, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	printf(ok ? "[ok]   " : "[FAIL] ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
	g_fail += !ok;
}

#define VA48(x)         ((x) & 0xFFFFFFFFFFFFull)                               /* the bits a descriptor holds */
#define VA_CANON(x)     ((uint64_t)((int64_t)((uint64_t)(x) << 16) >> 16))      /* sign-extended from bit 47 */
#define VA_LOW(x)       ((x) & 0x7FFFFFFFFFFFull)                               /* the same address below the hole */
#define NOT_CANONICAL   "is not a canonical 48-bit GPU address"

static unsigned read_dw(const char *s, uint32_t *dw, unsigned max)
{
	unsigned n = 0;
	while (*s && n < max) {
		while (*s == ' ' || *s == '[' || *s == ']')
			s++;
		char *e;
		unsigned long v = strtoul(s, &e, 16);
		if (e == s)
			break;
		dw[n++] = (uint32_t)v;
		s = e;
	}
	return n;
}

static int fmt_of(const char *name)
{
	return !strcmp(name, "R8G8B8A8_UNORM") ? ARIEL_TEX_R8G8B8A8_UNORM :
	       !strcmp(name, "B8G8R8A8_UNORM") ? ARIEL_TEX_B8G8R8A8_UNORM :
	       !strcmp(name, "R8G8B8A8_SRGB")  ? ARIEL_TEX_R8G8B8A8_SRGB :
	       !strcmp(name, "R32_SFLOAT")     ? ARIEL_TEX_R32_FLOAT : -1;
}

static int filt_of(const char *s) { return !strcmp(s, "nearest") ? 0 : !strcmp(s, "linear") ? 1 : -1; }
static int addr_of(const char *s)
{
	return !strcmp(s, "repeat") ? ARIEL_ADDRESS_REPEAT : !strcmp(s, "mirror") ? ARIEL_ADDRESS_MIRROR :
	       !strcmp(s, "edge") ? ARIEL_ADDRESS_CLAMP_EDGE : !strcmp(s, "border") ? ARIEL_ADDRESS_CLAMP_BORDER : -1;
}

static void show(const char *what, const uint32_t *radv, const uint32_t *ours, unsigned n)
{
	printf("       %s\n       RADV:", what);
	for (unsigned i = 0; i < n; i++)
		printf(" %08x", radv[i]);
	printf("\n       SDK: ");
	for (unsigned i = 0; i < n; i++)
		printf(" %08x", ours[i]);
	printf("\n");
}

/*
 * Mip chains, tiled images, R8 / R8G8 (sdk/PROPOSAL-mips-tiling.md step 1) against
 * desc_ref/radv_desc_tex.txt (tools/radv_desc_ref --tex, RADV_EXPERIMENTAL=hic):
 *   linear: ariel_desc_image() + ariel_desc_image_set_level_range() for the view = RADV's 8 dwords,
 *           the chain's size = RADV's, each level's offset and row pitch = RADV's
 *           (vkGetImageSubresourceLayout), alignment 256;
 *   tiled:  the same with the SW_MODE RADV chose (read from its word 3: the SDK does not choose a
 *           mode, tools/texc will, checked in step 2) and RADV's size; ariel_tex_sw_align() of the
 *           mode = RADV's alignment;
 *   plain:  the tiled images without the host-transfer usage: RADV's tile swizzle may be in word 0,
 *           in the bits below the mode's alignment; every other bit equal.
 * Controls (each must be seen): LAST_LEVEL one less (levels - 1), MAX_MIP 0, another tiled mode,
 * R8's swizzle as RGBA's, the linear chain with floor level sizes (Vulkan's rounding) instead of
 * addrlib's ceiling. Refusals: a tiled mode without size, an address aligned below the mode's, an
 * unknown mode, more levels than the chain has, a bad level range, a linear size that disagrees.
 */
static int tex_fmt_of(const char *name)
{
	int f = fmt_of(name);
	return f >= 0 ? f : !strcmp(name, "R8_UNORM") ? ARIEL_TEX_R8_UNORM : !strcmp(name, "R8G8_UNORM") ? ARIEL_TEX_R8G8_UNORM : -1;
}

static uint64_t floor_chain_size(uint32_t w, uint32_t h, uint32_t levels, uint32_t bpp)
{
	uint64_t sz = 0;
	for (uint32_t l = 0; l < levels; l++) {
		uint32_t mw = w >> l ? w >> l : 1, mh = h >> l ? h >> l : 1, pa = 256 / bpp;
		sz += (uint64_t)((mw + pa - 1) / pa * pa) * bpp * mh;
	}
	return sz;
}

static void tex_section(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f) {
		perror(path);
		exit(1);
	}
	char line[2048], err[160];
	unsigned n[3] = { 0 }, bad[3] = { 0 }, lines = 0, unparsed = 0, levels_checked = 0, bad_levels = 0;
	unsigned swz_seen = 0, ctl_last = 0, ctl_last_n = 0, ctl_mip = 0, ctl_sw = 0, ctl_sw_n = 0, ctl_r8 = 0, ctl_r8_n = 0;
	unsigned ctl_floor = 0, ctl_floor_n = 0, r8_lines = 0, r8g8_lines = 0, sw_seen[32] = { 0 };
	static const char *kinds[] = { "linear", "tiled", "plain" };
	while (fgets(line, sizeof line, f)) {
		char *colon = strrchr(line, ':');
		if (strncmp(line, "tex ", 4) || !colon)
			continue;
		lines++;
		char kind[16], fmt[32];
		unsigned w, h, levels, vb, vc;
		unsigned long long va, size, align;
		uint32_t ref[32];
		unsigned nd = read_dw(colon + 1, ref, 32);
		int k = -1;
		if (sscanf(line, "tex %15s %31s %ux%u levels=%u view=%u+%u va=0x%llx size=%llu align=%llu", kind, fmt, &w, &h,
			   &levels, &vb, &vc, &va, &size, &align) != 10 || nd < 8) {
			unparsed++;
			continue;
		}
		for (int i = 0; i < 3; i++)
			if (!strcmp(kind, kinds[i]))
				k = i;
		int af = tex_fmt_of(fmt);
		if (k < 0 || af < 0) {
			unparsed++;
			continue;
		}
		r8_lines += af == ARIEL_TEX_R8_UNORM;
		r8g8_lines += af == ARIEL_TEX_R8G8_UNORM;
		const uint32_t sw = k ? (ref[3] >> 20) & 31u : 0;
		sw_seen[sw]++;
		struct ariel_image_info in = { .va = va, .width = w, .height = h, .format = (uint32_t)af, .levels = levels,
					       .sw_mode = sw, .size_bytes = k ? size : 0 };
		struct ariel_image_desc d;
		bool ok = !ariel_desc_image(&d, &in, err, sizeof err);
		if (ok && (vb || vc != levels))
			ok = !ariel_desc_image_set_level_range(&d, vb, vb + vc - 1);
		bool tail_zero = true;
		for (unsigned i = 8; i < nd; i++)
			tail_zero &= !ref[i];
		uint32_t exp0 = ref[0];
		if (k == 2) {   /* RADV's tile swizzle: only below the mode's alignment */
			uint32_t low = (ariel_tex_sw_align(sw) >> 8) - 1;
			swz_seen += (ref[0] & low) != 0;
			exp0 = ref[0] & ~low;
		}
		n[k]++;
		bool same = ok && d.dw[0] == exp0 && !memcmp(d.dw + 1, ref + 1, 28) && tail_zero && d.size_bytes == size &&
			    ariel_tex_sw_align(sw) == align && d.levels == levels;
		if (!same) {
			if (!bad[k]++) {
				printf("       %s", err[0] && !ok ? err : "");
				show(line, ref, d.dw, 8);
			}
		}
		/* linear: each level's offset and pitch (the whole-chain line carries them) */
		if (k == 0 && vb == 0 && vc == levels) {
			const char *p = line;
			for (unsigned l = 0; l < levels; l++) {
				char key[16];
				snprintf(key, sizeof key, " L%u=", l);
				const char *q = strstr(p, key);
				unsigned long long off, pitch;
				if (!q || sscanf(q + strlen(key), "%llu/%llu", &off, &pitch) != 2 || d.level_offset[l] != off ||
				    d.level_pitch_bytes[l] != pitch) {
					if (!bad_levels++)
						printf("       level %u of %s", l, line);
				}
				levels_checked++;
			}
			/* control: Vulkan's floor sizes give another chain where some level's height or width
			 * rounds (1000x600, 300x7); report how many chains it changes */
			if (levels > 1) {
				uint32_t bpp = af == ARIEL_TEX_R8_UNORM ? 1 : af == ARIEL_TEX_R8G8_UNORM ? 2 : 4;
				ctl_floor_n++;
				ctl_floor += floor_chain_size(w, h, levels, bpp) != size;
			}
		}
		if (vb || vc != levels || k == 2)
			continue;
		/* controls on the whole-chain lines */
		struct ariel_image_desc c;
		if (levels > 1) {
			struct ariel_image_info ci = in;
			ci.levels = levels - 1;
			ctl_last_n++;
			ctl_last += !ariel_desc_image(&c, &ci, NULL, 0) && memcmp(c.dw, ref, 32) != 0;
			c = d;
			c.dw[5] &= ~0xF0u;
			ctl_mip += memcmp(c.dw, ref, 32) != 0;
		}
		if (sw == ARIEL_SW_4KB_D_X || sw == ARIEL_SW_64KB_R_X) {
			struct ariel_image_info ci = in;
			/* 27 -> 26 (same alignment); 22 -> linear (a 4 KiB-aligned image cannot take a 64 KB mode) */
			ci.sw_mode = sw == ARIEL_SW_64KB_R_X ? ARIEL_SW_64KB_D_X : ARIEL_SW_LINEAR;
			if (ci.sw_mode == ARIEL_SW_LINEAR)
				ci.size_bytes = 0;
			ctl_sw_n++;
			ctl_sw += !ariel_desc_image(&c, &ci, NULL, 0) && memcmp(c.dw, ref, 32) != 0;
		}
		if (af == ARIEL_TEX_R8_UNORM) {
			c = d;
			c.dw[3] = (c.dw[3] & ~0xFFFu) | (4u | 5u << 3 | 6u << 6 | 7u << 9);    /* (x, y, z, w) */
			ctl_r8_n++;
			ctl_r8 += memcmp(c.dw, ref, 32) != 0;
		}
	}
	fclose(f);
	unsigned total = n[0] + n[1] + n[2];
	check(total == lines && !unparsed && total == 432, "texture reference parsed: %u lines (linear %u, tiled %u, plain %u), "
	      "%u not parsed; 432 expected (6 formats x 10 chains x their views, 3 kinds)", total, n[0], n[1], n[2], unparsed);
	check(r8_lines == 72 && r8g8_lines == 72, "R8_UNORM and R8G8_UNORM lines: %u and %u (72 each)", r8_lines, r8g8_lines);
	printf("       SW_MODE in the tiled / plain lines: 0 x%u, 22 x%u, 26 x%u, 27 x%u\n", sw_seen[0] - n[0], sw_seen[22],
	       sw_seen[26], sw_seen[27]);
	check(sw_seen[22] && sw_seen[27] && sw_seen[0] + sw_seen[22] + sw_seen[26] + sw_seen[27] == total,
	      "every mode RADV chose is one the SDK accepts (0, 22, 26, 27), and both 22 and 27 occur");
	check(n[0] && !bad[0], "linear chains: %u of %u descriptors (views included) = RADV's, size and alignment 256 = RADV's",
	      n[0] - bad[0], n[0]);
	check(levels_checked && !bad_levels, "linear chains: %u of %u level offsets and row pitches = RADV's "
	      "(smallest level first, addrlib's ceiling sizes)", levels_checked - bad_levels, levels_checked);
	check(n[1] && !bad[1], "tiled chains (host-transfer usage, tile swizzle 0): %u of %u descriptors = RADV's, the "
	      "mode's alignment = RADV's", n[1] - bad[1], n[1]);
	check(n[2] && !bad[2], "tiled chains without that usage: %u of %u equal except RADV's tile swizzle below the "
	      "alignment in word 0 (non-zero in %u)", n[2] - bad[2], n[2], swz_seen);
	check(ctl_last_n && ctl_last == ctl_last_n, "control: LAST_LEVEL / MAX_MIP one less (levels - 1) differs in %u of %u",
	      ctl_last, ctl_last_n);
	check(ctl_last_n && ctl_mip == ctl_last_n, "control: MAX_MIP 0 differs in %u of %u", ctl_mip, ctl_last_n);
	check(ctl_sw_n && ctl_sw == ctl_sw_n, "control: the other tiled mode differs in %u of %u", ctl_sw, ctl_sw_n);
	check(ctl_r8_n && ctl_r8 == ctl_r8_n, "control: R8 with RGBA's swizzle differs in %u of %u", ctl_r8, ctl_r8_n);
	check(ctl_floor_n && ctl_floor > 0, "control: floor level sizes (Vulkan's rounding) give another size in %u of %u "
	      "linear chains (the non-power-of-two ones)", ctl_floor, ctl_floor_n);

	/* refusals */
	struct ariel_image_desc d;
	const uint64_t va = 0xffff800100000000ull;
	struct ariel_image_info t = { .va = va, .width = 256, .height = 256, .format = ARIEL_TEX_R8G8B8A8_UNORM, .levels = 9,
				      .sw_mode = ARIEL_SW_64KB_R_X, .size_bytes = 393216 };
	bool base_ok = !ariel_desc_image(&d, &t, NULL, 0);
	struct ariel_image_info r = t;
	r.size_bytes = 0;
	bool r1 = ariel_desc_image(&d, &r, NULL, 0) != 0;
	r = t;
	r.va += 4096;
	bool r2 = ariel_desc_image(&d, &r, NULL, 0) != 0;
	r.sw_mode = ARIEL_SW_4KB_D_X;
	bool a2 = !ariel_desc_image(&d, &r, NULL, 0);           /* the same address is fine for a 4 KB mode */
	r = t;
	r.sw_mode = 11;
	bool r3 = ariel_desc_image(&d, &r, NULL, 0) != 0;
	r = t;
	r.levels = 10;
	bool r4 = ariel_desc_image(&d, &r, NULL, 0) != 0;
	r = t;
	r.sw_mode = 0, r.size_bytes = 360192;
	bool a5 = !ariel_desc_image(&d, &r, NULL, 0);
	r.size_bytes = 360192 + 256;
	bool r5 = ariel_desc_image(&d, &r, NULL, 0) != 0;
	ariel_desc_image(&d, &t, NULL, 0);
	bool r6 = ariel_desc_image_set_level_range(&d, 0, 9) != 0 && ariel_desc_image_set_level_range(&d, 3, 2) != 0 &&
		  !ariel_desc_image_set_level_range(&d, 8, 8);
	check(base_ok && r1 && r2 && a2 && r3 && r4 && a5 && r5 && r6,
	      "refused: tiled without size, a 64 KB mode at a 4 KiB-aligned address (a 4 KB mode there accepted), mode 11, "
	      "10 levels for 256x256, a linear size that disagrees (the right one accepted), level ranges 0..9 and 3..2 "
	      "(8..8 accepted)");
}

static uint32_t fui_t(float v)
{
	uint32_t u;
	memcpy(&u, &v, 4);
	return u;
}

/* sdk/PROPOSAL-htile.md step 1: the depth and HTILE layouts against addrlib (texc --depth-layout),
 * the TC-compatible sampled descriptor against RADV's (radv_desc_ref --depth without nohiz), the HTILE
 * words against Mesa's macros (hand values), the refusals. */
static void htile_section(const char *desc_path, const char *layout_path)
{
	FILE *f = fopen(layout_path, "r");
	if (!f) {
		perror(layout_path);
		g_fail++;
		return;
	}
	char line[1024];
	unsigned nl = 0, bad_l = 0, ctl_blk = 0;
	while (fgets(line, sizeof line, f)) {
		char fmt[32], mode[8];
		unsigned w, h, sw, levels;
		unsigned long long size, align, ht, hta;
		if (sscanf(line, "depth %31s %ux%u %7s sw=%u size=%llu align=%llu htile=%llu htile_align=%llu "
			   "htile_levels=%u", fmt, &w, &h, mode, &sw, &size, &align, &ht, &hta, &levels) != 10)
			continue;
		nl++;
		uint64_t zs, hs, hb;
		uint32_t za, ha;
		const uint32_t zf = !strcmp(fmt, "D16_UNORM") ? ARIEL_DEPTH_D16_UNORM : ARIEL_DEPTH_D32_FLOAT;
		bool ok = !ariel_depth_target_layout(zf, w, h, &zs, &za) && zs == size && za == align && sw == 24 &&
			  !ariel_depth_target_htile_layout(w, h, &hs, &ha, &hb) && hb == ht && ha == hta &&
			  hs == ht + ARIEL_HTILE_SYNC_BYTES && levels == 1;
		if (!ok && !bad_l++)
			printf("[FAIL] %s       ours: size %llu align %u htile %llu align %u\n", line,
			       (unsigned long long)zs, za, (unsigned long long)hb, ha);
		/* control: a 2048x256 meta block of the same 32 KiB would give another size */
		const uint64_t alt = (uint64_t)((w + 2047) / 2048) * ((h + 255) / 256) * 32768u;
		ctl_blk += alt != ht;
	}
	fclose(f);
	check(nl == 40 && !bad_l, "depth / HTILE layout = addrlib's at %u of %u (format, size, mode): the depth size and "
	      "alignment, the HTILE size (1024x512 px per 32 KiB block) and alignment (32 KiB), one HTILE level",
	      nl - bad_l, nl);
	check(ctl_blk > 0, "control: a 2048x256 meta block differs from addrlib at %u of %u", ctl_blk, nl);

	/* the TC-compatible descriptor: RADV's HTILE is right after its depth surface (meta_offset =
	 * surf_size, 64 KiB multiples, so 32 KiB aligned); below 8x8 px RADV has no HTILE */
	if (!(f = fopen(desc_path, "r"))) {
		perror(desc_path);
		g_fail++;
		return;
	}
	unsigned nd = 0, nno = 0, bad_d = 0, ctl_none = 0, ctl_moved = 0, ref_do = 0;
	while (fgets(line, sizeof line, f)) {
		char *colon = strchr(line, ':');
		if (strncmp(line, "depth ", 6) || !colon)
			continue;
		char fmt[32];
		unsigned w, h;
		unsigned long long va, size, align;
		uint32_t ref[32];
		unsigned n = read_dw(colon + 1, ref, 32);
		if (sscanf(line, "depth %31s %ux%u va=0x%llx size=%llu align=%llu", fmt, &w, &h, &va, &size, &align) != 6 ||
		    n < 8)
			continue;
		const uint32_t zf = !strcmp(fmt, "D16_UNORM") ? ARIEL_DEPTH_D16_UNORM : ARIEL_DEPTH_D32_FLOAT;
		uint64_t zs;
		uint32_t za;
		ariel_depth_target_layout(zf, w, h, &zs, &za);
		if (size == zs) {       /* no HTILE in RADV's image */
			nno++;
			continue;
		}
		nd++;
		struct ariel_depth_target_desc zd = { .va = va, .width = w, .height = h, .format = zf,
						      .htile = ARIEL_HTILE_TEXTURE, .htile_va = va + zs, .clear_depth = 1.0f };
		struct ariel_depth_target dt, dt2;
		struct ariel_image_desc d, c;
		char err[160] = "";
		bool ok = !ariel_depth_target_init(&dt, &zd, err, sizeof err) && !ariel_desc_image_from_depth(&d, &dt, err, sizeof err);
		if (!ok || memcmp(d.dw, ref, 32)) {
			if (!bad_d++)
				show(line, ref, d.dw, 8);
		}
		/* controls: the same target without HTILE; the HTILE 32 KiB further; the depth-only mode refused */
		struct ariel_depth_target_desc nd_ = zd;
		nd_.htile = ARIEL_HTILE_NONE;
		ctl_none += !ariel_depth_target_init(&dt2, &nd_, NULL, 0) && !ariel_desc_image_from_depth(&c, &dt2, NULL, 0) &&
			    memcmp(c.dw, ref, 32);
		nd_ = zd;
		nd_.htile_va += ARIEL_HTILE_ALIGN;
		ctl_moved += !ariel_depth_target_init(&dt2, &nd_, NULL, 0) && !ariel_desc_image_from_depth(&c, &dt2, NULL, 0) &&
			     memcmp(c.dw, ref, 32);
		nd_ = zd;
		nd_.htile = ARIEL_HTILE_DEPTH_ONLY;
		ref_do += !ariel_depth_target_init(&dt2, &nd_, NULL, 0) && ariel_desc_image_from_depth(&c, &dt2, NULL, 0) != 0;
	}
	fclose(f);
	check(nd == 4 && nno == 2 && !bad_d, "depth as texture with TC-compatible HTILE: %u of %u descriptors equal to "
	      "RADV's (COMPRESSION_EN, META_PIPE_ALIGNED, META_DATA_ADDRESS); %u reference lines without HTILE (1x1)",
	      nd - bad_d, nd, nno);
	check(nd && ctl_none == nd && ctl_moved == nd, "control: without HTILE the descriptor differs in %u of %u, with "
	      "the HTILE 32 KiB further in %u of %u", ctl_none, nd, ctl_moved, nd);
	check(nd && ref_do == nd, "a DEPTH_ONLY HTILE target is refused as a texture: %u of %u", ref_do, nd);

	/* the HTILE words, by Mesa's macros (ac_descriptors.h) worked by hand */
	static const struct {
		uint32_t mode;
		float clear;
		uint32_t init, cw, zinfo, sinfo;
	} k[] = {
		/* HTILE_ZS_UNCOMPRESSED; HTILE_ZS_CLEAR_REG(1.0) (zbase 0x3FFF, sr0 = sr1 = 3); DB_Z_INFO of
		 * radv_ref/htile_tc (ZRANGE_PRECISION 1: RADV's COND_EXEC write skipped), DB_STENCIL_INFO 0x800 */
		{ ARIEL_HTILE_TEXTURE, 1.0f, 0xFFFFF3FFu, 0xFFFC00F0u, 0xA2800983u, 0x00000800u },
		/* HTILE_ZS_CLEAR_REG(0.0); ZRANGE_PRECISION 0 (RADV's COND_EXEC write executed) */
		{ ARIEL_HTILE_TEXTURE, 0.0f, 0xFFFFF3FFu, 0x000000F0u, 0x22800983u, 0x00000800u },
		/* HTILE_Z_UNCOMPRESSED; HTILE_Z_CLEAR_REG(0.5): minz = maxz = lroundf(8191.5) = 8192;
		 * radv_ref/htile_do: DB_Z_INFO 0xa0000183, DB_STENCIL_INFO TILE_STENCIL_DISABLE */
		{ ARIEL_HTILE_DEPTH_ONLY, 0.5f, 0xFFFC000Fu, 0x80020000u, 0xA0000183u, 0x20000000u },
	};
	unsigned wok = 0;
	for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
		struct ariel_depth_target_desc zd = { .va = 0x100000000ull, .width = 2560, .height = 1080,
						      .format = ARIEL_DEPTH_D32_FLOAT, .htile = k[i].mode,
						      .htile_va = 0x100000000ull + 11796480ull, .clear_depth = k[i].clear };
		struct ariel_depth_target dt;
		char err[160] = "";
		bool ok = !ariel_depth_target_init(&dt, &zd, err, sizeof err) && dt.htile_init_word == k[i].init &&
			  dt.htile_clear_word == k[i].cw && dt.db_z_info == k[i].zinfo && dt.db_stencil_info == k[i].sinfo &&
			  dt.db_render_control == 0x20u && dt.db_htile_surface == 0x00040002u &&
			  dt.htile_bytes == 294912u && dt.db_depth_clear == fui_t(k[i].clear);
		if (!ok)
			printf("[FAIL] HTILE case %u: %s init 0x%08x clear 0x%08x z 0x%08x s 0x%08x\n", i, err,
			       dt.htile_init_word, dt.htile_clear_word, dt.db_z_info, dt.db_stencil_info);
		wok += ok;
	}
	check(wok == 3, "HTILE words and DB fields = Mesa's macros and RADV's registers: %u of 3 (TC 1.0, TC 0.0, "
	      "depth-only 0.5)", wok);

	/* refusals */
	struct ariel_depth_target_desc b = { .va = 0x100000000ull, .width = 64, .height = 64, .format = ARIEL_DEPTH_D32_FLOAT,
					     .htile = ARIEL_HTILE_TEXTURE, .htile_va = 0x100010000ull, .clear_depth = 0.5f };
	struct ariel_depth_target bt;
	bool r1 = ariel_depth_target_init(&bt, &b, NULL, 0) != 0;            /* TC fast clear 0.5 */
	b.clear_depth = 1.0f;
	b.htile_va = 0x100010000ull + 0x4000u;
	bool r2 = ariel_depth_target_init(&bt, &b, NULL, 0) != 0;            /* 16 KiB-aligned HTILE */
	b.htile_va = 0x0000900000000000ull;
	bool r3 = ariel_depth_target_init(&bt, &b, NULL, 0) != 0;            /* not canonical */
	b.htile_va = 0x100010000ull;
	b.htile = 3;
	bool r4 = ariel_depth_target_init(&bt, &b, NULL, 0) != 0;            /* unknown mode */
	b.htile = ARIEL_HTILE_DEPTH_ONLY;
	b.clear_depth = 0.5f;
	bool a1 = !ariel_depth_target_init(&bt, &b, NULL, 0);                /* depth-only 0.5 accepted */
	b.clear_depth = 1.5f;
	bool r5 = ariel_depth_target_init(&bt, &b, NULL, 0) != 0;            /* outside [0, 1] */
	b.htile_va = 0;
	b.clear_depth = 1.0f;
	bool r6 = ariel_depth_target_init(&bt, &b, NULL, 0) != 0;            /* no HTILE address */
	check(r1 && r2 && r3 && r4 && a1 && r5 && r6, "HTILE refused: a TEXTURE fast clear to 0.5, a 16 KiB-aligned or "
	      "non-canonical or zero HTILE address, mode 3, a clear value 1.5 (depth-only 0.5 accepted)");
}

int main(int argc, char **argv)
{
	if (argc == 6) {
		htile_section(argv[4], argv[5]);
		argc = 4;
	}
	if (argc == 4) {
		tex_section(argv[3]);
		argc = 3;
	}
	if (argc != 2 && argc != 3) {
		printf("usage: %s desc_ref/radv_desc.txt [desc_ref/radv_desc_depth.txt [desc_ref/radv_desc_tex.txt]]\n",
		       argv[0]);
		return 1;
	}
	FILE *f = fopen(argv[1], "r");
	if (!f) {
		perror(argv[1]);
		return 1;
	}
	char line[1024];
	unsigned nb = 0, ni = 0, ns = 0, bad_b = 0, bad_i = 0, bad_s = 0, bad_lines = 0;
	unsigned ctl_b = 0, ctl_i = 0, ctl_swap = 0, ctl_s = 0, ctl_lod = 0;
	unsigned n_bgra = 0, n_lod = 0;
	/* address forms: fields = the low 48 bits; the 48-bit form refused (hole) or the same words (below
	 * it); the address below the hole = RADV's words but the top BASE_ADDRESS_HI bit */
	unsigned f48_b = 0, hole_b = 0, same_b = 0, low_b = 0, f48_i = 0, hole_i = 0, same_i = 0, low_i = 0, n_high = 0;
	while (fgets(line, sizeof line, f)) {
		char *colon = strchr(line, ':');
		uint32_t ref[32];
		if (!strncmp(line, "buffer ", 7) && colon) {
			char kind[16];
			unsigned long long va, range;
			if (sscanf(line, "buffer %15s va=0x%llx range=%llu", kind, &va, &range) != 3 ||
			    read_dw(colon + 1, ref, 32) != 4) {
				bad_lines++;
				continue;
			}
			struct ariel_buffer_desc d, c, m;
			int e = ariel_desc_buffer(&d, va, range);       /* RADV's address, unmasked */
			nb++;
			if (e || memcmp(d.dw, ref, 16)) {
				if (!bad_b++)
					show(line, ref, d.dw, 4);
			}
			ariel_desc_buffer(&c, va, range + 4);
			ctl_b += !!memcmp(c.dw, ref, 16);
			/* [M-BUF] WORD0 = the low 32 bits, WORD1 BASE_ADDRESS_HI [15:0] = bits 47..32 */
			f48_b += !e && d.dw[0] == (uint32_t)VA48(va) && (d.dw[1] & 0xFFFFu) == (uint32_t)(VA48(va) >> 32);
			int em = ariel_desc_buffer(&m, VA48(va), range);
			if (VA48(va) == va) {
				same_b += !em && !memcmp(m.dw, d.dw, 16);
			} else {
				n_high++;
				hole_b += em != 0;
				uint32_t want[4] = { ref[0], ref[1] & ~0x8000u, ref[2], ref[3] };
				low_b += !ariel_desc_buffer(&m, VA_LOW(va), range) && !memcmp(m.dw, want, 16);
			}
		} else if (!strncmp(line, "image ", 6) && colon && !strstr(line, "no linear")) {
			char fmt[32];
			unsigned w, h;
			unsigned long long va, off, pitch;
			unsigned n = read_dw(colon + 1, ref, 32);
			if (sscanf(line, "image %31s %ux%u va=0x%llx offset=%llu pitch=%llu", fmt, &w, &h, &va, &off,
				   &pitch) != 6 || n < 8 || fmt_of(fmt) < 0 || off) {
				bad_lines++;
				continue;
			}
			bool tail_zero = true;
			for (unsigned i = 8; i < n; i++)
				tail_zero &= !ref[i];
			struct ariel_image_info in = { .va = va, .width = w, .height = h, .format = (uint32_t)fmt_of(fmt) };
			struct ariel_image_desc d, c, m;
			char err[160] = "";
			int e = ariel_desc_image(&d, &in, err, sizeof err);    /* RADV's address, unmasked */
			ni++;
			if (e || memcmp(d.dw, ref, 32) || d.pitch_bytes != pitch || !tail_zero) {
				if (!bad_i++) {
					show(line, ref, d.dw, 8);
					printf("       pitch SDK %u RADV %llu; tail zero %d; %s\n", d.pitch_bytes, pitch,
					       tail_zero, err);
				}
			}
			/* [M-TEX] WORD0 = bits 39..8, WORD1 BASE_ADDRESS_HI [7:0] = bits 47..40 */
			f48_i += !e && d.dw[0] == (uint32_t)(VA48(va) >> 8) && (d.dw[1] & 0xFFu) == (uint32_t)(VA48(va) >> 40);
			struct ariel_image_info mi = in;
			mi.va = VA48(va);
			char merr[160] = "";
			int em = ariel_desc_image(&m, &mi, merr, sizeof merr);
			if (VA48(va) == va) {
				same_i += !em && !memcmp(m.dw, d.dw, 32);
			} else {
				hole_i += em != 0 && strstr(merr, NOT_CANONICAL) != NULL;
				uint32_t want[8];
				memcpy(want, ref, 32);
				want[1] &= ~0x80u;
				mi.va = VA_LOW(va);
				low_i += !ariel_desc_image(&m, &mi, NULL, 0) && !memcmp(m.dw, want, 32) && m.pitch_bytes == pitch;
			}
			struct ariel_image_info ci = in;
			ci.width = w + 1;
			ariel_desc_image(&c, &ci, NULL, 0);
			ctl_i += !!memcmp(c.dw, ref, 32);
			if (in.format == ARIEL_TEX_B8G8R8A8_UNORM) {
				ci = in;
				ci.format = ARIEL_TEX_R8G8B8A8_UNORM;
				ariel_desc_image(&c, &ci, NULL, 0);
				ctl_swap += !!memcmp(c.dw, ref, 32);
				n_bgra++;
			}
		} else if (!strncmp(line, "sampler ", 8) && colon) {
			char mag[16], min[16], mip[16], u[16], v[16], w[16];
			float maxlod;
			if (sscanf(line, "sampler mag=%15s min=%15s mip=%15s u=%15s v=%15s w=%15s maxlod=%f", mag, min, mip,
				   u, v, w, &maxlod) != 7 || read_dw(colon + 1, ref, 32) != 4 || filt_of(mag) < 0 ||
			    filt_of(min) < 0 || filt_of(mip) < 0 || addr_of(u) < 0 || addr_of(v) < 0 || addr_of(w) < 0) {
				bad_lines++;
				continue;
			}
			struct ariel_sampler_info in = {
				.mag = (uint32_t)filt_of(mag), .min = (uint32_t)filt_of(min), .mip = (uint32_t)filt_of(mip),
				.u = (uint32_t)addr_of(u), .v = (uint32_t)addr_of(v), .w = (uint32_t)addr_of(w),
				.min_lod = 0.0f, .max_lod = maxlod,
			};
			struct ariel_sampler_desc d, c;
			int e = ariel_desc_sampler(&d, &in, NULL, 0);
			ns++;
			if (e || memcmp(d.dw, ref, 16)) {
				if (!bad_s++)
					show(line, ref, d.dw, 4);
			}
			struct ariel_sampler_info ci = in;
			ci.u = in.v;
			ci.v = in.u;
			ariel_desc_sampler(&c, &ci, NULL, 0);
			/* swapping equal modes changes nothing: count only where U != V */
			ctl_s += in.u == in.v || !!memcmp(c.dw, ref, 16);
			if (maxlod < 15.0f) {
				ci = in;
				ci.max_lod = maxlod + 1.0f / 256.0f;
				ariel_desc_sampler(&c, &ci, NULL, 0);
				ctl_lod += !!memcmp(c.dw, ref, 16);
				n_lod++;
			}
		}
	}
	fclose(f);

	check(!bad_lines && nb >= 20 && ni >= 16 && ns >= 5, "reference parsed: %u buffers, %u images, %u samplers "
	      "(%u unreadable lines)", nb, ni, ns, bad_lines);
	check(!bad_b, "buffers: %u of %u equal to RADV's (raw, OOB_SELECT RAW, size aligned to 4)", nb - bad_b, nb);
	check(!bad_i, "images: %u of %u equal to RADV's, row pitch equal, FMASK half zero", ni - bad_i, ni);
	check(!bad_s, "samplers: %u of %u equal to RADV's", ns - bad_s, ns);
	check(ctl_b == nb, "control: buffer range + 4 differs in %u of %u", ctl_b, nb);
	check(ctl_i == ni, "control: image width + 1 differs in %u of %u", ctl_i, ni);
	check(n_bgra && ctl_swap == n_bgra, "control: B8G8R8A8 encoded as R8G8B8A8 differs in %u of %u", ctl_swap, n_bgra);
	check(ctl_s == ns, "control: sampler with U and V swapped differs wherever U != V (%u of %u)", ctl_s, ns);
	check(n_lod && ctl_lod == n_lod, "control: max_lod + 1/256 differs in %u of %u", ctl_lod, n_lod);
	/* the address forms of RADV's addresses (all canonical high on the drm-shim: n_high of them) */
	check(n_high == nb && f48_b == nb && f48_i == ni,
	      "RADV's addresses passed as they are (canonical high, %u of %u buffers): the address fields are the low 48 "
	      "bits in %u of %u buffers, %u of %u images", n_high, nb, f48_b, nb, f48_i, ni);
	check(hole_b + same_b == nb && hole_i + same_i == ni && hole_b == n_high,
	      "the 48-bit form of those addresses (bit 47 set, high half 0: the hole): refused for %u of %u buffers, "
	      "%u of %u images (\"%s\"); the same words where both forms are one: %u, %u", hole_b, nb, hole_i, ni,
	      NOT_CANONICAL, same_b, same_i);
	check(low_b == n_high && low_i + same_i == ni,
	      "the same addresses below the hole (bit 47 clear): RADV's dwords but the top BASE_ADDRESS_HI bit in %u of "
	      "%u buffers, %u of %u images", low_b, n_high, low_i, ni - same_i);
	{
		/* refused for the address form, by every encoder; controls: the same low 48 bits (+ 64 KiB, so
		 * that no value is 0) sign-extended from bit 47 are accepted and encode those 48 bits; an
		 * unaligned canonical image address is refused for another reason */
		static const uint64_t k_bad[3] = { 0x0000800000000000ull, 0xFFFF000000000000ull, 0x0001000000000000ull };
		unsigned r_b = 0, r_v = 0, r_i = 0, r_z = 0, ok_b = 0, ok_v = 0, ok_i = 0, ok_z = 0;
		for (unsigned k = 0; k < 6; k++) {
			const uint64_t va = k_bad[k % 3] + (k < 3 ? 0 : 0x10000u), good = VA_CANON(va + 0x10000u);
			struct ariel_buffer_desc b;
			struct ariel_image_desc im;
			struct ariel_image_info ii = { .va = va, .width = 4, .height = 4, .format = ARIEL_TEX_R8G8B8A8_UNORM };
			struct ariel_depth_target zt = { .va = va, .width = 4, .height = 4, .format = ARIEL_DEPTH_D32_FLOAT,
							 .size_bytes = 65536 };
			char e1[160] = "", e2[160] = "";
			r_b += ariel_desc_buffer(&b, va, 4) != 0;
			r_v += ariel_desc_vertex_buffer(&b, va, 20, 24) != 0;
			r_i += ariel_desc_image(&im, &ii, e1, sizeof e1) != 0 && strstr(e1, NOT_CANONICAL) != NULL;
			r_z += ariel_desc_image_from_depth(&im, &zt, e2, sizeof e2) != 0 && strstr(e2, NOT_CANONICAL) != NULL;
			ii.va = zt.va = good;
			ok_b += !ariel_desc_buffer(&b, good, 4) && b.dw[0] == (uint32_t)VA48(good) &&
				b.dw[1] == (uint32_t)(VA48(good) >> 32);
			ok_v += !ariel_desc_vertex_buffer(&b, good, 20, 24) && b.dw[0] == (uint32_t)VA48(good) &&
				b.dw[1] == ((uint32_t)(VA48(good) >> 32) | 20u << 16);
			ok_i += !ariel_desc_image(&im, &ii, NULL, 0) && im.dw[0] == (uint32_t)(VA48(good) >> 8) &&
				(im.dw[1] & 0xFFu) == (uint32_t)(VA48(good) >> 40);
			ok_z += !ariel_desc_image_from_depth(&im, &zt, NULL, 0) && im.dw[0] == (uint32_t)(VA48(good) >> 8) &&
				(im.dw[1] & 0xFFu) == (uint32_t)(VA48(good) >> 40);
		}
		struct ariel_image_desc im;
		struct ariel_image_info ua = { .va = 0xffff800000010040ull, .width = 4, .height = 4, .format = ARIEL_TEX_R8G8B8A8_UNORM };
		char e3[160] = "";
		bool other = ariel_desc_image(&im, &ua, e3, sizeof e3) != 0 && !strstr(e3, "canonical");
		check(r_b == 6 && r_v == 6 && r_i == 6 && r_z == 6,
		      "refused as not canonical (0x0000800000000000, 0xffff000000000000, 0x0001000000000000, and each + 64 KiB): "
		      "buffer %u, vertex buffer %u, image %u, depth as texture %u of 6 (images: \"address 0x... %s\")", r_b, r_v,
		      r_i, r_z, NOT_CANONICAL);
		check(ok_b == 6 && ok_v == 6 && ok_i == 6 && ok_z == 6 && other,
		      "control: their low 48 bits + 64 KiB sign-extended from bit 47 are accepted and encoded: buffer %u, vertex "
		      "buffer %u, image %u, depth as texture %u of 6; an unaligned canonical image address is refused as \"%s\"",
		      ok_b, ok_v, ok_i, ok_z, e3);
	}

	/* argument checks */
	struct ariel_image_desc di;
	struct ariel_sampler_desc ds;
	struct ariel_buffer_desc db;
	struct ariel_image_info ii = { .va = 0x100000000ull, .width = 4, .height = 4, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	struct ariel_image_info i1 = ii, i2 = ii, i3 = ii;
	i1.va += 64;
	i2.width = 0;
	i3.format = 99;
	struct ariel_sampler_info si = { 0 }, s1 = si, s2 = si;
	s1.mip = 2;
	s2.u = 3;
	check(ariel_desc_image(&di, &i1, NULL, 0) && ariel_desc_image(&di, &i2, NULL, 0) &&
	      ariel_desc_image(&di, &i3, NULL, 0) && ariel_desc_sampler(&ds, &s1, NULL, 0) &&
	      ariel_desc_sampler(&ds, &s2, NULL, 0) && ariel_desc_buffer(&db, 1ull << 48, 4) &&
	      ariel_desc_buffer(&db, 0x1000, 0) && !ariel_desc_image(&di, &ii, NULL, 0),
	      "refused: unaligned image, width 0, format 99, filter 2, address mode 3, 49-bit buffer, empty buffer");

	/* Phase 3 step 5: the vertex buffer V#. RADV writes it into its upload buffer, outside the IB
	 * dump, so it is checked against radv_write_vertex_descriptor() (static input, GFX10), field
	 * by field from gfx10-rsrc.json: WORD1 BASE_ADDRESS_HI [15:0] + STRIDE [29:16], WORD2
	 * NUM_RECORDS, WORD3 DST_SEL XYZW (0xFAC) | FORMAT 32_UINT (20 << 12) | RESOURCE_LEVEL (1 << 24) |
	 * OOB_SELECT [29:28] (1 structured, 3 raw). The cube: 24 vertices of 20 bytes. */
	{
		struct ariel_buffer_desc v, v0, raw;
		const uint64_t va = 0xffff800012345600ull;      /* canonical high: BASE_ADDRESS_HI 0x8000 */
		bool e = !ariel_desc_vertex_buffer(&v, va, 20, 24) && !ariel_desc_vertex_buffer(&v0, va, 0, 480) &&
			 !ariel_desc_buffer(&raw, va, 480);
		check(e && v.dw[0] == 0x12345600u && v.dw[1] == (0x8000u | 20u << 16) && v.dw[2] == 24 &&
		      v.dw[3] == 0x11014FACu,
		      "vertex buffer V#: 0x%08x 0x%08x 0x%08x 0x%08x (base, HI 0x8000 | STRIDE 20, NUM_RECORDS 24 vertices, "
		      "0x11014FAC = RADV's word 3)", v.dw[0], v.dw[1], v.dw[2], v.dw[3]);
		check(e && v0.dw[1] == 0x8000u && v0.dw[2] == 480 && v0.dw[3] == 0x31014FACu,
		      "stride 0: OOB_SELECT RAW, NUM_RECORDS in bytes (480): word 3 0x%08x (RADV: raw when the stride is 0)",
		      v0.dw[3]);
		/* the step 2 raw V# differs only in the fields the vertex buffer sets: STRIDE, NUM_RECORDS
		 * unit, FORMAT (32_FLOAT -> 32_UINT) and OOB_SELECT */
		check(e && raw.dw[0] == v.dw[0] && (raw.dw[1] & 0xFFFFu) == (v.dw[1] & 0xFFFFu) &&
		      (raw.dw[3] & ~(0x7Fu << 12 | 3u << 28)) == (v.dw[3] & ~(0x7Fu << 12 | 3u << 28)),
		      "against ariel_desc_buffer(): the same base and DST_SEL / RESOURCE_LEVEL bits");
		struct ariel_buffer_desc w;
		bool ok16k = !ariel_desc_vertex_buffer(&w, va, 16383, 1) && w.dw[1] >> 16 == 16383;
		check(ok16k && ariel_desc_vertex_buffer(&w, va, 16384, 1) && ariel_desc_vertex_buffer(&w, 1ull << 48, 20, 1) &&
		      ariel_desc_vertex_buffer(&w, va, 20, 0),
		      "vertex buffer refused: stride 16384 (16383 accepted, the 14-bit field), a 49-bit address (not canonical), "
		      "0 records");
		/* control: the check sees another stride and another count */
		struct ariel_buffer_desc c1, c2;
		ariel_desc_vertex_buffer(&c1, va, 24, 24);
		ariel_desc_vertex_buffer(&c2, va, 20, 12);
		check(c1.dw[1] != v.dw[1] && c2.dw[2] != v.dw[2], "control: stride 24 and NUM_RECORDS 12 change word 1 / word 2");
	}

	if (argc == 3) {
		FILE *fz = fopen(argv[2], "r");
		if (!fz) {
			perror(argv[2]);
			return 1;
		}
		unsigned nz = 0, bad_z = 0, ctl_lin = 0, ctl_fmt = 0, zlines = 0, hole_z = 0;
		char err[160] = "";
		while (fgets(line, sizeof line, fz)) {
			char *colon = strchr(line, ':');
			if (strncmp(line, "depth ", 6) || !colon)
				continue;
			zlines++;
			char fmt[32];
			unsigned w, h;
			unsigned long long va, size, align;
			uint32_t ref[32];
			unsigned n = read_dw(colon + 1, ref, 32);
			if (sscanf(line, "depth %31s %ux%u va=0x%llx size=%llu align=%llu", fmt, &w, &h, &va, &size, &align) != 6 ||
			    n < 8)
				continue;
			bool d16 = !strcmp(fmt, "D16_UNORM");
			struct ariel_depth_target dt, dt2;
			/* RADV's address, unmasked: the target takes the canonical form and keeps it (dt.va) */
			struct ariel_depth_target_desc zd = { .va = va, .width = w, .height = h,
							      .format = d16 ? ARIEL_DEPTH_D16_UNORM : ARIEL_DEPTH_D32_FLOAT };
			struct ariel_image_desc d, c;
			bool ok = !ariel_depth_target_init(&dt, &zd, err, sizeof err) && dt.va == va &&
				  !ariel_desc_image_from_depth(&d, &dt, err, sizeof err);
			/* the 48-bit form of a high address: the target is refused (so is the texture of a target
			 * filled by hand with it: the refusals above) */
			struct ariel_depth_target_desc md = zd;
			md.va = VA48(va);
			char merr[160] = "";
			hole_z += VA48(va) != va && ariel_depth_target_init(&dt2, &md, merr, sizeof merr) != 0 &&
				  strstr(merr, NOT_CANONICAL) != NULL;
			bool tail_zero = true;
			for (unsigned i = 8; i < n; i++)
				tail_zero &= !ref[i];
			nz++;
			if (!ok || memcmp(d.dw, ref, 32) || !tail_zero || dt.size_bytes != size || align != ARIEL_DEPTH_ALIGN ||
			    d.size_bytes != size || d.pitch_bytes) {
				if (!bad_z++)
					show(line, ref, d.dw, 8);
			}
			/* controls: the linear R32_FLOAT descriptor at the same address; the other depth format */
			struct ariel_image_info li = { .va = va, .width = w, .height = h, .format = ARIEL_TEX_R32_FLOAT };
			ctl_lin += !ariel_desc_image(&c, &li, NULL, 0) && memcmp(c.dw, ref, 32);
			zd.format = d16 ? ARIEL_DEPTH_D32_FLOAT : ARIEL_DEPTH_D16_UNORM;
			ctl_fmt += !ariel_depth_target_init(&dt2, &zd, NULL, 0) && !ariel_desc_image_from_depth(&c, &dt2, NULL, 0) &&
				   memcmp(c.dw, ref, 32);
		}
		fclose(fz);
		check(nz == 6 && nz == zlines, "depth reference parsed: %u of %u lines (D32 / D16 x 3 sizes)", nz, zlines);
		check(nz && !bad_z, "depth as texture: %u of %u descriptors equal to RADV's (nohiz), size = RADV's image "
		      "size, alignment 64 KiB, FMASK half zero", nz - bad_z, nz);
		check(nz && ctl_lin == nz, "control: the linear R32_FLOAT descriptor (SW_MODE 0) differs in %u of %u", ctl_lin, nz);
		check(nz && ctl_fmt == nz, "control: the other depth format differs in %u of %u", ctl_fmt, nz);
		check(nz && hole_z == nz, "the depth targets are at RADV's addresses as they are (canonical high); the 48-bit "
		      "form of each is refused by the target: %u of %u", hole_z, nz);
		struct ariel_depth_target bt = { .va = 0x100010000ull, .width = 4, .height = 4, .format = 3 };
		struct ariel_image_desc bd;
		bool r1 = ariel_desc_image_from_depth(&bd, &bt, NULL, 0) != 0;
		bt.format = ARIEL_DEPTH_D32_FLOAT;
		bt.va += 0x8000;
		bool r2 = ariel_desc_image_from_depth(&bd, &bt, NULL, 0) != 0;
		check(r1 && r2, "depth as texture refused: unknown format, 32 KiB-aligned address");
	}

	printf(g_fail ? "[FAIL] %u check(s) failed\n" : "[ok] all checks passed\n", g_fail);
	return g_fail ? 3 : 0;
}
