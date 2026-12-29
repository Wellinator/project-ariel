/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Kraken decoder (libs/kraken.h), on blocks this test encodes.
 *
 * The encoder below is a second reading of research/kraken-spec.md. A random block is made from random commands by
 * a byte-by-byte model of section 6.6, so the right output is known without the decoder. Encoder and decoder share
 * the document: this test cannot see a mistake of the document itself. Real data was decoded by hand for that
 * (tools/pkg/README.md).
 *
 * 1. vectors: the document's code lengths (with the bits they take) and whole arrays.
 * 2. codes:   random codes in every form that can hold them.
 * 3. blocks:  random blocks; each form of the format must have been met (the table `met`).
 * 4. hostile: blocks with one thing wrong, each with its own reason; every reason of kraken.h must have been met.
 * 5. cut:     a few blocks cut at every byte; each cut is refused.
 * 6. noise:   seeded random damage (a crash or a sanitizer report is the failure).
 * 7. threads: four at once.
 * 8. control: a rule broken by a switch (KRAKEN_CONTROLS), seen failing.
 *
 * In 1 to 6 the input and the output each touch a page without access, before their first byte and then after
 * their last, so one byte too far on either side is a crash.
 *
 *   test_kraken [--speed FILE...]     --speed: only pack the files with the encoder and time the decoder on one thread
 */
#define _GNU_SOURCE
#include "libs/kraken.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#define HALF KRAKEN_HALF
#define BLOCK KRAKEN_BLOCK
#define COUNT(a) (sizeof (a) / sizeof *(a))

static int fails, checks;
#define expect(group, ok, ...) do { checks++; if (!(ok)) { fails++; printf("[bad] %s: ", group); printf(__VA_ARGS__); puts(""); } } while (0)

static uint64_t seed = 0x4172696C;
static uint32_t rnd(uint32_t n)      /* 0 to n - 1 */
{
	seed = seed * 6364136223846793005u + 1442695040888963407u;
	return (uint32_t)((seed >> 32) * n >> 32);
}

/* What the encoder really used, counted when a block with it came out right. */
enum form {
	F_SPARSE, F_SPARSE_SHUFFLED, F_RUNS, F_NEWER, F_ONE_SPARSE, F_ONE_NEWER, F_W0, F_W4 = F_W0 + 4, F_RUNS_E0, F_RUNS_E3 = F_RUNS_E0 + 3,
	F_NEWER_E0, F_NEWER_E3 = F_NEWER_E0 + 3, F_NEWER_256, F_THREE, F_SIX, F_THREE_BRIEF, F_SIX_BRIEF, F_STORED, F_STORED_BRIEF, F_EMPTY,
	F_RAW, F_DIFF, F_NO_EXCESS, F_NO_EXCESS_LONG, F_EXCESS_0, F_EXCESS_1, F_EXCESS_2, F_PLAIN_OFFSETS, F_SCALE_1, F_SCALED, F_NEAR,
	F_REACH, F_REACH_LITERAL, F_LONG_RUN, F_LONG_MATCH, F_TWO_LENGTHS, F_HALF_ARRAY, F_HALF_STORED, F_MIXED, F_NO_COMMANDS, F_NO_TAIL, FORMS
};
static const char *const form_name[FORMS] = {
	"sparse list", "sparse list out of order", "runs", "newer form", "one symbol, sparse", "one symbol, newer", "w = 0", "w = 1", "w = 2", "w = 3", "w = 4",
	"runs e = 0", "runs e = 1", "runs e = 2", "runs e = 3", "newer e = 0", "newer e = 1", "newer e = 2", "newer e = 3", "newer, 256 symbols",
	"type 2", "type 4", "type 2 short header", "type 4 short header", "stored", "stored, short header", "empty array",
	"raw literals", "difference literals", "no excess header", "no excess header, long lengths", "excess header, 0 bytes", "one-byte excess header", "two-byte excess header",
	"plain offsets", "scale 1", "scale over 1", "distance under 8", "match into the first half", "difference literal of the first half",
	"long literal run", "long match", "two lengths in a command", "half of one array", "stored half", "halves of both sorts", "no commands", "no literals left"
};
static int met[FORMS], now[FORMS];

/* ---- buffers and bits ---- */

struct buf {
	uint8_t *p;
	size_t n, cap;
};
static void put(struct buf *b, const void *p, size_t n)
{
	if (b->n + n > b->cap) {
		b->cap = 2 * (b->n + n) + 64;
		b->p = realloc(b->p, b->cap);
		if (!b->p)
			abort();
	}
	if (n)
		memcpy(b->p + b->n, p, n);
	b->n += n;
}
static void put1(struct buf *b, unsigned v) { put(b, &(uint8_t){ (uint8_t)v }, 1); }
static void put_be(struct buf *b, uint64_t v, unsigned n) { while (n--) put1(b, (unsigned)(v >> 8 * n) & 255); }
static void put_reversed(struct buf *b, const struct buf *from) { for (size_t i = from->n; i--;) put1(b, from->p[i]); }

struct bw {
	struct buf b;
	unsigned bits;
};
static void bit(struct bw *w, unsigned v, bool high)
{
	if (!(w->bits % 8))
		put1(&w->b, 0);
	w->b.p[w->b.n - 1] |= (uint8_t)((v & 1) << (high ? 7 - w->bits % 8 : w->bits % 8));
	w->bits++;
}
static void field(struct bw *w, uint32_t v, unsigned n) { while (n--) bit(w, v >> n, true); }
static void unary(struct bw *w, unsigned z) { while (z--) bit(w, 0, true); bit(w, 1, true); }
static unsigned log_2(uint32_t v) { unsigned n = 0; while (v >>= 1) n++; return n; }

/* ---- code lengths ---- */

struct code {
	unsigned n;
	uint8_t sym[256], len[256];      /* the order they are sent in */
};

/* Random leaves split until there are n: a complete code of n lengths, 1 to 11. */
static void random_code(struct code *c, unsigned n)
{
	uint8_t pool[256];
	c->n = 1, c->len[0] = 0;
	while (c->n < n) {
		const unsigned i = rnd(c->n);
		if (c->len[i] < 11)
			c->len[c->n++] = ++c->len[i];
	}
	for (unsigned i = 0; i < 256; i++)
		pool[i] = (uint8_t)i;
	const unsigned base = rnd(257 - n);
	const bool dense = rnd(2);
	bool used[256] = { false };
	for (unsigned i = 0; i < n; i++) {
		const unsigned k = i + rnd(256 - i);
		const uint8_t t = pool[k];
		pool[k] = pool[i], pool[i] = t;
		used[dense ? base + i : t] = true;
	}
	for (unsigned v = 0, k = 0; v < 256; v++)
		if (used[v])
			c->sym[k++] = (uint8_t)v;
}

static void shuffle(struct code *c)
{
	for (unsigned i = c->n; --i;) {
		const unsigned k = rnd(i + 1);
		const uint8_t s = c->sym[i], l = c->len[i];
		c->sym[i] = c->sym[k], c->len[i] = c->len[k], c->sym[k] = s, c->len[k] = l;
	}
}

/* Huffman's lengths for counts, then 11 at most: the longest are cut and the space is taken from the others. */
static void best_code(struct code *c, const uint32_t count[256])
{
	uint64_t weight[512];
	int up[512], n = 0;
	c->n = 0;
	for (unsigned v = 0; v < 256; v++)
		if (count[v])
			c->sym[c->n++] = (uint8_t)v, weight[n] = count[v], up[n++] = -1;
	for (int joins = (int)c->n - 1; joins > 0; joins--) {
		int m[2] = { -1, -1 };
		for (int k = 0; k < 2; k++) {
			for (int i = 0; i < n; i++)
				if (up[i] < 0 && i != m[0] && (m[k] < 0 || weight[i] < weight[m[k]]))
					m[k] = i;
		}
		weight[n] = weight[m[0]] + weight[m[1]], up[n] = -1;
		up[m[0]] = up[m[1]] = n++;
	}
	int sum = 0;
	for (unsigned i = 0; i < c->n; i++) {
		int d = 0;
		for (int k = up[i]; k >= 0; k = up[k])
			d++;
		c->len[i] = (uint8_t)(d > 11 ? 11 : d);
		sum += 2048 >> c->len[i];
	}
	for (int len = 10; sum > 2048;) {        /* one step longer, the longest first */
		unsigned i = 0;
		while (i < c->n && c->len[i] != len)
			i++;
		if (i == c->n)
			len--;
		else
			sum -= 2048 >> ++c->len[i], len = 10;
	}
	for (unsigned len = 11; sum < 2048; len--)
		for (unsigned i = 0; i < c->n && sum < 2048; i++)
			if (c->len[i] == len && sum + (2048 >> len) <= 2048)
				sum += 2048 >> len, c->len[i]--;
}

static unsigned unzig(int d) { return d >= 0 ? 2u * (unsigned)d : 2u * (unsigned)-d - 1; }

static bool send_sparse(struct bw *w, const struct code *c, unsigned width)
{
	field(w, 0, 2);
	if (c->n == 1) {
		field(w, 1, 8), field(w, c->sym[0], 8);
		now[F_ONE_SPARSE]++;
		return true;
	}
	if (c->n > 255)
		return false;
	unsigned most = 0;
	for (unsigned i = 0; i < c->n; i++)
		most = c->len[i] - 1u > most ? c->len[i] - 1u : most;
	while (most >> width)
		width++;
	field(w, c->n, 8), field(w, width, 3);
	for (unsigned i = 0; i < c->n; i++) {
		field(w, c->sym[i], 8), field(w, c->len[i] - 1u, width);
		now[F_SPARSE_SHUFFLED] += i && c->sym[i] < c->sym[i - 1];
	}
	now[F_SPARSE]++, now[F_W0 + width]++;
	return true;
}

static void send_count(struct bw *w, unsigned count)
{
	const unsigned z = log_2(count + 1) - 1;
	unary(w, z), field(w, count + 1 - (2u << z), z + 1);
}

/* The end of the run that starts at i: consecutive values. */
static unsigned run_end(const struct code *c, unsigned i)
{
	do
		i++;
	while (i < c->n && c->sym[i] == c->sym[i - 1] + 1);
	return i;
}

static bool send_runs(struct bw *w, const struct code *c, unsigned e)
{
	if (c->n < 2)
		return false;
	int average = 32;
	unsigned value = 0;
	field(w, 1, 2), field(w, e, 2), field(w, !c->sym[0], 1);
	for (unsigned i = 0; i < c->n;) {
		if (c->sym[i] != value)
			send_count(w, c->sym[i] - value);
		const unsigned stop = run_end(c, i);
		send_count(w, stop - i);
		value = c->sym[i] + (stop - i);
		for (; i < stop; i++) {
			const unsigned v = unzig(c->len[i] - (average + 2) / 4);
			if (v >> e > 20u >> e)
				return false;
			unary(w, v >> e), field(w, v & ((1u << e) - 1), e);
			average = c->len[i] + (3 * average + 2) / 4;
		}
	}
	if (value < 256)
		send_count(w, 256 - value);
	now[F_RUNS]++, now[F_RUNS_E0 + e]++;
	return true;
}

static bool send_newer(struct bw *w, const struct code *c, unsigned e)
{
	unsigned range[600][2], nr = 0, value = 0, v[256];
	field(w, 2, 2), field(w, e, 2), field(w, c->n - 1, 8);
	for (unsigned i = 0; i < c->n;) {
		if (c->sym[i] != value)
			range[nr][0] = c->sym[i] - value, range[nr++][1] = true;
		const unsigned stop = run_end(c, i);
		value = c->sym[i] + (stop - i);
		if (stop < c->n)
			range[nr][0] = stop - i, range[nr++][1] = false;
		i = stop;
	}
	if (c->n < 256) {
		const unsigned many = 2 * (c->n < 257 - c->n ? c->n : 257 - c->n), y = log_2(2 * many - 1), spare = (1u << y) - many;
		if (nr >= many)
			abort();
		field(w, nr < spare ? nr : nr + spare, nr < spare ? y - 1 : y);
	}
	int sum = 30;
	for (unsigned i = 0; i < c->n; i++) {
		const int d = (c->n == 1 ? 8 : c->len[i]) - (sum / 4 + 1);
		v[i] = unzig(d), sum += d;
		unary(w, v[i] >> e);
	}
	for (unsigned i = 0; i < nr; i++)
		unary(w, range[i][1] ? log_2(range[i][0] + 1) - 1 : log_2(range[i][0]));
	for (unsigned i = 0; i < c->n; i++)
		field(w, v[i] & ((1u << e) - 1), e);
	for (unsigned i = 0; i < nr; i++) {
		const unsigned g = range[i][1] ? log_2(range[i][0] + 1) : log_2(range[i][0]);
		field(w, range[i][0] + range[i][1] - (1u << g), g);
	}
	now[c->n == 1 ? F_ONE_NEWER : F_NEWER]++, now[F_NEWER_E0 + e]++, now[F_NEWER_256] += c->n == 256;
	return true;
}

/* form 0 to 2; low: w or e. */
static bool send_code(struct bw *w, const struct code *c, unsigned form, unsigned low)
{
	return form == 0 ? send_sparse(w, c, low) : form == 1 ? send_runs(w, c, low) : send_newer(w, c, low);
}

/* ---- arrays ---- */

struct how {
	bool stored, brief, two, shuffled;
	unsigned form, low;
};

static void send_group(struct buf *to, const struct code *c, const uint8_t *p, size_t n)
{
	uint32_t code[256] = { 0 };
	uint8_t len[256] = { 0 };
	uint32_t next = 0;
	for (unsigned l = 1; l <= 11; l++, next <<= 1)
		for (unsigned i = 0; i < c->n; i++)
			if (c->len[i] == l)
				code[c->sym[i]] = next++, len[c->sym[i]] = (uint8_t)l;
	struct bw s[3] = { 0 };
	for (size_t i = 0; i < n; i++)
		for (unsigned k = len[p[i]]; k--;)
			bit(&s[i % 3], code[p[i]] >> k, false);
	put1(to, s[0].b.n & 255), put1(to, (unsigned)(s[0].b.n >> 8));
	put(to, s[0].b.p, s[0].b.n);
	put(to, s[2].b.p, s[2].b.n);
	put_reversed(to, &s[1].b);
	for (int i = 0; i < 3; i++)
		free(s[i].b.p);
}

/* An array with this code, its header included; false: the form cannot hold it or it does not get smaller. */
static bool send_huffman(struct buf *to, const struct code *c, const struct how *how, bool brief_ok, const uint8_t *p, size_t n)
{
	struct bw w = { 0 };
	bool ok = send_code(&w, c, how->form, how->low) && n;
	struct buf b = w.b;
	const bool brief = ok && how->brief && brief_ok;
	if (ok && c->n > 1) {
		if (how->two) {
			struct buf g = { 0 };
			send_group(&g, c, p, (n + 1) / 2);
			put1(&b, g.n & 255), put1(&b, g.n >> 8 & 255), put1(&b, (unsigned)(g.n >> 16));
			put(&b, g.p, g.n);
			free(g.p);
			send_group(&b, c, p + (n + 1) / 2, n / 2);
		} else {
			send_group(&b, c, p, n);
		}
	}
	ok = ok && b.n < n;
	if (ok && brief && b.n < 1024 && n - b.n - 1 < 1024) {
		put_be(to, 0x800000u | (how->two ? 4u : 2u) << 20 | (uint32_t)(n - b.n - 1) << 10 | b.n, 3);
		now[how->two ? F_SIX_BRIEF : F_THREE_BRIEF]++;
	} else if (ok) {
		put_be(to, (uint64_t)(how->two ? 4 : 2) << 36 | (uint64_t)(n - 1) << 18 | b.n, 5);
	}
	if (ok) {
		put(to, b.p, b.n);
		now[how->two ? F_SIX : F_THREE]++;
	}
	free(b.p);
	return ok;
}

static void send_stored(struct buf *to, bool brief, const uint8_t *p, size_t n)
{
	brief = brief && n < 4096;
	put_be(to, brief ? 0x8000 | n : n, brief ? 2 : 3);
	put(to, p, n);
	now[!n ? F_EMPTY : brief ? F_STORED_BRIEF : F_STORED]++;
}

static void send_array(struct buf *to, const struct how *how, bool brief_ok, const uint8_t *p, size_t n)
{
	struct code c;
	uint32_t count[256] = { 0 };
	if (n && !how->stored) {
		int before[FORMS];
		for (size_t i = 0; i < n; i++)
			count[p[i]]++;
		best_code(&c, count);
		if (how->shuffled && !how->form)
			shuffle(&c);
		memcpy(before, now, sizeof now);
		if (send_huffman(to, &c, how, brief_ok, p, n))
			return;
		memcpy(now, before, sizeof now);
	}
	send_stored(to, how->brief && brief_ok, p, n);
}

/* ---- a half with matches ---- */

struct seq {
	uint32_t run, match, dist;
	unsigned which;                 /* 0 to 2: a recent offset; 3: a new one */
};
enum hurt {
	H_NONE, H_EXCESS_6, H_EXCESS_BIG, H_LONG_BYTE, H_OFFSET_BYTE, H_OFFSET_CODE, H_OFFSET_LESS, H_OFFSET_MORE, H_LOW_LESS, H_LENGTH_LESS,
	H_LENGTH_MORE, H_LONG_COUNT, H_LONG_ZEROS, H_LITERALS_LESS, H_LITERALS_CUT, H_LITERALS_MORE, H_GROUP_BYTE
};
struct opt {
	bool differences, excess;
	unsigned scale;                 /* 0: plain offsets */
	struct how how[5];              /* literals, commands, offsets, low parts, lengths */
	enum hurt hurt;
};

static void send_long(struct bw *w, uint32_t v)
{
	const unsigned z = log_2(v + 64) - 6;
	for (unsigned i = 0; i < z; i++)
		bit(w, 0, true);
	field(w, v + 64, z + 7);
}

/* all: the whole right block; the half is all[pos .. pos + size). Its tail literals are what the commands leave. */
static void send_half(struct buf *to, const struct opt *o, const uint8_t *all, uint32_t pos, uint32_t size, const struct seq *q, size_t nq)
{
	struct buf literals = { 0 }, commands = { 0 }, offsets = { 0 }, lows = { 0 }, lengths = { 0 }, longs = { 0 };
	struct bw near[2] = { 0 }, far[2] = { 0 };
	uint32_t at = pos, recent = 8, ones = 0, asked = 0;
	const uint32_t end = pos + size;
	if (!pos)
		put(to, all, 8), at = 8;
	for (size_t i = 0; i <= nq; i++) {
		const uint32_t run = i < nq ? q[i].run : end - at;
		for (uint32_t k = 0; k < run; k++, at++) {
			put1(&literals, (uint8_t)(all[at] - (o->differences ? all[at - recent] : 0)));
			now[F_REACH_LITERAL] += o->differences && pos && at - recent < pos;
		}
		if (i == nq) {
			now[F_NO_TAIL] += !run;
			break;
		}
		const uint32_t v[2] = { run, q[i].match };
		put1(&commands, (run < 3 ? run : 3) | (v[1] < 17 ? v[1] - 2 : 15) << 2 | q[i].which << 6);
		for (int k = 0; k < 2; k++) {
			if (v[k] < (k ? 17 : 3))
				continue;
			const uint32_t value = v[k] - (k ? 14 : 0) - 3;
			put1(&lengths, value < 255 ? value : 255);
			if (value >= 255) {
				put(&longs, &(uint32_t){ value - 255 }, 4);
				ones++;
				now[k ? F_LONG_MATCH : F_LONG_RUN]++;
			}
		}
		now[F_TWO_LENGTHS] += run > 2 && v[1] > 16;
		now[F_REACH] += pos && at - q[i].dist < pos;
		now[F_NEAR] += q[i].dist < 8;
		at += q[i].match;
		recent = q[i].dist;
		asked += q[i].which == 3;
	}
	const uint32_t number = ones + 1 + (o->hurt == H_LONG_COUNT);
	if (!o->excess) {
		for (unsigned z = log_2(number); z--;)
			bit(&near[1], 0, true);
		field(&near[1], number, log_2(number) + 1);
	}
	for (uint32_t i = 0, k = 0; i < nq; i++) {
		if (q[i].which != 3)
			continue;
		const uint32_t d = q[i].dist;
		if (!o->scale) {
			const uint32_t b = (d + 248) >> 4;
			const unsigned n = log_2(b);
			put1(&offsets, (n - 4) << 4 | ((d + 248) & 15));
			field(&near[k++ & 1], b - (1u << n), n);
		} else {
			const uint32_t b = d / o->scale + 8;
			const unsigned n = log_2(b) - 3;
			put1(&offsets, n << 3 | ((b >> n) - 8));
			put1(&lows, d % o->scale);
			field(&near[k++ & 1], b & ((1u << n) - 1), n);
		}
	}
	for (uint32_t i = 0; i < ones; i++) {
		uint32_t v;
		memcpy(&v, longs.p + 4 * i, 4);
		struct bw *const w = &(o->excess ? far : near)[i & 1];
		if (o->hurt == H_LONG_ZEROS && !i)
			field(w, 0, 12), field(w, UINT32_MAX, 19);
		else
			send_long(w, v);
	}
	if (o->hurt == H_LONG_BYTE)
		put1(&far[0].b, 0);
	if (o->hurt == H_OFFSET_BYTE)
		put1(&near[0].b, 0);
	if (o->hurt == H_OFFSET_CODE)
		offsets.p[0] = o->scale ? 0x80 : 0xB0;
	if (o->hurt == H_LENGTH_MORE)
		put1(&lengths, 1);
	if (o->hurt == H_OFFSET_MORE)
		put1(&offsets, 0x10);
	offsets.n -= o->hurt == H_OFFSET_LESS;
	lows.n -= o->hurt == H_LOW_LESS;
	lengths.n -= o->hurt == H_LENGTH_LESS;
	literals.n -= o->hurt == H_LITERALS_LESS ? 1 : 0;
	if (o->hurt == H_LITERALS_MORE)
		put1(&literals, 0);
	if (o->hurt == H_LITERALS_CUT) {
		literals.n = 0;
		for (size_t i = 0; i < nq; i++)
			literals.n += q[i].run;
		literals.n--;
	}
	const size_t e = far[0].b.n + far[1].b.n;
	if (o->excess) {
		const unsigned six = o->hurt == H_EXCESS_6 ? 0x40 : 0;
		if (o->hurt == H_EXCESS_BIG)
			put1(to, 0xBF), put1(to, 0xFF);
		else if (e < 32)
			put1(to, 0x80 | six | (unsigned)e);
		else
			put1(to, 0xA0 | six | ((e - 32) & 31)), put1(to, (unsigned)(e - 32) >> 5);
	}
	const size_t before = to->n;
	send_array(to, &o->how[0], o->excess, literals.p, literals.n);
	if (o->hurt == H_GROUP_BYTE) {        /* one more byte in the literals' last group */
		if (to->p[before] != 0x20)
			abort();
		put1(to, 0);
		to->p[before + 4]++, to->p[before + 3] += !to->p[before + 4];
	}
	send_array(to, &o->how[1], true, commands.p, commands.n);
	if (o->scale)
		put1(to, o->scale + 127);
	send_array(to, &o->how[2], o->scale, offsets.p, offsets.n);
	if (o->scale > 1)
		send_array(to, &o->how[3], true, lows.p, lows.n);
	send_array(to, &o->how[4], true, lengths.p, lengths.n);
	for (int k = 0; k < 2; k++) {
		put(to, (k ? far : near)[0].b.p, (k ? far : near)[0].b.n);
		put_reversed(to, &(k ? far : near)[1].b);
	}
	now[o->differences ? F_DIFF : F_RAW]++;
	now[o->excess ? (!e ? F_EXCESS_0 : e < 32 ? F_EXCESS_1 : F_EXCESS_2) : ones ? F_NO_EXCESS_LONG : F_NO_EXCESS]++;
	now[!o->scale ? F_PLAIN_OFFSETS : o->scale == 1 ? F_SCALE_1 : F_SCALED] += asked != 0;
	now[F_NO_COMMANDS] += !nq;
	struct buf *const all_bufs[] = { &literals, &commands, &offsets, &lows, &lengths, &longs, &near[0].b, &near[1].b, &far[0].b, &far[1].b };
	for (size_t i = 0; i < COUNT(all_bufs); i++)
		free(all_bufs[i]->p);
}

/* ---- random blocks ---- */

struct block {
	struct kraken_block b;
	struct buf packed;
	uint8_t *right;
	int forms[FORMS];
};

static void to_front(uint32_t r[3], unsigned which, uint32_t d)
{
	for (unsigned i = which < 2 ? which : 2; i; i--)
		r[i] = r[i - 1];
	r[0] = d;
}

struct style {
	uint32_t run, match, big;        /* usual sizes; one in `big` is much longer (0: never) */
	unsigned symbols;                /* of the literals: 256 is random bytes */
	uint32_t commands;               /* at most */
	bool full;                       /* no literals after the last match */
};

static uint8_t a_literal(const struct style *y)
{
	uint32_t v = rnd(y->symbols);
	if (y->symbols < 256)
		v = rnd(v + 1), v = rnd(v + 1);
	return (uint8_t)(v * 7 + 65);
}

/* The model: random commands, and the bytes section 6.6 makes of them, one at a time. */
static size_t model(uint8_t *all, uint32_t pos, uint32_t size, const struct opt *o, const struct style *y, struct seq *q)
{
	uint32_t at = pos, r[3] = { 8, 8, 8 };
	const uint32_t end = pos + size;
	size_t n = 0;
	while (!pos && at < 8)
		all[at++] = (uint8_t)rnd(256);
	for (;;) {
		struct seq s = { rnd(y->run + 1), 2 + rnd(y->match + 1), 0, rnd(6) };
		if (y->big && !rnd(y->big))
			s.run += rnd(2) ? 250 + rnd(20) : rnd(3000);
		if (y->big && !rnd(y->big))
			s.match += rnd(2) ? 260 + rnd(20) : rnd(3000);
		const bool last = n == y->commands || s.run + s.match > end - at;
		if (last && y->full && end - at > 1 && y->commands)
			s.run = 0, s.match = end - at;
		else if (last)
			s.run = end - at;
		for (uint32_t k = 0; k < s.run; k++, at++)
			all[at] = (uint8_t)(a_literal(y) + (o->differences ? all[at - r[0]] : 0));
		if (at == end)
			return n;
		s.which = s.which > 3 ? 3 : s.which;
		if (s.which == 3) {
			const uint32_t least = o->scale ? 1 : 8, most = rnd(3) ? at : at < 40 ? at : 40;
			s.dist = least + rnd(most - least + 1);
		} else {
			s.dist = r[s.which];
		}
		to_front(r, s.which, s.dist);
		for (uint32_t k = 0; k < s.match; k++, at++)
			all[at] = all[at - s.dist];
		q[n++] = s;
	}
}

static struct how random_how(void)
{
	return (struct how){ !rnd(8), rnd(2), rnd(2), rnd(2), rnd(3), rnd(5) & 3 };
}

static void random_block(struct block *k, uint32_t size)
{
	static struct seq q[HALF];
	const struct style y = { rnd(3) ? 4 : 40, rnd(3) ? 12 : 60, rnd(2) ? 0 : 1 + rnd(size > 20000 ? 40 : 200),
		rnd(6) ? 2 + rnd(80) : rnd(2) ? 1 : 256, rnd(12) ? HALF : 0, !rnd(4) };
	*k = (struct block){ .b = { .unpacked = size, .kind = { 0, 0 } }, .right = malloc(size) };
	memset(now, 0, sizeof now);
	for (uint32_t pos = 0; pos < size; pos += HALF) {
		const uint32_t h = size - pos < HALF ? size - pos : HALF;
		const int i = pos != 0;
		const uint32_t sort = h < 8 ? 1 + rnd(2) : rnd(10);
		if (sort == 1 || sort == 2) {
			struct how how = random_how();
			how.stored = false;
			for (uint32_t j = 0; j < h; j++)
				k->right[pos + j] = a_literal(&(struct style){ .symbols = sort == 1 ? 1 + rnd(40) : 256 });
			const size_t from = k->packed.n;
			if (sort == 1)
				send_array(&k->packed, &how, true, k->right + pos, h);
			if (sort == 2 || k->packed.n - from >= h) {        /* it must not have the size of a stored half */
				k->packed.n = from;
				memset(now, 0, sizeof now);
				put(&k->packed, k->right + pos, h);
				now[F_HALF_STORED]++;
			} else {
				now[F_HALF_ARRAY]++;
			}
			k->b.kind[i] = 1;
		} else {
			struct opt o = { rnd(2), rnd(3), rnd(2) ? 0 : rnd(3) ? 1 + rnd(128) : 1, { { 0 } }, H_NONE };
			for (int j = 0; j < 5; j++)
				o.how[j] = random_how();
			const size_t n = model(k->right, pos, h, &o, &y, q);
			send_half(&k->packed, &o, k->right, pos, h, q, n);
			k->b.kind[i] = (uint8_t)(4 | o.differences << 1 | rnd(2));
		}
		if (!i)
			k->b.first = (uint32_t)k->packed.n;
	}
	now[F_MIXED] += size > HALF && (k->b.kind[0] ^ k->b.kind[1]) >> 2;
	k->b.packed = k->packed.p, k->b.size = k->packed.n;
	memcpy(k->forms, now, sizeof now);
}
static void drop(struct block *k) { free(k->packed.p), free(k->right); }

/* ---- decoding between two pages without access ---- */

static struct kraken_scratch *scratch;
static uint8_t *fence_in, *fence_out;        /* BLOCK bytes, a closed page on each side */
static int seen[KRAKEN_WHYS];

static uint8_t *fence(void)
{
	uint8_t *const p = mmap(NULL, BLOCK + 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED || mprotect(p, 4096, PROT_NONE) || mprotect(p + 4096 + BLOCK, 4096, PROT_NONE))
		abort();
	return p + 4096;
}

static uint8_t *decoded;       /* the output of the last one() */
static enum kraken_why one(const struct kraken_block *b, bool at_end)
{
	const size_t size = b->size <= BLOCK ? b->size : BLOCK, room = b->unpacked <= BLOCK ? b->unpacked : BLOCK;
	struct kraken_block k = *b;
	k.packed = fence_in + (at_end ? BLOCK - size : 0);
	decoded = fence_out + (at_end ? BLOCK - room : 0);
	if (size)
		memcpy((uint8_t *)k.packed, b->packed, size);
	const enum kraken_why why = kraken_unpack(scratch, &k, decoded, room);
	seen[why]++;
	return why;
}

/* Both places: the answer, and the right bytes when `right` is given. */
static enum kraken_why both(const char *group, const char *what, const struct kraken_block *b, const uint8_t *right)
{
	const enum kraken_why a = one(b, false);
	const bool same = !right || a || !memcmp(decoded, right, b->unpacked), same2 = one(b, true) == a;
	expect(group, same && same2 && (!right || a || !memcmp(decoded, right, b->unpacked)), "%s: wrong bytes, or not the same twice", what);
	return a;
}

/* ---- 1. the document's vectors ---- */

struct vector {
	const char *name, *bytes, *result;
	unsigned bits;
	enum kraken_why why;
};
static const struct vector vectors[] = {
	{ "S1", "00 56 80", "90:0", 18, KRAKEN_OK },
	{ "S2", "01 12 08 84 a1 c8 90", "65:1 66:2 67:3 68:3", 53, KRAKEN_OK },
	{ "S3", "01 12 24 87 20 88 48", "68:3 67:3 65:1 66:2", 53, KRAKEN_OK },
	{ "R1", "4a 80 02 02 22 07 e8", "0:1 1:2 2:3 3:3", 53, KRAKEN_OK },
	{ "R2", "50 21 28 30 cd 84 11 81 38", "65:2 66:2 67:3 68:3 100:2", 71, KRAKEN_OK },
	{ "R3", "60 1f f8 a5", "254:1 255:1", 32, KRAKEN_OK },
	{ "N1", "80 30 00 08 08 88", "0:1 1:2 2:3 3:3", 45, KRAKEN_OK },
	{ "N2", "90 46 08 55 04 87 e1 00", "65:2 66:2 67:3 68:3 100:2", 64, KRAKEN_OK },
	{ "N3", "80 2a 00 20 08 09 48 40", "7:2 8:2 20:1", 60, KRAKEN_OK },
	{ "N4", "8f ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff f0", NULL, 268, KRAKEN_OK },
	{ "N5", "80 0c 16 c0", "90:8", 26, KRAKEN_OK },
	{ "X form", "c0 00", NULL, 0, KRAKEN_CODE_FORM },
	{ "X count", "00 00 00", NULL, 0, KRAKEN_CODE_COUNT },
	{ "X width", "00 a8 00 00", NULL, 0, KRAKEN_CODE_WIDTH },
	{ "X sum", "00 8a 09 0a", NULL, 0, KRAKEN_CODE_SUM },
	{ "X twice", "00 82 0a 08", NULL, 0, KRAKEN_CODE_TWICE },
	/* one bound each; without it these end in another way, never with this reason */
	{ "X sum too large", "00 c0 08 10 18", NULL, 0, KRAKEN_CODE_SUM },
	{ "X runs, length 0", "4e 00 03 00 00 00 00", NULL, 0, KRAKEN_CODE_LENGTH },
	{ "X runs, length 12", "4e 01 80 00 00 00", NULL, 0, KRAKEN_CODE_LENGTH },
	{ "X newer, length 0", "80 00 00 08", NULL, 0, KRAKEN_CODE_LENGTH },
	{ "X newer, length 12", "80 00 04", NULL, 0, KRAKEN_CODE_LENGTH },
	{ "X newer, last run past 255", "80 17 01 00", NULL, 0, KRAKEN_CODE_RANGE },
};

static size_t hex(const char *s, uint8_t *p)
{
	size_t n = 0;
	for (int used; sscanf(s, "%2hhx%n", &p[n], &used) == 1; s += used)
		n++;
	return n;
}

static void array_is(const char *group, const char *name, const uint8_t *p, size_t n, const uint8_t *right, uint32_t size, enum kraken_why why)
{
	const struct kraken_block b = { p, n, size, (uint32_t)n, { 1, 0 } };
	const enum kraken_why got = both(group, name, &b, why ? NULL : right);
	expect(group, got == why, "%s: %s, not %s", name, kraken_why_code(got), kraken_why_code(why));
}

static void test_vectors(void)
{
	uint8_t p[256];
	for (size_t i = 0; i < COUNT(vectors); i++) {
		const struct vector *const v = &vectors[i];
		const size_t size = hex(v->bytes, p);
		char got[4096] = "";
		uint8_t sym[256], len[256];
		unsigned n = 0;
		size_t bits = 0, at = 0;
		const enum kraken_why why = kraken_test_lengths(p, size, &n, sym, len, &bits);
		bool ok = why == v->why && (why || bits == v->bits);
		for (unsigned k = 0; k < n; k++)
			at += (size_t)sprintf(got + at, "%s%u:%u", k ? " " : "", sym[k], len[k]);
		if (!strcmp(v->name, "N4"))
			for (unsigned k = 0; k < 256; k++)
				ok &= n == 256 && sym[k] == k && len[k] == 8;
		else if (v->result)
			ok &= !strcmp(got, v->result);
		expect("vectors", ok, "%s: %s, %zu bits, %s", v->name, kraken_why_code(why), bits, got);
		for (size_t cut = 0; !why && cut < (v->bits + 7) / 8; cut++)
			expect("vectors", kraken_test_lengths(p, cut, &n, sym, len, &bits) == KRAKEN_CODE_CUT, "%s cut at %zu", v->name, cut);
	}
	static const char text[] = "ABACADAABBAACDAAABACABAA";
	uint8_t right[300];
	for (int i = 0; i < 24; i++)
		right[i] = (uint8_t)text[i], right[47 - i] = (uint8_t)text[i];
	right[48] = 'A';
	array_is("vectors", "type 2", p, hex("a0 20 0f 01 12 08 84 a1 c8 90 02 00 a6 11 1e 01 06 e1", p), right, 24, KRAKEN_OK);
	array_is("vectors", "type 4", p, hex("c0 58 1a 01 12 08 84 a1 c8 90 08 00 00 02 00 a6 11 1e 01 06 e1 02 00 e6 08 a2 03 0c b1", p), right, 49, KRAKEN_OK);
	memset(right, 90, sizeof right);
	array_is("vectors", "one symbol, S1", p, hex("20 04 ac 00 03 00 56 80", p), right, 300, KRAKEN_OK);
	array_is("vectors", "one symbol, N5", p, hex("20 04 ac 00 04 80 0c 16 c0", p), right, 300, KRAKEN_OK);
}

/* ---- 2. random codes ---- */

static int test_codes(void)
{
	static uint8_t data[6000];
	int streams = 0, arrays = 0;
	for (int t = 0; t < 1500; t++) {
		struct code c, s;
		random_code(&c, t < 60 ? 2 : t < 80 ? 256 : t < 100 ? 255 : 2 + rnd(255));
		for (unsigned form = 0; form < 3; form++) {
			for (unsigned low = 0; low < (form ? 4 : 5); low++) {
				struct bw w = { 0 };
				uint8_t sym[256], len[256];
				unsigned n = 0;
				size_t bits = 0;
				if (send_code(&w, &c, form, low)) {
					const enum kraken_why why = kraken_test_lengths(w.b.p, w.b.n, &n, sym, len, &bits);
					expect("codes", !why && bits == w.bits && n == c.n && !memcmp(sym, c.sym, n) && !memcmp(len, c.len, n),
					       "code %d, form %u, low %u: %s, %zu bits of %u", t, form, low, kraken_why_code(why), bits, w.bits);
					streams++;
				}
				free(w.b.p);
			}
		}
		/* data that favours the short codes, so that the array gets smaller; every length is met */
		for (size_t i = 0; i < sizeof data; i++) {
			unsigned best = rnd(c.n);
			for (int k = 0; k < 6 && i >= c.n; k++) {
				const unsigned other = rnd(c.n);
				best = c.len[other] < c.len[best] ? other : best;
			}
			data[i] = c.sym[i < c.n ? i : best];
		}
		s = c;
		if (t % 2)
			shuffle(&s);
		for (unsigned form = 0; form < 3; form++) {
			struct buf b = { 0 };
			const struct how how = { .form = form, .low = rnd(4), .two = rnd(2), .brief = rnd(2) };
			const size_t n = c.n + 1 + rnd((uint32_t)sizeof data - c.n);
			memset(now, 0, sizeof now);
			if (send_huffman(&b, form ? &c : &s, &how, true, data, n) && b.n < n) {
				array_is("codes", "an array of a random code", b.p, b.n, data, (uint32_t)n, KRAKEN_OK);
				met[F_NEWER_256] += now[F_NEWER_256];      /* the one form no random block below has */
				arrays++;
			}
			free(b.p);
		}
	}
	printf("[kraken] codes: 1500, in %d streams and %d arrays\n", streams, arrays);
	return arrays;
}

/* ---- 3. blocks ---- */

enum { KEPT = 160 };
static struct block kept[KEPT];
static int nkept;

static void test_blocks(void)
{
	int done = 0;
	for (int t = 0; t < 1200; t++) {
		struct block k;
		const uint32_t size = t < 300 ? 2 + rnd(300) : t < 900 ? 100 + rnd(20000) : t < 1000 ? 1 + rnd(HALF) : t < 1010 ? HALF + 1 + rnd(20) :
		                      t < 1020 ? BLOCK : t == 1020 ? HALF : HALF + 1 + rnd(HALF);
		random_block(&k, size);
		if (k.b.size >= size) {       /* a table would call it stored */
			drop(&k);
			continue;
		}
		char what[40];
		sprintf(what, "block %d, %u bytes", t, size);
		const enum kraken_why why = both("blocks", what, &k.b, k.right);
		expect("blocks", !why, "%s: %s", what, kraken_why_code(why));
		for (int f = 0; !why && f < FORMS; f++)
			met[f] += k.forms[f] != 0;
		done++;
		if (nkept < KEPT && (t % 12 == 0 || t > 1100))
			kept[nkept++] = k;
		else
			drop(&k);
	}
	for (int f = 0; f < FORMS; f++)
		expect("blocks", met[f], "no block had: %s", form_name[f]);
	printf("[kraken] blocks: %d; the rarest form in", done);
	int least = 0;
	for (int f = 0; f < FORMS; f++)
		least = met[f] < met[least] ? f : least;
	printf(" %d (%s)\n", met[least], form_name[least]);
}

/* ---- 4. hostile ---- */

static void refused(const char *what, const struct kraken_block *b, enum kraken_why why)
{
	const enum kraken_why got = both("hostile", what, b, NULL);
	expect("hostile", got == why, "%s: %s, not %s", what, kraken_why_code(got), kraken_why_code(why));
}

static void refused_bytes(const char *what, const char *bytes, unsigned kind, uint32_t size, enum kraken_why why)
{
	uint8_t p[256];
	const size_t n = hex(bytes, p);
	refused(what, &(struct kraken_block){ p, n, size, (uint32_t)n, { (uint8_t)kind, 0 } }, why);
}

/* A small half with everything in it: 3 new offsets, 2 recent ones, 2 long lengths, 20 literals at the end. */
static const struct seq base_seq[] = {
	{ 2, 5, 9, 3 }, { 700, 10, 9, 0 }, { 1, 900, 300, 3 }, { 40, 30, 9, 1 }, { 0, 2, 1000, 3 }
};
enum { BASE = 8 + 2 + 5 + 700 + 10 + 1 + 900 + 40 + 30 + 2 + 20 };

/* Encodes the base with changes; the right bytes do not matter where a refusal is expected. */
static void base_half(const char *what, const struct opt *o, const struct seq *q, size_t nq, enum kraken_why why)
{
	uint8_t all[BASE + 2048];
	struct buf b = { 0 };
	uint32_t at = 8;
	for (size_t i = 0; i < sizeof all; i++)
		all[i] = (uint8_t)("ariel"[i % 5] + (i % 7 == 0));
	for (size_t i = 0; i < nq; i++) {
		at += q[i].run;
		for (uint32_t k = 0; k < q[i].match; k++, at++)
			if (q[i].dist <= at)
				all[at] = all[at - q[i].dist];
	}
	/* the writer works out the last literals from the size: give it the size its commands need */
	send_half(&b, o, all, 0, at + 20, q, nq);
	const struct kraken_block k = { b.p, b.n, BASE, (uint32_t)b.n, { 5, 0 } };
	const enum kraken_why got = both("hostile", what, &k, why ? NULL : all);
	expect("hostile", got == why, "%s: %s, not %s", what, kraken_why_code(got), kraken_why_code(why));
	free(b.p);
}

/* A half as large packed as unpacked is stored, whatever its kind: first or second, beside one array of one symbol. */
static void test_stored_halves(void)
{
	static uint8_t p[HALF + 400], right[HALF + 300];
	static const uint8_t kinds[] = { 1, 4, 5, 6, 7 };
	for (size_t i = 0; i < COUNT(kinds); i++)
		for (int second = 0; second < 2; second++) {
			const uint32_t raw = second ? 300 : HALF, one_size = second ? HALF : 300;
			uint8_t array[8] = { 0, 0, 0, 0, 0, 0x00, 0x56, 0x80 };       /* S1: 90 */
			const uint64_t head = 0x20ull << 32 | (uint64_t)(one_size - 1) << 18 | 3;
			for (int k = 0; k < 5; k++)
				array[k] = (uint8_t)(head >> 8 * (4 - k));
			uint8_t *const from = p + (second ? 8 : 0);
			for (uint32_t k = 0; k < raw; k++)
				from[k] = right[(second ? HALF : 0) + k] = (uint8_t)rnd(256);
			memset(right + (second ? 0 : HALF), 90, one_size);
			memcpy(p + (second ? 0 : HALF), array, 8);
			const struct kraken_block b = { p, raw + 8, HALF + 300, second ? 8 : HALF, { second ? 1 : kinds[i], second ? kinds[i] : 1 } };
			const enum kraken_why got = both("stored half", second ? "second" : "first", &b, right);
			expect("stored half", got == KRAKEN_OK, "%s, kind %d: %s", second ? "second" : "first", kinds[i], kraken_why_code(got));
		}
}

/* Two commands, one literal, and 12 bytes of input from it to the end: a copy of 16 would read past the input, though
 * the output has room for it. `both` puts the input against a closed page. */
static void test_last_literal(void)
{
	uint8_t p[32], right[8 + 1 + 117 + 117];
	const size_t n = hex("61 62 63 64 65 66 67 68 80 80 01 78 80 02 3d 3c 00 00 00 80 02 64 64", p);
	memcpy(right, "abcdefghx", 9);
	for (size_t i = 9; i < sizeof right; i++)
		right[i] = right[i - 8];
	const enum kraken_why got = both("hostile", "a literal near the input's end", &(struct kraken_block){ p, n, sizeof right, (uint32_t)n, { 5, 0 } }, right);
	expect("hostile", got == KRAKEN_OK, "a literal near the input's end: %s", kraken_why_code(got));
}

static void test_hostile(void)
{
	test_stored_halves();
	test_last_literal();
	const struct opt plain = { .excess = true, .how = { { .form = 1 }, { .stored = true }, { .stored = true }, { .stored = true }, { .stored = true } } };
	struct opt open = plain, scaled = plain;
	open.excess = false, scaled.scale = 3;
	base_half("base", &plain, base_seq, 5, KRAKEN_OK);
	base_half("base, no excess header", &open, base_seq, 5, KRAKEN_OK);
	base_half("base, scaled", &scaled, base_seq, 5, KRAKEN_OK);
	static const struct { const char *what; enum hurt hurt; int with; enum kraken_why why; } hurts[] = {
		{ "excess header bit 6", H_EXCESS_6, 0, KRAKEN_EXCESS_FORM }, { "excess too large", H_EXCESS_BIG, 0, KRAKEN_EXCESS_SIZE },
		{ "a byte more in the long lengths", H_LONG_BYTE, 0, KRAKEN_LONG_USE }, { "a byte more in the offset bits", H_OFFSET_BYTE, 0, KRAKEN_OFFSET_USE },
		{ "the same, no excess header", H_OFFSET_BYTE, 1, KRAKEN_OFFSET_USE }, { "offset code b0", H_OFFSET_CODE, 0, KRAKEN_OFFSET_CODE },
		{ "scaled offset code 80", H_OFFSET_CODE, 2, KRAKEN_OFFSET_CODE }, { "an offset missing", H_OFFSET_LESS, 0, KRAKEN_OFFSET_COUNT },
		{ "an offset left", H_OFFSET_MORE, 0, KRAKEN_OFFSET_COUNT }, { "a low part missing", H_LOW_LESS, 2, KRAKEN_OFFSET_LOW },
		{ "a length missing", H_LENGTH_LESS, 0, KRAKEN_LENGTH_COUNT }, { "a length left", H_LENGTH_MORE, 0, KRAKEN_LENGTH_COUNT },
		{ "count of long lengths", H_LONG_COUNT, 1, KRAKEN_LONG_COUNT }, { "12 zeros in a long length", H_LONG_ZEROS, 0, KRAKEN_LONG_SIZE },
		{ "a literal missing at the end", H_LITERALS_LESS, 0, KRAKEN_UNDER }, { "a literal missing for a command", H_LITERALS_CUT, 0, KRAKEN_LITERALS },
		{ "a literal left", H_LITERALS_MORE, 0, KRAKEN_OVER }, { "a byte more in a group", H_GROUP_BYTE, 0, KRAKEN_GROUP_USE },
	};
	for (size_t i = 0; i < COUNT(hurts); i++) {
		struct opt o = hurts[i].with == 0 ? plain : hurts[i].with == 1 ? open : scaled;
		o.hurt = hurts[i].hurt;
		base_half(hurts[i].what, &o, base_seq, 5, hurts[i].why);
	}
	struct seq q[5];
#define CHANGED(what, o, change, why) do { memcpy(q, base_seq, sizeof q); change; base_half(what, o, q, 5, why); } while (0)
	CHANGED("match one byte before the block", &plain, q[0].dist = 11, KRAKEN_DISTANCE);
	CHANGED("match at the block's first byte", &plain, q[0].dist = q[1].dist = q[3].dist = 10, KRAKEN_OK);
	CHANGED("match far before the block", &plain, q[2].dist = 200000, KRAKEN_DISTANCE);
	CHANGED("distance over 256 KiB", &plain, q[2].dist = 300000, KRAKEN_DISTANCE);
	struct opt far = plain;
	far.scale = 128;       /* 2 MiB + 9: 9 in the 21 bits a step has for it */
	CHANGED("scaled distance over 2 MiB", &far, q[2].dist = (1u << 21) + 9, KRAKEN_DISTANCE);
	CHANGED("scaled distance 0", &scaled, q[2].dist = 0, KRAKEN_DISTANCE);
	CHANGED("scaled distance 1", &scaled, q[2].dist = 1, KRAKEN_OK);
	CHANGED("last match one longer", &plain, q[4].match++, KRAKEN_OVER);
	CHANGED("match past the half", &plain, q[2].match += 1500, KRAKEN_OVER);

	/* the block and its halves */
	uint8_t p[200] = { 0 };
#define SIZES(n, u, f, k0, k1) &(struct kraken_block){ p, n, u, f, { k0, k1 } }
	refused("nothing to unpack", SIZES(10, 0, 10, 5, 0), KRAKEN_SIZES);
	refused("over 256 KiB", SIZES(10, BLOCK + 1, 5, 5, 5), KRAKEN_SIZES);
	refused("no input", SIZES(0, 100, 0, 5, 0), KRAKEN_SIZES);
	refused("as large packed", SIZES(100, 100, 100, 5, 0), KRAKEN_SIZES);
	refused("no first half", SIZES(100, HALF + 1, 0, 5, 5), KRAKEN_SPLIT);
	refused("no second half", SIZES(100, HALF + 1, 100, 5, 5), KRAKEN_SPLIT);
	static const uint8_t kinds[] = { 0, 2, 3, 8, 255 };
	for (size_t i = 0; i < COUNT(kinds); i++) {
		refused("first kind", SIZES(100, 1000, 100, kinds[i], 0), KRAKEN_KIND);
		refused("second kind", SIZES(100, HALF + 1, 50, 5, kinds[i]), KRAKEN_KIND);
	}
	uint8_t small[64];
	expect("hostile", kraken_unpack(scratch, SIZES(10, 64, 10, 1, 0), small, 63) == KRAKEN_SIZES, "an output one byte short");
	refused("7 bytes with matches", SIZES(5, 7, 5, 4, 0), KRAKEN_SMALL);
	refused("half of 1,000 bytes in 7", SIZES(7, 1000, 7, 4, 0), KRAKEN_RAW_CUT);
	refused("nothing after the raw bytes", SIZES(8, 1000, 8, 4, 0), KRAKEN_EXCESS_CUT);
	refused_bytes("excess header's second byte", "00 00 00 00 00 00 00 00 a0", 4, 1000, KRAKEN_EXCESS_CUT);
	refused_bytes("excess of 1 in nothing", "00 00 00 00 00 00 00 00 81", 4, 1000, KRAKEN_EXCESS_SIZE);
	refused_bytes("no literals array", "00 00 00 00 00 00 00 00 80", 4, 1000, KRAKEN_ARRAY_CUT);
	refused_bytes("array header in part 8", "00 00 00 00 00 00 00 00 81 00 00 00", 4, 1000, KRAKEN_ARRAY_CUT);
	refused_bytes("array content in part 8", "00 00 00 00 00 00 00 00 81 00 00 01 00", 4, 1000, KRAKEN_ARRAY_PLACE);
	refused_bytes("more literals than the half", "00 00 00 00 00 00 00 00 80 00 03 e9 00", 4, 1000, KRAKEN_ARRAY_LIMIT);
	refused_bytes("more commands than bytes", "00 00 00 00 00 00 00 00 80 00 00 00 00 03 e9 00", 4, 1000, KRAKEN_ARRAY_LIMIT);
	refused_bytes("offset codes without a command", "00 00 00 00 00 00 00 00 80 80 00 80 00 00 00 01 10", 4, 1000, KRAKEN_ARRAY_LIMIT);
	refused_bytes("lengths over a quarter", "00 00 00 00 00 00 00 00 80 80 00 80 00 00 00 00 80 fb", 4, 1000, KRAKEN_ARRAY_LIMIT);
	/* 1,000 bytes: 3 lengths of 258 fit, 4 do not; 501 commands of 2 bytes neither */
	refused_bytes("too many long lengths", "00 00 00 00 00 00 00 00 80 80 00 80 02 3f 3f 00 00 00 80 04 ff ff ff ff", 4, 1000, KRAKEN_OVER);
	struct buf b = { 0 };
	uint8_t zero[600] = { 0 };
	put(&b, zero, 8), put1(&b, 0x80);
	uint8_t asks[501];
	memset(asks, 0xC0, sizeof asks);       /* each asks for an offset that is not there: looked at only after their number */
	send_stored(&b, true, zero, 0), send_stored(&b, true, asks, 501), send_stored(&b, false, zero, 0), send_stored(&b, true, zero, 0);
	refused("501 commands in 1,000 bytes", &(struct kraken_block){ b.p, b.n, 1000, (uint32_t)b.n, { 4, 0 } }, KRAKEN_OVER);
	free(b.p);

	/* arrays, alone in a half */
	static const struct { const char *what, *bytes; uint32_t size; enum kraken_why why; } arrays[] = {
		{ "header of 5 cut", "20 00 00 00", 100, KRAKEN_ARRAY_CUT }, { "header of 3 cut", "a0 00", 100, KRAKEN_ARRAY_CUT }, { "header of 2 cut", "80", 100, KRAKEN_ARRAY_CUT },
		{ "stored, bit 18", "04 00 01 00", 100, KRAKEN_ARRAY_FORM }, { "stored, bit 19", "08 00 01 00", 100, KRAKEN_ARRAY_FORM },
		{ "packed as large as unpacked", "20 00 0c 00 04 00 00 00 00", 100, KRAKEN_ARRAY_FORM },
		{ "tANS", "10 00 00", 100, KRAKEN_ARRAY_TANS }, { "run lengths", "b0 00 00", 100, KRAKEN_ARRAY_RLE }, { "several arrays", "50 00 00", 100, KRAKEN_ARRAY_MULTI },
		{ "type 6", "60 00 00", 100, KRAKEN_ARRAY_TYPE }, { "type 7", "f0 00 00", 100, KRAKEN_ARRAY_TYPE },
		{ "content past the half", "a0 20 0f 01 12", 24 + 6, KRAKEN_ARRAY_PLACE }, { "larger than the half", "a0 20 0f 01 12", 23, KRAKEN_ARRAY_LIMIT },
		{ "smaller than the half", "a0 20 0f 01 12 08 84 a1 c8 90 02 00 a6 11 1e 01 06 e1", 25, KRAKEN_PLAIN_SIZE },
		{ "a byte after the array", "a0 20 0f 01 12 08 84 a1 c8 90 02 00 a6 11 1e 01 06 e1 00", 24, KRAKEN_PLAIN_SIZE },
		{ "code lengths cut", "a0 5c 02 01 12", 26, KRAKEN_CODE_CUT }, { "form 3", "a0 5c 02 c0 00", 26, KRAKEN_CODE_FORM },
		{ "count 0", "a0 58 03 00 00 00", 26, KRAKEN_CODE_COUNT }, { "w = 5", "a0 54 04 00 a8 00 00", 26, KRAKEN_CODE_WIDTH },
		{ "w = 4, length 12", "a0 48 07 00 a0 2d 80 00 00 00", 26, KRAKEN_CODE_LENGTH },
		{ "sum", "a0 54 04 00 8a 09 0a", 26, KRAKEN_CODE_SUM }, { "a symbol twice", "a0 54 04 00 82 0a 08", 26, KRAKEN_CODE_TWICE },
		{ "runs: 8 zeros in a count", "a0 48 07 48 02 ff ff ff ff ff", 26, KRAKEN_CODE_RANGE }, { "runs: past 256", "a0 48 07 40 0f ff ff ff ff ff", 26, KRAKEN_CODE_RANGE },
		{ "runs: one symbol", "a0 48 07 4d 01 00 00 00 00 00", 26, KRAKEN_CODE_COUNT }, { "runs: 21 zeros in a length", "a0 48 07 4c 00 00 08 00 00 00", 26, KRAKEN_CODE_LENGTH },
		{ "newer: 21 zeros in a length", "a0 48 07 80 10 00 00 40 00 00", 26, KRAKEN_CODE_LENGTH },
		{ "newer: 8 zeros in a gap", "a0 48 07 80 17 00 80 00 00 00", 26, KRAKEN_CODE_RANGE },
		{ "newer: a gap past 255", "a0 48 07 80 17 01 ff 00 00 00", 26, KRAKEN_CODE_RANGE },
		{ "newer: a run of every symbol, one more to come", "a0 48 07 80 1b 60 00 00 00 00", 26, KRAKEN_CODE_RANGE },
		{ "group cut", "a0 48 07 01 12 08 84 a1 c8 90", 26, KRAKEN_GROUP_CUT }, { "group of one byte", "a0 44 08 01 12 08 84 a1 c8 90 00", 26, KRAKEN_GROUP_CUT },
		{ "first stream past its group", "a0 20 0f 01 12 08 84 a1 c8 90 07 00 a6 11 1e 01 06 e1", 24, KRAKEN_GROUP_CUT },
		{ "first stream one byte long", "a0 20 0f 01 12 08 84 a1 c8 90 01 00 a6 11 1e 01 06 e1", 24, KRAKEN_GROUP_USE },
		{ "two groups: L cut", "c0 40 09 01 12 08 84 a1 c8 90 00 00", 26, KRAKEN_GROUP_SPLIT },
		{ "two groups: L = 1", "c0 58 1a 01 12 08 84 a1 c8 90 01 00 00 02 00 a6 11 1e 01 06 e1 02 00 e6 08 a2 03 0c b1", 49, KRAKEN_GROUP_SPLIT },
		{ "two groups: one byte for the second", "c0 58 1a 01 12 08 84 a1 c8 90 0f 00 00 02 00 a6 11 1e 01 06 e1 02 00 e6 08 a2 03 0c b1", 49, KRAKEN_GROUP_SPLIT },
		{ "two groups: L of 16 MiB", "c0 58 1a 01 12 08 84 a1 c8 90 08 00 ff 02 00 a6 11 1e 01 06 e1 02 00 e6 08 a2 03 0c b1", 49, KRAKEN_GROUP_SPLIT },
	};
	for (size_t i = 0; i < COUNT(arrays); i++)
		refused_bytes(arrays[i].what, arrays[i].bytes, 1, arrays[i].size, arrays[i].why);
	for (int w = 0; w < KRAKEN_WHYS; w++) {
		expect("hostile", seen[w], "no input was refused with %s", kraken_why_code((enum kraken_why)w));
		expect("hostile", !w || !strncmp(kraken_why_code((enum kraken_why)w), "kraken-", 7), "reason %d has no code", w);
	}
}

/* ---- 5 and 6. cut and noise ---- */

static void test_cut(void)
{
	int cuts = 0, blocks = 0, large = 0;
	for (int i = 0; i < nkept; i++) {
		const struct block *const k = &kept[i];
		const bool two = k->b.unpacked > HALF;
		if ((two && large == 2) || (!two && (blocks - large == 12 || k->b.unpacked > 6000)) || (two && k->b.size > 90000))
			continue;
		struct kraken_block b = k->b;
		/* two large ones: at every byte of the last 300, and one in 97 before */
		for (b.size = 1; b.size < k->b.size; b.size += two && b.size + 300 < k->b.size ? 97 : 1, cuts++) {
			if (!two)
				b.first = (uint32_t)b.size;
			const enum kraken_why why = both("cut", "a cut", &b, NULL);
			expect("cut", why != KRAKEN_OK, "block %d of %zu bytes unpacks from %zu", i, k->b.size, b.size);
		}
		blocks++, large += two;
	}
	expect("cut", large == 2 && blocks == 14, "%d blocks, %d large: not the ones meant", blocks, large);
	printf("[kraken] cut: %d cuts of %d blocks, all refused\n", cuts, blocks);
}

static void test_noise(void)
{
	int n = 0, refusals = 0, same = 0, wrong = 0;
	static uint8_t p[BLOCK];
	for (int t = 0; t < 40000; t++) {
		const struct block *const k = &kept[rnd((uint32_t)nkept)];
		if (k->b.unpacked > 20000 && rnd(60))
			continue;
		struct kraken_block b = k->b;
		memcpy(p, b.packed, b.size);
		b.packed = p;
		const uint32_t kind = rnd(10);
		for (uint32_t i = 0; i < b.size && kind == 9; i++)
			p[i] = (uint8_t)rnd(256);
		for (uint32_t i = 1 + rnd(4); i-- && kind < 8;)
			p[rnd(3) ? rnd((uint32_t)b.size) : rnd(b.size < 40 ? (uint32_t)b.size : 40)] ^= (uint8_t)(rnd(2) ? 1u << rnd(8) : 1 + rnd(255));
		if (kind == 8) {
			b.kind[rnd(2)] = (uint8_t)rnd(8);
			b.first += rnd(5) - 2;
			b.unpacked += rnd(5) - 2;
		}
		const enum kraken_why why = one(&b, t & 1);
		n++;
		if (why)
			refusals++;
		else if (b.unpacked == k->b.unpacked && !memcmp(decoded, k->right, b.unpacked))
			same++;
		else
			wrong++;
	}
	expect("noise", refusals && wrong, "%d refused, %d wrong: the damage did nothing", refusals, wrong);
	printf("[kraken] noise: %d damaged blocks: %d refused, %d with the right bytes, %d with wrong ones\n", n, refusals, same, wrong);
}

/* ---- 7 and 8. threads and controls: plain memory ---- */

/* How many of the kept blocks come out right. A block's length before the output: a broken rule may read there. */
static int right_ones(struct kraken_scratch *s)
{
	uint8_t *const before = calloc(2, BLOCK), *const out = before + BLOCK;
	int n = 0;
	for (int i = 0; i < nkept; i++)
		n += kraken_unpack(s, &kept[i].b, out, BLOCK) == KRAKEN_OK && !memcmp(out, kept[i].right, kept[i].b.unpacked);
	free(before);
	return n;
}

static void *thread(void *arg)
{
	struct kraken_scratch *const s = malloc(sizeof *s);
	*(int *)arg = 0;
	for (int i = 0; i < 3; i++)
		*(int *)arg += right_ones(s);
	free(s);
	return NULL;
}

static void test_threads(void)
{
	pthread_t t[4];
	int n[4];
	for (int i = 0; i < 4; i++)
		if (pthread_create(&t[i], NULL, thread, &n[i]))
			abort();
	for (int i = 0; i < 4; i++) {
		pthread_join(t[i], NULL);
		expect("threads", n[i] == 3 * nkept, "thread %d: %d of %d", i, n[i], 3 * nkept);
	}
}

static uint8_t *control_out;
static void damaged_opens(const char *what, unsigned control, enum hurt hurt, uint32_t dist, enum kraken_why without)
{
	const struct opt o = { .excess = true, .hurt = hurt, .how = { { .form = 1 }, { .stored = true }, { .stored = true }, { .stored = true }, { .stored = true } } };
	static uint8_t all[BASE];
	struct seq q[5];
	struct buf b = { 0 };
	memcpy(q, base_seq, sizeof q);
	q[0].dist = dist;
	for (int i = 0; i < BASE; i++)
		all[i] = (uint8_t)(i % 9);
	send_half(&b, &o, all, 0, BASE, q, 5);
	const struct kraken_block k = { b.p, b.n, BASE, (uint32_t)b.n, { 5, 0 } };
	const enum kraken_why good = kraken_unpack(scratch, &k, control_out, BASE);
	kraken_controls = control;
	const enum kraken_why bad = kraken_unpack(scratch, &k, control_out, BASE);
	kraken_controls = 0;
	expect("control", good == without && bad == KRAKEN_OK, "%s: %s, and %s without the check", what, kraken_why_code(good), kraken_why_code(bad));
	free(b.p);
}

static void test_controls(void)
{
	static const struct { const char *what; unsigned bit; } c[] = {
		{ "streams A, C, B", KRAKEN_C_SWAP_BC }, { "differences taken as raw", KRAKEN_C_RAW }, { "only the last ones as raw", KRAKEN_C_RAW_TAIL },
		{ "first offset from the backward reader", KRAKEN_C_OFFSET_BACK }, { "first long length from it", KRAKEN_C_LONG_BACK }, { "length value + 2", KRAKEN_C_LENGTH_2 },
		{ "the match's length first", KRAKEN_C_MATCH_FIRST }, { "recent offset not moved", KRAKEN_C_NO_FRONT }, { "recent offsets kept", KRAKEN_C_KEEP },
		{ "literals with the new offset", KRAKEN_C_NEW_OFFSET }, { "8 raw bytes in both halves", KRAKEN_C_RAW8_TWICE }, { "runs from 33", KRAKEN_C_RUNS_33 },
		{ "newer form from 34", KRAKEN_C_NEWER_34 }, { "equal lengths by value", KRAKEN_C_BY_VALUE },
	};
	expect("control", right_ones(scratch) == nkept, "the kept blocks do not unpack without a switch");
	for (size_t i = 0; i < COUNT(c); i++) {
		kraken_controls = c[i].bit;
		const int n = right_ones(scratch);
		kraken_controls = 0;
		expect("control", n < nkept, "%s: no block noticed", c[i].what);
		printf("[kraken] control: %s: %d of %d blocks wrong or refused\n", c[i].what, nkept - n, nkept);
	}
	control_out = (uint8_t *)malloc(BASE + 128) + 64;
	damaged_opens("a distance before the block", KRAKEN_C_NO_DISTANCE, H_NONE, 11, KRAKEN_DISTANCE);
	damaged_opens("a byte left in the offset bits", KRAKEN_C_NO_USE, H_OFFSET_BYTE, 9, KRAKEN_OFFSET_USE);
	damaged_opens("a byte left in the long lengths", KRAKEN_C_NO_USE, H_LONG_BYTE, 9, KRAKEN_LONG_USE);
	damaged_opens("a byte left in a group", KRAKEN_C_NO_USE, H_GROUP_BYTE, 9, KRAKEN_GROUP_USE);
	free(control_out - 64);
	uint8_t p[8], sym[256], len[256];
	unsigned n;
	size_t bits;
	const size_t size = hex("00 8a 09 0a", p);
	kraken_controls = KRAKEN_C_NO_SUM;
	expect("control", kraken_test_lengths(p, size, &n, sym, len, &bits) == KRAKEN_OK, "a code that is not complete, without the check");
	kraken_controls = 0;
}

/* ---- speed ---- */

/* Greedy matches of 4 bytes or more in the block, by a chain of the places with the same 4 bytes. */
static size_t parse(const uint8_t *all, uint32_t pos, uint32_t size, struct seq *q, int32_t *head, int32_t *chain)
{
	const uint32_t end = pos + size;
	uint32_t r[3] = { 8, 8, 8 }, at = pos ? pos : 8, from = at, filled = pos;
	size_t n = 0;
#define KEY(i) ((all[i] | (uint32_t)all[(i) + 1] << 8 | (uint32_t)all[(i) + 2] << 16 | (uint32_t)all[(i) + 3] << 24) * 2654435761u >> 16)
	while (at + 4 <= end) {
		for (; filled < at; filled++)
			chain[filled] = head[KEY(filled)], head[KEY(filled)] = (int32_t)filled;
		struct seq best = { 0 };
		for (unsigned k = 0; k < 3; k++) {
			uint32_t m = 0;
			while (at + m < end && all[at + m] == all[at + m - r[k]])
				m++;
			if (m >= 3 && m > best.match)
				best = (struct seq){ 0, m, r[k], k };
		}
		int32_t i = head[KEY(at)];
		for (int tries = 32; i >= 0 && tries--; i = chain[i]) {
			uint32_t m = 0;
			while (at + m < end && all[at + m] == all[(uint32_t)i + m])
				m++;
			if (at - (uint32_t)i >= 8 && m >= 4 && m > best.match + 1)
				best = (struct seq){ 0, m, at - (uint32_t)i, 3 };
		}
		if (!best.match) {
			at++;
			continue;
		}
		best.run = at - from;
		to_front(r, best.which, best.dist);
		at += best.match;
		from = at;
		q[n++] = best;
	}
	return n;
}

static double seconds(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

static int speed(int files, char **name)
{
	static struct seq q[HALF];
	static int32_t head[65536], chain[BLOCK];
	uint8_t *const out = malloc(BLOCK);
	for (int f = 0; f < files; f++) {
		FILE *const in = fopen(name[f], "rb");
		struct block *k = NULL;
		int n = 0, stored = 0;
		size_t got, whole = 0, packed = 0, commands = 0;
		if (!in)
			return perror(name[f]), 2;
		for (uint8_t *p; got = fread(p = malloc(BLOCK), 1, BLOCK, in), got >= 16; n++) {
			k = realloc(k, (size_t)(n + 1) * sizeof *k);
			k[n] = (struct block){ .right = p, .b = { .unpacked = (uint32_t)got } };
			memset(head, -1, sizeof head);
			for (uint32_t pos = 0; pos < got; pos += HALF) {
				const uint32_t h = got - pos < HALF ? (uint32_t)got - pos : HALF;
				const struct opt o = { .excess = true, .how = { { .form = 1 }, { .form = 1 }, { .form = 1 }, { .form = 1 }, { .form = 1 } } };
				const size_t nq = parse(p, pos, h, q, head, chain);
				send_half(&k[n].packed, &o, p, pos, h, q, nq);
				k[n].b.kind[pos != 0] = 5;
				if (!pos)
					k[n].b.first = (uint32_t)k[n].packed.n;
				commands += nq;
			}
			k[n].b.packed = k[n].packed.p, k[n].b.size = k[n].packed.n;
			if (k[n].b.size >= got) {
				stored++, n--;
				continue;
			}
			whole += got, packed += k[n].b.size;
			if (kraken_unpack(scratch, &k[n].b, out, BLOCK) || memcmp(out, p, got))
				return printf("[bad] %s: block %d does not come back\n", name[f], n), 1;
		}
		fclose(in);
		double best = 1e9;
		for (const double start = seconds(); n && seconds() - start < 3;) {
			const double t = seconds();
			for (int i = 0; i < n; i++)
				kraken_unpack(scratch, &k[i].b, out, BLOCK);
			const double d = seconds() - t;
			best = d < best ? d : best;
		}
		if (n)
			printf("[kraken] speed: %s: %d blocks (%d more did not get smaller), %zu bytes from %zu (%.2f to 1), %.1f bytes a command: %.0f MB/s\n",
			       name[f], n, stored, whole, packed, (double)whole / (double)packed, (double)whole / (double)(commands ? commands : 1), (double)whole / best / 1e6);
	}
	return 0;
}

#ifdef TEST_KRAKEN_ENCODER
/* test_pkg_files.c's use of the encoder: this file is then linked without its main. A block of 16 bytes to 256 KiB;
 * 0 when it does not get smaller. room for the packed block: size bytes. */
size_t test_kraken_pack(const uint8_t *p, uint32_t size, uint8_t *to, uint32_t *first, uint8_t kind[2]);
size_t test_kraken_pack(const uint8_t *p, uint32_t size, uint8_t *to, uint32_t *first, uint8_t kind[2])
{
	static struct seq q[HALF];
	static int32_t head[65536], chain[BLOCK];
	const struct opt o = { .excess = true, .how = { { .form = 1 }, { .form = 1 }, { .form = 1 }, { .form = 1 }, { .form = 1 } } };
	struct buf b = { 0 };
	memset(head, -1, sizeof head);
	kind[1] = 0;
	for (uint32_t pos = 0; pos < size; pos += HALF) {
		const uint32_t h = size - pos < HALF ? size - pos : HALF;
		send_half(&b, &o, p, pos, h, q, parse(p, pos, h, q, head, chain));
		kind[pos != 0] = pos ? 4 : 5;
		if (!pos)
			*first = (uint32_t)b.n;
	}
	const size_t n = b.n < size ? b.n : 0;
	if (n)
		memcpy(to, b.p, n);
	free(b.p);
	return n;
}
#else
int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	scratch = calloc(1, sizeof *scratch);
	fence_in = fence(), fence_out = fence();
	if (!scratch)
		return 2;
	if (argc > 2 && !strcmp(argv[1], "--speed"))
		return speed(argc - 2, argv + 2);
	test_vectors();
	test_codes();
	test_blocks();
	test_hostile();
	test_cut();
	test_noise();
	test_threads();
	test_controls();
	printf("[kraken] %d checks, %d bad\n", checks, fails);
	return fails != 0;
}
#endif
