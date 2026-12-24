/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the overlay probe (sdk/PROPOSAL-home-menu-over-title.md, step 3;
 * --probe overlay, with --auto). Whether the system's overlay plane, kept by the launcher out of
 * the title's lease (launcher/lease.h), can be committed while the leased title flips, and what
 * that costs the title. The launcher's display is placed at the mode's size for it (1:1, the same
 * picture; its modesets and flips become atomic commits, sdk/src/display.c place_commit) so that
 * ariel_display_overlay() can make the plane; nothing changes without --probe.
 *
 * 1. Before the title, the launcher's own picture still on the screen (its last flip landed, no
 *    flip asked): the CRTC's CRC (debugfs crtc-<index>/crc, source "auto", as tests/agc/scanout.c)
 *    with the overlay off (the reference), transparent (must equal it), coloured (must differ: the
 *    control that the CRC sees the plane at all) and off again (must equal). Judged: exit 3 if not.
 *    The title's picture moves, so its CRC cannot be compared; the plane over the title is the
 *    author's eye (the plan's question).
 * 2. While the title runs, its frame records come to the launcher through a memfd (ARIEL_PERF_FD,
 *    system/libs/frame_ring.h). From 10 s after the launch, once the title has shown 60 pictures
 *    (at most 60 s), four phases of 5 s: off (the control: no commit), transparent and coloured
 *    (one overlay-only commit right after each new frame record, the back buffer drawn again each
 *    time as a HUD would), off again (one commit). Each phase prints the title's pictures, rate,
 *    vblanks held and frame times (frame_ring.h's statistics over the phase) and the launcher's
 *    commits (count, errors, blocking time p50 / max). Printed, not judged: step 3 decides from
 *    them. A probe that never reached its end (the title ended first, or showed nothing): exit 5.
 *
 * --probe overlay-still (2026-11-17, after 20261117-190125-shell-kms: title B, 3840x2160 scaled on
 * the primary, lost its flip events while the launcher committed beside its flips, and kept losing
 * them after the overlay went off): part 1 as above, then the overlay turned on (coloured) once
 * before the lease and left on, with no launcher commit while the title runs; the four phases
 * only measure ("still 1" .. "still 4"). It tells the two causes apart: commits beside the
 * title's flips (B runs clean here) or the overlay on beside a scaled primary at all (B stalls
 * here too, as with ariel-run --fps on 2026-11-10).
 *
 * --probe overlay-hud (2026-11-17, step 3's answer C, approved): the overlay made at the mode's
 * size; part 1 as above (the rectangle drawn at (96, 96) in the full-size buffer, the plane at
 * (0, 0)); then the plane turned on fully transparent before the lease and never committed while
 * the title runs. A thread at nice 10 (below the title, never before it: the author's rule;
 * SCHED_IDLE starved it under title B, 20261117-195319-shell-kms) draws the performance HUD
 * (launcher/hud_draw.h hud_draw8, level 3, the heaviest) into a buffer of its own and copies it
 * into the shown buffer (ariel_display_overlay_front) at (HUD_X, HUD_Y): from the title's first
 * frame record, on every new record and, with none, once per vblank period of the ring (until
 * 2026-11-17 every 100 ms, mangoapp's wait, MangoHud src/app/main.cpp: in 20261117-222021 the
 * clock then stepped with the title's loading). The thread is pinned to the CPUs outside a PS5
 * title's mask 0x1FFF (CPUs 0..12, system/libs/pthread_thread.c), the system's as on the console:
 * in the same run a 2 ms draw took up to 41 ms while title B loaded on every CPU. The phases
 * alternate "HUD written 1", "no writes 1" (the control: the HUD stands still), "HUD written 2",
 * "no writes 2"; after them it writes again. After the title,
 * per phase: the HUD's draws, the records it skipped, its draw time (model, drawing, copy) and its
 * latency (the picture's vblank to the copy's end) p50 / max. Printed, not judged; the author's
 * eye for tears.
 *
 * --probe overlay-hud-on (2026-11-17, after 20261117-201937-shell-kms, where the author still saw
 * the HUD freeze at times over title B): overlay-hud with no phase that stops writing (the four
 * phases "HUD 1" .. "HUD 4" only measure), and three things to tell the causes apart. Per phase:
 * the gaps between the ends of two draws (a histogram, the longest with its time after the launch:
 * the thread off the CPU), and the longest time the HUD's picture stayed byte for byte the same
 * across draws (drawn but with nothing new to show: a steady title gives a still graph and still
 * numbers). Over the whole run, a list of the events with their time after the launch: a draw gap
 * of 50 ms or more, the same HUD picture for 1 s or more, a title picture on the screen for
 * 150 ms or more (the title's own stall, from its frame records). And on the screen, under the
 * HUD, a clock of the seconds after the launch, drawn with every HUD draw: the author notes its
 * value when the HUD looks frozen; the clock running on means the HUD is drawn and shown (the
 * picture is only still), the clock stopping too means the drawing or the scanout stopped.
 *
 * Expected from the source, to be measured: an overlay-only commit carries the plane's CRTC (its
 * CRTC state is taken, linux drm_atomic_uapi.c:190-215, drm_atomic_set_crtc_for_plane), and every
 * CRTC of a commit goes through stall_checks (drm_atomic_helper.c:2541), where a nonblocking commit
 * meets EBUSY while the CRTC's previous commit has not reached flip_done (:2381-2404; torvalds
 * master read 2026-11-17). The title's flips are nonblocking commits that ariel_display_flip retries
 * on EBUSY until its deadline, so a launcher commit landing between two title flips may hold a
 * title's frame one vblank longer.
 */
#ifndef ARIEL_LAUNCHER_OVERLAY_PROBE_H
#define ARIEL_LAUNCHER_OVERLAY_PROBE_H

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>

#include "ariel/device.h"
#include "ariel/display.h"
#include "../../system/libs/frame_ring.h"
#include "hud_live.h"

#define PROBE_W          512u
#define PROBE_H          128u
#define PROBE_X          96
#define PROBE_Y          96
#define PROBE_ARGB       0xFF3DDC97u    /* premultiplied ARGB8888, opaque: a mint rectangle */
#define PROBE_WARM_NS    10000000000ull
#define PROBE_WAIT_NS    60000000000ull
#define PROBE_PHASE_NS   5000000000ull
#define PROBE_MIN_FRAMES 60u
#define PROBE_SETTLE_MS  100u           /* a change on the screen before its CRC is read: 6 frames */
#define PROBE_MAX_COMMITS 1024u

enum probe_phase { PROBE_WAIT, PROBE_OFF, PROBE_CLEAR, PROBE_COLOUR, PROBE_OFF2, PROBE_DONE, PROBE_FAILED };
static const char *const probe_phase_name[] = { "waiting for the title's frames", "off (the control)",
                                                "transparent", "coloured", "off again", "done", "failed" };
static const char *const probe_still_name[] = { "waiting for the title's frames", "still 1", "still 2", "still 3",
                                                "still 4", "done", "failed" };
static const char *const probe_hud_name[] = { "before the phases", "HUD written 1", "no writes 1",
                                              "HUD written 2", "no writes 2", "after the phases", "failed" };
static const char *const probe_hud_on_name[] = { "before the phases", "HUD 1", "HUD 2", "HUD 3", "HUD 4",
                                                 "after the phases", "failed" };
#define PROBE_HUD_NICE    HUD_LIVE_NICE
#define PROBE_HUD_SAMPLES 1024u
#define PROBE_GAP_BUCKETS 6u
static const uint64_t probe_gap_edge_ms[PROBE_GAP_BUCKETS - 1] = { 20, 50, 110, 250, 1000 };
static const char *const probe_gap_name[PROBE_GAP_BUCKETS] = { "<20", "20-50", "50-110", "110-250", "250-1000",
                                                               ">1000" };
#define PROBE_EV_GAP_NS   50000000ull   /* a draw gap listed: 3 vblanks at 60 Hz, past the per-vblank redraw */
#define PROBE_EV_SAME_NS  1000000000ull /* the same HUD picture listed: twice the FPS's 500 ms sample */
#define PROBE_EV_TITLE_NS 150000000ull  /* a title picture on the screen this long: listed */
#define PROBE_EV_MAX      48u
#define PROBE_CLOCK_H     48            /* the clock under the HUD (overlay-hud-on), Title's line + 8 */
#define PROBE_CLOCK_W     224
#define PROBE_CLOCK_GAP   16

/* the HUD thread's numbers per phase (written by the thread only, read after it is joined) */
struct probe_hud_ph {
	unsigned draws, skipped, same;  /* 'same': draws whose HUD picture equalled the one before */
	unsigned nd, nl;
	uint64_t dur[PROBE_HUD_SAMPLES], lat[PROBE_HUD_SAMPLES];
	unsigned gap[PROBE_GAP_BUCKETS];
	uint64_t gap_max, gap_at;       /* the longest gap between two draws' ends; its start after the launch */
	uint64_t same_max, same_at;     /* the longest the HUD picture stayed the same; its start */
};

enum { PROBE_EV_DRAW_GAP, PROBE_EV_SAME, PROBE_EV_TITLE };
struct probe_ev {
	uint8_t kind;
	uint64_t at, len;               /* its start after the launch, its length */
};

struct probe {
	bool on;                        /* --probe overlay or overlay-still */
	bool still;                     /* overlay-still: on before the title, no commit during it */
	bool hud;                       /* overlay-hud: full size, transparent, the HUD drawn in place */
	bool hud_on;                    /* overlay-hud-on: the same, written in every phase, with the clock */
	const struct ui_font *font;     /* the HUD's own atlas (shell/font/hud.afn, hud_draw.h hud_font_ok) */
	struct probe_ev ev[PROBE_EV_MAX];
	unsigned nev, ev_lost;          /* the thread's events (read after it is joined) */
	struct ariel_display *ds;
	pthread_t thr;
	bool thr_on, sched_idle;
	uint64_t sys_cpus;              /* the CPUs the HUD thread was pinned to (0: not pinned) */
	int stop;                       /* the thread ends (atomic) */
	struct probe_hud_ph hph[PROBE_FAILED + 1];
	bool crc_run, crc_ok;           /* part 1 ran; its verdict */
	int fd;                         /* the memfd while a title starts (-1 otherwise) */
	struct ariel_frame_ring *ring;  /* its mapping, while the title runs */
	enum probe_phase ph;
	uint64_t t0, ph_start, seen;    /* the launch; the phase's start; ring->written at the last commit */
	unsigned commits, errors;
	uint64_t dur[PROBE_MAX_COMMITS];
};

static inline const char *const *probe_names(const struct probe *pr)
{
	return pr->hud_on ? probe_hud_on_name : pr->hud ? probe_hud_name : pr->still ? probe_still_name : probe_phase_name;
}

static inline void probe_sleep_ms(unsigned ms)
{
	struct timespec t = { ms / 1000u, (long)(ms % 1000u) * 1000000L };
	nanosleep(&t, NULL);
}

/* the CRTC's CRC (debugfs, source "auto"): up to four entries read with read(2), the last one
 * kept, as tests/agc/scanout.c crtc_crc; -1 when not readable */
static inline int64_t probe_crc(unsigned minor, unsigned ci)
{
	char path[128], line[128];
	snprintf(path, sizeof path, "/sys/kernel/debug/dri/%u/crtc-%u/crc/control", minor, ci);
	FILE *c = fopen(path, "we");
	if (!c || fputs("auto", c) < 0 || fclose(c)) {
		fprintf(stderr, "[warn] %s: %s\n", path, strerror(errno));
		return -1;
	}
	snprintf(path, sizeof path, "/sys/kernel/debug/dri/%u/crtc-%u/crc/data", minor, ci);
	const int d = open(path, O_RDONLY | O_CLOEXEC);
	if (d < 0) {
		fprintf(stderr, "[warn] %s: %s\n", path, strerror(errno));
		return -1;
	}
	int64_t crc = -1;
	for (unsigned n = 0; n < 4; n++) {
		const ssize_t r = read(d, line, sizeof line - 1);
		if (r <= 0)
			break;
		line[r] = 0;
		unsigned frame, a, b, cc;
		if (sscanf(line, "%x %x %x %x", &frame, &a, &b, &cc) != 4)
			continue;
		crc = (int64_t)((uint64_t)a << 32 ^ (uint64_t)b << 16 ^ cc);
	}
	close(d);
	return crc;
}

/* the back buffer filled with one premultiplied colour, then shown at the probe's place; with a
 * full-size overlay (overlay-hud) the buffer cleared, the rectangle drawn at the probe's place in
 * it, the plane at (0, 0) */
static bool g_probe_full;
static inline void probe_draw(struct ariel_display *ds, uint32_t argb)
{
	unsigned pitch = 0;
	uint32_t *p = ariel_display_overlay_back(ds, &pitch);
	if (!p)
		return;
	pad_ctl_overlay_drawing(p);     /* a `frame` reading it retakes its read (launcher/pad_ctl.h) */
	if (g_probe_full) {
		for (unsigned y = 0; y < ds->overlay.h; y++)
			memset(p + (size_t)y * pitch, 0, (size_t)ds->overlay.w * 4u);
		p += (size_t)PROBE_Y * pitch + PROBE_X;
	}
	for (unsigned y = 0; y < PROBE_H; y++)
		for (unsigned x = 0; x < PROBE_W; x++)
			p[(size_t)y * pitch + x] = argb;
	ariel_display_overlay_show(ds, true, g_probe_full ? 0 : PROBE_X, g_probe_full ? 0 : PROBE_Y);
}

static inline int probe_commit(struct ariel_display *ds, struct probe *pr)
{
	const uint64_t t = ariel_now_ns();
	const int r = ariel_display_overlay_commit(ds, 1000);
	if (pr->commits < PROBE_MAX_COMMITS)
		pr->dur[pr->commits] = ariel_now_ns() - t;
	pr->commits++;
	pr->errors += r != 0;
	return r;
}

/* Part 1: the overlay over the launcher's still picture, judged by the CRTC's CRC. */
static inline void probe_before(struct ariel_display *ds, struct probe *pr, unsigned crtc_index)
{
	struct stat st;
	const unsigned minor = fstat(ds->dev->fd, &st) ? 0u : (unsigned)minor(st.st_rdev);
	static const char *const what[4] = { "off (the reference)", "transparent", "coloured", "off again" };
	int64_t crc[4];
	bool commit_ok = true;
	for (unsigned i = 0; i < 4; i++) {
		if (i == 1)
			probe_draw(ds, 0);
		else if (i == 2)
			probe_draw(ds, PROBE_ARGB);
		else
			ariel_display_overlay_show(ds, false, 0, 0);
		commit_ok &= !probe_commit(ds, pr);
		probe_sleep_ms(PROBE_SETTLE_MS);
		crc[i] = probe_crc(minor, crtc_index);
		printf("[probe] the launcher's picture, overlay %s: CRC %s%#" PRIx64 "\n", what[i], crc[i] < 0 ? "none " : "",
		       crc[i] < 0 ? 0 : (uint64_t)crc[i]);
	}
	pr->crc_run = true;
	pr->crc_ok = commit_ok && crc[0] >= 0 && crc[1] == crc[0] && crc[2] >= 0 && crc[2] != crc[0] && crc[3] == crc[0];
	printf("%s [probe] the overlay on the CRTC (dri/%u crtc-%u): transparent %s the reference, coloured %s it (the "
	       "control), off again %s it; %u commits, %u failed\n", pr->crc_ok ? "[ok]" : "[ERROR]", minor, crtc_index,
	       crc[1] == crc[0] ? "equals" : "DIFFERS FROM", crc[2] != crc[0] ? "differs from" : "EQUALS",
	       crc[3] == crc[0] ? "equals" : "DIFFERS FROM", pr->commits, pr->errors);
	pr->commits = pr->errors = 0;
}

/* overlay-still: the overlay on (coloured) before the lease, left on through the title. */
static inline void probe_still_on(struct ariel_display *ds, struct probe *pr)
{
	probe_draw(ds, PROBE_ARGB);
	const int r = probe_commit(ds, pr);
	printf("[probe] still: the overlay on before the title (one commit, %s); no launcher commit while it runs\n",
	       r ? "FAILED" : "ok");
	pr->commits = pr->errors = 0;
}

/* overlay-hud: the plane on at full size, fully transparent, before the lease. */
static inline void probe_hud_on(struct ariel_display *ds, struct probe *pr)
{
	probe_draw(ds, 0);
	const int r = probe_commit(ds, pr);
	printf("[probe] hud: the overlay on before the title, %ux%u, transparent (one commit, %s); no launcher commit "
	       "while it runs\n", ds->overlay.w, ds->overlay.h, r ? "FAILED" : "ok");
	pr->commits = pr->errors = 0;
}

static inline void probe_event(struct probe *pr, uint8_t kind, uint64_t at, uint64_t len)
{
	if (pr->nev < PROBE_EV_MAX)
		pr->ev[pr->nev++] = (struct probe_ev){ kind, at, len };
	else
		pr->ev_lost++;
}

/* overlay-hud-on: the clock under the HUD, the seconds after the launch with one decimal. */
static inline void probe_clock(struct probe *pr, uint32_t *front, unsigned pitch, uint64_t now)
{
	static uint32_t clk[PROBE_CLOCK_H * PROBE_CLOCK_W];
	const int y0 = HUD_Y + HUD_H + PROBE_CLOCK_GAP;
	if (pr->ds->overlay.w < HUD_X + PROBE_CLOCK_W || pr->ds->overlay.h < (unsigned)(y0 + PROBE_CLOCK_H))
		return;
	struct canvas c = { .px8 = clk, .pitch8 = PROBE_CLOCK_W, .w = PROBE_CLOCK_W, .h = PROBE_CLOCK_H, .font = pr->font };
	memset(clk, 0, sizeof clk);
	cv_text_reset(&c);
	cv_fill(&c, 0, 0, PROBE_CLOCK_W, PROBE_CLOCK_H, &hud_glass);
	char s[32];
	snprintf(s, sizeof s, "t %.1f s", (now - pr->t0) / 1e9);
	cv_text(&c, HUD_ST_VALUE, HUD_PAD_X, cv_baseline(pr->font, HUD_ST_VALUE, 8, HUD_ROW_LINE), s, &hud_ink);
	for (unsigned y = 0; y < PROBE_CLOCK_H; y++)
		memcpy(front + (size_t)(y0 + (int)y) * pitch + HUD_X, clk + (size_t)y * PROBE_CLOCK_W, PROBE_CLOCK_W * 4u);
}

/* The HUD thread, on the system's CPUs at nice 10: one drawing per new frame record and, with
 * none, one per vblank period, so it runs at the display's rate whatever the title does. */
static void *probe_hud_thread(void *arg)
{
	struct probe *pr = arg;
	pr->sys_cpus = hud_pin_system();
	pr->sched_idle = !setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), PROBE_HUD_NICE);
	static struct hud_canvas cv;
	static struct ariel_frame_rec rec[ARIEL_FRAME_RING_N];
	static uint32_t img[HUD_H * HUD_W], prev_img[HUD_H * HUD_W];
	struct hud_model m;
	cv.cv.font = pr->font;
	uint64_t last = 0, drawn_at = 0;
	uint64_t next_n = 0, prev_shown = 0, changed_at = 0;   /* overlay-hud-on's measures */
	bool have_prev = false;
	int last_ph = PROBE_WAIT;
	while (!__atomic_load_n(&pr->stop, __ATOMIC_ACQUIRE)) {
		const int ph = (int)__atomic_load_n(&pr->ph, __ATOMIC_ACQUIRE);
		const bool write = pr->hud_on || (ph != PROBE_CLEAR && ph != PROBE_OFF2);
		const uint64_t w = ariel_frame_ring_ready(pr->ring) ? __atomic_load_n(&pr->ring->written, __ATOMIC_ACQUIRE) : 0;
		const uint64_t t0 = ariel_now_ns();
		const uint64_t period = pr->ring->period_ns ? pr->ring->period_ns : 16666667ull;   /* no period yet: 60 Hz */
		const bool fresh = w != last, idle = w && t0 - drawn_at >= period;
		if (!write || (!fresh && !idle)) {
			last = write ? last : w;
			probe_sleep_ms(1);
			continue;
		}
		struct probe_hud_ph *h = &pr->hph[ph];
		if (fresh && last && w - last > 1)
			h->skipped += (unsigned)(w - last - 1);
		last = w;
		const unsigned n = ariel_frame_copy(pr->ring, rec, ARIEL_FRAME_RING_N);
		hud_model_build(&m, HUD_GRAPH, rec, n, pr->ring->period_ns, t0, 0);
		hud_draw8(&cv, &m, img, HUD_W);
		unsigned pitch = 0;
		uint32_t *front = ariel_display_overlay_front(pr->ds, &pitch);
		if (front && pr->ds->overlay.w >= HUD_X + HUD_W && pr->ds->overlay.h >= HUD_Y + HUD_H)
			for (unsigned y = 0; y < HUD_H; y++)
				memcpy(front + (size_t)(HUD_Y + y) * pitch + HUD_X, img + (size_t)y * HUD_W, HUD_W * 4u);
		const uint64_t t1 = ariel_now_ns();
		const uint64_t prev_end = drawn_at;
		drawn_at = t1;
		h->draws++;
		if (h->nd < PROBE_HUD_SAMPLES)
			h->dur[h->nd++] = t1 - t0;
		const struct ariel_frame_rec *r = n ? &rec[n - 1] : NULL;
		if (fresh && r && (r->flags & ARIEL_FR_SCREEN) && r->shown_ns && t1 > r->shown_ns && h->nl < PROBE_HUD_SAMPLES)
			h->lat[h->nl++] = t1 - r->shown_ns;
		if (!pr->hud_on)
			continue;
		/* overlay-hud-on, after the draw's own time: the clock, the gap, the same picture, the
		 * title's pictures since the last draw */
		if (front)
			probe_clock(pr, front, pitch, t1);
		last_ph = ph;
		if (prev_end) {
			const uint64_t gap = t1 - prev_end;
			unsigned b = 0;
			while (b < PROBE_GAP_BUCKETS - 1 && gap >= probe_gap_edge_ms[b] * 1000000ull)
				b++;
			h->gap[b]++;
			if (gap > h->gap_max) {
				h->gap_max = gap;
				h->gap_at = prev_end - pr->t0;
			}
			if (gap >= PROBE_EV_GAP_NS)
				probe_event(pr, PROBE_EV_DRAW_GAP, prev_end - pr->t0, gap);
		}
		if (have_prev && !memcmp(img, prev_img, sizeof img)) {
			h->same++;
		} else {
			if (have_prev) {
				const uint64_t span = t1 - changed_at;
				if (span > h->same_max) {
					h->same_max = span;
					h->same_at = changed_at - pr->t0;
				}
				if (span >= PROBE_EV_SAME_NS)
					probe_event(pr, PROBE_EV_SAME, changed_at - pr->t0, span);
			}
			memcpy(prev_img, img, sizeof img);
			have_prev = true;
			changed_at = t1;
		}
		for (unsigned i = 0; i < n; i++) {
			const struct ariel_frame_rec *q = &rec[i];
			if (q->n < next_n || !(q->flags & ARIEL_FR_SCREEN) || !q->shown_ns)
				continue;
			if (prev_shown && q->shown_ns > prev_shown && q->shown_ns - prev_shown >= PROBE_EV_TITLE_NS)
				probe_event(pr, PROBE_EV_TITLE, prev_shown - pr->t0, q->shown_ns - prev_shown);
			prev_shown = q->shown_ns;
		}
		if (n)
			next_n = rec[n - 1].n + 1;
	}
	if (pr->hud_on && have_prev && drawn_at > changed_at) {         /* the picture still the same at the end */
		struct probe_hud_ph *h = &pr->hph[last_ph];
		const uint64_t span = drawn_at - changed_at;
		if (span > h->same_max) {
			h->same_max = span;
			h->same_at = changed_at - pr->t0;
		}
		if (span >= PROBE_EV_SAME_NS)
			probe_event(pr, PROBE_EV_SAME, changed_at - pr->t0, span);
	}
	return NULL;
}

static inline void probe_hud_start(struct probe *pr, struct ariel_display *ds)
{
	pr->ds = ds;
	memset(pr->hph, 0, sizeof pr->hph);
	pr->nev = pr->ev_lost = 0;
	__atomic_store_n(&pr->stop, 0, __ATOMIC_RELEASE);
	pr->thr_on = !pthread_create(&pr->thr, NULL, probe_hud_thread, pr);
	if (!pr->thr_on)
		printf("[ERROR] [probe] the HUD thread could not start\n");
}

static inline void probe_hud_stop(struct probe *pr)
{
	if (!pr->thr_on)
		return;
	__atomic_store_n(&pr->stop, 1, __ATOMIC_RELEASE);
	pthread_join(pr->thr, NULL);
	pr->thr_on = false;
	printf("[probe] the HUD thread ran at %s, %s %#" PRIx64 "\n", pr->sched_idle ? "nice 10" : "nice 0 (setpriority refused)",
	       pr->sys_cpus ? "pinned to the system's CPUs, mask" : "not pinned (no CPU outside the title's 0x1fff), mask", pr->sys_cpus);
	for (int ph = PROBE_WAIT; ph <= PROBE_DONE; ph++) {
		struct probe_hud_ph *h = &pr->hph[ph];
		ariel_frame_sort(h->dur, h->nd);
		ariel_frame_sort(h->lat, h->nl);
		printf("[probe] %-17s the HUD: %u draws, %u records skipped; draw time p50 %.2f max %.2f ms; picture to HUD "
		       "p50 %.2f max %.2f ms\n", probe_names(pr)[ph], h->draws, h->skipped,
		       h->nd ? ariel_frame_pct(h->dur, h->nd, 0.5) / 1e6 : 0.0, h->nd ? h->dur[h->nd - 1] / 1e6 : 0.0,
		       h->nl ? ariel_frame_pct(h->lat, h->nl, 0.5) / 1e6 : 0.0, h->nl ? h->lat[h->nl - 1] / 1e6 : 0.0);
		if (!pr->hud_on)
			continue;
		char hist[192];
		size_t o = 0;
		for (unsigned b = 0; b < PROBE_GAP_BUCKETS; b++)
			o += (size_t)snprintf(hist + o, sizeof hist - o, "%s%s: %u", b ? ", " : "", probe_gap_name[b], h->gap[b]);
		printf("[probe] %-17s gaps between draws (ms) %s; longest %.0f ms at %.2f s; the same HUD picture: %u draws, "
		       "longest %.2f s at %.2f s\n", probe_names(pr)[ph], hist, h->gap_max / 1e6, h->gap_at / 1e9, h->same,
		       h->same_max / 1e9, h->same_at / 1e9);
	}
	if (!pr->hud_on)
		return;
	static const char *const kind[] = { "draw gap", "same HUD picture", "title picture held" };
	for (unsigned i = 1; i < pr->nev; i++)          /* by time: the three kinds come in at different moments */
		for (unsigned j = i; j && pr->ev[j - 1].at > pr->ev[j].at; j--) {
			const struct probe_ev t = pr->ev[j];
			pr->ev[j] = pr->ev[j - 1];
			pr->ev[j - 1] = t;
		}
	printf("[probe] events (draw gap >= %.0f ms, same HUD picture >= %.1f s, title picture on the screen >= %.0f ms): "
	       "%u%s\n", PROBE_EV_GAP_NS / 1e6, PROBE_EV_SAME_NS / 1e9, PROBE_EV_TITLE_NS / 1e6, pr->nev + pr->ev_lost,
	       pr->ev_lost ? " (the list kept the first ones)" : "");
	for (unsigned i = 0; i < pr->nev; i++)
		printf("[probe]   at %6.2f s  %-18s %8.1f ms\n", pr->ev[i].at / 1e9, kind[pr->ev[i].kind], pr->ev[i].len / 1e6);
}

/* The title's block: a memfd it inherits (title.h perf_fd) and the launcher's mapping of it. The
 * title writes the header before its first record (frame_ring.h). 0 or -1. */
static inline int probe_open(struct probe *pr)
{
	pr->fd = memfd_create("ariel-perf", MFD_CLOEXEC);
	pr->ring = pr->fd < 0 ? NULL : ariel_frame_ring_map(pr->fd);
	if (!pr->ring) {
		fprintf(stderr, "[error] the probe's frame ring: %s\n", strerror(errno));
		if (pr->fd >= 0)
			close(pr->fd);
		pr->fd = -1;
		return -1;
	}
	pr->ph = PROBE_WAIT;
	pr->seen = 0;
	pr->commits = pr->errors = 0;
	return 0;
}

static inline void probe_report(struct probe *pr, uint64_t from, uint64_t to)
{
	static struct ariel_frame_rec rec[ARIEL_FRAME_RING_N];
	struct ariel_frame_stats s;
	const unsigned n = ariel_frame_copy(pr->ring, rec, ARIEL_FRAME_RING_N);
	ariel_frame_stats(rec, n, from, to, &s);
	const unsigned nd = pr->commits < PROBE_MAX_COMMITS ? pr->commits : PROBE_MAX_COMMITS;
	ariel_frame_sort(pr->dur, nd);
	printf("[probe] %-17s the title: %u pictures (%.1f per second), vblanks held 1: %u, 2: %u, 3: %u, 4+: %u, "
	       "frame time p50 %.2f max %.2f ms; the launcher: %u overlay commits, %u failed, blocking p50 %.2f max %.2f "
	       "ms\n", probe_names(pr)[pr->ph], s.pictures, s.fps, s.held[1], s.held[2], s.held[3], s.held[4],
	       s.p50_ns / 1e6, s.max_ns / 1e6, pr->commits, pr->errors, nd ? ariel_frame_pct(pr->dur, nd, 0.5) / 1e6 : 0.0,
	       nd ? pr->dur[nd - 1] / 1e6 : 0.0);
	pr->commits = pr->errors = 0;
}

/* Part 2: one step of the phases, called every millisecond while the title runs. */
static inline void probe_step(struct ariel_display *ds, struct probe *pr, uint64_t now)
{
	if (pr->ph == PROBE_DONE || pr->ph == PROBE_FAILED)
		return;
	const uint64_t w = ariel_frame_ring_ready(pr->ring) ? __atomic_load_n(&pr->ring->written, __ATOMIC_ACQUIRE) : 0;
	if (pr->ph == PROBE_WAIT) {
		if (now - pr->t0 >= PROBE_WARM_NS && w >= PROBE_MIN_FRAMES) {
			__atomic_store_n(&pr->ph, PROBE_OFF, __ATOMIC_RELEASE);
			pr->ph_start = now;
			printf("[probe] phases of %.0f s from %.1f s after the launch (%" PRIu64 " frame records so far)\n",
			       PROBE_PHASE_NS / 1e9, (now - pr->t0) / 1e9, w);
		} else if (now - pr->t0 >= PROBE_WAIT_NS) {
			printf("[ERROR] [probe] %" PRIu64 " frame records %.0f s after the launch: no phases\n", w,
			       PROBE_WAIT_NS / 1e9);
			__atomic_store_n(&pr->ph, PROBE_FAILED, __ATOMIC_RELEASE);
		}
		return;
	}
	if (now - pr->ph_start >= PROBE_PHASE_NS) {
		probe_report(pr, pr->ph_start, now);
		__atomic_store_n(&pr->ph, pr->ph + 1, __ATOMIC_RELEASE);
		pr->ph_start = now;
		if (pr->ph == PROBE_OFF2 && !pr->still && !pr->hud) {
			ariel_display_overlay_show(ds, false, 0, 0);
			probe_commit(ds, pr);
		}
		pr->seen = w;
		return;
	}
	if (!pr->still && !pr->hud && (pr->ph == PROBE_CLEAR || pr->ph == PROBE_COLOUR) && w != pr->seen) {
		pr->seen = w;                   /* the title has just flipped: clear of its next flip */
		probe_draw(ds, pr->ph == PROBE_COLOUR ? PROBE_ARGB : 0);
		probe_commit(ds, pr);
	}
}

/* After the title: the plane off for the launcher's modeset, the mapping dropped. */
static inline void probe_close(struct ariel_display *ds, struct probe *pr)
{
	probe_hud_stop(pr);
	ariel_display_overlay_show(ds, false, 0, 0);
	if (pr->ph != PROBE_DONE)
		printf("[ERROR] [probe] not finished: the title ended in the phase \"%s\"\n",
		       probe_names(pr)[pr->ph]);
	if (pr->ring)
		munmap(pr->ring, sizeof *pr->ring);
	pr->ring = NULL;
}

#endif
