// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/acm.c (libSceAcm) against research/libSceAcm-spec.md.
 * Run by `make -C system check`; exit 0 = every expectation held and every control saw its fault.
 *
 * Ariel's own fixtures and expectations: the addresses, sizes, counts and gains below are this
 * test's, and every expected word and descriptor is either written out by hand from the spec's
 * field meanings (the literals) or laid out by this file's own small encoder (img_*), which
 * follows the spec's tables field by field. Records and codes are compared exactly (tolerance 0):
 * the whole batch buffer, byte for byte, is compared with the expected image, so a byte written
 * where nothing should be is seen as well as a wrong one.
 *
 * Judged: the six functions' checks, codes and their order; what each refusal leaves behind (the
 * buffer, the batch info, the reverb's ring); the job words and descriptors; the named stops
 * (each run in a child process, its reason read back); ContextDestroy's semantics; title D's
 * panner shape. Not judged: anything a console's audio processor does with a job.
 *
 * Controls: the checks are written against a table of six functions (struct lib). Each control
 * runs one check, in a child process, against a defective stand-in (a wrapper that really calls
 * the library and then breaks one thing) and must see at least one fault.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

/* the loader's ariel_stop ends the run; here it ends the (child) process with the trap's code */
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

/* the codes (spec) */
#define E_CONTEXT 0x81940002u
#define E_POINTER 0x81940006u
#define E_FULL    0x81940009u
#define E_ALIGN   0x8194000Au

/* the records, as the spec lays them out (this file's own declarations) */
typedef struct { void *buffer; uint64_t offset, size; } binfo_t;
typedef struct { uint8_t b[32]; } berr_t;
typedef struct { void *samples; const void *meta; } ring_t;
typedef struct {
	uint32_t block, blocks, channels, format, current, available;
	ring_t *const *history;
	const void *const *in;
	uint32_t pending;
} rin_t;
typedef struct {
	uint32_t block, blocks, channels, format;
	const void *meta;
	ring_t *const *rings;
} rfilt_t;
typedef struct {
	uint32_t block, channels;
	void *const *samples;
	void *const *workspace;
	float gain, prev_gain;
	void *const *prev;
} rout_t;
_Static_assert(sizeof(binfo_t) == 24 && sizeof(berr_t) == 32 && sizeof(ring_t) == 16, "spec sizes");
_Static_assert(offsetof(rin_t, history) == 24 && offsetof(rin_t, in) == 32 && offsetof(rin_t, pending) == 40, "input");
_Static_assert(sizeof(rfilt_t) == 32 && offsetof(rfilt_t, rings) == 24, "filter");
_Static_assert(offsetof(rout_t, gain) == 24 && offsetof(rout_t, prev) == 32, "output");

int sceAcmContextCreate(uint32_t *context);
int sceAcmContextDestroy(uint32_t context);
int sceAcm_Panner(binfo_t *info, uint32_t sources, const void *const *source, uint32_t source_mode, uint32_t output_mode,
		  uint32_t channels, const void *const *parameters, const void *const *matrices, const void *const *inputs,
		  void *const *outputs);
int sceAcm_ConvReverb_SharedInput(binfo_t *info, uint32_t mode, rin_t *input, uint32_t n, const rfilt_t *const *filters,
				  const float *gains, const rout_t *const *outputs);
int sceAcmBatchStartBuffers(uint32_t context, uint32_t count, const binfo_t *const *list, berr_t *error, uint32_t *batch);
int sceAcmBatchWait(uint32_t context, uint32_t batch, uint32_t timeout);

/* the library under test: the real one, or a defective stand-in for a control */
struct lib {
	int (*create)(uint32_t *);
	int (*destroy)(uint32_t);
	int (*panner)(binfo_t *, uint32_t, const void *const *, uint32_t, uint32_t, uint32_t, const void *const *,
		      const void *const *, const void *const *, void *const *);
	int (*reverb)(binfo_t *, uint32_t, rin_t *, uint32_t, const rfilt_t *const *, const float *, const rout_t *const *);
	int (*start)(uint32_t, uint32_t, const binfo_t *const *, berr_t *, uint32_t *);
	int (*wait)(uint32_t, uint32_t, uint32_t);
};
static const struct lib REAL = { sceAcmContextCreate, sceAcmContextDestroy, sceAcm_Panner, sceAcm_ConvReverb_SharedInput,
				 sceAcmBatchStartBuffers, sceAcmBatchWait };
static const struct lib *g_L = &REAL;  /* for the child-process bodies */

/* ---- expectations ---------------------------------------------------------------------- */

static int g_checks, g_bad, g_quiet, g_controls;

static void fault(const char *what, const char *detail)
{
	g_bad++;
	printf(g_quiet ? "[acm]   control saw: %s: %s\n" : "[bad] %s: %s\n", what, detail);
}
static int eq(const char *what, uint64_t got, uint64_t want)
{
	g_checks++;
	if (got == want)
		return 1;
	char d[96];
	snprintf(d, sizeof d, "got %#llx, want %#llx", (unsigned long long)got, (unsigned long long)want);
	fault(what, d);
	return 0;
}
static int code(const char *what, int got, uint32_t want) { return eq(what, (uint32_t)got, want); }
static int same(const char *what, const uint8_t *got, const uint8_t *want, size_t n)
{
	g_checks++;
	for (size_t i = 0; i < n; i++)
		if (got[i] != want[i]) {
			char d[96];
			snprintf(d, sizeof d, "byte %#zx is %#x, want %#x", i, got[i], want[i]);
			fault(what, d);
			return 0;
		}
	return 1;
}

/* a body run in a child; its stdout read back */
struct child {
	int status;
	char out[1 << 16];
};
static void run_child(void (*body)(void *), void *arg, struct child *r)
{
	int fd[2];
	fflush(stdout);
	if (pipe(fd) != 0) {
		r->status = -1;
		r->out[0] = 0;
		return;
	}
	pid_t p = fork();
	if (p == 0) {
		close(fd[0]);
		dup2(fd[1], 1);
		close(fd[1]);
		body(arg);
		fflush(stdout);
		_exit(0);
	}
	close(fd[1]);
	size_t n = 0;
	char sink[4096];
	for (;;) {
		ssize_t k = n + 1 < sizeof r->out ? read(fd[0], r->out + n, sizeof r->out - 1 - n) : read(fd[0], sink, sizeof sink);
		if (k <= 0)
			break;
		if (n + 1 < sizeof r->out)
			n += (size_t)k;
	}
	r->out[n] = 0;
	close(fd[0]);
	int st = 0;
	waitpid(p, &st, 0);
	r->status = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static struct child g_child;

/* the body must stop the run, and the reason must name `needle` */
static void expect_stop(const char *what, void (*body)(void *), void *arg, const char *needle)
{
	run_child(body, arg, &g_child);
	g_checks++;
	const char *line = strstr(g_child.out, "[stop] ");
	if (g_child.status == 7 && line && strstr(line, needle)) {
		if (!g_quiet) {
			const char *end = strchr(line, '\n');
			printf("[acm] %s: %.*s\n", what, (int)(end ? end - line : (ptrdiff_t)strlen(line)), line);
		}
		return;
	}
	char d[160];
	snprintf(d, sizeof d, "no stop naming \"%s\" (exit %d)", needle, g_child.status);
	fault(what, d);
}
/* the body must run to its end (exit 0) and print `needle` */
static void expect_runs(const char *what, void (*body)(void *), void *arg, const char *needle)
{
	run_child(body, arg, &g_child);
	g_checks++;
	if (g_child.status == 0 && strstr(g_child.out, needle))
		return;
	char d[160];
	snprintf(d, sizeof d, "exit %d, \"%s\" %s", g_child.status, needle, strstr(g_child.out, needle) ? "seen" : "not seen");
	fault(what, d);
}

/* ---- memory, addresses, the expected image ------------------------------------------------ */

#define FILL 0xC3                     /* what the batch buffers hold before a call */
static void *mem(size_t n, int fill)
{
	size_t r = (n + 127) & ~(size_t)127;
	void *p = aligned_alloc(128, r ? r : 128);
	if (!p) {
		printf("[bad] out of memory\n");
		exit(1);
	}
	memset(p, fill, r ? r : 128);
	return p;
}
/* addresses the builders store but never read (samples, workspaces, outputs): this test's own */
#define ADDR(region, index) ((uint64_t)0x5a0000000000ull + ((uint64_t)(region) << 28) + ((uint64_t)(index) << 20))
#define PTR(region, index) ((void *)(uintptr_t)ADDR(region, index))

static void put8(uint8_t *b, uint64_t at, uint64_t v) { memcpy(b + at, &v, 8); }
static void put4(uint8_t *b, uint64_t at, uint32_t v) { memcpy(b + at, &v, 4); }
static uint64_t get8(const uint8_t *b, uint64_t at) { uint64_t v; memcpy(&v, b + at, 8); return v; }
static uint32_t f32(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }

/* the expected buffer: words appended at off, descriptors taken off the end of size; `base` is
 * the real buffer's address (the job words carry descriptor addresses) */
struct img {
	uint8_t *b;
	uint64_t base, off, size;
};
static struct img img_new(const void *real, size_t bytes, uint64_t off, uint64_t size)
{
	/* slack past the end: the room tests lay out a whole job, then keep the part that fits */
	struct img m = { mem(bytes + 0x1000, FILL), (uint64_t)(uintptr_t)real, off, size };
	return m;
}
static void img_word(struct img *m, uint64_t v)
{
	put8(m->b, m->off, v);
	m->off += 8;
}

/* the panner's job (spec, the two tables of sceAcm_Panner), as far as room stage `stage` writes
 * it: 1 word 0; 2 also the descriptor and words 1 and 2; 3 the whole job, offset and size moved */
static void img_panner_part(struct img *m, int stage, uint32_t ns, uint32_t nc, uint32_t sm, uint32_t om,
			    const void *src, const void *par, const void *mat, const void *inp, const void *out)
{
	uint64_t at = m->off, d_at = m->size - 128;
	uint64_t shown = ns > 255 ? 255 : ns;
	put8(m->b, at, ((uint64_t)nc << 24) + (shown << 16) + (1ull << (32 + sm)) + (1ull << (35 + om)) + 0x300);
	if (stage < 2)
		return;
	uint8_t *d = m->b + d_at;
	put8(d, 0, ns);
	put8(d, 8, (uintptr_t)inp);
	put8(d, 16, (uintptr_t)out);
	put8(d, 24, (uintptr_t)src);
	put4(d, 32, sm);
	put4(d, 36, om);
	put8(d, 40, nc);
	put8(d, 48, (uintptr_t)par);
	put8(d, 56, (uintptr_t)mat);
	memset(d + 64, 0, 64);
	put8(m->b, at + 8, 0x008000000000000Dull);
	put8(m->b, at + 16, m->base + d_at);
	if (stage < 3)
		return;
	put8(m->b, at + 24, 10);
	m->off += 32;
	m->size = d_at;
}
static void img_panner(struct img *m, uint32_t ns, uint32_t nc, uint32_t sm, uint32_t om, const void *src,
		       const void *par, const void *mat, const void *inp, const void *out)
{
	img_panner_part(m, 3, ns, nc, sm, om, src, par, mat, inp, out);
}

/* the FFT stage (spec, point 5), transforms in the order given: in[t], out[t] */
static void img_fft(struct img *m, uint32_t block, uint32_t format, uint32_t transforms, const uint64_t *in,
		    const uint64_t *out)
{
	uint32_t points = 2 * block;
	/* (7 + log2(points / 256)) << 8, spelled out */
	img_word(m, points == 256 ? 0x700 : points == 512 ? 0x800 : points == 1024 ? 0x900 : 0xA00);
	img_word(m, points == 2048 ? 0x80A : 0xD0A);
	for (uint32_t t = 0; t < transforms; t++) {
		img_word(m, 6 + ((uint64_t)(points / 128) << 32));
		img_word(m, in[t]);
		img_word(m, 0x00A);
		img_word(m, points == 2048 ? 0x60A : 0xA0A);
		img_word(m, (points == 2048 ? 0x40A : 0x80A) + ((uint64_t)format << 8));
		img_word(m, 8 + ((uint64_t)(points * (format ? 2 : 4) / 256) << 32));
		img_word(m, out[t]);
	}
}

/* a reverb job (spec, "A job" and the descriptor table), entries given in entry order: the
 * descriptor zeroed whole, slots longest first, the per-position fields in slot order */
struct t_entry {
	uint64_t samples;
	uint32_t length;
	uint64_t ring_meta, filter_meta, workspace, output;
	float gain;
	int format0;
};
struct t_job {
	uint64_t in_samples;
	uint32_t start, total;
	int in_format0;
	uint32_t n;
	struct t_entry e[8];
};
static void img_job(struct img *m, const struct t_job *j, uint32_t block, uint64_t word2)
{
	m->size -= 0x280;
	uint8_t *d = m->b + m->size;
	memset(d, 0, 0x280);
	int slot[8], taken[8] = { 0 };
	for (uint32_t s = 1; s <= j->n; s++) {     /* longest first; the earliest of equals */
		int pick = -1;
		for (uint32_t i = 0; i < j->n; i++)
			if (!taken[i] && (pick < 0 || j->e[i].length > j->e[pick].length))
				pick = (int)i;
		taken[pick] = 1;
		slot[pick] = (int)s;
	}
	uint32_t longest = 0;
	for (uint32_t i = 0; i < j->n; i++)
		longest = j->e[i].length > longest ? j->e[i].length : longest;
	uint32_t format0 = j->in_format0 ? 1 : 0;
	put8(d, 0x00, j->in_samples);
	put4(d, 0x48, longest);
	put8(d, 0x80, 0);
	put4(d, 0xC8, j->start);
	put8(d, 0x100, 0);
	put4(d, 0x148, j->total);
	for (uint32_t i = 0; i < j->n; i++) {
		const struct t_entry *e = &j->e[i];
		int s = slot[i];
		put8(d, 0x00 + 8 * s, e->samples);
		put4(d, 0x48 + 4 * s, e->length);
		put8(d, 0x80 + 8 * s, e->ring_meta);
		put4(d, 0xC8 + 4 * s, 0);
		put8(d, 0x100 + 8 * s, e->filter_meta);
		put4(d, 0x148 + 4 * s, 0xFFFFFFFFu);
		d[0x16C + i] = (uint8_t)(s - 1);
		if (e->format0)
			format0 |= 1u << s;
		put8(d, 0x180 + 8 * (s - 1), e->workspace);
		put4(d, 0x1C0 + 4 * (s - 1), f32(e->gain));
		put8(d, 0x200 + 8 * (s - 1), e->output);
	}
	put4(d, 0x174, 2 * block);
	put4(d, 0x178, format0);
	put4(d, 0x17C, j->n + 1);
	img_word(m, 0x028000000000000Dull);
	img_word(m, m->base + m->size);
	img_word(m, word2);
	img_word(m, 0x10A);
	img_word(m, 0x20A);
}

/* ---- contexts ------------------------------------------------------------------------------ */

static void check_create(const struct lib *L)
{
	uint32_t a = 0, b = 0;
	code("create: a null pointer", L->create(NULL), E_POINTER);
	code("create: first", L->create(&a), 0);
	code("create: second", L->create(&b), 0);
	g_checks++;
	if (a == 0 || b == 0 || a == b)
		fault("create: two live contexts have two numbers, neither 0", "they do not");
	code("create: destroy the first", L->destroy(a), 0);
	code("create: destroy the second", L->destroy(b), 0);
}

static void body_nine(void *arg)
{
	(void)arg;
	uint32_t c;
	int made = 0;
	for (int i = 0; i < 9; i++) {
		if (g_L->create(&c) != 0)
			break;
		printf("[acm] made %d\n", ++made);
	}
}
static void body_cycles(void *arg)
{
	(void)arg;
	uint32_t prev = 0, c = 0;
	for (int i = 0; i < 20; i++) {
		if (g_L->create(&c) != 0 || c == prev || g_L->destroy(c) != 0)
			return;
		prev = c;
	}
	printf("[acm] twenty cycles held\n");
}
static void check_cycles(const struct lib *L)
{
	g_L = L;
	expect_runs("destroy: twenty creates and destroys in a row (the slot is freed)", body_cycles, NULL,
		    "twenty cycles held");
	g_L = &REAL;
}

static void check_destroy(const struct lib *L)
{
	uint32_t a = 0, b = 0, c = 0, ba = 0, bb = 0;
	code("destroy: context 0", L->destroy(0), E_CONTEXT);
	code("destroy: a number never given", L->destroy(0x6d000001), E_CONTEXT);
	L->create(&a);
	L->create(&b);
	code("destroy: a batch on the first context", L->start(a, 0, NULL, NULL, &ba), 0);
	code("destroy: the first context", L->destroy(a), 0);
	code("destroy: the first again", L->destroy(a), E_CONTEXT);
	uint32_t untouched = 0x51515151;
	code("destroy: a start on it afterwards", L->start(a, 0, NULL, NULL, &untouched), E_CONTEXT);
	eq("destroy: ... writes no batch number", untouched, 0x51515151);
	code("destroy: a wait on it for the batch it started", L->wait(a, ba, 0xffffffff), E_CONTEXT);
	code("destroy: the other context still starts", L->start(b, 0, NULL, NULL, &bb), 0);
	code("destroy: and waits", L->wait(b, bb, 0xffffffff), 0);
	code("destroy: a create afterwards", L->create(&c), 0);
	g_checks++;
	if (c == 0 || c == a || c == b)
		fault("destroy: the new context has a new number", "it does not");
	code("destroy: the second", L->destroy(b), 0);
	code("destroy: the new one", L->destroy(c), 0);
}

/* ---- the panner ---------------------------------------------------------------------------- */

#define PS 300                        /* list room: up to 300 sources, 40 channels */
struct pan {
	const void **src, **par, **mat, **inp;
	void **out;
	uint8_t *prec, *mrec;           /* a 128-byte parameter record and matrix per source */
	uint8_t *buf;
	size_t bytes;
	binfo_t info;
	uint32_t ns, nc, sm, om;
};
static struct pan *pan_make(uint32_t ns, uint32_t nc, size_t bytes, uint64_t off, uint64_t size)
{
	struct pan *p = mem(sizeof *p, 0);
	p->src = mem(PS * 8 + 128, 0);
	p->par = mem(PS * 8 + 128, 0);
	p->mat = mem(PS * 8 + 128, 0);
	p->out = mem(PS * 8 + 128, 0);
	p->inp = NULL;
	p->prec = mem(PS * 128, 0);
	p->mrec = mem(PS * 128, 0);
	for (uint32_t s = 0; s < PS; s++) {
		float target[2] = { 0.75f + (float)s, 0.0625f }, from[2] = { 0.5f, 0.125f };
		put4(p->prec, 128 * s, 0);
		memcpy(p->prec + 128 * s + 4, target, 8);
		memcpy(p->mrec + 128 * s, from, 8);
		p->src[s] = PTR(12, s);
		p->par[s] = p->prec + 128 * s;
		p->mat[s] = p->mrec + 128 * s;
	}
	for (uint32_t c = 0; c < 40; c++)
		p->out[c] = PTR(13, c);
	p->buf = mem(bytes, FILL);
	p->bytes = bytes;
	p->info = (binfo_t){ p->buf, off, size };
	p->ns = ns;
	p->nc = nc;
	p->sm = p->om = 0;
	return p;
}
static int pan_call(const struct lib *L, struct pan *p)
{
	return L->panner(&p->info, p->ns, p->src, p->sm, p->om, p->nc, p->par, p->mat, p->inp, p->out);
}
/* the buffer and the info as they were */
static void pan_untouched(const char *what, struct pan *p, uint64_t off, uint64_t size)
{
	uint8_t *want = mem(p->bytes, FILL);
	char w[160];
	snprintf(w, sizeof w, "%s: the buffer", what);
	same(w, p->buf, want, p->bytes);
	snprintf(w, sizeof w, "%s: the offset", what);
	eq(w, p->info.offset, off);
	snprintf(w, sizeof w, "%s: the size", what);
	eq(w, p->info.size, size);
	free(want);
}
/* a list of the same entries at an address 8 bytes off 128 */
static const void **shifted(const void **list)
{
	const void **l = (const void **)((uint8_t *)mem(PS * 8 + 256, 0) + 8);
	memcpy(l, list, PS * 8);
	return l;
}

static void check_panner_args(const struct lib *L)
{
	static const struct { const char *what; int k; } bp[] = {
		{ "panner: no info", 0 },           { "panner: 0 sources", 1 },
		{ "panner: 65536 sources", 2 },     { "panner: source mode 3", 3 },
		{ "panner: output mode 2", 4 },     { "panner: 0 channels", 5 },
		{ "panner: 37 channels", 6 },       { "panner: no source list", 7 },
		{ "panner: no parameter list", 8 }, { "panner: no matrix list", 9 },
		{ "panner: no output list", 10 },   { "panner: the last source null", 11 },
		{ "panner: a parameter record null", 12 }, { "panner: the last matrix null", 13 },
		{ "panner: the last output null", 14 }, { "panner: a parameter word of 2", 15 },
		{ "panner: a misaligned list with 0 channels (pointer before alignment)", 16 },
		{ "panner: a misaligned source with a null matrix (pointer before alignment)", 17 },
	};
	for (size_t i = 0; i < sizeof bp / sizeof bp[0]; i++) {
		struct pan *p = pan_make(3, 5, 0x200, 0, 0x200);
		binfo_t *info = &p->info;
		uint32_t ns = p->ns, nc = p->nc, sm = 0, om = 0;
		const void *const *src = p->src, *const *par = p->par, *const *mat = p->mat;
		void *const *out = p->out;
		switch (bp[i].k) {
		case 0: info = NULL; break;
		case 1: ns = 0; break;
		case 2: ns = 65536; break;
		case 3: sm = 3; break;
		case 4: om = 2; break;
		case 5: nc = 0; break;
		case 6: nc = 37; break;
		case 7: src = NULL; break;
		case 8: par = NULL; break;
		case 9: mat = NULL; break;
		case 10: out = NULL; break;
		case 11: p->src[2] = NULL; break;
		case 12: p->par[1] = NULL; break;
		case 13: p->mat[2] = NULL; break;
		case 14: p->out[4] = NULL; break;
		case 15: put4(p->prec, 128 * 2, 2); break;
		case 16: src = shifted(p->src); nc = 0; break;
		case 17: p->src[0] = (uint8_t *)PTR(12, 0) + 64; p->mat[1] = NULL; break;
		}
		code(bp[i].what, L->panner(info, ns, src, sm, om, nc, par, mat, NULL, out), E_POINTER);
		pan_untouched(bp[i].what, p, 0, 0x200);
	}
	/* the edges that pass */
	static const struct { const char *what; int k; } ok[] = {
		{ "panner: source mode 2, output mode 1", 0 }, { "panner: 36 channels", 1 },
		{ "panner: a parameter word of 1", 2 },        { "panner: null entries past the counts", 3 },
	};
	for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) {
		struct pan *p = pan_make(3, 5, 0x200, 0, 0x200);
		switch (ok[i].k) {
		case 0: p->sm = 2; p->om = 1; break;
		case 1: p->nc = 36; break;
		case 2: put4(p->prec, 0, 1); break;
		case 3: p->src[3] = p->par[3] = p->mat[3] = NULL; p->out[5] = NULL; break;
		}
		code(ok[i].what, pan_call(L, p), 0);
	}
}

static void check_panner_alignment(const struct lib *L)
{
	static const char *const what[] = {
		"panner: the source list off 128", "panner: the parameter list off 128", "panner: the matrix list off 128",
		"panner: the output list off 128", "panner: the inputs list off 128", "panner: a source off 128",
		"panner: a parameter record off 128", "panner: a matrix off 128", "panner: an output off 128",
		"panner: a misaligned output and no room (alignment before room)",
	};
	for (int k = 0; k < 10; k++) {
		struct pan *p = pan_make(3, 5, 0x200, 0, 0x200);
		switch (k) {
		case 0: p->src = shifted(p->src); break;
		case 1: p->par = shifted(p->par); break;
		case 2: p->mat = shifted(p->mat); break;
		case 3: p->out = (void **)shifted((const void **)p->out); break;
		case 4: p->inp = shifted(p->mat); break;
		case 5: p->src[1] = (uint8_t *)PTR(12, 1) + 64; break;
		case 6: p->par[2] = p->prec + 128 * 2 + 32; break;     /* its first u32 is 0 */
		case 7: p->mat[0] = p->mrec + 16; break;
		case 8: p->out[4] = (uint8_t *)PTR(13, 4) + 8; break;
		case 9: p->out[0] = (uint8_t *)PTR(13, 0) + 8; p->info.size = 0; break;
		}
		code(what[k], pan_call(L, p), E_ALIGN);
		pan_untouched(what[k], p, 0, k == 9 ? 0 : 0x200);
	}
	/* the inputs list: its first `channels` entries are checked for alignment, null allowed */
	struct pan *p = pan_make(3, 5, 0x200, 0, 0x200);
	p->inp = mem(PS * 8, 0);
	code("panner: an inputs list of nulls", pan_call(L, p), 0);
	eq("panner: ... in the descriptor", get8(p->buf, 0x200 - 128 + 8), (uintptr_t)p->inp);
	p = pan_make(3, 5, 0x200, 0, 0x200);
	p->inp = mem(PS * 8, 0);
	p->inp[4] = (uint8_t *)PTR(15, 4) + 8;  /* below channels (5), past sources (3) */
	code("panner: input 4 of 5 channels off 128", pan_call(L, p), E_ALIGN);
	pan_untouched("panner: input 4 of 5 channels off 128", p, 0, 0x200);
	p = pan_make(3, 5, 0x200, 0, 0x200);
	p->inp = mem(PS * 8, 0);
	p->inp[5] = (uint8_t *)PTR(15, 5) + 8;  /* past channels: not looked at */
	code("panner: input 5 of 5 channels off 128", pan_call(L, p), 0);
}

static void check_panner_job(const struct lib *L)
{
	/* a job at offset 0x40 of a 0x200-byte buffer: 3 sources, source mode 2, output mode 1, 6 channels */
	struct pan *p = pan_make(3, 6, 0x200, 0x40, 0x200);
	p->sm = 2;
	p->om = 1;
	code("panner job: answer", pan_call(L, p), 0);
	struct img m = img_new(p->buf, 0x200, 0x40, 0x200);
	img_panner(&m, 3, 6, 2, 1, p->src, p->par, p->mat, NULL, p->out);
	same("panner job: the buffer", p->buf, m.b, 0x200);
	eq("panner job: word 0, written out (6 << 24 | 3 << 16 | bit 34 | bit 36 | 0x300)", get8(p->buf, 0x40),
	   0x0000001406030300ull);
	eq("panner job: word 2 is the descriptor's address", get8(p->buf, 0x50), (uintptr_t)(p->buf + 0x180));
	eq("panner job: the offset", p->info.offset, 0x60);
	eq("panner job: the size", p->info.size, 0x180);
	/* a second job behind it: 2 sources, both modes 0 */
	p->ns = 2;
	p->sm = p->om = 0;
	code("panner job: a second", pan_call(L, p), 0);
	img_panner(&m, 2, 6, 0, 0, p->src, p->par, p->mat, NULL, p->out);
	same("panner job: the buffer with two", p->buf, m.b, 0x200);
	eq("panner job: the second's word 0, written out", get8(p->buf, 0x60), 0x0000000906020300ull);
	eq("panner job: offset after two", p->info.offset, 0x80);
	eq("panner job: size after two", p->info.size, 0x100);
	/* the count in word 0 is capped at 255; the descriptor keeps the count */
	static const uint32_t counts[] = { 254, 255, 256, 300 };
	for (int i = 0; i < 4; i++) {
		struct pan *q = pan_make(counts[i], 1, 0x100, 0, 0x100);
		char w[64];
		snprintf(w, sizeof w, "panner: %u sources", counts[i]);
		code(w, pan_call(L, q), 0);
		struct img n = img_new(q->buf, 0x100, 0, 0x100);
		img_panner(&n, counts[i], 1, 0, 0, q->src, q->par, q->mat, NULL, q->out);
		same(w, q->buf, n.b, 0x100);
	}
	struct pan *q = pan_make(300, 1, 0x100, 0, 0x100);
	pan_call(L, q);
	eq("panner: 300 sources, word 0 written out (255 in bits 16-23)", get8(q->buf, 0), 0x0000000901FF0300ull);
	eq("panner: 300 sources, the descriptor's count", get8(q->buf, 0x80), 300);
}

static void check_panner_room(const struct lib *L)
{
	/* bytes left -> what the call leaves: 0 nothing, 1 word 0, 2 word 0-2 and the descriptor, 3 the job */
	static const struct { uint64_t left; int stage; } r[] = {
		{ 0, 0 }, { 7, 0 }, { 8, 1 }, { 151, 1 }, { 152, 2 }, { 159, 2 }, { 160, 3 }, { 0x200, 3 },
	};
	for (size_t i = 0; i < sizeof r / sizeof r[0]; i++) {
		const uint64_t size = 0x300, off = size - r[i].left;
		struct pan *p = pan_make(2, 4, 0x300, off, size);
		char w[96];
		snprintf(w, sizeof w, "panner room: %llu bytes left", (unsigned long long)r[i].left);
		code(w, pan_call(L, p), r[i].stage == 3 ? 0 : E_FULL);
		struct img m = img_new(p->buf, 0x300, off, size);
		if (r[i].stage > 0)
			img_panner_part(&m, r[i].stage, 2, 4, 0, 0, p->src, p->par, p->mat, NULL, p->out);
		same(w, p->buf, m.b, 0x300);
		eq(w, p->info.offset, r[i].stage == 3 ? off + 32 : off);
		eq(w, p->info.size, r[i].stage == 3 ? size - 128 : size);
		free(m.b);
	}
	struct pan *p = pan_make(2, 4, 0x300, 0x308, 0x300);
	code("panner room: the offset past the size", pan_call(L, p), E_FULL);
	pan_untouched("panner room: the offset past the size", p, 0x308, 0x300);
	p = pan_make(2, 4, 0x300, 0, 100);       /* a buffer under 128 bytes: word 0 only */
	code("panner room: a 100-byte buffer", pan_call(L, p), E_FULL);
	eq("panner room: a 100-byte buffer, word 0", get8(p->buf, 0), 0x0000000904020300ull);
	eq("panner room: a 100-byte buffer, nothing after it", get8(p->buf, 8), 0xC3C3C3C3C3C3C3C3ull);
}

static void body_pan_null_buffer(void *arg)
{
	struct pan *p = arg;
	p->info.buffer = NULL;
	printf("[acm] answered %#x\n", (unsigned)pan_call(g_L, p));
}
static void check_panner_null_buffer(const struct lib *L)
{
	g_L = L;
	expect_stop("panner: room and no buffer (gap P2)", body_pan_null_buffer, pan_make(2, 4, 0x300, 0, 0x300),
		    "has room but no buffer");
	g_L = &REAL;
	struct pan *p = pan_make(2, 4, 0x300, 0, 4);
	p->info.buffer = NULL;
	code("panner: no buffer and 4 bytes of room", pan_call(L, p), E_FULL);
}

/* title D's shape: per 256-sample block, stereo sources to 6 channels, modes 0, no inputs, a
 * 0x400-byte buffer; six jobs fit, the seventh is refused with its first word written */
static struct pan *title_d_buffer(const struct lib *L, int jobs)
{
	struct pan *p = pan_make(2, 6, 0x400, 0, 0x400);
	for (int i = 0; i < jobs; i++)
		pan_call(L, p);
	return p;
}
static void check_panner_title_d(const struct lib *L)
{
	struct pan *p = pan_make(2, 6, 0x400, 0, 0x400);
	struct img m = img_new(p->buf, 0x400, 0, 0x400);
	for (int i = 0; i < 6; i++) {
		char w[64];
		snprintf(w, sizeof w, "title D: job %d", i + 1);
		code(w, pan_call(L, p), 0);
		img_panner(&m, 2, 6, 0, 0, p->src, p->par, p->mat, NULL, p->out);
	}
	code("title D: job 7", pan_call(L, p), E_FULL);
	put8(m.b, 6 * 32, get8(m.b, 0));         /* the seventh's word 0 = the first's */
	same("title D: the buffer after seven", p->buf, m.b, 0x400);
	eq("title D: the offset after seven", p->info.offset, 192);
	eq("title D: the size after seven", p->info.size, 0x400 - 6 * 128);
}

/* ---- batches ------------------------------------------------------------------------------- */

struct start_case {
	uint32_t context, count;
	const binfo_t *list[3];
	int use_list;
};
static void body_start(void *arg)
{
	struct start_case *s = arg;
	uint32_t b = 0;
	int r = g_L->start(s->context, s->count, s->use_list ? s->list : NULL, NULL, &b);
	printf("[acm] answered %#x, batch %u\n", (unsigned)r, b);
}
static void check_start(const struct lib *L)
{
	uint32_t c = 0, b1 = 0, b2 = 0, b3 = 0, b = 0x5b5b5b5b;
	berr_t err;
	L->create(&c);
	code("start: no batch pointer", L->start(c, 0, NULL, NULL, NULL), E_POINTER);
	code("start: no batch pointer and context 0 (the pointer first)", L->start(0, 0, NULL, NULL, NULL), E_POINTER);
	memset(&err, 0x5a, sizeof err);
	code("start: context 0", L->start(0, 0, NULL, &err, &b), E_CONTEXT);
	code("start: a context never given", L->start(c + 1000, 0, NULL, &err, &b), E_CONTEXT);
	eq("start: a refusal writes no batch number", b, 0x5b5b5b5b);
	eq("start: a refusal leaves the error record", err.b[0] == 0x5a && err.b[31] == 0x5a, 1);
	code("start: an empty batch, no list", L->start(c, 0, NULL, &err, &b1), 0);
	uint8_t zero[32] = { 0 };
	same("start: the error record is zeroed", err.b, zero, 32);
	binfo_t empty = { mem(0x100, FILL), 0, 0x100 };
	const binfo_t *one[1] = { &empty };
	code("start: one empty buffer, count 1", L->start(c, 1, one, NULL, &b2), 0);
	code("start: one empty buffer, count 0 (title D's and title E's form)", L->start(c, 0, one, NULL, &b3), 0);
	g_checks++;
	if (b1 == 0 || b2 == 0 || b3 == 0 || b1 == b2 || b2 == b3 || b1 == b3)
		fault("start: three batches, three numbers, none 0", "they are not");

	struct pan *p = title_d_buffer(&REAL, 1);
	struct start_case s1 = { c, 1, { &p->info }, 1 }, s0 = { c, 0, { &p->info }, 1 };
	struct start_case s2 = { c, 2, { &empty, &p->info }, 1 };
	g_L = L;
	expect_stop("start: a panner job, count 1", body_start, &s1, "buffer 0 holds a panner job");
	expect_stop("start: a panner job, count 0 with a list", body_start, &s0,
		    "2 sources (mode 0) to 6 channels (mode 0)");
	expect_stop("start: a panner job in the second buffer", body_start, &s2, "buffer 1 holds a panner job");
	expect_stop("start: the panner job's first gains (title D's layout)", body_start, &s1, "first gain 0.5 to 0.75");
	binfo_t foreign = { mem(0x100, FILL), 8, 0x100 };
	put8(foreign.buffer, 0, 0x4242);
	struct start_case sf = { c, 1, { &foreign }, 1 }, sn = { c, 2, { 0 }, 0 }, sz = { c, 2, { &empty, NULL }, 1 };
	expect_stop("start: words no builder wrote", body_start, &sf, "first word 0x4242");
	expect_stop("start: a count with no list", body_start, &sn, "with no list");
	expect_stop("start: a null buffer in the list", body_start, &sz, "buffer 1 of the list is null");
	g_L = &REAL;
	L->destroy(c);
}

struct wait_case {
	uint32_t context, batch;
};
static void body_wait(void *arg)
{
	struct wait_case *w = arg;
	printf("[acm] answered %#x\n", (unsigned)g_L->wait(w->context, w->batch, 0xffffffff));
}
static void check_wait(const struct lib *L)
{
	uint32_t c = 0, b = 0;
	L->create(&c);
	L->start(c, 0, NULL, NULL, &b);
	code("wait: a batch, title D's timeout", L->wait(c, b, 0xffffffff), 0);
	code("wait: the same batch again", L->wait(c, b, 0), 0);
	code("wait: context 0", L->wait(0, b, 0xffffffff), E_CONTEXT);
	code("wait: a context never given", L->wait(c + 1000, b, 0xffffffff), E_CONTEXT);
	struct wait_case w0 = { c, 0 }, wn = { c, b + 1 };
	g_L = L;
	expect_stop("wait: batch 0", body_wait, &w0, "never given");
	expect_stop("wait: a number past the last given", body_wait, &wn, "never given");
	g_L = &REAL;
	L->destroy(c);
}

/* ---- the convolution reverb ---------------------------------------------------------------- */

#define MF 3
#define MC 12
struct rv {
	binfo_t info;
	uint8_t *buf;
	size_t bytes;
	rin_t in;
	ring_t in_ring[MC], *hist[MC];
	const void *inch[MC];
	rfilt_t f[MF];
	ring_t f_ring[MF][MC], *f_list[MF][MC];
	rout_t o[MF];
	void *o_samples[MF][MC], *o_ws[MF][MC];
	const rfilt_t *fl[MF];
	const rout_t *ol[MF];
	float g[MF];
	const float *gains;
	uint32_t n;
};
struct shape {
	uint32_t block, in_ch, in_fmt, in_blocks, current, available, n;
	uint32_t f_ch[MF], f_blocks[MF], f_fmt[MF];
	float g[MF];
	size_t bytes;
	uint64_t off;
};
/* region numbers of ADDR: 1 input rings, 2 input channels, 3-5 filter rings, 6-8 output samples,
 * 9-11 workspaces */
static struct rv *rv_make(const struct shape *s)
{
	struct rv *x = mem(sizeof *x, 0);
	x->in = (rin_t){ s->block, s->in_blocks, s->in_ch, s->in_fmt, s->current, s->available, x->hist, x->inch, 0x77 };
	for (uint32_t c = 0; c < MC; c++) {
		x->in_ring[c] = (ring_t){ PTR(1, c), NULL };
		x->hist[c] = &x->in_ring[c];
		x->inch[c] = PTR(2, c);
	}
	for (uint32_t f = 0; f < MF; f++) {
		x->f[f] = (rfilt_t){ s->block, s->f_blocks[f], s->f_ch[f], s->f_fmt[f], NULL, x->f_list[f] };
		for (uint32_t k = 0; k < MC; k++) {
			x->f_ring[f][k] = (ring_t){ PTR(3 + f, k), NULL };
			x->f_list[f][k] = &x->f_ring[f][k];
			x->o_samples[f][k] = PTR(6 + f, k);
			x->o_ws[f][k] = PTR(9 + f, k);
		}
		uint32_t oc = s->in_ch > s->f_ch[f] ? s->in_ch : s->f_ch[f];
		x->o[f] = (rout_t){ s->block, oc, x->o_samples[f], x->o_ws[f], 0.9f, 0.8f, (void *const *)(uintptr_t)8 };
		x->fl[f] = &x->f[f];
		x->ol[f] = &x->o[f];
		x->g[f] = s->g[f];
	}
	x->gains = x->g;
	x->n = s->n;
	x->buf = mem(s->bytes, FILL);
	x->bytes = s->bytes;
	x->info = (binfo_t){ x->buf, s->off, s->bytes };
	return x;
}
static int rv_call(const struct lib *L, struct rv *x)
{
	return L->reverb(&x->info, 1, &x->in, x->n, x->fl, x->gains, x->ol);
}
static void rv_image(const char *what, struct rv *x, const struct img *m, uint64_t off, uint64_t size)
{
	char w[160];
	snprintf(w, sizeof w, "%s: the buffer", what);
	same(w, x->buf, m->b, x->bytes);
	snprintf(w, sizeof w, "%s: the offset", what);
	eq(w, x->info.offset, off);
	snprintf(w, sizeof w, "%s: the size", what);
	eq(w, x->info.size, size);
}
static void rv_ring(const char *what, struct rv *x, uint32_t current, uint32_t available)
{
	char w[160];
	snprintf(w, sizeof w, "%s: current block", what);
	eq(w, x->in.current, current);
	snprintf(w, sizeof w, "%s: available blocks", what);
	eq(w, x->in.available, available);
	snprintf(w, sizeof w, "%s: pending blocks not touched", what);
	eq(w, x->in.pending, 0x77);
}

/* one stereo input against one stereo filter, 256-sample blocks, format 0: everything written */
static const struct shape S_ONE = { 256, 2, 0, 4, 0, 0, 1, { 2 }, { 3 }, { 0 }, { 0.4375f }, 0x800, 0 };
static void check_rv_one(const struct lib *L)
{
	struct rv *x = rv_make(&S_ONE);
	code("reverb one filter: answer", rv_call(L, x), 0);
	rv_ring("reverb one filter", x, 3, 1);
	struct img m = img_new(x->buf, 0x800, 0, 0x800);
	uint64_t in[2] = { ADDR(2, 0), ADDR(2, 1) }, out[2] = { ADDR(1, 0) + 3 * 2048, ADDR(1, 1) + 3 * 2048 };
	img_fft(&m, 256, 0, 2, in, out);
	/* bits 19 (equal counts), 21 (input format 0), 23 (filter format 0); 0 << 29 (one filter); bit 34
	 * (64 - clz32(2)); bit 40 (71 - clz32(1)); 3 << 45 (smallest block count); 0xC << 8 (256) */
	img_word(&m, 0x0000610400A80C00ull);
	for (uint32_t c = 0; c < 2; c++) {
		struct t_job j = { ADDR(1, c), 3 * 2048, 4 * 2048, 1, 1,
				   { { ADDR(3, c), 1, 0, 0, ADDR(9, c), ADDR(6, c), 0.4375f, 1 } } };
		img_job(&m, &j, 256, 0x1030A);
	}
	rv_image("reverb one filter", x, &m, 216, 0x300);
	/* the same words, written out */
	eq("reverb one filter: FFT word 0", get8(x->buf, 0), 0x800);
	eq("reverb one filter: FFT word 1", get8(x->buf, 8), 0xD0A);
	eq("reverb one filter: transform 0, word 0", get8(x->buf, 16), 0x0000000400000006ull);
	eq("reverb one filter: transform 0 reads channel 0", get8(x->buf, 24), ADDR(2, 0));
	eq("reverb one filter: transform 0, word 4", get8(x->buf, 48), 0x80A);
	eq("reverb one filter: transform 0, word 5", get8(x->buf, 56), 0x0000000800000008ull);
	eq("reverb one filter: transform 0 writes ring 0 at block 3", get8(x->buf, 64), ADDR(1, 0) + 6144);
	eq("reverb one filter: job 0, word 0", get8(x->buf, 136), 0x028000000000000Dull);
	eq("reverb one filter: job 0's descriptor at the end", get8(x->buf, 144), (uintptr_t)(x->buf + 0x580));
	eq("reverb one filter: job 0, word 2", get8(x->buf, 152), 0x1030A);
	eq("reverb one filter: descriptor, slot 0 total", get8(x->buf, 0x580 + 0x148) & 0xFFFFFFFF, 8192);
	eq("reverb one filter: descriptor, entry 0's gain", get8(x->buf, 0x580 + 0x1C0) & 0xFFFFFFFF, 0x3EE00000);
}

/* a second block behind the first in the same buffer */
static void check_rv_second(const struct lib *L)
{
	struct shape s = S_ONE;
	s.bytes = 0x1000;
	struct rv *x = rv_make(&s);
	code("reverb second block: first", rv_call(L, x), 0);
	code("reverb second block: second", rv_call(L, x), 0);
	rv_ring("reverb second block", x, 2, 2);
	struct img m = img_new(x->buf, 0x1000, 0, 0x1000);
	for (uint32_t call = 0; call < 2; call++) {
		uint32_t cur = 3 - call, len = call + 1;
		uint64_t in[2] = { ADDR(2, 0), ADDR(2, 1) }, out[2] = { ADDR(1, 0) + cur * 2048, ADDR(1, 1) + cur * 2048 };
		img_fft(&m, 256, 0, 2, in, out);
		img_word(&m, 0x0000610400A80C00ull);
		for (uint32_t c = 0; c < 2; c++) {
			struct t_job j = { ADDR(1, c), cur * 2048, 4 * 2048, 1, 1,
					   { { ADDR(3, c), len, 0, 0, ADDR(9, c), ADDR(6, c), 0.4375f, 1 } } };
			img_job(&m, &j, 256, 0x1030A);
		}
	}
	rv_image("reverb second block", x, &m, 432, 0x1000 - 4 * 0x280);
}

/* a mono input against two mono filters of 2 and 5 blocks, 4 available: the longer goes first */
static const struct shape S_TWO = { 512, 1, 0, 6, 2, 3, 2, { 1, 1 }, { 2, 5 }, { 0, 0 }, { 0.3125f, 0.6875f }, 0x800, 0x80 };
static void check_rv_two(const struct lib *L)
{
	struct rv *x = rv_make(&S_TWO);
	code("reverb two filters: answer", rv_call(L, x), 0);
	rv_ring("reverb two filters", x, 1, 4);
	struct img m = img_new(x->buf, 0x800, 0x80, 0x800);
	uint64_t in[1] = { ADDR(2, 0) }, out[1] = { ADDR(1, 0) + 1 * 4096 };
	img_fft(&m, 512, 0, 1, in, out);
	/* bits 19, 21, 23; 1 << 29 (two filters); bit 33; bit 39 (mono filter); 2 << 45; 0xD << 8 */
	img_word(&m, 0x0000408220A80D00ull);
	struct t_job j = { ADDR(1, 0), 1 * 4096, 6 * 4096, 1, 2,
			   { { ADDR(3, 0), 2, 0, 0, ADDR(9, 0), ADDR(6, 0), 0.3125f, 1 },
			     { ADDR(4, 0), 4, 0, 0, ADDR(10, 0), ADDR(7, 0), 0.6875f, 1 } } };
	img_job(&m, &j, 512, 0x1030A);
	rv_image("reverb two filters", x, &m, 0x80 + 72 + 8 + 40, 0x800 - 0x280);
	uint64_t d = 0x800 - 0x280;
	eq("reverb two filters: slot 1 is the 4-block filter", get8(x->buf, d + 8), ADDR(4, 0));
	eq("reverb two filters: the order bytes (entry 0 to slot 2, entry 1 to slot 1)",
	   get8(x->buf, d + 0x16C) & 0xFFFF, 0x0001);
	eq("reverb two filters: slot 0's length is the longest", get8(x->buf, d + 0x48) & 0xFFFFFFFF, 4);
	/* B1: the per-position fields follow the slots: position 0 is the 4-block filter's */
	eq("reverb two filters: position 0's workspace", get8(x->buf, d + 0x180), ADDR(10, 0));
	eq("reverb two filters: position 0's gain (0.6875)", get8(x->buf, d + 0x1C0) & 0xFFFFFFFF, 0x3F300000);
	eq("reverb two filters: position 0's output", get8(x->buf, d + 0x200), ADDR(7, 0));
	eq("reverb two filters: position 1's workspace", get8(x->buf, d + 0x188), ADDR(9, 0));
	eq("reverb two filters: position 1's gain (0.3125)", get8(x->buf, d + 0x1C4) & 0xFFFFFFFF, 0x3EA00000);
}

/* a mono input against a nine-channel filter, no gain list: eight entries, then one */
static const struct shape S_NINE = { 256, 1, 0, 5, 0, 0, 1, { 9 }, { 4 }, { 0 }, { 0 }, 0x800, 0 };
static void check_rv_nine(const struct lib *L)
{
	struct rv *x = rv_make(&S_NINE);
	x->gains = NULL;
	code("reverb nine channels: answer", rv_call(L, x), 0);
	rv_ring("reverb nine channels", x, 4, 1);
	struct img m = img_new(x->buf, 0x800, 0, 0x800);
	uint64_t in[1] = { ADDR(2, 0) }, out[1] = { ADDR(1, 0) + 4 * 2048 };
	img_fft(&m, 256, 0, 1, in, out);
	/* bits 17 (mono input, wider filter), 21, 23; bit 33; bit 43 (71 - clz32(8)); 4 << 45; 0xC << 8 */
	img_word(&m, 0x0000880200A20C00ull);
	struct t_job a = { ADDR(1, 0), 4 * 2048, 5 * 2048, 1, 8, { { 0 } } }, b = { ADDR(1, 0), 4 * 2048, 5 * 2048, 1, 1, { { 0 } } };
	for (uint32_t k = 0; k < 9; k++) {
		struct t_entry e = { ADDR(3, k), 1, 0, 0, ADDR(9, k), ADDR(6, k), 1.0f, 1 };
		if (k < 8)
			a.e[k] = e;
		else
			b.e[0] = e;
	}
	img_job(&m, &a, 256, 0x1030A);
	img_job(&m, &b, 256, 0x1030A);
	rv_image("reverb nine channels", x, &m, 72 + 8 + 80, 0x800 - 2 * 0x280);
	eq("reverb nine channels: no gain list is 1.0", get8(x->buf, 0x580 + 0x1C0) & 0xFFFFFFFF, 0x3F800000);
	eq("reverb nine channels: first job, entries + 1", get8(x->buf, 0x580 + 0x17C) & 0xFFFFFFFF, 9);
}

/* format 1: a stereo input (4 bytes a slot sample) shared by one mono format-0 filter */
static const struct shape S_FMT1 = { 256, 2, 1, 4, 0, 0, 1, { 1 }, { 3 }, { 0 }, { 0.5f }, 0x800, 0 };
static void check_rv_format1(const struct lib *L)
{
	struct rv *x = rv_make(&S_FMT1);
	code("reverb format 1: answer", rv_call(L, x), 0);
	struct img m = img_new(x->buf, 0x800, 0, 0x800);
	/* reversed: transform 0 is channel 1 */
	uint64_t in[2] = { ADDR(2, 1), ADDR(2, 0) }, out[2] = { ADDR(1, 1) + 3 * 1024, ADDR(1, 0) + 3 * 1024 };
	img_fft(&m, 256, 1, 2, in, out);
	/* bits 18 (mono filter, wider input), 20 (input format 1), 23; bit 34; bit 39; 3 << 45; 0xC << 8 */
	img_word(&m, 0x0000608400940C00ull);
	for (uint32_t c = 0; c < 2; c++) {
		struct t_job j = { ADDR(1, c), 3 * 1024, 4 * 1024, 0, 1,
				   { { ADDR(3, 0), 1, 0, 0, ADDR(9, c), ADDR(6, c), 0.5f, 1 } } };
		img_job(&m, &j, 256, 0x1030A);
	}
	rv_image("reverb format 1", x, &m, 216, 0x300);
	eq("reverb format 1: transform 0 reads channel 1", get8(x->buf, 24), ADDR(2, 1));
	eq("reverb format 1: output format 1 in word 4", get8(x->buf, 48), 0x90A);
	eq("reverb format 1: half the output in word 5", get8(x->buf, 56), 0x0000000400000008ull);
	eq("reverb format 1: format-0 slots (the filter's only)", get8(x->buf, 0x580 + 0x178) & 0xFFFFFFFF, 2);
}

/* 128-sample blocks (256 points), a format-1 filter */
static const struct shape S_128 = { 128, 1, 0, 8, 0, 0, 1, { 1 }, { 8 }, { 1 }, { 0.25f }, 0x400, 0 };
static void check_rv_128(const struct lib *L)
{
	struct rv *x = rv_make(&S_128);
	code("reverb 128 blocks: answer", rv_call(L, x), 0);
	struct img m = img_new(x->buf, 0x400, 0, 0x400);
	uint64_t in[1] = { ADDR(2, 0) }, out[1] = { ADDR(1, 0) + 7 * 1024 };
	img_fft(&m, 128, 0, 1, in, out);
	/* bits 19, 21, 22 (filter format 1); bit 33; bit 39; min(8, 7) << 45; 0xB << 8 */
	img_word(&m, 0x0000E08200680B00ull);
	struct t_job j = { ADDR(1, 0), 7 * 1024, 8 * 1024, 1, 1, { { ADDR(3, 0), 1, 0, 0, ADDR(9, 0), ADDR(6, 0), 0.25f, 0 } } };
	img_job(&m, &j, 128, 0x1030A);
	rv_image("reverb 128 blocks", x, &m, 120, 0x400 - 0x280);
	eq("reverb 128 blocks: FFT word 0", get8(x->buf, 0), 0x700);
	eq("reverb 128 blocks: transform word 0", get8(x->buf, 16), 0x0000000200000006ull);
}

/* 1024-sample blocks (2048 points), input format 1: the 2048-point words and 0x1000A */
static const struct shape S_1024 = { 1024, 1, 1, 2, 0, 0, 1, { 1 }, { 2 }, { 0 }, { 0.75f }, 0x400, 0 };
static void check_rv_1024(const struct lib *L)
{
	struct rv *x = rv_make(&S_1024);
	code("reverb 1024 blocks: answer", rv_call(L, x), 0);
	struct img m = img_new(x->buf, 0x400, 0, 0x400);
	uint64_t in[1] = { ADDR(2, 0) }, out[1] = { ADDR(1, 0) + 1 * 4096 };
	img_fft(&m, 1024, 1, 1, in, out);
	/* bits 19, 20, 23; bit 33; bit 39; 2 << 45; 0xE << 8 */
	img_word(&m, 0x0000408200980E00ull);
	struct t_job j = { ADDR(1, 0), 1 * 4096, 2 * 4096, 0, 1, { { ADDR(3, 0), 1, 0, 0, ADDR(9, 0), ADDR(6, 0), 0.75f, 1 } } };
	img_job(&m, &j, 1024, 0x1000A);
	rv_image("reverb 1024 blocks", x, &m, 120, 0x400 - 0x280);
	eq("reverb 1024 blocks: FFT word 1", get8(x->buf, 8), 0x80A);
	eq("reverb 1024 blocks: transform word 3", get8(x->buf, 40), 0x60A);
	eq("reverb 1024 blocks: transform word 4", get8(x->buf, 48), 0x50A);
	eq("reverb 1024 blocks: job word 2", get8(x->buf, 72 + 8 + 16), 0x1000A);
}

/* metadata: a mono input against a stereo filter; the filter's own metadata, and channel 1's */
static const struct shape S_META = { 256, 1, 0, 4, 0, 0, 1, { 2 }, { 3 }, { 0 }, { 0.125f }, 0x400, 0 };
static void check_rv_metadata(const struct lib *L)
{
	for (int with_filter = 1; with_filter >= 0; with_filter--) {
		const char *what = with_filter ? "reverb metadata, filter and channel" : "reverb metadata, channel only";
		struct rv *x = rv_make(&S_META);
		uint64_t fmeta = with_filter ? ADDR(14, 0) + 4 : 0, rmeta = ADDR(14, 1) + 8;
		x->f[0].meta = (const void *)(uintptr_t)fmeta;
		x->f_ring[0][1].meta = (const void *)(uintptr_t)rmeta;
		code(what, rv_call(L, x), 0);
		struct img m = img_new(x->buf, 0x400, 0, 0x400);
		uint64_t in[1] = { ADDR(2, 0) }, out[1] = { ADDR(1, 0) + 3 * 2048 };
		img_fft(&m, 256, 0, 1, in, out);
		/* bits 17, 21, 23, 26 (a channel's metadata), 27 (a filter's); bit 33; bit 40; 3 << 45; 0xC << 8 */
		img_word(&m, with_filter ? 0x000061020CA20C00ull : 0x0000610204A20C00ull);
		struct t_job j = { ADDR(1, 0), 3 * 2048, 4 * 2048, 1, 2,
				   { { ADDR(3, 0), 1, 0, fmeta, ADDR(9, 0), ADDR(6, 0), 0.125f, 1 },
				     { ADDR(3, 1), 1, rmeta, fmeta, ADDR(9, 1), ADDR(6, 1), 0.125f, 1 } } };
		img_job(&m, &j, 256, 0x1000A);
		rv_image(what, x, &m, 120, 0x400 - 0x280);
	}
}

/* the fixture most refusals use: mono input, mono filter, 256-sample blocks, 4 and 3 blocks */
static const struct shape S_MONO = { 256, 1, 0, 4, 0, 0, 1, { 1 }, { 3 }, { 0 }, { 0.5f }, 0x1000, 0 };
/* its FFT stage (72 bytes) as the expected image at `off` */
static struct img mono_fft_image(struct rv *x, uint64_t off)
{
	struct img m = img_new(x->buf, x->bytes, off, x->bytes);
	uint64_t in[1] = { ADDR(2, 0) }, out[1] = { ADDR(1, 0) + 3 * 2048 };
	img_fft(&m, 256, 0, 1, in, out);
	return m;
}

typedef void (*mut_fn)(struct rv *x);
#define MUT(name, body) static void name(struct rv *x) { body; }
/* point 1 */
MUT(m_block64, x->in.block = 64)
MUT(m_block384, x->in.block = 384)
MUT(m_block2048, x->in.block = 2048)
MUT(m_null_filter, x->fl[0] = NULL)
MUT(m_filter_no_blocks, x->f[0].blocks = 0)
MUT(m_no_history, x->in.history = NULL)
MUT(m_input_no_blocks, x->in.blocks = 0)
MUT(m_second_filter_null, { x->n = 2; x->fl[1] = NULL; })
/* point 4 */
MUT(m_channels0, x->in.channels = 0)
MUT(m_channels257, x->in.channels = 257)
MUT(m_no_input_list, x->in.in = NULL)
MUT(m_format2, x->in.format = 2)
MUT(m_null_ring, x->hist[0] = NULL)
MUT(m_ring_meta, x->in_ring[0].meta = PTR(14, 2))
MUT(m_ring_no_samples, x->in_ring[0].samples = NULL)
MUT(m_null_input, x->inch[0] = NULL)
/* point 6 */
MUT(m_n0, x->n = 0)
/* point 7, the filter's own */
MUT(m_no_channel_list, x->f[0].rings = NULL)
MUT(m_null_output, x->ol[0] = NULL)
MUT(m_no_workspace_list, x->o[0].workspace = NULL)
MUT(m_no_sample_list, x->o[0].samples = NULL)
MUT(m_filter_block, x->f[0].block = 512)
MUT(m_output_block, x->o[0].block = 512)
MUT(m_filter_no_channels, x->f[0].channels = 0)
MUT(m_output_channels, x->o[0].channels = 2)
MUT(m_filter_meta_off, x->f[0].meta = (uint8_t *)PTR(14, 3) + 2)
MUT(m_filter_format2, x->f[0].format = 2)
MUT(m_filter_meta_off_format2, { x->f[0].meta = (uint8_t *)PTR(14, 3) + 2; x->f[0].format = 2; })
/* point 7, per filter channel */
MUT(m_fring_null, x->f_list[0][0] = NULL)
MUT(m_fring_no_samples, x->f_ring[0][0].samples = NULL)
MUT(m_ws_null, x->o_ws[0][0] = NULL)
MUT(m_out_null, x->o_samples[0][0] = NULL)
MUT(m_fring_meta_off, x->f_ring[0][0].meta = (uint8_t *)PTR(14, 4) + 2)
MUT(m_fring_off, x->f_ring[0][0].samples = (uint8_t *)PTR(3, 0) + 8)
MUT(m_ws_off, x->o_ws[0][0] = (uint8_t *)PTR(9, 0) + 8)
MUT(m_out_off, x->o_samples[0][0] = (uint8_t *)PTR(6, 0) + 8)
MUT(m_fring_no_samples_ws_off, { x->f_ring[0][0].samples = NULL; x->o_ws[0][0] = (uint8_t *)PTR(9, 0) + 8; })

/* what a refusal leaves: 1 nothing (the ring where it was), 4 the ring moved and nothing written,
 * 6 the ring moved and the FFT stage written (the header's place not) */
struct refusal {
	const char *what;
	mut_fn mut;
	uint32_t code;
	int leaves;
};
static void check_rv_refusals(const struct lib *L)
{
	static const struct refusal r[] = {
		{ "reverb 1: block size 64", m_block64, E_POINTER, 1 },
		{ "reverb 1: block size 384", m_block384, E_POINTER, 1 },
		{ "reverb 1: block size 2048", m_block2048, E_POINTER, 1 },
		{ "reverb 1: a null filter", m_null_filter, E_POINTER, 1 },
		{ "reverb 1: a filter of 0 blocks", m_filter_no_blocks, E_POINTER, 1 },
		{ "reverb 1: no history", m_no_history, E_POINTER, 1 },
		{ "reverb 1: an input of 0 blocks", m_input_no_blocks, E_POINTER, 1 },
		{ "reverb 1: the second of two filters null", m_second_filter_null, E_POINTER, 1 },
		{ "reverb 4: 0 channels", m_channels0, E_POINTER, 4 },
		{ "reverb 4: 257 channels", m_channels257, E_POINTER, 4 },
		{ "reverb 4: no input list", m_no_input_list, E_POINTER, 4 },
		{ "reverb 4: sample format 2", m_format2, E_POINTER, 4 },
		{ "reverb 4: a null ring entry", m_null_ring, E_POINTER, 4 },
		{ "reverb 4: a ring with block metadata", m_ring_meta, E_POINTER, 4 },
		{ "reverb 4: a ring with no samples", m_ring_no_samples, E_POINTER, 4 },
		{ "reverb 4: a null input", m_null_input, E_POINTER, 4 },
		{ "reverb 6: n = 0", m_n0, E_POINTER, 6 },
		{ "reverb 7: no channel list", m_no_channel_list, E_POINTER, 6 },
		{ "reverb 7: no output", m_null_output, E_POINTER, 6 },
		{ "reverb 7: no workspace list", m_no_workspace_list, E_POINTER, 6 },
		{ "reverb 7: no sample list", m_no_sample_list, E_POINTER, 6 },
		{ "reverb 7: the filter's block size", m_filter_block, E_POINTER, 6 },
		{ "reverb 7: the output's block size", m_output_block, E_POINTER, 6 },
		{ "reverb 7: 0 filter channels", m_filter_no_channels, E_POINTER, 6 },
		{ "reverb 7: the output's channel count", m_output_channels, E_POINTER, 6 },
		{ "reverb 7: filter metadata off 4", m_filter_meta_off, E_ALIGN, 6 },
		{ "reverb 7: filter sample format 2", m_filter_format2, E_POINTER, 6 },
		{ "reverb 7: filter metadata off 4 and format 2 (alignment first)", m_filter_meta_off_format2, E_ALIGN, 6 },
		{ "reverb 7: a null filter ring", m_fring_null, E_POINTER, 6 },
		{ "reverb 7: a filter ring with no samples", m_fring_no_samples, E_POINTER, 6 },
		{ "reverb 7: a null workspace", m_ws_null, E_POINTER, 6 },
		{ "reverb 7: a null output channel", m_out_null, E_POINTER, 6 },
		{ "reverb 7: filter ring metadata off 4", m_fring_meta_off, E_ALIGN, 6 },
		{ "reverb 7: filter ring samples off 128", m_fring_off, E_ALIGN, 6 },
		{ "reverb 7: a workspace off 128", m_ws_off, E_ALIGN, 6 },
		{ "reverb 7: an output channel off 128", m_out_off, E_ALIGN, 6 },
		{ "reverb 7: no samples and a workspace off 128 (pointer first)", m_fring_no_samples_ws_off, E_POINTER, 6 },
	};
	for (size_t i = 0; i < sizeof r / sizeof r[0]; i++) {
		struct rv *x = rv_make(&S_MONO);
		r[i].mut(x);
		uint8_t before[sizeof(rin_t)];
		memcpy(before, &x->in, sizeof before);
		code(r[i].what, rv_call(L, x), r[i].code);
		char w[160];
		if (r[i].leaves == 1) {
			snprintf(w, sizeof w, "%s: the input record as it was", r[i].what);
			same(w, (const uint8_t *)&x->in, before, sizeof before);
		} else {
			rv_ring(r[i].what, x, 3, 1);
		}
		struct img m = r[i].leaves == 6 ? mono_fft_image(x, 0) : img_new(x->buf, x->bytes, 0, x->bytes);
		rv_image(r[i].what, x, &m, 0, 0x1000);
		free(m.b);
	}
	/* no info, a mode other than 1, no input, no filter list: nothing to look at afterwards */
	struct rv *x = rv_make(&S_MONO);
	code("reverb 1: no info", L->reverb(NULL, 1, &x->in, 1, x->fl, x->g, x->ol), E_POINTER);
	code("reverb 1: mode 0", L->reverb(&x->info, 0, &x->in, 1, x->fl, x->g, x->ol), E_POINTER);
	code("reverb 1: mode 2", L->reverb(&x->info, 2, &x->in, 1, x->fl, x->g, x->ol), E_POINTER);
	code("reverb 1: no input", L->reverb(&x->info, 1, NULL, 1, x->fl, x->g, x->ol), E_POINTER);
	code("reverb 1: no filter list", L->reverb(&x->info, 1, &x->in, 1, NULL, x->g, x->ol), E_POINTER);
	rv_ring("reverb 1: after those four", x, 0, 0);
	code("reverb 6: no output list", L->reverb(&x->info, 1, &x->in, 1, x->fl, x->g, NULL), E_POINTER);
	rv_ring("reverb 6: no output list", x, 3, 1);
	struct img m = mono_fft_image(x, 0);
	rv_image("reverb 6: no output list", x, &m, 0, 0x1000);
	/* a null filter past n is not looked at */
	x = rv_make(&S_MONO);
	x->fl[1] = NULL;
	code("reverb 1: a null filter past n", rv_call(L, x), 0);
	/* the ring's move, its edges */
	static const struct { uint32_t cur, avail, want_cur, want_avail; } mv[] = {
		{ 0, 0, 3, 1 }, { 2, 0, 3, 1 }, { 0, 2, 3, 3 }, { 2, 2, 1, 3 }, { 1, 4, 0, 4 }, { 4, 3, 3, 4 }, { 9, 0, 3, 1 },
	};
	for (size_t i = 0; i < sizeof mv / sizeof mv[0]; i++) {
		struct shape s = S_MONO;
		s.current = mv[i].cur;
		s.available = mv[i].avail;
		x = rv_make(&s);
		char w[96];
		snprintf(w, sizeof w, "reverb 3: the ring from block %u, %u available", mv[i].cur, mv[i].avail);
		code(w, rv_call(L, x), 0);
		rv_ring(w, x, mv[i].want_cur, mv[i].want_avail);
	}
}

/* room: bytes left -> how much of the 72-byte FFT stage, and whether the header and the job */
static void check_rv_room(const struct lib *L)
{
	static const struct { uint64_t left; uint32_t code; uint64_t fft; int job; } r[] = {
		{ 0, E_FULL, 0, 0 },    { 15, E_FULL, 0, 0 },          { 16, E_FULL, 16, 0 },
		{ 55, E_FULL, 16, 0 },  { 56, E_FULL, 56, 0 },          { 71, E_FULL, 56, 0 },
		{ 72, E_FULL, 72, 0 },  { 79, E_FULL, 72, 0 },          { 80, E_FULL, 72, 0 },
		{ 80 + 0x2A7, E_FULL, 72, 0 }, { 80 + 0x2A8, 0, 72, 1 },
	};
	for (size_t i = 0; i < sizeof r / sizeof r[0]; i++) {
		const uint64_t size = 0x1000, off = size - r[i].left;
		struct shape s = S_MONO;
		s.off = off;
		struct rv *x = rv_make(&s);
		char w[96];
		snprintf(w, sizeof w, "reverb room: %#llx bytes left", (unsigned long long)r[i].left);
		code(w, rv_call(L, x), r[i].code);
		rv_ring(w, x, 3, 1);
		struct img full = mono_fft_image(x, off);
		/* bits 19, 21, 23; bit 33; bit 39; 3 << 45; 0xC << 8 */
		img_word(&full, 0x0000608200A80C00ull);
		struct t_job j = { ADDR(1, 0), 3 * 2048, 4 * 2048, 1, 1,
				   { { ADDR(3, 0), 1, 0, 0, ADDR(9, 0), ADDR(6, 0), 0.5f, 1 } } };
		img_job(&full, &j, 256, 0x1030A);
		if (r[i].job) {
			rv_image(w, x, &full, off + 120, size - 0x280);
		} else {
			struct img cut = img_new(x->buf, x->bytes, off, size);
			struct img fft = mono_fft_image(x, off);  /* the FFT words alone (the job's descriptor may overlap them) */
			memcpy(cut.b + off, fft.b + off, r[i].fft);
			free(fft.b);
			rv_image(w, x, &cut, off, size);
			free(cut.b);
		}
		free(full.b);
	}
	/* two jobs, room for one: the first stays, nothing of the second */
	struct shape s = S_ONE;
	s.bytes = 0x1000;
	s.off = 0x1000 - (136 + 0x2A8 + 0x2A7);
	struct rv *x = rv_make(&s);
	code("reverb room: two jobs, room for one", rv_call(L, x), E_FULL);
	struct img m = img_new(x->buf, 0x1000, s.off, 0x1000);
	uint64_t in[2] = { ADDR(2, 0), ADDR(2, 1) }, out[2] = { ADDR(1, 0) + 3 * 2048, ADDR(1, 1) + 3 * 2048 };
	img_fft(&m, 256, 0, 2, in, out);
	m.off += 8;                              /* the header's place, not written */
	struct t_job j = { ADDR(1, 0), 3 * 2048, 4 * 2048, 1, 1, { { ADDR(3, 0), 1, 0, 0, ADDR(9, 0), ADDR(6, 0), 0.4375f, 1 } } };
	img_job(&m, &j, 256, 0x1030A);
	rv_image("reverb room: two jobs, room for one", x, &m, s.off, 0x1000);
}

static void body_rv(void *arg)
{
	struct rv *x = arg;
	printf("[acm] answered %#x\n", (unsigned)rv_call(g_L, x));
}
static struct rv *rv_with(const struct shape *s, mut_fn mut)
{
	struct rv *x = rv_make(s);
	if (mut)
		mut(x);
	return x;
}
MUT(m_current_past, { x->in.current = 5; x->in.available = 1; })
MUT(m_ring_big8, { x->in.block = 1024; x->f[0].block = 1024; x->o[0].block = 1024; x->in.blocks = 524288; })
MUT(m_ring_big4, { x->in.block = 1024; x->f[0].block = 1024; x->o[0].block = 1024; x->in.format = 1; x->in.blocks = 1048576; })
MUT(m_ring_fmt2_slot4, { x->in.block = 1024; x->f[0].block = 1024; x->o[0].block = 1024; x->in.format = 2; x->in.blocks = 524288; })
MUT(m_ring_fmt2_big, { x->in.block = 1024; x->f[0].block = 1024; x->o[0].block = 1024; x->in.format = 2; x->in.blocks = 1048576; })
MUT(m_avail_max, x->in.available = 0xFFFFFFFFu)
MUT(m_offset_past, x->info.offset = x->info.size + 8)
MUT(m_no_buffer, x->info.buffer = NULL)
MUT(m_meta_one_channel, x->f_ring[0][0].meta = PTR(14, 5))
MUT(m_second_channel_ring_null, x->f_list[0][1] = NULL)
MUT(m_ninth_ring_null, x->f_list[0][8] = NULL)
MUT(m_channel_before_filter, { x->n = 2; x->f_ring[0][0].samples = (uint8_t *)PTR(3, 0) + 8; x->f[1].block = 512; })
MUT(m_refusal_no_job_room, { x->info.offset = x->info.size - 80; x->o_ws[0][0] = NULL; })
MUT(m_full_before_channel_1, { x->info.offset = x->info.size - (136 + 0x2A7); x->f_list[0][1] = NULL; })
MUT(m_input_blocks_3, { x->in.blocks = 3; x->f[0].blocks = 9; })
MUT(m_input_blocks_8, { x->in.blocks = 8; x->f[0].blocks = 9; })
MUT(m_input1_off, x->inch[1] = (uint8_t *)PTR(2, 1) + 64)
MUT(m_input0_off, x->inch[0] = (uint8_t *)PTR(2, 0) + 64)
MUT(m_ring1_off, x->in_ring[1].samples = (uint8_t *)PTR(1, 1) + 8)
MUT(m_ring0_off, x->in_ring[0].samples = (uint8_t *)PTR(1, 0) + 8)

/* the stops that remain: point 2's two guards (unmeasured) and gap P2 */
static void check_rv_stops(const struct lib *L)
{
	g_L = L;
	expect_stop("reverb 2: the current block past the count, blocks available", body_rv, rv_with(&S_MONO, m_current_past),
		    "past its 4 blocks");
	expect_stop("reverb 2: a ring of 2^32 bytes, format 0", body_rv, rv_with(&S_MONO, m_ring_big8), "over 32 bits");
	expect_stop("reverb 2: a ring of 2^32 bytes, format 1", body_rv, rv_with(&S_MONO, m_ring_big4), "over 32 bits");
	expect_stop("reverb 2: a ring of 2^32 bytes, format 2 (4 bytes a sample)", body_rv, rv_with(&S_MONO, m_ring_fmt2_big),
		    "over 32 bits");
	expect_stop("reverb 5: room and no buffer (gap P2)", body_rv, rv_with(&S_MONO, m_no_buffer), "gap P2");
	g_L = &REAL;

	/* the edges that do not stop */
	struct rv *x = rv_make(&S_MONO);
	x->in.current = 9;                       /* past the count with nothing available */
	code("reverb 2: the current block past the count, none available", rv_call(L, x), 0);
	x = rv_make(&S_MONO);
	x->in.current = 4;
	x->in.available = 1;                     /* equal to the count */
	code("reverb 2: the current block at the count", rv_call(L, x), 0);
	rv_ring("reverb 2: the current block at the count", x, 3, 2);
	struct shape edge = S_MONO;
	edge.block = 1024;
	edge.in_blocks = 524287;
	edge.f_blocks[0] = 7;
	x = rv_make(&edge);
	code("reverb 2: a ring just under 2^32 bytes, format 0", rv_call(L, x), 0);
	rv_ring("reverb 2: a ring just under 2^32 bytes", x, 524286, 1);
	edge.in_fmt = 1;
	edge.in_blocks = 1048575;
	x = rv_make(&edge);
	code("reverb 2: a ring just under 2^32 bytes, format 1", rv_call(L, x), 0);
	x = rv_make(&S_MONO);
	x->in.format = 2;                        /* a small ring: past point 2, refused at point 4 */
	code("reverb 4: format 2 with a small ring", rv_call(L, x), E_POINTER);
	rv_ring("reverb 4: format 2 with a small ring", x, 3, 1);
	x = rv_make(&S_MONO);
	x->info.buffer = NULL;
	x->info.offset = x->info.size - 15;
	code("reverb 5: no buffer and 15 bytes of room", rv_call(L, x), E_FULL);
}

/* B2, the FFT stage's order: head room, then per transform the input's alignment, room for 40,
 * the five words, the output's alignment, room for 16, the two words; written words stay */
static void fft_case(const struct lib *L, const char *what, const struct shape *s, mut_fn mut, uint64_t left,
		     uint32_t want, uint64_t keep)
{
	struct shape sh = *s;
	sh.off = s->bytes - left;
	struct rv *x = rv_with(&sh, mut);
	code(what, rv_call(L, x), want);
	rv_ring(what, x, 3, 1);
	uint32_t n = s->in_ch, fmt = s->in_fmt, slot = s->block * (fmt == 0 ? 8 : 4);
	uint64_t in[MC], out[MC];
	for (uint32_t t = 0; t < n; t++) {
		uint32_t c = fmt ? n - 1 - t : t;
		in[t] = (uintptr_t)x->inch[c];
		out[t] = (uintptr_t)x->in_ring[c].samples + 3ull * slot;
	}
	struct img full = img_new(x->buf, x->bytes, sh.off, x->bytes);
	img_fft(&full, s->block, fmt, n, in, out);
	struct img cut = img_new(x->buf, x->bytes, sh.off, x->bytes);
	memcpy(cut.b + sh.off, full.b + sh.off, keep);
	rv_image(what, x, &cut, sh.off, x->bytes);
	free(full.b);
	free(cut.b);
}
static void check_rv_fft_order(const struct lib *L)
{
	const uint64_t all = 0x800;
	fft_case(L, "reverb 5: input 0 off 128", &S_ONE, m_input0_off, all, E_ALIGN, 16);
	fft_case(L, "reverb 5: ring 0 (output 0) off 128", &S_ONE, m_ring0_off, all, E_ALIGN, 56);
	fft_case(L, "reverb 5: input 1 off 128 (transform 0 stays)", &S_ONE, m_input1_off, all, E_ALIGN, 72);
	fft_case(L, "reverb 5: ring 1 (output 1) off 128", &S_ONE, m_ring1_off, all, E_ALIGN, 112);
	fft_case(L, "reverb 5: format 1, input 0 off 128 (the second transform)", &S_FMT1, m_input0_off, all, E_ALIGN, 72);
	fft_case(L, "reverb 5: 15 bytes left and input 0 off 128 (room first)", &S_ONE, m_input0_off, 15, E_FULL, 0);
	fft_case(L, "reverb 5: 16 bytes left and input 0 off 128", &S_ONE, m_input0_off, 16, E_ALIGN, 16);
	fft_case(L, "reverb 5: 55 bytes left and output 0 off 128 (room for 40 first)", &S_ONE, m_ring0_off, 55, E_FULL, 16);
	fft_case(L, "reverb 5: 56 bytes left and output 0 off 128", &S_ONE, m_ring0_off, 56, E_ALIGN, 56);
	fft_case(L, "reverb 5: 71 bytes left, output 0 aligned", &S_ONE, NULL, 71, E_FULL, 56);
}

/* the facts that close the earlier gaps (spec, "Recorded facts") */
static void check_rv_facts(const struct lib *L)
{
	/* R1: an offset past the size has no room: FULL, nothing written */
	struct rv *x = rv_with(&S_MONO, m_offset_past);
	code("reverb R1: the offset past the size", rv_call(L, x), E_FULL);
	rv_ring("reverb R1", x, 3, 1);
	struct img none = img_new(x->buf, x->bytes, 0, x->bytes);
	rv_image("reverb R1", x, &none, x->bytes + 8, x->bytes);
	free(none.b);
	/* R2: a format above 1 is 4 bytes a sample: 524288 blocks of 1024 pass the guard */
	x = rv_with(&S_MONO, m_ring_fmt2_slot4);
	code("reverb R2: format 2, 2^31 bytes at 4 a sample, refused at point 4", rv_call(L, x), E_POINTER);
	rv_ring("reverb R2", x, 524287, 1);
	/* R3: the filters' bits OR'd */
	static const struct {
		const char *what;
		struct shape s;
		uint64_t header;
	} r3[] = {
		/* bits 17, 21, 23; 1 << 29; bit 33; bits 40 and 41 (2 and 3 channels); 3 << 45; 0xC << 8 */
		{ "reverb R3: filters of 2 and 3 channels",
		  { 256, 1, 0, 4, 0, 0, 2, { 2, 3 }, { 3, 3 }, { 0, 0 }, { 0.5f, 0.25f }, 0x1000, 0 }, 0x0000630220A20C00ull },
		/* bits 19, 21, 22 and 23; 1 << 29; bit 33; bit 39; 3 << 45; 0xC << 8 */
		{ "reverb R3: filters of formats 0 and 1",
		  { 256, 1, 0, 4, 0, 0, 2, { 1, 1 }, { 3, 3 }, { 0, 1 }, { 0.5f, 0.25f }, 0x1000, 0 }, 0x0000608220E80C00ull },
		/* bits 18 and 19, 21, 23; 1 << 29; bit 34; bits 39 and 40; 3 << 45; 0xC << 8 */
		{ "reverb R3: a mono and a stereo filter on a stereo input",
		  { 256, 2, 0, 4, 0, 0, 2, { 1, 2 }, { 3, 3 }, { 0, 0 }, { 0.5f, 0.25f }, 0x1000, 0 }, 0x0000618420AC0C00ull },
	};
	for (int i = 0; i < 3; i++) {
		const struct shape *s = &r3[i].s;
		x = rv_make(s);
		code(r3[i].what, rv_call(L, x), 0);
		struct img m = img_new(x->buf, 0x1000, 0, 0x1000);
		uint64_t in[2], out[2];
		for (uint32_t c = 0; c < s->in_ch; c++) {
			in[c] = ADDR(2, c);
			out[c] = ADDR(1, c) + 3 * 2048;
		}
		img_fft(&m, 256, 0, s->in_ch, in, out);
		img_word(&m, r3[i].header);
		for (uint32_t c = 0; c < s->in_ch; c++) {
			struct t_job j = { ADDR(1, c), 3 * 2048, 4 * 2048, 1, 0, { { 0 } } };
			for (uint32_t f = 0; f < 2; f++) {
				uint32_t fc = s->f_ch[f];
				uint32_t used = s->in_ch == fc ? 1 : (s->in_ch == 1 ? fc : 1);
				for (uint32_t u = 0; u < used; u++) {
					uint32_t k = s->in_ch == fc ? c : (s->in_ch == 1 ? u : 0);
					uint32_t o = s->in_ch == 1 ? u : c;
					j.e[j.n++] = (struct t_entry){ ADDR(3 + f, k), 1, 0, 0, ADDR(9 + f, o), ADDR(6 + f, o),
								       s->g[f], s->f_fmt[f] == 0 };
				}
			}
			img_job(&m, &j, 256, 0x1030A);
		}
		rv_image(r3[i].what, x, &m, m.off, m.size);
		eq(r3[i].what, get8(x->buf, 16 + 56 * s->in_ch), r3[i].header);
		free(m.b);
	}
	/* R4: the smallest block count starts at the input's */
	x = rv_with(&S_MONO, m_input_blocks_3);
	code("reverb R4: input 3 blocks, filter 9", rv_call(L, x), 0);
	eq("reverb R4: ... 3 in the header", get8(x->buf, 72) >> 45 & 7, 3);
	x = rv_with(&S_MONO, m_input_blocks_8);
	code("reverb R4: input 8 blocks, filter 9", rv_call(L, x), 0);
	eq("reverb R4: ... 7 in the header", get8(x->buf, 72) >> 45 & 7, 7);
	/* R5: word 2 per job: channel 0's job has a ring's metadata, channel 1's has none */
	x = rv_with(&S_ONE, m_meta_one_channel);
	code("reverb R5: metadata in one job of two", rv_call(L, x), 0);
	struct img m = img_new(x->buf, 0x800, 0, 0x800);
	uint64_t in[2] = { ADDR(2, 0), ADDR(2, 1) }, out[2] = { ADDR(1, 0) + 3 * 2048, ADDR(1, 1) + 3 * 2048 };
	img_fft(&m, 256, 0, 2, in, out);
	img_word(&m, 0x0000610400A80C00ull | 1ull << 26);  /* S_ONE's header and bit 26 */
	struct t_job j0 = { ADDR(1, 0), 3 * 2048, 4 * 2048, 1, 1,
			    { { ADDR(3, 0), 1, ADDR(14, 5), 0, ADDR(9, 0), ADDR(6, 0), 0.4375f, 1 } } };
	struct t_job j1 = { ADDR(1, 1), 3 * 2048, 4 * 2048, 1, 1,
			    { { ADDR(3, 1), 1, 0, 0, ADDR(9, 1), ADDR(6, 1), 0.4375f, 1 } } };
	img_job(&m, &j0, 256, 0x1000A);
	img_job(&m, &j1, 256, 0x1030A);
	rv_image("reverb R5", x, &m, 216, 0x300);
	eq("reverb R5: job 0, word 2", get8(x->buf, 136 + 16), 0x1000A);
	eq("reverb R5: job 1, word 2", get8(x->buf, 176 + 16), 0x1030A);
	free(m.b);
	/* R6: available 0xffffffff + 1 wraps to 0, and the min keeps 0 */
	x = rv_with(&S_MONO, m_avail_max);
	code("reverb R6: available 0xffffffff", rv_call(L, x), 0);
	rv_ring("reverb R6", x, 3, 0);
	uint64_t d = 0x1000 - 0x280;
	eq("reverb R6: slot 0's length", get8(x->buf, d + 0x48) & 0xFFFFFFFF, 0);
	eq("reverb R6: the entry's length", get8(x->buf, d + 0x4C) & 0xFFFFFFFF, 0);
	/* R7: the descriptor is zeroed whole: unused slots and the bytes between fields */
	x = rv_make(&S_MONO);
	code("reverb R7: one entry", rv_call(L, x), 0);
	eq("reverb R7: slot 2's samples", get8(x->buf, d + 0x10), 0);
	eq("reverb R7: entry 1's order byte and the next", get8(x->buf, d + 0x16D) & 0xFFFF, 0);
	eq("reverb R7: between the gains and the outputs", get8(x->buf, d + 0x1E0), 0);
	eq("reverb R7: the descriptor's last word", get8(x->buf, d + 0x278), 0);
}

/* R8: per input channel, per filter: the filter's checks, then its channels' (each appended);
 * a job as soon as eight are held, the rest at the channel's end; a refusal leaves the earlier
 * jobs in the buffer and info where it was */
static void check_rv_order(const struct lib *L)
{
	struct rv *x = rv_with(&S_ONE, m_second_channel_ring_null);
	code("reverb R8: a refusal in input channel 1", rv_call(L, x), E_POINTER);
	struct img m = img_new(x->buf, 0x800, 0, 0x800);
	uint64_t in[2] = { ADDR(2, 0), ADDR(2, 1) }, out[2] = { ADDR(1, 0) + 3 * 2048, ADDR(1, 1) + 3 * 2048 };
	img_fft(&m, 256, 0, 2, in, out);
	m.off += 8;                              /* the header's place, not written */
	struct t_job j0 = { ADDR(1, 0), 3 * 2048, 4 * 2048, 1, 1,
			    { { ADDR(3, 0), 1, 0, 0, ADDR(9, 0), ADDR(6, 0), 0.4375f, 1 } } };
	img_job(&m, &j0, 256, 0x1030A);
	rv_image("reverb R8: a refusal in input channel 1 (channel 0's job stays)", x, &m, 0, 0x800);
	free(m.b);

	x = rv_with(&S_NINE, m_ninth_ring_null);
	x->gains = NULL;
	code("reverb R8: a refusal at the ninth entry", rv_call(L, x), E_POINTER);
	m = img_new(x->buf, 0x800, 0, 0x800);
	uint64_t in1[1] = { ADDR(2, 0) }, out1[1] = { ADDR(1, 0) + 4 * 2048 };
	img_fft(&m, 256, 0, 1, in1, out1);
	m.off += 8;
	struct t_job a = { ADDR(1, 0), 4 * 2048, 5 * 2048, 1, 8, { { 0 } } };
	for (uint32_t k = 0; k < 8; k++)
		a.e[k] = (struct t_entry){ ADDR(3, k), 1, 0, 0, ADDR(9, k), ADDR(6, k), 1.0f, 1 };
	img_job(&m, &a, 256, 0x1030A);
	rv_image("reverb R8: a refusal at the ninth entry (the first eight's job stays)", x, &m, 0, 0x800);
	free(m.b);

	struct shape two = S_MONO;               /* two mono filters of 3 blocks */
	two.f_ch[1] = 1;
	two.f_blocks[1] = 3;
	x = rv_with(&two, m_channel_before_filter);
	code("reverb R8: filter 0's channel is checked before filter 1's own checks", rv_call(L, x), E_ALIGN);
	m = mono_fft_image(x, 0);
	rv_image("reverb R8: filter 0's channel first", x, &m, 0, 0x1000);
	free(m.b);

	x = rv_with(&S_MONO, m_refusal_no_job_room);
	code("reverb R8: a refusal before the first job's room is checked", rv_call(L, x), E_POINTER);

	x = rv_with(&S_ONE, m_full_before_channel_1);
	code("reverb R8: channel 0's job has no room, before channel 1's checks", rv_call(L, x), E_FULL);
}

/* a reverb batch at the start */
static void check_rv_start(const struct lib *L)
{
	uint32_t c = 0;
	REAL.create(&c);
	struct rv *x = rv_make(&S_ONE);
	REAL.reverb(&x->info, 1, &x->in, x->n, x->fl, x->gains, x->ol);
	struct start_case s0 = { c, 0, { &x->info }, 1 }, s1 = { c, 1, { &x->info }, 1 };
	g_L = L;
	expect_stop("start: a reverb batch, count 0 (FMOD's form)", body_start, &s0,
		    "an FFT stage of 2 transforms of 512 points, header 0x610400a80c00 (blocks of 256 samples), 2 reverb jobs");
	expect_stop("start: a reverb batch, count 1", body_start, &s1, "holds a convolution reverb");
	g_L = &REAL;
	REAL.destroy(c);
}

/* ---- defective stand-ins (each really calls the library, then breaks one thing) ----------- */

static uint32_t g_first_context;
static int bad_create_repeats(uint32_t *c)
{
	int r = sceAcmContextCreate(c);
	if (r == 0 && c) {
		if (!g_first_context)
			g_first_context = *c;
		*c = g_first_context;
	}
	return r;
}
static int bad_destroy_keeps(uint32_t c)
{
	return c ? 0 : sceAcmContextDestroy(c);
}
static int bad_panner_flips(binfo_t *info, uint32_t ns, const void *const *src, uint32_t sm, uint32_t om, uint32_t nc,
			    const void *const *par, const void *const *mat, const void *const *inp, void *const *out)
{
	int r = sceAcm_Panner(info, ns, src, sm, om, nc, par, mat, inp, out);
	if (r == 0)
		((uint8_t *)info->buffer)[info->size + 36] ^= 1;     /* the output mode's low bit */
	return r;
}
static int bad_panner_clean(binfo_t *info, uint32_t ns, const void *const *src, uint32_t sm, uint32_t om, uint32_t nc,
			    const void *const *par, const void *const *mat, const void *const *inp, void *const *out)
{
	static uint8_t keep[0x400];
	size_t span = info && info->buffer && info->size <= sizeof keep ? info->size : 0;
	if (span)
		memcpy(keep, info->buffer, span);
	int r = sceAcm_Panner(info, ns, src, sm, om, nc, par, mat, inp, out);
	if (r == (int)E_FULL && span)
		memcpy(info->buffer, keep, span);                  /* a refusal that writes nothing */
	return r;
}
static int bad_reverb_ring(binfo_t *info, uint32_t mode, rin_t *in, uint32_t n, const rfilt_t *const *f, const float *g,
			   const rout_t *const *o)
{
	uint32_t cur = in ? in->current : 0, avail = in ? in->available : 0;
	int r = sceAcm_ConvReverb_SharedInput(info, mode, in, n, f, g, o);
	if (in) {
		in->current = cur;
		in->available = avail;
	}
	return r;
}
/* the job words between where the call started and where it ended */
static void each_job_word2(binfo_t *info, uint64_t from, void (*fix)(uint8_t *words))
{
	uint8_t *b = info->buffer;
	for (uint64_t at = from; at + 40 <= info->offset; at += 8)
		if (get8(b, at) == 0x028000000000000Dull) {
			fix(b + at);
			at += 32;
		}
}
static void fix_meta_word(uint8_t *w) { put8(w, 16, 0x1000A); }
static int bad_reverb_meta(binfo_t *info, uint32_t mode, rin_t *in, uint32_t n, const rfilt_t *const *f, const float *g,
			   const rout_t *const *o)
{
	uint64_t from = info ? info->offset : 0;
	int r = sceAcm_ConvReverb_SharedInput(info, mode, in, n, f, g, o);
	if (r == 0)
		each_job_word2(info, from, fix_meta_word);
	return r;
}
static void fix_unsorted(uint8_t *w)
{
	uint8_t *d = (uint8_t *)(uintptr_t)get8(w, 8);
	uint64_t s1 = get8(d, 8), s2 = get8(d, 16);
	put8(d, 8, s2);
	put8(d, 16, s1);
}
static int bad_reverb_unsorted(binfo_t *info, uint32_t mode, rin_t *in, uint32_t n, const rfilt_t *const *f,
			       const float *g, const rout_t *const *o)
{
	uint64_t from = info ? info->offset : 0;
	int r = sceAcm_ConvReverb_SharedInput(info, mode, in, n, f, g, o);
	if (r == 0)
		each_job_word2(info, from, fix_unsorted);
	return r;
}
static void fix_entry_order(uint8_t *w)
{
	uint8_t *d = (uint8_t *)(uintptr_t)get8(w, 8);
	if ((get8(d, 0x17C) & 0xFFFFFFFF) < 3)
		return;
	static const struct { uint32_t at, bytes; } f[] = { { 0x180, 8 }, { 0x1C0, 4 }, { 0x200, 8 } };
	for (int i = 0; i < 3; i++) {             /* positions 0 and 1 swapped: the fields in entry order */
		uint8_t t[8];
		memcpy(t, d + f[i].at, f[i].bytes);
		memcpy(d + f[i].at, d + f[i].at + f[i].bytes, f[i].bytes);
		memcpy(d + f[i].at + f[i].bytes, t, f[i].bytes);
	}
}
static int bad_reverb_entry_order(binfo_t *info, uint32_t mode, rin_t *in, uint32_t n, const rfilt_t *const *f,
				  const float *g, const rout_t *const *o)
{
	uint64_t from = info ? info->offset : 0;
	int r = sceAcm_ConvReverb_SharedInput(info, mode, in, n, f, g, o);
	if (r == 0)
		each_job_word2(info, from, fix_entry_order);
	return r;
}
/* the order the spec had read before B2 and R8: every check before any write, so a refusal
 * leaves nothing, and a misaligned input wins over a full buffer */
static int bad_reverb_checks_first(binfo_t *info, uint32_t mode, rin_t *in, uint32_t n, const rfilt_t *const *f,
				   const float *g, const rout_t *const *o)
{
	size_t span = info && info->buffer && info->size <= 0x10000 ? info->size : 0;
	uint8_t *keep = span ? malloc(span) : NULL;
	if (keep)
		memcpy(keep, info->buffer, span);
	int misaligned = 0;
	if (in && in->in && in->channels <= 256)
		for (uint32_t c = 0; c < in->channels; c++)
			if ((uintptr_t)in->in[c] & 127)
				misaligned = 1;
	int r = sceAcm_ConvReverb_SharedInput(info, mode, in, n, f, g, o);
	if (keep && (r == (int)E_ALIGN || r == (int)E_POINTER))
		memcpy(info->buffer, keep, span);
	if (r == (int)E_FULL && misaligned)
		r = (int)E_ALIGN;
	free(keep);
	return r;
}
static int bad_reverb_2048(binfo_t *info, uint32_t mode, rin_t *in, uint32_t n, const rfilt_t *const *f, const float *g,
			   const rout_t *const *o)
{
	uint64_t from = info ? info->offset : 0;
	int r = sceAcm_ConvReverb_SharedInput(info, mode, in, n, f, g, o);
	if (r == 0 && get8(info->buffer, from + 8) == 0x80A)
		put8(info->buffer, from + 8, 0xD0A);                 /* the 256..1024-point word at 2048 */
	return r;
}
static int bad_start_runs_jobs(uint32_t c, uint32_t count, const binfo_t *const *list, berr_t *e, uint32_t *b)
{
	binfo_t copy[3];
	const binfo_t *l[3] = { 0 };
	uint32_t n = count ? count : (list ? 1 : 0);
	for (uint32_t i = 0; i < n && i < 3; i++) {
		if (list && list[i]) {
			copy[i] = *list[i];
			copy[i].offset = 0;                          /* as if no job were in it */
			l[i] = &copy[i];
		}
	}
	return sceAcmBatchStartBuffers(c, count, list ? l : NULL, e, b);
}
static int bad_wait_ignores_context(uint32_t c, uint32_t b, uint32_t t)
{
	int r = sceAcmBatchWait(c, b, t);
	return r == (int)E_CONTEXT ? 0 : r;
}

struct control {
	const char *name;
	void (*check)(const struct lib *);
	struct lib bad;
};
static void body_control(void *arg)
{
	const struct control *k = arg;
	g_quiet = 1;
	g_bad = 0;
	k->check(&k->bad);
	fflush(stdout);
	_exit(g_bad ? 10 : 0);
}
static void run_control(const struct control *k)
{
	run_child(body_control, (void *)k, &g_child);
	g_controls++;
	int seen = 0;
	for (const char *p = g_child.out; (p = strstr(p, "control saw")); p++)
		seen++;
	if (g_child.status == 10) {
		printf("[acm] control, %s: %d faults seen, failed as it must\n", k->name, seen);
	} else {
		printf("[bad] control, %s: the defective stand-in was not seen (exit %d)\n", k->name, g_child.status);
		g_bad++;
	}
}

#define WITH(field, fn) ({ struct lib l_ = REAL; l_.field = fn; l_; })

int main(void)
{
	check_create(&REAL);
	check_destroy(&REAL);
	check_cycles(&REAL);
	g_L = &REAL;
	expect_stop("create: a ninth live context stops", body_nine, NULL, "table is full");
	g_checks++;
	if (!strstr(g_child.out, "made 8"))
		fault("create: eight contexts were made before the stop", "they were not");
	check_panner_args(&REAL);
	check_panner_alignment(&REAL);
	check_panner_job(&REAL);
	check_panner_room(&REAL);
	check_panner_null_buffer(&REAL);
	check_panner_title_d(&REAL);
	check_start(&REAL);
	check_wait(&REAL);
	check_rv_one(&REAL);
	check_rv_second(&REAL);
	check_rv_two(&REAL);
	check_rv_nine(&REAL);
	check_rv_format1(&REAL);
	check_rv_128(&REAL);
	check_rv_1024(&REAL);
	check_rv_metadata(&REAL);
	check_rv_refusals(&REAL);
	check_rv_room(&REAL);
	check_rv_stops(&REAL);
	check_rv_fft_order(&REAL);
	check_rv_facts(&REAL);
	check_rv_order(&REAL);
	check_rv_start(&REAL);

	const struct control controls[] = {
		{ "a create that hands out its first number again", check_create, WITH(create, bad_create_repeats) },
		{ "a destroy that answers 0 and keeps the slot", check_cycles, WITH(destroy, bad_destroy_keeps) },
		{ "a panner whose descriptor has one bit flipped", check_panner_job, WITH(panner, bad_panner_flips) },
		{ "a panner whose refusals write nothing", check_panner_room, WITH(panner, bad_panner_clean) },
		{ "a start that runs a batch holding a panner job", check_start, WITH(start, bad_start_runs_jobs) },
		{ "a wait that answers 0 for any context", check_wait, WITH(wait, bad_wait_ignores_context) },
		{ "a reverb that leaves the ring where it was", check_rv_one, WITH(reverb, bad_reverb_ring) },
		{ "a reverb whose job word 2 says metadata", check_rv_one, WITH(reverb, bad_reverb_meta) },
		{ "a reverb whose slots are not sorted", check_rv_two, WITH(reverb, bad_reverb_unsorted) },
		{ "a reverb with the short-FFT word at 2048 points", check_rv_1024, WITH(reverb, bad_reverb_2048) },
		{ "a reverb whose per-position fields stay in entry order (B1)", check_rv_two,
		  WITH(reverb, bad_reverb_entry_order) },
		{ "a reverb that checks the FFT stage's alignment before writing (B2)", check_rv_fft_order,
		  WITH(reverb, bad_reverb_checks_first) },
		{ "a reverb whose refusals leave no earlier job (R8)", check_rv_order, WITH(reverb, bad_reverb_checks_first) },
		{ "a start that runs a batch holding a reverb", check_rv_start, WITH(start, bad_start_runs_jobs) },
	};
	for (size_t i = 0; i < sizeof controls / sizeof controls[0]; i++)
		run_control(&controls[i]);

	if (g_bad) {
		printf("[acm] FAILED: %d of %d checks, controls included\n", g_bad, g_checks);
		return 1;
	}
	printf("[acm] all %d checks held; %d controls failed as they must\n", g_checks, g_controls);
	return 0;
}
