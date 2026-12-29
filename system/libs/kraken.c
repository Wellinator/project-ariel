/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - one Kraken block of a PS5 package, unpacked (kraken.h). "S n" is section n of
 * research/kraken-spec.md, the only source of the format here.
 *
 * A half with matches goes through four stages, and only the last one writes to the output:
 *   parts     its arrays, unpacked into the scratch (a stored one is used where it is)
 *   numbers   the distances and the lengths, from their codes and bits
 *   plan      each command resolved to (literals, match, distance) and all of them checked together
 *   play      the copies, which then need no check but the room for a wide one
 */
#include "kraken.h"

#include <assert.h>
#include <stdbool.h>
#include <string.h>

#ifdef KRAKEN_CONTROLS
unsigned kraken_controls;
#define CONTROL(name) (kraken_controls & KRAKEN_C_##name)
#else
#define CONTROL(name) 0
#endif

#define TRY(call) do { const enum kraken_why why_ = (call); if (why_ != KRAKEN_OK) return why_; } while (0)

enum { CODE_BITS = 11, CODE_SPACE = 1 << CODE_BITS, WIDE = 32 };

const char *kraken_why_code(enum kraken_why w)
{
	static const char *const codes[] = {
#define CODE(name, code, text) code,
		KRAKEN_REASONS(CODE)
	};
	return (unsigned)w < KRAKEN_WHYS ? codes[w] : "kraken-unknown";
}

const char *kraken_why_text(enum kraken_why w)
{
	static const char *const texts[] = {
#define TEXT(name, code, text) text,
		KRAKEN_REASONS(TEXT)
	};
	return (unsigned)w < KRAKEN_WHYS ? texts[w] : "unknown reason";
}

/* ---- bits (S 2) ---- */

/* A reader is a range and the number of bits taken from it; each look loads the eight bytes at that place again.
 * It may pass the end: it then sees zeros and still counts, and its user compares the count with the range. */
struct bits {
	const uint8_t *p;
	size_t size, taken;
};
enum way { FORWARD, BACKWARD };      /* the order of the bytes, never of the bits in one */

/* Written out so that the compiler sees one load (and a byte swap) and any machine gives the same number. */
static inline uint64_t load_le(const uint8_t *p)
{
	return (uint64_t)p[0] | (uint64_t)p[1] << 8 | (uint64_t)p[2] << 16 | (uint64_t)p[3] << 24 |
	       (uint64_t)p[4] << 32 | (uint64_t)p[5] << 40 | (uint64_t)p[6] << 48 | (uint64_t)p[7] << 56;
}

static inline uint64_t load_be(const uint8_t *p)
{
	return (uint64_t)p[7] | (uint64_t)p[6] << 8 | (uint64_t)p[5] << 16 | (uint64_t)p[4] << 24 |
	       (uint64_t)p[3] << 32 | (uint64_t)p[2] << 40 | (uint64_t)p[1] << 48 | (uint64_t)p[0] << 56;
}

static inline bool eight_left(const struct bits *r)
{
	return (r->taken >> 3) + 8 <= r->size;
}

/* The next bytes in reading order, zeros after the last. */
static void last_bytes(const struct bits *r, enum way way, uint8_t t[8])
{
	const size_t from = r->taken >> 3;
	memset(t, 0, 8);
	for (size_t k = 0; k < 8 && from + k < r->size; k++)
		t[k] = way == FORWARD ? r->p[from + k] : r->p[r->size - 1 - from - k];
}

/* At least 57 bits: read high first, the next one is bit 63 ... */
static inline uint64_t look_high(const struct bits *r, enum way way)
{
	const size_t from = r->taken >> 3;
	uint8_t t[8];
	uint64_t w;
	if (eight_left(r)) {
		w = way == FORWARD ? load_be(r->p + from) : load_le(r->p + r->size - from - 8);
	} else {
		last_bytes(r, way, t);
		w = load_be(t);
	}
	return w << (r->taken & 7);
}

/* ... and read low first, bit 0. Only with eight bytes left. */
static inline uint64_t look_low(const struct bits *r, enum way way)
{
	const size_t from = r->taken >> 3;
	return (way == FORWARD ? load_le(r->p + from) : load_be(r->p + r->size - from - 8)) >> (r->taken & 7);
}

static inline uint32_t field(struct bits *r, enum way way, unsigned n)      /* n: 0 to 32 */
{
	const uint64_t w = look_high(r, way);
	r->taken += n;
	return (uint32_t)(w >> 1 >> (63 - n));
}

/* Zero bits closed by a 1, both taken. More than `most` zeros (32 at most): most + 1. */
static unsigned zeros(struct bits *r, enum way way, unsigned most)
{
	const uint64_t w = look_high(r, way);
	unsigned n = 0;
	while (n <= most && !(w >> (63 - n) & 1))
		n++;
	r->taken += n + (n <= most);
	return n;
}

static inline size_t bytes_used(const struct bits *r)
{
	return (r->taken + 7) >> 3;
}

/* ---- code lengths (S 5.3) ---- */

struct lengths {
	unsigned n;
	uint8_t sym[256], len[256];      /* in the order they were sent */
};

static inline int zigzag(unsigned v)
{
	return v & 1 ? -(int)(v / 2) - 1 : (int)(v / 2);
}

static enum kraken_why lengths_sparse(struct bits *r, struct lengths *l)
{
	bool seen[256] = { false };
	l->n = field(r, FORWARD, 8);
	if (!l->n)
		return KRAKEN_CODE_COUNT;
	if (l->n == 1) {
		l->sym[0] = (uint8_t)field(r, FORWARD, 8);
		l->len[0] = 0;
		return KRAKEN_OK;
	}
	const unsigned width = field(r, FORWARD, 3);
	if (width > 4)
		return KRAKEN_CODE_WIDTH;
	for (unsigned i = 0; i < l->n; i++) {
		const uint8_t sym = (uint8_t)field(r, FORWARD, 8);
		const unsigned len = field(r, FORWARD, width) + 1;
		if (len > CODE_BITS)
			return KRAKEN_CODE_LENGTH;
		if (seen[sym])
			return KRAKEN_CODE_TWICE;
		seen[sym] = true;
		l->sym[i] = sym;
		l->len[i] = (uint8_t)len;
	}
	return KRAKEN_OK;
}

static enum kraken_why lengths_runs(struct bits *r, struct lengths *l)
{
	const unsigned low = field(r, FORWARD, 2);
	bool run = field(r, FORWARD, 1);
	int average = CONTROL(RUNS_33) ? 33 : 32;
	l->n = 0;
	for (unsigned value = 0; value < 256; run = !run) {
		const unsigned z = zeros(r, FORWARD, 7);
		if (z > 7)
			return KRAKEN_CODE_RANGE;
		const unsigned count = (2u << z) - 1 + field(r, FORWARD, z + 1);
		if (count > 256 - value)
			return KRAKEN_CODE_RANGE;
		const unsigned stop = value + count;
		if (!run)
			value = stop;
		while (value < stop) {
			const unsigned q = zeros(r, FORWARD, 20 >> low);
			if (q > 20u >> low)
				return KRAKEN_CODE_LENGTH;
			const int len = (average + 2) / 4 + zigzag(q << low | field(r, FORWARD, low));
			if (len < 1 || len > CODE_BITS)
				return KRAKEN_CODE_LENGTH;
			average = len + (3 * average + 2) / 4;
			l->sym[l->n] = (uint8_t)value++;
			l->len[l->n++] = (uint8_t)len;
		}
	}
	return l->n > 1 ? KRAKEN_OK : KRAKEN_CODE_COUNT;
}

/* How many range values follow: one of 2 * min(n, 257 - n), in truncated binary. */
static unsigned range_values(struct bits *r, unsigned n)
{
	if (n == 256)
		return 0;
	const unsigned many = 2 * (n < 257 - n ? n : 257 - n);
	unsigned wide = 0;
	while (1u << wide < many)
		wide++;
	const unsigned spare = (1u << wide) - many;
	const unsigned v = field(r, FORWARD, wide - 1);
	return v < spare ? v : v * 2 + field(r, FORWARD, 1) - spare;
}

static enum kraken_why lengths_newer(struct bits *r, struct lengths *l)
{
	uint8_t range[256];
	const unsigned low = field(r, FORWARD, 2);
	l->n = field(r, FORWARD, 8) + 1;
	const unsigned nr = range_values(r, l->n);
	for (unsigned i = 0; i < l->n; i++) {
		const unsigned q = zeros(r, FORWARD, 20);
		if (q > 20)
			return KRAKEN_CODE_LENGTH;
		l->len[i] = (uint8_t)q;
	}
	/* gaps and runs in turn, a gap the last of them: counted from the end, the odd ones are gaps */
	for (unsigned i = 0; i < nr; i++) {
		const unsigned most = (nr - i) & 1 ? 7 : 8;
		const unsigned g = zeros(r, FORWARD, most);
		if (g > most)
			return KRAKEN_CODE_RANGE;
		range[i] = (uint8_t)g;
	}
	int sum = CONTROL(NEWER_34) ? 34 : 30;
	for (unsigned i = 0; i < l->n; i++) {
		const int change = zigzag((unsigned)l->len[i] << low | field(r, FORWARD, low));
		const int len = sum / 4 + 1 + change;
		if (len < 1 || len > CODE_BITS)
			return KRAKEN_CODE_LENGTH;
		sum += change;
		l->len[i] = (uint8_t)len;
	}
	unsigned value = 0, placed = 0;
	for (unsigned i = 0; i <= nr; i++) {
		unsigned run = l->n - placed;                 /* after the last range value: all that are left */
		if (i < nr) {
			const unsigned g = range[i];
			if ((nr - i) & 1) {
				value += (2u << g) - 1 + field(r, FORWARD, g + 1);
				if (value > 255)
					return KRAKEN_CODE_RANGE;
				continue;
			}
			const unsigned count = (1u << g) + field(r, FORWARD, g);
			if (count >= run)
				return KRAKEN_CODE_RANGE;
			run = count;
		}
		if (run > 256 - value)
			return KRAKEN_CODE_RANGE;
		while (run--)
			l->sym[placed++] = (uint8_t)value++;
	}
	return KRAKEN_OK;
}

static enum kraken_why read_lengths(struct bits *r, struct lengths *l)
{
	enum kraken_why why = KRAKEN_CODE_FORM;
	switch (field(r, FORWARD, 2)) {
	case 0: why = lengths_sparse(r, l); break;
	case 1: why = lengths_runs(r, l); break;
	case 2: why = lengths_newer(r, l); break;
	}
	/* what was read past the end is zeros: whatever they led to, the reason is the end */
	return r->taken > 8 * r->size ? KRAKEN_CODE_CUT : why;
}

/* ---- Huffman arrays (S 5) ---- */

static unsigned mirrored(unsigned v)      /* CODE_BITS bits, the other way round */
{
	v = (v & 0x5555) << 1 | (v >> 1 & 0x5555);
	v = (v & 0x3333) << 2 | (v >> 2 & 0x3333);
	v = (v & 0x0F0F) << 4 | (v >> 4 & 0x0F0F);
	return ((v & 0xFF) << 8 | v >> 8) >> (16 - CODE_BITS);
}

/* code[the next 11 bits, the first in bit 0] = symbol << 8 | length (S 5.2). */
static enum kraken_why make_code(const struct lengths *l, uint16_t code[CODE_SPACE])
{
	unsigned share[CODE_BITS + 1] = { 0 }, from[CODE_BITS + 1], sum = 0;
	for (unsigned i = 0; i < l->n; i++)
		share[l->len[i]] += CODE_SPACE >> l->len[i];
	for (unsigned len = 1; len <= CODE_BITS; len++) {
		from[len] = sum;
		sum += share[len];
	}
	if (sum != CODE_SPACE && !(CONTROL(NO_SUM) && sum < CODE_SPACE))
		return KRAKEN_CODE_SUM;
	for (unsigned i = 0; i < l->n; i++) {
		const unsigned len = l->len[i];
		unsigned at = from[len];
		from[len] += CODE_SPACE >> len;
		if (CONTROL(BY_VALUE)) {
			at = 0;
			for (unsigned k = 0; k < l->n; k++)
				if (l->len[k] < len || (l->len[k] == len && l->sym[k] < l->sym[i]))
					at += CODE_SPACE >> l->len[k];
		}
		for (at = mirrored(at); at < CODE_SPACE; at += 1u << len)
			code[at] = (uint16_t)(l->sym[i] << 8 | len);
	}
	return KRAKEN_OK;
}

/* One symbol; the lengths taken add up in the low byte of *sum (5 x 11 at most between two loads). */
static inline uint8_t symbol(const uint16_t *code, uint64_t *w, unsigned *sum)
{
	const unsigned e = code[*w & (CODE_SPACE - 1)];
	*w >>= e & 63;
	*sum += e & 63;
	return (uint8_t)(e >> 8);
}

static uint8_t last_symbol(const uint16_t *code, struct bits *r, enum way way)
{
	uint8_t t[8];
	last_bytes(r, way, t);
	const unsigned e = code[load_le(t) >> (r->taken & 7) & (CODE_SPACE - 1)];
	r->taken += e & 63;
	return (uint8_t)(e >> 8);
}

/* Three streams, a symbol from each in turn (S 5.4). */
static enum kraken_why group(const uint16_t *code, const uint8_t *p, size_t size, uint8_t *out, uint32_t n)
{
	if (size < 2 || (size_t)(p[0] | p[1] << 8) > size - 2)
		return KRAKEN_GROUP_CUT;
	struct bits a = { p + 2, (size_t)(p[0] | p[1] << 8), 0 };
	struct bits b = { a.p + a.size, size - 2 - a.size, 0 }, c = b;
	const unsigned second = CONTROL(SWAP_BC) ? 2 : 1, third = 3 - second;
	uint32_t i = 0;
	while (n - i >= 15 && eight_left(&a) && eight_left(&b) && eight_left(&c)) {
		uint64_t wa = look_low(&a, FORWARD), wb = look_low(&b, BACKWARD), wc = look_low(&c, FORWARD);
		unsigned ta = 0, tb = 0, tc = 0;
#define TURN(k) \
		out[i + 3 * (k)] = symbol(code, &wa, &ta); \
		out[i + 3 * (k) + second] = symbol(code, &wb, &tb); \
		out[i + 3 * (k) + third] = symbol(code, &wc, &tc);
		TURN(0) TURN(1) TURN(2) TURN(3) TURN(4)
#undef TURN
		a.taken += ta, b.taken += tb, c.taken += tc;
		i += 15;
	}
	for (; i < n; i++) {
		const unsigned turn = i % 3;
		out[i] = !turn ? last_symbol(code, &a, FORWARD) :
		         turn == second ? last_symbol(code, &b, BACKWARD) : last_symbol(code, &c, FORWARD);
	}
	if ((bytes_used(&a) != a.size || bytes_used(&b) + bytes_used(&c) != b.size) && !CONTROL(NO_USE))
		return KRAKEN_GROUP_USE;
	return KRAKEN_OK;
}

static enum kraken_why huffman(uint16_t code[CODE_SPACE], bool two, const uint8_t *p, size_t size, uint8_t *out, uint32_t n)
{
	struct bits r = { p, size, 0 };
	struct lengths l;
	TRY(read_lengths(&r, &l));
	if (l.n == 1) {
		memset(out, l.sym[0], n);
		return KRAKEN_OK;
	}
	TRY(make_code(&l, code));
	p += bytes_used(&r);
	size -= bytes_used(&r);
	if (!two)
		return group(code, p, size, out, n);
	if (size < 3)
		return KRAKEN_GROUP_SPLIT;
	const size_t one = (size_t)(p[0] | p[1] << 8 | (uint32_t)p[2] << 16);
	p += 3;
	size -= 3;
	if (one < 2 || size < 2 || one > size - 2)
		return KRAKEN_GROUP_SPLIT;
	TRY(group(code, p, one, out, (n + 1) / 2));
	return group(code, p + one, size - one, out + (n + 1) / 2, n / 2);
}

/* ---- arrays (S 4) ---- */

struct span {
	const uint8_t *p, *end;
};
struct array {
	const uint8_t *p;
	uint32_t n;
};

static inline size_t left(const struct span *in)
{
	return (size_t)(in->end - in->p);
}

/* The array at in->p, which moves past it. a->p: `into`, or the input itself when the array is stored. */
static enum kraken_why read_array(uint16_t *code, struct span *in, uint8_t *into, uint32_t limit, struct array *a)
{
	if (!left(in))
		return KRAKEN_ARRAY_CUT;
	const bool brief = in->p[0] >> 7;
	const unsigned type = in->p[0] >> 4 & 7;
	switch (type) {
	case 1: return KRAKEN_ARRAY_TANS;
	case 3: return KRAKEN_ARRAY_RLE;
	case 5: return KRAKEN_ARRAY_MULTI;
	case 6: case 7: return KRAKEN_ARRAY_TYPE;
	}
	const unsigned head = type ? (brief ? 3 : 5) : (brief ? 2 : 3);
	if (left(in) < head)
		return KRAKEN_ARRAY_CUT;
	uint64_t v = 0;
	for (unsigned i = 0; i < head; i++)
		v = v << 8 | in->p[i];
	in->p += head;
	uint32_t packed;
	if (!type) {
		packed = a->n = (uint32_t)(v & (brief ? 0xFFF : 0x3FFFF));
		if (!brief && v >> 18 & 3)
			return KRAKEN_ARRAY_FORM;
	} else if (brief) {
		packed = (uint32_t)(v & 0x3FF);
		a->n = (uint32_t)(v >> 10 & 0x3FF) + packed + 1;
	} else {
		packed = (uint32_t)(v & 0x3FFFF);
		a->n = (uint32_t)(v >> 18 & 0x3FFFF) + 1;
		if (packed >= a->n)
			return KRAKEN_ARRAY_FORM;
	}
	if (a->n > limit)
		return KRAKEN_ARRAY_LIMIT;
	if (packed > left(in))
		return KRAKEN_ARRAY_PLACE;
	const uint8_t *const p = in->p;
	in->p += packed;
	a->p = type ? into : p;
	return type ? huffman(code, type == 4, p, packed, into, a->n) : KRAKEN_OK;
}

/* ---- a half with matches (S 6) ---- */

struct parts {
	struct array literals, commands, offsets, lows, lengths;
	unsigned scale;                  /* 0: plain offsets */
	bool excess;
	struct bits near[2], far[2];     /* by enum way: the offset bits (part 7), the long lengths (part 8) */
	const uint8_t *readable;         /* literals.p may be read up to here */
};

static enum kraken_why read_parts(struct kraken_scratch *s, struct span in, uint32_t size, struct parts *h)
{
	size_t excess = 0;
	if (!left(&in))
		return KRAKEN_EXCESS_CUT;
	h->excess = in.p[0] >> 7;
	h->readable = in.end;
	if (h->excess) {
		const unsigned x = *in.p++;
		if (x & 0x40)
			return KRAKEN_EXCESS_FORM;
		excess = x & 31;
		if (x & 0x20) {
			if (!left(&in))
				return KRAKEN_EXCESS_CUT;
			excess = 32 + (excess | (size_t)*in.p++ << 5);
		}
		if (excess > left(&in))
			return KRAKEN_EXCESS_SIZE;
		in.end -= excess;
	}
	TRY(read_array(s->code, &in, s->literals, size, &h->literals));
	if (h->literals.p == s->literals)
		h->readable = s->literals + sizeof s->literals;
	TRY(read_array(s->code, &in, s->commands, size, &h->commands));
	if (h->commands.n > size / 2)                  /* each writes 2 bytes or more */
		return KRAKEN_OVER;
	h->scale = left(&in) && in.p[0] >> 7 ? *in.p++ - 127u : 0;
	TRY(read_array(s->code, &in, s->offsets, h->commands.n, &h->offsets));
	if (h->scale > 1) {
		TRY(read_array(s->code, &in, s->lows, h->offsets.n, &h->lows));
		if (h->lows.n != h->offsets.n)
			return KRAKEN_OFFSET_LOW;
	}
	TRY(read_array(s->code, &in, s->lengths, size / 4, &h->lengths));
	h->near[FORWARD] = h->near[BACKWARD] = (struct bits){ in.p, left(&in), 0 };
	h->far[FORWARD] = h->far[BACKWARD] = (struct bits){ in.end, excess, 0 };
	return KRAKEN_OK;
}

static bool all_used(const struct bits r[2])
{
	return bytes_used(&r[FORWARD]) + bytes_used(&r[BACKWARD]) == r->size || CONTROL(NO_USE);
}

/* As many offsets and lengths as the commands ask for: after this none can be missing or left. */
static enum kraken_why same_counts(const struct parts *h)
{
	uint32_t offsets = 0, lengths = 0;
	for (uint32_t i = 0; i < h->commands.n; i++) {
		const unsigned c = h->commands.p[i];
		offsets += c >> 6 == 3;
		lengths += (c & 3) == 3;
		lengths += (c >> 2 & 15) == 15;
	}
	return offsets != h->offsets.n ? KRAKEN_OFFSET_COUNT : lengths != h->lengths.n ? KRAKEN_LENGTH_COUNT : KRAKEN_OK;
}

/* S 6.4. Unsigned, and too large for a block or 0 when it is wrong; the caller looks. */
static inline uint32_t plain_distance(struct bits *r, enum way way, unsigned c)
{
	const unsigned n = (c >> 4) + 4;
	return (((1u << n) + field(r, way, n)) << 4) + (c & 15) - 248;
}

static inline uint32_t scaled_distance(struct bits *r, enum way way, unsigned c, unsigned scale, unsigned low)
{
	const unsigned n = c >> 3;
	return (((8 + (c & 7)) << n) + field(r, way, n) - 8) * scale + low;
}

static enum kraken_why read_distances(struct parts *h, uint32_t *to)
{
	struct bits r[2] = { h->near[FORWARD], h->near[BACKWARD] };
	const uint32_t n = h->offsets.n;
	const uint8_t *const codes = h->offsets.p;
	bool bad = false;
	for (uint32_t i = 0; i < n; i++)
		bad |= h->scale ? codes[i] >> 3 > 15 : codes[i] >> 4 > 10;
	if (bad)
		return KRAKEN_OFFSET_CODE;
	for (uint32_t i = 0; i < n; i++) {
		const enum way way = (i & 1) ^ !!CONTROL(OFFSET_BACK) ? BACKWARD : FORWARD;
		if (!h->scale)
			to[i] = way == FORWARD ? plain_distance(&r[FORWARD], FORWARD, codes[i]) :
			                         plain_distance(&r[BACKWARD], BACKWARD, codes[i]);
		else
			to[i] = scaled_distance(&r[way], way, codes[i], h->scale, h->scale > 1 ? h->lows.p[i] : 0);
		bad |= to[i] - 1 >= KRAKEN_BLOCK;      /* plan() keeps a distance in 21 bits */
	}
	h->near[FORWARD] = r[FORWARD], h->near[BACKWARD] = r[BACKWARD];
	return bad ? KRAKEN_DISTANCE : KRAKEN_OK;
}

/* S 6.3 and 6.5; `ones`: how many codes are 255. */
static enum kraken_why read_long(struct bits r[2], const struct array *codes, uint32_t ones, uint32_t *to)
{
	unsigned way = CONTROL(LONG_BACK) ? BACKWARD : FORWARD;
	for (uint32_t i = 0; ones; i++) {
		if (codes->p[i] != 255)
			continue;
		const unsigned z = zeros(&r[way], (enum way)way, 11);
		if (z > 11)
			return KRAKEN_LONG_SIZE;
		to[i] += (1u << (z + 6)) + field(&r[way], (enum way)way, z + 6) - 64;
		way ^= 1;
		ones--;
	}
	return KRAKEN_OK;
}

static enum kraken_why read_numbers(struct kraken_scratch *s, struct parts *h, uint32_t size)
{
	const struct array *const codes = &h->lengths;
	uint32_t ones = 0;
	for (uint32_t i = 0; i < codes->n; i++) {
		s->length[i] = codes->p[i] + (CONTROL(LENGTH_2) ? 2u : 3u);
		ones += codes->p[i] == 255;
	}
	if (ones > size / 258)                         /* each stands for 258 bytes or more */
		return KRAKEN_OVER;
	if (!h->excess) {
		const unsigned z = zeros(&h->near[BACKWARD], BACKWARD, 15);
		if (z > 15 || (1u << z) + field(&h->near[BACKWARD], BACKWARD, z) - 1 != ones)
			return KRAKEN_LONG_COUNT;
	}
	TRY(read_distances(h, s->distance));
	TRY(read_long(h->excess ? h->far : h->near, codes, ones, s->length));
	if (!all_used(h->near))
		return KRAKEN_OFFSET_USE;
	return all_used(h->far) ? KRAKEN_OK : KRAKEN_LONG_USE;
}

/* Three numbers of 21 bits in one of 64. A step: literals, match, distance. The recent offsets: the most recent
 * in the lowest place. */
enum { PLACE = 21 };
#define IN_PLACE  (((uint64_t)1 << PLACE) - 1)
#define RECENT_8  ((uint64_t)8 << 2 * PLACE | (uint64_t)8 << PLACE | 8)

/* Every command to a step, and the half's sums (S 6.6, 7, 8 rows 10 to 15). Nothing here depends on a check before
 * the end: the sums cannot wrap in 64 bits, and a wrong step is never played. The counts are right already (same_counts). */
static enum kraken_why plan(struct kraken_scratch *s, const struct parts *h, uint32_t pos, uint32_t room, uint64_t *recent)
{
	/* by the command's offset field: the recent ones that move back one place, and those that stay */
	static const uint64_t moved[4] = { 0, IN_PLACE, IN_PLACE << PLACE | IN_PLACE, IN_PLACE << PLACE | IN_PLACE };
	static const uint64_t stay[4] = { (IN_PLACE << PLACE | IN_PLACE) << PLACE, IN_PLACE << 2 * PLACE, 0, 0 };
	const uint8_t *const command = h->commands.p;
	const uint32_t n = h->commands.n;
	const uint32_t *distance = s->distance, *length = s->length;
	uint64_t queue = *recent, literals = 0, matches = 0;
	bool before = false;
	for (uint32_t i = 0; i < n; i++) {
		const unsigned c = command[i], which = c >> 6;
		uint64_t run = c & 3, match = (c >> 2 & 15) + 2;
		if (CONTROL(MATCH_FIRST) && run == 3 && match == 17) {
			match = 14 + (uint64_t)*length++;
			run = *length++;
		} else {
			run = run == 3 ? *length : run;
			length += (c & 3) == 3;
			match = match == 17 ? 14 + (uint64_t)*length : match;
			length += (c >> 2 & 15) == 15;
		}
		const uint64_t from = which == 3 ? *distance : queue >> which * PLACE & IN_PLACE;
		distance += which == 3;
		if (!CONTROL(NO_FRONT) || which == 3)
			queue = (queue & stay[which]) | (queue & moved[which]) << PLACE | from;
		literals += run;
		before |= from > pos + literals + matches;
		matches += match;
		s->step[i] = from << 2 * PLACE | match << PLACE | run;
	}
	*recent = queue;
	if (literals > h->literals.n)
		return KRAKEN_LITERALS;
	if (literals + matches > room)
		return KRAKEN_OVER;
	if (before && !CONTROL(NO_DISTANCE))
		return KRAKEN_DISTANCE;
	/* the literals no command asked for end the half */
	const uint64_t all = h->literals.n + matches;
	return all == room ? KRAKEN_OK : all > room ? KRAKEN_OVER : KRAKEN_UNDER;
}

static inline void copy_8(uint8_t *to, const uint8_t *from)
{
	memcpy(to, from, 8);
}

static inline void copy_16(uint8_t *to, const uint8_t *from)
{
	uint8_t t[16];
	memcpy(t, from, 16);
	memcpy(to, t, 16);
}

/* Eight sums of bytes at once: the high bits apart, so that no carry goes to the next byte. */
static inline void add_8(uint8_t *to, const uint8_t *literal, const uint8_t *back)
{
	const uint64_t high = 0x8080808080808080u;
	uint64_t x, y;
	memcpy(&x, literal, 8);
	memcpy(&y, back, 8);
	x = ((x & ~high) + (y & ~high)) ^ ((x ^ y) & high);
	memcpy(to, &x, 8);
}

static inline void exact_run(uint8_t *to, const uint8_t *literal, size_t n, size_t back, bool differences)
{
	if (!differences) {
		memcpy(to, literal, n);
		return;
	}
	for (size_t i = 0; i < n; i++)
		to[i] = (uint8_t)(literal[i] + to[(ptrdiff_t)i - (ptrdiff_t)back]);
}

/* The copies. The wide ones write up to 15 bytes past a run or a match, and read as many past the literals: only
 * where the half and `readable` have WIDE more. */
static inline void play(const uint64_t *step, uint32_t n, const struct parts *h, uint8_t *to, uint8_t *const end, size_t back, const bool differences)
{
	const uint8_t *literal = h->literals.p;
	const uint8_t *const readable = h->readable;
	const uint8_t *const last = literal + h->literals.n;
	for (; n--; step++) {
		const size_t run = *step & IN_PLACE, match = *step >> PLACE & IN_PLACE, from = (size_t)(*step >> 2 * PLACE);
		const bool wide = (size_t)(end - to) >= run + match + WIDE && (size_t)(readable - literal) >= run + WIDE;
		if (CONTROL(NEW_OFFSET))
			back = from;
		if (!wide || (differences && back < 8)) {
			exact_run(to, literal, run, back, differences);
		} else if (differences) {
			for (size_t i = 0; i < run; i += 8)
				add_8(to + i, literal + i, to + i - back);
		} else {
			copy_16(to, literal);
			for (size_t i = 16; i < run; i += 16)
				copy_16(to + i, literal + i);
		}
		to += run;
		literal += run;
		const uint8_t *const source = to - from;
		if (wide && from >= 16) {
			copy_16(to, source);
			for (size_t i = 16; i < match; i += 16)
				copy_16(to + i, source + i);
		} else if (wide && from >= 8) {
			for (size_t i = 0; i < match; i += 8)
				copy_8(to + i, source + i);
		} else {
			for (size_t i = 0; i < match; i++)
				to[i] = source[i];
		}
		to += match;
		back = from;
	}
	exact_run(to, literal, (size_t)(last - literal), back, differences && !CONTROL(RAW_TAIL));
}

static enum kraken_why half_with_matches(struct kraken_scratch *s, struct span in, uint8_t *out, uint32_t pos, uint32_t size, bool differences, uint64_t *recent)
{
	struct parts h;
	const uint8_t *const raw = in.p;
	const uint32_t first = !pos || CONTROL(RAW8_TWICE) ? 8 : 0;
	const size_t back = *recent & IN_PLACE;
	if (size < first)
		return KRAKEN_SMALL;
	if (left(&in) < first)
		return KRAKEN_RAW_CUT;
	in.p += first;
	TRY(read_parts(s, in, size, &h));
	TRY(same_counts(&h));
	TRY(read_numbers(s, &h, size));
	TRY(plan(s, &h, pos + first, size - first, recent));
	assert(back && back <= pos + first);           /* S 8, row 14 */
	memcpy(out + pos, raw, first);
	if (differences)
		play(s->step, h.commands.n, &h, out + pos + first, out + pos + size, back, true);
	else
		play(s->step, h.commands.n, &h, out + pos + first, out + pos + size, back, false);
	return KRAKEN_OK;
}

/* ---- halves and block (S 3) ---- */

static enum kraken_why half_without(struct kraken_scratch *s, struct span in, uint8_t *out, uint32_t size)
{
	struct array a = { in.p, size };
	if (left(&in) != size) {
		TRY(read_array(s->code, &in, out, size, &a));
		if (left(&in) || a.n != size)
			return KRAKEN_PLAIN_SIZE;
	}
	if (a.p != out)
		memcpy(out, a.p, size);
	return KRAKEN_OK;
}

enum kraken_why kraken_unpack(struct kraken_scratch *s, const struct kraken_block *b, uint8_t *out, size_t room)
{
	if (!b->unpacked || b->unpacked > KRAKEN_BLOCK || b->unpacked > room || !b->size || b->size >= b->unpacked)
		return KRAKEN_SIZES;
	const unsigned halves = b->unpacked > KRAKEN_HALF ? 2 : 1;
	const size_t first = halves == 2 ? b->first : b->size;
	if (halves == 2 && (!first || first >= b->size))
		return KRAKEN_SPLIT;
	/* bit 1 of a kind is not known and not looked at; 0, 2 and 3 have no meaning (S 11) */
	for (unsigned i = 0; i < halves; i++)
		if (b->kind[i] > 7 || (b->kind[i] < 4 && b->kind[i] != 1))
			return KRAKEN_KIND;
	uint64_t recent = RECENT_8;
	for (unsigned i = 0; i < halves; i++) {
		const struct span in = { b->packed + (i ? first : 0), b->packed + (i ? b->size : first) };
		const uint32_t pos = i * KRAKEN_HALF;
		const uint32_t size = halves == 2 && !i ? KRAKEN_HALF : b->unpacked - pos;
		if (!CONTROL(KEEP))
			recent = RECENT_8;
		if (b->kind[i] & 4 && left(&in) != size)       /* as large as what it holds: stored, whatever its kind */
			TRY(half_with_matches(s, in, out, pos, size, b->kind[i] & 2 && !CONTROL(RAW), &recent));
		else
			TRY(half_without(s, in, out + pos, size));
	}
	return KRAKEN_OK;
}

#ifdef KRAKEN_CONTROLS
enum kraken_why kraken_test_lengths(const uint8_t *p, size_t size, unsigned *n, uint8_t sym[256], uint8_t len[256], size_t *bits)
{
	struct bits r = { p, size, 0 };
	struct lengths l;
	uint16_t code[CODE_SPACE];
	TRY(read_lengths(&r, &l));
	if (l.n > 1)
		TRY(make_code(&l, code));
	*n = l.n;
	*bits = r.taken;
	memcpy(sym, l.sym, l.n);
	memcpy(len, l.len, l.n);
	return KRAKEN_OK;
}
#endif
