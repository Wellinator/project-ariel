/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's PNG reader (sdk/PROPOSAL-game-library.md, decision 3A): a title's
 * sce_sys/icon0.png to RGBA8 on the CPU, on zlib's inflate and crc32. Header-only: used by the
 * launcher (launcher/covers.h) and shell/png_test.
 *
 * The format (W3C PNG Specification, Third Edition): the 8-byte signature (section 5.2); chunks of
 * length (big-endian) + type + data + CRC-32 over type and data (5.3); IHDR first (11.2.2:
 * width, height, bit depth, colour type, compression 0, filter method 0, interlace); PLTE (11.2.3)
 * and tRNS (11.3.1.1) for a palette; the IDAT chunks' data concatenated is one zlib stream (10);
 * IEND last. Each scanline starts with its filter type (9.2): 0 None, 1 Sub, 2 Up, 3 Average,
 * 4 Paeth, reconstructed from the bytes to the left (bpp bytes back) and above (9.4).
 *
 * Taken: bit depth 8 in colour types 0 (gray), 2 (RGB), 3 (palette), 4 (gray + alpha),
 * 6 (RGBA); interlace 0. Everything else is refused with a reason (16-bit channels, low bit
 * depths, Adam7), as is any CRC mismatch, an unknown critical chunk, a truncated or oversized
 * stream. Ancillary chunks other than tRNS are skipped (gamma, colour profiles: the launcher
 * shows the stored bytes, as the PS5 icons are sRGB already). Size limit 8192 x 8192.
 *
 *   png_decode()      buffer -> struct png_image (RGBA8, malloc'd, rows packed)
 *   png_resample()    an area (box) filter to another size, alpha-weighted, integer and exact:
 *                     destination pixel (x, y) covers source [x*sw/dw, (x+1)*sw/dw) x the same in
 *                     y; each source pixel weighs by its overlapping area. Colour channels are
 *                     averaged weighted by alpha (premultiplied), then divided back.
 */
#ifndef ARIEL_LAUNCHER_PNG_H
#define ARIEL_LAUNCHER_PNG_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define PNG_MAX_DIM 8192u

struct png_image {
	uint32_t w, h;
	uint8_t *rgba;                  /* w * h * 4, malloc'd; png_free() */
	uint8_t color_type;             /* as stored, for the log */
};

static inline uint32_t png_be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static inline int png_fail(char *err, size_t errsz, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(err, errsz, fmt, ap);
	va_end(ap);
	return -1;
}

static inline void png_free(struct png_image *im)
{
	free(im->rgba);
	im->rgba = NULL;
}

static inline unsigned png_paeth(int a, int b, int c)
{
	const int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
	return (unsigned)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

static inline int png_decode(const void *buf, size_t len, struct png_image *im, char *err, size_t errsz)
{
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
	const uint8_t *p = buf;
	memset(im, 0, sizeof(*im));
	if (len < 8 || memcmp(p, sig, 8))
		return png_fail(err, errsz, "not a PNG (signature)");
	size_t off = 8;
	uint32_t w = 0, h = 0;
	unsigned ct = 0, ch = 0;
	bool have_ihdr = false, have_iend = false;
	uint8_t pal[256][4];
	unsigned npal = 0;
	uint8_t *raw = NULL;            /* the inflated scanlines */
	size_t raw_len = 0, raw_have = 0;
	z_stream zs;
	memset(&zs, 0, sizeof zs);
	bool z_open = false, z_end = false;
	int rc = -1;
	for (unsigned i = 0; i < 256; i++)
		pal[i][3] = 255;
	while (!have_iend) {
		if (off + 12 > len) {
			png_fail(err, errsz, "truncated at byte %zu (no IEND)", off);
			goto out;
		}
		const uint32_t n = png_be32(p + off);
		const uint8_t *type = p + off + 4, *data = p + off + 8;
		if (n > 0x7fffffffu || n > len - off - 12) {
			png_fail(err, errsz, "chunk at byte %zu: length %u beyond the file", off, n);
			goto out;
		}
		const uint32_t crc = (uint32_t)crc32(crc32(0L, Z_NULL, 0), type, n + 4);
		if (crc != png_be32(data + n)) {
			png_fail(err, errsz, "chunk %.4s at byte %zu: CRC 0x%08x, stored 0x%08x", (const char *)type, off, crc,
			         png_be32(data + n));
			goto out;
		}
		off += 12 + (size_t)n;
		if (!have_ihdr && memcmp(type, "IHDR", 4)) {
			png_fail(err, errsz, "the first chunk is %.4s, not IHDR", (const char *)type);
			goto out;
		}
		if (!memcmp(type, "IHDR", 4)) {
			if (have_ihdr || n != 13) {
				png_fail(err, errsz, "IHDR repeated or of %u bytes", n);
				goto out;
			}
			w = png_be32(data);
			h = png_be32(data + 4);
			const unsigned depth = data[8];
			ct = data[9];
			if (!w || !h || w > PNG_MAX_DIM || h > PNG_MAX_DIM) {
				png_fail(err, errsz, "%ux%u (1..%u)", w, h, PNG_MAX_DIM);
				goto out;
			}
			if (data[10] || data[11]) {
				png_fail(err, errsz, "compression %u / filter method %u (0 only)", data[10], data[11]);
				goto out;
			}
			if (data[12]) {
				png_fail(err, errsz, "interlaced (Adam7): not taken");
				goto out;
			}
			ch = ct == 0 ? 1 : ct == 2 ? 3 : ct == 3 ? 1 : ct == 4 ? 2 : ct == 6 ? 4 : 0;
			if (!ch || depth != 8) {
				png_fail(err, errsz, "colour type %u, bit depth %u: only 8-bit types 0, 2, 3, 4, 6", ct, depth);
				goto out;
			}
			raw_len = (size_t)h * (1 + (size_t)w * ch);
			raw = malloc(raw_len);
			if (!raw || inflateInit(&zs) != Z_OK) {
				png_fail(err, errsz, "out of memory");
				goto out;
			}
			z_open = true;
			have_ihdr = true;
		} else if (!memcmp(type, "PLTE", 4)) {
			if (n % 3 || n / 3 > 256 || !n || raw_have) {
				png_fail(err, errsz, "PLTE of %u bytes or after IDAT", n);
				goto out;
			}
			npal = n / 3;
			for (unsigned i = 0; i < npal; i++)
				memcpy(pal[i], data + 3 * i, 3);
		} else if (!memcmp(type, "tRNS", 4)) {
			if (ct == 3 && n <= npal)
				for (unsigned i = 0; i < n; i++)
					pal[i][3] = data[i];
			/* tRNS in gray / RGB (one transparent colour) is not used by the icons: skipped */
		} else if (!memcmp(type, "IDAT", 4)) {
			if (z_end) {
				if (n) {
					png_fail(err, errsz, "data after the end of the zlib stream");
					goto out;
				}
				continue;
			}
			zs.next_in = (Bytef *)data;
			zs.avail_in = n;
			while (zs.avail_in) {
				zs.next_out = raw + raw_have;
				zs.avail_out = (uInt)(raw_len - raw_have);
				const int z = inflate(&zs, Z_NO_FLUSH);
				raw_have = raw_len - zs.avail_out;
				if (z == Z_STREAM_END) {
					z_end = true;
					if (zs.avail_in) {
						png_fail(err, errsz, "bytes after the end of the zlib stream");
						goto out;
					}
					break;
				}
				if (z != Z_OK) {
					png_fail(err, errsz, "zlib: %s (%d)", zs.msg ? zs.msg : "error", z);
					goto out;
				}
				if (!zs.avail_out && zs.avail_in) {
					png_fail(err, errsz, "more image data than %ux%u holds", w, h);
					goto out;
				}
			}
		} else if (!memcmp(type, "IEND", 4)) {
			have_iend = true;
		} else if (!(type[0] & 0x20)) {
			png_fail(err, errsz, "unknown critical chunk %.4s", (const char *)type);
			goto out;
		}
	}
	if (!z_end || raw_have != raw_len) {
		png_fail(err, errsz, "image data %zu of %zu bytes%s", raw_have, raw_len, z_end ? "" : " (stream not ended)");
		goto out;
	}
	if (ct == 3 && !npal) {
		png_fail(err, errsz, "a palette image without PLTE");
		goto out;
	}
	/* unfilter in place (bpp = ch at 8 bits), then expand to RGBA */
	const size_t stride = (size_t)w * ch;
	for (uint32_t y = 0; y < h; y++) {
		uint8_t *row = raw + y * (stride + 1);
		const unsigned f = row[0];
		uint8_t *c = row + 1;
		const uint8_t *up = y ? raw + (y - 1) * (stride + 1) + 1 : NULL;
		if (f > 4) {
			png_fail(err, errsz, "row %u: filter type %u (0..4)", y, f);
			goto out;
		}
		for (size_t i = 0; i < stride; i++) {
			const unsigned a = i >= ch ? c[i - ch] : 0, b = up ? up[i] : 0, cc = up && i >= ch ? up[i - ch] : 0;
			const unsigned pred = f == 0 ? 0 : f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2
			                    : png_paeth((int)a, (int)b, (int)cc);
			c[i] = (uint8_t)(c[i] + pred);
		}
	}
	im->rgba = malloc((size_t)w * h * 4);
	if (!im->rgba) {
		png_fail(err, errsz, "out of memory");
		goto out;
	}
	for (uint32_t y = 0; y < h; y++) {
		const uint8_t *s = raw + y * (stride + 1) + 1;
		uint8_t *d = im->rgba + (size_t)y * w * 4;
		for (uint32_t x = 0; x < w; x++, d += 4) {
			switch (ct) {
			case 0: d[0] = d[1] = d[2] = s[x]; d[3] = 255; break;
			case 2: memcpy(d, s + 3 * x, 3); d[3] = 255; break;
			case 3:
				if (s[x] >= npal) {
					png_fail(err, errsz, "pixel (%u, %u): palette index %u of %u", x, y, s[x], npal);
					png_free(im);
					goto out;
				}
				memcpy(d, pal[s[x]], 4);
				break;
			case 4: d[0] = d[1] = d[2] = s[2 * x]; d[3] = s[2 * x + 1]; break;
			default: memcpy(d, s + 4 * x, 4); break;
			}
		}
	}
	im->w = w;
	im->h = h;
	im->color_type = (uint8_t)ct;
	rc = 0;
out:
	if (z_open)
		inflateEnd(&zs);
	free(raw);
	return rc;
}

/* The area filter (see the top). dst: dw * dh * 4 bytes, rows packed. */
static inline void png_resample(const uint8_t *src, unsigned sw, unsigned sh, uint8_t *dst, unsigned dw, unsigned dh)
{
	/* in units where a source pixel is dw (x) / dh (y) long and a destination pixel sw / sh */
	const uint64_t total = (uint64_t)sw * sh;
	for (unsigned y = 0; y < dh; y++) {
		const uint64_t y0 = (uint64_t)y * sh, y1 = y0 + sh;
		for (unsigned x = 0; x < dw; x++) {
			const uint64_t x0 = (uint64_t)x * sw, x1 = x0 + sw;
			/* the colour sums in 128 bits, as png_resample_rect's (a weight here is up to sw * sh: 64 bits
			 * would wrap from a source of about 2.8e14 pixels' area times 255 x 255) */
			uint64_t sa = 0;
			unsigned __int128 sc[3] = { 0, 0, 0 };
			for (uint64_t sy = y0 / dh; sy * dh < y1 && sy < sh; sy++) {
				const uint64_t a0 = sy * dh > y0 ? sy * dh : y0, a1 = (sy + 1) * dh < y1 ? (sy + 1) * dh : y1;
				const uint64_t wy = a1 - a0;
				for (uint64_t sx = x0 / dw; sx * dw < x1 && sx < sw; sx++) {
					const uint64_t b0 = sx * dw > x0 ? sx * dw : x0, b1 = (sx + 1) * dw < x1 ? (sx + 1) * dw : x1;
					const uint64_t wgt = wy * (b1 - b0);
					const uint8_t *s = src + ((size_t)sy * sw + sx) * 4;
					const uint64_t wa = wgt * s[3];
					sa += wa;
					for (unsigned c = 0; c < 3; c++)
						sc[c] += (unsigned __int128)wa * s[c];
				}
			}
			uint8_t *d = dst + ((size_t)y * dw + x) * 4;
			/* sa / total is the alpha (x 255 units), sc[c] / sa the colour */
			for (unsigned c = 0; c < 3; c++)
				d[c] = sa ? (uint8_t)((sc[c] + sa / 2) / sa) : 0;
			d[3] = (uint8_t)((sa + total / 2) / total);
		}
	}
}

/* The area filter from a source rectangle: x in [x0n / xden, (x0n + wn) / xden), y in [y0n / yden, (y0n + hn) /
 * yden) source pixels, onto dw x dh. Destination pixel x covers [x0n + x wn / dw, x0n + (x + 1) wn / dw) / xden;
 * in units of 1 / (xden dw) a source pixel is xden dw long (the same in y), so every edge is an integer. With the
 * whole image (0, sw, 1, 0, sh, 1) it is png_resample(), pixel for pixel. */
static inline void png_resample_rect(const uint8_t *src, unsigned sw, unsigned sh, uint8_t *dst, unsigned dw, unsigned dh,
                                     uint64_t x0n, uint64_t wn, uint64_t xden, uint64_t y0n, uint64_t hn, uint64_t yden)
{
	const uint64_t ux = xden * dw, uy = yden * dh, total = wn * hn;
	for (unsigned y = 0; y < dh; y++) {
		const uint64_t y0 = y0n * dh + (uint64_t)y * hn, y1 = y0 + hn;
		for (unsigned x = 0; x < dw; x++) {
			const uint64_t x0 = x0n * dw + (uint64_t)x * wn, x1 = x0 + wn;
			/* the colour sums in 128 bits: a weight is up to wn * hn (3.2e14 for a 3840 x 2160 pic0 into the
			 * backdrop's 116 % box at 1920 x 1080); times alpha and colour 255 it passes 2^64 above colour ~227,
			 * and in 64 bits the bright channels wrapped (the backdrop's green regions, seen by the author
			 * 2026-11-17). sa, times alpha only, stays below 2^64 for any weight below 7.2e16 */
			uint64_t sa = 0;
			unsigned __int128 sc[3] = { 0, 0, 0 };
			for (uint64_t sy = y0 / uy; sy * uy < y1 && sy < sh; sy++) {
				const uint64_t a0 = sy * uy > y0 ? sy * uy : y0, a1 = (sy + 1) * uy < y1 ? (sy + 1) * uy : y1;
				const uint64_t wy = a1 - a0;
				for (uint64_t sx = x0 / ux; sx * ux < x1 && sx < sw; sx++) {
					const uint64_t b0 = sx * ux > x0 ? sx * ux : x0, b1 = (sx + 1) * ux < x1 ? (sx + 1) * ux : x1;
					const uint64_t wgt = wy * (b1 - b0);
					const uint8_t *s = src + ((size_t)sy * sw + sx) * 4;
					const uint64_t wa = wgt * s[3];
					sa += wa;
					for (unsigned c = 0; c < 3; c++)
						sc[c] += (unsigned __int128)wa * s[c];
				}
			}
			uint8_t *d = dst + ((size_t)y * dw + x) * 4;
			for (unsigned c = 0; c < 3; c++)
				d[c] = sa ? (uint8_t)((sc[c] + sa / 2) / sa) : 0;
			d[3] = (uint8_t)((sa + total / 2) / total);
		}
	}
}

/* CSS's `object-fit: cover` (CSS Images 3, 5.5): the image scaled by max(dw / sw, dh / sh), so it covers the box,
 * and placed by `object-position: px% py%` (the excess on an axis split px : 100 - px; 50 50 the default, centred);
 * what lies outside the box is cut. Each destination pixel is the area filter of the source it covers. */
static inline void png_cover(const uint8_t *src, unsigned sw, unsigned sh, uint8_t *dst, unsigned dw, unsigned dh,
                             unsigned px, unsigned py)
{
	const uint64_t a = (uint64_t)dw * sh, b = (uint64_t)dh * sw;
	if (a >= b)     /* the width decides: the visible height is dh sw / dw, the excess (sh dw - dh sw) / dw */
		png_resample_rect(src, sw, sh, dst, dw, dh, 0, sw, 1, (a - b) * py, b * 100, (uint64_t)dw * 100);
	else            /* the height decides: the visible width is dw sh / dh */
		png_resample_rect(src, sw, sh, dst, dw, dh, (b - a) * px, a * 100, (uint64_t)dh * 100, 0, sh, 1);
}

#endif /* ARIEL_LAUNCHER_PNG_H */
