/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - frame telemetry: one record per flip of a title's main port, a ring of them and
 * the statistics over a window (sdk/PROPOSAL-frame-telemetry.md, 1A, 2A, 3A). Header-only, no
 * runtime, so the launcher's HUD reads the same records with the same arithmetic.
 *
 * The writer is the port's flip worker (system/libs/videoout.c), a single thread. A frame's time on
 * the screen comes from the kernel's flip event: shown_ns is the vblank's time stamp (the end of
 * the vblank, from the scanout position: linux drm_vblank.c:795-812) and vblank_seq the CRTC's
 * vblank count (drm_vblank.c:1057-1066). Without an event (headless, the screen away) the port's
 * vblank grid stands in, flagged ARIEL_FR_CLOCK.
 *
 * Readers copy the records they want and check that the writer did not lap them during the copy
 * (the write counter read before and after, with acquire / release ordering), so a reader in
 * another process needs no lock.
 *
 * Shared memory (step 2, option 2A): the ring is one block of sizeof(struct ariel_frame_ring)
 * bytes in a memfd. Its creator (the launcher, or ariel-run itself for --perf-csv / --fps) passes
 * the descriptor in ARIEL_PERF_FD, as it passes ARIEL_END_FD (ariel/title_end.h); the title's
 * process maps it and writes the header (magic, size) before its first record, so a reader that
 * finds no magic knows the title has not opened its port yet. A reader that wants every record
 * once (the CSV) drains from its own position and counts the records the writer overwrote before
 * it read them.
 */
#ifndef ARIEL_FRAME_RING_H
#define ARIEL_FRAME_RING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define ARIEL_FRAME_RING_N 1024u        /* a power of two: 17 s of a 60 Hz title */

enum {
	ARIEL_FR_SCREEN  = 1u << 0,     /* on the screen: shown_ns / vblank_seq from the flip event */
	ARIEL_FR_CLOCK   = 1u << 1,     /* on the port's vblank grid (headless or away): grid time, grid k */
	ARIEL_FR_SAME    = 1u << 2,     /* the buffer already on the screen asked again: no new picture */
	ARIEL_FR_MODESET = 1u << 3,     /* the first picture, by a modeset: no event, the CPU's time, no seq */
	ARIEL_FR_CPU     = 1u << 4,     /* the test's control only: the CPU's time after the flip, no event */
};

/* gpu_flags (sdk/PROPOSAL-gpu-frame-time.md 1A, 2A, 3A): the GPU's busy time on the title's graphics
 * work since the port's previous flip, split at the flips by the system's stamps (agc_submit.c) */
enum {
	ARIEL_FR_GPU         = 1u << 0, /* gpu_ns / gpu_extra_ns known (else 0: a stamp missing, no stamps) */
	ARIEL_FR_GPU_CPUFLIP = 1u << 1, /* a flip the title made from the CPU: the time of the buffers finished
					 * before it (work still on the GPU then goes to the next frame) */
};

/* 64 bytes. held: the vblanks the previous picture held the screen (this vblank_seq minus the
 * previous picture's), 0 when it is not known (the first picture, after a modeset, a clock change) */
struct ariel_frame_rec {
	uint64_t n;                     /* the record's number since the port opened, from 0 */
	uint64_t submitted_ns;          /* sceVideoOutSubmitFlip (CLOCK_MONOTONIC) */
	uint64_t shown_ns;              /* the vblank it was shown at (CLOCK_MONOTONIC) */
	int64_t flip_arg;
	uint32_t vblank_seq;
	uint32_t held;
	uint32_t flags;
	int32_t index;                  /* the display buffer, or -1 / -2 (blank, black) */
	uint32_t gpu_ns;                /* the title's GPU time of this frame (its runs, the system's preamble
					 * and marks), the DCC decompress pass apart; saturated at 4.29 s */
	uint32_t gpu_extra_ns;          /* the system's extra GPU time (the DCC decompress pass; the PS5 has none) */
	uint32_t gpu_flags;             /* ARIEL_FR_GPU* */
	uint32_t reserved;
};
_Static_assert(sizeof(struct ariel_frame_rec) == 64, "ariel_frame_rec");

#define ARIEL_PERF_FD_ENV "ARIEL_PERF_FD"
#define ARIEL_FRAME_RING_MAGIC 0x31524641u      /* "AFR1" in memory */

/* The system's status page (sdk/PROPOSAL-home-menu-over-title.md 3A): words in the same shared
 * block, each with one writer: `system`, `hud`, `hud_opacity`, `hud_size`,
 * `hud_corner`, `hold` and `rate_cap` the launcher's (the system's process),
 * `held_ack` the title's runtime's; the ring's writer setup (ariel_frame_ring_init) leaves them as
 * they are. `rate_cap` (sdk/PROPOSAL-frame-rate-cap.md 3A) lies after the records, so they stay at
 * 48: the page grew by its 8 bytes; the launcher and the runtime come from one build, and a block
 * of another layout is refused (ariel_frame_ring_map: shorter than this one; ariel_frame_ring_ready:
 * a `size` that is not this one). */
enum {
	ARIEL_SYS_UI_OVERLAID = 1u << 0,        /* the system's menu is over the title: the title is told
						 * (sceSystemServiceGetStatus is_system_ui_overlaid) and
						 * the pad reads intercepted */
	ARIEL_SYS_DISPLAY_HELD = 1u << 1,       /* the system wants the screen (Home with the title open,
						 * sdk/PROPOSAL-home-with-title-open.md 1A): the title's
						 * flip worker stops page flipping, its flips go on the
						 * vblank clock, and it answers `hold` in `held_ack` */
};

struct ariel_frame_ring {
	uint32_t magic;                 /* ARIEL_FRAME_RING_MAGIC once the writer set it up, else 0 */
	uint32_t size;                  /* sizeof(struct ariel_frame_ring): the layout the writer used */
	uint64_t written;               /* records pushed so far; record i at r[i % N] */
	uint64_t period_ns;             /* the mode's refresh period, for the reader's vblank lines */
	uint32_t system;                /* ARIEL_SYS_* (the launcher writes, the runtime reads) */
	uint32_t hud;                   /* the HUD level the menu chose: 0 off, 1 FPS, 2 + frame time,
					 * 3 graph (the launcher's; sdk/PROPOSAL-frame-telemetry.md 3A) */
	uint32_t hold;                  /* the launcher's number of its current hold of the screen (from 1),
					 * written before ARIEL_SYS_DISPLAY_HELD is set */
	uint32_t held_ack;              /* the runtime's: `hold` once its flips stand aside, 0 when it
					 * has the screen again (or never held) */
	uint32_t hud_opacity;           /* the HUD's opacity the menu chose, percent (100, 80, 60, 40, 20; the
					 * launcher's, read by its HUD thread only: shell/launcher/hud_opacity.h);
					 * any other value draws it at 100 */
	uint16_t hud_size;              /* its size, percent of Large (100, 80, 60; the launcher's, read by its HUD
					 * thread only: shell/launcher/hud_opacity.h); any other value draws it at 80 */
	uint16_t hud_corner;            /* its corner of the screen (0 top left, 1 top right, 2 bottom left, 3 bottom
					 * right; the same); any other value draws it at the top left. These two
					 * fill the 4 bytes that were padding before r[]: the layout is unchanged */
	struct ariel_frame_rec r[ARIEL_FRAME_RING_N];
	uint32_t rate_cap;              /* the user's frame-rate cap of the title (sdk/PROPOSAL-frame-rate-cap.md 3A,
					 * 4A): 0 off, 1 a flip at most every 2 vblanks, 2 every 3; the launcher's,
					 * written before the lease from the stored setting and again on each change;
					 * the runtime's flip worker reads it (acquire) at each turn and wins over
					 * --flip-rate-cap (system/libs/videoout.c flip_rate_turn); any other value
					 * counts as 0 */
	uint32_t pad_after_rate_cap;    /* explicit: the block a multiple of 8 bytes; 0, read by no one */
};
_Static_assert(offsetof(struct ariel_frame_ring, r) == 48, "the status page's words, then the records at 48 as before");
_Static_assert(offsetof(struct ariel_frame_ring, rate_cap) == 48 + 64 * ARIEL_FRAME_RING_N,
	       "rate_cap after the records");
_Static_assert(sizeof(struct ariel_frame_ring) == 48 + 64 * ARIEL_FRAME_RING_N + 8, "the page: 8 bytes past the records");

/* the system's flags, 0 with no page (a run with no launcher) */
static inline uint32_t ariel_system_flags(const struct ariel_frame_ring *ring)
{
	return ring ? __atomic_load_n(&ring->system, __ATOMIC_ACQUIRE) : 0u;
}

/* the launcher's side */
static inline void ariel_system_set(struct ariel_frame_ring *ring, uint32_t flags)
{
	__atomic_store_n(&ring->system, flags, __ATOMIC_RELEASE);
}

/* the user's frame-rate cap (sdk/PROPOSAL-frame-rate-cap.md 3A), the launcher's side: 0, 1 or 2 */
static inline void ariel_system_rate_cap_set(struct ariel_frame_ring *ring, uint32_t cap)
{
	__atomic_store_n(&ring->rate_cap, cap, __ATOMIC_RELEASE);
}

/* the runtime's side: the word its flip worker loads at each turn
 * (ariel_videoout_flip_rate_cap_word, system/libs/videoout.c) */
static inline const _Atomic uint32_t *ariel_system_rate_cap_word(const struct ariel_frame_ring *ring)
{
	return (const _Atomic uint32_t *)&ring->rate_cap;
}

/* the hold the runtime stands aside for (0: none), the launcher's side */
static inline uint32_t ariel_system_held_ack(const struct ariel_frame_ring *ring)
{
	return ring ? __atomic_load_n(&ring->held_ack, __ATOMIC_ACQUIRE) : 0u;
}

/* a picture that changed what the screen shows (not the same buffer again, not on the clock) */
static inline bool ariel_frame_is_picture(const struct ariel_frame_rec *r)
{
	return (r->flags & (ARIEL_FR_SCREEN | ARIEL_FR_CLOCK)) && !(r->flags & ARIEL_FR_SAME);
}

/* the writer: one thread; rec->n is set here */
static inline void ariel_frame_push(struct ariel_frame_ring *ring, const struct ariel_frame_rec *rec)
{
	uint64_t w = __atomic_load_n(&ring->written, __ATOMIC_RELAXED);
	struct ariel_frame_rec *d = &ring->r[w % ARIEL_FRAME_RING_N];
	*d = *rec;
	d->n = w;
	__atomic_store_n(&ring->written, w + 1u, __ATOMIC_RELEASE);
}

/* the writer's setup of a ring (its own, or a shared one before the first push) */
static inline void ariel_frame_ring_init(struct ariel_frame_ring *ring)
{
	ring->size = (uint32_t)sizeof *ring;
	ring->period_ns = 0;
	__atomic_store_n(&ring->written, 0, __ATOMIC_RELAXED);
	__atomic_store_n(&ring->magic, ARIEL_FRAME_RING_MAGIC, __ATOMIC_RELEASE);
}

/* The ring in the shared memory behind fd (MAP_SHARED, read and write): a file of size 0 is sized
 * first; one shorter than the ring is refused. NULL on failure. The writer then calls
 * ariel_frame_ring_init; a reader checks ariel_frame_ring_ready. */
static inline struct ariel_frame_ring *ariel_frame_ring_map(int fd)
{
	struct stat st;
	if (fstat(fd, &st))
		return NULL;
	if (st.st_size == 0 && ftruncate(fd, (off_t)sizeof(struct ariel_frame_ring)))
		return NULL;
	if (st.st_size != 0 && (uint64_t)st.st_size < sizeof(struct ariel_frame_ring))
		return NULL;
	void *p = mmap(NULL, sizeof(struct ariel_frame_ring), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	return p == MAP_FAILED ? NULL : (struct ariel_frame_ring *)p;
}

static inline bool ariel_frame_ring_ready(const struct ariel_frame_ring *ring)
{
	return __atomic_load_n(&ring->magic, __ATOMIC_ACQUIRE) == ARIEL_FRAME_RING_MAGIC &&
	       ring->size == sizeof *ring;
}

/* Whole records: while written == w the writer may be filling record w's slot, the one record
 * w - N held. So a record j copied while written went from w0 to w1 is whole when j + N > w1. */

/* the last records, oldest first, at most max (and at most N - 64, the margin the writer may add
 * during the copy); returns how many, 0 when the writer lapped the copy twice */
static inline unsigned ariel_frame_copy(const struct ariel_frame_ring *ring, struct ariel_frame_rec *out, unsigned max)
{
	if (max > ARIEL_FRAME_RING_N - 64u)
		max = ARIEL_FRAME_RING_N - 64u;
	for (int tries = 0; tries < 2; tries++) {
		uint64_t w0 = __atomic_load_n(&ring->written, __ATOMIC_ACQUIRE);
		unsigned n = w0 < max ? (unsigned)w0 : max;
		for (unsigned i = 0; i < n; i++)
			out[i] = ring->r[(w0 - n + i) % ARIEL_FRAME_RING_N];
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		uint64_t w1 = __atomic_load_n(&ring->written, __ATOMIC_RELAXED);
		if (w1 - w0 < ARIEL_FRAME_RING_N - n)   /* the oldest copied, w0 - n, is whole */
			return n;
	}
	return 0;
}

/* The reader that wants every record once (the CSV): the records from *next on, oldest first, at
 * most max; *next advances past them. Records the writer overwrote before they were read (the ring
 * lapped the reader, or did during this copy) are skipped and added to *lost. Returns how many. */
static inline unsigned ariel_frame_drain(const struct ariel_frame_ring *ring, uint64_t *next,
					 struct ariel_frame_rec *out, unsigned max, uint64_t *lost)
{
	uint64_t w0 = __atomic_load_n(&ring->written, __ATOMIC_ACQUIRE);
	if (w0 - *next >= ARIEL_FRAME_RING_N) {         /* lapped: from the oldest whole record on */
		*lost += w0 - ARIEL_FRAME_RING_N + 1u - *next;
		*next = w0 - ARIEL_FRAME_RING_N + 1u;
	}
	unsigned n = w0 - *next < max ? (unsigned)(w0 - *next) : max;
	for (unsigned i = 0; i < n; i++)
		out[i] = ring->r[(*next + i) % ARIEL_FRAME_RING_N];
	__atomic_thread_fence(__ATOMIC_ACQUIRE);
	uint64_t w1 = __atomic_load_n(&ring->written, __ATOMIC_RELAXED);
	uint64_t whole = w1 >= ARIEL_FRAME_RING_N ? w1 - ARIEL_FRAME_RING_N + 1u : 0;  /* the oldest whole */
	unsigned drop = 0;
	if (*next < whole)
		drop = whole - *next < n ? (unsigned)(whole - *next) : n;
	if (drop) {
		memmove(out, out + drop, (n - drop) * sizeof *out);
		*lost += drop;
	}
	*next += n;
	return n - drop;
}

/* Whether a record's vblank_seq is a count (the flip event's, or the vblank grid's): not for the
 * modeset, a flip of the buffer already shown, or a picture whose event was not seen */
static inline bool ariel_frame_counted(const struct ariel_frame_rec *r)
{
	return (r->flags & ARIEL_FR_CLOCK) || r->flags == ARIEL_FR_SCREEN;
}

/* The CSV (--perf-csv): tests/perf/frame_csv.h's columns where they mean the same (frame = the
 * record's number, cpu_submit_ns = the title's sceVideoOutSubmitFlip, flip_ns = the vblank it was
 * shown at; cpu_begin_ns, gpu_begin_ns and gpu_end_ns are not known here and left empty: the GPU
 * counter has no common clock with CLOCK_MONOTONIC without a calibration), then the record's own:
 * vblank_seq (empty when not a count), vblanks_held (empty when not known), flags (the ARIEL_FR_*
 * bits), index (the display buffer; -1 / -2 blank / black), flip_arg, and the GPU time per frame,
 * gpu_ns and gpu_extra_ns (sdk/PROPOSAL-gpu-frame-time.md; both empty when not ARIEL_FR_GPU). */
#define ARIEL_FRAME_CSV_HEADER \
	"frame,cpu_begin_ns,cpu_submit_ns,gpu_begin_ns,gpu_end_ns,flip_ns,vblank_seq,vblanks_held,flags,index,flip_arg," \
	"gpu_ns,gpu_extra_ns\n"

static inline void ariel_frame_csv_row(FILE *f, const struct ariel_frame_rec *r)
{
	fprintf(f, "%llu,,%llu,,,%llu,", (unsigned long long)r->n, (unsigned long long)r->submitted_ns,
		(unsigned long long)r->shown_ns);
	if (ariel_frame_counted(r))
		fprintf(f, "%u", r->vblank_seq);
	fputc(',', f);
	if (r->held)
		fprintf(f, "%u", r->held);
	fprintf(f, ",%u,%d,%lld,", r->flags, r->index, (long long)r->flip_arg);
	if (r->gpu_flags & ARIEL_FR_GPU)
		fprintf(f, "%u,%u\n", r->gpu_ns, r->gpu_extra_ns);
	else
		fputs(",\n", f);
}

/* The statistics of the pictures shown in [from_ns, to_ns) (shown_ns), from a copy of records.
 * A picture's screen time is the next picture's shown_ns minus its own, so the last picture of the
 * copy has none, and it is measured only when the next record's held is known (both ends on one
 * vblank count: not across a modeset or a change between the screen and the clock). Percentiles: the sorted value at index round(p * (n - 1)), tests/perf/frame_csv.h's
 * rule. 1% low: 1 s over the mean of the slowest 1% of screen times (at least one). Long: pictures
 * that held more vblanks than the window's median of held. */
struct ariel_frame_stats {
	unsigned pictures;              /* pictures shown in the window */
	unsigned times;                 /* screen times measured (pictures with a next one) */
	double fps;                     /* pictures / window length */
	uint64_t p50_ns, p99_ns, max_ns;
	double low1_fps;
	unsigned held[5];               /* screen times by vblanks held: [0] unused, 1, 2, 3, [4] 4 or more */
	unsigned unmeasured;            /* pictures whose screen time is not measured: the two ends are not
					 * on one vblank count (after a modeset, a change of clock), held 0 */
	unsigned held_median;
	unsigned long_frames, long_vblanks;  /* pictures held more than the median, and by how many vblanks */
	uint64_t latency_p50_ns;        /* submission to the screen */
	unsigned same;                  /* flips of the buffer already shown (no new picture) */
	/* the GPU time per frame (gpu_ns; sdk/PROPOSAL-gpu-frame-time.md) over the flips in the window
	 * on the screen or the clock, the buffer already shown included (its GPU work was done):
	 * gpu_flips of them, gpu_known with ARIEL_FR_GPU, the percentiles over those */
	unsigned gpu_flips, gpu_known;
	uint64_t gpu_p50_ns, gpu_p99_ns, gpu_max_ns;
	uint64_t gpu_extra_p50_ns;      /* the system's extra (the DCC decompress pass), the same flips */
};

static inline void ariel_frame_sort(uint64_t *v, unsigned n)
{
	for (unsigned i = 1; i < n; i++) {      /* insertion sort: n <= N, once a second */
		uint64_t x = v[i];
		unsigned j = i;
		for (; j && v[j - 1] > x; j--)
			v[j] = v[j - 1];
		v[j] = x;
	}
}

static inline uint64_t ariel_frame_pct(const uint64_t *sorted, unsigned n, double p)
{
	return n ? sorted[(unsigned)(p * (n - 1) + 0.5)] : 0;
}

static inline void ariel_frame_stats(const struct ariel_frame_rec *r, unsigned n, uint64_t from_ns, uint64_t to_ns,
				     struct ariel_frame_stats *s)
{
	uint64_t t[ARIEL_FRAME_RING_N], lat[ARIEL_FRAME_RING_N];        /* 36 KiB of stack, no TLS */
	uint64_t gt[ARIEL_FRAME_RING_N], gx[ARIEL_FRAME_RING_N];
	unsigned held_of[ARIEL_FRAME_RING_N];
	memset(s, 0, sizeof *s);
	unsigned nt = 0, nl = 0;
	int prev = -1;
	for (unsigned i = 0; i < n && i < ARIEL_FRAME_RING_N; i++) {
		if (r[i].shown_ns < from_ns || r[i].shown_ns >= to_ns)
			continue;
		if (r[i].flags & (ARIEL_FR_SCREEN | ARIEL_FR_CLOCK)) {
			s->gpu_flips++;
			if (r[i].gpu_flags & ARIEL_FR_GPU) {
				gt[s->gpu_known] = r[i].gpu_ns;
				gx[s->gpu_known++] = r[i].gpu_extra_ns;
			}
		}
		if (r[i].flags & ARIEL_FR_SAME) {
			s->same++;
			continue;
		}
		if (!ariel_frame_is_picture(&r[i]))
			continue;
		s->pictures++;
		if (r[i].shown_ns >= r[i].submitted_ns)
			lat[nl++] = r[i].shown_ns - r[i].submitted_ns;
		if (prev >= 0 && r[i].held) {
			/* the previous picture's screen time; its vblanks are this record's held */
			t[nt] = r[i].shown_ns - r[prev].shown_ns;
			held_of[nt] = r[i].held;
			s->held[r[i].held >= 4 ? 4 : r[i].held]++;
			nt++;
		} else if (prev >= 0) {
			s->unmeasured++;        /* its ends not on one vblank count (a modeset, the clock changed) */
		}
		prev = (int)i;
	}
	s->times = nt;
	if (to_ns > from_ns)
		s->fps = s->pictures * 1e9 / (double)(to_ns - from_ns);
	if (nt) {
		/* the median of the held counts: the smallest value reaching half of them */
		unsigned known = nt, acc = 0;
		for (unsigned v = 1; v <= 4 && known; v++) {
			acc += s->held[v];
			if (acc >= (known + 1u) / 2u) {
				s->held_median = v;
				break;
			}
		}
		for (unsigned i = 0; i < nt; i++)
			if (s->held_median && held_of[i] > s->held_median) {
				s->long_frames++;
				s->long_vblanks += held_of[i] - s->held_median;
			}
		ariel_frame_sort(t, nt);
		s->p50_ns = ariel_frame_pct(t, nt, 0.50);
		s->p99_ns = ariel_frame_pct(t, nt, 0.99);
		s->max_ns = t[nt - 1];
		unsigned k = nt / 100u ? nt / 100u : 1u;
		uint64_t sum = 0;
		for (unsigned i = nt - k; i < nt; i++)
			sum += t[i];
		s->low1_fps = sum ? 1e9 * k / (double)sum : 0.0;
	}
	if (nl) {
		ariel_frame_sort(lat, nl);
		s->latency_p50_ns = ariel_frame_pct(lat, nl, 0.50);
	}
	if (s->gpu_known) {
		ariel_frame_sort(gt, s->gpu_known);
		ariel_frame_sort(gx, s->gpu_known);
		s->gpu_p50_ns = ariel_frame_pct(gt, s->gpu_known, 0.50);
		s->gpu_p99_ns = ariel_frame_pct(gt, s->gpu_known, 0.99);
		s->gpu_max_ns = gt[s->gpu_known - 1];
		s->gpu_extra_p50_ns = ariel_frame_pct(gx, s->gpu_known, 0.50);
	}
}

#endif
