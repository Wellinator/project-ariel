// SPDX-License-Identifier: MIT
/* Project Ariel - frame_blocks: blocks that flicker in a burst of flipped buffers.
 *
 * A burst is ARIEL_FRAME_DUMP_BURST=N (system/libs/videoout.c): N flipped buffers in a row from one
 * time, frame-<s>s-0.bin ... frame-<s>s-<N-1>.bin, made PNG by frames_png.sh (texc --detile). This
 * reads those PNGs and answers, with numbers only (nobody opens the pictures here), whether a block
 * of the frame goes A -> B -> A over three consecutive flips while the frame around it changes
 * smoothly. A fog or a camera move changes a block from one flip to the next, but not back; a
 * square that flickers does.
 *
 *   frame_blocks DIR [THRESHOLD]
 *
 * For each burst in DIR (each <s> with files frame-<s>s-<k>.png), at blocks of 8x8 and 64x64:
 *   d(i, j) = mean over the block's pixels and the 3 channels of |frame i - frame j| (0..255)
 *   changed = d(k, k+1) >= T                       (T = THRESHOLD, default 16)
 *   flicker = d(k, k+1) >= T, d(k+1, k+2) >= T and d(k, k+2) <= T / 4   (back where it was)
 * Printed: per pair, the share of changed blocks; per block size, the flicker blocks and the
 * regions they make in each middle frame k+1 (4-connected), the 10 largest with their place and
 * size in pixels (a square that flickers is one region; a moving edge makes none).
 * T and T / 4 are a choice, not a derivation: 16 is a step a solid square of another colour
 * passes by far and an 8-bit gradient moving a pixel per flip does not (frame_blocks_check.py).
 * Last, per burst: the solid squares that are there for one flip only (solid_squares below), which
 * count the glitch and not the motion that A -> B -> A also counts.
 *
 * The PNGs are texc's own (texc.c write_png): 8-bit RGB, no interlace; every row filter is read
 * (PNG 1.2 section 6), several IDAT chunks are joined. Anything else is refused. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <zlib.h>

static void die(const char *m, const char *a)
{
	fprintf(stderr, "frame_blocks: %s%s%s\n", m, a ? ": " : "", a ? a : "");
	exit(1);
}

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c)
{
	int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
	return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* an 8-bit RGB PNG to w*h*3 bytes; NULL and a reason on anything else */
static uint8_t *read_png(const char *path, unsigned *w, unsigned *h)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		die("cannot read", path);
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *b = malloc((size_t)n);
	if (!b || fread(b, 1, (size_t)n, f) != (size_t)n)
		die("cannot read", path);
	fclose(f);
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	if (n < 8 + 25 || memcmp(b, sig, 8))
		die("not a PNG", path);
	uint8_t *z = NULL;
	size_t zn = 0;
	*w = *h = 0;
	for (long o = 8; o + 12 <= n;) {
		uint32_t len = be32(b + o);
		if (o + 12 + (long)len > n)
			die("a chunk runs past the end", path);
		const uint8_t *t = b + o + 4, *d = b + o + 8;
		if (!memcmp(t, "IHDR", 4)) {
			if (len != 13 || d[8] != 8 || d[9] != 2 || d[12] != 0)
				die("not 8-bit RGB without interlace (texc's PNG)", path);
			*w = be32(d);
			*h = be32(d + 4);
		} else if (!memcmp(t, "IDAT", 4)) {
			z = realloc(z, zn + len);
			if (!z)
				die("out of memory", NULL);
			memcpy(z + zn, d, len);
			zn += len;
		} else if (!memcmp(t, "IEND", 4)) {
			break;
		}
		o += 12 + (long)len;
	}
	free(b);
	if (!*w || !*h || !z)
		die("no IHDR or IDAT", path);
	const size_t row = (size_t)*w * 3u + 1u;
	uLongf rn = (uLongf)(row * *h);
	uint8_t *raw = malloc(rn), *rgb = malloc((size_t)*w * *h * 3u);
	if (!raw || !rgb)
		die("out of memory", NULL);
	if (uncompress(raw, &rn, z, (uLong)zn) != Z_OK || rn != row * *h)
		die("the image data does not inflate to w x h", path);
	free(z);
	const size_t s = (size_t)*w * 3u;
	for (unsigned y = 0; y < *h; y++) {
		const uint8_t ft = raw[y * row], *in = raw + y * row + 1;
		uint8_t *out = rgb + y * s, *up = y ? out - s : NULL;
		if (ft > 4)
			die("a row filter above 4", path);
		for (size_t x = 0; x < s; x++) {
			int a = x >= 3 ? out[x - 3] : 0, u = up ? up[x] : 0, c = x >= 3 && up ? up[x - 3] : 0;
			int p = ft == 0 ? 0 : ft == 1 ? a : ft == 2 ? u : ft == 3 ? (a + u) / 2 : paeth(a, u, c);
			out[x] = (uint8_t)(in[x] + p);
		}
	}
	free(raw);
	return rgb;
}

/* d(i, j) of every block: mean |a - b| over its pixels and channels */
static void block_diff(const uint8_t *a, const uint8_t *b, unsigned w, unsigned h, unsigned bs, float *d)
{
	unsigned bw = (w + bs - 1) / bs, bh = (h + bs - 1) / bs;
	for (unsigned by = 0; by < bh; by++)
		for (unsigned bx = 0; bx < bw; bx++) {
			uint64_t sum = 0, cnt = 0;
			for (unsigned y = by * bs; y < (by + 1) * bs && y < h; y++) {
				const uint8_t *pa = a + ((size_t)y * w + bx * bs) * 3u, *pb = b + ((size_t)y * w + bx * bs) * 3u;
				unsigned xn = (bx + 1) * bs <= w ? bs : w - bx * bs;
				for (unsigned x = 0; x < xn * 3u; x++)
					sum += (uint64_t)abs((int)pa[x] - (int)pb[x]);
				cnt += xn * 3u;
			}
			d[by * bw + bx] = (float)sum / (float)cnt;
		}
}

struct hit { float d; unsigned x, y, w, h, blocks, k; };

/* the largest regions first, then the strongest */
static int hit_cmp(const void *a, const void *b)
{
	const struct hit *p = a, *q = b;
	if (p->blocks != q->blocks)
		return p->blocks < q->blocks ? 1 : -1;
	return p->d < q->d ? 1 : p->d > q->d ? -1 : 0;
}

/* Solid squares that come for one flip (the glitch the author saw in title B: solid squares of one
 * colour, there in frame k and gone in k-1 and k+1). At 8x8 blocks: a block is solid in a frame
 * when every channel spans at most SOLID_SPREAD over its 64 pixels; it is transient in frame k when
 * it is solid there and d(k-1, k) >= T and d(k, k+1) >= T (absent on both sides). Transient blocks
 * of frame k join into 4-connected regions of one colour (each block's mean within SOLID_SPREAD of
 * the first one's, per channel). A moving edge or a smooth fog is not solid at 8x8 or not gone on
 * both sides; a textured block that flickers is not solid. SOLID_SPREAD 6 is a choice from the
 * squares measured by hand (one colour +-3; TODO/part3-title-h-runs.md, the author's play of title B), not a
 * derivation, and so is SQUARE_MIN. */
#define SOLID_SPREAD 6
#define SQUARE_MIN 32 /* a region counted as a square: both sides at least this many px */

/* per 8x8 block of one frame: the mean colour and whether it is solid */
static void block_solid(const uint8_t *f, unsigned w, unsigned h, float *mean, uint8_t *solid)
{
	unsigned bw = w / 8, bh = h / 8; /* whole blocks only */
	for (unsigned by = 0; by < bh; by++)
		for (unsigned bx = 0; bx < bw; bx++) {
			int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 };
			unsigned sum[3] = { 0, 0, 0 };
			for (unsigned y = by * 8; y < by * 8 + 8; y++) {
				const uint8_t *p = f + ((size_t)y * w + bx * 8) * 3u;
				for (unsigned x = 0; x < 8; x++)
					for (int c = 0; c < 3; c++) {
						int v = p[x * 3 + c];
						lo[c] = v < lo[c] ? v : lo[c];
						hi[c] = v > hi[c] ? v : hi[c];
						sum[c] += (unsigned)v;
					}
			}
			size_t i = (size_t)by * bw + bx;
			for (int c = 0; c < 3; c++)
				mean[i * 3 + c] = (float)sum[c] / 64.0f;
			solid[i] = hi[0] - lo[0] <= SOLID_SPREAD && hi[1] - lo[1] <= SOLID_SPREAD &&
				   hi[2] - lo[2] <= SOLID_SPREAD;
		}
}

static int near_colour(const float *a, const float *b)
{
	for (int c = 0; c < 3; c++)
		if (a[c] - b[c] > SOLID_SPREAD || b[c] - a[c] > SOLID_SPREAD)
			return 0;
	return 1;
}

struct sq { unsigned k, x, y, w, h, blocks; int r, g, b; };

static int sq_cmp(const void *a, const void *b)
{
	const struct sq *p = a, *q = b;
	return p->blocks < q->blocks ? 1 : p->blocks > q->blocks ? -1 : 0;
}

static void solid_squares(uint8_t **fr, unsigned n, unsigned w, unsigned h, float t)
{
	unsigned bw = w / 8, bh = h / 8, nb = bw * bh, fbw = (w + 7) / 8;
	float *mean = malloc(sizeof(float) * 3 * nb), *dp = malloc(sizeof(float) * fbw * ((h + 7) / 8)),
	      *dn = malloc(sizeof(float) * fbw * ((h + 7) / 8));
	uint8_t *solid = malloc(nb), *on = malloc(nb);
	unsigned *stack = malloc(sizeof(unsigned) * nb), cap = 256, nsq = 0, trans = 0;
	struct sq *sq = malloc(sizeof *sq * cap);
	if (!mean || !dp || !dn || !solid || !on || !stack || !sq)
		die("out of memory", NULL);
	for (unsigned k = 1; k + 1 < n; k++) {
		block_solid(fr[k], w, h, mean, solid);
		block_diff(fr[k - 1], fr[k], w, h, 8, dp); /* indexed by the full-width grid fbw */
		block_diff(fr[k], fr[k + 1], w, h, 8, dn);
		for (unsigned by = 0; by < bh; by++)
			for (unsigned bx = 0; bx < bw; bx++) {
				unsigned i = by * bw + bx, j = by * fbw + bx;
				on[i] = solid[i] && dp[j] >= t && dn[j] >= t;
				trans += on[i];
			}
		for (unsigned i = 0; i < nb; i++) {
			if (!on[i])
				continue;
			const float *seed = mean + (size_t)i * 3;
			unsigned sp = 0, blocks = 0, x0 = bw, y0 = bh, x1 = 0, y1 = 0;
			double cs[3] = { 0, 0, 0 };
			stack[sp++] = i;
			on[i] = 0;
			while (sp) {
				unsigned j = stack[--sp], x = j % bw, y = j / bw;
				blocks++;
				for (int c = 0; c < 3; c++)
					cs[c] += mean[(size_t)j * 3 + c];
				x0 = x < x0 ? x : x0;
				y0 = y < y0 ? y : y0;
				x1 = x > x1 ? x : x1;
				y1 = y > y1 ? y : y1;
				unsigned nbr[4] = { x ? j - 1 : j, x + 1 < bw ? j + 1 : j, y ? j - bw : j,
						    y + 1 < bh ? j + bw : j };
				for (int q = 0; q < 4; q++)
					if (on[nbr[q]] && near_colour(seed, mean + (size_t)nbr[q] * 3)) {
						on[nbr[q]] = 0;
						stack[sp++] = nbr[q];
					}
			}
			if (nsq == cap) {
				cap *= 2;
				sq = realloc(sq, sizeof *sq * cap);
				if (!sq)
					die("out of memory", NULL);
			}
			sq[nsq++] = (struct sq){ k, x0 * 8, y0 * 8, (x1 - x0 + 1) * 8, (y1 - y0 + 1) * 8, blocks,
						 (int)(cs[0] / blocks + 0.5), (int)(cs[1] / blocks + 0.5),
						 (int)(cs[2] / blocks + 0.5) };
		}
	}
	qsort(sq, nsq, sizeof *sq, sq_cmp);
	unsigned big = 0;
	for (unsigned i = 0; i < nsq; i++)
		big += sq[i].w >= SQUARE_MIN && sq[i].h >= SQUARE_MIN;
	printf("  solid 8x8 for one flip (spread <= %d, d >= T to both sides): blocks %u, regions %u, "
	       "squares >= %u px %u\n", SOLID_SPREAD, trans, nsq, SQUARE_MIN, big);
	for (unsigned k = 1; k + 1 < n; k++) {
		unsigned c = 0;
		for (unsigned i = 0; i < nsq; i++)
			c += sq[i].k == k && sq[i].w >= SQUARE_MIN && sq[i].h >= SQUARE_MIN;
		printf("%s %u", k == 1 ? "    squares per middle frame:" : "", c);
	}
	printf("\n");
	for (unsigned i = 0, shown = 0; i < nsq && shown < 10; i++) {
		if (sq[i].w < SQUARE_MIN || sq[i].h < SQUARE_MIN)
			continue;
		shown++;
		printf("    frame %u: square %ux%u px at x %u y %u, %u block(s), colour %d %d %d\n", sq[i].k, sq[i].w,
		       sq[i].h, sq[i].x, sq[i].y, sq[i].blocks, sq[i].r, sq[i].g, sq[i].b);
	}
	free(sq);
	free(stack);
	free(on);
	free(solid);
	free(dn);
	free(dp);
	free(mean);
}

static void burst(const char *dir, unsigned sec, unsigned n, float t)
{
	uint8_t **fr = calloc(n, sizeof *fr);
	unsigned w = 0, h = 0;
	for (unsigned k = 0; k < n; k++) {
		char p[4096];
		snprintf(p, sizeof p, "%s/frame-%03us-%u.png", dir, sec, k);
		unsigned fw, fh;
		fr[k] = read_png(p, &fw, &fh);
		if (k && (fw != w || fh != h))
			die("the frames of a burst differ in size", p);
		w = fw;
		h = fh;
	}
	printf("burst at %u s: %u frames, %ux%u, T %.1f\n", sec, n, w, h, t);
	static const unsigned sizes[2] = { 8, 64 };
	for (int si = 0; si < 2; si++) {
		unsigned bs = sizes[si], bw = (w + bs - 1) / bs, bh = (h + bs - 1) / bs, nb = bw * bh;
		float *d1 = malloc(sizeof(float) * nb * (n - 1)), *d2 = malloc(sizeof(float) * nb * (n > 2 ? n - 2 : 1));
		for (unsigned k = 0; k + 1 < n; k++)
			block_diff(fr[k], fr[k + 1], w, h, bs, d1 + (size_t)k * nb);
		for (unsigned k = 0; k + 2 < n; k++)
			block_diff(fr[k], fr[k + 2], w, h, bs, d2 + (size_t)k * nb);
		printf("  %ux%u blocks (%u): changed per pair %%:", bs, bs, nb);
		for (unsigned k = 0; k + 1 < n; k++) {
			unsigned c = 0;
			for (unsigned i = 0; i < nb; i++)
				c += d1[(size_t)k * nb + i] >= t;
			printf(" %.2f", 100.0 * c / nb);
		}
		printf("\n");
		/* the flicker blocks of each middle frame k+1, joined into 4-connected regions */
		unsigned flick = 0, regions = 0, cap = 1024;
		struct hit *hits = malloc(sizeof *hits * cap);
		uint8_t *on = malloc(nb);
		unsigned *stack = malloc(sizeof(unsigned) * nb);
		if (!hits || !on || !stack)
			die("out of memory", NULL);
		for (unsigned k = 0; k + 2 < n; k++) {
			const float *a = d1 + (size_t)k * nb, *b = d1 + (size_t)(k + 1) * nb, *c = d2 + (size_t)k * nb;
			for (unsigned i = 0; i < nb; i++) {
				on[i] = a[i] >= t && b[i] >= t && c[i] <= t / 4.0f;
				flick += on[i];
			}
			for (unsigned i = 0; i < nb; i++) {
				if (!on[i])
					continue;
				unsigned sp = 0, blocks = 0, x0 = bw, y0 = bh, x1 = 0, y1 = 0;
				float dmax = 0;
				stack[sp++] = i;
				on[i] = 0;
				while (sp) {
					unsigned j = stack[--sp], x = j % bw, y = j / bw;
					float dj = a[j] < b[j] ? a[j] : b[j];
					blocks++;
					dmax = dj > dmax ? dj : dmax;
					x0 = x < x0 ? x : x0;
					y0 = y < y0 ? y : y0;
					x1 = x > x1 ? x : x1;
					y1 = y > y1 ? y : y1;
					unsigned nbr[4] = { x ? j - 1 : j, x + 1 < bw ? j + 1 : j, y ? j - bw : j,
							    y + 1 < bh ? j + bw : j };
					for (int q = 0; q < 4; q++)
						if (on[nbr[q]]) {
							on[nbr[q]] = 0;
							stack[sp++] = nbr[q];
						}
				}
				if (regions == cap) {
					cap *= 2;
					hits = realloc(hits, sizeof *hits * cap);
					if (!hits)
						die("out of memory", NULL);
				}
				hits[regions++] = (struct hit){ dmax, x0 * bs, y0 * bs, (x1 - x0 + 1) * bs, (y1 - y0 + 1) * bs,
								 blocks, k + 1 };
			}
		}
		qsort(hits, regions, sizeof *hits, hit_cmp);
		printf("  %ux%u: flicker blocks %u, regions %u\n", bs, bs, flick, regions);
		for (unsigned i = 0; i < regions && i < 10; i++)
			printf("    frame %u: %u block(s), x %u y %u, %ux%u px, d up to %.1f\n", hits[i].k, hits[i].blocks,
			       hits[i].x, hits[i].y, hits[i].w, hits[i].h, hits[i].d);
		free(stack);
		free(on);
		free(hits);
		free(d1);
		free(d2);
	}
	solid_squares(fr, n, w, h, t);
	for (unsigned k = 0; k < n; k++)
		free(fr[k]);
	free(fr);
}

int main(int argc, char **argv)
{
	if (argc < 2 || argc > 3)
		die("usage: frame_blocks DIR [THRESHOLD]", NULL);
	float t = argc == 3 ? strtof(argv[2], NULL) : 16.0f;
	if (!(t > 0))
		die("the threshold must be above 0", argv[2]);
	/* the bursts: for each second, the frame count (k from 0 with no gap) */
	static unsigned cnt[100000];
	DIR *dd = opendir(argv[1]);
	if (!dd)
		die("cannot open", argv[1]);
	struct dirent *e;
	while ((e = readdir(dd))) {
		unsigned s, k;
		char tail[8];
		if (sscanf(e->d_name, "frame-%us-%u.%7s", &s, &k, tail) == 3 && !strcmp(tail, "png") && s < 100000 &&
		    k + 1 > cnt[s])
			cnt[s] = k + 1;
	}
	closedir(dd);
	int any = 0;
	for (unsigned s = 0; s < 100000; s++) {
		if (!cnt[s])
			continue;
		any = 1;
		if (cnt[s] < 3) {
			printf("burst at %u s: %u frame(s), fewer than 3, not judged\n", s, cnt[s]);
			continue;
		}
		burst(argv[1], s, cnt[s], t);
	}
	if (!any)
		printf("no burst (frame-<s>s-<k>.png) in %s\n", argv[1]);
	return 0;
}
