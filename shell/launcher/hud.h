/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the performance HUD's model (sdk/PROPOSAL-frame-telemetry.md 3A,
 * step 4 = TODO/now.md T3). What each level shows, computed from a copy of the title's frame records
 * (system/libs/frame_ring.h) at a time 'now' on CLOCK_MONOTONIC, the clock of shown_ns. Header-only
 * with no device, so shell/hud_test runs it on the CPU; the drawing on the overlay plane is a later
 * step (its look is a design question).
 *
 *   level 1  FPS, MangoHud's way (2026-11-17, the author: "the MangoHud patterns"): sampled every
 *            HUD_FPS_SAMPLE_NS (MangoHud's fps_sampling_period default, 500 ms; src/overlay.cpp
 *            update_hud_info: frames since the last sample over the time elapsed), here the
 *            pictures shown in the last whole sample period of CLOCK_MONOTONIC, so the number
 *            changes twice a second and reads the same at every draw within a period
 *   level 2  + the last measured screen time, and over the last HUD_HISTORY pictures (MangoHud's
 *            frame time history, 200 samples, from which it takes min / max): p50 / p99 / max
 *            screen time and the 1% low (ariel_frame_stats, the same arithmetic as the run's
 *            summary)
 *   level 3  + a graph of the last HUD_BARS pictures (the same 200 as level 2): per picture its
 *            screen time (the next picture's shown_ns minus its own), the vblanks it held (the
 *            next record's held: the flip events' count, not a time divided by the period), and
 *            the title's own frame time (its submission minus the previous picture's; kept in the
 *            model, not drawn yet); over the graph's pictures the vblanks held beyond the median
 *            and the submission-to-screen latency p50
 *
 * Finished pictures, and the late one live (2026-11-17, twice). MangoHud writes one frame time per
 * present, the time since the previous one, and nothing for a frame in progress (src/overlay.cpp
 * update_hud_info / update_hud_info_with_frametime, master read 2026-11-17); its overlay is drawn
 * inside the title's present (src/vulkan.cpp overlay_QueuePresentKHR), so while a title stalls its
 * HUD cannot change at all, and mangoapp, with a loop of its own, redraws only on a frame message
 * (src/app/main.cpp, wait_for 100 ms then 'continue'). Here a picture becomes a bar when the next
 * one is shown (its screen time is then known), and while the picture on the screen is on time
 * every number is taken at the last picture shown, not at 'now': between two pictures of a steady
 * title the model does not change (20261117-223148-shell-kms: the HUD byte for byte the same for
 * exactly the length of each of B's stalls, 0.55 s at 17.10 s). The author then asked for the
 * stall to be seen as it happens, which this HUD can do and MangoHud cannot (its own thread, clock
 * and plane): once the picture on the screen is LATE, held past the vblank the recent median says
 * it should have left at, the model moves with 'now': the head row's time is the time it has been
 * on the screen so far, the FPS is sampled at 'now', and the graph ends in one live sample of that
 * time. When the next picture comes, that sample is finished at the very value the live one had
 * reached (next shown minus own shown), so the line only slides one sample left: no jump, no
 * plateau. A steady title is untouched. Flips of the buffer already shown (SAME) and records off
 * the screen and the clock are not pictures (ariel_frame_is_picture).
 *
 * Late: on the screen longer than median + 1/2 vblank periods, the median of the vblanks held over
 * the last HUD_HISTORY pictures (ariel_frame_stats held_median; 1 with no history). At 60 Hz and
 * median 1 that is 25 ms: the picture has certainly missed the vblank at which it was due (the flip
 * event that would have replaced it arrives within about 3 ms of its vblank on the board,
 * docs/BOARD-FACTS.md), while a HUD draw at any phase of an on-time frame (0 to 16.7 ms) never
 * trips it. A 30 fps title (median 2) is late past 41.7 ms.
 *
 * GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md, step 2, 2026-11-18; data only, the drawing
 * is the UI track's): level 2's statistics carry the GPU time p50 / p99 / max over the same window
 * (ariel_frame_stats gpu_*: every flip with ARIEL_FR_GPU), gpu_last_ns is the picture on the
 * screen's, and each bar of level 3 carries its picture's GPU time (gpu_ns, gpu_known), for a second
 * trace beside the screen time (MangoHud's gpu_time row). A flip of the buffer already shown is not
 * a bar, so its GPU time is in the statistics only.
 *
 * GPU % (level 2; data only, the drawing is the next step): over the same last HUD_HISTORY pictures as
 * level 2's statistics, the pictures whose screen time is measured (the next picture's shown_ns minus
 * its own, the next record's held known: the pictures ariel_frame_stats times) and that carry a GPU
 * time (ARIEL_FR_GPU): the sum of their gpu_ns over the sum of THEIR screen times, x 100, rounded,
 * clamped to 100; not known (gpu_pct_known false) when no picture of the window has both. It is the
 * ratio of the measured GPU time per frame (frame_ring.h gpu_ns: the title's submissions, start to end
 * of the GPU work, sdk/PROPOSAL-gpu-frame-time.md) to the time each frame stayed on the screen, NOT a
 * busy or occupancy sensor: none is read (no GRBM_STATUS or gpu_busy_percent sampling here), so GPU
 * work outside the title's frames (the system's, another queue's) is not in it, and a frame whose GPU
 * work overlaps the next frame's can read above its real share (hence the clamp). A flip of the buffer
 * already shown has no screen time of its own: its GPU time is left out of the ratio.
 *
 * The machine's readings (struct hud_machine; hud_model_machine, after hud_model_build): the GPU
 * temperature (the AMD card's hwmon temp1_input, m°C), the GPU clock (system/libs/gpu_clock.h's
 * applied: the clock the last successful write of gpu-clock-set set, since no sensor reads the clock
 * the GPU really runs, docs/BOARD-FACTS.md; known only where the launcher manages the clock and the
 * last write succeeded: a PC, no setter or a failed write give "--"), limited (gpu_clock.h's latched:
 * held at 1000 MHz by the temperature limit, shown as the word "limited" beside the clock), the user's
 * temperature limit (gpu_clock.h gclk_limit_load: the gpu-clock-limit file, 85 C when missing; known
 * only where the launcher manages the clock) and the CUs that run this boot (system/libs/wgp_map.h's
 * now masks, 2 CUs per WGP). The temperature warns (hud_heat_warn) within HUD_WARN_C of the limit. The model only carries them;
 * launcher/hud_live.h reads them, at most once a second, never waiting.
 *
 * Controls of hud_test only (each must be seen failing its check): HUD_CTL_SUBMIT times the bars
 * by the submissions (the CPU's side) and derives held from that time; HUD_CTL_PENDING makes the
 * picture on the screen live at all times (the model then moves between two pictures of a steady
 * title); HUD_CTL_FINISHED never (the model of the morning of 2026-11-17: a stall leaves it as it
 * was); HUD_CTL_GPU_NEXT gives each bar the next picture's GPU time; HUD_CTL_GPU_ALL divides the GPU
 * time by every picture's screen time (the pictures with no GPU time too; known with none);
 * HUD_CTL_GPU_EDGE starts GPU %'s window one picture earlier than level 2's.
 */
#ifndef ARIEL_LAUNCHER_HUD_H
#define ARIEL_LAUNCHER_HUD_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../system/libs/frame_ring.h"

#define HUD_FPS_SAMPLE_NS   500000000ull   /* MangoHud fps_sampling_period's default */
#define HUD_HISTORY         200u            /* MangoHud's frame time history */
#define HUD_BARS            200u            /* the graph's pictures: one window with level 2 (2026-11-18, the
                                             * critique's P2: two "max" that disagreed) */
#define HUD_LINES           4u
#define HUD_LINE_MAX        96u

enum { HUD_OFF = 0, HUD_FPS = 1, HUD_TIMES = 2, HUD_GRAPH = 3 };
enum { HUD_CTL_SUBMIT = 1u << 0, HUD_CTL_PENDING = 1u << 1, HUD_CTL_FINISHED = 1u << 2, HUD_CTL_GPU_NEXT = 1u << 3,
       HUD_CTL_GPU_ALL = 1u << 4, HUD_CTL_GPU_EDGE = 1u << 5 };

/* The machine's readings (see the header): each with its own "known" (false: drawn as "--"). */
struct hud_machine {
	bool temp_known;
	int temp_mc;            /* the GPU's temperature, m°C (hwmon temp1_input) */
	bool clock_known;       /* the launcher manages the clock and its last write succeeded */
	int clock_mhz;          /* gpu_clock.h applied: the clock set, not a measured one */
	bool limited;           /* gpu_clock.h latched: 1000 MHz by the temperature limit until the board cools */
	bool cus_known;         /* wgp_map.h now_known */
	unsigned cus;           /* the CUs that run this boot */
	bool limit_known;       /* the user's temperature limit was read (the clock is managed) */
	int limit_c;            /* gpu_clock.h gclk_limit_load: the user's limit, C (65..100, 85 by default) */
};

/* The temperature warns at HUD_WARN_C degrees below the user's limit or closer (the three-column HUD,
 * 2026-12-18: amber on the heat column's lead; the limit holds the clock at the limit itself). */
#define HUD_WARN_C 5

struct hud_bar {
	uint64_t screen_ns;     /* its time on the screen (the next picture's shown_ns minus its own; the live
	                         * sample: 'now' minus its own) */
	uint64_t frame_ns;      /* the title's frame time: its submission minus the previous picture's (0: none) */
	unsigned held;          /* vblanks it held, 0 when not known (across a modeset; the live sample) */
	bool live;              /* the picture still on the screen, late (the last bar only) */
	uint32_t gpu_ns;        /* its GPU time (frame_ring.h gpu_ns), when gpu_known */
	bool gpu_known;
};

struct hud_model {
	unsigned level;
	uint64_t period_ns;             /* the ring's (the mode's refresh) */
	unsigned fps;                   /* level 1: the last whole sample period's rate */
	uint64_t last_ns;               /* level 2: the last measured screen time, or the late picture's time
	                                 * on the screen so far (0: none yet) */
	bool late;                      /* the picture on the screen is late: last_ns and the last bar are live */
	struct ariel_frame_stats times; /* level 2: the last HUD_HISTORY pictures (finished screen times; the
	                                 * GPU time per frame in its gpu_* fields) */
	uint32_t gpu_last_ns;           /* level 2: the picture on the screen's GPU time, when gpu_last_known */
	bool gpu_last_known;
	unsigned nbars;                 /* level 3 */
	struct hud_bar bar[HUD_BARS];
	unsigned late_vblanks;          /* level 3: held beyond the median, over the graph's finished pictures */
	uint64_t latency_p50_ns;        /* level 3: submission to the screen, the same pictures */
	bool any;                       /* a picture was shown */
	unsigned gpu_pct;               /* level 2: GPU time over screen time, % (see the header), when gpu_pct_known */
	bool gpu_pct_known;
	struct hud_machine mach;        /* the machine's readings (hud_model_machine) */
	unsigned opacity;               /* the whole HUD's, percent (launcher/hud_opacity.h; hud_model_build: 100) */
	unsigned size;                  /* its size, percent of Large (100, 80, 60: launcher/hud_opacity.h;
	                                 * hud_model_build: 100, the drawing takes any other as 100) */
	unsigned corner;                /* its corner of the screen (hud_opacity.h enum hud_corner; hud_model_build: 0,
	                                 * the top left) */
};

/* The machine's readings into a model built by hud_model_build (which leaves them not known). */
static inline void hud_model_machine(struct hud_model *m, const struct hud_machine *mc)
{
	m->mach = *mc;
}

/* The picture on the screen since shown_ns is late at 'now' (see the header). */
static inline bool hud_is_late(uint64_t now, uint64_t shown_ns, unsigned held_median, uint64_t period_ns)
{
	const unsigned med = held_median ? held_median : 1u;
	return period_ns && now > shown_ns && now - shown_ns > med * period_ns + period_ns / 2u;
}

/* The model at 'now' from rec[0..n) (oldest first, ariel_frame_copy). period_ns: the ring's. */
static inline void hud_model_build(struct hud_model *m, unsigned level, const struct ariel_frame_rec *rec, unsigned n,
                                   uint64_t period_ns, uint64_t now, unsigned ctl)
{
	memset(m, 0, sizeof *m);
	m->level = level;
	m->period_ns = period_ns;
	m->opacity = 100u;              /* the caller sets the user's (launcher/hud_live.h), as the size and the corner */
	m->size = 100u;
	if (level == HUD_OFF)
		return;
	/* the pictures, oldest first (indices into rec) */
	static unsigned pic[ARIEL_FRAME_RING_N];
	unsigned np = 0;
	for (unsigned i = 0; i < n && i < ARIEL_FRAME_RING_N; i++)
		if (ariel_frame_is_picture(&rec[i]) && rec[i].shown_ns <= now)
			pic[np++] = i;
	if (!np)
		return;
	m->any = true;
	const struct ariel_frame_rec *on_screen = &rec[pic[np - 1]];

	/* the last HUD_HISTORY pictures' finished screen times (level 2's rows), and their median of
	 * vblanks held, which says when the picture on the screen is late; the window ends at the last
	 * picture shown (its length, and so the statistics, do not move with 'now') */
	struct ariel_frame_stats hist;
	ariel_frame_stats(rec, n, rec[pic[np > HUD_HISTORY ? np - HUD_HISTORY : 0]].shown_ns, on_screen->shown_ns + 1u, &hist);
	m->late = (ctl & HUD_CTL_PENDING) ? true
	        : (ctl & HUD_CTL_FINISHED) ? false
	        : hud_is_late(now, on_screen->shown_ns, hist.held_median, period_ns);

	/* every number at the last picture shown (MangoHud updates at a present), not at 'now';
	 * a late picture: at 'now', the stall as it happens */
	const uint64_t at = m->late ? now : on_screen->shown_ns;

	struct ariel_frame_stats s;
	const uint64_t sample_end = at / HUD_FPS_SAMPLE_NS * HUD_FPS_SAMPLE_NS;
	if (sample_end >= HUD_FPS_SAMPLE_NS) {
		ariel_frame_stats(rec, n, sample_end - HUD_FPS_SAMPLE_NS, sample_end, &s);
		m->fps = (unsigned)(s.pictures * (1e9 / HUD_FPS_SAMPLE_NS) + 0.5);
	}
	if (m->late)
		m->last_ns = now - on_screen->shown_ns;
	else
		for (unsigned k = np; k-- > 1;)
			if (rec[pic[k]].held) {
				m->last_ns = rec[pic[k]].shown_ns - rec[pic[k - 1]].shown_ns;
				break;
			}
	if (level >= HUD_TIMES) {
		m->times = hist;
		m->gpu_last_known = (on_screen->gpu_flags & ARIEL_FR_GPU) != 0;
		m->gpu_last_ns = m->gpu_last_known ? on_screen->gpu_ns : 0u;
		/* GPU %: level 2's window, its pictures with a measured screen time and a GPU time (the
		 * control HUD_CTL_GPU_EDGE: one picture earlier; HUD_CTL_GPU_ALL: every picture's screen
		 * time, the GPU time where known) */
		unsigned k0 = np > HUD_HISTORY ? np - HUD_HISTORY : 0u;
		if ((ctl & HUD_CTL_GPU_EDGE) && k0)
			k0--;
		uint64_t gsum = 0, ssum = 0;
		bool known = false;
		for (unsigned k = k0; k + 1u < np; k++) {
			const struct ariel_frame_rec *a = &rec[pic[k]], *z = &rec[pic[k + 1]];
			if (!z->held)
				continue;       /* not measured (ariel_frame_stats' rule) */
			const bool g = (a->gpu_flags & ARIEL_FR_GPU) != 0;
			if (!g && !(ctl & HUD_CTL_GPU_ALL))
				continue;
			gsum += g ? a->gpu_ns : 0u;
			ssum += z->shown_ns - a->shown_ns;
			known = true;
		}
		if (known && ssum) {
			const double pct = (double)gsum * 100.0 / (double)ssum + 0.5;
			m->gpu_pct = pct >= 100.0 ? 100u : (unsigned)pct;
			m->gpu_pct_known = true;
		}
	}
	if (level < HUD_GRAPH)
		return;

	/* one bar per finished picture, and the late one on the screen as the live sample */
	const unsigned total = np - 1u + (m->late ? 1u : 0u);
	const unsigned first = total > HUD_BARS ? total - HUD_BARS : 0u;
	for (unsigned k = first; k < total; k++) {
		struct hud_bar *b = &m->bar[m->nbars++];
		const struct ariel_frame_rec *a = &rec[pic[k]];
		b->frame_ns = k ? a->submitted_ns - rec[pic[k - 1]].submitted_ns : 0;
		/* its GPU time (the control: the next picture's) */
		const struct ariel_frame_rec *gs = (ctl & HUD_CTL_GPU_NEXT) && k + 1u < np ? &rec[pic[k + 1]] : a;
		b->gpu_known = (gs->gpu_flags & ARIEL_FR_GPU) != 0;
		b->gpu_ns = b->gpu_known ? gs->gpu_ns : 0u;
		if (k == np - 1u) {             /* the live sample: the late picture's time on the screen so far */
			b->screen_ns = now - a->shown_ns;
			b->live = true;
			continue;
		}
		const struct ariel_frame_rec *z = &rec[pic[k + 1]];
		if (ctl & HUD_CTL_SUBMIT) {     /* the defect: the CPU's side, and held from that time */
			b->screen_ns = z->submitted_ns - a->submitted_ns;
			b->held = period_ns ? (unsigned)((b->screen_ns + period_ns / 2u) / period_ns) : 0u;
		} else {
			b->screen_ns = z->shown_ns - a->shown_ns;
			b->held = z->held;
		}
	}
	if (!m->nbars)
		return;
	struct ariel_frame_stats g;           /* the graph's finished pictures, up to the last one shown */
	const uint64_t from = rec[pic[first]].shown_ns;
	ariel_frame_stats(rec, n, from, on_screen->shown_ns + 1u, &g);
	m->late_vblanks = g.long_vblanks;
	m->latency_p50_ns = g.latency_p50_ns;
}

/* A reading's text: the number, or "--" when not known. */
static inline const char *hud_num(char *buf, size_t n, bool known, const char *fmt, long v)
{
	if (!known)
		return "--";
	snprintf(buf, n, fmt, v);
	return buf;
}

/* The temperature in whole degrees C, rounded (m°C in). */
static inline long hud_deg(int mc)
{
	return mc >= 0 ? (mc + 500) / 1000 : -((-mc + 500) / 1000);
}

/* The heat column warns: the temperature known, the limit known, and within HUD_WARN_C of it. */
static inline bool hud_heat_warn(const struct hud_machine *mc)
{
	return mc->temp_known && mc->limit_known && hud_deg(mc->temp_mc) >= mc->limit_c - HUD_WARN_C;
}

/* The HUD's text, one string per line, in the three columns' order (launcher/hud_draw.h): level 1 the
 * FPS and the temperature; from level 2 one line per column, FRAME (the FPS, the last screen time, the
 * 1% low; level 3 the p99), GPU (GPU %, the clock and its "limited", the CUs; level 3 the latency p50)
 * and HEAT (the temperature, the user's limit), then at level 3 the trace's caption (the vblanks late,
 * the max). "--" for what is not known. Returns the count (level 1: two; 2: three; 3: four). */
static inline unsigned hud_lines(const struct hud_model *m, char line[HUD_LINES][HUD_LINE_MAX])
{
	unsigned k = 0;
	char a[16], b[16], c[16], d[16];
	const struct hud_machine *mc = &m->mach;
	if (m->level == HUD_OFF)
		return 0;
	if (m->level < HUD_TIMES) {
		snprintf(line[k++], HUD_LINE_MAX, "%u fps", m->fps);
		snprintf(line[k++], HUD_LINE_MAX, "%s", hud_num(a, sizeof a, mc->temp_known, "%ld °C", hud_deg(mc->temp_mc)));
		return k;
	}
	if (m->level < HUD_GRAPH)
		snprintf(line[k++], HUD_LINE_MAX, "FRAME %u fps  %.1f ms  1%% low %.0f fps", m->fps, m->last_ns / 1e6,
		         m->times.low1_fps);
	else
		snprintf(line[k++], HUD_LINE_MAX, "FRAME %u fps  %.1f ms  1%% low %.0f fps  p99 %.1f ms", m->fps,
		         m->last_ns / 1e6, m->times.low1_fps, m->times.p99_ns / 1e6);
	snprintf(line[k], HUD_LINE_MAX, "GPU %s  %s%s  %s",
	         hud_num(a, sizeof a, m->gpu_pct_known, "%ld %%", (long)m->gpu_pct),
	         hud_num(b, sizeof b, mc->clock_known, "%ld MHz", (long)mc->clock_mhz),
	         mc->limited ? " limited" : "",
	         hud_num(d, sizeof d, mc->cus_known, "%ld CU", (long)mc->cus));
	if (m->level >= HUD_GRAPH) {
		const size_t at = strlen(line[k]);
		snprintf(line[k] + at, HUD_LINE_MAX - at, "  latency %.1f ms", m->latency_p50_ns / 1e6);
	}
	k++;
	snprintf(line[k++], HUD_LINE_MAX, "HEAT %s  limit %s", hud_num(a, sizeof a, mc->temp_known, "%ld °C", hud_deg(mc->temp_mc)),
	         hud_num(c, sizeof c, mc->limit_known, "%ld °C", (long)mc->limit_c));
	if (m->level < HUD_GRAPH)
		return k;
	uint64_t hi = 0;
	for (unsigned i = 0; i < m->nbars; i++)
		hi = m->bar[i].screen_ns > hi ? m->bar[i].screen_ns : hi;
	snprintf(line[k++], HUD_LINE_MAX, "%u vbl late  max %.1f ms", m->late_vblanks, hi / 1e6);
	return k;
}

#endif
