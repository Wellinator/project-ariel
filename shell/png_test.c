/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, sdk/PROPOSAL-game-library.md step 1 (CPU, no device): the launcher's PNG reader
 * (launcher/png.h) against PNGs this test writes itself with zlib, so every byte is known.
 *
 * Checks: each of the five 8-bit colour types (gray, RGB, palette with tRNS, gray + alpha,
 * RGBA) written with each of the five filters (None, Sub, Up, Average, Paeth; the encoder applies
 * the filter of W3C PNG section 9.2 forward) and with a filter per row cycling through all five,
 * the IDAT stream split over three chunks, decodes to the source pixels; an ancillary chunk is
 * skipped. The area resample (png_resample) against cases worked by hand: 4x4 -> 2x2 (the
 * average of each 2x2 block), 3x1 -> 2x1 (weights 2:1 and 1:2), an alpha-weighted pair, the
 * identity.
 * Controls (each must be refused, the reason printed): one CRC byte flipped, a filter type 5, the
 * zlib stream cut short, an interlaced header, 16-bit channels, an unknown critical chunk, a
 * palette index beyond the palette.
 * Exit 0 = all right and every control seen; 3 otherwise.
 */
#include <stdio.h>
#include <stdlib.h>
#include "launcher/png.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

struct buf { uint8_t *p; size_t n, cap; };

static void put(struct buf *b, const void *d, size_t n)
{
	if (b->n + n > b->cap) {
		b->cap = (b->n + n) * 2;
		b->p = realloc(b->p, b->cap);
	}
	memcpy(b->p + b->n, d, n);
	b->n += n;
}

static void put32(struct buf *b, uint32_t v)
{
	const uint8_t x[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
	put(b, x, 4);
}

static void chunk(struct buf *b, const char *type, const void *d, uint32_t n)
{
	put32(b, n);
	const size_t at = b->n;
	put(b, type, 4);
	if (n)
		put(b, d, n);
	put32(b, (uint32_t)crc32(crc32(0L, Z_NULL, 0), b->p + at, n + 4));
}

static unsigned channels(unsigned ct) { return ct == 0 ? 1 : ct == 2 ? 3 : ct == 3 ? 1 : ct == 4 ? 2 : 4; }

/* The stored samples of a w x h image of colour type ct: a pattern where neighbours differ. */
static void samples(unsigned ct, unsigned w, unsigned h, uint8_t *s)
{
	const unsigned ch = channels(ct);
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++)
			for (unsigned c = 0; c < ch; c++)
				s[(y * w + x) * ch + c] = ct == 3 ? (uint8_t)((x * 3 + y * 5) % 7)
				                        : (uint8_t)(x * 37 + y * 91 + c * 59 + (x * y) % 13);
}

static const uint8_t k_pal[7][3] = { { 0, 0, 0 }, { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 },
                                     { 12, 34, 56 }, { 200, 100, 50 }, { 255, 255, 255 } };
static const uint8_t k_trns[3] = { 0, 128, 255 };     /* entries 0..2; 3..6 stay opaque */

/* The RGBA the decoder must give for the samples. */
static void expect(unsigned ct, unsigned w, unsigned h, const uint8_t *s, uint8_t *out)
{
	const unsigned ch = channels(ct);
	for (unsigned i = 0; i < w * h; i++) {
		const uint8_t *p = s + i * ch;
		uint8_t *o = out + i * 4;
		switch (ct) {
		case 0: o[0] = o[1] = o[2] = p[0]; o[3] = 255; break;
		case 2: o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = 255; break;
		case 3: memcpy(o, k_pal[p[0]], 3); o[3] = p[0] < 3 ? k_trns[p[0]] : 255; break;
		case 4: o[0] = o[1] = o[2] = p[0]; o[3] = p[1]; break;
		default: memcpy(o, p, 4); break;
		}
	}
}

struct opts { int filter; bool interlace, depth16, bad_crc, bad_filter, cut, unknown_critical, bad_index; };

/* filter: 0..4 for every row, -1 cycling through all five by row. */
static struct buf encode(unsigned ct, unsigned w, unsigned h, const uint8_t *s, const struct opts *o)
{
	struct buf b = { 0 };
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
	put(&b, sig, 8);
	uint8_t ihdr[13] = { (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w, (uint8_t)(h >> 24),
	                     (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, o->depth16 ? 16 : 8, (uint8_t)ct, 0, 0,
	                     o->interlace ? 1 : 0 };
	chunk(&b, "IHDR", ihdr, 13);
	chunk(&b, "tEXt", "Comment\0png_test", 16);      /* ancillary: skipped */
	if (ct == 3) {
		chunk(&b, "PLTE", k_pal, o->bad_index ? 3 * 3 : sizeof k_pal);
		chunk(&b, "tRNS", k_trns, 3);
	}
	if (o->unknown_critical)
		chunk(&b, "ABCD", "x", 1);
	/* the filtered scanlines */
	const unsigned ch = channels(ct), stride = w * ch;
	uint8_t *raw = malloc((size_t)h * (stride + 1));
	for (unsigned y = 0; y < h; y++) {
		const int f = o->filter >= 0 ? o->filter : (int)(y % 5);
		uint8_t *r = raw + (size_t)y * (stride + 1);
		r[0] = (uint8_t)(o->bad_filter && y == h / 2 ? 5 : f);
		const uint8_t *cur = s + (size_t)y * stride, *up = y ? s + (size_t)(y - 1) * stride : NULL;
		for (unsigned i = 0; i < stride; i++) {
			const unsigned a = i >= ch ? cur[i - ch] : 0, bb = up ? up[i] : 0, c = up && i >= ch ? up[i - ch] : 0;
			const unsigned pred = f == 0 ? 0 : f == 1 ? a : f == 2 ? bb : f == 3 ? (a + bb) / 2
			                    : png_paeth((int)a, (int)bb, (int)c);
			r[1 + i] = (uint8_t)(cur[i] - pred);
		}
	}
	uLongf zn = compressBound((uLong)h * (stride + 1));
	uint8_t *z = malloc(zn);
	compress2(z, &zn, raw, (uLong)h * (stride + 1), 9);
	if (o->cut)
		zn -= 6;                        /* the stream's end and its Adler-32 gone */
	const uLongf third = zn / 3;
	chunk(&b, "IDAT", z, (uint32_t)third);
	chunk(&b, "IDAT", z + third, (uint32_t)third);
	chunk(&b, "IDAT", z + 2 * third, (uint32_t)(zn - 2 * third));
	chunk(&b, "IEND", NULL, 0);
	if (o->bad_crc)
		b.p[8 + 8 + 13 + 2] ^= 0x01;    /* a byte of IHDR's CRC */
	free(raw);
	free(z);
	return b;
}

static void roundtrip(unsigned ct, int filter)
{
	const unsigned w = 13, h = 11;
	uint8_t *s = malloc(w * h * 4), *want = malloc(w * h * 4);
	samples(ct, w, h, s);
	expect(ct, w, h, s, want);
	const struct opts o = { .filter = filter };
	struct buf b = encode(ct, w, h, s, &o);
	struct png_image im;
	char err[160] = "";
	const int r = png_decode(b.p, b.n, &im, err, sizeof err);
	CHECK(!r && im.w == w && im.h == h && !memcmp(im.rgba, want, w * h * 4),
	      "colour type %u, filter %d: %s", ct, filter, r ? err : "pixels differ");
	if (!r)
		png_free(&im);
	free(b.p);
	free(s);
	free(want);
}

static void control(const char *what, struct opts o, unsigned ct)
{
	const unsigned w = 13, h = 11;
	uint8_t *s = malloc(w * h * 4);
	samples(ct, w, h, s);
	if (o.bad_index)
		for (unsigned i = 0; i < w * h; i++)
			s[i] = (uint8_t)(i % 7);
	struct buf b = encode(ct, w, h, s, &o);
	struct png_image im;
	char err[160] = "";
	const int r = png_decode(b.p, b.n, &im, err, sizeof err);
	CHECK(r, "control %s: NOT refused", what);
	if (r)
		printf("[ok] control %s: refused: %s\n", what, err);
	else
		png_free(&im);
	free(b.p);
	free(s);
}

/* png_test --decode IN.png OUT.rgba: the decoded pixels as raw RGBA, for a comparison with another
 * decoder (the local check of the titles' icons, whose files are private). */
static int decode_file(const char *in, const char *out)
{
	FILE *f = fopen(in, "rb");
	if (!f)
		return 1;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *b = malloc((size_t)n);
	if (!b || fread(b, 1, (size_t)n, f) != (size_t)n)
		return 1;
	fclose(f);
	struct png_image im;
	char err[160];
	if (png_decode(b, (size_t)n, &im, err, sizeof err)) {
		printf("%s: %s\n", in, err);
		return 3;
	}
	f = fopen(out, "wb");
	if (!f || fwrite(im.rgba, 4, (size_t)im.w * im.h, f) != (size_t)im.w * im.h)
		return 1;
	fclose(f);
	printf("%s: %ux%u colour type %u\n", in, im.w, im.h, im.color_type);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 4 && !strcmp(argv[1], "--decode"))
		return decode_file(argv[2], argv[3]);
	static const unsigned cts[5] = { 0, 2, 3, 4, 6 };
	for (unsigned i = 0; i < 5; i++)
		for (int f = -1; f <= 4; f++)
			roundtrip(cts[i], f);
	printf("[%s] %d round trips: 5 colour types x (5 filters + one per row), IDAT over 3 chunks\n",
	       fails ? "FAIL" : "ok", checks);

	/* the resample, by hand */
	{
		uint8_t src[16 * 4], dst[4 * 4];
		for (unsigned i = 0; i < 16; i++) {
			src[i * 4 + 0] = (uint8_t)(i * 10);
			src[i * 4 + 1] = (uint8_t)(255 - i * 10);
			src[i * 4 + 2] = (uint8_t)(i * 3);
			src[i * 4 + 3] = 255;
		}
		png_resample(src, 4, 4, dst, 2, 2);
		/* block (0,0) = pixels 0, 1, 4, 5: R (0 + 10 + 40 + 50) / 4 = 25, G 255 - 25 = 230, B 7.5 -> 8 */
		CHECK(dst[0] == 25 && dst[1] == 230 && dst[2] == 8 && dst[3] == 255, "resample 4x4 -> 2x2 block 0: %u %u %u %u",
		      dst[0], dst[1], dst[2], dst[3]);
		/* block (1,1) = pixels 10, 11, 14, 15: R 125, G 130, B 37.5 -> 38 */
		CHECK(dst[12] == 125 && dst[13] == 130 && dst[14] == 38 && dst[15] == 255,
		      "resample 4x4 -> 2x2 block 3: %u %u %u %u", dst[12], dst[13], dst[14], dst[15]);
	}
	{
		const uint8_t src[3 * 4] = { 0, 0, 0, 255, 90, 90, 90, 255, 255, 255, 255, 255 };
		uint8_t dst[2 * 4];
		png_resample(src, 3, 1, dst, 2, 1);
		/* dst 0 covers 1.5 source pixels: (2 * 0 + 1 * 90) / 3 = 30; dst 1: (1 * 90 + 2 * 255) / 3 = 200 */
		CHECK(dst[0] == 30 && dst[4] == 200 && dst[3] == 255 && dst[7] == 255, "resample 3 -> 2: %u %u", dst[0], dst[4]);
	}
	{
		const uint8_t src[2 * 4] = { 255, 0, 0, 255, 0, 0, 255, 0 };
		uint8_t dst[4];
		png_resample(src, 2, 1, dst, 1, 1);
		/* a transparent pixel adds no colour: red, alpha 127.5 -> 128 */
		CHECK(dst[0] == 255 && dst[1] == 0 && dst[2] == 0 && dst[3] == 128, "resample alpha-weighted: %u %u %u %u",
		      dst[0], dst[1], dst[2], dst[3]);
	}
	{
		uint8_t src[5 * 3 * 4], dst[5 * 3 * 4];
		for (unsigned i = 0; i < sizeof src; i++)
			src[i] = (uint8_t)(i * 7 + 1) | 1;
		png_resample(src, 5, 3, dst, 5, 3);
		CHECK(!memcmp(src, dst, sizeof src), "resample identity");
	}
	printf("[%s] resample: 4x4 -> 2x2, 3x1 -> 2x1, alpha-weighted, identity\n", fails ? "FAIL" : "ok");

	/* object-fit: cover (png_cover; CSS Images 3, 5.5) in the cases whose crop is whole pixels at scale 1, so the
	 * answer is a plain copy: a 384 x 384 picture in the Home's 256 x 384 card loses (384 - 256) / 2 = 64 columns a
	 * side; a 760 x 760 one in the 760 x 384 wide card loses 376 rows, split 50 : 50 (188 above) or, at
	 * object-position 50% 25%, 94 above. The source rectangle of the whole picture is png_resample() pixel for pixel
	 * (512 -> 384, the old covers' case). Control: the 256 x 384 card at object-position 0% (the left edge) must
	 * differ from the centred copy */
	int ctl_cover = 0;
	{
		const unsigned S1 = 384, S2 = 760;
		uint8_t *a = malloc((size_t)S2 * S2 * 4), *d = malloc((size_t)S2 * S2 * 4), *e = malloc((size_t)S2 * S2 * 4);
		if (!a || !d || !e)
			return 1;
		for (unsigned i = 0; i < S2 * S2 * 4; i++)
			a[i] = (uint8_t)(i * 2654435761u >> 13) | ((i & 3) == 3 ? 0x80 : 0);
		png_cover(a, S1, S1, d, 256, 384, 50, 50);
		bool same = true;
		for (unsigned y = 0; y < 384; y++)
			same &= !memcmp(d + (size_t)y * 256 * 4, a + ((size_t)y * S1 + 64) * 4, 256 * 4);
		CHECK(same, "cover 384 x 384 -> 256 x 384: not columns 64 to 319");
		png_cover(a, S1, S1, d, 256, 384, 0, 50);
		bool left = true;
		for (unsigned y = 0; y < 384; y++)
			left &= !memcmp(d + (size_t)y * 256 * 4, a + ((size_t)y * S1 + 64) * 4, 256 * 4);
		ctl_cover = !left;
		png_cover(a, S2, S2, d, 760, 384, 50, 50);
		CHECK(!memcmp(d, a + (size_t)188 * S2 * 4, (size_t)384 * S2 * 4), "cover 760 x 760 -> 760 x 384: not rows 188 to 571");
		png_cover(a, S2, S2, d, 760, 384, 50, 25);
		CHECK(!memcmp(d, a + (size_t)94 * S2 * 4, (size_t)384 * S2 * 4), "cover at 50%% 25%%: not rows 94 to 477");
		png_resample(a, 512, 512, d, 384, 384);
		png_resample_rect(a, 512, 512, e, 384, 384, 0, 512, 1, 0, 512, 1);
		CHECK(!memcmp(d, e, (size_t)384 * 384 * 4), "the whole source rectangle differs from png_resample");
		free(a), free(d), free(e);
	}
	printf("[%s] cover: 384 -> 256 x 384 centred, 760 -> 760 x 384 at 50%% and 25%%, the whole rectangle = resample\n",
	       fails ? "FAIL" : "ok");
	printf("control cover-at-left %s\n", ctl_cover ? "seen" : "NOT SEEN");
	fails += !ctl_cover;

	const int before = fails;
	control("CRC byte flipped", (struct opts){ .filter = 4, .bad_crc = true }, 6);
	control("filter type 5", (struct opts){ .filter = 1, .bad_filter = true }, 2);
	control("zlib stream cut short", (struct opts){ .filter = 2, .cut = true }, 2);
	control("interlaced", (struct opts){ .filter = 0, .interlace = true }, 2);
	control("16-bit channels", (struct opts){ .filter = 0, .depth16 = true }, 2);
	control("unknown critical chunk", (struct opts){ .filter = 0, .unknown_critical = true }, 2);
	control("palette index beyond the palette", (struct opts){ .filter = 0, .bad_index = true }, 3);
	const bool controls_ok = fails == before;
	printf("%s %d checks, %d failed; every control %s\n", fails ? "[FAIL]" : "[ok]", checks, fails,
	       controls_ok ? "seen" : "NOT seen");
	return fails ? 3 : 0;
}
