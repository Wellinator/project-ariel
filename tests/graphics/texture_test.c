// SPDX-License-Identifier: MIT
/*
 * Project Ariel - .atx texture blobs (sdk/include/ariel/texture.h) end to end, CPU only
 * (sdk/PROPOSAL-mips-tiling.md, step 2).
 *
 *   texture_test ATX_DIR desc_ref/radv_desc_tex.txt desc_ref/radv_hic_tex.txt
 *
 * The fixtures in ATX_DIR were written by tools/texc with the known pattern (tools/texc/
 * tex_pattern.h; `make -C tools/texc test` keeps them reproducible). For each:
 *   1. ariel_texture_blob_parse() accepts it;
 *   2. the image info it gives, placed at RADV's address for the same image, gives RADV's
 *      descriptor bit for bit (radv_desc_tex.txt, the `tiled` or `linear` line, the whole chain);
 *   3. its data's CRC-32 is the one of RADV's host image copy of the pattern (radv_hic_tex.txt),
 *      for a tiled chain; except R8G8 in SW_64KB_R_X, where the board showed RADV's host image copy
 *      wrong (tools/texc/README.md; run 20261105-173200-phase3-atxprobe): texc's bytes must still
 *      differ from it, and the second fixture, holding RADV's bytes, equals RADV's CRC;
 *   4. a linear chain: every texel of the pattern sits at the SDK's level offset + y * pitch +
 *      x * bytes per texel (desc.h [M-LIN]).
 * Then every refusal of the parser, each for its reason, on corrupted copies of a fixture (the
 * header CRC re-made so the field itself is what is judged), and the controls: a corrupted header
 * byte without a new CRC, a data byte flipped, the wrong descriptor seen.
 *
 * Exit codes: 0 ok, 1 setup (file), 3 a check failed.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/desc.h"
#include "ariel/shader.h"
#include "ariel/texture.h"
#include "../../tools/texc/tex_pattern.h"

static unsigned g_fail, g_checks;

static void check(bool ok, const char *fmt, ...)
{
	g_checks++;
	if (ok)
		return;
	g_fail++;
	va_list ap;
	va_start(ap, fmt);
	printf("[FAIL] ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
}

static uint8_t *read_all(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *b = sz > 0 ? malloc((size_t)sz) : NULL;
	if (b && fread(b, 1, (size_t)sz, f) != (size_t)sz) {
		free(b);
		b = NULL;
	}
	fclose(f);
	*n = (size_t)sz;
	return b;
}

static const char *fmt_name(uint32_t f)
{
	switch (f) {
	case ARIEL_TEX_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
	case ARIEL_TEX_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
	case ARIEL_TEX_R8G8B8A8_SRGB: return "R8G8B8A8_SRGB";
	case ARIEL_TEX_R8_UNORM: return "R8_UNORM";
	case ARIEL_TEX_R8G8_UNORM: return "R8G8_UNORM";
	default: return "?";
	}
}

static unsigned fmt_bpp(uint32_t f)
{
	return f == ARIEL_TEX_R8_UNORM ? 1 : f == ARIEL_TEX_R8G8_UNORM ? 2 : 4;
}

/* RADV's descriptor and address for (kind, format, w, h, levels), the whole chain */
static bool radv_desc(const char *ref, const char *kind, uint32_t format, uint32_t w, uint32_t h, uint32_t levels,
		      unsigned long long *va, uint32_t dw[8])
{
	FILE *f = fopen(ref, "r");
	if (!f)
		return false;
	char line[2048], k[16], fm[32];
	bool found = false;
	while (!found && fgets(line, sizeof line, f)) {
		unsigned lw, lh, ll, vb, vc;
		unsigned long long lva;
		if (sscanf(line, "tex %15s %31s %ux%u levels=%u view=%u+%u va=0x%llx", k, fm, &lw, &lh, &ll, &vb, &vc, &lva) != 8)
			continue;
		if (strcmp(k, kind) || strcmp(fm, fmt_name(format)) || lw != w || lh != h || ll != levels || vb || vc != levels)
			continue;
		const char *colon = strstr(line, ": ");
		if (colon && sscanf(colon + 2, "%x %x %x %x %x %x %x %x", &dw[0], &dw[1], &dw[2], &dw[3], &dw[4], &dw[5],
				    &dw[6], &dw[7]) == 8) {
			*va = lva;
			found = true;
		}
	}
	fclose(f);
	return found;
}

/* RADV's host-image-copy CRC for the chain; 0 if there is no line */
static bool radv_hic_crc(const char *ref, uint32_t format, uint32_t w, uint32_t h, uint32_t levels, uint32_t *crc)
{
	FILE *f = fopen(ref, "r");
	if (!f)
		return false;
	char line[512], fm[32];
	bool found = false;
	while (!found && fgets(line, sizeof line, f)) {
		unsigned lw, lh, ll, sw;
		unsigned long long size, align;
		if (sscanf(line, "hic %31s %ux%u levels=%u sw=%u size=%llu align=%llu crc=%x", fm, &lw, &lh, &ll, &sw, &size,
			   &align, crc) == 8 &&
		    !strcmp(fm, fmt_name(format)) && lw == w && lh == h && ll == levels)
			found = true;
	}
	fclose(f);
	return found;
}

/* one fixture: checks 1 to 4. open: R8G8 / SW_64KB_R_X, where RADV's host image copy is wrong;
 * radvhic: the fixture that holds RADV's bytes for it */
static void fixture(const char *dir, const char *name, const char *desc_ref, const char *hic_ref, bool open,
		    bool radvhic)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s.atx", dir, name);
	size_t n;
	uint8_t *blob = read_all(path, &n);
	check(blob != NULL, "%s: cannot read", path);
	if (!blob)
		return;
	struct ariel_image_info ii;
	const void *data;
	char err[256] = "";
	check(!ariel_texture_blob_parse(blob, n, &ii, &data, err, sizeof err), "%s: refused: %s", name, err);
	if (err[0]) {
		free(blob);
		return;
	}
	/* 2. RADV's descriptor */
	unsigned long long va;
	uint32_t want[8];
	const char *kind = ii.sw_mode == ARIEL_SW_LINEAR && ii.width > 1 ? "linear" : "tiled";
	if (!radv_desc(desc_ref, kind, ii.format, ii.width, ii.height, ii.levels, &va, want)) {
		check(false, "%s: no `%s` line in %s", name, kind, desc_ref);
	} else {
		struct ariel_image_desc d;
		ii.va = va;
		check(!ariel_desc_image(&d, &ii, err, sizeof err), "%s: descriptor refused: %s", name, err);
		check(!memcmp(d.dw, want, sizeof want),
		      "%s: descriptor %08x %08x %08x %08x %08x %08x, RADV %08x %08x %08x %08x %08x %08x", name, d.dw[0], d.dw[1],
		      d.dw[2], d.dw[3], d.dw[4], d.dw[5], want[0], want[1], want[2], want[3], want[4], want[5]);
		/* control: another mode, the same data, is a different descriptor */
		struct ariel_image_info ci = ii;
		ci.sw_mode = ii.sw_mode == ARIEL_SW_4KB_D_X ? ARIEL_SW_64KB_R_X : ARIEL_SW_4KB_D_X;
		ci.va = (va + 65535) & ~65535ull;
		if (!ci.size_bytes)
			ci.size_bytes = 65536;
		check(!ariel_desc_image(&d, &ci, err, sizeof err) && d.dw[3] != want[3], "%s: control (other mode) not seen",
		      name);
	}
	/* 3. the bytes against RADV's host image copy */
	const uint32_t crc = ariel_crc32(data, (size_t)ii.size_bytes);
	uint32_t hic;
	if (ii.sw_mode != ARIEL_SW_LINEAR || !strcmp(kind, "tiled")) {
		if (!radv_hic_crc(hic_ref, ii.format, ii.width, ii.height, ii.levels, &hic))
			check(false, "%s: no `hic` line in %s", name, hic_ref);
		else if (open)
			check(crc != hic, "%s: texc's bytes now EQUAL RADV's host image copy (the recorded difference is gone)", name);
		else
			check(crc == hic, "%s: data CRC %08x, RADV's host image copy %08x", name, crc, hic);
	}
	(void)radvhic;
	/* 4. a linear chain: the pattern where the SDK says each level lives */
	if (ii.sw_mode == ARIEL_SW_LINEAR) {
		struct ariel_image_desc d;
		ii.va = 1u << 16;
		ariel_desc_image(&d, &ii, err, sizeof err);
		const unsigned bpp = fmt_bpp(ii.format);
		uint64_t bad = 0, texels = 0;
		for (unsigned l = 0; l < ii.levels; l++)
			for (unsigned y = 0; y < ariel_tex_level_dim(ii.height, l); y++)
				for (unsigned x = 0; x < ariel_tex_level_dim(ii.width, l); x++, texels++)
					for (unsigned c = 0; c < bpp; c++)
						bad += ((const uint8_t *)data)[d.level_offset[l] + (uint64_t)y * d.level_pitch_bytes[l] +
									       x * bpp + c] != ariel_tex_pattern_byte(l, x, y, c);
		check(!bad, "%s: %llu bytes of %llu texels not where the SDK's linear layout puts them", name,
		      (unsigned long long)bad, (unsigned long long)texels);
	}
	printf("[atx] %-28s %s %ux%u, %u level(s), SW_MODE %2u, %8llu bytes, data CRC %08x%s\n", name, fmt_name(ii.format),
	       ii.width, ii.height, ii.levels, ii.sw_mode, (unsigned long long)ii.size_bytes, crc,
	       open ? " (texc; RADV's host image copy differs and is wrong on the board)" :
	       radvhic ? " (RADV's host image copy bytes: wrong on the board)" : "");
	free(blob);
}

/* a corrupted copy of blob: edit(), then the header CRC re-made unless keep_crc; must be refused
 * with a reason containing why */
static void refused(const uint8_t *blob, size_t n, size_t cut, void (*edit)(struct ariel_atx_header *, uint8_t *),
		    bool keep_crc, const char *why, const char *what)
{
	uint8_t *b = malloc(n);
	memcpy(b, blob, n);
	struct ariel_atx_header h;
	memcpy(&h, b, sizeof h);
	if (edit)
		edit(&h, b);
	if (!keep_crc)
		h.header_crc32 = ariel_crc32(&h, sizeof h - 4);
	memcpy(b, &h, sizeof h);
	struct ariel_image_info ii;
	const void *data;
	char err[256] = "";
	int rc = ariel_texture_blob_parse(b, n - cut, &ii, &data, err, sizeof err);
	check(rc && strstr(err, why), "refusal (%s): rc %d, reason \"%s\", expected it to say \"%s\"", what, rc, err, why);
	free(b);
}

#define EDIT(nm, body) static void nm(struct ariel_atx_header *h, uint8_t *b) { (void)h; (void)b; body; }
EDIT(e_magic, h->magic ^= 1)
EDIT(e_version, h->version = 2)
EDIT(e_hbytes, h->header_bytes = 436)
EDIT(e_hcrc, h->width ^= 1)
EDIT(e_res0, h->reserved0 = 1)
EDIT(e_res2, h->reserved2 = 1)
EDIT(e_fmt_r32, h->format = ARIEL_TEX_R32_FLOAT)
EDIT(e_fmt_bad, h->format = 9)
EDIT(e_w0, h->width = 0)
EDIT(e_h_big, h->height = 16385)
EDIT(e_lv0, h->levels = 0)
EDIT(e_lv_many, h->levels = 10)
EDIT(e_sw, h->sw_mode = 11)
EDIT(e_align, h->align = 4096)
EDIT(e_tswz, h->tile_swizzle = 1)
EDIT(e_doff, h->data_offset = 256)
EDIT(e_size0, h->size_bytes = 0)
EDIT(e_size_odd, h->size_bytes -= 256)
EDIT(e_size_big, h->size_bytes += 65536)
EDIT(e_beyond, h->level[12].size = 1)
EDIT(e_lres, h->level[1].reserved = 1)
EDIT(e_lrange, h->level[0].offset = h->size_bytes)
EDIT(e_lzero, h->level[2].size = 0)
EDIT(e_tpitch, h->level[0].pitch_bytes = 512)
EDIT(e_data, b[ARIEL_ATX_DATA_OFFSET + 1000] ^= 0x40)
EDIT(e_loff, h->level[6].offset += 256)
EDIT(e_lpitch, h->level[3].pitch_bytes += 256)

int main(int argc, char **argv)
{
	if (argc != 4) {
		printf("usage: %s ATX_DIR radv_desc_tex.txt radv_hic_tex.txt\n", argv[0]);
		return 1;
	}
	const char *dir = argv[1], *desc_ref = argv[2], *hic_ref = argv[3];
	fixture(dir, "rgba8_64x64_7", desc_ref, hic_ref, false, false);
	fixture(dir, "r8_256x256_9", desc_ref, hic_ref, false, false);
	fixture(dir, "r8g8_300x7_4", desc_ref, hic_ref, false, false);
	fixture(dir, "rgba8_1x1_1", desc_ref, hic_ref, false, false);
	fixture(dir, "r8g8_64x64_7_linear", desc_ref, hic_ref, false, false);
	fixture(dir, "r8g8_256x256_1", desc_ref, hic_ref, true, false);
	fixture(dir, "r8g8_256x256_1_radvhic", desc_ref, hic_ref, false, true);
	fixture(dir, "r8g8_250x150_8", desc_ref, hic_ref, false, false);
	fixture(dir, "r8_250x150_8_linear", desc_ref, hic_ref, false, false);

	/* refusals, on r8_256x256_9 (tiled, SW 27, 9 levels) and the linear chain */
	char path[512];
	size_t n, nl;
	snprintf(path, sizeof path, "%s/r8_256x256_9.atx", dir);
	uint8_t *t = read_all(path, &n);
	snprintf(path, sizeof path, "%s/r8g8_64x64_7_linear.atx", dir);
	uint8_t *l = read_all(path, &nl);
	if (!t || !l) {
		printf("[error] fixtures missing in %s\n", dir);
		return 1;
	}
	unsigned before = g_checks;
	struct ariel_image_info ii;
	const void *data;
	char err[256] = "";
	check(ariel_texture_blob_parse(NULL, n, &ii, &data, err, sizeof err) && strstr(err, "NULL"), "refusal (NULL)");
	refused(t, n, n - 100, NULL, true, "too small for an .atx header", "100 bytes");
	refused(t, n, 0, e_magic, false, "bad magic", "magic");
	refused(t, n, 0, e_version, false, "unsupported version", "version 2");
	refused(t, n, 0, e_hbytes, false, "header_bytes 436", "header_bytes");
	refused(t, n, 0, e_hcrc, true, "header CRC-32", "a header byte changed, CRC kept (control)");
	refused(t, n, 0, e_res0, false, "reserved header fields", "reserved0");
	refused(t, n, 0, e_res2, false, "reserved header fields", "reserved2");
	refused(t, n, 0, e_fmt_r32, false, "format 4 not in a .atx", "R32_FLOAT");
	refused(t, n, 0, e_fmt_bad, false, "format 9 not in a .atx", "format 9");
	refused(t, n, 0, e_w0, false, "outside 1..16384", "width 0");
	refused(t, n, 0, e_h_big, false, "outside 1..16384", "height 16385");
	refused(t, n, 0, e_lv0, false, "0 levels", "0 levels");
	refused(t, n, 0, e_lv_many, false, "10 levels for 256x256 (1..9)", "10 levels");
	refused(t, n, 0, e_sw, false, "swizzle mode 11 not supported", "mode 11");
	refused(t, n, 0, e_align, false, "alignment 4096, swizzle mode 27 needs 65536", "alignment");
	refused(t, n, 0, e_tswz, false, "tile swizzle 1", "tile swizzle");
	refused(t, n, 0, e_doff, false, "data_offset 256", "data_offset");
	refused(t, n, 0, e_size0, false, "is 0 or not a multiple", "size 0");
	refused(t, n, 0, e_size_odd, false, "not a multiple of the alignment 65536", "size - 256");
	refused(t, n, 0, e_size_big, false, "runs past the end of the blob", "size + 64 KiB");
	refused(t, n, 1, NULL, true, "runs past the end of the blob", "blob one byte short");
	/* review C6: a blob with the header and part of the gap before the data (432..511 bytes) made
	 * bytes - data_offset wrap; the data CRC then read past the blob (here: past the cut) */
	refused(t, n, n - 480, NULL, true, "runs past the end of the blob", "480 bytes, header only");
	refused(t, n, 0, e_beyond, false, "level 12 beyond the chain's 9", "level 12 set");
	refused(t, n, 0, e_lres, false, "level 1: reserved", "level reserved");
	refused(t, n, 0, e_lrange, false, "level 0: range", "level 0 past the end");
	refused(t, n, 0, e_lzero, false, "level 2: range", "level 2 empty");
	refused(t, n, 0, e_tpitch, false, "a pitch in a tiled chain", "pitch on a tiled level");
	refused(t, n, 0, e_data, true, "data CRC-32", "a data byte flipped (control)");
	refused(l, nl, 0, e_loff, false, "the SDK's layout gives", "linear level 6 moved");
	refused(l, nl, 0, e_lpitch, false, "the SDK's layout gives", "linear level 3 pitch");
	const unsigned refusals = g_checks - before;
	free(t);
	free(l);

	if (g_fail) {
		printf("[texture_test] %u of %u checks failed\n", g_fail, g_checks);
		return 3;
	}
	printf("[ok] texture_test: 9 fixtures parsed, descriptors = RADV's, bytes = RADV's host image copy except "
	       "R8G8 / SW_64KB_R_X (RADV's wrong on the board, still different), the linear chain where the SDK puts it; "
	       "%u refusals each for its reason (controls inside); %u checks\n", refusals, g_checks);
	return 0;
}
